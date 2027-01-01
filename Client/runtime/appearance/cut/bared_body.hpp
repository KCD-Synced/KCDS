// The parts of a man's own body that a cut in his clothes bares.
//
// A man's body is a skin for each of its parts, and the game takes a part off while he wears a
// piece in its place: under a coat he has neither arms nor a trunk, and a cut in it would show
// nothing. What the cuts bare of such a part (cut/uncovered.hpp bared_part) is put on him as a skin
// of its own, on an attachment of ours, and only that, so nothing of it can stick out of the cloth
// that is left. A woman's body is one skin that stays on under her clothes.
//
// Engine thread; the skins are written on a thread of their own.
#pragma once

#include <cstdint>

#include "../shape/worn_shape.hpp"

namespace kcds::runtime::appearance::cut::bared_body {

// The game paths of these skins begin with this; the shapes of the body reshape them too.
inline constexpr const char* kFolder = "objects/kcds_bared/";

// Every frame, for each man's body that is drawn and its figure in the inventory: `entity` is that
// body or figure, `body` the player's body, whose layers it has, and `cuts` what shown_cuts() says
// of the player. Before the shapes of the frame.
void show(std::uint32_t player, void* entity, void* body, const shape::Cuts& cuts, double now);

// Once a frame, after them: takes the next skin that is written and forgets the bodies not shown.
void keep_shown(double now);

// The world is left and its bodies with it.
void reset();

}  // namespace kcds::runtime::appearance::cut::bared_body
