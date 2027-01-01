#include "../../../studio/cgf_mesh.hpp"
#include "../fallen_piece.hpp"
#include "../prepared_cut.hpp"
#include "../skin_rewrite.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "kcd2s/testkit.hpp"

using namespace kcds::runtime::appearance::cut;
using kcds::runtime::appearance::Vector3;
namespace refit = kcds::runtime::appearance::refit;

namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr int kCells = 10;
constexpr std::uint32_t kVertices = (kCells + 1) * (kCells + 1);

template <class T>
void append(Bytes& bytes, const T& value) {
  const auto* first = reinterpret_cast<const std::uint8_t*>(&value);
  bytes.insert(bytes.end(), first, first + sizeof(value));
}

template <class T>
T get(const Bytes& bytes, std::size_t offset) {
  T value{};
  std::memcpy(&value, &bytes[offset], sizeof(value));
  return value;
}

struct Chunk {
  std::uint16_t type;
  std::uint16_t version;
  Bytes data;
};

Bytes file_of(const std::vector<Chunk>& chunks) {
  Bytes out;
  out.insert(out.end(), {'C', 'r', 'C', 'h'});
  append(out, std::uint32_t(0x746));
  append(out, std::uint32_t(chunks.size()));
  append(out, std::uint32_t(16));
  std::uint32_t at = 16 + std::uint32_t(chunks.size()) * 16;
  std::int32_t id = 1;
  for (const Chunk& chunk : chunks) {
    append(out, chunk.type);
    append(out, chunk.version);
    append(out, id++);
    append(out, std::uint32_t(chunk.data.size()));
    append(out, at);
    at += std::uint32_t(chunk.data.size());
  }
  for (const Chunk& chunk : chunks) {
    out.insert(out.end(), chunk.data.begin(), chunk.data.end());
  }
  return out;
}

Bytes stream(std::uint32_t type, std::uint32_t count, std::uint32_t size) {
  Bytes out;
  for (const std::uint32_t value : {0u, type, count, size, 0u, 0u}) {
    append(out, value);
  }
  return out;
}

// The inner vertices are numbered backwards, as the game's own differ from the drawn ones.
std::uint32_t inner(std::uint32_t vertex) {
  return kVertices - 1 - vertex;
}

float place(std::uint32_t vertex, int axis) {
  const std::uint32_t column = vertex % (kCells + 1);
  const std::uint32_t row = vertex / (kCells + 1);
  return axis == 1 ? 0.0f : float(axis == 0 ? column : row) / float(kCells) - 0.5f;
}

