// Standalone geometry check. No Unreal runtime or game memory is required.
#include <cassert>
#include <cmath>
#include <cstdio>

struct hitbox {
  enum class box_type : int { hurt = 0, hit = 1, grab = 2, followup_hit = 18 };
  box_type type;
  float x, y, w, h;
};

struct FVector2D {
  float x, y;
  FVector2D(float x, float y) : x(x), y(y) {}
  float Size() const { return std::sqrt(x * x + y * y); }
  FVector2D operator+(const FVector2D &p) const { return {x + p.x, y + p.y}; }
  FVector2D operator-(const FVector2D &p) const { return {x - p.x, y - p.y}; }
  FVector2D operator*(float n) const { return {x * n, y * n}; }
  bool operator==(const FVector2D &) const = default;
};

#include "../src/render/hitbox_clipping.h"

using Type = hitbox::box_type;
using Rect = std::array<FVector2D, 4>;
using Line = std::array<FVector2D, 2>;

static Rect rect(float x1, float y1, float x2, float y2) {
  return {FVector2D{x1, y1}, {x2, y1}, {x2, y2}, {x1, y2}};
}

static std::vector<Line> outline(const Rect &r) {
  return {{r[0], r[1]}, {r[1], r[2]}, {r[2], r[3]}, {r[3], r[0]}};
}

int main() {
  hitbox_clipping::Batch batch;
  auto &boxes = batch.hitboxes;
  const hitbox outer{Type::hurt, 0, 0, 8, 8};
  const Rect whole = rect(0, 0, 8, 8);
  const Rect inner = rect(2, 2, 6, 6);

  // Paint hurtboxes first, preserving their original order. Only the earlier
  // fill is cut. An attack covers a follow-up, but not the reverse.
  boxes.emplace_back(hitbox{Type::grab, 0, 0, 8, 8});
  boxes.emplace_back(hitbox{Type::hit, 0, 0, 8, 8});
  boxes.emplace_back(outer);
  boxes.emplace_back(hitbox{Type::followup_hit, 2, 2, 4, 4});
  boxes.emplace_back(hitbox{Type::hurt, 2, 2, 4, 4});
  int painted = 0;
  batch.paint([&](const auto &box, const auto &pieces) {
    switch (painted++) {
      case 0:
        assert(box.type == Type::hurt && box.corners == whole);
        assert((pieces.fill == std::vector<Rect>{
            rect(0, 0, 2, 8), rect(6, 0, 8, 8), rect(2, 0, 6, 2), rect(2, 6, 6, 8)}));
        assert(pieces.lines == outline(whole));
        break;
      case 1:
        assert(box.type == Type::hurt && box.corners == inner);
        assert(pieces.fill == std::vector<Rect>{inner} && pieces.lines.empty());
        break;
      case 2:
        assert(box.type == Type::followup_hit && pieces.fill.empty() && pieces.lines.empty());
        break;
      case 3:
      case 4:
        assert(box.type == (painted == 4 ? Type::hit : Type::grab));
        assert(pieces.fill == std::vector<Rect>{whole} && pieces.lines == outline(whole));
        break;
      default: assert(false);
    }
  });
  assert(painted == 5);

  // Reusing the frame's scratch storage must not leak pieces between entities.
  boxes.clear();
  batch.paint([](const auto &, const auto &) { assert(false); });
  boxes.emplace_back(outer);
  boxes.emplace_back(hitbox{Type::hurt, 4, -2, 8, 6});
  painted = 0;
  batch.paint([&](const auto &, const auto &pieces) {
    if (painted++ == 0) {
      assert((pieces.fill == std::vector<Rect>{rect(0, 0, 4, 8), rect(4, 4, 8, 8)}));
      const std::vector<Line> expected = {
          Line{FVector2D{0, 0}, {4, 0}}, Line{FVector2D{8, 4}, {8, 8}},
          Line{FVector2D{8, 8}, {0, 8}}, Line{FVector2D{0, 8}, {0, 0}}};
      assert(pieces.lines == expected);
    } else {
      assert(pieces.fill == std::vector<Rect>{rect(4, -2, 12, 4)});
    }
  });
  assert(painted == 2);

  // Edge contact retains both outlines. For duplicates only the later fill survives.
  for (float x : {0.f, 8.f}) {
    boxes.clear();
    boxes.emplace_back(outer);
    boxes.emplace_back(hitbox{Type::hurt, x, 0, 8, 8});
    painted = 0;
    batch.paint([&](const auto &box, const auto &pieces) {
      assert(pieces.lines == outline(box.corners));
      if (painted == 0 && x == 0.f) assert(pieces.fill.empty());
      else assert(pieces.fill == std::vector<Rect>{box.corners});
      ++painted;
    });
    assert(painted == 2);
  }

  // Preserve winding and the outline-only flag, including mirrored and flat boxes.
  for (float w : {-8.f, 0.f, 8.f}) {
    boxes.clear();
    boxes.emplace_back(hitbox{Type::hurt, 4, 6, w, -2}, true);
    batch.paint([&](const auto &box, const auto &pieces) {
      assert(box.hollow && box.corners == rect(4, 6, 4 + w, 4));
      assert(pieces.lines == outline(box.corners));
    });
  }
  // Interior collapsed edges must disappear on the first clip. In particular,
  // repeatedly clipping a zero-width box must never multiply NaN segments.
  const hitbox_clipping::DrawnHitbox cover(outer);
  hitbox_clipping::Fragments fragments;
  for (auto flat : {hitbox{Type::hurt, 2, 2, 0, 4}, hitbox{Type::hurt, 2, 2, 4, 0},
                    hitbox{Type::hurt, 2, 2, 0, 0}}) {
    fragments.reset(hitbox_clipping::DrawnHitbox(flat));
    for (int i = 0; i < 64; ++i) {
      fragments.clip_lines(cover);
      assert(fragments.lines.empty());
    }
  }

  // Keep points outside or exactly on any side of the covering rectangle.
  for (auto p : {FVector2D{-1, 4}, FVector2D{4, 10}, FVector2D{0, 4}, FVector2D{8, 4},
                 FVector2D{4, 0}, FVector2D{4, 8}}) {
    const hitbox_clipping::DrawnHitbox point(hitbox{Type::hurt, p.x, p.y, 0, 0});
    fragments.reset(point);
    fragments.clip_lines(cover);
    assert(fragments.lines == outline(point.corners));
  }

  // A partially covered flat box still has two visible segments, one per
  // winding direction, and the outer endpoint.
  fragments.reset(hitbox_clipping::DrawnHitbox(hitbox{Type::hurt, 4, -2, 0, 4}));
  fragments.clip_lines(cover);
  const std::vector<Line> visible = {
      Line{FVector2D{4, -2}, {4, -2}}, Line{FVector2D{4, -2}, {4, 0}},
      Line{FVector2D{4, 0}, {4, -2}}};
  assert(fragments.lines == visible);
  std::puts("Hitbox clipping, degenerate edges and paint order passed");
}
