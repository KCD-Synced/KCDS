// The pieces a dice match plays with in the local player's game: both players' dice and the
// table's cup, by entity id.
//
// The game makes every die of the minigame as an item entity, and the cup can be one of the
// level's items. With the level's items turned off (World.setLevelItemsEnabled) the ground items'
// sweep took them for loose level items: it hid them, and the still entities right under them (the
// board on the table) as their pile's looks. The sweep leaves these pieces as the game has them,
// as it leaves a crafting station's tools.
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace kcds::runtime::dice {

// The pieces of a match from the local player's dice, the other player's and the cup: every id
// once, none of them 0 (a die the game has not made yet, or no cup).
inline std::vector<std::uint32_t> match_pieces(const std::vector<std::uint32_t>& own,
                                               const std::vector<std::uint32_t>& theirs,
                                               std::uint32_t cup) {
  std::vector<std::uint32_t> pieces;
  pieces.reserve(own.size() + theirs.size() + 1);
  const auto add = [&pieces](std::uint32_t id) {
    if (id != 0 && std::find(pieces.begin(), pieces.end(), id) == pieces.end()) {
      pieces.push_back(id);
    }
  };
  for (const std::uint32_t id : own) {
    add(id);
  }
  for (const std::uint32_t id : theirs) {
    add(id);
  }
  add(cup);
  return pieces;
}

}  // namespace kcds::runtime::dice
