// The clip volume file KCDS makes from a template's volume model: its mesh read, its BSP tree,
// the file put together.
#include "../clip_volume_file.hpp"

#include <algorithm>
#include <cstring>

#include "kcd2s/testkit.hpp"

namespace cv = kcds::runtime::prefabs::clip_volume_file;

namespace {

using Point = std::array<float, 3>;

void add_quad(cv::Mesh& mesh, const Point& a, const Point& b, const Point& c, const Point& d) {
  // a, b, c, d go round anticlockwise seen from outside: the triangles face out.
  const auto first = static_cast<std::uint32_t>(mesh.positions.size());
  mesh.positions.insert(mesh.positions.end(), {a, b, c, d});
  mesh.indices.insert(mesh.indices.end(),
                      {first, first + 1, first + 2, first, first + 2, first + 3});
}

// An extruded outline (anticlockwise from above) from z 0 to height, closed at both ends; the
// floor and the ceiling as the given triangles of the outline.
cv::Mesh extrude(const std::vector<std::array<float, 2>>& outline,
                 const std::vector<std::array<int, 3>>& caps, float height) {
  cv::Mesh mesh;
  for (std::size_t index = 0; index < outline.size(); ++index) {
    const auto& p = outline[index];
    const auto& q = outline[(index + 1) % outline.size()];
    add_quad(mesh, {p[0], p[1], 0.0f}, {q[0], q[1], 0.0f}, {q[0], q[1], height},
             {p[0], p[1], height});
  }
  for (const auto& cap : caps) {
    const auto first = static_cast<std::uint32_t>(mesh.positions.size());
    for (int corner = 0; corner < 3; ++corner) {
      const auto& p = outline[cap[corner]];
      mesh.positions.push_back({p[0], p[1], height});
    }
    // The ceiling faces up as the outline turns; the floor the other way.
    mesh.indices.insert(mesh.indices.end(), {first, first + 1, first + 2});
    const auto floor = static_cast<std::uint32_t>(mesh.positions.size());
    for (int corner = 2; corner >= 0; --corner) {
      const auto& p = outline[cap[corner]];
      mesh.positions.push_back({p[0], p[1], 0.0f});
    }
    mesh.indices.insert(mesh.indices.end(), {floor, floor + 1, floor + 2});
  }
  return mesh;
}

cv::Mesh box() {
  return extrude({{-3.0f, -6.0f}, {3.0f, -6.0f}, {3.0f, -3.0f}, {-3.0f, -3.0f}},
                 {{0, 1, 2}, {0, 2, 3}}, 3.0f);
}

// An L: a 6 x 2 bar along x and a 2 x 6 bar along y, sharing the corner at the origin.
cv::Mesh l_shape() {
  return extrude(
      {{0.0f, 0.0f}, {6.0f, 0.0f}, {6.0f, 2.0f}, {2.0f, 2.0f}, {2.0f, 6.0f}, {0.0f, 6.0f}},
      {{0, 1, 2}, {0, 2, 3}, {0, 3, 4}, {0, 4, 5}}, 3.0f);
}

bool in(const std::vector<cv::Node>& tree, float x, float y, float z) {
  const float point[3] = {x, y, z};
  return cv::inside(tree, point);
}

std::uint16_t to_half(float value) {
  // The halves these tests use are exact: whole and half metres below 2048.
  std::uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  const std::uint32_t sign = (bits >> 16) & 0x8000u;
  if ((bits & 0x7FFFFFFFu) == 0) {
    return static_cast<std::uint16_t>(sign);
  }
  const int exponent = int((bits >> 23) & 0xFFu) - 127 + 15;
  return static_cast<std::uint16_t>(sign | (std::uint32_t(exponent) << 10) |
                                    ((bits >> 13) & 0x3FFu));
}

template <class T>
void put(std::vector<std::uint8_t>& out, T value) {
  const auto* bytes = reinterpret_cast<const std::uint8_t*>(&value);
  out.insert(out.end(), bytes, bytes + sizeof(T));
}

struct TestChunk {
  std::uint16_t type;
  std::vector<std::uint8_t> data;
};

std::vector<std::uint8_t> chunk_file(const std::vector<TestChunk>& chunks) {
  std::vector<std::uint8_t> out = {'C', 'r', 'C', 'h'};
  put<std::uint32_t>(out, 0x746);
  put<std::uint32_t>(out, static_cast<std::uint32_t>(chunks.size()));
  put<std::uint32_t>(out, 16);
  std::size_t offset = 16 + chunks.size() * 16;
  std::vector<std::uint8_t> data;
  std::uint32_t id = 1;
  for (const auto& chunk : chunks) {
    put<std::uint16_t>(out, chunk.type);
    put<std::uint16_t>(out, 0x800);
    put<std::uint32_t>(out, id++);
    put<std::uint32_t>(out, static_cast<std::uint32_t>(chunk.data.size()));
    put<std::uint32_t>(out, static_cast<std::uint32_t>(offset + data.size()));
    data.insert(data.end(), chunk.data.begin(), chunk.data.end());
  }
  out.insert(out.end(), data.begin(), data.end());
  return out;
}

// The model's .cgfm as the game ships it: its vertices packed (stream 15, 16 bytes, the position
// in three halves first) and 16-bit indices (stream 5).
std::vector<std::uint8_t> packed_mesh_file(const cv::Mesh& mesh) {
  std::vector<std::uint8_t> vertices;
  for (int word : {0, 15, int(mesh.positions.size()), 16, 0, 0}) {
    put<std::int32_t>(vertices, word);
  }
  for (const auto& point : mesh.positions) {
    for (float axis : point) {
      put<std::uint16_t>(vertices, to_half(axis));
    }
    put<std::uint16_t>(vertices, to_half(1.0f));
    put<std::uint32_t>(vertices, 0xFFFFFFFFu);
    put<std::uint32_t>(vertices, 0);
  }
  std::vector<std::uint8_t> indices;
  for (int word : {0, 5, int(mesh.indices.size()), 2, 0, 0}) {
    put<std::int32_t>(indices, word);
  }
  for (const auto index : mesh.indices) {
    put<std::uint16_t>(indices, static_cast<std::uint16_t>(index));
  }
  return chunk_file({{0x1016, vertices}, {0x1016, indices}});
}

}  // namespace

