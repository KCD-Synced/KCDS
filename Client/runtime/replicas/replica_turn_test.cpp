#include "replica_turn.hpp"

#include <cmath>
#include <vector>

#include "kcd2s/testkit.hpp"

namespace {

using kcds::runtime::replicas::decide_replica_turn;
using kcds::runtime::replicas::filter_movement_turn;
using kcds::runtime::replicas::heading_yaw_of;
using kcds::runtime::replicas::normalize_turn_angle;
using kcds::runtime::replicas::TurnQuat;
using kcds::runtime::replicas::yaw_to_turn_quat;

bool near(float a, float b, float eps = 1e-4f) {
  return std::fabs(a - b) <= eps;
}

// Simulates the engine frame order: pre-update deferred move -> update movement request ->
// replica tick (either light or full) with single yaw authority.
struct SimulatedReplica {
  TurnQuat body_heading{};
  TurnQuat pending_heading{};
  bool has_pending = false;
  TurnQuat held_movement_turn{};
  unsigned long long turn_pass = 1;

  // Returns the visual yaw after the frame's replica tick (what gets rendered).
  float step_frame(float target_yaw, bool is_light_frame) {
    // Pre-update: apply deferred move from the previous frame.
    if (has_pending) {
      body_heading = pending_heading;
      has_pending = false;
    }

    // Engine update: apply filtered movement request turn (must be identity for player replicas).
    const TurnQuat applied_turn = filter_movement_turn(turn_pass, held_movement_turn);
    const float post_update_yaw =
        normalize_turn_angle(heading_yaw_of(body_heading) + heading_yaw_of(applied_turn));
    body_heading = yaw_to_turn_quat(post_update_yaw);

    // Replica tick: both light and full frames use the same yaw decision.
    const TurnQuat target = yaw_to_turn_quat(target_yaw);
    const auto decision = decide_replica_turn(true, body_heading, target, 0, false);
    if (decision.defer_move) {
      pending_heading = target;
      has_pending = true;
    }
    body_heading = decision.immediate_heading;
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
  const auto decision = decide_replica_turn(true, current, target, 0, false);

  KCD2S_CHECK(decision.defer_move);
  KCD2S_CHECK(decision.clear_held_turn);
  KCD2S_CHECK(near(heading_yaw_of(decision.immediate_heading), 0.0f));
  KCD2S_CHECK(near(decision.movement_turn.x, 0.0f));
  KCD2S_CHECK(near(decision.movement_turn.y, 0.0f));
  KCD2S_CHECK(near(decision.movement_turn.z, 0.0f));
  KCD2S_CHECK(near(decision.movement_turn.w, 1.0f));
}

KCD2S_TEST(replica_turn, movement_turn_filter_blocks_player_replicas_and_keeps_npcs) {
  const TurnQuat delta = yaw_to_turn_quat(0.35f);
  const TurnQuat player_filtered = filter_movement_turn(7, delta);
  KCD2S_CHECK(near(player_filtered.z, 0.0f));
  KCD2S_CHECK(near(player_filtered.w, 1.0f));

  const TurnQuat npc_filtered = filter_movement_turn(0, delta);
  KCD2S_CHECK(near(heading_yaw_of(npc_filtered), 0.35f));
}

KCD2S_TEST(replica_turn, interleaved_light_and_full_frames_turn_monotonically_without_overshoot) {
  SimulatedReplica replica;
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
  replica.pending_heading = replica.body_heading;
  replica.has_pending = false;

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

  const auto teleport = decide_replica_turn(true, current, target, 1, false);
  KCD2S_CHECK(!teleport.defer_move);
  KCD2S_CHECK(near(heading_yaw_of(teleport.immediate_heading), 1.5f));
  KCD2S_CHECK(near(heading_yaw_of(teleport.movement_turn), 0.0f));

  const auto seated = decide_replica_turn(true, current, target, 1, true);
  KCD2S_CHECK(seated.defer_move);
  KCD2S_CHECK(near(heading_yaw_of(seated.immediate_heading), 1.5f));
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
