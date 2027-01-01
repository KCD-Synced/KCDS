#include "../walk_direction.hpp"

#include <cmath>

#include "kcd2s/testkit.hpp"

using namespace kcds::runtime::camera::walk_by_view;

namespace {

bool near(float a, float b) {
  return std::fabs(a - b) < 0.01f;
}

}  // namespace

KCD2S_TEST(walk_direction, the_keys_point_by_the_camera) {
  Input input;
  KCD2S_CHECK(near(direction_of(input).push, 0));
  KCD2S_CHECK(input.take("moveforward", 1, 1));
  KCD2S_CHECK(near(direction_of(input).turn, 0));
  KCD2S_CHECK(near(direction_of(input).push, 1));
  input.take("moveleft", 1, 1);
  KCD2S_CHECK(near(direction_of(input).turn, 45));
  input.take("moveforward", 2, 0);
  KCD2S_CHECK(near(direction_of(input).turn, 90));
  input.take("moveleft", 2, 0);
  input.take("moveback", 1, 1);
  KCD2S_CHECK(near(std::fabs(direction_of(input).turn), 180));
}

KCD2S_TEST(walk_direction, opposite_keys_go_nowhere) {
  Input input;
  input.take("moveleft", 1, 1);
  input.take("moveright", 1, 1);
  KCD2S_CHECK(near(direction_of(input).push, 0));
}

KCD2S_TEST(walk_direction, the_stick_points_and_keeps_its_push) {
  Input input;
  input.take("xi_movex", 8, 0.5f);
  KCD2S_CHECK(near(direction_of(input).turn, -90));
  KCD2S_CHECK(near(direction_of(input).push, 0.5f));
  input.take("xi_movex", 8, 0.05f);
  KCD2S_CHECK(near(direction_of(input).push, 0));
}

KCD2S_TEST(walk_direction, other_actions_are_not_taken) {
  Input input;
  KCD2S_CHECK(!input.take("sprint", 1, 1));
  KCD2S_CHECK(!input.take("rotateyaw", 8, 3));
}