// Two joints without parents, both at the origin.
Bytes joints() {
  Bytes bones(32 + 2 * 584, 0);
  for (std::size_t joint = 0; joint < 2; ++joint) {
    const std::size_t record = 32 + joint * 584;
    bones[record + 312] = joint == 0 ? 'l' : 'r';
    const float bind[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    std::memcpy(&bones[record + 264], bind, sizeof(bind));
  }
  return bones;
}

// The groups the game can hide the two halves of the cloth with, a cleared bit for each.
std::uint8_t groups_of(bool right) {
  return right ? 0xFB : 0xFE;
}

// A square metre of cloth in the x-z plane with two materials (the lower and the upper half) on
// two joints, its left half held by one and its right half by the other, and one shape that lifts
// the right half by up to 10 cm.
Bytes cloth_skin() {
  std::vector<std::uint32_t> indices;
  for (std::uint32_t row = 0; row < kCells; ++row) {
    for (std::uint32_t column = 0; column < kCells; ++column) {
      const std::uint32_t a = row * (kCells + 1) + column;
      const std::uint32_t d = a + kCells + 1;
      indices.insert(indices.end(), {a, a + 1, d + 1, a, d + 1, d});
    }
  }
  Bytes positions = stream(0, kVertices, 12);
  Bytes normals = stream(1, kVertices, 12);
  Bytes texture = stream(2, kVertices, 8);
  Bytes colours = stream(3, kVertices, 4);
  Bytes tangents = stream(6, kVertices, 16);
  Bytes bone_map = stream(9, kVertices, 12);
  Bytes inner_vertices(32 + kVertices * 64, 0);
  Bytes inner_map;
  for (std::uint32_t vertex = 0; vertex < kVertices; ++vertex) {
    const bool right = place(vertex, 0) > 0.0f;
    for (int axis = 0; axis < 3; ++axis) {
      const float value = place(vertex, axis);
      append(positions, value);
      std::memcpy(&inner_vertices[32 + inner(vertex) * 64 + 12 + std::size_t(axis) * 4], &value, 4);
      append(normals, axis == 1 ? -1.0f : 0.0f);
    }
    append(texture, place(vertex, 0) + 0.5f);
    append(texture, place(vertex, 2) + 0.5f);
    colours.insert(colours.end(), {std::uint8_t(right ? 200 : 100), 0, 0, groups_of(right)});
    for (const int value : {32767, 0, 0, -32767, 0, 0, 32767, -32767}) {
      append(tangents, std::int16_t(value));
    }
    const std::uint16_t joint = right ? 1 : 0;
    for (const std::uint16_t value :
         {joint, std::uint16_t(0), std::uint16_t(0), std::uint16_t(0)}) {
      append(bone_map, value);
    }
    bone_map.insert(bone_map.end(), {255, 0, 0, 0});
    std::memcpy(&inner_vertices[32 + inner(vertex) * 64 + 36], &joint, 2);
    const float whole = 1.0f;
    std::memcpy(&inner_vertices[32 + inner(vertex) * 64 + 44], &whole, 4);
    append(inner_map, std::uint16_t(inner(vertex)));
  }
  Bytes drawn = stream(5, std::uint32_t(indices.size()), 2);
  Bytes faces;
  for (const std::uint32_t index : indices) {
    append(drawn, std::uint16_t(index));
    append(faces, std::uint16_t(inner(index)));
  }
  Bytes mesh(140, 0);
  const std::uint32_t counts[3] = {kVertices, std::uint32_t(indices.size()), 2};
  std::memcpy(&mesh[8], counts, sizeof(counts));
  Bytes subsets;
  const std::uint32_t half = std::uint32_t(indices.size()) / 2;
  for (const std::uint32_t value : {0u, 2u, 0u, 0u}) {
    append(subsets, value);
  }
  for (std::uint32_t subset = 0; subset < 2; ++subset) {
    for (const std::uint32_t value : {subset * half, half, 0u, kVertices, subset}) {
      append(subsets, value);
    }
    for (int k = 0; k < 4; ++k) {
      append(subsets, 0.5f);
    }
  }
  // The shape: every vertex right of the middle, one range per row.
  Bytes shapes;
  append(shapes, std::uint32_t(1));
  append(shapes, std::uint32_t(0xFFFFFFFF));
  append(shapes, std::uint32_t(7));
  const std::uint32_t moved = (kCells + 1) * (kCells / 2);
  append(shapes, moved);
  append(shapes, moved);
  for (const float value : {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.1f}) {
    append(shapes, value);
  }
  append(shapes, std::uint32_t(kCells + 1));
  append(shapes, 0.1f);
  for (const char letter : {'#', 's', 'h', 'a', 'p', 'e', '\0'}) {
    shapes.push_back(std::uint8_t(letter));
  }
  for (std::uint16_t row = 0; row <= kCells; ++row) {
    append(shapes, std::uint16_t(row * (kCells + 1) + kCells / 2 + 1));
    append(shapes, std::uint16_t((row + 1) * (kCells + 1)));
  }
  for (std::uint32_t vertex = 0; vertex < moved; ++vertex) {
    shapes.insert(shapes.end(), {0, 0, 255});
  }
  Bytes bone_mesh(32, 0);
  return file_of({{0x2000, 0x800, joints()},
                  {0x2005, 0x800, inner_vertices},
                  {0x2004, 0x800, faces},
                  {0x2006, 0x800, inner_map},
                  {0x2002, 0x802, shapes},
                  {0x3004, 0x801, bone_mesh},
                  {0x1000, 0x802, mesh},
                  {0x1017, 0x800, subsets},
                  {0x1016, 0x801, positions},
                  {0x1016, 0x801, normals},
                  {0x1016, 0x801, texture},
                  {0x1016, 0x801, colours},
                  {0x1016, 0x801, drawn},
                  {0x1016, 0x801, tangents},
                  {0x1016, 0x801, bone_map}});
}

CutLine circle_line() {
  CutLine line;
  line.closed = true;
  for (int index = 0; index < 40; ++index) {
    const float angle = 6.2831853f * float(index) / 40.0f;
    line.points.push_back({0.23f * std::cos(angle) + 0.013f, 0.23f * std::sin(angle)});
  }
  return line;
}

struct Made {
  Bytes original = cloth_skin();
  SkinSurface surface;
  CutMesh mesh;
  Opening opening;
  std::vector<std::string> names;
  Bytes cut;
};

Made make() {
  Made made;
  const CutLine line = circle_line();
  // A failure leaves `cut` empty, which every test looks at first.
  if (!read_surface(made.original, made.surface) ||
      !cut_mesh(made.surface.positions, made.surface.indices, line, made.mesh)) {
    return made;
  }
  made.opening = make_opening(made.mesh, line, made.surface.normals, OpeningSettings{});
  std::vector<NamedShape> shapes;
  for (std::size_t step = 0; step < made.opening.steps.size(); ++step) {
    shapes.push_back({"#kcds_cut_" + std::to_string(step), &made.opening.steps[step]});
  }
  made.cut = rewrite_skin(made.original, made.mesh, shapes);
  return made;
}

// Where the first chunk of a type lies (for a stream also of the stream's type), or 0.
std::size_t chunk_at(const Bytes& bytes, std::uint16_t type, int stream_type = -1) {
  const auto count = get<std::uint32_t>(bytes, 8);
  for (std::uint32_t index = 0; index < count; ++index) {
    const std::size_t entry = 16 + std::size_t(index) * 16;
    const std::size_t at = get<std::uint32_t>(bytes, entry + 12);
    if (get<std::uint16_t>(bytes, entry) == type &&
        (stream_type < 0 || get<std::uint32_t>(bytes, at + 4) == std::uint32_t(stream_type))) {
      return at;
    }
  }
  return 0;
}

}  // namespace

