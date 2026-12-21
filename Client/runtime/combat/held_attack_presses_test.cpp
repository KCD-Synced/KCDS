#include "held_attack_presses.hpp"
#include "kcd2s/testkit.hpp"

using kcds::runtime::combat::HeldAttackPresses;
using kcds::runtime::combat::kHeldAttackPressMs;

namespace {
constexpr std::uint32_t kAttacker = 2;
constexpr std::uint32_t kOther = 3;
}  // namespace

KCD2S_TEST(held_attack_presses, a_press_is_held_until_its_release) {
  // Live, 60 ms latency: the press replayed at 609, the clinch request applied at 625, the
  // release at 718.
  HeldAttackPresses presses;
  KCD2S_CHECK(!presses.held(kAttacker, 600));
  presses.press(kAttacker, 609);
  KCD2S_CHECK(presses.held(kAttacker, 625));
  presses.release(kAttacker);
  KCD2S_CHECK(!presses.held(kAttacker, 720));
}

KCD2S_TEST(held_attack_presses, each_player_is_held_on_its_own) {
  HeldAttackPresses presses;
  presses.press(kAttacker, 1000);
  KCD2S_CHECK(!presses.held(kOther, 1000));
  presses.press(kOther, 1010);
  presses.release(kAttacker);
  KCD2S_CHECK(!presses.held(kAttacker, 1020));
  KCD2S_CHECK(presses.held(kOther, 1020));
}

KCD2S_TEST(held_attack_presses, a_press_without_its_release_runs_out) {
  HeldAttackPresses presses;
  presses.press(kAttacker, 1000);
  KCD2S_CHECK(presses.held(kAttacker, 1000 + kHeldAttackPressMs));
  KCD2S_CHECK(!presses.held(kAttacker, 1001 + kHeldAttackPressMs));
}

KCD2S_TEST(held_attack_presses, a_new_press_starts_the_time_again) {
  HeldAttackPresses presses;
  presses.press(kAttacker, 1000);
  presses.press(kAttacker, 2500);
  KCD2S_CHECK(presses.held(kAttacker, 2501 + kHeldAttackPressMs - 1));
}

KCD2S_TEST(held_attack_presses, a_player_gone_or_a_reset_forgets_the_press) {
  HeldAttackPresses presses;
  presses.press(kAttacker, 1000);
  presses.press(kOther, 1000);
  presses.forget(kAttacker);
  KCD2S_CHECK(!presses.held(kAttacker, 1001));
  KCD2S_CHECK(presses.held(kOther, 1001));
  presses.clear();
  KCD2S_CHECK(!presses.held(kOther, 1002));
}
