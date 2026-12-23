// The game's feet lock, held off while something should move a body's legs itself.
//
// The game locks the feet with IK whenever a layer above the base one plays anything
// (ca_LockFeetWithIK, WHGame "If this is set to 1, then we lock the feet to prevent sliding
// when additive animations are used"): CSkeletonAnim's command buffer stores the feet after
// layer 0 (the skeleton pose's CFeetPoseStore) and puts them back with the legs' IK after the
// other layers (CFeetPoseRestore), when the cvar is set, layer 0 plays and any layer above has a
// clip (WHGame 0x180842fc1). A clip played by name on the script clip layer 12
// (Player.playAnimation { clip }) is such a layer: on a man's body, whose male.chrparams names
// the legs' IK limbs LftLeg01 / RgtLeg01 down to the toes, the feet stayed where the idle on
// layer 0 stands while the upper body danced (0.000 m of foot movement in every one of 44 clips).
// A woman's body played the whole clip (kcds_player_female.chrparams has the female IK, whose
// leg limbs end at the foot instead: most likely the reason the lock does not hold her feet).
// The pose animations' additive keys met the same lock.
//
// So the lock is off on this client while any body here plays such a thing: the local player's
// whole-body clip, a replica's, a pose animation that turns the legs. The cvar is the game's,
// one for every character: while it is off, the game's own bodies' upper layers do not pin
// their feet either. The game's value comes back once nothing holds it off (a value something
// else set meanwhile stays: feet_lock_holds.hpp).
//
// Engine thread.
#pragma once

#include <cstdint>

namespace kcds::runtime::animation::feet_lock {

// The holders, one bit each.
inline constexpr std::uint32_t kPoseAnimations = 1u << 0;
inline constexpr std::uint32_t kLocalClip = 1u << 1;
inline constexpr std::uint32_t kReplicaClips = 1u << 2;

// A holder wants the feet free (the lock off) or lets go. Cheap to call every frame.
void hold(std::uint32_t holder, bool free);

// Every frame: whether the local player's body plays a whole-body clip on its script clip layer
// (player_animation::full_body_clip_running). Holds kLocalClip, a moment longer after the clip
// ends while it blends out.
void hold_local_clip(bool playing);

// Every frame for a replica (its owner's network id): whether it plays a whole-body clip on its
// script clip layer. Any replica that does holds kReplicaClips (as hold_local_clip, a moment
// longer after its clip ends).
void hold_replica(std::uint32_t player, bool playing);

// A replica went away: its hold let go at once.
void forget_replica(std::uint32_t player);

// Out of a world: every hold let go, the game's value back.
void reset();

}  // namespace kcds::runtime::animation::feet_lock