KCD2S_TEST(skin_rewrite, the_cut_mesh_can_be_read_back) {
  const Made made = make();
  KCD2S_CHECK(!made.cut.empty());
  SkinSurface again;
  KCD2S_CHECK(read_surface(made.cut, again));
  KCD2S_CHECK(again.positions == made.mesh.positions);
  KCD2S_CHECK(again.indices == made.mesh.indices);
  const std::size_t mesh = chunk_at(made.cut, 0x1000);
  KCD2S_CHECK(get<std::uint32_t>(made.cut, mesh + 8) == made.mesh.sources.size());
  KCD2S_CHECK(get<std::uint32_t>(made.cut, mesh + 12) == made.mesh.indices.size());
}

KCD2S_TEST(skin_rewrite, triangles_keep_their_material) {
  const Made made = make();
  KCD2S_CHECK(!made.cut.empty());
  const std::size_t subsets = chunk_at(made.cut, 0x1017) + 16;
  const auto lower = get<std::uint32_t>(made.cut, subsets + 4);
  KCD2S_CHECK(get<std::uint32_t>(made.cut, subsets + 36) == lower);
  KCD2S_CHECK(lower + get<std::uint32_t>(made.cut, subsets + 40) == made.mesh.indices.size());
  for (std::size_t corner = 0; corner < made.mesh.indices.size(); ++corner) {
    const float height = made.mesh.positions[made.mesh.indices[corner] * 3 + 2];
    KCD2S_CHECK(corner < lower ? height < 1e-5f : height > -1e-5f);
  }
}

KCD2S_TEST(skin_rewrite, new_vertices_carry_everything_over) {
  const Made made = make();
  KCD2S_CHECK(!made.cut.empty());
  const std::size_t texture = chunk_at(made.cut, 0x1016, 2) + 24;
  const std::size_t normals = chunk_at(made.cut, 0x1016, 1) + 24;
  const std::size_t tangents = chunk_at(made.cut, 0x1016, 6) + 24;
  const std::size_t weights = chunk_at(made.cut, 0x1016, 9) + 24;
  const std::size_t inner_vertices = chunk_at(made.cut, 0x2005) + 32;
  const std::size_t inner_map = chunk_at(made.cut, 0x2006);
  for (std::size_t vertex = 0; vertex < made.mesh.sources.size(); ++vertex) {
    const float* position = &made.mesh.positions[vertex * 3];
    KCD2S_CHECK(std::fabs(get<float>(made.cut, texture + vertex * 8) - position[0] - 0.5f) < 1e-5f);
    KCD2S_CHECK(std::fabs(get<float>(made.cut, normals + vertex * 12 + 4) + 1.0f) < 1e-5f);
    KCD2S_CHECK(get<std::int16_t>(made.cut, tangents + vertex * 16) == 32767);
    KCD2S_CHECK(get<std::int16_t>(made.cut, tangents + vertex * 16 + 6) == -32767);
    int sum = 0;
    for (std::size_t k = 0; k < 4; ++k) {
      sum += made.cut[weights + vertex * 12 + 8 + k];
    }
    KCD2S_CHECK(sum == 255);
    const auto number = get<std::uint16_t>(made.cut, inner_map + vertex * 2);
    for (std::size_t axis = 0; axis < 3; ++axis) {
      KCD2S_CHECK(std::fabs(get<float>(made.cut, inner_vertices + number * 64 + 12 + axis * 4) -
                            position[axis]) < 1e-5f);
    }
  }
}

