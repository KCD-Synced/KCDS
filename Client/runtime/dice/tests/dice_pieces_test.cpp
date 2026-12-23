#include "../dice_pieces.hpp"

#include <vector>

#include "kcd2s/testkit.hpp"

using kcds::runtime::dice::match_pieces;

KCD2S_TEST(dice_pieces, both_players_dice_and_the_cup) {
  const std::vector<std::uint32_t> own = {11, 12, 13, 14, 15, 16};
  const std::vector<std::uint32_t> theirs = {21, 22, 23, 24, 25, 26};
  const std::vector<std::uint32_t> pieces = match_pieces(own, theirs, 99);
  const std::vector<std::uint32_t> expected = {11, 12, 13, 14, 15, 16, 21, 22, 23, 24, 25, 26, 99};
  KCD2S_CHECK(pieces == expected);
}

KCD2S_TEST(dice_pieces, no_zeros_and_every_id_once) {
  // A die the game has not made yet has no entity, and a table may have no cup.
  const std::vector<std::uint32_t> own = {0, 11, 11};
  const std::vector<std::uint32_t> theirs = {11, 0, 21};
  const std::vector<std::uint32_t> pieces = match_pieces(own, theirs, 0);
  const std::vector<std::uint32_t> expected = {11, 21};
  KCD2S_CHECK(pieces == expected);
}

KCD2S_TEST(dice_pieces, none_without_a_match) {
  KCD2S_CHECK(match_pieces({}, {}, 0).empty());
}
