// What the HUD's clips get back when the local player wakes from a knock-out (resource_hud.cpp).
//
// While a player lies knocked out every HUD clip is held hidden, and each gets back the visibility
// it had when the player went down. The clips that show a fight are the game's own state, not a
// layout: the game hides them when the fight ends, which it does while the player lies there, but
// the hold keeps them hidden anyway and the stale "shown" came back on waking. The melee star with
// its direction arrows then stayed under the crosshair with nobody to fight (KCDS #41). Those
// clips wake hidden; the game shows them again with the next fight.
#pragma once

#include <string_view>

namespace kcds::runtime::hud {

// Whether the clip shows the state of a fight (Libs/UI/UIElements/HUD.xml <MovieClips>).
constexpr bool shows_a_fight(std::string_view clip) {
  return clip == "CombatCursorCross" || clip == "OpponentHealthBarContainer" ||
         clip == "OpponentHealthBreakContainer";
}

// The visibility a clip gets back on waking, from the one it had when the player went down.
constexpr bool visible_on_waking(std::string_view clip, bool visible_when_down) {
  return visible_when_down && !shows_a_fight(clip);
}

}  // namespace kcds::runtime::hud
