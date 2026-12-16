#pragma once

#include <cstdint>
#include <unordered_map>

namespace kcds::runtime::combat {

// How long a replayed attack press counts as held without its release: a release that never
// arrives (the owner left, or its game dropped the input) does not keep the replica attacking.
inline constexpr std::uint64_t kHeldAttackPressMs = 2000;

// The other players whose replica got its owner's attack press here and not yet the release.
// Between the two the owner's game is making an attack outside any clinch: its clinch request,
// sent during the press, starts its own clinch only when this client's accept arrives, after
// that attack. Started here at once, the clinch took the release that follows, and the game
// made a clinch move of it that the owner never made, pulling the local player into it.
// Engine thread.
class HeldAttackPresses {
 public:
  void press(std::uint32_t source, std::uint64_t now) {
    pressed_[source] = now;
  }

  void release(std::uint32_t source) {
    pressed_.erase(source);
  }

  bool held(std::uint32_t source, std::uint64_t now) const {
    const auto found = pressed_.find(source);
    return found != pressed_.end() && now - found->second <= kHeldAttackPressMs;
  }

  void forget(std::uint32_t source) {
    pressed_.erase(source);
  }

  void clear() {
    pressed_.clear();
  }

 private:
  std::unordered_map<std::uint32_t, std::uint64_t> pressed_;
};

}  // namespace kcds::runtime::combat
