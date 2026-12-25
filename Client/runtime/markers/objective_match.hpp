// Matches a compass mark's position to the followed quest objective placed there so the compass
// letters each objective (A, B, C, ...) the same way as the map and journal.
// Portable (no game or Windows headers), for unit tests.
#pragma once

#include <cmath>
#include <cstdint>
#include <unordered_map>

namespace kcds::runtime::markers {

constexpr float kObjectiveMatchRadius = 0.05f;

// Finds the objective index in `points` matching `position` (x, y, z). Prefers the closest 3D
// match within `kObjectiveMatchRadius` so vertically stacked objectives stay distinct, and falls
// back to the closest 2D (x, y) match within the same radius if the mark's z differs.
template <typename PointMap>
bool match_objective_at(const PointMap& points, const float position[3], int& objective) {
  if (!position) {
    return false;
  }
  bool found_3d = false;
  float best_3d = 0.0f;
  int best_3d_index = 0;

  bool found_2d = false;
  float best_2d = 0.0f;
  int best_2d_index = 0;

  for (const auto& [key, point] : points) {
    const float dx = point.position[0] - position[0];
    const float dy = point.position[1] - position[1];
    if (std::fabs(dx) >= kObjectiveMatchRadius || std::fabs(dy) >= kObjectiveMatchRadius) {
      continue;
    }
    const int index = static_cast<int>(key & 0xffffffffu);
    const float d2 = dx * dx + dy * dy;
    if (!found_2d || d2 < best_2d) {
      found_2d = true;
      best_2d = d2;
      best_2d_index = index;
    }
    const float dz = point.position[2] - position[2];
    if (std::fabs(dz) < kObjectiveMatchRadius) {
      const float d3 = d2 + dz * dz;
      if (!found_3d || d3 < best_3d) {
        found_3d = true;
        best_3d = d3;
        best_3d_index = index;
      }
    }
  }
  if (found_3d) {
    objective = best_3d_index;
    return true;
  }
  if (found_2d) {
    objective = best_2d_index;
    return true;
  }
  return false;
}

}  // namespace kcds::runtime::markers
