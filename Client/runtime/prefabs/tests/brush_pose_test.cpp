// A placed prefab's brush matrix read back as the place, turn and size of its unseen solid.
#include "../brush_pose.hpp"

#include <cmath>

#include "kcd2s/testkit.hpp"

namespace pose = kcds::runtime::prefabs::brush_pose;

namespace {

// The world matrix (3x4 by rows) of a turn (x, y, z, w, normalised here), sizes and a place, as the
// game composes a brush's: rotation times scale, then the translation.
void compose(const float turn[4], const float scale[3], const float at[3], float matrix[12]) {
  const float n =
      std::sqrt(turn[0] * turn[0] + turn[1] * turn[1] + turn[2] * turn[2] + turn[3] * turn[3]);
  const float x = turn[0] / n;
  const float y = turn[1] / n;
  const float z = turn[2] / n;
  const float w = turn[3] / n;
  const float r[3][3] = {
      {1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)},
      {2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)},
      {2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)},
  };
  for (int row = 0; row < 3; ++row) {
    for (int column = 0; column < 3; ++column) {
      matrix[row * 4 + column] = r[row][column] * scale[column];
    }
    matrix[row * 4 + 3] = at[row];
  }
}

bool near(float a, float b) {
  return std::fabs(a - b) < 1e-4f;
}

// The pose read back is the one composed: the same place and sizes, and the same turn (q or -q,
// which turn alike).
bool round_trips(const float turn[4], const float scale[3], const float at[3]) {
  float matrix[12];
  compose(turn, scale, at, matrix);
  pose::Pose read;
  if (!pose::from_matrix(matrix, read)) {
    return false;
  }
  const float n =
      std::sqrt(turn[0] * turn[0] + turn[1] * turn[1] + turn[2] * turn[2] + turn[3] * turn[3]);
  float dot = 0.0f;
  for (int i = 0; i < 4; ++i) {
    dot += read.rotation[i] * turn[i] / n;
  }
  bool same = near(std::fabs(dot), 1.0f);
  for (int i = 0; i < 3; ++i) {
    same = same && near(read.position[i], at[i]) && near(read.scale[i], scale[i]);
  }
  return same;
}

}  // namespace

KCD2S_TEST(brush_pose, a_house_turned_as_the_server_placed_it) {
  // The turns of the two buildings of the report (a city house and a shed in Troskovice).
  const float house[4] = {0.0f, 0.0f, 0.87f, -0.50f};
  const float shed[4] = {0.0f, 0.0f, 0.96f, 0.27f};
  const float one[3] = {1.0f, 1.0f, 1.0f};
  const float at[3] = {2407.5f, 2127.3f, 119.9f};
  KCD2S_CHECK(round_trips(house, one, at));
  KCD2S_CHECK(round_trips(shed, one, at));
}

KCD2S_TEST(brush_pose, every_branch_of_the_turn) {
  const float one[3] = {1.0f, 1.0f, 1.0f};
  const float at[3] = {-3.0f, 4.0f, 0.5f};
  // Straight, half a turn about each axis (the three branches without a positive trace), and a
  // tilted one about all three.
  const float turns[][4] = {{0.0f, 0.0f, 0.0f, 1.0f},  {1.0f, 0.0f, 0.0f, 0.0f},
                            {0.0f, 1.0f, 0.0f, 0.0f},  {0.0f, 0.0f, 1.0f, 0.0f},
                            {0.5f, -0.5f, 0.5f, 0.5f}, {-0.02f, -0.01f, -0.51f, -0.86f},
                            {0.7f, 0.7f, 0.1f, 0.05f}};
  for (const auto& turn : turns) {
    KCD2S_CHECK(round_trips(turn, one, at));
  }
}

KCD2S_TEST(brush_pose, a_stretched_window_keeps_its_sizes) {
  // A template's window scaled along its height (Scale="1,0.9999999,1.282384"), turned.
  const float turn[4] = {-0.4999999f, -0.5f, 0.5000001f, 0.5f};
  const float scale[3] = {1.0f, 0.9999999f, 1.282384f};
  const float at[3] = {10.0f, 20.0f, 30.0f};
  KCD2S_CHECK(round_trips(turn, scale, at));
}

KCD2S_TEST(brush_pose, no_pose_for_a_brush_no_entity_stands_as) {
  pose::Pose read;
  // Flattened to nothing along one axis.
  const float flat[12] = {1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0};
  KCD2S_CHECK(!pose::from_matrix(flat, read));
  // Mirrored (x the other way).
  const float mirrored[12] = {-1, 0, 0, 5, 0, 1, 0, 6, 0, 0, 1, 7};
  KCD2S_CHECK(!pose::from_matrix(mirrored, read));
  // Skewed: y leans into x.
  const float skewed[12] = {1, 0.5f, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
  KCD2S_CHECK(!pose::from_matrix(skewed, read));
  // Not a number.
  const float broken[12] = {NAN, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
  KCD2S_CHECK(!pose::from_matrix(broken, read));
}