KCD2S_TEST(skin_rewrite, new_vertices_are_hidden_with_their_neighbours) {
  const Made made = make();
  KCD2S_CHECK(!made.cut.empty());
  const std::size_t colours = chunk_at(made.cut, 0x1016, 3) + 24;
  for (std::size_t vertex = 0; vertex < made.mesh.sources.size(); ++vertex) {
    const Source& source = made.mesh.sources[vertex];
    std::uint8_t groups = 0xFF;
    for (std::size_t part = 0; part < 3; ++part) {
      if (source.shares[part] > 0.0f) {
        groups &= groups_of(place(source.vertices[part], 0) > 0.0f);
      }
    }
    KCD2S_CHECK(made.cut[colours + vertex * 4 + 3] == groups);
  }
}

KCD2S_TEST(skin_rewrite, the_file_keeps_its_shapes_and_gets_ours) {
  const Made made = make();
  KCD2S_CHECK(!made.cut.empty());
  std::vector<ReadShape> shapes;
  KCD2S_CHECK(read_shapes(made.cut, shapes));
  KCD2S_CHECK(shapes.size() == made.opening.steps.size() + 1);
  // Its own shape lifts the right half, the vertices new there too.
  const ReadShape& own = shapes.back();
  KCD2S_CHECK(own.name == "#shape");
  for (std::size_t index = 0; index < own.shape.vertices.size(); ++index) {
    const float x = made.mesh.positions[own.shape.vertices[index] * 3];
    const float lift = own.shape.moves[index][2];
    KCD2S_CHECK(x > 0.0f);
    KCD2S_CHECK(std::fabs(lift - 0.1f * std::min(1.0f, x * float(kCells))) < 1e-3f);
  }
  for (std::size_t step = 0; step < made.opening.steps.size(); ++step) {
    const Shape& wanted = made.opening.steps[step];
    const ReadShape& read = shapes[step];
    KCD2S_CHECK(read.name == "#kcds_cut_" + std::to_string(step));
    KCD2S_CHECK(read.shape.vertices == wanted.vertices);
    for (std::size_t index = 0; index < wanted.moves.size(); ++index) {
      for (std::size_t axis = 0; axis < 3; ++axis) {
        KCD2S_CHECK(std::fabs(read.shape.moves[index][axis] - wanted.moves[index][axis]) < 2e-4f);
      }
    }
  }
}

KCD2S_TEST(skin_rewrite, other_chunks_stay_as_they_are) {
  const Made made = make();
  KCD2S_CHECK(!made.cut.empty());
  const std::size_t before = chunk_at(made.original, 0x2000);
  const std::size_t after = chunk_at(made.cut, 0x2000);
  KCD2S_CHECK(std::memcmp(&made.original[before], &made.cut[after], 32 + 2 * 584) == 0);
}

KCD2S_TEST(skin_rewrite, a_cut_skin_can_be_cut_again) {
  const Made made = make();
  KCD2S_CHECK(!made.cut.empty());
  SkinSurface surface;
  KCD2S_CHECK(read_surface(made.cut, surface));
  CutLine line;
  line.points = {{-0.41f, -0.37f}, {0.43f, -0.33f}};
  CutMesh mesh;
  KCD2S_CHECK(cut_mesh(surface.positions, surface.indices, line, mesh));
  KCD2S_CHECK(!rewrite_skin(made.cut, mesh, {}).empty());
}

KCD2S_TEST(skin_rewrite, broken_files_are_refused) {
  const Made made = make();
  KCD2S_CHECK(!made.cut.empty());
  SkinSurface surface;
  KCD2S_CHECK(!read_surface({}, surface));
  KCD2S_CHECK(!read_surface(Bytes(200, 1), surface));
  Bytes unknown = made.original;
  const std::uint32_t type = 13;
  std::memcpy(&unknown[chunk_at(unknown, 0x1016, 6) + 4], &type, sizeof(type));
  KCD2S_CHECK(!read_surface(unknown, surface));
  KCD2S_CHECK(rewrite_skin(unknown, made.mesh, {}).empty());
  // A mesh cut from another skin does not fit.
  CutMesh other = made.mesh;
  other.sources[0].vertices[0] = 60000;
  KCD2S_CHECK(rewrite_skin(made.original, other, {}).empty());
  // Every shortened file is refused or read, never read past its end.
  for (std::size_t size = 0; size < made.original.size(); size += 97) {
    const Bytes part(made.original.begin(), made.original.begin() + std::ptrdiff_t(size));
    KCD2S_CHECK(!read_surface(part, surface));
  }
}

