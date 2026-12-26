// The adapter's stop state: running at first, stopped once and for good, the first fault kept
// whatever comes after, hooks seeing the stop from other threads.
#include "../engine_stop.hpp"

#include <atomic>
#include <cstring>
#include <thread>
#include <vector>

#include "kcd2s/testkit.hpp"

namespace stop = kcds::game_client::engine_stop;

KCD2S_TEST(engine_stop, starts_running) {
  stop::State state;
  stop::Fault fault;
  KCD2S_CHECK(!state.stopped());
  KCD2S_CHECK(!state.first_fault(fault));
}

KCD2S_TEST(engine_stop, first_fault_is_kept) {
  stop::State state;
  KCD2S_CHECK(state.stop({0xC0000005ul, "attach", 0x1234}));
  KCD2S_CHECK(state.stopped());

  // The game's own code failing on what the first fault left behind does not replace it.
  KCD2S_CHECK(!state.stop({0xC0000094ul, "game frame", 0x9999}));
  KCD2S_CHECK(!state.stop());

  stop::Fault fault;
  KCD2S_CHECK(state.first_fault(fault));
  KCD2S_CHECK_EQ(fault.code, 0xC0000005ul);
  KCD2S_CHECK(std::strcmp(fault.stage, "attach") == 0);
  KCD2S_CHECK_EQ(fault.address, std::uintptr_t(0x1234));
}

KCD2S_TEST(engine_stop, stop_without_a_fault_is_still_first) {
  stop::State state;
  KCD2S_CHECK(state.stop());
  KCD2S_CHECK(!state.stop({0xC0000005ul, "weapon hits", 0x1}));

  stop::Fault fault;
  KCD2S_CHECK(state.first_fault(fault));
  KCD2S_CHECK_EQ(fault.code, 0ul);
  KCD2S_CHECK(std::strcmp(fault.stage, "") == 0);
}

// What a hook does: the game's function runs, ours touch nothing once the adapter stopped.
namespace {

int game_calls = 0;
int multiplayer_changes = 0;

int hooked(const stop::State& state) {
  ++game_calls;
  if (state.stopped()) {
    return game_calls;
  }
  ++multiplayer_changes;
  return game_calls;
}

}  // namespace

KCD2S_TEST(engine_stop, hook_passes_through_once_stopped) {
  game_calls = 0;
  multiplayer_changes = 0;
  stop::State state;
  hooked(state);
  KCD2S_CHECK_EQ(multiplayer_changes, 1);

  state.stop({1, "voice", 0});
  hooked(state);
  hooked(state);
  KCD2S_CHECK_EQ(game_calls, 3);
  KCD2S_CHECK_EQ(multiplayer_changes, 1);
}

KCD2S_TEST(engine_stop, flag_reads_and_stops_like_the_old_bool) {
  stop::State state;
  stop::Flag failed(state);
  KCD2S_CHECK(!failed);
  const bool before = failed;
  KCD2S_CHECK(!before);

  failed = false;  // the old code never did this; it does not stop anything
  KCD2S_CHECK(!state.stopped());

  failed = true;
  KCD2S_CHECK(failed);
  KCD2S_CHECK(state.stopped());
  failed = false;  // and it never starts the adapter again
  KCD2S_CHECK(state.stopped());
}

KCD2S_TEST(engine_stop, reset_for_tests_runs_again) {
  stop::State state;
  state.stop({7, "chat input", 0x10});
  state.reset_for_tests();
  stop::Fault fault;
  KCD2S_CHECK(!state.stopped());
  KCD2S_CHECK(!state.first_fault(fault));
  KCD2S_CHECK(state.stop({8, "voice", 0x20}));
  KCD2S_CHECK(state.first_fault(fault));
  KCD2S_CHECK_EQ(fault.code, 8ul);
}

KCD2S_TEST(engine_stop, the_client_state_is_shared) {
  stop::adapter_state.reset_for_tests();
  KCD2S_CHECK(!stop::adapter_stopped());
  stop::adapter_state.stop({1, "frame start", 0});
  KCD2S_CHECK(stop::adapter_stopped());
  stop::adapter_state.reset_for_tests();
}

// Many threads stop at once: exactly one wins, and the fault is the winner's whole.
KCD2S_TEST(engine_stop, concurrent_stops_keep_one_whole_fault) {
  static const char* const kStages[] = {"a", "b", "c", "d", "e", "f", "g", "h"};
  for (int round = 0; round < 200; ++round) {
    stop::State state;
    std::atomic<int> winners{0};
    std::atomic<int> torn{0};
    std::atomic<bool> go{false};
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i) {
      threads.emplace_back([&, i] {
        while (!go.load()) {
        }
        if (state.stop(
                {static_cast<unsigned long>(i + 1), kStages[i], std::uintptr_t(i + 1) * 16})) {
          ++winners;
        }
        stop::Fault fault;
        if (state.first_fault(fault)) {
          // Whatever a reader sees is one thread's fault, never a mix of two.
          const int mine = static_cast<int>(fault.code) - 1;
          if (mine < 0 || mine > 7 || fault.stage != kStages[mine] ||
              fault.address != std::uintptr_t(mine + 1) * 16) {
            ++torn;
          }
        }
      });
    }
    go.store(true);
    for (std::thread& thread : threads) {
      thread.join();
    }
    KCD2S_CHECK_EQ(winners.load(), 1);
    KCD2S_CHECK_EQ(torn.load(), 0);
    stop::Fault fault;
    KCD2S_CHECK(state.first_fault(fault));
  }
}
