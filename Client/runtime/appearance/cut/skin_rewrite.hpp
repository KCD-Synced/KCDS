// A character skin (.skin) of the game written again with a cut mesh and the shapes that open it.
//
// The file is a chunk file (refit/skin_file.hpp describes the container, the joints, the positions
// and the bone map). Beside those a skin holds, all of it by vertex or by triangle:
//   Mesh (0x1000)            the counts of vertices (+ 8), indices (+ 12) and subsets (+ 16)
//   DataStream (0x1016)      type 1 normals and type 2 texture coordinates (floats), types 3 and 4
//                            colours (bytes), type 5 indices, type 6 tangent and bitangent (8
//                            signed 16-bit fractions, the fourth and eighth the handedness)
//   MeshSubsets (0x1017)     a 16-byte head (count at + 4) and 36 bytes per material: first index,
//                            index count, first vertex, vertex count, material, radius, centre
//   IntFaces (0x2004), IntSkinVertices (0x2005) and ExtToIntMap (0x2006)
//                            the mesh once more for the engine's own skinning: triangles, 64-byte
//                            vertices after a 32-byte head (place + 12, joints + 36, weights + 44)
//                            and for each drawn vertex its number among those
//   MorphTargets (0x2002)    the shapes the engine can blend, cut_opening.hpp makes ours
//   BoneMeshes (0x3004)      for each joint a box and the vertices it holds
// Every other chunk is kept byte for byte. A vertex the cut left alone keeps its bytes too; a new
// one is mixed from the vertices it came from.
//
// Plain data, no game calls: any thread.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "../refit/skin_file.hpp"
#include "cut_mesh.hpp"
#include "cut_opening.hpp"

namespace kcds::runtime::appearance::cut {

// The joints a vertex mixed from others goes with, the heaviest four; `of` as its source names
// them.
refit::Influence mixed_influence(const std::array<refit::Influence, 3>& of, const Source& source);

struct SkinSurface {
  std::vector<float> positions;
  std::vector<float> normals;
  std::vector<std::uint32_t> indices;
};

// The triangles of one material.
struct SkinSubset {
  std::uint32_t first = 0;
  std::uint32_t count = 0;
  std::uint32_t material = 0;
};

// Where a skin's file has what it is drawn with: for each vertex two floats of the texture, a
// colour of four bytes (0 when it has none) and the eight fractions of the tangents.
struct SkinLook {
  std::size_t vertices = 0;
  std::size_t indices = 0;
  std::size_t texture = 0;
  std::size_t colours = 0;
  std::size_t tangents = 0;
  std::vector<SkinSubset> subsets;
};
bool read_look(const std::vector<std::uint8_t>& bytes, SkinLook& look);

struct FileChunk {
  std::uint16_t type = 0;
  std::uint16_t version = 0;
  std::int32_t id = 0;
  std::vector<std::uint8_t> data;
};
// Empty when a file cannot have so many.
std::vector<std::uint8_t> chunk_file(const std::vector<FileChunk>& chunks);

// The game's own shapes all have names that start with '#'.
struct NamedShape {
  std::string name;
  const Shape* shape = nullptr;
};

// The mesh of a skin. False when the file is not a skin this can also write.
bool read_surface(const std::vector<std::uint8_t>& bytes, SkinSurface& surface);

// The skin with its drawn vertices at `positions`, its normals and tangents turned as the surface
// around them turned. Its boxes and what the engine skins itself are left to rewrite_skin. Empty
// when it is no skin or has another number of vertices.
std::vector<std::uint8_t> placed_skin(const std::vector<std::uint8_t>& bytes,
                                      const std::vector<float>& positions);

// The groups each drawn vertex is hidden with, one bit each: 0 when it is in that group. False when
// the skin has none.
bool read_hiding_groups(const std::vector<std::uint8_t>& bytes, std::vector<std::uint8_t>& groups);

// The skin with these groups. Empty when it has another number of vertices, or none has groups.
std::vector<std::uint8_t> with_hiding_groups(const std::vector<std::uint8_t>& bytes,
                                             const std::vector<std::uint8_t>& groups);

// The mesh of a skin as it is, for rewrite_skin and settled_skin.
CutMesh uncut_mesh(const SkinSurface& surface);

// The skin with `mesh`, which was cut from its surface, and `shapes` before those it has: the game
// keeps the weights of some shapes of its own elsewhere, and then sets the weight of a shape after
// them for a later one. Empty when the file holds something this does not know, or more than the
// format's 65535 vertices came out.
std::vector<std::uint8_t> rewrite_skin(const std::vector<std::uint8_t>& bytes, const CutMesh& mesh,
                                       const std::vector<NamedShape>& shapes);

// A skin with the skeleton of the skin file `on`, each drawn vertex held by `influences`, numbered
// as that file's joints are. Its normals and tangents are turned by the rows of `rotation`. It is
// left in no group the game hides, but for the first person's. For what rewrite_skin wrote, where
// every vertex has an inner one of its own. Empty when a file is not such a skin or the counts
// differ.
std::vector<std::uint8_t> skin_held_by(const std::vector<std::uint8_t>& bytes,
                                       const std::array<Vector3, 3>& rotation,
                                       const std::vector<std::uint8_t>& on,
                                       const std::vector<refit::Influence>& influences);

// The skin once a cut is done, for good: `positions` (cut_opening.hpp moved_positions) in place of
// the mesh's own and nothing left of the piece that was cut off. It has none of the cut's shapes.
// Empty when it could not be written or nothing would be left of it.
std::vector<std::uint8_t> settled_skin(const std::vector<std::uint8_t>& bytes, const CutMesh& mesh,
                                       const std::vector<float>& positions);

// The shapes a skin has, by name, as the engine reads them.
struct ReadShape {
  std::string name;
  Shape shape;
};
bool read_shapes(const std::vector<std::uint8_t>& bytes, std::vector<ReadShape>& shapes);

}  // namespace kcds::runtime::appearance::cut
