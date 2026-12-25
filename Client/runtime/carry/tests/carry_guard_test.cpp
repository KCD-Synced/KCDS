#include "../carry_guard.hpp"

#include "kcd2s/testkit.hpp"

using kcds::runtime::carry::holds;
using kcds::runtime::carry::kPhaseCarried;
using kcds::runtime::carry::kPhaseNew;
using kcds::runtime::carry::kPhasePutDown;
using kcds::runtime::carry::kPhasePuttingDown;
using kcds::runtime::carry::kPhaseTakingUp;
using kcds::runtime::carry::may_start;
using kcds::runtime::carry::Release;
using kcds::runtime::carry::release_step;
using kcds::runtime::carry::RunningCarry;

namespace {

RunningCarry running(std::uint8_t phase, std::uint64_t item) {
  RunningCarry carry;
  carry.exists = true;
  carry.phase = phase;
  carry.item = item;
  return carry;
}

}  // namespace

KCD2S_TEST(carry_guard, a_carry_starts_only_on_an_actor_with_none_left) {
  KCD2S_CHECK(may_start(RunningCarry{}));
  KCD2S_CHECK(!may_start(running(kPhaseTakingUp, 7)));
  KCD2S_CHECK(!may_start(running(kPhaseCarried, 7)));
  // One that has let its item go still plays its put-down clip, which calls back into it.
  KCD2S_CHECK(!may_start(running(kPhasePutDown, 7)));
  // One taking up an item of the game's own (not ours) holds the actor too.
  KCD2S_CHECK(!may_start(running(kPhaseTakingUp, 0)));
}

KCD2S_TEST(carry_guard, an_item_no_carry_holds_goes_at_once) {
  KCD2S_CHECK(release_step(RunningCarry{}, 7, true) == Release::TakeAway);
  KCD2S_CHECK(release_step(RunningCarry{}, 7, false) == Release::TakeAway);
  // A carry of another item does not hold this one.
  KCD2S_CHECK(release_step(running(kPhaseCarried, 8), 7, true) == Release::TakeAway);
  KCD2S_CHECK(release_step(running(kPhaseCarried, 8), 7, false) == Release::TakeAway);
}

KCD2S_TEST(carry_guard, a_replica_carry_holding_the_item_is_let_go_first) {
  KCD2S_CHECK(release_step(running(kPhaseTakingUp, 7), 7, true) == Release::LetGoFirst);
  KCD2S_CHECK(release_step(running(kPhaseCarried, 7), 7, true) == Release::LetGoFirst);
  KCD2S_CHECK(release_step(running(kPhasePuttingDown, 7), 7, true) == Release::LetGoFirst);
  // Let go already, still in its put-down clip: ending it clears the clip's callbacks.
  KCD2S_CHECK(release_step(running(kPhasePutDown, 7), 7, true) == Release::LetGoFirst);
  // Not started yet: nothing to let go, it is waited for.
  KCD2S_CHECK(release_step(running(kPhaseNew, 7), 7, true) == Release::Wait);
}

KCD2S_TEST(carry_guard, the_local_carry_holding_the_item_is_waited_for) {
  KCD2S_CHECK(release_step(running(kPhaseTakingUp, 7), 7, false) == Release::Wait);
  KCD2S_CHECK(release_step(running(kPhaseCarried, 7), 7, false) == Release::Wait);
  KCD2S_CHECK(release_step(running(kPhasePutDown, 7), 7, false) == Release::Wait);
}

KCD2S_TEST(carry_guard, holds_names_the_item_of_a_live_action_in_any_phase) {
  KCD2S_CHECK(holds(running(kPhaseNew, 7), 7));
  KCD2S_CHECK(holds(running(kPhasePutDown, 7), 7));
  KCD2S_CHECK(!holds(running(kPhaseCarried, 8), 7));
  KCD2S_CHECK(!holds(RunningCarry{}, 7));
  KCD2S_CHECK(!holds(running(kPhaseCarried, 0), 0));
}
