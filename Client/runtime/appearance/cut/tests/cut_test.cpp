#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <set>
#include <vector>

#include "../cut_mesh.hpp"
#include "../cut_opening.hpp"
#include "../cut_quality.hpp"
#include "kcd2s/testkit.hpp"

using namespace kcds::runtime::appearance::cut;

namespace {

struct Cloth {
  std::vector<float> positions;
  std::vector<std::uint32_t> indices;
  std::vector<float> normals;
};

// A square metre of cloth standing in the x-z plane, `cells` by `cells`, facing -y. With `seam`
// the middle column of vertices is there twice, as where two parts of a texture meet.
Cloth sheet(int cells, bool seam = false, float y = 0.0f) {
  Cloth cloth;
  const auto add = [&](int column, int row) {
    cloth.positions.push_back(float(column) / float(cells) - 0.5f);
    cloth.positions.push_back(y);
    cloth.positions.push_back(float(row) / float(cells) - 0.5f);
    cloth.normals.insert(cloth.normals.end(), {0.0f, -1.0f, 0.0f});
  };
  for (int row = 0; row <= cells; ++row) {
    for (int column = 0; column <= cells; ++column) {
      add(column, row);
    }
  }
  const auto first_double = std::uint32_t(cloth.positions.size() / 3);
  if (seam) {
    for (int row = 0; row <= cells; ++row) {
      add(cells / 2, row);
    }
  }
  const auto vertex = [&](int column, int row, bool right_half) {
    if (seam && right_half && column == cells / 2) {
      return first_double + std::uint32_t(row);
    }
    return std::uint32_t(row * (cells + 1) + column);
  };
  for (int row = 0; row < cells; ++row) {
    for (int column = 0; column < cells; ++column) {
      const bool right = column >= cells / 2;
      const std::uint32_t a = vertex(column, row, right);
      const std::uint32_t b = vertex(column + 1, row, right);
      const std::uint32_t c = vertex(column + 1, row + 1, right);
      const std::uint32_t d = vertex(column, row + 1, right);
      cloth.indices.insert(cloth.indices.end(), {a, b, c, a, c, d});
    }
  }
  return cloth;
}

// A round skirt, 1 m high and 80 cm wide, open at the top and the bottom.
Cloth skirt() {
  constexpr std::uint32_t kRound = 48;
  constexpr std::uint32_t kRows = 9;
  Cloth cloth;
  for (std::uint32_t row = 0; row <= kRows; ++row) {
    for (std::uint32_t step = 0; step < kRound; ++step) {
      const float angle = 6.2831853f * float(step) / float(kRound);
      const float x = std::cos(angle);
      const float y = std::sin(angle);
      cloth.positions.insert(cloth.positions.end(),
                             {0.4f * x, 0.4f * y, float(row) / float(kRows) - 0.5f});
      cloth.normals.insert(cloth.normals.end(), {x, y, 0.0f});
    }
  }
  for (std::uint32_t row = 0; row < kRows; ++row) {
    for (std::uint32_t step = 0; step < kRound; ++step) {
      const std::uint32_t a = row * kRound + step;
      const std::uint32_t b = row * kRound + (step + 1) % kRound;
      cloth.indices.insert(cloth.indices.end(), {a, b, b + kRound, a, b + kRound, a + kRound});
    }
  }
  return cloth;
}

// A small triangle on the front of the skirt that hangs on nothing.
void add_patch(Cloth& cloth, float height) {
  const auto first = std::uint32_t(cloth.positions.size() / 3);
  cloth.positions.insert(cloth.positions.end(), {-0.02f, -0.41f, height, 0.02f, -0.41f, height,
                                                 0.0f, -0.41f, height + 0.03f});
  for (std::uint32_t corner = 0; corner < 3; ++corner) {
    cloth.normals.insert(cloth.normals.end(), {0.0f, -1.0f, 0.0f});
    cloth.indices.push_back(first + corner);
  }
}

CutLine line_of(std::vector<Point2> points, bool closed = false) {
  CutLine line;
  line.points = std::move(points);
  line.closed = closed;
  return line;
}

std::vector<Point2> circle(float radius, int count) {
  std::vector<Point2> points;
  for (int index = 0; index < count; ++index) {
    const float angle = 6.2831853f * float(index) / float(count);
    points.push_back({radius * std::cos(angle) + 0.013f, radius * std::sin(angle) + 0.007f});
  }
  return points;
}

double area(const std::vector<float>& positions, const std::vector<std::uint32_t>& indices,
            const std::vector<std::uint8_t>* only = nullptr) {
  double sum = 0.0;
  for (std::size_t triangle = 0; triangle < indices.size() / 3; ++triangle) {
    if (only && !(*only)[triangle]) {
      continue;
    }
    const float* a = &positions[indices[triangle * 3] * 3];
    const float* b = &positions[indices[triangle * 3 + 1] * 3];
    const float* c = &positions[indices[triangle * 3 + 2] * 3];
    const double u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    const double v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    // Signed, so that a triangle turned over would show.
    sum += (u[0] * v[2] - u[2] * v[0]) / 2.0;
  }
  return sum;
}

// The edges only one triangle has, by the places of their ends: the rims of the cloth.
double rim_length(const CutMesh& mesh) {
  std::multiset<std::pair<std::uint32_t, std::uint32_t>> edges;
  for (std::size_t triangle = 0; triangle < mesh.indices.size() / 3; ++triangle) {
    for (int side = 0; side < 3; ++side) {
      const std::uint32_t a = mesh.indices[triangle * 3 + side];
      const std::uint32_t b = mesh.indices[triangle * 3 + (side + 1) % 3];
      edges.insert({std::min(a, b), std::max(a, b)});
    }
  }
  double sum = 0.0;
  for (const auto& edge : edges) {
    if (edges.count(edge) == 1) {
      const float* a = &mesh.positions[edge.first * 3];
      const float* b = &mesh.positions[edge.second * 3];
      sum += std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
    }
  }
  return sum;
}

bool near(double value, double wanted, double tolerance) {
  return std::fabs(value - wanted) <= tolerance;
}

}  // namespace

