#include "replica_turn.hpp"

#include <cmath>
#include <vector>

#include "kcd2s/testkit.hpp"

namespace {

using kcds::runtime::replicas::decide_replica_turn;
using kcds::runtime::replicas::filter_movement_turn;
using kcds::runtime::replicas::heading_yaw_of;
using kcds::runtime::replicas::normalize_turn_angle;
using kcds::runtime::replicas::turn_yaw_differs;
using kcds::runtime::replicas::TurnQuat;
using kcds::runtime::replicas::yaw_to_turn_quat;

constexpr unsigned kTestTurnReason = 0x400000u;

bool near(float a, float b, float eps = 1e-4f) {
  return std::fabs(a - b) <= eps;
}

// Simulates the engine frame order: pre-update deferred move -> game update (including
// standing-body plain-transform reversion and filtered movement requests) -> replica tick.
struct SimulatedReplica {
  TurnQuat body_heading{};
  TurnQuat cached_standing_heading{};
  TurnQuat pending_heading{};
  unsigned pending_reason = 0;
  bool has_pending = false;
  TurnQuat tracked_deferred{};
  bool has_tracked_deferred = false;
  TurnQuat held_movement_turn{};
  unsigned long long turn_pass = 1;
  bool revert_plain_standing_turns = false;
  bool always_revert_during_update = false;
  unsigned last_defer_reason = 0;
  unsigned last_immediate_reason = 0;

  // Returns the visual yaw after the frame's replica tick (what gets rendered).
  float step_frame(float target_yaw, bool is_light_frame) {
    // Pre-update: apply deferred move from the previous frame.
    if (has_pending) {
      body_heading = pending_heading;
      if (!always_revert_during_update &&
          (!revert_plain_standing_turns || pending_reason == kTestTurnReason)) {
        cached_standing_heading = pending_heading;
      }
      has_pending = false;
      pending_reason = 0;
    }

    // Engine update: standing characters without the script SetWorldPos reason revert plain
    // external rotations back to their cached heading; movement requests carry filtered turns.
    if (always_revert_during_update || revert_plain_standing_turns) {
      body_heading = cached_standing_heading;
    }
    const TurnQuat applied_turn = filter_movement_turn(turn_pass, held_movement_turn);
    const float post_update_yaw =
        normalize_turn_angle(heading_yaw_of(body_heading) + heading_yaw_of(applied_turn));
    body_heading = yaw_to_turn_quat(post_update_yaw);

    // Replica tick: both light and full frames share the same yaw decision.
    const TurnQuat target = yaw_to_turn_quat(target_yaw);
    const auto decision = decide_replica_turn(true, body_heading, has_tracked_deferred,
                                              tracked_deferred, target, 0, false, kTestTurnReason);
    last_defer_reason = decision.defer_reason;
    last_immediate_reason = decision.immediate_reason;
    if (decision.defer_move) {
      pending_heading = target;
      pending_reason = decision.defer_reason;
      has_pending = true;
    }
    body_heading = decision.immediate_heading;
    if (decision.immediate_reason == kTestTurnReason && !always_revert_during_update) {
      cached_standing_heading = decision.immediate_heading;
    }
    has_tracked_deferred = decision.track_deferred_heading;
    if (decision.track_deferred_heading) {
      tracked_deferred = decision.next_deferred_heading;
    }
    if (decision.clear_held_turn) {
      held_movement_turn = TurnQuat{};
    }
    if (!is_light_frame) {
      held_movement_turn = decision.movement_turn;
    }
    return heading_yaw_of(body_heading);
  }
};

}  // namespace

KCD2S_TEST(replica_turn, full_frame_never_emits_delta_turn_alongside_deferred_heading) {
  const TurnQuat current = yaw_to_turn_quat(0.0f);
  const TurnQuat target = yaw_to_turn_quat(0.5f);
  const auto decision =
      decide_replica_turn(true, current, false, TurnQuat{}, target, 0, false, kTestTurnReason);

  KCD2S_CHECK(decision.defer_move);
  KCD2S_CHECK(decision.defer_reason == kTestTurnReason);
  KCD2S_CHECK(decision.immediate_reason == 0);
  KCD2S_CHECK(decision.clear_held_turn);
  KCD2S_CHECK(decision.track_deferred_heading);
  KCD2S_CHECK(near(heading_yaw_of(decision.immediate_heading), 0.0f));
  KCD2S_CHECK(near(heading_yaw_of(decision.next_deferred_heading), 0.5f));
  KCD2S_CHECK(near(decision.movement_turn.x, 0.0f));
  KCD2S_CHECK(near(decision.movement_turn.y, 0.0f));
  KCD2S_CHECK(near(decision.movement_turn.z, 0.0f));
  KCD2S_CHECK(near(decision.movement_turn.w, 1.0f));
}

