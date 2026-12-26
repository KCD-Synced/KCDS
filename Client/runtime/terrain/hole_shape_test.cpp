#include "hole_shape.hpp"

#include <cmath>

#include "kcd2s/testkit.hpp"

namespace {

using namespace kcds::runtime::terrain;

// A cellar's way down, 4 by 3 m, and an L-shaped one.
const Outline kStairs = {{100.0f, 200.0f}, {104.0f, 200.0f}, {104.0f, 203.0f}, {100.0f, 203.0f}};
const Outline kCorner = {{0.0f, 0.0f}, {4.0f, 0.0f}, {4.0f, 1.0f},
                         {1.0f, 1.0f}, {1.0f, 4.0f}, {0.0f, 4.0f}};

KCD2S_TEST(terrain_hole, samples_inside_the_outline_are_taken) {
  KCD2S_CHECK(inside_outline(kStairs, 101.0f, 201.0f));
  KCD2S_CHECK(inside_outline(kStairs, 103.5f, 202.5f));
  KCD2S_CHECK(!inside_outline(kStairs, 99.0f, 201.0f));
  KCD2S_CHECK(!inside_outline(kStairs, 102.0f, 204.0f));
  // The L's inner corner is outside it.
  KCD2S_CHECK(inside_outline(kCorner, 0.5f, 3.0f));
  KCD2S_CHECK(inside_outline(kCorner, 3.0f, 0.5f));
  KCD2S_CHECK(!inside_outline(kCorner, 3.0f, 3.0f));
}

KCD2S_TEST(terrain_hole, the_circle_around_holds_every_point) {
  const Circle circle = circle_around(kStairs);
  KCD2S_CHECK(circle.x == 102.0f);
  KCD2S_CHECK(circle.y == 201.5f);
  KCD2S_CHECK(std::fabs(circle.radius - 2.5f) < 1e-4f);
  KCD2S_CHECK(circle_around(Outline{}).radius == 0.0f);
}

}  // namespace
