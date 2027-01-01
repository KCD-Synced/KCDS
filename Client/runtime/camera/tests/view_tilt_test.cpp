#include "../view_tilt.hpp"

#include "kcd2s/testkit.hpp"

namespace tilt = kcds::runtime::camera::view_tilt;

namespace {

// Whether limiting a view that looks this way gives the one that looks `expected` up from level.
bool gives(float yaw, float looked, float expected) {
  float view[4] = {};
  float wanted[4] = {};
  tilt::look(yaw, looked, view);
  tilt::look(yaw, expected, wanted);
  tilt::limit(view);
  float same = 0.0f;
  for (int part = 0; part < 4; ++part) {
    same += view[part] * wanted[part];
  }
  // A quaternion and its negative are the same view.
  return std::abs(same) > 0.99999f;
}

}  // namespace

KCD2S_TEST(view_tilt, a_view_within_the_limit_stays) {
  for (const float yaw : {-3.0f, -1.0f, 0.0f, 2.0f}) {
    KCD2S_CHECK(gives(yaw, 0.0f, 0.0f));
    KCD2S_CHECK(gives(yaw, 1.0f, 1.0f));
    KCD2S_CHECK(gives(yaw, -1.2f, -1.2f));
  }
}

KCD2S_TEST(view_tilt, a_view_past_the_limit_comes_back_to_it_with_its_heading) {
  for (const float yaw : {-3.0f, -1.0f, 0.0f, 2.0f}) {
    KCD2S_CHECK(gives(yaw, 1.4f, tilt::kLimit));
    KCD2S_CHECK(gives(yaw, -1.4f, -tilt::kLimit));
  }
}

KCD2S_TEST(view_tilt, an_upside_down_view_is_set_upright_the_way_it_went) {
  for (const float yaw : {-3.0f, -1.0f, 0.0f, 2.0f}) {
    KCD2S_CHECK(gives(yaw, 2.4f, tilt::kLimit));
    KCD2S_CHECK(gives(yaw, -2.4f, -tilt::kLimit));
  }
}

KCD2S_TEST(view_tilt, a_fast_pull_ends_at_the_side_it_went_to) {
  constexpr float kCircle = 2.0f * 3.14159265f;
  // Past half a circle up the camera reads as turned down, and the other way round.
  KCD2S_CHECK_EQ(tilt::after_mouse(1.2f, 3.6f - kCircle), tilt::kLimit);
  KCD2S_CHECK_EQ(tilt::after_mouse(-1.2f, -3.6f + kCircle), -tilt::kLimit);
  KCD2S_CHECK_EQ(tilt::after_mouse(0.0f, 1.5f), tilt::kLimit);
}

KCD2S_TEST(view_tilt, a_move_within_the_limit_is_the_cameras_own) {
  KCD2S_CHECK_EQ(tilt::after_mouse(0.2f, -0.7f), -0.7f);
  KCD2S_CHECK_EQ(tilt::after_mouse(tilt::kLimit, 1.1f), 1.1f);
}
