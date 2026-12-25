#include "../knockout_clips.hpp"

#include "kcd2s/testkit.hpp"

namespace {

using namespace kcds::runtime::hud;

KCD2S_TEST(hud_knockout_clips, a_fight_shown_when_going_down_wakes_hidden) {
  KCD2S_CHECK(!visible_on_waking("CombatCursorCross", true));
  KCD2S_CHECK(!visible_on_waking("OpponentHealthBarContainer", true));
  KCD2S_CHECK(!visible_on_waking("OpponentHealthBreakContainer", true));
}

KCD2S_TEST(hud_knockout_clips, the_layout_gets_back_what_it_had) {
  KCD2S_CHECK(visible_on_waking("Compass", true));
  KCD2S_CHECK(visible_on_waking("Cursor", true));
  KCD2S_CHECK(visible_on_waking("CursorCross", true));
  KCD2S_CHECK(visible_on_waking("Stats", true));
  KCD2S_CHECK(!visible_on_waking("Compass", false));
  KCD2S_CHECK(!visible_on_waking("CombatCursorCross", false));
}

}  // namespace
