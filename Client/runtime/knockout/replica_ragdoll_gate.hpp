// What becomes of the game's own ragdoll action when this game pushes it on a player's replica,
// and how long a replica may lie in the game's own fall while its owner stands.
//
// The owner's game decides whether a player lies. This game still runs its own reactions on a
// replica (a shot, a heavy blow, a landing) as on an NPC, and an NPC's reaction can lay the body
// down through the ragdoll action. For a replica whose owner is not down nothing ever got it up
// again: the native wake only follows its owner's knock-out, and a replica has no brain of its
// own to stand up. Other players saw it lie for good while its owner fought on.
#pragma once

#include <cstdint>
#include <optional>

namespace kcds::runtime::knockout {

enum class ReplicaRagdollPush {
  // The game lays the body down itself (its owner is knocked out, or fainted).
  LaidByGame,
  // A carry puts the knocked-out body down: it takes its presentation ragdoll instead.
  PutDown,
  // Its owner is not down: the action is kept off, the owner's own body says how it lies.
  OwnerStanding,
};

inline ReplicaRagdollPush replica_ragdoll_push(bool down, bool fainted, bool put_down) {
  if (!down) {
    return ReplicaRagdollPush::OwnerStanding;
  }
  if (fainted || !put_down) {
    return ReplicaRagdollPush::LaidByGame;
  }
  return ReplicaRagdollPush::PutDown;
}

// A replica in the game's own fall (its fallen restriction set, not unconscious) while its
// owner is known to stand. A short wait lets a knock-out's report arrive first: the owner's game
// can knock the body out a moment after this game's reaction laid it down.
class StrayFall {
 public:
  static constexpr std::uint64_t kWaitMs = 1500;

  // Each frame. True once when the body has lain long enough to be woken.
  bool update(std::uint64_t now_ms, bool owner_standing, bool fallen, bool unconscious) {
    if (!owner_standing || !fallen || unconscious) {
      since_.reset();
      return false;
    }
    if (!since_) {
      since_ = now_ms;
      return false;
    }
    if (now_ms - *since_ < kWaitMs) {
      return false;
    }
    since_.reset();
    return true;
  }

  void clear() {
    since_.reset();
  }

 private:
  std::optional<std::uint64_t> since_;
};

}  // namespace kcds::runtime::knockout
