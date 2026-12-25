#include "feet_lock_holds.hpp"
#include "kcd2s/testkit.hpp"

using kcds::runtime::animation::feet_lock::Holds;

namespace {
constexpr std::uint32_t kPose = 1;
constexpr std::uint32_t kClip = 2;
}  // namespace

KCD2S_TEST(feet_lock_holds, the_first_holder_turns_the_lock_off_and_the_last_gives_it_back) {
  Holds holds;
  KCD2S_CHECK(holds.update(kClip, true, 1) == 0);
  KCD2S_CHECK(!holds.update(kPose, true, 0));
  KCD2S_CHECK(!holds.update(kClip, false, 0));
  KCD2S_CHECK(holds.holders == kPose);
  KCD2S_CHECK(holds.update(kPose, false, 0) == 1);
  KCD2S_CHECK(holds.holders == 0);
  KCD2S_CHECK(!holds.before);
}

KCD2S_TEST(feet_lock_holds, holding_every_frame_sets_nothing_more) {
  Holds holds;
  KCD2S_CHECK(holds.update(kClip, true, 1) == 0);
  KCD2S_CHECK(!holds.update(kClip, true, 0));
  KCD2S_CHECK(!holds.update(kClip, true, 0));
  KCD2S_CHECK(holds.update(kClip, false, 0) == 1);
}

KCD2S_TEST(feet_lock_holds, nobody_holding_never_touches_the_cvar) {
  Holds holds;
  KCD2S_CHECK(!holds.update(kClip, false, 1));
  KCD2S_CHECK(!holds.update(kClip, false, 0));
  KCD2S_CHECK(!holds.release_all(1));
}

KCD2S_TEST(feet_lock_holds, a_lock_already_off_stays_off) {
  Holds holds;
  KCD2S_CHECK(!holds.update(kClip, true, 0));
  KCD2S_CHECK(!holds.update(kClip, false, 0));
}

KCD2S_TEST(feet_lock_holds, a_value_set_meanwhile_is_the_one_given_back) {
  // The studio's Leave gives back the value it found while a clip holds the feet free.
  Holds holds;
  KCD2S_CHECK(!holds.update(kClip, true, 0));
  KCD2S_CHECK(holds.update(kClip, true, 1) == 0);
  KCD2S_CHECK(holds.update(kClip, false, 0) == 1);
}

KCD2S_TEST(feet_lock_holds, a_value_set_after_the_last_hold_is_left_alone) {
  Holds holds;
  KCD2S_CHECK(holds.update(kClip, true, 1) == 0);
  // Something else turned the lock off and on again (it is 2 now): not ours to change.
  KCD2S_CHECK(!holds.release_all(2));
}

KCD2S_TEST(feet_lock_holds, the_world_going_away_gives_the_lock_back) {
  Holds holds;
  KCD2S_CHECK(holds.update(kClip, true, 1) == 0);
  KCD2S_CHECK(!holds.update(kPose, true, 0));
  KCD2S_CHECK(holds.release_all(0) == 1);
  KCD2S_CHECK(holds.holders == 0);
}
