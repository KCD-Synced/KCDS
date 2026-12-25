// When the arms carry may start a carry, or take away an item it laid, while the game's own carry
// action (C_ActorActionCarryItem) may still be at work on the actor.
//
// The game's carry action keeps the item it carries by handle and looks it up while it takes it up,
// lets it go and ends: an item taken out of the world under a live action is read after it went
// (the take-up's end reads the item it is taking up). Its clips call back into the action by a
// plain pointer (the put-down clip's end lets go and ends it): a second carry action started on
// the actor while the first is still putting down replaces the first, whose clip then calls back
// into an action that is gone. So a new carry starts only on an actor with no carry action left,
// and an item laid for a carry is taken away only once no carry action holds it.
//
// Pure decisions on what the game shows; carry_items.cpp reads it and acts.
#ifndef KCDS_RUNTIME_CARRY_CARRY_GUARD_HPP
#define KCDS_RUNTIME_CARRY_CARRY_GUARD_HPP

#include <cstdint>

namespace kcds::runtime::carry {

// The phases of the game's carry action (its + 144).
inline constexpr std::uint8_t kPhaseNew = 0;
inline constexpr std::uint8_t kPhaseTakingUp = 1;
inline constexpr std::uint8_t kPhaseRestored = 2;
inline constexpr std::uint8_t kPhaseCarried = 3;
inline constexpr std::uint8_t kPhasePuttingDown = 4;
inline constexpr std::uint8_t kPhasePutDown = 5;

// The carry action an actor has, as the game shows it: none, or its phase and its item's handle.
struct RunningCarry {
  bool exists = false;
  std::uint8_t phase = kPhaseNew;
  std::uint64_t item = 0;
};

// Whether a new carry may start on the actor: only once no carry action is left on it, not even
// one that has put its item down and still plays its put-down clip.
inline bool may_start(const RunningCarry& running) {
  return !running.exists;
}

// What to do with an item laid for a carry that is to go.
enum class Release {
  // Nothing holds it: it may be taken out of the world now.
  TakeAway,
  // A carry action still holds it: let it go at once first (the game's own end of the put-down,
  // which ends the action and clears its clip's callbacks), then take it away once the action is
  // gone.
  LetGoFirst,
  // A carry action still holds it and is not to be let go (the local player's own carry, which
  // the game ends itself): wait for it to be gone.
  Wait,
};

// `let_go`: whether this module may end the carry that holds the item (a replica's, whose owner's
// carry is over) or must wait for it (the local player's own).
inline Release release_step(const RunningCarry& running, std::uint64_t item, bool let_go) {
  if (!running.exists || item == 0 || running.item != item) {
    return Release::TakeAway;
  }
  if (let_go && running.phase >= kPhaseTakingUp && running.phase <= kPhasePutDown) {
    return Release::LetGoFirst;
  }
  return Release::Wait;
}

// Whether a carry action holds an item (by handle) at all, in any phase.
inline bool holds(const RunningCarry& running, std::uint64_t item) {
  return running.exists && item != 0 && running.item == item;
}

}  // namespace kcds::runtime::carry

#endif  // KCDS_RUNTIME_CARRY_CARRY_GUARD_HPP