KCD2S_TEST(replica_turn, steady_heading_keeps_zero_reason_fast_path) {
  const TurnQuat steady = yaw_to_turn_quat(1.25f);
  const auto decision =
      decide_replica_turn(true, steady, true, steady, steady, 0, false, kTestTurnReason);

  KCD2S_CHECK(decision.defer_move);
  KCD2S_CHECK(decision.defer_reason == 0);
  KCD2S_CHECK(decision.immediate_reason == 0);
  KCD2S_CHECK(near(heading_yaw_of(decision.immediate_heading), 1.25f));

  // Antipodal quaternion represents the same heading and must not escalate reason.
  const TurnQuat antipodal{-steady.x, -steady.y, -steady.z, -steady.w};
  KCD2S_CHECK(!turn_yaw_differs(steady, antipodal));
  const auto anti_decision =
      decide_replica_turn(true, steady, true, steady, antipodal, 0, false, kTestTurnReason);
  KCD2S_CHECK(anti_decision.defer_reason == 0);
  KCD2S_CHECK(anti_decision.immediate_reason == 0);
}

KCD2S_TEST(replica_turn, movement_turn_filter_blocks_player_replicas_and_keeps_npcs) {
  const TurnQuat delta = yaw_to_turn_quat(0.35f);
  const TurnQuat player_filtered = filter_movement_turn(7, delta);
  KCD2S_CHECK(near(player_filtered.z, 0.0f));
  KCD2S_CHECK(near(player_filtered.w, 1.0f));

  const TurnQuat npc_filtered = filter_movement_turn(0, delta);
  KCD2S_CHECK(near(heading_yaw_of(npc_filtered), 0.35f));
}

KCD2S_TEST(replica_turn, standing_replica_turns_smoothly_when_plain_turns_are_ignored) {
  SimulatedReplica replica;
  replica.body_heading = yaw_to_turn_quat(-3.117f);
  replica.cached_standing_heading = replica.body_heading;
  replica.revert_plain_standing_turns = true;

  // Turn smoothly right ~75 degrees across the -pi/+pi seam, then settle, then turn left back.
  float prev_yaw = -3.117f;
  const int steps = 25;
  const float step_rad = -0.052f;
  float target_yaw = prev_yaw;
  for (int i = 0; i < steps; ++i) {
    target_yaw = normalize_turn_angle(target_yaw + step_rad);
    const float visual_yaw = replica.step_frame(target_yaw, i % 5 == 2);
    const float delta = normalize_turn_angle(visual_yaw - prev_yaw);
    KCD2S_CHECK(delta <= 1e-4f);
    KCD2S_CHECK(delta >= step_rad - 1e-3f);
    if (i > 0) {
      KCD2S_CHECK(delta < -0.01f);
    }
    prev_yaw = visual_yaw;
  }

  // Settle at final right heading: must converge in 1 frame and drop back to reason 0.
  for (int settle = 0; settle < 4; ++settle) {
    const float visual_yaw = replica.step_frame(target_yaw, settle % 2 == 0);
    KCD2S_CHECK(near(normalize_turn_angle(visual_yaw - target_yaw), 0.0f));
    if (settle > 0) {
      KCD2S_CHECK(replica.last_defer_reason == 0);
      KCD2S_CHECK(replica.last_immediate_reason == 0);
    }
  }
  prev_yaw = target_yaw;

  // Turn smoothly left back to the start without freezing or snapping.
  for (int i = 0; i < steps; ++i) {
    target_yaw = normalize_turn_angle(target_yaw - step_rad);
    const float visual_yaw = replica.step_frame(target_yaw, i % 4 == 1);
    const float delta = normalize_turn_angle(visual_yaw - prev_yaw);
    KCD2S_CHECK(delta >= -1e-4f);
    KCD2S_CHECK(delta <= -step_rad + 1e-3f);
    if (i > 0) {
      KCD2S_CHECK(delta > 0.01f);
    }
    prev_yaw = visual_yaw;
  }
}

KCD2S_TEST(replica_turn, engine_reversion_restores_deferred_heading_without_freezing) {
  SimulatedReplica replica;
  replica.body_heading = yaw_to_turn_quat(3.1005f);
  replica.cached_standing_heading = replica.body_heading;
  replica.always_revert_during_update = true;

  float prev_yaw = 3.1005f;
  float target_yaw = 3.1005f;
  for (int i = 0; i < 12; ++i) {
    target_yaw = normalize_turn_angle(target_yaw - 0.08f);
    const float visual_yaw = replica.step_frame(target_yaw, i % 3 == 0);
    const float delta = normalize_turn_angle(visual_yaw - prev_yaw);
    if (i > 0) {
      KCD2S_CHECK(near(delta, -0.08f, 1e-3f));
      KCD2S_CHECK(replica.last_immediate_reason == kTestTurnReason);
      KCD2S_CHECK(replica.last_defer_reason == kTestTurnReason);
    }
    prev_yaw = visual_yaw;
  }
}

