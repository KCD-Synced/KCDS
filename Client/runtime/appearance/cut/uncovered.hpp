// What a cut in a worn piece bares: the vertices of the body and of the clothes under it that the
// game hides as long as the piece is worn.
//
// The game hides them by groups: a vertex is in a group when that group's bit of the fourth byte of
// its colour is 0, and is not drawn while the body wears something that hides the group. A group is
// as large as a whole kind of clothing, so a skirt cut at the knee still hides the calves, also
// when other clothes nobody sees hide them too. Bared vertices are taken out of the groups in a
// copy of their skin (bared_skin). Those under what is left of the piece, or under other clothes,
// stay hidden and cannot stick out. Near the hem and at the border of other clothes some of what
// lies close under them has to show as well, or one would see holes; those vertices are moved in a
// little (tucked).
//
// Plain data, no game calls: any thread.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "cloth_surface.hpp"
#include "cut_mesh.hpp"
#include "near_places.hpp"

namespace kcds::runtime::appearance::cut {

struct Uncovered {
  // The model that is cut (the name Player.cutModel takes) and a number no other cut has.
  std::string model;
  std::uint32_t id = 0;
  // The vertices of the piece at rest: those that fell and those still on the body.
  NearPlaces fallen;
  NearPlaces kept;
  // The whole piece at rest.
  std::shared_ptr<const ClothSurface> piece;
  // Those on the cut, and how far each moves as it opens, metres.
  std::vector<Vector3> edge;
  std::vector<float> opened;
  // A script leads the cut and it is not at its end: the piece still hangs there.
  bool hangs = false;
};

// Clothes without a cut: the skin's game path, the file that fits it to the body, if any, and its
// surface at rest.
struct Cloth {
  std::string path;
  std::string fit;
  ClothSurface surface;
};

// What is worn beside a skin.
struct WornOver {
  std::vector<std::shared_ptr<const Uncovered>> cuts;
  std::vector<std::shared_ptr<const Cloth>> clothes;
};

// `opened`: the mesh's vertices with the cut open (cut_opening.hpp moved_positions).
Uncovered uncovered_by(const CutMesh& mesh, const std::vector<float>& opened);

// Whether a cut bares what lies at `place` under the piece.
bool bares(const Uncovered& cut, const Vector3& place);

// Whether `place`, where the skin faces along `normal`, shows with all that is worn: each cut piece
// over it bares it there, and no other clothes cover it. Also what lies close under a piece nearer
// than `under_cut` to where it is cut.
bool is_bared(const WornOver& over, const Vector3& place, const Vector3& normal,
              float under_cut = 0.0f);

// How far a place that shows is moved in, so that it does not stick out through the cloth still
// over it when the body moves. Nothing where the cloth fell.
float tucked(const WornOver& over, const Vector3& place, const Vector3& normal);

// The surface of a skin at rest, empty when it is none; `places`: where its vertices lie instead,
// when there are as many.
ClothSurface surface_of(const std::vector<std::uint8_t>& bytes,
                        const std::vector<float>* places = nullptr);

// The skin with the vertices that are bared out of every group and tucked in under the cloth.
// Empty when there are none or it is no skin.
std::vector<std::uint8_t> bared_skin(const std::vector<std::uint8_t>& bytes, const WornOver& over);

// What is bared of a part of the body that the clothes replaced, so that the body has none of it:
// only those triangles of its skin, tucked in under the cloth, and some way on under it, so that
// one does not see it end when one looks in at the cut. Empty when there are none or it is
// no skin.
std::vector<std::uint8_t> bared_part(const std::vector<std::uint8_t>& bytes, const WornOver& over);

}  // namespace kcds::runtime::appearance::cut
