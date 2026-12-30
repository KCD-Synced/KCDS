#include "npc_ui_restore.hpp"

#include "kcd2s/testkit.hpp"

namespace {

using namespace kcds::runtime::npcs;

}  // namespace

KCD2S_TEST(npc_ui_restore, screen_open_to_close_unhides_promptly_and_resets_silently) {
  UiRestoreState state;
  AnimationWatchState watches{true, true, 12.5, 42};
  bool animation_end_sent = false;

  // Before the screen opens, the game hides the body briefly; the grace window leaves it alone.
  auto action = evaluate_body_visibility(state, true, true, false, false, false, 10.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(!action.restored_visible);
  KCD2S_CHECK(!can_drive_npc_animation(true, action.body_hidden, true));

  // The game screen opens while the body is hidden and its skeleton drops.
  action = evaluate_body_visibility(state, true, true, true, true, false, 10.1);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(!action.restored_visible);
  KCD2S_CHECK(!can_drive_npc_animation(true, action.body_hidden, false, true));

  // The game screen closes while the body is still left hidden: unhide immediately on close
  // without waiting for the two-second fallback grace.
  action = evaluate_body_visibility(state, true, true, false, false, false, 15.0);
  KCD2S_CHECK(!action.body_hidden);
  KCD2S_CHECK(action.unhide);
  KCD2S_CHECK(action.restored_visible);
  KCD2S_CHECK(action.screen_closed);

  // Restoring visibility silently disarms watches without sending an animation-end notification.
  const bool had_fragment = disarm_animation_watches_silently(watches);
  KCD2S_CHECK(had_fragment);
  KCD2S_CHECK(!watches.fragment_watched);
  KCD2S_CHECK(!watches.clip_watched);
  KCD2S_CHECK_EQ(watches.clip_started, 0.0);
  KCD2S_CHECK_EQ(watches.clip_id, -1);
  KCD2S_CHECK(!animation_end_sent);

  // Once the screen closes and the body is unhidden with a live skeleton, animation queueing is
  // allowed immediately.
  KCD2S_CHECK(can_drive_npc_animation(true, action.body_hidden, true, false));
  // While a world-covering screen is still open, driving script animations waits until close.
  KCD2S_CHECK(!can_drive_npc_animation(true, false, true, true));

  // On the following visible tick, restoration does not repeat, and the one-shot settle reapply
  // fires only once after the settle delay elapses.
  action = evaluate_body_visibility(state, true, false, false, false, false, 15.05);
  KCD2S_CHECK(!action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(!action.restored_visible);
  KCD2S_CHECK(!action.screen_closed);
  KCD2S_CHECK(!action.reapply_loop);

  action = evaluate_body_visibility(state, true, false, false, false, false,
                                    15.0 + kRestoreReapplyDelaySeconds);
  KCD2S_CHECK(!action.restored_visible);
  KCD2S_CHECK(action.reapply_loop);

  action = evaluate_body_visibility(state, true, false, false, false, false, 16.0);
  KCD2S_CHECK(!action.reapply_loop);
}

KCD2S_TEST(npc_ui_restore, screen_close_while_visible_flags_screen_closed_without_full_reset) {
  UiRestoreState state;

  auto action = evaluate_body_visibility(state, true, false, true, true, false, 5.0);
  KCD2S_CHECK(!action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(!action.restored_visible);
  KCD2S_CHECK(!action.screen_closed);
  KCD2S_CHECK(!can_drive_npc_animation(true, action.body_hidden, true, true));

  action = evaluate_body_visibility(state, true, false, false, false, false, 7.0);
  KCD2S_CHECK(!action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(!action.restored_visible);
  KCD2S_CHECK(action.screen_closed);
  KCD2S_CHECK(!action.reapply_loop);
  KCD2S_CHECK(can_drive_npc_animation(true, action.body_hidden, true, false));

  // Subsequent visible ticks do not repeat screen_closed.
  action = evaluate_body_visibility(state, true, false, false, false, false, 7.05);
  KCD2S_CHECK(!action.screen_closed);
  KCD2S_CHECK(!action.restored_visible);
  KCD2S_CHECK(!action.reapply_loop);
}

KCD2S_TEST(npc_ui_restore, dialogue_pointer_does_not_pause_or_reset_visible_npc_animations) {
  UiRestoreState state;

  // Dialogue holds the mouse pointer (screen_open=true) without covering the world.
  auto action = evaluate_body_visibility(state, true, false, true, false, false, 12.0);
  KCD2S_CHECK(!action.body_hidden);
  KCD2S_CHECK(!action.screen_closed);
  KCD2S_CHECK(can_drive_npc_animation(true, action.body_hidden, true, false));

  // Ending the dialogue choice does not trigger a spurious screen-close animation reset.
  action = evaluate_body_visibility(state, true, false, false, false, false, 13.0);
  KCD2S_CHECK(!action.screen_closed);
  KCD2S_CHECK(!action.restored_visible);
  KCD2S_CHECK(!action.reapply_loop);
}

KCD2S_TEST(npc_ui_restore, reopening_screen_cancels_pending_reapply_loop) {
  UiRestoreState state;

  auto action = evaluate_body_visibility(state, true, true, true, true, false, 1.0);
  KCD2S_CHECK(action.body_hidden);

  action = evaluate_body_visibility(state, true, true, false, false, false, 2.0);
  KCD2S_CHECK(action.unhide);
  KCD2S_CHECK(action.restored_visible);
  KCD2S_CHECK(action.screen_closed);
  KCD2S_CHECK(!action.reapply_loop);

  // Reopening a world-covering screen before the settle delay cancels the pending reapply.
  action = evaluate_body_visibility(state, true, false, true, true, false, 2.05);
  KCD2S_CHECK(!action.reapply_loop);

  action = evaluate_body_visibility(state, true, false, false, false, false, 3.0);
  KCD2S_CHECK(action.screen_closed);
  KCD2S_CHECK(!action.reapply_loop);
}

KCD2S_TEST(npc_ui_restore, detects_looping_animation_fields) {
  KCD2S_CHECK(is_looping_animation_field("1|1||SellerLoop|"));
  KCD2S_CHECK(is_looping_animation_field("12|1|idle_loop.caf"));
  KCD2S_CHECK(is_looping_animation_field("7|1"));
  KCD2S_CHECK(!is_looping_animation_field("1|0||Wave|"));
  KCD2S_CHECK(!is_looping_animation_field("12|0|wave.caf"));
  KCD2S_CHECK(!is_looping_animation_field(""));
  KCD2S_CHECK(!is_looping_animation_field("invalid"));
}

KCD2S_TEST(npc_ui_restore, game_unhiding_body_itself_still_triggers_silent_restore) {
  UiRestoreState state;

  // Body is hidden while a screen is open.
  auto action = evaluate_body_visibility(state, true, true, true, true, false, 20.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(!action.restored_visible);

  // Screen closes and the game unhides the body on its own.
  action = evaluate_body_visibility(state, true, false, false, false, false, 22.0);
  KCD2S_CHECK(!action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(action.restored_visible);
  KCD2S_CHECK(action.screen_closed);
  KCD2S_CHECK(!action.reapply_loop);

  // Subsequent visible tick before the settle delay remains steady.
  action = evaluate_body_visibility(state, true, false, false, false, false, 22.1);
  KCD2S_CHECK(!action.restored_visible);
  KCD2S_CHECK(!action.reapply_loop);

  // Settle reapply fires once even when the game unhid the body itself.
  action = evaluate_body_visibility(state, true, false, false, false, false,
                                    22.0 + kRestoreReapplyDelaySeconds);
  KCD2S_CHECK(action.reapply_loop);

  action = evaluate_body_visibility(state, true, false, false, false, false, 23.0);
  KCD2S_CHECK(!action.reapply_loop);
}

KCD2S_TEST(npc_ui_restore, stray_hide_without_screen_waits_grace_then_unhides_without_spam) {
  UiRestoreState state;

  auto action = evaluate_body_visibility(state, true, true, false, false, false, 100.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);

  action = evaluate_body_visibility(state, true, true, false, false, false, 101.9);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);

  action = evaluate_body_visibility(state, true, true, false, false, false, 102.0);
  KCD2S_CHECK(!action.body_hidden);
  KCD2S_CHECK(action.unhide);
  KCD2S_CHECK(action.restored_visible);

  // If the entity stays hidden despite unhide, it waits a fresh grace window instead of spamming.
  action = evaluate_body_visibility(state, true, true, false, false, false, 102.05);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);
}

KCD2S_TEST(npc_ui_restore, level_npc_never_unhidden_by_client_but_resets_when_shown) {
  UiRestoreState state;

  auto action = evaluate_body_visibility(state, true, true, true, true, true, 1.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);

  // Screen closes, level NPC remains hidden: client never forces Hide(false) on level NPCs.
  action = evaluate_body_visibility(state, true, true, false, false, true, 5.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(!action.restored_visible);

  // When the game shows the level NPC again, cached animation state resets cleanly and schedules
  // a one-shot settle reapply.
  action = evaluate_body_visibility(state, true, false, false, false, true, 5.5);
  KCD2S_CHECK(!action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(action.restored_visible);
  KCD2S_CHECK(!action.reapply_loop);

  action = evaluate_body_visibility(state, true, false, false, false, true,
                                    5.5 + kRestoreReapplyDelaySeconds);
  KCD2S_CHECK(action.reapply_loop);

  action = evaluate_body_visibility(state, true, false, false, false, true, 6.0);
  KCD2S_CHECK(!action.reapply_loop);
}

KCD2S_TEST(npc_ui_restore, replica_transform_skips_when_hidden_screen_covered_or_null_skeleton) {
  KCD2S_CHECK(can_update_replica_transform(true, false, false, true));
  KCD2S_CHECK(!can_update_replica_transform(false, false, false, true));
  KCD2S_CHECK(!can_update_replica_transform(true, true, false, true));
  KCD2S_CHECK(!can_update_replica_transform(true, false, true, true));
  KCD2S_CHECK(!can_update_replica_transform(true, false, false, false));
  KCD2S_CHECK(!can_update_replica_transform(true, true, true, false));
}

KCD2S_TEST(npc_ui_restore, missing_entity_reports_hidden_and_blocks_animation_drive) {
  UiRestoreState state;
  const auto action = evaluate_body_visibility(state, false, false, false, false, false, 1.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(!action.restored_visible);
  KCD2S_CHECK(!can_drive_npc_animation(false, action.body_hidden, false));
}

KCD2S_TEST(npc_ui_restore, unhide_with_pending_skeleton_waits_until_skeleton_is_live) {
  UiRestoreState state;
  AnimationWatchState watches{false, true, 9.0, 17};

  // Hidden while screen is open and skeleton is null.
  auto action = evaluate_body_visibility(state, true, true, true, true, false, 30.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!can_drive_npc_animation(true, action.body_hidden, false, true));

  // Screen closes and body unhides, but skeleton is still recreating on this tick.
  action = evaluate_body_visibility(state, true, true, false, false, false, 31.0);
  KCD2S_CHECK(action.unhide);
  KCD2S_CHECK(action.restored_visible);
  KCD2S_CHECK(!action.body_hidden);
  KCD2S_CHECK(!can_drive_npc_animation(true, action.body_hidden, false, false));
  KCD2S_CHECK(!can_update_replica_transform(true, action.body_hidden, false, false));

  // Clip-only watch is disarmed cleanly and reports no fragment watch.
  KCD2S_CHECK(!disarm_animation_watches_silently(watches));
  KCD2S_CHECK(!watches.clip_watched);
  KCD2S_CHECK_EQ(watches.clip_started, 0.0);
  KCD2S_CHECK_EQ(watches.clip_id, -1);

  // Next tick: skeleton is live and both simulator animation and replica transform can run.
  action = evaluate_body_visibility(state, true, false, false, false, false, 31.05);
  KCD2S_CHECK(!action.body_hidden);
  KCD2S_CHECK(can_drive_npc_animation(true, action.body_hidden, true, false));
  KCD2S_CHECK(can_update_replica_transform(true, action.body_hidden, false, true));
}

KCD2S_TEST(npc_ui_restore, delayed_screen_open_clear_preserves_screen_closed_signal) {
  UiRestoreState state;

  // Screen opens and covers the world while body is hidden.
  auto action = evaluate_body_visibility(state, true, true, true, true, false, 10.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.screen_closed);

  // world_covered clears two frames before screen_open clears.
  action = evaluate_body_visibility(state, true, true, true, false, false, 12.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(!action.screen_closed);
  KCD2S_CHECK(state.pending_screen_close);

  action = evaluate_body_visibility(state, true, true, true, false, false, 12.02);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(state.pending_screen_close);

  // When screen_open finally clears, the latched screen_closed edge fires together with unhide.
  action = evaluate_body_visibility(state, true, true, false, false, false, 12.04);
  KCD2S_CHECK(!action.body_hidden);
  KCD2S_CHECK(action.unhide);
  KCD2S_CHECK(action.restored_visible);
  KCD2S_CHECK(action.screen_closed);
  KCD2S_CHECK(!state.pending_screen_close);

  // Following visible tick does not repeat screen_closed.
  action = evaluate_body_visibility(state, true, false, false, false, false, 12.06);
  KCD2S_CHECK(!action.screen_closed);
  KCD2S_CHECK(!action.restored_visible);
}

KCD2S_TEST(npc_ui_restore, failed_screen_unhide_preserves_state_and_retries_with_backoff) {
  UiRestoreState state;

  evaluate_body_visibility(state, true, true, true, true, false, 1.0);

  // Screen closes and unhide is requested, but the engine keeps the entity hidden on tick 1.
  auto action = evaluate_body_visibility(state, true, true, false, false, false, 2.0);
  KCD2S_CHECK(action.unhide);
  KCD2S_CHECK(action.screen_closed);
  note_unhide_result(state, action, 2.0, false);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.restored_visible);
  KCD2S_CHECK(!action.screen_closed);
  KCD2S_CHECK(state.hidden_during_screen);
  KCD2S_CHECK(state.pending_screen_close);

  // Immediate next frame waits for the retry interval instead of spamming Hide(false).
  action = evaluate_body_visibility(state, true, true, false, false, false, 2.01);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);

  // After the retry interval elapses, unhide fires again with screen_closed still preserved.
  action = evaluate_body_visibility(state, true, true, false, false, false,
                                    2.0 + kScreenUnhideRetrySeconds);
  KCD2S_CHECK(action.unhide);
  KCD2S_CHECK(action.restored_visible);
  KCD2S_CHECK(action.screen_closed);
  note_unhide_result(state, action, 2.0 + kScreenUnhideRetrySeconds, true);
  KCD2S_CHECK(!action.body_hidden);
  KCD2S_CHECK_EQ(state.unhide_attempts, 0u);
  KCD2S_CHECK(!state.pending_screen_close);
}

KCD2S_TEST(npc_ui_restore, level_npc_recovers_after_post_screen_grace_with_bounded_attempts) {
  UiRestoreState state;

  // Level NPC hidden without a screen is never forced visible.
  auto action = evaluate_body_visibility(state, true, true, false, false, true, 1.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  action = evaluate_body_visibility(state, true, true, false, false, true, 20.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);

  // Hidden during a screen: waits out kLevelNpcHiddenGraceSeconds after screen closes.
  action = evaluate_body_visibility(state, true, true, true, true, true, 21.0);
  KCD2S_CHECK(action.body_hidden);
  action = evaluate_body_visibility(state, true, true, false, false, true, 22.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  action = evaluate_body_visibility(state, true, true, false, false, true,
                                    22.0 + kLevelNpcHiddenGraceSeconds - 0.1);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);

  // After grace elapses, fallback unhide fires and stays bounded if it keeps failing.
  double now = 22.0 + kLevelNpcHiddenGraceSeconds;
  for (unsigned attempt = 0; attempt < kMaxLevelNpcUnhideAttempts; ++attempt) {
    action = evaluate_body_visibility(state, true, true, false, false, true, now);
    KCD2S_CHECK(action.unhide);
    KCD2S_CHECK(action.screen_closed);
    note_unhide_result(state, action, now, false);
    KCD2S_CHECK(action.body_hidden);
    now += kLevelNpcHiddenGraceSeconds;
  }

  // Once the cap is reached, no further unhide attempts are issued.
  action = evaluate_body_visibility(state, true, true, false, false, true, now + 10.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);
}

KCD2S_TEST(npc_ui_restore, vendor_shop_haggle_close_transition_restores_vendor_animation) {
  UiRestoreState state;

  // Vendor shop screen opens (ItemTransfer covers world, pointer shown).
  auto action = evaluate_body_visibility(state, true, true, true, true, false, 50.0);
  KCD2S_CHECK(action.body_hidden);

  // Haggle dialogue temporarily hides ItemTransfer while screen_open remains true.
  action = evaluate_body_visibility(state, true, true, true, false, false, 52.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(state.pending_screen_close);

  // Closing the haggle/shop sequence clears screen_open, triggering unhide and screen_closed.
  action = evaluate_body_visibility(state, true, true, false, false, false, 55.0);
  KCD2S_CHECK(!action.body_hidden);
  KCD2S_CHECK(action.unhide);
  KCD2S_CHECK(action.restored_visible);
  KCD2S_CHECK(action.screen_closed);

  // Reapply loop fires once after settle delay.
  action = evaluate_body_visibility(state, true, false, false, false, false,
                                    55.0 + kRestoreReapplyDelaySeconds);
  KCD2S_CHECK(action.reapply_loop);
}
