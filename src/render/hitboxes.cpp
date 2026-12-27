#include "hitboxes.h"

#include <algorithm>
#include <cstring>
#include <valarray>

#include "arcsys.h"
#include "box_editor.h"
#include "shot_tools.h"
#include "draw_utils.h"
#include "hitbox_clipping.h"
#include "offsets.h"

#if 0
#define TOO_MUCH_DEBUG(...) RC::Output::send<LogLevel::Warning>(__VA_ARGS__)
#else
#define TOO_MUCH_DEBUG(...)
#endif

void asw_coords_to_screen(const DrawTool &tool, FVector2D &pos) {
  pos.x *= asw_engine::COORD_SCALE / 1000.F;
  pos.y *= asw_engine::COORD_SCALE / 1000.F;
  TOO_MUCH_DEBUG(STR("---asw scaled: {},{}\n"), pos.x, pos.y);

  SimpleFVector pos3d{pos.x, 0.f, pos.y};
  asw_scene::get()->camera_transform(&pos3d, nullptr);
  TOO_MUCH_DEBUG(STR("---cam transformed: {},{},{}\n"), pos3d.x, pos3d.y, pos3d.z);

  const auto proj = tool.project(pos3d);
  TOO_MUCH_DEBUG(STR("---projected: {},{},{}\n"), proj.x, proj.y, proj.z);
  pos = FVector2D(proj.x, proj.y);
}

void transform_hitbox_point(const DrawTool &tool, const asw_entity &entity, FVector2D &pos, bool is_throw) {
  TOO_MUCH_DEBUG(STR("-transform. input: {},{}, entity: {},{}\n"), pos.x, pos.y, entity.get_pos_x(), entity.get_pos_y());
  if (!is_throw) {
    TOO_MUCH_DEBUG(STR("--not throw. scale: {},{}, angle: {}\n"), entity.scale_x, entity.scale_y, entity.angle_x);
    pos.x *= -entity.scale_x;
    pos.y *= -entity.scale_y;
    TOO_MUCH_DEBUG(STR("--scaled: {},{}\n"), pos.x, pos.y);

    pos = pos.Rotate((float)entity.angle_x * (float)M_PI / 180000.f);

    TOO_MUCH_DEBUG(STR("--rotated: {},{}\n"), pos.x, pos.y);

    if (entity.facing == direction::left)
      pos.x *= -1.f;
    TOO_MUCH_DEBUG(STR("--flipped: {},{}\n"), pos.x, pos.y);
  } else if (entity.opponent != nullptr) {
    // Throw direction is based off of your facing direction
    if (entity.facing == direction::left)
      pos.x *= -1.f;

    TOO_MUCH_DEBUG(STR("--throw. flipped: {},{}\n"), pos.x, pos.y);
  }

  pos.x += entity.get_pos_x();
  pos.y += entity.get_pos_y();
  TOO_MUCH_DEBUG(STR("--offset: {},{}\n"), pos.x, pos.y);

  asw_coords_to_screen(tool, pos);
}

void draw_hitbox(const DrawTool &tool, const asw_entity &entity,
                 const hitbox_clipping::DrawnHitbox &box, const hitbox_clipping::Fragments &fragments) {
  FLinearColor color;
  if (box.type == hitbox::box_type::hit)
    color = FLinearColor{1.f, 0.f, 0.f, .25f};
  else if (box.type == hitbox::box_type::followup_hit)
    color = FLinearColor{1.f, 0.6f, 0.f, .25f};
  else if (box.type == hitbox::box_type::grab)
    color = FLinearColor{1.f, 0.f, 1.f, .25f};
  else if (entity.counterhit)
    color = FLinearColor{0.f, 1.f, 1.f, .25f};
  else
    color = FLinearColor{0.f, 1.f, 0.f, .25f};

  const auto is_throw = box.type == hitbox::box_type::grab;

  TOO_MUCH_DEBUG(
      STR("Hitbox: {},{} . {},{} . {},{} . {},{}\n"),
      box.corners[0].x, box.corners[0].y,
      box.corners[1].x, box.corners[1].y,
      box.corners[2].x, box.corners[2].y,
      box.corners[3].x, box.corners[3].y);

  for (auto fill : fragments.fill) {
    if (box.hollow) break;
    TOO_MUCH_DEBUG(
        STR("  Init Fill: {},{} . {},{} . {},{} . {},{}\n"),
        fill[0].x, fill[0].y,
        fill[1].x, fill[1].y,
        fill[2].x, fill[2].y,
        fill[3].x, fill[3].y);
    for (auto &pos : fill)
      transform_hitbox_point(tool, entity, pos, is_throw);

    TOO_MUCH_DEBUG(
        STR("    Transformed Fill: {},{} . {},{} . {},{} . {},{}\n"),
        fill[0].x, fill[0].y,
        fill[1].x, fill[1].y,
        fill[2].x, fill[2].y,
        fill[3].x, fill[3].y);

    // fill_rect(canvas, fill, color);
    auto left = fill[0].x;
    auto top = fill[0].y;
    auto width = fill[2].x - left;
    auto height = fill[2].y - top;

    TOO_MUCH_DEBUG(
        STR("    Drawn: L:{}, W:{}, T:{}, H:{}\n"),
        left, width,
        top, height);

    tool.drawRect(left, top, width, height, color);
  }

  for (const auto &line : fragments.lines) {
    auto start = line[0];
    auto end = line[1];
    transform_hitbox_point(tool, entity, start, is_throw);
    transform_hitbox_point(tool, entity, end, is_throw);
    // canvas->K2_DrawLine(start, end, 2.F, color);
    tool.drawLine(start, end, color, 2.F);
  }
}

