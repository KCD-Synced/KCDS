// Which layers of a replica go back to their owner's clips when its reaction window closes
// (reaction_window.hpp). Inside the window the game animates the replica itself: it starts its
// reaction's clips on layers its owner drives, and it stops or clears others (the reaction's
// action ends the scopes it took). Neither reaches the owner, whose body kept its clips, so the
// owner sends nothing new for those layers and the replica would keep what the game left there:
// a player holding a basket (a script's tags l_shoppingBasket, the arm's hold on an overlay
// layer) stood on every other screen with the arm down after a push, the basket hanging by the
// hand, while their own screen still showed the hold.
#pragma once

#include <cstdint>

namespace kcds::runtime::combat {

// The base layer stays with the game: its owner's clip is a whole-body move (a swing, a hit),
// and playing it again replayed the swing after the exchange; the owner's next base clip follows
// soon anyway.
inline constexpr unsigned kFirstReturnedLayer = 1;
inline constexpr unsigned kReturnedLayers = 16;
// The game's clip flags for a looped clip and for one holding its last key: a pose that
// lasts until something ends it. A one-shot without them ends on its own, on the owner too.
inline constexpr std::uint32_t kLoopedClip = 2;
inline constexpr std::uint32_t kHeldLastKey = 4;

// What the game itself last did on one layer of the replica during its window: started a clip
// (clip, stopped false) or stopped or cleared the layer (stopped true). Nothing: clip -1, not
// stopped.
struct ReactionMark {
  int clip = -1;
  bool stopped = false;
};

// The owner's latest clip on the layer as the replica knows it, and the sequence the replica
// applied there (0: none yet).
struct OwnerLayer {
  std::uint64_t sequence = 0;
  int clip = -1;
  std::uint32_t flags = 0;
  std::uint64_t applied = 0;
};

// True when the layer is handed back: the replica plays the owner's current clip there again,
// blending from what the game left. A layer the owner does not drive stays with the game.
// - Started by the game: unless it is the owner's own clip (the game already plays it: the
//   attack's strike after a replayed swing would run twice).
// - Stopped by the game: when the owner's clip there is a held pose (looped or holding its last
//   key). An owner's layer that is empty, or a one-shot, stays as the game left it.
inline bool returns_to_owner(unsigned layer, const ReactionMark& mark, const OwnerLayer& owner) {
  if (layer < kFirstReturnedLayer || layer >= kReturnedLayers) {
    return false;
  }
  if (!owner.sequence || !owner.applied) {
    return false;
  }
  if (mark.stopped) {
    const bool held = (owner.flags & (kLoopedClip | kHeldLastKey)) != 0;
    return owner.clip >= 0 && held;
  }
  return mark.clip >= 0 && mark.clip != owner.clip;
}

}  // namespace kcds::runtime::combat