KCD2S_TEST(skin_rewrite, a_settled_cut_stays_open_without_its_piece) {
  const Made made = make();
  KCD2S_CHECK(!made.cut.empty());
  const std::vector<float> weights(made.opening.steps.size(), 1.0f);
  const std::vector<float> opened = moved_positions(made.mesh, made.opening, weights);
  const Bytes settled = settled_skin(made.original, made.mesh, opened);
  SkinSurface surface;
  KCD2S_CHECK(read_surface(settled, surface));
  KCD2S_CHECK(surface.positions == opened);
  std::size_t left = 0;
  for (const std::uint8_t off : made.mesh.cut_off) {
    left += off ? 0 : 1;
  }
  KCD2S_CHECK(left < made.mesh.cut_off.size());
  KCD2S_CHECK(surface.indices.size() == left * 3);
  std::vector<ReadShape> shapes;
  KCD2S_CHECK(read_shapes(settled, shapes));
  KCD2S_CHECK(shapes.size() == 1);
  // The engine's own vertices lie where the drawn ones do.
  const std::size_t inner_vertices = chunk_at(settled, 0x2005) + 32;
  for (std::size_t vertex = 0; vertex < opened.size() / 3; ++vertex) {
    KCD2S_CHECK(get<float>(settled, inner_vertices + vertex * 64 + 12) == opened[vertex * 3]);
  }
}

namespace {

// What a closed mesh holds, positive when its triangles face out.
double volume(const std::vector<float>& positions, const std::vector<std::uint16_t>& indices) {
  double sum = 0.0;
  for (std::size_t at = 0; at + 2 < indices.size(); at += 3) {
    const float* a = &positions[std::size_t(indices[at]) * 3];
    const float* b = &positions[std::size_t(indices[at + 1]) * 3];
    const float* c = &positions[std::size_t(indices[at + 2]) * 3];
    sum += double(a[0]) * (double(b[1]) * c[2] - double(b[2]) * c[1]) +
           double(a[1]) * (double(b[2]) * c[0] - double(b[0]) * c[2]) +
           double(a[2]) * (double(b[0]) * c[1] - double(b[1]) * c[0]);
  }
  return sum / 6.0;
}

}  // namespace