hitbox calc_afro_box(const asw_player &entity, int exIndex) {
  hitbox afro;
  afro.type = hitbox::box_type::hurt;

  const auto &extend = entity.hitboxes[exIndex];

  afro.h = static_cast<float>(entity.afroH);
  afro.w = static_cast<float>(entity.afroW);

//  Output::send<LogLevel::Verbose>(STR("Extend Boxes: {} x {} y\n"), extend.x , extend.y);

  afro.x = extend.x - static_cast<float>(entity.afroW) / 2.f;
  afro.y = extend.y - static_cast<float>(entity.afroH) / 2.f;

  return afro;
}

hitbox calc_throw_box(const asw_player &entity) {
  // Create a fake hitbox for throws to be displayed
  hitbox box;
  box.type = hitbox::box_type::grab;

  const auto pushbox_front = entity.pushbox_width() / 2 + entity.pushbox_front_offset;
  const int AIR_PUSHBOX_WIDTH_HALF = 50000;
  const int AIR_PUSHBOX_HEIGHT_HALF = 75000;

  // Ground throws have `activation range y xxx` as -1 for both
  if (entity.activation_range_y_min == -1 && entity.activation_range_y_max == -1) {  // Ground throw calcs
    box.x = 0.f;
    box.w = (float)(pushbox_front + entity.throw_range);
    box.y = 0.f;

    // No throw height, use pushbox height for display
    box.h = (float)entity.pushbox_height();
  } else {  // Air calcs
    // Basically only accounting for the x_min < 0 < x_max case; you can probably also account for x_min < x_max < 0 or 0 < x_min < x_max but I'm lazy
    if (entity.activation_range_x_min < -1) {
      box.x = (float) std::max(entity.activation_range_x_min, -entity.throw_range - 2 * AIR_PUSHBOX_WIDTH_HALF) + AIR_PUSHBOX_WIDTH_HALF;
      box.w = (float) -box.x;
    } else {
      // box.w already preset
      box.x = -(float)(pushbox_front + entity.throw_range);
      box.w = -box.x;
    }

    if (entity.activation_range_x_max > -1) {
      box.w += (float) std::min(entity.activation_range_x_max, entity.throw_range + 2 * AIR_PUSHBOX_WIDTH_HALF) - AIR_PUSHBOX_WIDTH_HALF;
    } else {
      box.w += (float) (pushbox_front + entity.throw_range);
    }

    box.y = (float) (entity.pushboxYUpperAir - entity.pushboxYLowerAir) / 2.0f + (float) (entity.activation_range_y_min + AIR_PUSHBOX_HEIGHT_HALF);
    box.h = (float) (entity.activation_range_y_max - entity.activation_range_y_min) - AIR_PUSHBOX_HEIGHT_HALF * 2;
  }

  return box;
}

