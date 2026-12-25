// The file the game loads a clip volume from, made from a template's own volume model.
//
// A level's ClipVolume entity names a file the level's export wrote
// (<ClipVolume GeometryFileName="%level%/Brush/clipvolume_N.cgf" Flags="68"/>): a chunk file
// (CrCh 0x746) with the volume's mesh and its BSP tree (chunk 0x3009), in the volume's own frame.
// CClipVolumeProxy::LoadFromFile reads the mesh as its render mesh (the stencil of the rooms) and
// the tree for its inside test, and the clip volume manager answers from that test whether the
// camera is inside a building (WHGame 1.5.5). A template's ClipVolume object holds only its model
// (SourceGeometry, cv_*.cgf with its mesh in the .cgfm beside it), which has no tree: this builds
// the tree from the model's triangles and puts it in a file with the model's mesh.
//
// The tree (chunk 0x3009, version 1): an int count, then per node a plane (normal x, y, z and d,
// n.p + d > 0 in front) and the indices of the node in front and behind. -1 in front is outside,
// -1 behind is inside: a solid-leaf tree, as the game's own files are.
//
// Pure.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace kcds::runtime::prefabs::clip_volume_file {

struct Mesh {
  std::vector<std::array<float, 3>> positions;
  std::vector<std::uint32_t> indices;
};

struct Node {
  float normal[3] = {0.0f, 0.0f, 0.0f};
  float distance = 0.0f;
  std::int32_t front = -1;
  std::int32_t back = -1;
};

// The mesh of a chunk file: its positions (stream 0, three floats, or stream 15, the game's
// packed vertex with its position in three halves) and its indices (stream 5, 16 or 32 bits).
// False when either is missing.
bool read_mesh(const std::vector<std::uint8_t>& file, Mesh& out);

// The solid-leaf BSP tree of a closed mesh; empty for a mesh without triangles.
std::vector<Node> build_tree(const Mesh& mesh);

// Whether a point (in the volume's frame) is inside the tree's volume.
bool inside(const std::vector<Node>& tree, const float point[3]);

// The tree as the game's chunk 0x3009 holds it.
std::vector<std::uint8_t> tree_chunk(const std::vector<Node>& tree);

// The volume's file: every chunk of the mesh file (the .cgfm), the export flags chunk (0x1015) of
// the model file (the .cgf) and the tree. Empty when either file is no chunk file.
std::vector<std::uint8_t> volume_file(const std::vector<std::uint8_t>& mesh_file,
                                      const std::vector<std::uint8_t>& model_file,
                                      const std::vector<Node>& tree);

}  // namespace kcds::runtime::prefabs::clip_volume_file