KCD2S_TEST(cut, quality_limits_new_openings_and_fallen_pieces) {
  const auto check = [&](Quality quality, int steps, float metres, std::size_t openings,
                         std::size_t pieces) {
    const Limits preset = limits(quality);
    KCD2S_CHECK(preset.steps == steps && preset.metres == metres);
    KCD2S_CHECK(preset.openings == openings && preset.pieces == pieces);
    KCD2S_CHECK(preset.can_open(metres * metres, openings - 1));
    KCD2S_CHECK(!preset.can_open(metres * metres + 1, 0));
    KCD2S_CHECK(!preset.can_open(0, openings));
  };
  check(Quality::High, 16, 40, 8, 24);
  check(Quality::Medium, 10, 25, 4, 12);
  check(Quality::Low, 6, 12, 2, 4);
  KCD2S_CHECK(limits(Quality::High).steps == OpeningSettings{}.steps);
  KCD2S_CHECK(quality_for(1) == Quality::Low && quality_for(2) == Quality::Medium);
  KCD2S_CHECK(quality_for(3) == Quality::Medium && quality_for(4) == Quality::High);
}

KCD2S_TEST(cut, a_slit_opens_two_edges_and_moves_nothing) {
  const Cloth cloth = sheet(20);
  const CutLine line = line_of({{-0.213f, 0.031f}, {0.05f, 0.11f}, {0.187f, -0.092f}});
  CutMesh mesh;
  KCD2S_CHECK(cut_mesh(cloth.positions, cloth.indices, line, mesh));
  KCD2S_CHECK(near(area(mesh.positions, mesh.indices), 1.0, 1e-5));
  KCD2S_CHECK(near(rim_length(mesh), 4.0 + 2.0 * line_length(line), 1e-3));
  KCD2S_CHECK(!mesh.open_start && !mesh.open_end);
  for (const std::uint8_t off : mesh.cut_off) {
    KCD2S_CHECK(off == 0);
  }
  // The original vertices keep their numbers and places.
  for (std::size_t at = 0; at < cloth.positions.size(); ++at) {
    KCD2S_CHECK(mesh.positions[at] == cloth.positions[at]);
  }
}

KCD2S_TEST(cut, a_line_that_crosses_itself_stays_cut) {
  const Cloth cloth = sheet(4);
  const CutLine line = line_of({{-0.31f, 0.02f}, {0.31f, 0.03f}, {0.29f, 0.3f}, {0.01f, -0.3f}});
  CutMesh mesh;
  KCD2S_CHECK(cut_mesh(cloth.positions, cloth.indices, line, mesh));
  KCD2S_CHECK(near(rim_length(mesh), 4.0 + 2.0 * line_length(line), 1e-3));
}

