// The piece a cut took off, as a static mesh of its own (.cgf) that can lie and fall in the world.
//
// The piece is taken out of the rewritten skin (skin_rewrite.hpp) with its texture coordinates,
// tangents and materials, in the pose the body has at that moment: each vertex is moved by its
// joints the way the engine moves the drawn skin. The file is written in the chunk versions the
// game's own static models use:
//   MtlName (0x1014), MeshSubsets (0x1017), DataStream (0x1016: type 15 half-float positions,
//   colour and texture coordinates, type 5 indices, type 6 tangents), Mesh (0x1000), Node (0x100B)
// Dev/tools/assets/blender/kcds_cgf.py describes their fields.
//
// The materials of clothes are drawn from one side only and a body of the game's physics needs a
// volume to weigh anything, so the model has each triangle a second time facing the other way, and
// its collision is a closed shell a few millimetres thick.
//
// Plain data, no game calls: any thread.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "../refit/skin_file.hpp"
#include "cut_mesh.hpp"

namespace kcds::runtime::appearance::cut {

// The vertices of a skin moved by its joints: `moves` holds for each joint of the file its place
// now times the inverse of its place at rest.
std::vector<float> posed(const std::vector<float>& vectors,
                         const std::vector<refit::Influence>& influences,
                         const std::vector<refit::Matrix34>& moves, bool directions);

struct FallenPiece {
  // The model's bytes; empty when nothing was cut off or the piece is not one a file can hold.
  std::vector<std::uint8_t> model;
  // The shell round the piece in the model's own space, for its collision.
  std::vector<float> positions;
  std::vector<std::uint16_t> indices;
  // The piece as cloth for the game's physics: every vertex of the model in its order, the
  // triangles of its front, and for each vertex the number of the part it hangs together with. No
  // triangles when it is too fine for that.
  std::vector<float> cloth;
  std::vector<std::uint16_t> cloth_indices;
  std::vector<int> cloth_parts;
  // Where the model's origin (the middle of the piece) lies in the world.
  Vector3 origin{};
  // The cloth it is made of, in square metres.
  float area = 0.0f;
};

// `skin`: the rewritten file `mesh` went into. `opened`: its vertices with the cut open
// (cut_opening.hpp moved_positions), still at rest. `material`: the game path of the material the
// piece is drawn with, without its extension.
FallenPiece fallen_piece(const std::vector<std::uint8_t>& skin, const CutMesh& mesh,
                         const std::vector<float>& opened,
                         const std::vector<refit::Matrix34>& moves, const std::string& material);

// Of each part of a piece's cloth the vertices on the spot nearest to `place` (the model's space).
std::vector<int> nearest_of_parts(const std::vector<float>& cloth, const std::vector<int>& parts,
                                  const Vector3& place);

}  // namespace kcds::runtime::appearance::cut
