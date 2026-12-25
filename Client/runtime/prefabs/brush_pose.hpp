// The place, turn and size of a placed prefab's brush, read from its world matrix, for the
// unseen solid that gives the brush its collision (game_prefabs.cpp).
//
// Pure.
#pragma once

#include <cmath>

namespace kcds::runtime::prefabs::brush_pose {

// A brush's world matrix as an entity is placed: its position, its turn (x, y, z, w) and its size
// along each of its own axes.
struct Pose {
  float position[3] = {};
  float rotation[4] = {0.0f, 0.0f, 0.0f, 1.0f};
  float scale[3] = {1.0f, 1.0f, 1.0f};
};

// How far from square the matrix's axes may be once their sizes are taken out, and the least
// size of an axis: a matrix past either (a skewed or flattened brush) is no pose.
constexpr float kSquareTolerance = 1e-3f;
constexpr float kLeastScale = 1e-4f;

// The pose of a world matrix (3x4 by rows, translation in the last column); false for one an
// entity cannot stand as: an axis of no size, axes not square to each other, or a mirrored one.
inline bool from_matrix(const float matrix[12], Pose& out) {
  float axes[3][3] = {};
  for (int column = 0; column < 3; ++column) {
    float length = 0.0f;
    for (int row = 0; row < 3; ++row) {
      length += matrix[row * 4 + column] * matrix[row * 4 + column];
    }
    length = std::sqrt(length);
    if (!std::isfinite(length) || length < kLeastScale) {
      return false;
    }
    out.scale[column] = length;
    for (int row = 0; row < 3; ++row) {
      axes[column][row] = matrix[row * 4 + column] / length;
    }
  }
  for (int a = 0; a < 3; ++a) {
    for (int b = a + 1; b < 3; ++b) {
      const float dot = axes[a][0] * axes[b][0] + axes[a][1] * axes[b][1] + axes[a][2] * axes[b][2];
      if (std::fabs(dot) > kSquareTolerance) {
        return false;
      }
    }
  }
  // x cross y against z: a mirrored matrix has the z axis the other way.
  const float cross[3] = {axes[0][1] * axes[1][2] - axes[0][2] * axes[1][1],
                          axes[0][2] * axes[1][0] - axes[0][0] * axes[1][2],
                          axes[0][0] * axes[1][1] - axes[0][1] * axes[1][0]};
  if (cross[0] * axes[2][0] + cross[1] * axes[2][1] + cross[2] * axes[2][2] < 0.0f) {
    return false;
  }
  for (int row = 0; row < 3; ++row) {
    out.position[row] = matrix[row * 4 + 3];
  }
  // The rotation matrix r[row][column] = axes[column][row], into a quaternion by its largest
  // diagonal term (Shepperd's method), which stays exact for any turn.
  const auto r = [&](int row, int column) { return axes[column][row]; };
  const float trace = r(0, 0) + r(1, 1) + r(2, 2);
  float x = 0.0f;
  float y = 0.0f;
  float z = 0.0f;
  float w = 1.0f;
  if (trace > 0.0f) {
    const float s = std::sqrt(trace + 1.0f) * 2.0f;
    w = 0.25f * s;
    x = (r(2, 1) - r(1, 2)) / s;
    y = (r(0, 2) - r(2, 0)) / s;
    z = (r(1, 0) - r(0, 1)) / s;
  } else if (r(0, 0) > r(1, 1) && r(0, 0) > r(2, 2)) {
    const float s = std::sqrt(1.0f + r(0, 0) - r(1, 1) - r(2, 2)) * 2.0f;
    w = (r(2, 1) - r(1, 2)) / s;
    x = 0.25f * s;
    y = (r(0, 1) + r(1, 0)) / s;
    z = (r(0, 2) + r(2, 0)) / s;
  } else if (r(1, 1) > r(2, 2)) {
    const float s = std::sqrt(1.0f + r(1, 1) - r(0, 0) - r(2, 2)) * 2.0f;
    w = (r(0, 2) - r(2, 0)) / s;
    x = (r(0, 1) + r(1, 0)) / s;
    y = 0.25f * s;
    z = (r(1, 2) + r(2, 1)) / s;
  } else {
    const float s = std::sqrt(1.0f + r(2, 2) - r(0, 0) - r(1, 1)) * 2.0f;
    w = (r(1, 0) - r(0, 1)) / s;
    x = (r(0, 2) + r(2, 0)) / s;
    y = (r(1, 2) + r(2, 1)) / s;
    z = 0.25f * s;
  }
  const float norm = std::sqrt(x * x + y * y + z * z + w * w);
  out.rotation[0] = x / norm;
  out.rotation[1] = y / norm;
  out.rotation[2] = z / norm;
  out.rotation[3] = w / norm;
  return true;
}

}  // namespace kcds::runtime::prefabs::brush_pose