KCD2S_TEST(cut, vertices_are_mixes_of_the_original_ones) {
  const Cloth cloth = sheet(12);
  CutMesh mesh;
  KCD2S_CHECK(cut_mesh(cloth.positions, cloth.indices, line_of(circle(0.21f, 40), true), mesh));
  KCD2S_CHECK(mesh.sources.size() * 3 == mesh.positions.size());
  for (std::size_t vertex = 0; vertex < mesh.sources.size(); ++vertex) {
    const Source& source = mesh.sources[vertex];
    float sum = 0.0f;
    float mixed[3] = {0.0f, 0.0f, 0.0f};
    for (int part = 0; part < 3; ++part) {
      sum += source.shares[part];
      for (int axis = 0; axis < 3; ++axis) {
        mixed[axis] += cloth.positions[source.vertices[part] * 3 + axis] * source.shares[part];
      }
    }
    KCD2S_CHECK(near(sum, 1.0, 1e-5));
    for (int axis = 0; axis < 3; ++axis) {
      KCD2S_CHECK(near(mixed[axis], mesh.positions[vertex * 3 + axis], 1e-5));
    }
  }
}

KCD2S_TEST(cut, a_closed_line_cuts_a_piece_off) {
  const Cloth cloth = sheet(20);
  const CutLine line = line_of(circle(0.2f, 48), true);
  CutMesh mesh;
  KCD2S_CHECK(cut_mesh(cloth.positions, cloth.indices, line, mesh));
  const double wanted = 0.5 * 48 * 0.2 * 0.2 * std::sin(6.2831853 / 48);
  KCD2S_CHECK(near(area(mesh.positions, mesh.indices, &mesh.cut_off), wanted, 2e-4));
  KCD2S_CHECK(near(area(mesh.positions, mesh.indices), 1.0, 1e-5));
  // The piece shares no vertex with the rest.
  std::set<std::uint32_t> rest;
  for (std::size_t corner = 0; corner < mesh.indices.size(); ++corner) {
    if (!mesh.cut_off[corner / 3]) {
      rest.insert(mesh.indices[corner]);
    }
  }
  for (std::size_t corner = 0; corner < mesh.indices.size(); ++corner) {
    KCD2S_CHECK(!mesh.cut_off[corner / 3] || rest.count(mesh.indices[corner]) == 0);
  }
}

KCD2S_TEST(cut, a_heart_falls_out_whole_with_its_notch_and_its_tip) {
  const Cloth cloth = sheet(20);
  for (const float width : {0.3f, 0.06f}) {
    std::vector<Point2> heart;
    for (int index = 0; index < 48; ++index) {
      const float angle = 6.2831853f * float(index) / 48.0f;
      const float up = 13.0f * std::cos(angle) - 5.0f * std::cos(2.0f * angle) -
                       2.0f * std::cos(3.0f * angle) - std::cos(4.0f * angle);
      heart.push_back({width / 32.0f * 16.0f * std::pow(std::sin(angle), 3.0f) + 0.013f,
                       width / 32.0f * up + 0.007f});
    }
    double wanted = 0.0;
    for (std::size_t point = 0; point < heart.size(); ++point) {
      const Point2& next = heart[(point + 1) % heart.size()];
      wanted += (double(heart[point][0]) * next[1] - double(next[0]) * heart[point][1]) / 2.0;
    }
    wanted = std::fabs(wanted);
    CutMesh mesh;
    KCD2S_CHECK(cut_mesh(cloth.positions, cloth.indices, line_of(heart, true), mesh));
    KCD2S_CHECK(near(area(mesh.positions, mesh.indices, &mesh.cut_off), wanted, wanted * 0.01));
    KCD2S_CHECK(near(area(mesh.positions, mesh.indices), 1.0, 1e-5));
  }
}

KCD2S_TEST(cut, a_line_past_both_edges_cuts_off_what_lies_right_of_it) {
  const Cloth cloth = sheet(20);
  CutMesh mesh;
  KCD2S_CHECK(
      cut_mesh(cloth.positions, cloth.indices, line_of({{-0.7f, -0.31f}, {0.7f, -0.27f}}), mesh));
  KCD2S_CHECK(near(area(mesh.positions, mesh.indices, &mesh.cut_off), 0.21, 1e-3));
  // The other way round the larger part falls.
  KCD2S_CHECK(
      cut_mesh(cloth.positions, cloth.indices, line_of({{0.7f, -0.27f}, {-0.7f, -0.31f}}), mesh));
  KCD2S_CHECK(near(area(mesh.positions, mesh.indices, &mesh.cut_off), 0.79, 1e-3));
}

