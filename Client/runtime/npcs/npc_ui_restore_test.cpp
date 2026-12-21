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
  auto action = evaluate_body_visibility(state, true, true, false, false, 10.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(!action.restored_visible);
  KCD2S_CHECK(!can_drive_npc_animation(true, action.body_hidden, true));

  // The game screen opens while the body is hidden and its skeleton drops.
  action = evaluate_body_visibility(state, true, true, true, false, 10.1);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(!action.restored_visible);
  KCD2S_CHECK(!can_drive_npc_animation(true, action.body_hidden, false));

  // The game screen closes while the body is still left hidden: unhide immediately on close
  // without waiting for the two-second fallback grace.
  action = evaluate_body_visibility(state, true, true, false, false, 15.0);
  KCD2S_CHECK(!action.body_hidden);
  KCD2S_CHECK(action.unhide);
  KCD2S_CHECK(action.restored_visible);

  // Restoring visibility silently disarms watches without sending an animation-end notification.
  const bool had_fragment = disarm_animation_watches_silently(watches);
  KCD2S_CHECK(had_fragment);
  KCD2S_CHECK(!watches.fragment_watched);
  KCD2S_CHECK(!watches.clip_watched);
  KCD2S_CHECK_EQ(watches.clip_started, 0.0);
  KCD2S_CHECK_EQ(watches.clip_id, -1);
  KCD2S_CHECK(!animation_end_sent);

  // Once unhidden with a live skeleton, animation queueing is allowed immediately.
  KCD2S_CHECK(can_drive_npc_animation(true, action.body_hidden, true));

  // On the following visible tick, restoration does not repeat.
  action = evaluate_body_visibility(state, true, false, false, false, 15.05);
  KCD2S_CHECK(!action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(!action.restored_visible);
}

KCD2S_TEST(npc_ui_restore, game_unhiding_body_itself_still_triggers_silent_restore) {
  UiRestoreState state;

  // Body is hidden while a screen is open.
  auto action = evaluate_body_visibility(state, true, true, true, false, 20.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(!action.restored_visible);

  // Screen closes and the game unhides the body on its own.
  action = evaluate_body_visibility(state, true, false, false, false, 22.0);
  KCD2S_CHECK(!action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(action.restored_visible);

  // Subsequent visible ticks remain steady.
  action = evaluate_body_visibility(state, true, false, false, false, 22.1);
  KCD2S_CHECK(!action.restored_visible);
}

KCD2S_TEST(npc_ui_restore, stray_hide_without_screen_waits_grace_then_unhides_without_spam) {
  UiRestoreState state;

  auto action = evaluate_body_visibility(state, true, true, false, false, 100.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);

  action = evaluate_body_visibility(state, true, true, false, false, 101.9);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);

  action = evaluate_body_visibility(state, true, true, false, false, 102.0);
  KCD2S_CHECK(!action.body_hidden);
  KCD2S_CHECK(action.unhide);
  KCD2S_CHECK(action.restored_visible);

  // If the entity stays hidden despite unhide, it waits a fresh grace window instead of spamming.
  action = evaluate_body_visibility(state, true, true, false, false, 102.05);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);
}

KCD2S_TEST(npc_ui_restore, level_npc_never_unhidden_by_client_but_resets_when_shown) {
  UiRestoreState state;

  auto action = evaluate_body_visibility(state, true, true, true, true, 1.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);

  // Screen closes, level NPC remains hidden: client never forces Hide(false) on level NPCs.
  action = evaluate_body_visibility(state, true, true, false, true, 5.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(!action.restored_visible);

  // When the game shows the level NPC again, cached animation state still resets cleanly.
  action = evaluate_body_visibility(state, true, false, false, true, 5.5);
  KCD2S_CHECK(!action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(action.restored_visible);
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
  const auto action = evaluate_body_visibility(state, false, false, false, false, 1.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!action.unhide);
  KCD2S_CHECK(!action.restored_visible);
  KCD2S_CHECK(!can_drive_npc_animation(false, action.body_hidden, false));
}

KCD2S_TEST(npc_ui_restore, unhide_with_pending_skeleton_waits_until_skeleton_is_live) {
  UiRestoreState state;
  AnimationWatchState watches{false, true, 9.0, 17};

  // Hidden while screen is open and skeleton is null.
  auto action = evaluate_body_visibility(state, true, true, true, false, 30.0);
  KCD2S_CHECK(action.body_hidden);
  KCD2S_CHECK(!can_drive_npc_animation(true, action.body_hidden, false));

  // Screen closes and body unhides, but skeleton is still recreating on this tick.
  action = evaluate_body_visibility(state, true, true, false, false, 31.0);
  KCD2S_CHECK(action.unhide);
  KCD2S_CHECK(action.restored_visible);
  KCD2S_CHECK(!action.body_hidden);
  KCD2S_CHECK(!can_drive_npc_animation(true, action.body_hidden, false));
  KCD2S_CHECK(!can_update_replica_transform(true, action.body_hidden, false, false));

  // Clip-only watch is disarmed cleanly and reports no fragment watch.
  KCD2S_CHECK(!disarm_animation_watches_silently(watches));
  KCD2S_CHECK(!watches.clip_watched);
  KCD2S_CHECK_EQ(watches.clip_started, 0.0);
  KCD2S_CHECK_EQ(watches.clip_id, -1);

  // Next tick: skeleton is live and both simulator animation and replica transform can run.
  action = evaluate_body_visibility(state, true, false, false, false, 31.05);
  KCD2S_CHECK(!action.body_hidden);
  KCD2S_CHECK(can_drive_npc_animation(true, action.body_hidden, true));
  KCD2S_CHECK(can_update_replica_transform(true, action.body_hidden, false, true));
}
