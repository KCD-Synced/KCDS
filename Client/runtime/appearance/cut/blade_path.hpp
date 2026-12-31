// Where the blades of a cut are on the body that wears it, so that hands can follow them
// (Player.setHandTarget with a cut): points along the line, each with the place on the cloth, the
// directions there and the joints that move it.
//
// Plain math, no game calls: any thread.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "../refit/skin_file.hpp"
#include "cut_mesh.hpp"

namespace kcds::runtime::appearance::cut {

// The outermost cloth at one place of the line, at rest.
struct PathPoint {
  Vector3 place{};
  // The way the line goes there and the way out of the cloth.
  Vector3 along{};
  Vector3 out{};
  refit::Influence influence;
};

struct BladePath {
  // Evenly over the line's length, from its first point to its last.
  std::vector<PathPoint> points;
  float length = 0.0f;
  // The joints the influences name.
  std::vector<refit::Joint> joints;
};

// Where the blades are: a place with the axes along the line, left of it and out of the cloth.
struct BladeFrame {
  Vector3 place{};
  // The turn of those axes, x y z w.
  std::array<float, 4> turn{0.0f, 0.0f, 0.0f, 1.0f};
};

// `skin`: the file the cut mesh went into. No points when it does not fit the mesh.
BladePath blade_path(refit::SkinFile skin, const CutMesh& mesh, const CutLine& line);

// The place `metres` from the line's start, moved with the body: `move` gives for a joint its place
// now times the inverse of its place at rest. The path has points.
BladeFrame blade_frame(const BladePath& path, float metres,
                       const std::function<refit::Matrix34(std::size_t joint)>& move);

}  // namespace kcds::runtime::appearance::cut
