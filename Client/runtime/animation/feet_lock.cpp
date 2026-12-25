// Windows before the rest (the console's slot).
#include "../core/client_internal.hpp"

#include "feet_lock.hpp"

#include <chrono>
#include <optional>
#include <unordered_map>

#include "../core/log.hpp"
#include "../core/natives.hpp"
#include "feet_lock_holds.hpp"

namespace kcds::runtime::animation::feet_lock {
namespace {

constexpr const char* kLockFeet = "ca_LockFeetWithIK";
using GetCVar = void*(__fastcall*)(void* console, const char* name);
using CVarGetInt = int(__fastcall*)(void* cvar);
using CVarSetInt = void(__fastcall*)(void* cvar, int value);
constexpr std::size_t kConsoleGetCVar = 23;
constexpr std::size_t kCVarGetInt = 2;
constexpr std::size_t kCVarSetInt = 7;

using Clock = std::chrono::steady_clock;
// A clip blends out over a quarter of a second after it ends or is stopped (kClipBlendOut): the
// lock stays off that much longer, so the legs blend back to the body's own instead of the feet
// jumping to where the idle stands the moment the clip lets go.
constexpr auto kLinger = std::chrono::milliseconds(400);

Holds holds;
Clock::time_point local_until{};
// The replicas playing a whole-body clip, until when each holds the lock off.
std::unordered_map<std::uint32_t, Clock::time_point> replicas;

// The game's cvars live as long as its console: looked up once.
void* lock_cvar() {
  static void* cvar = nullptr;
  if (!cvar) {
    void* console = game_client::console_slot ? *game_client::console_slot : nullptr;
    cvar = console ? game_client::slot<GetCVar>(console, kConsoleGetCVar)(console, kLockFeet)
                   : nullptr;
  }
  return cvar;
}

void apply(const std::optional<int>& value, void* cvar, const char* why) {
  if (!value) {
    return;
  }
  game_client::slot<CVarSetInt>(cvar, kCVarSetInt)(cvar, *value);
  game_client::log("ANIMATION feet lock %s (%s=%d, holders %u)", why, kLockFeet,
                   game_client::slot<CVarGetInt>(cvar, kCVarGetInt)(cvar), holds.holders);
}

}  // namespace

void hold(std::uint32_t holder, bool free) {
  // Nothing to change while nobody holds it and this one does not want it.
  if (!free && (holds.holders & holder) == 0) {
    return;
  }
  void* cvar = lock_cvar();
  if (!cvar) {
    return;
  }
  const int current = game_client::slot<CVarGetInt>(cvar, kCVarGetInt)(cvar);
  // The update first: the label tells what it did (argument order is not fixed).
  const std::optional<int> value = holds.update(holder, free, current);
  apply(value, cvar, holds.holders ? "off" : "back");
}

void hold_local_clip(bool playing) {
  const auto now = Clock::now();
  if (playing) {
    local_until = now + kLinger;
  }
  hold(kLocalClip, now < local_until);
}

void hold_replica(std::uint32_t player, bool playing) {
  const auto now = Clock::now();
  if (playing) {
    replicas[player] = now + kLinger;
  } else {
    const auto found = replicas.find(player);
    if (found == replicas.end()) {
      return;
    }
    if (now >= found->second) {
      replicas.erase(found);
    }
  }
  hold(kReplicaClips, !replicas.empty());
}

void forget_replica(std::uint32_t player) {
  if (replicas.erase(player) != 0) {
    hold(kReplicaClips, !replicas.empty());
  }
}

void reset() {
  replicas.clear();
  local_until = {};
  if (holds.holders == 0) {
    return;
  }
  void* cvar = lock_cvar();
  if (!cvar) {
    holds = {};
    return;
  }
  const int current = game_client::slot<CVarGetInt>(cvar, kCVarGetInt)(cvar);
  apply(holds.release_all(current), cvar, "back");
}

}  // namespace kcds::runtime::animation::feet_lock
