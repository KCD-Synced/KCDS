#include "../held_clips.hpp"

#include "kcd2s/testkit.hpp"

using kcds::runtime::hud::HeldClips;

KCD2S_TEST(held_clips, a_clip_gets_back_the_visibility_it_had) {
  HeldClips clips;
  clips.hold("Stats", true, false);
  clips.hold("Stats", false, false);
  KCD2S_CHECK(clips.release("Stats", false) == true);
  clips.hold("Crime", false, false);
  KCD2S_CHECK(clips.release("Crime", false) == false);
}

KCD2S_TEST(held_clips, a_show_the_game_makes_during_the_hold_is_kept) {
  HeldClips clips;
  // Hidden by the game for a moment when the hold began.
  clips.hold("Stats", false, false);
  clips.hold("Stats", true, false);
  clips.hold("Stats", false, false);
  KCD2S_CHECK(clips.release("Stats", false) == true);
}

KCD2S_TEST(held_clips, a_show_in_the_frame_of_the_release_is_kept) {
  HeldClips clips;
  clips.hold("Compass", false, false);
  KCD2S_CHECK(clips.release("Compass", true) == true);
}

KCD2S_TEST(held_clips, a_clip_held_shown_follows_a_hide_the_game_makes) {
  HeldClips clips;
  clips.hold("Cursor", true, true);
  clips.hold("Cursor", false, true);
  clips.hold("Cursor", true, true);
  KCD2S_CHECK(clips.release("Cursor", true) == false);
}

KCD2S_TEST(held_clips, a_change_of_the_held_visibility_is_not_the_games) {
  HeldClips clips;
  clips.hold("Cursor", false, true);
  // Held hidden from now on: seen shown, as it was set.
  clips.hold("Cursor", true, false);
  clips.hold("Cursor", false, false);
  KCD2S_CHECK(clips.release("Cursor", false) == false);
}

KCD2S_TEST(held_clips, a_settled_clip_gets_that_back) {
  HeldClips clips;
  clips.hold("CombatCursorCross", true, false);
  clips.settle("CombatCursorCross", false);
  KCD2S_CHECK(clips.release("CombatCursorCross", std::nullopt) == false);
}

KCD2S_TEST(held_clips, a_clip_not_held_gets_nothing_back) {
  HeldClips clips;
  KCD2S_CHECK(!clips.release("Stats", true).has_value());
  clips.hold("Stats", true, false);
  KCD2S_CHECK(clips.holds("Stats"));
  clips.clear();
  KCD2S_CHECK(!clips.holds("Stats"));
  KCD2S_CHECK(!clips.release("Stats", false).has_value());
}