KCD2S_TEST(clip_volume_file, a_box_is_six_planes_and_holds_its_inside) {
  const auto tree = cv::build_tree(box());
  KCD2S_CHECK(tree.size() == 6);
  KCD2S_CHECK(in(tree, 0.0f, -4.5f, 1.5f));
  KCD2S_CHECK(in(tree, 2.9f, -5.9f, 0.1f));
  KCD2S_CHECK(!in(tree, 0.0f, -4.5f, 3.2f));
  KCD2S_CHECK(!in(tree, 0.0f, -2.9f, 1.5f));
  KCD2S_CHECK(!in(tree, -3.1f, -4.5f, 1.5f));
  KCD2S_CHECK(!in(tree, 0.0f, -4.5f, -0.1f));
}

KCD2S_TEST(clip_volume_file, an_l_shaped_room_leaves_out_its_corner) {
  const auto tree = cv::build_tree(l_shape());
  KCD2S_CHECK(in(tree, 4.0f, 1.0f, 1.0f));
  KCD2S_CHECK(in(tree, 1.0f, 4.0f, 2.0f));
  KCD2S_CHECK(in(tree, 1.0f, 1.0f, 1.0f));
  // The corner the L goes round is outside, though inside the L's box.
  KCD2S_CHECK(!in(tree, 4.0f, 4.0f, 1.0f));
  KCD2S_CHECK(!in(tree, 5.9f, 2.1f, 1.0f));
  KCD2S_CHECK(!in(tree, 1.0f, 6.1f, 1.0f));
  KCD2S_CHECK(!in(tree, 1.0f, 1.0f, 3.1f));
}

KCD2S_TEST(clip_volume_file, nothing_without_triangles) {
  KCD2S_CHECK(cv::build_tree(cv::Mesh{}).empty());
  KCD2S_CHECK(!in(cv::build_tree(cv::Mesh{}), 0.0f, 0.0f, 0.0f));
}

KCD2S_TEST(clip_volume_file, a_packed_model_mesh_is_read_as_the_game_ships_it) {
  const cv::Mesh source = l_shape();
  cv::Mesh read;
  KCD2S_CHECK(cv::read_mesh(packed_mesh_file(source), read));
  KCD2S_CHECK(read.positions.size() == source.positions.size());
  KCD2S_CHECK(read.indices == source.indices);
  KCD2S_CHECK(read.positions[1] == source.positions[1]);
  // Not a chunk file, or one without its indices.
  cv::Mesh none;
  KCD2S_CHECK(!cv::read_mesh({1, 2, 3}, none));
}

KCD2S_TEST(clip_volume_file, the_volume_file_holds_the_mesh_the_export_flags_and_the_tree) {
  const auto mesh_file = packed_mesh_file(box());
  std::vector<std::uint8_t> flags(164, 0x5A);
  const auto model_file = chunk_file({{0x1015, flags}, {0x1000, std::vector<std::uint8_t>(8, 0)}});
  cv::Mesh mesh;
  KCD2S_CHECK(cv::read_mesh(mesh_file, mesh));
  const auto tree = cv::build_tree(mesh);
  const auto file = cv::volume_file(mesh_file, model_file, tree);
  KCD2S_CHECK(file.size() > 16);
  KCD2S_CHECK(std::memcmp(file.data(), "CrCh", 4) == 0);
  // Mesh, export flags and tree: four chunks.
  std::uint32_t count = 0;
  std::memcpy(&count, file.data() + 8, sizeof(count));
  KCD2S_CHECK(count == 4);
  // The mesh still reads from it, and its tree and flags are in it.
  cv::Mesh again;
  KCD2S_CHECK(cv::read_mesh(file, again));
  const auto tree_bytes = cv::tree_chunk(tree);
  KCD2S_CHECK(std::search(file.begin(), file.end(), tree_bytes.begin(), tree_bytes.end()) !=
              file.end());
  KCD2S_CHECK(std::search(file.begin(), file.end(), flags.begin(), flags.end()) != file.end());
  // No file from what is no chunk file.
  KCD2S_CHECK(cv::volume_file({1, 2}, model_file, tree).empty());
}
