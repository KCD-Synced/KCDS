// The adapter's stop state, shared by the engine thread and the game's hooks.
//
// When the adapter stops (an exception in its frame, a hook that did not install, a feature that
// faulted holding the network lock) every hook of ours must let the game's own function run and
// touch none of the multiplayer state. The state is read from any thread the game calls a hook
// on, so it is atomic, and the first fault is recorded once: a second fault (the game's own code
// failing on what the first left behind) never replaces the one that started it.
//
// Portable (no Windows types), so tests can build it alone (core/tests/engine_stop_test.cpp).
#pragma once

#include <atomic>
#include <cstdint>

namespace kcds::game_client::engine_stop {

// Where and why the adapter stopped. `stage` points at a string with static storage (the engine
// stage names are literals); empty when the stop came without a fault.
struct Fault {
  unsigned long code = 0;
  const char* stage = "";
  std::uintptr_t address = 0;
};

class State {
 public:
  constexpr State() noexcept = default;
  State(const State&) = delete;
  State& operator=(const State&) = delete;

  // True once any thread stopped the adapter. A hook that sees it calls the game's function and
  // returns.
  bool stopped() const noexcept {
    return stopped_.load(std::memory_order_acquire);
  }

  // Stops the adapter; true when this call is the one that stopped it. A fault is kept only by
  // that first call, whichever thread it came from.
  bool stop(const Fault& fault = {}) noexcept {
    if (claimed_.exchange(true, std::memory_order_acq_rel)) {
      return false;
    }
    stopped_.store(true, std::memory_order_release);
    fault_ = fault;
    recorded_.store(true, std::memory_order_release);
    return true;
  }

  // The first fault, once it is recorded (a stop in progress on another thread may not have
  // written it yet). False while the adapter runs.
  bool first_fault(Fault& out) const noexcept {
    if (!recorded_.load(std::memory_order_acquire)) {
      return false;
    }
    out = fault_;
    return true;
  }

  // Only for tests, with no other thread using the state: the adapter never starts again after
  // it stopped.
  void reset_for_tests() noexcept {
    stopped_.store(false, std::memory_order_relaxed);
    recorded_.store(false, std::memory_order_relaxed);
    fault_ = {};
    claimed_.store(false, std::memory_order_release);
  }

 private:
  std::atomic<bool> claimed_{false};
  std::atomic<bool> stopped_{false};
  std::atomic<bool> recorded_{false};
  Fault fault_{};  // written once by the call that claimed the stop, read after recorded_
};

// The one state of the client, shared by every translation unit of it.
inline State adapter_state;

inline bool adapter_stopped() noexcept {
  return adapter_state.stopped();
}

// What `failed` was before the state existed: reads as a bool, and `failed = true` stops the
// adapter (without a fault to record). It never goes back to false.
class Flag {
 public:
  explicit constexpr Flag(State& state) noexcept : state_(state) {
  }
  Flag(const Flag&) = delete;
  Flag& operator=(const Flag&) = delete;

  Flag& operator=(bool value) noexcept {
    if (value) {
      state_.stop();
    }
    return *this;
  }
  operator bool() const noexcept {
    return state_.stopped();
  }

 private:
  State& state_;
};

}  // namespace kcds::game_client::engine_stop
