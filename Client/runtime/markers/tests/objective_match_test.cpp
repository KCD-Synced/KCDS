#include "../objective_match.hpp"

#include <cstdint>
#include <unordered_map>

#include "kcd2s/testkit.hpp"

namespace {

struct Point {
  float position[3];
};

std::uint64_t key_of(std::uint32_t quest, std::uint32_t objective) {
  return (std::uint64_t(quest) << 32) | objective;
}

}  // namespace

KCD2S_TEST(objective_match, distinct_objectives_keep_their_indices) {
  std::unordered_map<std::uint64_t, Point> points;
  points[key_of(7, 0)] = {{10.0f, 20.0f, 30.0f}};
  points[key_of(7, 1)] = {{40.0f, 50.0f, 30.0f}};
  points[key_of(7, 2)] = {{70.0f, 80.0f, 30.0f}};

  int index = -1;
  const float p0[3] = {10.01f, 19.99f, 30.0f};
  const float p1[3] = {40.0f, 50.02f, 30.01f};
  const float p2[3] = {69.98f, 80.0f, 29.99f};
  KCD2S_CHECK(kcds::runtime::markers::match_objective_at(points, p0, index));
  KCD2S_CHECK_EQ(index, 0);
  KCD2S_CHECK(kcds::runtime::markers::match_objective_at(points, p1, index));
  KCD2S_CHECK_EQ(index, 1);
  KCD2S_CHECK(kcds::runtime::markers::match_objective_at(points, p2, index));
  KCD2S_CHECK_EQ(index, 2);
}

KCD2S_TEST(objective_match, stacked_objectives_match_their_floor) {
  std::unordered_map<std::uint64_t, Point> points;
  points[key_of(9, 0)] = {{100.0f, 200.0f, 10.0f}};
  points[key_of(9, 1)] = {{100.0f, 200.0f, 14.0f}};

  int index = -1;
  const float ground[3] = {100.0f, 200.0f, 10.01f};
  const float upstairs[3] = {100.0f, 200.0f, 14.01f};
  KCD2S_CHECK(kcds::runtime::markers::match_objective_at(points, ground, index));
  KCD2S_CHECK_EQ(index, 0);
  KCD2S_CHECK(kcds::runtime::markers::match_objective_at(points, upstairs, index));
  KCD2S_CHECK_EQ(index, 1);
}

KCD2S_TEST(objective_match, falls_back_to_closest_xy_when_z_differs) {
  std::unordered_map<std::uint64_t, Point> points;
  points[key_of(3, 0)] = {{10.03f, 20.0f, 5.0f}};
  points[key_of(3, 1)] = {{10.0f, 20.0f, 5.0f}};

  int index = -1;
  const float flat[3] = {10.0f, 20.0f, 0.0f};
  KCD2S_CHECK(kcds::runtime::markers::match_objective_at(points, flat, index));
  KCD2S_CHECK_EQ(index, 1);
}

KCD2S_TEST(objective_match, returns_false_for_null_or_distant_positions) {
  std::unordered_map<std::uint64_t, Point> points;
  points[key_of(1, 0)] = {{10.0f, 20.0f, 30.0f}};

  int index = 42;
  KCD2S_CHECK(!kcds::runtime::markers::match_objective_at(points, nullptr, index));
  const float far_away[3] = {10.1f, 20.0f, 30.0f};
  KCD2S_CHECK(!kcds::runtime::markers::match_objective_at(points, far_away, index));
  KCD2S_CHECK_EQ(index, 42);
}
