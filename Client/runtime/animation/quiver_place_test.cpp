#include "quiver_place.hpp"
#include "kcd2s/testkit.hpp"

#include <cmath>

using kcds::runtime::animation::female_retarget::kQuiverBehind;
using kcds::runtime::animation::female_retarget::kQuiverInward;
using kcds::runtime::animation::female_retarget::place_quiver;

namespace {
bool near(float a, float b) {
  return std::fabs(a - b) < 1e-5f;
}
}  // namespace

KCD2S_TEST(quiver_place, a_quiver_on_the_right_moves_in_and_a_little_back) {
  const float anchor[3] = {0.0f, 0.0f, 1.0f};
  float joint[3] = {0.165f, -0.056f, 1.0f};
  place_quiver(anchor, joint);
  KCD2S_CHECK(near(joint[0], 0.165f - kQuiverInward));
  KCD2S_CHECK(near(joint[1], -0.056f - kQuiverBehind));
  KCD2S_CHECK(near(joint[2], 1.0f));
}

KCD2S_TEST(quiver_place, a_quiver_on_the_left_moves_in_from_the_left) {
  const float anchor[3] = {0.0f, 0.0f, 1.0f};
  float joint[3] = {-0.165f, -0.056f, 1.0f};
  place_quiver(anchor, joint);
  KCD2S_CHECK(near(joint[0], -0.165f + kQuiverInward));
  KCD2S_CHECK(near(joint[1], -0.056f - kQuiverBehind));
}

KCD2S_TEST(quiver_place, it_stays_on_her_side_of_the_body) {
  // Moved in, it stays on the side it hangs on, outside her spine, and close behind her arm.
  const float anchor[3] = {0.0f, 0.0f, 1.0f};
  float joint[3] = {0.165f, -0.056f, 1.0f};
  place_quiver(anchor, joint);
  KCD2S_CHECK(joint[0] > 0.08f);
  KCD2S_CHECK(kQuiverBehind >= 0.0f);
  KCD2S_CHECK(kQuiverBehind < 0.05f);
}
