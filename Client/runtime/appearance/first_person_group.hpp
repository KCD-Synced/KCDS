// When the game's FirstPersonView group on the player's own head is turned off and on again
// (first_person_head.hpp). The game turns it on, on each head part it makes: a body rebuilt with
// another look while the camera is away from the head brings parts with the group on again, so it
// is turned off once for each set of head parts. The game changes a body's parts over several
// frames, in some of which the body has no head: the group is only turned on a finished body. Pure.
#pragma once

#include <utility>
#include <vector>

namespace kcds::runtime::appearance::first_person_head {

enum class GroupTurn { None, Off, On };

// The frames a body's head parts stay the same before the body counts as finished.
constexpr int kSettledFrames = 30;

class FirstPersonGroup {
 public:
  // What to do with the group this frame. `parts` are the body's head parts now, `first_person` the
  // actor's own flag and `head_hidden` whether the view hides the head.
  GroupTurn next(void* actor, const std::vector<void*>& parts, bool first_person,
                 bool head_hidden) {
    if (actor_ != actor || !first_person) {
      off_ = false;
    }
    const bool finished = settled(actor, parts);
    if (!first_person || !finished) {
      return GroupTurn::None;
    }
    if (head_hidden) {
      if (!off_) {
        return GroupTurn::None;
      }
      off_ = false;
      return GroupTurn::On;
    }
    if (off_ && off_parts_ == parts) {
      return GroupTurn::None;
    }
    off_ = true;
    off_parts_ = parts;
    return GroupTurn::Off;
  }

  // The head parts after the group was turned off: should the turn itself have made new ones, they
  // are not taken for a rebuilt body.
  void turned_off(std::vector<void*> parts) {
    off_parts_ = std::move(parts);
  }

 private:
  // Whether the body has a head and its parts have been the same for long enough.
  bool settled(void* actor, const std::vector<void*>& parts) {
    if (actor_ != actor || parts_ != parts) {
      actor_ = actor;
      parts_ = parts;
      same_frames_ = 0;
    } else if (same_frames_ < kSettledFrames) {
      ++same_frames_;
    }
    return !parts.empty() && same_frames_ >= kSettledFrames;
  }

  // The actor and its head parts last frame, and the frames they have been the same.
  void* actor_ = nullptr;
  std::vector<void*> parts_;
  int same_frames_ = 0;
  // Whether the actor's group is off, and the head parts it had then.
  bool off_ = false;
  std::vector<void*> off_parts_;
};

}  // namespace kcds::runtime::appearance::first_person_head
