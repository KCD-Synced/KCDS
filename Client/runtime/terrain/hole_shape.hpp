// The outline of a hole in the terrain (terrain_edits.hpp, Shape::Hole): which samples it takes,
// and the circle that holds it, which bounds the samples looked at.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace kcds::runtime::terrain {

using Outline = std::vector<std::array<float, 2>>;

// Whether (x, y) lies inside the outline (even-odd rule; a point on an edge may go either way).
inline bool inside_outline(const Outline& outline, float x, float y) {
  bool inside = false;
  const std::size_t count = outline.size();
  for (std::size_t i = 0, j = count - 1; i < count; j = i++) {
    const float xi = outline[i][0];
    const float yi = outline[i][1];
    const float xj = outline[j][0];
    const float yj = outline[j][1];
    const bool crosses = (yi > y) != (yj > y);
    if (crosses && x < (xj - xi) * (y - yi) / (yj - yi) + xi) {
      inside = !inside;
    }
  }
  return inside;
}

struct Circle {
  float x = 0.0f;
  float y = 0.0f;
  float radius = 0.0f;
};

// The circle around the outline's box: its middle and the distance to its furthest corner point.
inline Circle circle_around(const Outline& outline) {
  Circle circle;
  if (outline.empty()) {
    return circle;
  }
  float low_x = outline[0][0];
  float high_x = low_x;
  float low_y = outline[0][1];
  float high_y = low_y;
  for (const auto& point : outline) {
    low_x = (std::min)(low_x, point[0]);
    high_x = (std::max)(high_x, point[0]);
    low_y = (std::min)(low_y, point[1]);
    high_y = (std::max)(high_y, point[1]);
  }
  circle.x = (low_x + high_x) * 0.5f;
  circle.y = (low_y + high_y) * 0.5f;
  for (const auto& point : outline) {
    const float distance = std::hypot(point[0] - circle.x, point[1] - circle.y);
    circle.radius = (std::max)(circle.radius, distance);
  }
  return circle;
}

}  // namespace kcds::runtime::terrain
