#pragma once
// A player's dodge on every screen, WHGame 1.5.5.
//
// In a locked fight the game dodges on the jump key with a direction held: the combat input's jump
// handler (registered for the action registry's jump at + 40) calls the dodge
// request with the fighter's combat controller (movement + 1104). The request needs a
// lock target (core + 3320) and an input direction: the controller's first vector at + 104 (the
// sum of the movement keys held: right (1, 0), forward (0, 1), left (-1, 0), back (0, -1))
// when it has a length, else its second at + 112. It normalizes it, finds the dodge row
// for it and the target and creates the dodge
// (C_CombatActorActionDodge, action 8), whose start sets combat state 512 (Dodge).
//
// The owner's client relays the direction of every dodge its game made; the replica's game makes
// the same native dodge through its own request in that direction. These helpers are the parts of
// that without native objects.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

#include "kcd2s/integration/combat.hpp"

namespace kcds::runtime::combat {

struct DodgeVector {
  float x = 0.0f;  // right
  float y = 0.0f;  // forward
};

constexpr float kDegreesPerRadian = 57.29578f;
using kcd2s::integration::kMaxDodgeDegrees;

// The direction the game's dodge request dodges in, from the controller's two input vectors, in
// degrees (0 right, 90 forward, 180 left, -90 back); nullopt when neither has a length (the
// request makes no dodge then).
inline std::optional<float> dodge_degrees(DodgeVector keys, DodgeVector second) {
  for (const DodgeVector& vector : {keys, second}) {
    if (!std::isfinite(vector.x) || !std::isfinite(vector.y)) {
      continue;
    }
    if (vector.x * vector.x + vector.y * vector.y > 0.0f) {
      // Within a half turn either way also after the float rounding of a straight left.
      const float degrees = std::atan2(vector.y, vector.x) * kDegreesPerRadian;
      return std::clamp(degrees, -kMaxDodgeDegrees, kMaxDodgeDegrees);
    }
  }
  return std::nullopt;
}

// The unit input vector of a relayed dodge direction.
inline DodgeVector dodge_vector(float degrees) {
  const float radians = degrees / kDegreesPerRadian;
  return DodgeVector{std::cos(radians), std::sin(radians)};
}

// The relayed contact can reach the defender before the blade arrives on their screen.
enum class DodgeAnswer { Take, Wait, Dodged };
constexpr std::uint64_t kDodgeBeforeMs = 400;
constexpr std::uint64_t kMinDodgeWaitMs = 40;
constexpr std::uint64_t kMaxDodgeWaitMs = 130;
constexpr std::uint64_t kDodgeWaitMarginMs = 20;
constexpr std::uint64_t kDefaultReplicaDelayMs = 50;
constexpr std::uint64_t kMinRoundTripMs = 30;
constexpr std::uint64_t kMaxRoundTripMs = 200;

constexpr std::uint64_t smoothed_round_trip_ms(std::uint64_t previous_ms, std::uint64_t sample_ms) {
  const std::uint64_t previous = std::clamp(previous_ms, kMinRoundTripMs, kMaxRoundTripMs);
  const std::uint64_t sample = std::clamp(sample_ms, kMinRoundTripMs, kMaxRoundTripMs);
  return (3 * previous + sample + 2) / 4;
}

constexpr std::uint64_t dodge_wait_ms(std::uint64_t one_way_ms, std::uint64_t replica_delay_ms) {
  if (one_way_ms >= kMaxDodgeWaitMs || replica_delay_ms >= kMaxDodgeWaitMs) {
    return kMaxDodgeWaitMs;
  }
  return std::clamp(one_way_ms + replica_delay_ms + kDodgeWaitMarginMs, kMinDodgeWaitMs,
                    kMaxDodgeWaitMs);
}

// A slot dodge on the defender's screen counts even if another action has since started.
// Only wait for a new dodge while the window is open and the fighter can still dodge.
inline DodgeAnswer answer_contact(std::uint64_t now, std::uint64_t arrived,
                                  std::uint64_t slot_dodge_at, int windows,
                                  std::uint64_t max_wait_ms = kMaxDodgeWaitMs,
                                  bool early_release = false) {
  if (slot_dodge_at != 0 && slot_dodge_at <= now && slot_dodge_at + kDodgeBeforeMs >= arrived) {
    return DodgeAnswer::Dodged;
  }
  if (!early_release && windows > 0 && now - arrived < max_wait_ms) {
    return DodgeAnswer::Wait;
  }
  return DodgeAnswer::Take;
}

}  // namespace kcds::runtime::combat