KCD2S_TEST(cut, a_skirt_is_cut_all_round) {
  Cloth cloth = skirt();
  const std::size_t skirt_triangles = cloth.indices.size() / 3;
  add_patch(cloth, -0.4f);
  add_patch(cloth, 0.4f);
  CutLine line = line_of({{-0.6f, 0.0f}, {0.6f, 0.0f}});
  line.depth = 0.6f;
  CutMesh mesh;
  KCD2S_CHECK(cut_mesh(cloth.positions, cloth.indices, line, mesh));
  KCD2S_CHECK(mesh.open_start && mesh.open_end);
  // Everything below the line falls, also the loose patch down there, and nothing above it.
  int off = 0;
  for (std::size_t triangle = 0; triangle < mesh.cut_off.size(); ++triangle) {
    float height = 0.0f;
    for (std::size_t corner = 0; corner < 3; ++corner) {
      height += mesh.positions[mesh.indices[triangle * 3 + corner] * 3 + 2];
    }
    KCD2S_CHECK(mesh.cut_off[triangle] == (height < 0.0f ? 1 : 0));
    off += mesh.triangle_sources[triangle] >= skirt_triangles ? mesh.cut_off[triangle] : 0;
  }
  KCD2S_CHECK(off == 1);
  // The hem draws up evenly at the front, the sides and the back.
  const Opening opening = make_opening(mesh, line, cloth.normals, OpeningSettings{});
  const std::vector<float> open = moved_positions(mesh, opening, opening_weights(opening, 2.0f));
  for (std::size_t vertex = 0; vertex < mesh.sources.size(); ++vertex) {
    if (mesh.sides[vertex] > 0) {
      const float up = open[vertex * 3 + 2] - mesh.positions[vertex * 3 + 2];
      KCD2S_CHECK(up > 0.01f && up < 0.03f);
    }
  }
}

KCD2S_TEST(cut, a_cut_ends_where_the_cloth_leaves_its_depth) {
  // One edge lies on the line and leaves the depth a little past its middle, also where the line
  // sees it from its end.
  for (const float half : {0.1f, 0.00001f}) {
    const std::vector<float> positions = {-half, 0.0f,   0.0f, half, -0.11f, 0.0f,
                                          0.0f,  -0.06f, 0.1f, 0.0f, -0.06f, -0.1f};
    const std::vector<std::uint32_t> indices = {0, 1, 2, 1, 0, 3};
    CutLine line = line_of({{-0.4f, 0.0f}, {0.2f, 0.0f}});
    line.depth = 0.06f;
    CutMesh mesh;
    KCD2S_CHECK(cut_mesh(positions, indices, line, mesh));
    bool ends_there = false;
    for (std::size_t vertex = 0; vertex < mesh.sources.size(); ++vertex) {
      const float depth = std::fabs(mesh.positions[vertex * 3 + 1]);
      KCD2S_CHECK(mesh.sides[vertex] == 0 || depth < line.depth);
      ends_there = ends_there || near(depth, line.depth, 1e-4);
    }
    KCD2S_CHECK(ends_there);
  }
}

KCD2S_TEST(cut, a_cut_ends_at_its_depth_inside_a_triangle) {
  // The line meets both edges of the triangle outside the depth.
  const std::vector<float> positions = {-0.2f, -0.2f, -0.1f, -0.2f, -0.2f, 0.1f, 0.2f, 0.2f, 0.0f};
  CutLine line = line_of({{-0.45f, 0.0f}, {0.95f, 0.0f}});
  line.depth = 0.06f;
  CutMesh mesh;
  KCD2S_CHECK(cut_mesh(positions, {0, 1, 2}, line, mesh));
  // No edge of it is reached, so its two ends stay whole and nothing falls.
  KCD2S_CHECK(std::count(mesh.cut_off.begin(), mesh.cut_off.end(), 1) == 0);
  int ends = 0;
  for (std::size_t vertex = 0; vertex < mesh.sources.size(); ++vertex) {
    const float depth = std::fabs(mesh.positions[vertex * 3 + 1]);
    KCD2S_CHECK(mesh.sides[vertex] == 0 || depth < line.depth);
    ends += near(depth, line.depth, 1e-4) ? 1 : 0;
  }
  KCD2S_CHECK(ends == 2);
  // Between them it opens.
  KCD2S_CHECK(std::count(mesh.sides.begin(), mesh.sides.end(), 1) != 0);
  KCD2S_CHECK(std::count(mesh.sides.begin(), mesh.sides.end(), -1) != 0);
}

