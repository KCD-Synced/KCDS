// The money pouch and the bag that are part of a garment's own model, WHGame 1.5.5.
//
// Some clothes (a woman's dress with a belt, a coat) have a pouch or a bag in their skin, in the
// clothing hiding groups Pouch and Bag. The game shows or hides them by what is in the wearer's
// inventory. A replica's inventory holds only the clothes and weapons its owner wears, so the
// game can't know there what the owner carries, and after either player joined again a replica
// showed a pouch or a bag its owner did not.
//
// The owner publishes the state its game gave the two groups (the NetworkPlayer field
// "wornBags"), and every other client gives its replica the same through the game's own setters.
// The groups belong to the actor (actor + 2568), which keeps the last state of each: the bag's
// at actor + 2578, the pouch's at actor + 2590. A setter also tells the actor's body, and a new
// actor's states are 0 before its body was told any, so equal states do not mean an equal body:
// a replica is told once for every body it gets, and again when a state changes.
//
// Engine thread only.
#pragma once

#include <cstdint>

namespace kcds::runtime::appearance::worn_bags {

using Logger = void (*)(const char* format, ...);
// The game's setter of one group: (actor + 2568, its state).
using SetGroup = void (*)(void* groups, bool state);

// False when a setter is missing; the replicas then keep what the game gave them.
bool install(SetGroup set_pouch, SetGroup set_bag, Logger logger);

// The "wornBags" field of an actor; 0 without one.
std::int64_t capture(const void* actor);

// Keeps the replica of player, drawn as the given character instance, in its owner's state; a
// field of 0 (not reported yet) leaves it as it is.
void apply(std::uint32_t player, void* actor, const void* character, std::int64_t field);

// The replica of player is gone.
void forget(std::uint32_t player);

}  // namespace kcds::runtime::appearance::worn_bags