KCD2S_TEST(replica_turn, interleaved_light_and_full_frames_turn_monotonically_without_overshoot) {
  SimulatedReplica replica;
  replica.revert_plain_standing_turns = true;
  const std::vector<bool> light_pattern = {false, true, true, false, true, false, true, true,
                                           false, true, true, false, true, false, true, false};
  float prev_yaw = 0.0f;
  const float step = 0.1f;

  for (std::size_t i = 0; i < light_pattern.size(); ++i) {
    const float target_yaw = static_cast<float>(i + 1) * step;
    const float visual_yaw = replica.step_frame(target_yaw, light_pattern[i]);
    const float delta = normalize_turn_angle(visual_yaw - prev_yaw);
    KCD2S_CHECK(delta >= -1e-4f);
    KCD2S_CHECK(visual_yaw <= target_yaw + 1e-4f);
    if (i > 0) {
      KCD2S_CHECK(near(visual_yaw, static_cast<float>(i) * step));
    }
    prev_yaw = visual_yaw;
  }

  // Stop turning and settle: must never overshoot or bounce back.
  const float final_target = static_cast<float>(light_pattern.size()) * step;
  for (int settle = 0; settle < 6; ++settle) {
    const float visual_yaw = replica.step_frame(final_target, settle % 2 == 0);
    KCD2S_CHECK(near(visual_yaw, final_target));
  }
}

KCD2S_TEST(replica_turn, turning_right_across_pi_boundary_is_monotonic_without_overshoot) {
  SimulatedReplica replica;
  replica.body_heading = yaw_to_turn_quat(2.9f);
  replica.cached_standing_heading = replica.body_heading;
  replica.pending_heading = replica.body_heading;
  replica.has_pending = false;
  replica.revert_plain_standing_turns = true;

  const float targets[] = {3.0f, 3.1f, -3.0831853f, -2.9831853f, -2.8831853f, -2.7831853f};
  float prev_yaw = 2.9f;
  for (std::size_t i = 0; i < 6; ++i) {
    const float visual_yaw = replica.step_frame(targets[i], i % 2 == 1);
    const float delta = normalize_turn_angle(visual_yaw - prev_yaw);
    KCD2S_CHECK(delta >= -1e-4f);
    KCD2S_CHECK(delta <= 0.12f);
    prev_yaw = visual_yaw;
  }
}

KCD2S_TEST(replica_turn, teleport_reason_sets_heading_immediately_and_honors_defer_flag) {
  const TurnQuat current = yaw_to_turn_quat(0.0f);
  const TurnQuat target = yaw_to_turn_quat(1.5f);

  const auto teleport = decide_replica_turn(true, current, true, current, target, kTestTurnReason,
                                            false, kTestTurnReason);
  KCD2S_CHECK(!teleport.defer_move);
  KCD2S_CHECK(teleport.defer_reason == 0);
  KCD2S_CHECK(teleport.immediate_reason == kTestTurnReason);
  KCD2S_CHECK(!teleport.track_deferred_heading);
  KCD2S_CHECK(near(heading_yaw_of(teleport.immediate_heading), 1.5f));
  KCD2S_CHECK(near(heading_yaw_of(teleport.movement_turn), 0.0f));

  const auto seated = decide_replica_turn(true, current, true, current, target, kTestTurnReason,
                                          true, kTestTurnReason);
  KCD2S_CHECK(seated.defer_move);
  KCD2S_CHECK(seated.defer_reason == kTestTurnReason);
  KCD2S_CHECK(seated.immediate_reason == kTestTurnReason);
  KCD2S_CHECK(seated.track_deferred_heading);
  KCD2S_CHECK(near(heading_yaw_of(seated.immediate_heading), 1.5f));
  KCD2S_CHECK(near(heading_yaw_of(seated.next_deferred_heading), 1.5f));
  KCD2S_CHECK(near(heading_yaw_of(seated.movement_turn), 0.0f));
}

KCD2S_TEST(replica_turn, heading_yaw_extracts_body_yaw_and_handles_vertical_fallback) {
  const TurnQuat pure_yaw = yaw_to_turn_quat(-1.2f);
  KCD2S_CHECK(near(heading_yaw_of(pure_yaw, 0.5f), -1.2f));

  // Pitch +90 degrees around X points the forward axis straight up; fallback must be returned.
  TurnQuat vertical;
  vertical.x = std::sin(3.14159265f * 0.25f);
  vertical.w = std::cos(3.14159265f * 0.25f);
  KCD2S_CHECK(near(heading_yaw_of(vertical, 0.75f), 0.75f));
}
