#pragma once

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <vector>

// Private to the box renderer. Uses hitbox and FVector2D from the game headers.
namespace hitbox_clipping {

inline void clip_line_y(
    const FVector2D &line_a, const FVector2D &line_b,
    float min_x, float max_x,
    float *min_y, float *max_y) {
  const auto delta = line_b - line_a;

  if (abs(delta.x) > FLT_EPSILON) {
    const auto slope = delta.y / delta.x;
    const auto intercept = line_a.y - slope * line_a.x;
    *min_y = slope * min_x + intercept;
    *max_y = slope * max_x + intercept;
  } else {
    *min_y = line_a.y;
    *max_y = line_b.y;
  }

  if (*min_y > *max_y)
    std::swap(*min_y, *max_y);
}

inline bool line_box_intersection(
    const FVector2D &box_min, const FVector2D &box_max,
    const FVector2D &line_a, const FVector2D &line_b,
    float *entry_fraction, float *exit_fraction) {
  // No intersection if line runs along the edge of the box
  if (line_a.x == line_b.x && (line_a.x == box_min.x || line_a.x == box_max.x))
    return false;

  if (line_a.y == line_b.y && (line_a.y == box_min.y || line_a.y == box_max.y))
    return false;

  // Clip X values to segment within box_min.x and box_max.X
  const auto min_x = std::max(std::min(line_a.x, line_b.x), box_min.x);
  const auto max_x = std::min(std::max(line_a.x, line_b.x), box_max.x);

  // Check if the line is in the bounds of the box on the X axis
  if (min_x > max_x)
    return false;

  // Clip Y values to segment within min_x and max_x
  float min_y, max_y;
  clip_line_y(line_a, line_b, min_x, max_x, &min_y, &max_y);

  // Clip Y values to segment within box_min.y and box_max.Y
  min_y = std::max(min_y, box_min.y);
  max_y = std::min(max_y, box_max.y);

  // Check if the clipped line is in the bounds of the box on the Y axis
  if (min_y > max_y)
    return false;

  const FVector2D entry(
      line_a.x < line_b.x ? min_x : max_x,
      line_a.y < line_b.y ? min_y : max_y);

  const FVector2D exit(
      line_a.x > line_b.x ? min_x : max_x,
      line_a.y > line_b.y ? min_y : max_y);

  const auto length = (line_b - line_a).Size();
  // Outside points and boundary contacts already returned above. A point
  // inside the box is fully covered. Dividing by zero here would split it
  // into two NaN segments on every subsequent clip.
  if (length == 0.f) {
    *entry_fraction = 0.f;
    *exit_fraction = 1.f;
    return true;
  }
  *entry_fraction = (entry - line_a).Size() / length;
  *exit_fraction = (exit - line_a).Size() / length;

  return true;
}

struct DrawnHitbox {
  hitbox::box_type type;
  bool hollow = false;  // outline only: an object's hurtbox while it can't be hit

  // Unclipped corners of filled box
  std::array<FVector2D, 4> corners;

  explicit DrawnHitbox(const hitbox &box, bool outline_only = false)
  : type(box.type)
  , hollow(outline_only)
  , corners{
        FVector2D(box.x, box.y),
        FVector2D(box.x + box.w, box.y),
        FVector2D(box.x + box.w, box.y + box.h),
        FVector2D(box.x, box.y + box.h)} {}
};

// Only the current box needs clipped pieces. Other boxes are read via their
// original corners. Swap the input/output buffers to retain capacity on splits.
struct Fragments {
  std::vector<std::array<FVector2D, 4>> fill, old_fill;
  std::vector<std::array<FVector2D, 2>> lines, old_lines;

  void reset(const DrawnHitbox &box) {
    const auto &corners = box.corners;
    lines.clear();
    // One clip can split each edge in two and a rectangle into four.
    lines.reserve(8);
    fill.clear();
    fill.reserve(4);
    for (auto i = 0; i < 4; i++)
      lines.push_back(std::array{corners[i], corners[(i + 1) % 4]});

    fill.push_back(corners);
  }

