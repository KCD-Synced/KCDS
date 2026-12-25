// Where a player who was on a siege ladder when its climbable entity went away is put.
//
// The game's ladder action keeps its climber relative to the ladder's entity. When a script
// destroys a ladder (or it falls or breaks) with the local player on it, the entity is removed
// under the action, and the game left the player at the world's origin (0, 0, 0), far under the
// map. The client notes the ladder's foot when it removes the entity of a ladder the player is on,
// and if the player then turns up lost (at the origin or far under the ladder), it puts them back
// on their feet in front of its foot. A player the game let off near the ladder, or a script
// teleported somewhere else meanwhile, stays where they are.
#pragma once

#include <algorithm>
#include <cstddef>

#include "siege_math.hpp"

namespace kcds::runtime::siege::landing {

// How far from a ladder's axis (metres) a player on a ladder is taken to be on that one.
inline constexpr float kOnThisLadder = 1.5f;
// A player this close to the world's origin (metres), or this far under the ladder's foot, is
// lost, unless they are still at the ladder (within kOnThisLadder of it).
inline constexpr float kAtOrigin = 2.0f;
inline constexpr float kUnderFoot = 10.0f;
// How far in front of the foot (towards +y of the ladder, away from its wall) the player lands.
inline constexpr float kInFront = 0.7f;
// How long after the removal the player is watched (seconds).
inline constexpr double kWatchSeconds = 2.0;

// The closest distance from `point` to the segment `a`-`b`.
inline float distance_to_segment(const float point[3], const float a[3], const float b[3]) {
  float ab[3];
  float ap[3];
  for (std::size_t i = 0; i < 3; ++i) {
    ab[i] = b[i] - a[i];
    ap[i] = point[i] - a[i];
  }
  const float length = ab[0] * ab[0] + ab[1] * ab[1] + ab[2] * ab[2];
  float share = length > 1e-6f ? (ap[0] * ab[0] + ap[1] * ab[1] + ap[2] * ab[2]) / length : 0.0f;
  share = std::clamp(share, 0.0f, 1.0f);
  float closest[3];
  for (std::size_t i = 0; i < 3; ++i) {
    closest[i] = a[i] + ab[i] * share;
  }
  return math::distance(point, closest);
}

// A ladder whose climbable entity was removed with the local player on it.
struct Watch {
  bool active = false;
  double since = 0;
  float foot[3]{};
  float top[3]{};
  // Where the player lands if the game loses them.
  float spot[3]{};
};

// Starts watching when the player (`on_ladder`, at `player`) is on the ladder from `foot` to
// `top`, turned by `rotation` (x, y, z, w; its wall towards -y).
inline Watch watch(const float player[3], bool on_ladder, const float foot[3], const float top[3],
                   const float rotation[4], double now) {
  Watch result;
  if (!player || !on_ladder || distance_to_segment(player, foot, top) > kOnThisLadder) {
    return result;
  }
  result.active = true;
  result.since = now;
  const float front[3] = {0.0f, kInFront, 0.0f};
  float offset[3];
  math::rotate(rotation, front, offset);
  for (std::size_t i = 0; i < 3; ++i) {
    result.foot[i] = foot[i];
    result.top[i] = top[i];
    result.spot[i] = foot[i] + offset[i];
  }
  // On the ground, as the foot is, whatever the ladder's turn does to the offset's height.
  result.spot[2] = foot[2];
  return result;
}

enum class Verdict { Wait, Land, Done };

// Whether the player at `player` is lost: at the world's origin or far under the ladder's foot,
// and not at the ladder.
inline bool lost(const Watch& w, const float player[3]) {
  if (distance_to_segment(player, w.foot, w.top) <= kOnThisLadder) {
    return false;
  }
  const float origin[3] = {0.0f, 0.0f, 0.0f};
  return math::distance(player, origin) <= kAtOrigin || player[2] < w.foot[2] - kUnderFoot;
}

// Each frame while watching: Land when the player turned up lost (put them at `spot`), Done when
// the watch is over, else Wait. The game may report the player off the ladder a frame before it
// moves them, so the whole watch runs whatever the player's ladder state says.
inline Verdict judge(const Watch& w, const float* player, double now) {
  if (!w.active) {
    return Verdict::Done;
  }
  if (player && lost(w, player)) {
    return Verdict::Land;
  }
  if (now - w.since > kWatchSeconds) {
    return Verdict::Done;
  }
  return Verdict::Wait;
}

}  // namespace kcds::runtime::siege::landing
