#include "../look_around.hpp"

#include <cmath>

#include "kcd2s/testkit.hpp"

using namespace kcds::runtime::camera::look_around;

namespace {

bool near(float a, float b) {
  return std::fabs(a - b) < 0.01f;
}

}  // namespace

KCD2S_TEST(look_around, off_the_view_is_the_games) {
  View view;
  const Angles now = view.step(false, {30, -5}, {10, 10}, 0.016f);
  KCD2S_CHECK(near(now.yaw, 30));
  KCD2S_CHECK(near(now.pitch, -5));
  KCD2S_CHECK(!view.active());
}

KCD2S_TEST(look_around, the_mouse_turns_the_camera_all_the_way_round) {
  View view;
  Angles now = view.step(true, {30, -5}, {0, 0}, 0.016f);
  KCD2S_CHECK(near(now.yaw, 30));
  for (int i = 0; i < 20; ++i) {
    now = view.step(true, {30, -5}, {9, 0}, 0.016f);
  }
  KCD2S_CHECK(near(now.yaw, 210));
  KCD2S_CHECK(near(view.share(), 1));
}

KCD2S_TEST(look_around, the_view_stays_when_the_body_turns) {
  View view;
  view.step(true, {0, 0}, {90, 0}, 0.016f);
  const Angles now = view.step(true, {40, -20}, {0, 0}, 0.016f);
  KCD2S_CHECK(near(now.yaw, 90));
  KCD2S_CHECK(near(now.pitch, 0));
}

KCD2S_TEST(look_around, the_pitch_has_its_limits) {
  View view;
  KCD2S_CHECK(near(view.step(true, {0, 0}, {0, 500}, 0.016f).pitch, kHighest));
  KCD2S_CHECK(near(view.step(true, {0, 0}, {0, -500}, 0.016f).pitch, kLowest));
}

KCD2S_TEST(look_around, turned_off_it_swings_back_the_short_way_and_ends) {
  View view;
  // 170 degrees left of a body that faces 100: the short way back goes down through 270.
  view.step(true, {100, 0}, {170, 20}, 0.016f);
  Angles now = view.step(false, {100, 0}, {0, 0}, 0.05f);
  KCD2S_CHECK(view.active());
  KCD2S_CHECK(turn(100, now.yaw) > 0 && turn(100, now.yaw) < 170);
  KCD2S_CHECK(view.share() < 1);
  for (int i = 0; i < 100 && view.active(); ++i) {
    now = view.step(false, {100, 0}, {0, 0}, 0.016f);
  }
  KCD2S_CHECK(!view.active());
  KCD2S_CHECK(near(now.yaw, 100));
  KCD2S_CHECK(near(view.share(), 0));
}
