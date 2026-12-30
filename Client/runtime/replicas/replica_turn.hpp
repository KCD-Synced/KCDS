// Single-authority yaw transition rules for remote player replicas.
//
// Player replicas receive their authoritative yaw through deferred entity transforms
// applied right before the game's update, so the animated body and what it carries turn
// together on the same frame. Standing replicas ignore plain reason-zero entity rotations
// during the game's update, so deferred yaw changes carry the script SetWorldPos reason,
// and any reversion observed after the update restores the deferred heading rather than
// feeding the stale heading back into the next frame. Movement requests for player
// replicas never carry an extra delta turn on top of that heading, and both light and full
// frames share the same one-frame deferred timing so interleaved frames turn smoothly
// without stalls, freezes, or overshoot.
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
  unsigned defer_reason = 0;
  TurnQuat immediate_heading{};
  unsigned immediate_reason = 0;
  TurnQuat movement_turn{};
  bool clear_held_turn = true;
  bool track_deferred_heading = false;
  TurnQuat next_deferred_heading{};
};

inline constexpr float kTurnPi = 3.14159265f;
// Minimum yaw change (radians) that escalates a deferred placement to the script SetWorldPos
// reason so standing replicas apply the turn while steady bodies keep the reason-zero fast path.
inline constexpr float kTurnReasonEpsilon = 0.0005f;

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

inline bool turn_yaw_differs(const TurnQuat& a, const TurnQuat& b,
                             float epsilon = kTurnReasonEpsilon) {
  return std::fabs(normalize_turn_angle(heading_yaw_of(b) - heading_yaw_of(a))) > epsilon;
}

// Decides how to apply a replica's yaw on both light and full frames.
// When placing normally (forced_reason == 0) with a valid current heading, target_heading is
// deferred to the next pre-update step while this frame holds the heading applied before the
// update. Any yaw delta uses turn_reason so standing bodies accept the rotation; if the game
// update still reverted the entity away from deferred_heading, deferred_heading is restored
// with turn_reason for this frame while keeping the one-frame deferred timing intact.
// Movement requests never receive a delta rotation, preventing double-turn overshoot.
inline ReplicaTurnDecision decide_replica_turn(
    bool has_current_heading, const TurnQuat& current_heading, bool has_deferred_heading,
    const TurnQuat& deferred_heading, const TurnQuat& target_heading, unsigned forced_reason,
    bool force_defer_on_reason, unsigned turn_reason) {
  ReplicaTurnDecision decision;
  decision.movement_turn = TurnQuat{};
  decision.clear_held_turn = true;
  if (forced_reason == 0 && has_current_heading) {
    const bool engine_reverted =
        has_deferred_heading && turn_yaw_differs(current_heading, deferred_heading);
    decision.immediate_heading = engine_reverted ? deferred_heading : current_heading;
    decision.immediate_reason = engine_reverted ? turn_reason : 0;

    const bool defer_yaw_changed =
        turn_yaw_differs(current_heading, target_heading) ||
        (has_deferred_heading && turn_yaw_differs(deferred_heading, target_heading));
    decision.defer_move = true;
    decision.defer_reason = defer_yaw_changed ? turn_reason : 0;
    decision.track_deferred_heading = true;
    decision.next_deferred_heading = target_heading;
  } else {
    decision.defer_move = force_defer_on_reason;
    decision.defer_reason = force_defer_on_reason ? forced_reason : 0;
    decision.immediate_heading = target_heading;
    decision.immediate_reason = forced_reason;
    decision.track_deferred_heading = force_defer_on_reason;
    decision.next_deferred_heading = target_heading;
  }
  return decision;
}

// Keeps the movement-request rotation identity for player replicas (turn_pass != 0),
// leaving NPC and horse requests (turn_pass == 0) unchanged.
inline TurnQuat filter_movement_turn(unsigned long long turn_pass, const TurnQuat& requested_turn) {
  return turn_pass != 0 ? TurnQuat{} : requested_turn;
}

}  // namespace kcds::runtime::replicas
