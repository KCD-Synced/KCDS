// Whether the game draws a part of its own HUD now (Hud.isShown and the nativeHudShown event of
// Client/resources/hud.cjs), so a resource's own HUD beside it (a needs bar on the health and
// stamina frame) can come and go with it without asking the game.
//
// The game hides its HUD parts itself: HUD.xml lists the clips it switches "from code" (Compass,
// Stats and the others), which it hides for an interaction's camera, and the adaptive HUD fades
// them out. Resources hide them too (Hud.setHudPart). A part counts as shown while the HUD element
// shows and every clip from the movie's _root down to the part is visible and not faded out, as
// the player sees it. The engine thread looks every frame, straight at the movie; the network
// thread tells the runtime what changed.
//
// The photo mode (F1) is told the same way, as the part "photoMode": the HUD element itself stays
// shown under it, so a resource could not tell it from an interaction that hides the same clips.
#pragma once

#include <array>
#include <cstddef>
#include <vector>

namespace kcds::runtime::hud::parts_shown {

// The parts a resource can ask about: the whole HUD, the health and stamina frame at the bottom
// (Hud.rect's 'vitals') and the compass at the top, looked at in the HUD's movie, and the photo
// mode, which its manager tells.
constexpr std::size_t kMoviePartCount = 3;
constexpr std::size_t kPhotoMode = kMoviePartCount;
constexpr std::size_t kPartCount = kMoviePartCount + 1;
constexpr const char* kPartNames[kPartCount] = {"hud", "vitals", "compass", "photoMode"};

// One clip on the way down to a part: its own visibility and alpha (0 to 1).
struct ClipSeen {
  bool visible = false;
  double alpha = 0.0;
};

// At or under this alpha a part is faded out: a clip's alpha carries to its children, and the
// adaptive HUD fades its parts all the way to 0.
constexpr double kFadedOut = 0.01;

// Whether a part is drawn: its element shows and all `depth` clips on the way down (_root first)
// were found, are visible and together are not faded out.
inline bool drawn(bool element_shown, const std::vector<ClipSeen>& clips, std::size_t depth) {
  if (!element_shown || clips.size() != depth) {
    return false;
  }
  double alpha = 1.0;
  for (const ClipSeen& clip : clips) {
    if (!clip.visible) {
      return false;
    }
    alpha *= clip.alpha;
  }
  return alpha > kFadedOut;
}

using Shown = std::array<bool, kPartCount>;

struct Change {
  std::size_t part = 0;
  bool shown = false;
};

// The parts as the engine thread last saw them against what the runtime was told. Not thread
// safe: the caller holds a lock around it.
class Report {
 public:
  // Engine thread: this frame's look.
  void see(const Shown& now) {
    now_ = now;
  }

  // Network thread: the parts the runtime has not heard of as they are now, every part when it
  // heard of none yet (a new session), and marks them told.
  std::vector<Change> take() {
    std::vector<Change> changes;
    for (std::size_t part = 0; part < kPartCount; ++part) {
      if (!told_any_ || now_[part] != told_[part]) {
        changes.push_back(Change{part, now_[part]});
      }
    }
    told_ = now_;
    told_any_ = true;
    return changes;
  }

  // The runtime is new or missed a message: it hears of every part again on the next take.
  void forget() {
    told_any_ = false;
  }

 private:
  Shown now_{};
  Shown told_{};
  bool told_any_ = false;
};

}  // namespace kcds::runtime::hud::parts_shown
