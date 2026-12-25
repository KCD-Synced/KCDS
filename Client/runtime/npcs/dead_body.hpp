// A dead NPC's body that comes back: laid out dead again.
//
// A game screen (the inventory, the map) hides the NPCs near the player and can take their
// characters away; when the screen closes the body is shown again with a new character and
// skeleton. That new character stands in its default pose: the game's own death and the ragdoll
// profile a replica was given went with the old one, and the pose laid out once was the old
// ragdoll's (live: a killed dog stood upright on its simulator's screen after the inventory was
// opened and closed there, its server health 0). The same holds for any other way the body comes
// back. Such a body is made a ragdoll again and given the pose its simulator reported, on the
// simulator as on every replica.
//
// Making it a ragdoll anew takes two steps, one tick apart: the "alive" physics profile, then
// "ragdoll". The game's ragdollize (the actor's physics profile switch to ragdoll or sleep) does
// nothing while the actor counts as a ragdoll already, and the actor kept that from its death (or
// from when this game made it) while its character was replaced: asked for "ragdoll" or "sleep"
// again, the profile changed but the new, standing character was not made a ragdoll (live: its
// joints stayed 0.8 m from the physics parts the pose was laid on, three tries). The switch to
// "alive" from a ragdoll profile is the only one that lets the actor stop counting as a ragdoll
// (the game's unragdollize); from "alive" the switch to "ragdoll" makes the body a ragdoll as it
// does for a body this game makes dead, which lay (0.02 m).
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string_view>

#include "../riding/ragdoll_pose.hpp"

namespace kcds::runtime::npcs::dead_body {

// What a dead body that came back does this tick.
enum class LayOutStep {
  None,
  // The "alive" profile: the actor stops counting as a ragdoll.
  Unragdoll,
  // The "ragdoll" profile, the tick after: the new character is made a ragdoll.
  Ragdoll,
};

// `ragdoll_next`: it was given "alive" on an earlier tick; `pending`: it came back (or its check
// failed) and is to be laid out again; `ready`: can_lay_out_again's body conditions hold.
inline LayOutStep lay_out_step(bool ragdoll_next, bool pending, bool ready) {
  if (!ready) {
    return LayOutStep::None;
  }
  if (ragdoll_next) {
    return LayOutStep::Ragdoll;
  }
  return pending ? LayOutStep::Unragdoll : LayOutStep::None;
}

// The pose waits this long after the body was made a ragdoll anew, so it is laid on the new
// ragdoll and not on the physical entity the profile switch replaces.
inline constexpr double kLayOutDelaySeconds = 0.25;
// How long after a pose was laid out the body is checked: its skeleton's joints against its
// physics parts.
inline constexpr double kCheckAfterSeconds = 1.0;
// A skeleton whose joints are no farther than this from their physics parts follows its ragdoll;
// farther, the body is not the ragdoll (it stands) and is made one again.
inline constexpr float kSkeletonFollowsMetres = 0.35f;
// How often a body that came back is made a ragdoll anew before it is left as it is.
inline constexpr unsigned kMaxLayOutAttempts = 3;

// Whether a body checked after its pose was laid out is made a ragdoll again: its skeleton does
// not follow its parts (`joints_max` < 0: nothing could be compared, left alone).
inline bool lay_out_once_more(float joints_max, unsigned attempts) {
  return joints_max > kSkeletonFollowsMetres && attempts < kMaxLayOutAttempts;
}

// The largest distance between the positions of a part in two poses (ragdoll_pose.hpp), parts
// matched by their key; -1 when the poses share no part.
inline float largest_part_move(std::string_view laid, std::string_view now) {
  namespace rp = kcds::runtime::ragdoll_pose;
  float largest = -1.0f;
  const unsigned laid_parts = rp::part_count(laid);
  const unsigned now_parts = rp::part_count(now);
  for (unsigned i = 0; i < laid_parts; ++i) {
    rp::Part a;
    if (!rp::part_at(laid, i, a)) {
      break;
    }
    for (unsigned j = 0; j < now_parts; ++j) {
      rp::Part b;
      if (!rp::part_at(now, j, b) || b.key != a.key) {
        continue;
      }
      float pa[3] = {};
      float pb[3] = {};
      std::memcpy(pa, a.transform, sizeof(pa));
      std::memcpy(pb, b.transform, sizeof(pb));
      const float d =
          std::sqrt((pa[0] - pb[0]) * (pa[0] - pb[0]) + (pa[1] - pb[1]) * (pa[1] - pb[1]) +
                    (pa[2] - pb[2]) * (pa[2] - pb[2]));
      largest = d > largest ? d : largest;
      break;
    }
  }
  return largest;
}

// Whether a dead NPC's body came back this tick: it has a skeleton, and that skeleton is another
// than before (a new character) or the body was just shown again after being hidden. A body that
// lost its skeleton (hidden behind a game screen) waits until it has one again.
inline bool came_back(bool killed, const void* skeleton_before, const void* skeleton_after,
                      bool shown_again) {
  return killed && skeleton_after != nullptr && (skeleton_after != skeleton_before || shown_again);
}

// Whether a body that came back can be laid out now: it is there, has its actor (whose physics
// profile is set) and is not hidden (a hidden body is laid out once it is shown).
inline bool can_lay_out_again(bool has_entity, bool has_actor, bool hidden) {
  return has_entity && has_actor && !hidden;
}

// What the simulator does with its dead body's pose.
enum class SimulatorPose {
  // No pose is reported yet: it captures its own once the body lies still and sends it.
  Capture,
  // A pose is reported and its body does not lie in it (a body made after the death here, one
  // that came back, or one this game took over): laid out as reported, not sent again.
  LayOut,
  // Its body lies as reported already (the pose it sent itself, or laid out before).
  Keep,
};

inline SimulatorPose simulator_pose(bool reported_valid, bool reported_laid_out) {
  if (!reported_valid) {
    return SimulatorPose::Capture;
  }
  return reported_laid_out ? SimulatorPose::Keep : SimulatorPose::LayOut;
}

}  // namespace kcds::runtime::npcs::dead_body
