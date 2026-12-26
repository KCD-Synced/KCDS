// The discovery state of World Architect's custom maps, apart from the game: portable, so a test
// can drive it without WHGame.dll.
//
// A map goes through explicit steps, never backwards:
//
//   Pending     its files are on this PC, its marker pack is not mounted yet;
//   Mounted     the marker pack is open and the level pack hook is on, the level system has not
//               scanned its levels again yet;
//   Discovered  the level system scanned again and lists it (the only state that is ready);
//   Failed      a step failed `max_attempts` times in a row (terminal, the owner logs it).
//
// A failing step stays in its state and is tried again, counted per state; the counter starts at 0
// in every state. A map is never ready before its rescan succeeded.
//
// Not thread safe: the owner holds its own lock.
#pragma once

#include <map>
#include <string>
#include <vector>

namespace kcds::runtime::maps::custom_state {

enum class Phase { Unknown, Pending, Mounted, Discovered, Failed };

class MapStates {
 public:
  static constexpr unsigned kDefaultMaxAttempts = 5;

  explicit MapStates(unsigned max_attempts = kDefaultMaxAttempts)
      : max_attempts_(max_attempts == 0 ? 1 : max_attempts) {
  }

  // A map's files came (or the map was found at startup): Pending when it was not known; true then.
  // Any other state stays (a second arrival changes nothing).
  bool arrive(const std::string& level) {
    return entries_.emplace(level, Entry{}).second;
  }

  Phase phase(const std::string& level) const {
    const auto at = entries_.find(level);
    return at == entries_.end() ? Phase::Unknown : at->second.phase;
  }

  // Failed attempts of the map's current state.
  unsigned attempts(const std::string& level) const {
    const auto at = entries_.find(level);
    return at == entries_.end() ? 0 : at->second.attempts;
  }

  // Ready: the level system lists it.
  bool discovered(const std::string& level) const {
    return phase(level) == Phase::Discovered;
  }

  // The maps in a state, sorted by name.
  std::vector<std::string> in_phase(Phase wanted) const {
    std::vector<std::string> out;
    for (const auto& entry : entries_) {
      if (entry.second.phase == wanted) {
        out.push_back(entry.first);
      }
    }
    return out;
  }

  // The marker pack of those Pending maps was mounted (ok) or not. Returns the maps that failed
  // for good by this call.
  std::vector<std::string> mount_result(const std::vector<std::string>& levels, bool ok) {
    std::vector<std::string> failed;
    for (const std::string& level : levels) {
      const auto at = entries_.find(level);
      if (at == entries_.end() || at->second.phase != Phase::Pending) {
        continue;
      }
      if (ok) {
        at->second = Entry{Phase::Mounted, 0};
      } else if (fail(at->second)) {
        failed.push_back(level);
      }
    }
    return failed;
  }

  // The level system's rescan (one for every Mounted map) succeeded or not. Returns the maps that
  // failed for good by this call.
  std::vector<std::string> rescan_result(bool ok) {
    std::vector<std::string> failed;
    for (auto& entry : entries_) {
      if (entry.second.phase != Phase::Mounted) {
        continue;
      }
      if (ok) {
        entry.second = Entry{Phase::Discovered, 0};
      } else if (fail(entry.second)) {
        failed.push_back(entry.first);
      }
    }
    return failed;
  }

  // Maps mounted at startup, before the game's own scan of its levels (it lists them, no rescan):
  // Discovered when the marker pack was mounted; else Pending, for the frame to try again.
  void startup_result(const std::vector<std::string>& levels, bool ok) {
    for (const std::string& level : levels) {
      arrive(level);
    }
    const std::vector<std::string> failed = mount_result(levels, ok);
    (void)failed;
    if (ok) {
      for (const std::string& level : levels) {
        const auto at = entries_.find(level);
        if (at != entries_.end() && at->second.phase == Phase::Mounted) {
          at->second = Entry{Phase::Discovered, 0};
        }
      }
    }
  }

  unsigned max_attempts() const {
    return max_attempts_;
  }

 private:
  struct Entry {
    Phase phase = Phase::Pending;
    unsigned attempts = 0;
  };

  // One more failed attempt; true when it was the last.
  bool fail(Entry& entry) const {
    ++entry.attempts;
    if (entry.attempts >= max_attempts_) {
      entry.phase = Phase::Failed;
      return true;
    }
    return false;
  }

  unsigned max_attempts_;
  std::map<std::string, Entry> entries_;
};

}  // namespace kcds::runtime::maps::custom_state
