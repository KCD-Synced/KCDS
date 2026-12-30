// Single-authority yaw transition rules for remote player replicas.
//
// Player replicas receive their authoritative yaw through deferred entity transforms
// applied right before the game's update, so the animated body and what it carries turn
// together on the same frame. Movement requests for player replicas never carry an extra
// delta turn on top of that heading, and both light and full frames share the same
// one-frame deferred timing so interleaved frames turn smoothly without stalls or overshoot.
#pragma once

#include <cmath>

namespace kcds::runtime::replicas {

struct TurnQuat {
  float x = 0.0f;
  float y = 0.0f;
  float z = 0.0f;
  float w = 1.0f;
};

struct ReplicaTurnDecision {
  bool defer_move = false;
  TurnQuat immediate_heading{};
  TurnQuat movement_turn{};
  bool clear_held_turn = true;
};

inline constexpr float kTurnPi = 3.14159265f;

inline float normalize_turn_angle(float angle) {
  return std::remainder(angle, 2.0f * kTurnPi);
}

inline TurnQuat yaw_to_turn_quat(float yaw) {
  TurnQuat q;
  q.z = std::sin(yaw * 0.5f);
  q.w = std::cos(yaw * 0.5f);
  return q;
}

inline float turn_quat_yaw(const TurnQuat& q) {
  return 2.0f * std::atan2(q.z, q.w);
}

// Heading (rotation about the up axis) extracted from a rotation quaternion's forward column;
// returns fallback_yaw when the body's forward axis is nearly vertical.
inline float heading_yaw_of(const TurnQuat& q, float fallback_yaw = 0.0f) {
  const float fx = 2.0f * (q.x * q.y - q.w * q.z);
  const float fy = 1.0f - 2.0f * (q.x * q.x + q.z * q.z);
  if (fx * fx + fy * fy < 0.09f) {
    return fallback_yaw;
  }
  return std::atan2(-fx, fy);
}

// Decides how to apply a replica's yaw on both light and full frames.
// When placing normally (reason == 0) with a valid current heading, the target heading is
// deferred to the next pre-update step while the body holds its current heading for this frame.
// Movement requests never receive a delta rotation, preventing double-turn overshoot.
inline ReplicaTurnDecision decide_replica_turn(bool has_current_heading,
                                               const TurnQuat& current_heading,
                                               const TurnQuat& target_heading, unsigned reason,
                                               bool force_defer_on_reason) {
  ReplicaTurnDecision decision;
  decision.movement_turn = TurnQuat{};
  decision.clear_held_turn = true;
  if (reason == 0 && has_current_heading) {
    decision.defer_move = true;
    decision.immediate_heading = current_heading;
  } else {
    decision.defer_move = force_defer_on_reason;
    decision.immediate_heading = target_heading;
  }
  return decision;
}

// Keeps the movement-request rotation identity for player replicas (turn_pass != 0),
// leaving NPC and horse requests (turn_pass == 0) unchanged.
inline TurnQuat filter_movement_turn(unsigned long long turn_pass, const TurnQuat& requested_turn) {
  return turn_pass != 0 ? TurnQuat{} : requested_turn;
}

}  // namespace kcds::runtime::replicas
