// The hint keys read from the keyboard while the game's "player" action map is off.
//
// A request with lockRotation (camera/free_look.hpp) turns the action map "player" off, so that
// nothing turns or moves the body. That map includes "interaction" and "movement", the maps of
// E (use), X (use_horse, call), F, R and Space: their presses never reached the player input, and
// a script's hint on them (ActionHint, ActionMenu) never fired, though the HUD drew it. Meanwhile
// the keys bound to those controls are read here, as the script action key always is, and their
// presses and releases go to the hints as the game's own would. The game's actions on the keys
// stay off: the map is still off.
//
// Pure: no engine, no Windows.
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace kcds::runtime::action_hints {

// One key's change: its hint key, and down (a press) or up (a release).
struct HeldKeyEdge {
  std::string key;
  bool down = false;
};

// The keys' states between frames. A key already down when the map went off, or seen for the first
// time, is no press: its press was the game's (or came before the hint). When the map comes back
// on, the keys down then are handed back (forgotten) so the game's next press is a press again.
class HeldMapKeys {
 public:
  // One frame: `held` whether the map is off now, `now` each polled key and whether it is down.
  // The changes since the last frame, in key order.
  std::vector<HeldKeyEdge> poll(bool held, const std::map<std::string, bool>& now) {
    std::vector<HeldKeyEdge> edges;
    if (!held) {
      forgotten_.clear();
      for (const auto& [key, down] : down_) {
        if (down) {
          forgotten_.push_back(key);
        }
      }
      down_.clear();
      active_ = false;
      return edges;
    }
    forgotten_.clear();
    if (!active_) {
      active_ = true;
      down_ = now;
      return edges;
    }
    for (const auto& [key, down] : now) {
      const auto found = down_.find(key);
      if (found == down_.end()) {
        down_.emplace(key, down);
        continue;
      }
      if (found->second != down) {
        found->second = down;
        edges.push_back(HeldKeyEdge{key, down});
      }
    }
    return edges;
  }

  // The keys that were down when the map came back on (the last poll with held false).
  const std::vector<std::string>& forgotten() const {
    return forgotten_;
  }

  bool active() const {
    return active_;
  }

 private:
  bool active_ = false;
  std::map<std::string, bool> down_;
  std::vector<std::string> forgotten_;
};

}  // namespace kcds::runtime::action_hints
