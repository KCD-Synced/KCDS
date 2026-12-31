// Turns for the client's regular looks through the loaded level.
//
// Several features look through the level every half second to two seconds: the doors, the graves,
// the tools at the player's hands, the chests still missing, the level edits' objects. One such
// look walks every entity of the level or searches its objects, several milliseconds in a town.
// Two that fall due in the same frame stay together from then on, since their periods are the same
// or multiples of each other, and that frame is as long as all of them. So each one that is due
// takes a turn first: one look a frame, the others in the next frames in the order they asked.
//
// Engine thread only. Portable: the unit test builds it.
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace kcds::runtime::level_checks {

enum class Check : std::uint8_t { Doors, Graves, HandTools, Chests, Fireplaces, LevelEdits };

class Turns {
 public:
  // A new frame: its look is free again. A check that waits but did not ask in the last frame (its
  // world was left) holds nobody up.
  void begin_frame() {
    waiting_.erase(std::remove_if(waiting_.begin(), waiting_.end(),
                                  [this](Check check) { return !contains(asked_, check); }),
                   waiting_.end());
    asked_.clear();
    taken_ = false;
  }

  // Whether this check, which is due, may look in this frame. Refused, it asks again the next
  // frame, where the one that has waited longest goes first.
  bool take(Check check) {
    asked_.push_back(check);
    const bool first = waiting_.empty() || waiting_.front() == check;
    if (taken_ || !first) {
      if (!contains(waiting_, check)) {
        waiting_.push_back(check);
      }
      return false;
    }
    if (!waiting_.empty()) {
      waiting_.erase(waiting_.begin());
    }
    taken_ = true;
    return true;
  }

 private:
  static bool contains(const std::vector<Check>& checks, Check check) {
    return std::find(checks.begin(), checks.end(), check) != checks.end();
  }

  std::vector<Check> waiting_;
  std::vector<Check> asked_;
  bool taken_ = false;
};

// The frame's turns, shared by the features (core/frame.cpp begins each frame).
inline Turns& turns() {
  static Turns shared;
  return shared;
}

}  // namespace kcds::runtime::level_checks