KCD2S_TEST(fallen_piece, the_cut_off_piece_is_a_model_of_its_own) {
  const Made made = make();
  KCD2S_CHECK(!made.cut.empty());
  // The body stands turned a quarter round the height axis and 2 m to the side.
  const refit::Matrix34 turned = {0, -1, 0, 2, 1, 0, 0, 0, 0, 0, 1, 1};
  const FallenPiece piece =
      fallen_piece(made.cut, made.mesh, made.mesh.positions, {turned, turned}, "objects/a/cloth");
  KCD2S_CHECK(!piece.model.empty());
  // The hole lies round (0.013, 0, 0) at rest.
  KCD2S_CHECK(std::fabs(piece.origin[0] - 2.0f) < 1e-3f);
  KCD2S_CHECK(std::fabs(piece.origin[1] - 0.013f) < 1e-3f);
  KCD2S_CHECK(std::fabs(piece.origin[2] - 1.0f) < 1e-3f);
  std::size_t triangles = 0;
  // Turning the body changes no size.
  float area = 0.0f;
  for (std::size_t at = 0; at < made.mesh.cut_off.size(); ++at) {
    if (!made.mesh.cut_off[at]) {
      continue;
    }
    ++triangles;
    const float* corners[3];
    for (std::size_t corner = 0; corner < 3; ++corner) {
      corners[corner] = &made.mesh.positions[made.mesh.indices[at * 3 + corner] * 3];
    }
    // The cloth is flat across the depth axis.
    area += std::fabs((corners[1][0] - corners[0][0]) * (corners[2][2] - corners[0][2]) -
                      (corners[1][2] - corners[0][2]) * (corners[2][0] - corners[0][0])) *
            0.5f;
  }
  KCD2S_CHECK(area > 0.0f && std::fabs(piece.area - area) < area * 1e-3f);
  // As the engine's own reader of such files sees it: every triangle from both sides.
  kcds::runtime::studio::cgf::MeshShape read;
  KCD2S_CHECK(kcds::runtime::studio::cgf::read_shape(piece.model, read));
  KCD2S_CHECK(read.indices.size() == triangles * 6);
  KCD2S_CHECK(std::fabs(volume(read.positions, read.indices)) < 1e-6);
  for (std::size_t vertex = 0; vertex < read.positions.size() / 3; ++vertex) {
    KCD2S_CHECK(std::hypot(read.positions[vertex * 3 + 1], read.positions[vertex * 3 + 2]) < 0.24f);
  }
  // Its collision holds the volume of cloth 8 mm thick.
  const double wanted = 0.5 * 40 * 0.23 * 0.23 * std::sin(6.2831853 / 40) * 0.008;
  KCD2S_CHECK(std::fabs(volume(piece.positions, piece.indices) - wanted) < wanted * 0.01);
  // As cloth it is the model's own vertices and its front, without the edges too short for the
  // physics, held together as one part.
  KCD2S_CHECK(piece.cloth.size() == read.positions.size());
  for (std::size_t at = 0; at < piece.cloth.size(); ++at) {
    KCD2S_CHECK(std::fabs(piece.cloth[at] - read.positions[at]) < 0.01f);
  }
  KCD2S_CHECK(piece.cloth_indices.size() <= triangles * 3);
  for (std::size_t at = 0; at < piece.cloth_indices.size(); ++at) {
    const std::size_t next = at % 3 == 2 ? at - 2 : at + 1;
    const float* from = &piece.cloth[std::size_t(piece.cloth_indices[at]) * 3];
    const float* to = &piece.cloth[std::size_t(piece.cloth_indices[next]) * 3];
    KCD2S_CHECK(std::hypot(from[0] - to[0], from[1] - to[1], from[2] - to[2]) >= 0.0039f);
  }
  // The physics counts the vertices by the highest number.
  const auto highest = std::max_element(piece.cloth_indices.begin(), piece.cloth_indices.end());
  KCD2S_CHECK_EQ(std::size_t(*highest) + 1, piece.cloth.size() / 3);
  KCD2S_CHECK(piece.cloth_parts.size() == piece.cloth.size() / 3);
  KCD2S_CHECK(std::set<int>(piece.cloth_parts.begin(), piece.cloth_parts.end()).size() == 1);
  // It is held at one spot, the nearest one, by every vertex there.
  const std::vector<float>& cloth = piece.cloth;
  const std::vector<int> held =
      nearest_of_parts(cloth, piece.cloth_parts, {cloth[9], cloth[10], cloth[11]});
  KCD2S_CHECK(held.size() >= 2 && std::find(held.begin(), held.end(), 3) != held.end());
  for (const int vertex : held) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      KCD2S_CHECK(cloth[std::size_t(vertex) * 3 + axis] == cloth[9 + axis]);
    }
  }
  // The cloth keeps its colours.
  const std::size_t packed = chunk_at(piece.model, 0x1016, 15) + 24;
  const int red = piece.model[packed + 8];
  KCD2S_CHECK(red == 100 || red == 200);
  // The tangent, along x at rest, now points along y; its handedness stays.
  const std::size_t tangents = chunk_at(piece.model, 0x1016, 6) + 24;
  KCD2S_CHECK(std::abs(get<std::int16_t>(piece.model, tangents)) < 3);
  KCD2S_CHECK(get<std::int16_t>(piece.model, tangents + 2) > 32760);
  KCD2S_CHECK(get<std::int16_t>(piece.model, tangents + 6) == -32767);
  // Both materials the hole reaches over are kept.
  const std::size_t subsets = chunk_at(piece.model, 0x1017);
  KCD2S_CHECK(get<std::uint32_t>(piece.model, subsets + 4) == 2);
}

KCD2S_TEST(fallen_piece, nothing_falls_without_a_cut_off_piece) {
  Made made = make();
  KCD2S_CHECK(!made.cut.empty());
  std::fill(made.mesh.cut_off.begin(), made.mesh.cut_off.end(), std::uint8_t(0));
  const refit::Matrix34 still = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
  KCD2S_CHECK(
      fallen_piece(made.cut, made.mesh, made.mesh.positions, {still, still}, "a").model.empty());
}