KCD2S_TEST(cut, the_smaller_part_is_one_that_comes_off) {
  Cloth cloth = sheet(20);
  // A larger panel behind the sheet that only begins at the line.
  const auto first = std::uint32_t(cloth.positions.size() / 3);
  const float panel[4][3] = {
      {-1.0f, 0.02f, -0.25f}, {1.0f, 0.02f, -0.25f}, {1.0f, 0.02f, -1.25f}, {-1.0f, 0.02f, -1.25f}};
  for (const auto& corner : panel) {
    cloth.positions.insert(cloth.positions.end(), corner, corner + 3);
    cloth.normals.insert(cloth.normals.end(), {0.0f, -1.0f, 0.0f});
  }
  for (const std::uint32_t corner : {0u, 1u, 2u, 0u, 2u, 3u}) {
    cloth.indices.push_back(first + corner);
  }
  CutLine line = line_of({{-1.2f, -0.25f}, {1.2f, -0.25f}});
  line.falls = Falls::Smaller;
  CutMesh mesh;
  KCD2S_CHECK(cut_mesh(cloth.positions, cloth.indices, line, mesh));
  KCD2S_CHECK(near(area(mesh.positions, mesh.indices, &mesh.cut_off), 0.25, 1e-3));
}

KCD2S_TEST(cut, a_line_to_the_edge_leaves_that_end_open) {
  const Cloth cloth = sheet(20);
  CutMesh mesh;
  KCD2S_CHECK(
      cut_mesh(cloth.positions, cloth.indices, line_of({{0.013f, -0.5f}, {0.021f, 0.1f}}), mesh));
  KCD2S_CHECK(mesh.open_start && !mesh.open_end);
  CutMesh past;
  KCD2S_CHECK(
      cut_mesh(cloth.positions, cloth.indices, line_of({{0.013f, -0.6f}, {0.021f, 0.1f}}), past));
  KCD2S_CHECK(past.open_start && !past.open_end);
}

KCD2S_TEST(cut, a_texture_seam_is_cut_without_a_gap) {
  const Cloth cloth = sheet(20, true);
  CutMesh mesh;
  KCD2S_CHECK(cut_mesh(cloth.positions, cloth.indices, line_of(circle(0.2f, 48), true), mesh));
  const double wanted = 0.5 * 48 * 0.2 * 0.2 * std::sin(6.2831853 / 48);
  KCD2S_CHECK(near(area(mesh.positions, mesh.indices, &mesh.cut_off), wanted, 2e-4));
  // A line along the seam itself is cut too.
  CutMesh along;
  KCD2S_CHECK(
      cut_mesh(cloth.positions, cloth.indices, line_of({{0.0f, -0.23f}, {0.0f, 0.23f}}), along));
  int parted = 0;
  for (const std::int8_t side : along.sides) {
    parted += side != 0 ? 1 : 0;
  }
  KCD2S_CHECK(parted > 10);
}

KCD2S_TEST(cut, a_line_along_a_texture_seam_splits_both_its_sides) {
  // Four hundredths of a millimetre beside the seam: near enough to count as on it, but inside the
  // triangles of one side only.
  const Cloth cloth = sheet(4, true);
  CutMesh mesh;
  KCD2S_CHECK(cut_mesh(cloth.positions, cloth.indices,
                       line_of({{0.00004f, -0.11f}, {0.00004f, 0.07f}, {0.2f, 0.07f}}), mesh));
  using Place = std::array<float, 3>;
  std::set<Place> places;
  for (std::size_t vertex = 0; vertex < mesh.sources.size(); ++vertex) {
    places.insert({mesh.positions[vertex * 3], mesh.positions[vertex * 3 + 1],
                   mesh.positions[vertex * 3 + 2]});
  }
  for (std::size_t corner = 0; corner < mesh.indices.size(); ++corner) {
    const std::size_t next = corner % 3 == 2 ? corner - 2 : corner + 1;
    const float* a = &mesh.positions[mesh.indices[corner] * 3];
    const float* b = &mesh.positions[mesh.indices[next] * 3];
    if (a[0] != 0.0f || b[0] != 0.0f) {
      continue;
    }
    // No other place lies between the ends of an edge on the seam.
    KCD2S_CHECK(std::none_of(places.begin(), places.end(), [&](const Place& place) {
      return place[0] == 0.0f && place[2] > std::min(a[2], b[2]) && place[2] < std::max(a[2], b[2]);
    }));
  }
}

