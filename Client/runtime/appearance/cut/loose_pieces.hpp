// The pieces cuts took off (worn_cut.hpp), each a body of its own in the world made from the
// model fallen_piece.hpp writes. It falls as cloth and lies for the time its cut gives it, or it
// hangs from a player's hand for as long as a script wants (Player.setModelPiece).
//
// Cloth hangs by the spot nearest to the hand, which goes there in a moment; a piece too fine to
// be cloth is moved whole.
//
// Engine thread.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "fallen_piece.hpp"
#include "kcd2s/integration/model_cuts.hpp"
#include "worn_skin.hpp"

namespace kcds::runtime::appearance::cut::loose_pieces {

// Where a piece comes from.
struct Source {
  std::uint32_t player = 0;
  // The local player's own body.
  bool own = false;
  const kcd2s::integration::ModelCut& cut;
  const worn::Worn& worn;
  // The speed it leaves the body with.
  std::array<float, 3> speed{};
};

// Puts the piece into the world where it hung on the body.
void drop(const Source& source, const FallenPiece& fallen, double now);

// The player's cuts as the server has them now: they say who holds the pieces and which are gone.
// A piece whose cut is not among them is let go.
void follow(std::uint32_t player, const std::vector<kcd2s::integration::ModelCut>& cuts);

// Every frame: moves the pieces on and takes away those that have lain long enough, and the
// oldest beyond `most`. `body_of` gives a player's body here, or null.
void tick(const std::function<void*(std::uint32_t)>& body_of, std::size_t most, double now);

// Whether a piece of the player's clothes was made before those had their colours, and giving it
// the ones of `worn`, which is on the body now.
bool wants_colours(std::uint32_t player);
void colour(std::uint32_t player, std::uint32_t cut, const worn::Worn& worn);

// Whether the piece of this cut is among them.
bool has(std::uint32_t player, std::uint32_t cut);

enum class PieceState { Lies, Held, Gone };

// A piece of the local player's own clothes that came to lie or into a hand, or is gone: the cut,
// the place and its cloth in square metres. The server tells its scripts (modelPieceFallen).
struct Landed {
  PieceState state = PieceState::Lies;
  std::uint32_t cut = 0;
  std::array<float, 3> position{};
  float area = 0.0f;
};
// Hands each to `send`, again the next time while it returns false.
void tell_landed(const std::function<bool(const Landed&)>& send);

// The world is left and the pieces go with it.
void reset();

}  // namespace kcds::runtime::appearance::cut::loose_pieces
