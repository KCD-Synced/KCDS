#include "../view_steps.hpp"

#include "kcd2s/testkit.hpp"

namespace steps = kcds::runtime::camera::view_steps;

KCD2S_TEST(view_steps, the_key_goes_close_farther_farthest_and_back_to_the_first_person) {
  int step = 0;
  step = steps::next(step, true);
  KCD2S_CHECK_EQ(step, 1);
  step = steps::next(step, true);
  KCD2S_CHECK_EQ(step, 2);
  step = steps::next(step, true);
  KCD2S_CHECK_EQ(step, 3);
  step = steps::next(step, true);
  KCD2S_CHECK_EQ(step, 0);
  // Each step stands farther back than the one before.
  KCD2S_CHECK(steps::distance(1) < steps::distance(2));
  KCD2S_CHECK(steps::distance(2) < steps::distance(3));
}

KCD2S_TEST(view_steps, a_forced_third_person_steps_through_the_distances_only) {
  int step = 1;
  step = steps::next(step, false);
  step = steps::next(step, false);
  KCD2S_CHECK_EQ(step, 3);
  step = steps::next(step, false);
  KCD2S_CHECK_EQ(step, 1);
  // The third person forced from the first person starts close.
  KCD2S_CHECK_EQ(steps::next(0, false), 1);
}

KCD2S_TEST(view_steps, the_third_person_without_the_key_stands_at_the_usual_distance) {
  const float usual = steps::distance(steps::kUsualStep);
  KCD2S_CHECK(steps::distance(0) == usual);
  KCD2S_CHECK(steps::distance(9) == usual);
  KCD2S_CHECK(steps::distance(-1) == usual);
  // The usual distance is the one the camera always had.
  KCD2S_CHECK(usual == 2.4f);
}

KCD2S_TEST(view_steps, the_wheel_goes_from_the_eyes_outwards_and_back) {
  const steps::Limits limits;
  float distance = steps::after_wheel(0.0f, -1, limits);
  KCD2S_CHECK_EQ(distance, steps::kWheelNearest);
  distance = steps::after_wheel(distance, -2, limits);
  KCD2S_CHECK_EQ(distance, steps::kWheelNearest + 2 * steps::kWheelNotch);
  KCD2S_CHECK_EQ(steps::after_wheel(distance, -100, limits), limits.farthest);
  // Nearer, a stop at the nearest place, then the first person.
  distance = steps::after_wheel(distance, 100, limits);
  KCD2S_CHECK_EQ(distance, steps::kWheelNearest);
  KCD2S_CHECK_EQ(steps::after_wheel(distance, 1, limits), 0.0f);
  // Nothing nearer than the eyes.
  KCD2S_CHECK_EQ(steps::after_wheel(0.0f, 1, limits), 0.0f);
}

KCD2S_TEST(view_steps, the_wheel_does_only_what_its_limits_say) {
  const steps::Limits distance_only{steps::Wheel::Distance, 3.0f};
  KCD2S_CHECK_EQ(steps::after_wheel(0.0f, -1, distance_only), 0.0f);
  KCD2S_CHECK_EQ(steps::after_wheel(steps::kWheelNearest, 1, distance_only), steps::kWheelNearest);
  KCD2S_CHECK_EQ(steps::after_wheel(2.0f, -100, distance_only), 3.0f);
  const steps::Limits off{steps::Wheel::Off, 3.0f};
  KCD2S_CHECK_EQ(steps::after_wheel(0.0f, -1, off), 0.0f);
  KCD2S_CHECK_EQ(steps::after_wheel(2.0f, -1, off), 2.0f);
}

KCD2S_TEST(view_steps, neither_the_server_nor_the_player_goes_past_the_other) {
  const steps::Limits server{steps::Wheel::Distance, 8.0f};
  const auto near_player = steps::narrower(server, {steps::Wheel::Full, 4.0f});
  KCD2S_CHECK(near_player.wheel == steps::Wheel::Distance);
  KCD2S_CHECK_EQ(near_player.farthest, 4.0f);
  const auto far_player = steps::narrower(server, {steps::Wheel::Off, steps::kMostFarthest});
  KCD2S_CHECK(far_player.wheel == steps::Wheel::Off);
  KCD2S_CHECK_EQ(far_player.farthest, 8.0f);
}

KCD2S_TEST(view_steps, the_camera_looks_past_the_chosen_side) {
  KCD2S_CHECK(steps::side_share(steps::Side::Right) > 0.0f);
  KCD2S_CHECK(steps::side_share(steps::Side::Left) < 0.0f);
  KCD2S_CHECK_EQ(steps::side_share(steps::Side::Middle), 0.0f);
}

KCD2S_TEST(view_steps, by_default_the_wheel_goes_no_farther_than_the_key) {
  const float key = steps::distance(steps::kThirdPersonSteps);
  KCD2S_CHECK_EQ(steps::after_wheel(1.0f, -100, steps::Limits{}), key);
}

KCD2S_TEST(view_steps, the_least_distance_a_player_may_choose_leaves_the_wheel_two_notches) {
  const steps::Limits limits{steps::Wheel::Distance, steps::kPlayerLeastFarthest};
  const float one_back = steps::after_wheel(steps::kWheelNearest, -1, limits);
  const float two_back = steps::after_wheel(one_back, -1, limits);
  KCD2S_CHECK(one_back > steps::kWheelNearest);
  KCD2S_CHECK(two_back > one_back);
  KCD2S_CHECK_EQ(steps::after_wheel(two_back, -1, limits), two_back);
}