KCD2S_TEST(prepared_cut, a_line_past_the_cloth_writes_no_empty_shape) {
  CutLine line;
  line.points = {{-3.0f, 0.0f}, {3.0f, 0.0f}};
  const PreparedCut cut = prepare_cut(cloth_skin(), line);
  KCD2S_CHECK(cut.piece_falls && cut.shapes.size() == cut.opening.steps.size());
  KCD2S_CHECK(cut.shapes.front().empty() && cut.shapes.back().empty());
  std::vector<ReadShape> shapes;
  KCD2S_CHECK(read_shapes(cut.opening_file, shapes));
  for (const ReadShape& shape : shapes) {
    KCD2S_CHECK(!shape.shape.vertices.empty());
  }
}

KCD2S_TEST(prepared_cut, a_piece_keeps_the_shapes_that_show) {
  const PreparedCut cut = prepare_cut(cloth_skin(), circle_line());
  std::vector<ReadShape> shapes;
  KCD2S_CHECK(read_shapes(cut.opening_file, shapes) && !shapes.empty());
  const ReadShape& own = shapes.back();
  const std::vector<float> moved = shaped_by(cut.opening_file, cut.opened, {{own.name, 0.5f}});
  const std::size_t vertex = std::size_t(own.shape.vertices.front()) * 3;
  for (std::size_t axis = 0; axis < 3; ++axis) {
    const float wanted = cut.opened[vertex + axis] + own.shape.moves.front()[axis] * 0.5f;
    KCD2S_CHECK(std::fabs(moved[vertex + axis] - wanted) < 1e-6f);
  }
  KCD2S_CHECK(shaped_by(cut.opening_file, cut.opened, {{"other", 1.0f}}) == cut.opened);
}

KCD2S_TEST(prepared_cut, one_cut_can_follow_another) {
  const PreparedCut first = prepare_cut(cloth_skin(), circle_line());
  KCD2S_CHECK(!first.opening_file.empty() && !first.settled_file.empty());
  KCD2S_CHECK(first.piece_falls);
  const PreparedCut instant = prepare_cut(cloth_skin(), circle_line(), {}, false);
  KCD2S_CHECK(instant.settled_file == first.settled_file);
  KCD2S_CHECK(!instant.piece_falls && instant.opening_file.empty() && instant.joints.empty());
  // A hand finds the end of a cut nobody saw being made, at the same place.
  KCD2S_CHECK(instant.path && !instant.path->points.empty());
  KCD2S_CHECK(first.path->points.back().place == instant.path->points.back().place);
  KCD2S_CHECK(first.joints.size() == 2);
  KCD2S_CHECK(first.joints.front().name == "l" && first.joints.back().name == "r");
  std::vector<ReadShape> shapes;
  KCD2S_CHECK(read_shapes(first.opening_file, shapes));
  // The steps and its own shape.
  KCD2S_CHECK(shapes.size() == first.shapes.size() + 1);
  // A slit beside the hole takes nothing off.
  CutLine slit;
  slit.points = {{-0.4f, -0.3f}, {-0.4f, 0.3f}};
  const PreparedCut second = prepare_cut(first.settled_file, slit);
  KCD2S_CHECK(!second.settled_file.empty());
  KCD2S_CHECK(!second.piece_falls);
  // Where there is no cloth any more nothing is cut.
  CutLine empty;
  empty.points = {{0.0f, 0.0f}, {0.05f, 0.05f}};
  KCD2S_CHECK(prepare_cut(first.settled_file, empty).opening_file.empty());
}

KCD2S_TEST(placed_skin, normals_and_tangents_turn_with_the_surface) {
  const Bytes bytes = cloth_skin();
  SkinSurface before;
  KCD2S_CHECK(read_surface(bytes, before));
  // Tipped over its x axis: what faced -y faces -z.
  std::vector<float> positions = before.positions;
  for (std::size_t vertex = 0; vertex < positions.size() / 3; ++vertex) {
    positions[vertex * 3 + 1] = -before.positions[vertex * 3 + 2];
    positions[vertex * 3 + 2] = 0.0f;
  }
  const Bytes placed = placed_skin(bytes, positions);
  SkinSurface after;
  KCD2S_CHECK(read_surface(placed, after));
  KCD2S_CHECK(after.positions == positions);
  for (std::size_t vertex = 0; vertex < after.normals.size() / 3; ++vertex) {
    KCD2S_CHECK(std::fabs(after.normals[vertex * 3 + 1]) < 1e-4f);
    KCD2S_CHECK(std::fabs(after.normals[vertex * 3 + 2] + 1.0f) < 1e-4f);
  }
  // Where nothing moves every byte stays.
  KCD2S_CHECK(placed_skin(bytes, before.positions) == bytes);
  positions.pop_back();
  KCD2S_CHECK(placed_skin(bytes, positions).empty());
}

