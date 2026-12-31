// The visibility the HUD's clips get back once nothing holds them any more (resource_hud.cpp).
//
// A held clip is set to the held visibility every frame, and gets back the one the game wants for
// it on release. The game tells its HUD of a change once: while a clip is held hidden, a show the
// game makes is seen for one frame and overwritten. A clip the game had hidden for a moment when
// the hold began (its own HUD switch around a fight's paired animation or a camera of its own) and
// showed again during it would come back hidden for good. So before a held clip is set again its
// visibility is read: when it is no longer the held one, the game changed it, and that is what the
// clip gets back.
#pragma once

#include <map>
#include <optional>
#include <string>

namespace kcds::runtime::hud {

class HeldClips {
 public:
  // The clip is held at `held` this frame and showed as `seen` before it is set.
  void hold(const std::string& clip, bool seen, bool held) {
    const auto found = clips_.find(clip);
    if (found == clips_.end()) {
      clips_[clip] = Clip{seen, held};
      return;
    }
    if (seen != found->second.held) {
      found->second.wanted = seen;
    }
    found->second.held = held;
  }

  // The hold ends and the clip showed as `seen` (nothing when the HUD does not tell): the
  // visibility it gets back, nothing for a clip that was not held.
  std::optional<bool> release(const std::string& clip, std::optional<bool> seen) {
    const auto found = clips_.find(clip);
    if (found == clips_.end()) {
      return std::nullopt;
    }
    const bool changed = seen && *seen != found->second.held;
    const bool wanted = changed ? *seen : found->second.wanted;
    clips_.erase(found);
    return wanted;
  }

  // The clip gets `visible` back whatever the game showed of it so far.
  void settle(const std::string& clip, bool visible) {
    const auto found = clips_.find(clip);
    if (found != clips_.end()) {
      found->second.wanted = visible;
    }
  }

  bool holds(const std::string& clip) const {
    return clips_.count(clip) != 0;
  }

  void clear() {
    clips_.clear();
  }

 private:
  struct Clip {
    // What the game wants for the clip, as far as it was seen.
    bool wanted = false;
    // What it was set to last.
    bool held = false;
  };
  std::map<std::string, Clip> clips_;
};

}  // namespace kcds::runtime::hud
