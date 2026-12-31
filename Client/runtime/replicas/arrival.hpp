// When the body just made of a player who came near is drawn for the first time.
//
// The game builds a player's body with a look of its own and changes its skins over the next
// frames: it goes on drawing the old ones until the new ones are loaded. Drawn from its first
// frame, a player who came near stood there in somebody else's body and clothes for a moment. So
// the body is hidden until its owner's look is on it and its skins have stayed the same for a
// while.
#pragma once

#include <cstdint>

namespace kcds::runtime::replicas {

// What a body's skins are in one frame.
struct ArrivingSkins {
  // The owner's outfit and body parts were put on.
  bool dressed = false;
  // The body has skins, each can be drawn and none is being taken off.
  bool ready = false;
  // Another number whenever a skin came, went or was exchanged.
  std::uint64_t signature = 0;
};

class Arrival {
 public:
  // How long the skins stay the same before the body is drawn. The game starts to exchange them a
  // few frames after it was asked to, so without an exchange seen the wait is longer.
  static constexpr std::uint64_t kStillMs = 150;
  static constexpr std::uint64_t kStillUnchangedMs = 500;
  // A body is drawn after this long whatever its skins do.
  static constexpr std::uint64_t kLongestMs = 3000;

  bool shown() const {
    return shown_;
  }

  // Whether the longest wait ended before the look was complete.
  bool gave_up() const {
    return gave_up_;
  }

  // How long the body has been waiting, or waited.
  std::uint64_t waited_ms() const {
    return waited_ms_;
  }

  // Every frame since the body was made; returns whether it is drawn, for good once it is.
  bool update(const ArrivingSkins& skins, std::uint64_t now_ms) {
    if (shown_) {
      return true;
    }
    if (!started_) {
      started_ = true;
      made_at_ = now_ms;
      still_since_ = now_ms;
      signature_ = skins.signature;
    }
    waited_ms_ = now_ms - made_at_;
    const bool exchanged = skins.signature != signature_;
    signature_ = skins.signature;
    if (exchanged && skins.dressed) {
      exchanged_ = true;
    }
    if (exchanged || !skins.dressed || !skins.ready) {
      still_since_ = now_ms;
    } else if (now_ms - still_since_ >= (exchanged_ ? kStillMs : kStillUnchangedMs)) {
      shown_ = true;
    }
    if (!shown_ && waited_ms_ >= kLongestMs) {
      shown_ = true;
      gave_up_ = true;
    }
    return shown_;
  }

 private:
  bool started_ = false;
  bool shown_ = false;
  bool gave_up_ = false;
  bool exchanged_ = false;
  std::uint64_t made_at_ = 0;
  std::uint64_t still_since_ = 0;
  std::uint64_t waited_ms_ = 0;
  std::uint64_t signature_ = 0;
};

}  // namespace kcds::runtime::replicas
