// The discovery state of custom maps: ready only after the rescan, bounded retries, a terminal
// failure that never looks ready, arrivals that repeat.
#include "../custom_map_state.hpp"

#include <string>
#include <vector>

#include "kcd2s/testkit.hpp"

namespace state = kcds::runtime::maps::custom_state;
using state::Phase;

namespace {

const std::string kMap = "kcds_map_arena";
const std::string kOther = "kcds_map_forest";

}  // namespace

KCD2S_TEST(custom_map_state, pending_to_mounted_to_discovered) {
  state::MapStates states(3);
  KCD2S_CHECK(states.phase(kMap) == Phase::Unknown);
  KCD2S_CHECK(states.arrive(kMap));
  KCD2S_CHECK(states.phase(kMap) == Phase::Pending);
  KCD2S_CHECK(!states.discovered(kMap));

  KCD2S_CHECK(states.mount_result({kMap}, true).empty());
  KCD2S_CHECK(states.phase(kMap) == Phase::Mounted);
  // Mounted is not ready: the level system has not scanned again.
  KCD2S_CHECK(!states.discovered(kMap));
  KCD2S_CHECK(states.in_phase(Phase::Discovered).empty());

  KCD2S_CHECK(states.rescan_result(true).empty());
  KCD2S_CHECK(states.phase(kMap) == Phase::Discovered);
  KCD2S_CHECK(states.discovered(kMap));
  KCD2S_CHECK_EQ(states.in_phase(Phase::Discovered).size(), std::size_t(1));
}

KCD2S_TEST(custom_map_state, rescan_failure_retries_up_to_the_bound) {
  state::MapStates states(3);
  states.arrive(kMap);
  states.mount_result({kMap}, true);

  KCD2S_CHECK(states.rescan_result(false).empty());
  KCD2S_CHECK(states.phase(kMap) == Phase::Mounted);
  KCD2S_CHECK_EQ(states.attempts(kMap), 1u);
  KCD2S_CHECK(states.rescan_result(false).empty());
  KCD2S_CHECK(states.phase(kMap) == Phase::Mounted);
  KCD2S_CHECK_EQ(states.attempts(kMap), 2u);
  KCD2S_CHECK(!states.discovered(kMap));

  // A later success within the bound makes it ready.
  KCD2S_CHECK(states.rescan_result(true).empty());
  KCD2S_CHECK(states.discovered(kMap));
}

KCD2S_TEST(custom_map_state, terminal_rescan_failure_is_never_ready) {
  state::MapStates states(3);
  states.arrive(kMap);
  states.mount_result({kMap}, true);

  KCD2S_CHECK(states.rescan_result(false).empty());
  KCD2S_CHECK(states.rescan_result(false).empty());
  const std::vector<std::string> failed = states.rescan_result(false);
  KCD2S_CHECK_EQ(failed.size(), std::size_t(1));
  KCD2S_CHECK_EQ(failed.front(), kMap);
  KCD2S_CHECK(states.phase(kMap) == Phase::Failed);
  KCD2S_CHECK(!states.discovered(kMap));
  KCD2S_CHECK(states.in_phase(Phase::Discovered).empty());

  // Terminal: nothing makes it ready, and it is reported once.
  KCD2S_CHECK(states.rescan_result(true).empty());
  KCD2S_CHECK(states.mount_result({kMap}, true).empty());
  KCD2S_CHECK(!states.arrive(kMap));
  KCD2S_CHECK(states.phase(kMap) == Phase::Failed);
  KCD2S_CHECK(!states.discovered(kMap));
}

KCD2S_TEST(custom_map_state, terminal_mount_failure_is_never_ready) {
  state::MapStates states(2);
  states.arrive(kMap);
  KCD2S_CHECK(states.mount_result({kMap}, false).empty());
  KCD2S_CHECK(states.phase(kMap) == Phase::Pending);
  const std::vector<std::string> failed = states.mount_result({kMap}, false);
  KCD2S_CHECK_EQ(failed.size(), std::size_t(1));
  KCD2S_CHECK(states.phase(kMap) == Phase::Failed);
  // A rescan that succeeds lists only what was mounted.
  KCD2S_CHECK(states.rescan_result(true).empty());
  KCD2S_CHECK(!states.discovered(kMap));
}

KCD2S_TEST(custom_map_state, attempts_restart_in_each_state) {
  state::MapStates states(3);
  states.arrive(kMap);
  states.mount_result({kMap}, false);
  states.mount_result({kMap}, false);
  KCD2S_CHECK_EQ(states.attempts(kMap), 2u);
  states.mount_result({kMap}, true);
  KCD2S_CHECK(states.phase(kMap) == Phase::Mounted);
  KCD2S_CHECK_EQ(states.attempts(kMap), 0u);
  states.rescan_result(false);
  states.rescan_result(false);
  KCD2S_CHECK(states.phase(kMap) == Phase::Mounted);
  states.rescan_result(true);
  KCD2S_CHECK(states.discovered(kMap));
}

KCD2S_TEST(custom_map_state, duplicate_arrival_is_idempotent) {
  state::MapStates states(3);
  KCD2S_CHECK(states.arrive(kMap));
  KCD2S_CHECK(!states.arrive(kMap));
  KCD2S_CHECK_EQ(states.in_phase(Phase::Pending).size(), std::size_t(1));

  states.mount_result({kMap}, true);
  KCD2S_CHECK(!states.arrive(kMap));
  KCD2S_CHECK(states.phase(kMap) == Phase::Mounted);

  states.rescan_result(true);
  KCD2S_CHECK(!states.arrive(kMap));
  KCD2S_CHECK(states.phase(kMap) == Phase::Discovered);
  KCD2S_CHECK_EQ(states.attempts(kMap), 0u);
}

KCD2S_TEST(custom_map_state, one_failed_rescan_never_readies_a_neighbour) {
  state::MapStates states(2);
  states.arrive(kMap);
  states.mount_result({kMap}, true);
  states.rescan_result(true);

  // A second map arrives later; its rescan fails and the first stays ready.
  states.arrive(kOther);
  states.mount_result({kOther}, true);
  states.rescan_result(false);
  KCD2S_CHECK(states.discovered(kMap));
  KCD2S_CHECK(!states.discovered(kOther));
  const std::vector<std::string> failed = states.rescan_result(false);
  KCD2S_CHECK_EQ(failed.size(), std::size_t(1));
  KCD2S_CHECK_EQ(failed.front(), kOther);
  KCD2S_CHECK(states.discovered(kMap));
  KCD2S_CHECK(states.phase(kOther) == Phase::Failed);
}

KCD2S_TEST(custom_map_state, startup_mount_is_discovered_only_when_mounted) {
  state::MapStates states(3);
  states.startup_result({kMap, kOther}, true);
  KCD2S_CHECK(states.discovered(kMap));
  KCD2S_CHECK(states.discovered(kOther));

  state::MapStates broken(3);
  broken.startup_result({kMap}, false);
  KCD2S_CHECK(broken.phase(kMap) == Phase::Pending);
  KCD2S_CHECK(!broken.discovered(kMap));
  // The frame tries again.
  broken.mount_result({kMap}, true);
  KCD2S_CHECK(broken.phase(kMap) == Phase::Mounted);
  KCD2S_CHECK(!broken.discovered(kMap));
}
