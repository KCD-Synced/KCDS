// Native query outputs and the checks needed before using them on the engine thread.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "navmesh_paths.hpp"

namespace kcds::runtime::world::navmesh_paths {

inline constexpr std::uint32_t kBufferTooSmall = 0x10u;
inline constexpr std::uint32_t kOutOfNodes = 0x20u;
inline constexpr std::uint32_t kPartialResult = 0x40u;
inline constexpr float kGoalStep = 0.05f;

struct PathBuffers {
  std::array<std::uint32_t, kEngineMaxPolygons> polygons;
  std::array<float, kEngineMaxPoints * 3> points;
  std::array<std::uint32_t, kEngineMaxPoints> refs;
};

struct Corridor {
  bool reaches;
  bool complete;
  std::uint32_t detail;
};

inline std::optional<Corridor> read_corridor(const PathBuffers& buffers, int count,
                                             std::uint32_t goal_polygon, std::uint32_t status) {
  if (count <= 0 || count > int(kEngineMaxPolygons)) {
    return std::nullopt;
  }
  const bool reaches = buffers.polygons[std::size_t(count - 1)] == goal_polygon;
  // A partial search can have exhausted all routes without running out of space.
  const bool complete =
      count < int(kEngineMaxPolygons) && (status & (kOutOfNodes | kBufferTooSmall)) == 0;
  return Corridor{reaches, complete, status & 0xFFu};
}

inline bool copy_points(const PathBuffers& buffers, int point_count, const Corridor& corridor,
                        std::uint32_t status, const float goal[3], Path& path) {
  if (point_count <= 0 || point_count > int(kEngineMaxPoints)) {
    return false;
  }
  const bool full = point_count == int(kEngineMaxPoints) || (status & kBufferTooSmall) != 0;
  path.detail = corridor.detail | (status & 0xFFu);
  path.complete = corridor.complete && !full && (status & kOutOfNodes) == 0;
  path.reaches = corridor.reaches;
  // When either stage may have stopped early, the goal polygon alone cannot prove arrival.
  if (path.reaches && (!path.complete || (path.detail & kPartialResult) != 0)) {
    const float* last = buffers.points.data() + (point_count - 1) * 3;
    const float dx = last[0] - goal[0];
    const float dy = last[1] - goal[1];
    const float dz = last[2] - goal[2];
    path.reaches = dx * dx + dy * dy + dz * dz <= kGoalStep * kGoalStep;
  }
  path.points.assign(buffers.points.begin(), buffers.points.begin() + point_count * 3);
  path.status = Path::Status::Found;
  return true;
}

}  // namespace kcds::runtime::world::navmesh_paths
