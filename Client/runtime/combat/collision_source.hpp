// Which synced horse a collision's harm of the local player came from (KCDS #51): the game names
// the soul that hit (a horse's, a rider's, or none), so the horse is the one whose soul it named,
// else the one the named rider sits on, else the nearest within kCollisionHorseRadius of the
// player. 0 when none; the server then has no horse to name. Pure logic.
#pragma once

#include <cstdint>
#include <vector>

namespace kcds::runtime::combat {

// The game's damage reason of a collision (E_DamageReason).
inline constexpr std::uint32_t kCollisionReason = 4;
// How far from the player a horse may stand for an unnamed collision to be its.
inline constexpr float kCollisionHorseRadius = 4.0f;
// The game's scripted damage reason: a synced horse's trample (combat_relay_tick.cpp) takes its
// health with it and no attacker, right after the trample is applied.
inline constexpr std::uint32_t kScriptedReason = 5;
// How long after a trample its scripted damage counts as the trample's, milliseconds.
inline constexpr std::uint64_t kTrampleHarmMs = 500;

// Whether the game's damage is a trample's: scripted, within kTrampleHarmMs of a trample applied
// to the local player (since_trample_ms < 0: none yet). The soul the game passes with it is no
// player's or NPC's.
inline bool is_trample_harm(std::uint32_t reason, std::int64_t since_trample_ms) {
  return reason == kScriptedReason && since_trample_ms >= 0 &&
         std::uint64_t(since_trample_ms) <= kTrampleHarmMs;
}

struct HorseNear {
  std::uint32_t id = 0;
  float distance = 0.0f;
};

inline std::uint32_t collision_horse(std::uint32_t named, std::uint32_t ridden_by_named,
                                     const std::vector<HorseNear>& nearby) {
  if (named) {
    return named;
  }
  if (ridden_by_named) {
    return ridden_by_named;
  }
  std::uint32_t best = 0;
  float best_distance = kCollisionHorseRadius;
  for (const HorseNear& horse : nearby) {
    if (horse.id && horse.distance <= best_distance) {
      best = horse.id;
      best_distance = horse.distance;
    }
  }
  return best;
}

}  // namespace kcds::runtime::combat