void draw_hitboxes(const DrawTool &tool, const asw_entity &entity, bool active,
                   hitbox_clipping::Batch &batch) {
  const auto count = entity.hitbox_count + entity.hurtbox_count;
  
  int count_before_followup = 0;
  for (int i = 0; i < 18; i++)
  {
    count_before_followup += entity.box_counts[i];
  }

  auto &hitboxes = batch.hitboxes;
  hitboxes.clear();
  if (count > 0) hitboxes.reserve(std::min<int>(count, 16));
  // Collect hitbox info
  for (auto i = count_before_followup; i < count_before_followup + entity.followup_hitbox_count; i++)
  {
    hitboxes.emplace_back(entity.hitboxes[i]);
  }
  
  for (auto i = 0; i < count; i++) {
    const auto &box = entity.hitboxes[i];

    // Don't show inactive hitboxes
    if (box.type == hitbox::box_type::hit && !active) {
      continue;
    }

    bool hollow = false;
    if (box.type == hitbox::box_type::hurt && entity.is_strike_invuln()) {
      // Hidden, except Faust's items (afro, banana...): they sit unhittable but
      // still matter, so they keep an outline. Owner's sprite name at gamepos::entity::sprite_name
      // starts with the character code, "fau" for Faust.
      const auto *owner = entity.parent_ply;
      const bool faust_item = !entity.is_player && owner &&
          std::strncmp(reinterpret_cast<const char *>(owner) + gamepos::entity::sprite_name, "fau", 3) == 0;
      if (!faust_item) continue;
      hollow = true;
    }
    hitboxes.emplace_back(box, hollow);
  }
  
  if(entity.is_player){
    asw_player& player = *(asw_player*)&entity;

    // hacky afro hurtbox
    // Jank way of finding the last hitbox (since entity.hitboxes isn't actually an array i don't think???)
    // for all hitboxes: -1000 < x,y < 1000 and w,h != 0
    // honestly idk what's loaded next in the memory after the hitboxes array
    if (player.afro && !player.is_strike_invuln()) {
      for (int i = 1; i < 6; i++) {
        if (-1000 > entity.hitboxes[count + i].x || -1000 > entity.hitboxes[count + i].y ||
            entity.hitboxes[count + i].x > 1000 || entity.hitboxes[count + i].y > 1000 ||
            entity.hitboxes[count + i].w != 0 || entity.hitboxes[count + i].h != 0) {

          hitboxes.emplace_back(calc_afro_box(player, count + i - 1));
          break;
        }
      }

    }

    // Add throw hitbox if in use
    if (player.throw_range >= 0 && active) {
      hitboxes.emplace_back(calc_throw_box(player));
    }
  }

  batch.paint([&](const auto &box, const auto &fragments) {
    draw_hitbox(tool, entity, box, fragments);
  });

  if (box_editor::isOpen() && tool.getViewWidth() > 0 && tool.getViewHeight() > 0) {  // (setScreenMap keeps only the entities shown)
    // Script & boxes: where this fighter's box units land on screen, so its boxes can be dragged there
    FVector2D o(0.f, 0.f), a(100.f, 0.f), b(0.f, 100.f);
    transform_hitbox_point(tool, entity, o, false);
    transform_hitbox_point(tool, entity, a, false);
    transform_hitbox_point(tool, entity, b, false);
    const float W = static_cast<float>(tool.getViewWidth()), H = static_cast<float>(tool.getViewHeight());
    box_editor::setScreenMap(&entity, {o.x / W, o.y / H, (a.x - o.x) / 100.f / W, (a.y - o.y) / 100.f / H, (b.x - o.x) / 100.f / W, (b.y - o.y) / 100.f / H});
  }

  int hl = -1;  // Script & boxes: the box picked in its table, drawn even when it's not active
  if (box_editor::highlighted(&entity, hl)) {
    int total = 0;
    for (int k = 0; k < 19; k++) total += entity.box_counts[k];
    if (hl < total) {
      const auto &b = entity.hitboxes[hl];
      std::array c = {FVector2D(b.x, b.y), FVector2D(b.x + b.w, b.y), FVector2D(b.x + b.w, b.y + b.h), FVector2D(b.x, b.y + b.h)};
      for (auto &p : c) transform_hitbox_point(tool, entity, p, false);
      for (int k = 0; k < 4; k++) {
        tool.drawLine(c[k], c[(k + 1) % 4], FLinearColor{0.f, 0.f, 0.f, 1.f}, 6.F);
        tool.drawLine(c[k], c[(k + 1) % 4], FLinearColor{1.f, 1.f, 1.f, 1.f}, 3.F);
      }
    }
  }
}