KCD2S_TEST(cut, a_line_within_one_triangle_opens) {
  const Cloth cloth = sheet(2);
  CutMesh mesh;
  KCD2S_CHECK(
      cut_mesh(cloth.positions, cloth.indices, line_of({{0.2f, 0.1f}, {0.3f, 0.1f}}), mesh));
  KCD2S_CHECK(std::count(mesh.sides.begin(), mesh.sides.end(), 1) == 1);
  KCD2S_CHECK(std::count(mesh.sides.begin(), mesh.sides.end(), -1) == 1);
}

KCD2S_TEST(cut, lines_through_vertices_and_edges_work) {
  const Cloth cloth = sheet(10);
  const CutLine lines[] = {
      line_of({{-0.3f, 0.0f}, {0.3f, 0.0f}}),
      line_of({{-0.3f, -0.3f}, {0.3f, 0.3f}}),
      line_of({{-0.2f, -0.2f}, {0.2f, -0.2f}, {0.2f, 0.2f}, {-0.2f, 0.2f}}, true),
      line_of({{-0.25f, 0.05f}, {0.25f, 0.05f}}),
  };
  for (const CutLine& line : lines) {
    CutMesh mesh;
    KCD2S_CHECK(cut_mesh(cloth.positions, cloth.indices, line, mesh));
    KCD2S_CHECK(near(area(mesh.positions, mesh.indices), 1.0, 1e-5));
    KCD2S_CHECK(near(rim_length(mesh), 4.0 + 2.0 * line_length(line), 2e-3));
  }
}

KCD2S_TEST(cut, only_layers_within_reach_are_cut) {
  Cloth cloth = sheet(10);
  const std::size_t front = cloth.indices.size() / 3;
  const Cloth lining = sheet(10, false, 0.01f);
  const Cloth back = sheet(10, false, 0.3f);
  for (const Cloth* layer : {&lining, &back}) {
    const auto first = std::uint32_t(cloth.positions.size() / 3);
    cloth.positions.insert(cloth.positions.end(), layer->positions.begin(), layer->positions.end());
    for (const std::uint32_t index : layer->indices) {
      cloth.indices.push_back(first + index);
    }
  }
  CutMesh mesh;
  KCD2S_CHECK(cut_mesh(cloth.positions, cloth.indices, line_of(circle(0.2f, 32), true), mesh));
  int off[3] = {0, 0, 0};
  for (std::size_t triangle = 0; triangle < mesh.cut_off.size(); ++triangle) {
    off[mesh.triangle_sources[triangle] / front] += mesh.cut_off[triangle];
  }
  KCD2S_CHECK(off[0] > 0 && off[1] == off[0] && off[2] == 0);
}

KCD2S_TEST(cut, a_line_from_edge_to_edge_takes_off_the_part_it_says) {
  const Cloth cloth = sheet(10);
  // A quarter of the sheet lies below it; drawn both ways round.
  for (const bool back : {false, true}) {
    CutLine line = line_of({{-0.6f, -0.25f}, {0.6f, -0.25f}});
    if (back) {
      std::swap(line.points[0], line.points[1]);
    }
    const auto taken_by = [&](Falls falls) {
      line.falls = falls;
      CutMesh mesh;
      KCD2S_CHECK(cut_mesh(cloth.positions, cloth.indices, line, mesh));
      return area(mesh.positions, mesh.indices, &mesh.cut_off);
    };
    KCD2S_CHECK(near(taken_by(Falls::Right), back ? 0.75 : 0.25, 1e-4));
    KCD2S_CHECK(near(taken_by(Falls::Left), back ? 0.25 : 0.75, 1e-4));
    KCD2S_CHECK(near(taken_by(Falls::Smaller), 0.25, 1e-4));
  }
}

