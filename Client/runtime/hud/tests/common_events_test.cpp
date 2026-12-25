#include "../common_events.hpp"

#include "kcd2s/testkit.hpp"

namespace {

using namespace kcds::runtime::hud;

KCD2S_TEST(hud_common_events, notices_drawn_in_the_common_clip_show_it) {
  KCD2S_CHECK(feeds_common_events("showNotification"));
  KCD2S_CHECK(feeds_common_events("notifyPerkUse"));
  KCD2S_CHECK(feeds_common_events("notifyPerk"));
  KCD2S_CHECK(feeds_common_events("notifyCombo"));
  KCD2S_CHECK(feeds_common_events("notifyReputation"));
  KCD2S_CHECK(feeds_common_events("notifyXp"));
}

KCD2S_TEST(hud_common_events, other_hud_calls_leave_it) {
  KCD2S_CHECK(!feeds_common_events("showBanner"));
  KCD2S_CHECK(!feeds_common_events("notifyEventResult"));
  KCD2S_CHECK(!feeds_common_events("clearNotifications"));
  KCD2S_CHECK(!feeds_common_events("showTutorial"));
  KCD2S_CHECK(!feeds_common_events(""));
}

}  // namespace
