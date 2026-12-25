// Who holds the game's feet lock off (animation/feet_lock.hpp), and what the cvar
// ca_LockFeetWithIK is to be set to. Pure logic, no game calls.
#pragma once

#include <cstdint>
#include <optional>

namespace kcds::runtime::animation::feet_lock {

struct Holds {
  // One bit per holder that wants the feet free.
  std::uint32_t holders = 0;
  // The lock's value before the first holder took it off, to give back when the last lets go.
  std::optional<int> before;

  // A holder wants the feet free or not; `current` is the cvar's value now. The value to set the
  // cvar to, or none to leave it. A value something else set while the feet are held free (the
  // studio's Leave gives back the value it found) is taken as the one to give back, and the lock
  // is off again. When the last holder lets go the value before comes back, unless something
  // else set the cvar meanwhile (it is no longer the 0 set here): that value stays.
  std::optional<int> update(std::uint32_t holder, bool free, int current) {
    const std::uint32_t now = free ? (holders | holder) : (holders & ~holder);
    if (now != 0) {
      if (holders == 0 || current != 0) {
        before = current;
      }
      holders = now;
      return current != 0 ? std::optional<int>(0) : std::nullopt;
    }
    return release_all(current);
  }

  // Every holder lets go (the world went away).
  std::optional<int> release_all(int current) {
    const bool held = holders != 0;
    holders = 0;
    const std::optional<int> value = before;
    before.reset();
    if (held && current == 0 && value && *value != 0) {
      return value;
    }
    return std::nullopt;
  }
};

}  // namespace kcds::runtime::animation::feet_lock
