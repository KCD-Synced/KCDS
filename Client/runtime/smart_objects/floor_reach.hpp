// A smart object a script placed is used only from its own floor (WHGame 1.5.5).
//
// The player's interactor gathers what stands around the player in a box (beds, benches, doors),
// casts a ray from the eyes at each one and keeps what that ray reaches, and of those the one whose
// priority is best is what the use key does. A bed's triggers (BedTrigger) have
// InteractorPriorityOverride 1, better than a door's, so a bed the ray reached through a floor of
// a building a script built won over the door in front of the player: the use key put them into
// the bed one storey up.
//
// Every candidate the interactor offers or uses goes through its usable check (interactor,
// candidate, category; the candidate's entity id first), which asks the entity's script
// (IsUsable). Hooked: an entity of a smart object a script placed (its EntityGuid carries the tag
// of smart_object_guid) is not usable while it stands on another floor than the player's feet, so
// the interactor passes over it and the door wins. The level's own smart objects are left to the
// game. Engine thread.
#pragma once

#include <cstdint>

namespace kcds::runtime::smart_objects::floors {

using Logger = void (*)(const char* format, ...);

// How far a smart object's entity may stand above the player's feet (a bed's or a bench's trigger
// is a little above its floor, a shelf up to head height) and below them (a step down) and still
// be on the player's floor. A storey is higher than either.
constexpr float kMostAbove = 2.2f;
constexpr float kMostBelow = 1.0f;

// Whether an entity at height `entity_z` is on another floor than feet at `feet_z`.
constexpr bool on_other_floor(float feet_z, float entity_z) {
  return entity_z - feet_z > kMostAbove || feet_z - entity_z > kMostBelow;
}

struct Natives {
  void* usable = nullptr;                        // the interactor's usable check, hooked
  void* (*entity)(std::uint32_t id) = nullptr;   // the entity of an id, null when there is none
  bool (*placed)(std::uint64_t guid) = nullptr;  // whether an EntityGuid is a placed smart object's
  bool (*feet)(float position[3]) = nullptr;     // the local player's feet, false without a body
  void (*position)(void* entity, float out[3]) = nullptr;  // an entity's world position
};

// False when a native is missing or the hook fails: such smart objects are then used from
// anywhere the game allows.
bool install(const Natives& natives, Logger logger);

// Whether entity `id` is one of a placed smart object's (a script's bench, bed or chair). False
// before install. Engine thread.
bool placed_entity(std::uint32_t id);

// A world is left: the refusals already logged may be logged again.
void reset();

}  // namespace kcds::runtime::smart_objects::floors
