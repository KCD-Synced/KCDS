// How much of the cuts this computer shows: the player's choice on the KCDS settings page, kept in
// %LOCALAPPDATA%\KCDS\model-cuts.json. Auto, the default, follows the detail of characters in
// the game's graphics settings. It changes how a cut is shown here, never the cut itself.
#pragma once

#include <cstddef>

namespace kcds::runtime::appearance::cut {

enum class Quality { Auto, High, Medium, Low };

struct Limits {
  // The shapes a cut opens with.
  int steps;
  // Farther from the local player than this, and beyond so many opening at once, a cut is shown
  // done: it neither opens nor drops its piece.
  float metres;
  std::size_t openings;
  // How many fallen pieces lie at once.
  std::size_t pieces;

  constexpr bool can_open(float distance_squared, std::size_t active) const {
    return distance_squared <= metres * metres && active < openings;
  }
};

constexpr Limits limits(Quality quality) {
  switch (quality) {
    case Quality::Low:
      return {6, 12.0f, 2, 4};
    case Quality::Medium:
      return {10, 25.0f, 4, 12};
    default:
      return {16, 40.0f, 8, 24};
  }
}

// `detail`: the game's sys_spec_Characters, 1 (low) to 5.
constexpr Quality quality_for(int detail) {
  if (detail <= 1) {
    return Quality::Low;
  }
  return detail <= 3 ? Quality::Medium : Quality::High;
}

// The settings page and the cuts run on the engine thread.
Quality chosen_quality();
void choose_quality(Quality value);
// The choice, or for Auto what the game's settings ask for.
Quality quality();

}  // namespace kcds::runtime::appearance::cut
