// The HUD's common notices top right (its CommonEvent clip, the movie's g_CommonNotifMngr):
// ShowNotification, perks, combos, reputation and XP lines are drawn in it.
//
// After joining a world the game leaves that clip hidden (its single player story shows it
// later), so a resource's Hud.showNotification queued a line nobody saw (KCDS #37). A resource
// call that feeds the clip shows it again, unless a resource or the knocked-out HUD holds it
// hidden.
#pragma once

#include <string_view>

namespace kcds::runtime::hud {

inline constexpr std::string_view kCommonEventClip = "CommonEvent";

// Whether the resources' Hud call draws its line in the CommonEvent clip.
constexpr bool feeds_common_events(std::string_view call) {
  return call == "showNotification" || call == "notifyPerkUse" || call == "notifyPerk" ||
         call == "notifyCombo" || call == "notifyReputation" || call == "notifyXp";
}

}  // namespace kcds::runtime::hud