void draw_rect_no_outline(
    const DrawTool &tool,
    const std::array<FVector2D, 4> &corners,
    const FLinearColor &color) {
  auto left = corners[0].x;
  auto top = corners[0].y;
  auto width = corners[2].x - left;
  auto height = corners[2].y - top;

  tool.drawRect(left, top, width, height, color);
}

void draw_rect(
    const DrawTool &tool,
    const std::array<FVector2D, 4> &corners,
    const FLinearColor &color) {

  draw_rect_no_outline(tool, corners, color);
  for (auto i = 0; i < 4; i++) {
    tool.drawLine(corners[i], corners[(i + 1) % 4], color, 2.F);
  }
}

void draw_pushbox(const DrawTool &tool, const asw_entity &entity) {
  int left, top, right, bottom;
  entity.get_pushbox(&left, &top, &right, &bottom);

  std::array corners = {
      FVector2D(left, top),
      FVector2D(right, top),
      FVector2D(right, bottom),
      FVector2D(left, bottom)};

  TOO_MUCH_DEBUG(
      STR("Pushbox: {},{} . {},{} . {},{} . {},{}\n"),
      corners[0].x, corners[0].y,
      corners[1].x, corners[1].y,
      corners[2].x, corners[2].y,
      corners[3].x, corners[3].y);

  for (auto &pos : corners)
    asw_coords_to_screen(tool, pos);

  TOO_MUCH_DEBUG(
      STR("  Fill: {},{} . {},{} . {},{} . {},{}\n"),
      corners[0].x, corners[0].y,
      corners[1].x, corners[1].y,
      corners[2].x, corners[2].y,
      corners[3].x, corners[3].y);

  // Filled: normal. Yellow outline: throw invuln or can't interact.
  // Grey outline: both at once (Slayer's dash), so the box still shows.
  const bool throw_invuln = entity.is_throw_invuln();
  const bool pushbox_active = entity.is_pushbox_active();
  FLinearColor color;
  if (throw_invuln && !pushbox_active)
    color = FLinearColor{.6f, .6f, .6f, 0.f};
  else if (throw_invuln || !pushbox_active)
    color = FLinearColor{1.f, 1.f, 0.f, 0.f};
  else
    color = FLinearColor{1.f, 1.f, 0.f, .2f};
  draw_rect(tool, corners, color);
}

// A player's position point, a small cross at the feet. Some objects react to this
// point rather than to the hurtbox: Faust's banana trips a player the frame after
// their point enters its box.
void draw_origin(const DrawTool &tool, const asw_entity &entity) {
  FVector2D pos(static_cast<float>(entity.get_pos_x()), static_cast<float>(entity.get_pos_y()));
  asw_coords_to_screen(tool, pos);
  constexpr float R = 9.F;
  const FLinearColor dark{0.f, 0.f, 0.f, 1.f}, light{1.f, 1.f, 1.f, 1.f};
  for (const auto &[color, width] : {std::pair{dark, 5.F}, std::pair{light, 2.F}}) {
    tool.drawLine(FVector2D(pos.x - R, pos.y), FVector2D(pos.x + R, pos.y), color, width);
    tool.drawLine(FVector2D(pos.x, pos.y - R), FVector2D(pos.x, pos.y + R), color, width);
  }
}

void drawAllBoxes() {
  const auto *engine = asw_engine::get();
  if (!engine) return;

  const auto &tool = DrawTool::instance();

  // Reuse clip storage across entities and attachments for this draw only.
  hitbox_clipping::Batch batch;
  for (auto entidx = engine->entity_count - 1; entidx >= 0; entidx--) {
    const auto &entity = *engine->entities[entidx];
    const asw_entity *owner = entity.is_player || entity.parent_ply == nullptr ? &entity : entity.parent_ply;
    if (!shot_tools::drawsBoxesOf(owner == reinterpret_cast<const asw_entity *>(engine->players[1].entity) ? 1 : 0)) continue;

    draw_pushbox(tool, entity);

    const auto active = entity.is_active();
    draw_hitboxes(tool, entity, active, batch);

    const auto *attached = entity.attached;
    while (attached != nullptr) {
//      Output::send<LogLevel::Verbose>(STR("Attached Entity\n"));

      draw_hitboxes(tool, *attached, active, batch);
      attached = attached->attached;
    }

    if (entity.is_player) draw_origin(tool, entity);
    // draw_debuglines(canvas, entity);
  }
}