KCD2S_TEST(cut, unusable_lines_are_refused) {
  const Cloth cloth = sheet(4);
  CutMesh mesh;
  KCD2S_CHECK(!cut_mesh(cloth.positions, cloth.indices, line_of({}), mesh));
  KCD2S_CHECK(!cut_mesh(cloth.positions, cloth.indices, line_of({{0, 0}}), mesh));
  KCD2S_CHECK(!cut_mesh(cloth.positions, cloth.indices, line_of({{0, 0}, {0, 0}}), mesh));
  KCD2S_CHECK(!cut_mesh(cloth.positions, cloth.indices, line_of({{3, 3}, {4, 4}}), mesh));
  KCD2S_CHECK(!cut_mesh(cloth.positions, cloth.indices, line_of({{NAN, 0}, {1, 0}}), mesh));
  KCD2S_CHECK(!cut_mesh(cloth.positions, {0, 1, 999999}, line_of({{0, 0}, {0.2f, 0}}), mesh));
}

KCD2S_TEST(cut, runaway_subdivision_is_aborted_cleanly) {
  const Cloth cloth = sheet(100);
  std::vector<Point2> zigzag;
  constexpr int kPasses = 250;
  for (int pass = 0; pass < kPasses; ++pass) {
    const float y = -0.45f + 0.9f * float(pass) / float(kPasses - 1);
    const float x0 = (pass % 2 == 0) ? -0.45f : 0.45f;
    const float x1 = -x0;
    zigzag.push_back({x0, y});
    zigzag.push_back({x1, y});
  }
  CutMesh mesh;
  KCD2S_CHECK(!cut_mesh(cloth.positions, cloth.indices, line_of(zigzag), mesh));
  KCD2S_CHECK(mesh.sources.empty() && mesh.indices.empty());
}

KCD2S_TEST(cut, the_cut_opens_behind_the_blades) {
  const Cloth cloth = sheet(20);
  const CutLine line = line_of({{-0.3f, 0.013f}, {0.3f, 0.017f}});
  CutMesh mesh;
  KCD2S_CHECK(cut_mesh(cloth.positions, cloth.indices, line, mesh));
  const Opening opening = make_opening(mesh, line, cloth.normals, OpeningSettings{});
  // Closed at first: nothing moves.
  KCD2S_CHECK(moved_positions(mesh, opening, opening_weights(opening, 0.0f)) == mesh.positions);
  // Half way the cut is open behind the blades and shut before them.
  const std::vector<float> half = moved_positions(mesh, opening, opening_weights(opening, 0.5f));
  float widest = 0.0f;
  for (std::size_t vertex = 0; vertex < mesh.sources.size(); ++vertex) {
    const float moved = std::fabs(half[vertex * 3 + 2] - mesh.positions[vertex * 3 + 2]);
    widest = std::max(widest, moved);
    KCD2S_CHECK(mesh.positions[vertex * 3] < 0.001f || moved < 1e-4f);
  }
  KCD2S_CHECK(widest > 0.015f && widest < 0.025f);
  // The sides part: each goes its own way.
  const std::vector<float> whole = moved_positions(mesh, opening, opening_weights(opening, 2.0f));
  for (std::size_t vertex = 0; vertex < mesh.sources.size(); ++vertex) {
    const float moved = whole[vertex * 3 + 2] - mesh.positions[vertex * 3 + 2];
    KCD2S_CHECK(moved * float(mesh.sides[vertex]) >= 0.0f);
  }
  KCD2S_CHECK(!settled(opening_weights(opening, 1.0f)) && settled(opening_weights(opening, 2.0f)));
}

KCD2S_TEST(cut, opening_never_jumps) {
  const Cloth cloth = sheet(20);
  const CutLine line = line_of(circle(0.2f, 48), true);
  CutMesh mesh;
  KCD2S_CHECK(cut_mesh(cloth.positions, cloth.indices, line, mesh));
  const Opening opening = make_opening(mesh, line, cloth.normals, OpeningSettings{});
  std::vector<float> before = mesh.positions;
  // Blades doing 15 cm a second, 60 frames a second: no vertex moves over 3 mm between frames.
  const float each_frame = 0.15f / 60.0f / line_length(line);
  for (float progress = 0.0f; progress < 1.15f; progress += each_frame) {
    const std::vector<float> now =
        moved_positions(mesh, opening, opening_weights(opening, progress));
    for (std::size_t at = 0; at < now.size(); ++at) {
      KCD2S_CHECK(std::fabs(now[at] - before[at]) < 0.003f);
    }
    before = now;
  }
}
