// The shapes of the models on the players' bodies (Player.setModelShape; the NetworkPlayer field
// "modelShapes", kcd2s/integration/model_shapes.hpp), on the local body and on every replica.
//
// Every skin a layer is for, the body's own, its hair and what it wears, is read from the player's
// own game and put on again with a shape for each part of the layer (shaped_skin.hpp). Once all of
// them are ready the shapes' weights go to the new values together, a little every frame, so the
// engine moves them as one. A piece put on later gets its shapes at once.
//
// A skin is made once for the layers it is in and shared by all who wear it. A body first seen with
// a shape has it without the change being seen. A layer that takes another file goes from the
// shape it had to the new one, both in the layer's time. Clothes that are cut are cut anew
// for a layer they have no shapes of. Vertices a layer places itself (ShapeFile::fitted) are there
// at once.
//
// The same copies show what a cut in the clothes bares of the skins under them (cut/uncovered.hpp).
//
// Engine thread; the skins are written on a thread of their own.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../../animation/bone_lengths.hpp"
#include "../../animation/joint_swings.hpp"
#include "../cut/worn_skin.hpp"
#include "shaped_skin.hpp"

namespace kcds::runtime::appearance::shape {

// The layers a body is shown with, also those that still go back, and a number that is another one
// after each change of them.
struct LayersOn {
  unsigned number = 0;
  const std::vector<Layer>& layers;
};

// Nothing for a body not seen before, until the files of the layers it came with are read.
std::optional<LayersOn> layers_on(std::uint32_t player, void* entity);

// The skins of the body itself among those it wears, in the order of their paths. Nothing while
// they are not read yet, one a frame.
std::optional<std::vector<BodySkin>> body_under(const std::vector<cut::worn::Worn>& skins,
                                                const std::vector<Layer>& layers);

// The cuts in the clothes on one body: what they bare, and the shapes that open them.
struct Cuts {
  std::vector<std::shared_ptr<const cut::Uncovered>> uncovered;
  std::size_t shapes = 0;
  // False while a piece is cut anew for other layers: a change of shape waits for it.
  bool ready = true;
  // The number of the layers (LayersOn) they were looked at for.
  unsigned layered = 0;
};

// What a body wears that can bare or cover something, in the order of the paths: `cuts` and the
// clothes without one. Nothing while clothes are not read yet, one a frame.
std::optional<cut::WornOver> worn_over(
    const std::vector<cut::worn::Worn>& skins, const std::vector<Layer>& layers,
    const std::vector<std::shared_ptr<const cut::Uncovered>>& cuts);

// Shows the shapes of the player `player`; `entity` is the player's body here, or null. After the
// cuts of the frame (cut/worn_cut.hpp), which put skins on too.
void show(std::uint32_t player, void* entity, const std::string& field, const Cuts& cuts,
          double now);

// The shapes that body has a weight for now.
std::vector<std::pair<std::string, float>> shown_weights(std::uint32_t player);
// The same once all of them are where they go.
std::vector<std::pair<std::string, float>> coming_weights(std::uint32_t player);

// Its changes of bone lengths and worn weapon positions, also for the inventory figure.
std::shared_ptr<const animation::bone_lengths::Changes> shown_pose(std::uint32_t player);

// How the layers have its joints swing.
animation::joint_swings::Swings shown_swings(std::uint32_t player);

// The game's own path of a skin that is worn with our shapes; any other path as it is.
std::string original_of(const std::string& path);

// Once a frame, after the bodies: forgets the players not among `shown`, in the order of
// their ids.
void keep_only(const std::vector<std::uint32_t>& shown, double now);

// The world is left and its bodies with it.
void reset();

}  // namespace kcds::runtime::appearance::shape
