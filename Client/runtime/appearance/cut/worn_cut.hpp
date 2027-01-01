// Cuts in the clothes players wear (Player.cutModel; the NetworkPlayer field "modelCuts",
// kcd2s/integration/model_cuts.hpp), on the local body and on every replica.
//
// The skin the piece is drawn from is read from the player's own game, cut (cut_mesh.hpp), written
// with the shapes that open the cut (skin_rewrite.hpp) and put on in place of the original
// (worn_skin.hpp). The shapes' weights then follow the blades every frame, so the engine moves
// the cloth. When the cut is done the piece wears a skin with the open cut as its plain mesh, and
// a piece that was cut off becomes a body of its own where it hung (loose_pieces.hpp).
//
// Simulated cloth hangs a moment in its new skin before the blades come.
//
// A cut a script leads (Player.continueCut) keeps the skin with the shapes while the blades wait.
//
// A body first seen with cuts gets them done at once, all in one skin. The game dressing the body
// anew puts the original on again; each body is looked at every second and its cuts put back. A
// field without the cuts gives the piece its original skin.
//
// Engine thread; the cutting itself runs on a thread of its own.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../shape/worn_shape.hpp"
#include "blade_path.hpp"

namespace kcds::runtime::appearance::cut {

// The NetworkPlayer fields "modelCuts" and "modelCutSteps" of one player.
struct Fields {
  std::string_view cuts;
  std::string_view steps;
};

// Shows the cuts of the player `player`; `entity` is the player's body here, or null, and `actor`
// the actor whose clothes it wears. In the clothes as the layers on that body reshape them
// (shape::layers_on).
void show(std::uint32_t player, void* entity, void* actor, void* local, const Fields& fields,
          double now);

// The cuts a player's body shows now, for shape::show.
shape::Cuts shown_cuts(std::uint32_t player);

// The game's own path of a skin that body wears cut; any other path as it is.
std::string original_of(std::uint32_t player, const std::string& path);

// The shapes that hold its cuts open now, with their weights.
std::vector<std::pair<std::string, float>> shown_weights(std::uint32_t player);

// Where the blades of one of its cuts are in the world now, or were when they came to its end; none
// before they are there, and for a cut nobody saw being made here.
std::optional<BladeFrame> blades_of(std::uint32_t player, std::uint32_t cut, double now);

// Forgets the players not among `shown`, in the order of their ids, and moves the pieces cut off
// on.
void keep_only(const std::vector<std::uint32_t>& shown, double now);

// The world is left: its bodies and fallen pieces go with it.
void reset();

}  // namespace kcds::runtime::appearance::cut