namespace {

// The lower half of a cloth just before the one of cloth_skin() fell.
std::shared_ptr<const Uncovered> lower_half_fell() {
  const auto cut = std::make_shared<Uncovered>();
  std::vector<Vector3> fallen;
  std::vector<Vector3> kept;
  for (std::uint32_t vertex = 0; vertex < kVertices; ++vertex) {
    const bool low = place(vertex, 2) < -0.01f;
    (low ? fallen : kept).push_back({place(vertex, 0), -0.01f, place(vertex, 2)});
  }
  cut->fallen = fallen;
  cut->kept = kept;
  return cut;
}

}  // namespace

KCD2S_TEST(bared_skin, bared_vertices_leave_every_group) {
  const Bytes bytes = cloth_skin();
  const auto cut = lower_half_fell();
  const Bytes bared = bared_skin(bytes, {{cut}, {}});
  Bytes groups;
  KCD2S_CHECK(bared.size() == bytes.size());
  KCD2S_CHECK(read_hiding_groups(bared, groups));
  // The row of triangles at the border shows whole.
  const float border = 1.0f / float(kCells) + 0.001f;
  for (std::uint32_t vertex = 0; vertex < kVertices; ++vertex) {
    const std::uint8_t before = groups_of(place(vertex, 0) > 0.0f);
    if (place(vertex, 2) < -0.01f) {
      KCD2S_CHECK(groups[vertex] == (before | 0xFE));
    } else if (place(vertex, 2) > border) {
      KCD2S_CHECK(groups[vertex] == before);
    }
  }
  const auto same = std::make_shared<const Cloth>(Cloth{"same.skin", "", surface_of(bytes)});
  KCD2S_CHECK(bared_skin(bytes, {{cut}, {same}}).empty());
}

KCD2S_TEST(bared_skin, only_what_a_cut_bares_is_left_of_a_replaced_part) {
  const Bytes bytes = cloth_skin();
  const auto cut = lower_half_fell();
  const Bytes part = bared_part(bytes, {{cut}, {}});
  SkinSurface whole;
  SkinSurface left;
  Bytes groups;
  KCD2S_CHECK(read_surface(bytes, whole));
  KCD2S_CHECK(read_surface(part, left));
  KCD2S_CHECK(read_hiding_groups(part, groups));
  KCD2S_CHECK(!left.indices.empty() && left.indices.size() < whole.indices.size());
  const float border = 1.0f / float(kCells) + 0.001f;
  float lowest = 1.0f;
  for (const std::uint32_t vertex : left.indices) {
    // Also what was in no group shows, and the game hides none of it any more.
    KCD2S_CHECK((groups[vertex] & 0xFE) == 0xFE);
    KCD2S_CHECK(left.positions[vertex * 3 + 2] < border);
    lowest = std::min(lowest, left.positions[vertex * 3 + 2]);
  }
  KCD2S_CHECK(std::fabs(lowest + 0.5f) < 1e-4f);
  // It goes on under the cloth that is left, to where nobody sees it end, moved in a little.
  const auto with_edge = std::make_shared<Uncovered>(*cut);
  for (int column = 0; column <= kCells; ++column) {
    with_edge->edge.push_back({place(std::uint32_t(column), 0), -0.01f, 0.03f});
    with_edge->opened.push_back(0.0f);
  }
  SkinSurface farther;
  KCD2S_CHECK(read_surface(bared_part(bytes, {{with_edge}, {}}), farther));
  KCD2S_CHECK(farther.indices.size() > left.indices.size());
  KCD2S_CHECK(bared_skin(bytes, {{with_edge}, {}}).size() == bytes.size());
  for (std::size_t vertex = 0; vertex < kVertices; ++vertex) {
    KCD2S_CHECK(std::fabs(farther.positions[vertex * 3 + 1]) < 0.0121f);
  }
  // Nothing of it under clothes that cover it, without a cut, or of what is no skin.
  const auto same = std::make_shared<const Cloth>(Cloth{"same.skin", "", surface_of(bytes)});
  KCD2S_CHECK(bared_part(bytes, {{cut}, {same}}).empty());
  KCD2S_CHECK(bared_part(bytes, {}).empty());
  KCD2S_CHECK(bared_part({1, 2, 3}, {{cut}, {}}).empty());
}