  // Clip outlines against another hitbox
  void clip_lines(const DrawnHitbox &other) {
    if (lines.empty()) return;
    old_lines.swap(lines);
    lines.clear();
    lines.reserve(std::max<std::size_t>(8, old_lines.size()));

    for (const auto &line : old_lines) {
      float entry_fraction, exit_fraction;
      auto intersected = line_box_intersection(
          other.corners[0], other.corners[2],
          line[0], line[1],
          &entry_fraction, &exit_fraction);

      if (!intersected) {
        lines.push_back(line);
        continue;
      }

      const auto delta = line[1] - line[0];

      if (entry_fraction != 0.f)
        lines.push_back(std::array{line[0], line[0] + delta * entry_fraction});

      if (exit_fraction != 1.f)
        lines.push_back(std::array{line[0] + delta * exit_fraction, line[1]});
    }
  }

  // Clip filled rectangle against another hitbox
  void clip_fill(const DrawnHitbox &other) {
    if (fill.empty()) return;
    old_fill.swap(fill);
    fill.clear();
    fill.reserve(std::max<std::size_t>(4, old_fill.size()));

    for (const auto &box : old_fill) {
      const auto &box_min = box[0];
      const auto &box_max = box[2];

      const auto clip_min = FVector2D(
          std::max(box_min.x, other.corners[0].x),
          std::max(box_min.y, other.corners[0].y));

      const auto clip_max = FVector2D(
          std::min(box_max.x, other.corners[2].x),
          std::min(box_max.y, other.corners[2].y));

      if (clip_min.x > clip_max.x || clip_min.y > clip_max.y) {
        // No intersection
        fill.push_back(box);
        continue;
      }

      if (clip_min.x > box_min.x) {
        // Left box
        fill.push_back(std::array{
            FVector2D(box_min.x, box_min.y),
            FVector2D(clip_min.x, box_min.y),
            FVector2D(clip_min.x, box_max.y),
            FVector2D(box_min.x, box_max.y)});
      }

      if (clip_max.x < box_max.x) {
        // Right box
        fill.push_back(std::array{
            FVector2D(clip_max.x, box_min.y),
            FVector2D(box_max.x, box_min.y),
            FVector2D(box_max.x, box_max.y),
            FVector2D(clip_max.x, box_max.y)});
      }

      if (clip_min.y > box_min.y) {
        // Top box
        fill.push_back(std::array{
            FVector2D(clip_min.x, box_min.y),
            FVector2D(clip_max.x, box_min.y),
            FVector2D(clip_max.x, clip_min.y),
            FVector2D(clip_min.x, clip_min.y)});
      }

      if (clip_max.y < box_max.y) {
        // Bottom box
        fill.push_back(std::array{
            FVector2D(clip_min.x, clip_max.y),
            FVector2D(clip_max.x, clip_max.y),
            FVector2D(clip_max.x, box_max.y),
            FVector2D(clip_min.x, box_max.y)});
      }
    }
  }
};

struct Batch {
  std::vector<DrawnHitbox> hitboxes;
  Fragments fragments;

  template<class Paint>
  void paint(Paint &&draw) {
    // Sort so hurtboxes draw first and attacking boxes (followup_hit / grab / hit)
    // draw on top.  Otherwise the larger green hurtbox overdraws a smaller orange
    // followup_hit box at 0.25 alpha and the attacker's hit region disappears.
    // stable_sort preserves within-type order so the asymmetric clip_fill loop
    // below (j > i) still works correctly.
    auto box_priority = [](hitbox::box_type t) {
      switch (t) {
        case hitbox::box_type::hurt:         return 0;
        case hitbox::box_type::followup_hit: return 1;
        case hitbox::box_type::hit:          return 2;
        case hitbox::box_type::grab:         return 3;
        default:                             return 0;
      }
    };
    std::stable_sort(hitboxes.begin(), hitboxes.end(),
        [&](const DrawnHitbox &a, const DrawnHitbox &b) {
          return box_priority(a.type) < box_priority(b.type);
        });

    for (std::size_t i = 0; i < hitboxes.size(); ++i) {
      const auto &box = hitboxes[i];
      fragments.reset(box);
      for (std::size_t j = 0; j < hitboxes.size(); ++j) {
        const auto &other = hitboxes[j];
        if (i == j || !(box.type == other.type ||
            (box.type == hitbox::box_type::followup_hit && other.type == hitbox::box_type::hit)))
          continue;

        // Clip outlines in both directions. Clip fill only against later boxes
        // so overlapping pieces are painted once, by the box drawn on top.
        fragments.clip_lines(other);
        if (j > i) fragments.clip_fill(other);
      }
      draw(box, fragments);
    }
  }
};

} // namespace hitbox_clipping
