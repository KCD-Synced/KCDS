#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "../cloth_mesh.hpp"
#include "kcd2s/testkit.hpp"

using namespace kcds::runtime::appearance::cut;
using kcds::runtime::appearance::Vector3;

namespace {

struct Cloth {
  std::vector<Vector3> points;
  std::vector<ClothTriangle> triangles;
};

// A sheet of 1 cm squares, `side` along each edge, whose rows lie as `heights` say.
Cloth sheet(std::uint32_t side, const std::vector<float>& heights) {
  Cloth cloth;
  for (const float height : heights) {
    for (std::uint32_t column = 0; column <= side; ++column) {
      cloth.points.push_back({0.01f * float(column), 0.0f, height});
    }
  }
  for (std::uint32_t row = 0; row + 1 < heights.size(); ++row) {
    for (std::uint32_t column = 0; column < side; ++column) {
      const std::uint32_t at = row * (side + 1) + column;
      const std::uint32_t above = at + side + 1;
      cloth.triangles.push_back({at, at + 1, above + 1});
      cloth.triangles.push_back({at, above + 1, above});
    }
  }
  return cloth;
}

struct Look {
  float shortest = 1.0f;
  float area = 0.0f;
  std::size_t triangles = 0;
  std::size_t most_edges = 0;
  bool whole = true;
};

// The cloth after joining. It is whole when no triangle lost a side and no two of them run along
// an edge the same way.
Look joined(const Cloth& cloth, float shortest) {
  const JoinedCloth result = join_cloth(cloth.points, cloth.triangles, {shortest});
  Look look;
  std::set<std::pair<std::uint32_t, std::uint32_t>> edges;
  std::map<std::uint32_t, std::set<std::uint32_t>> around;
  for (const ClothTriangle& triangle : result.triangles) {
    ++look.triangles;
    Vector3 at[3];
    for (std::size_t side = 0; side < 3; ++side) {
      const std::uint32_t from = triangle[side];
      const std::uint32_t to = triangle[(side + 1) % 3];
      at[side] = cloth.points[from];
      around[from].insert(to);
      around[to].insert(from);
      look.whole = look.whole && from != to && edges.insert({from, to}).second;
      look.shortest =
          std::min(look.shortest, std::hypot(cloth.points[from][0] - cloth.points[to][0],
                                             cloth.points[from][2] - cloth.points[to][2]));
    }
    look.area += ((at[1][0] - at[0][0]) * (at[2][2] - at[0][2]) -
                  (at[2][0] - at[0][0]) * (at[1][2] - at[0][2])) *
                 0.5f;
  }
  for (const auto& [point, others] : around) {
    look.most_edges = std::max(look.most_edges, others.size());
  }
  return look;
}

}  // namespace

KCD2S_TEST(cloth_mesh, a_row_of_slivers_is_joined_and_the_cloth_stays_whole) {
  const Cloth cloth = sheet(6, {0.0f, 0.01f, 0.01002f, 0.02f});
  const Look look = joined(cloth, 0.004f);
  KCD2S_CHECK(look.whole);
  KCD2S_CHECK(look.shortest >= 0.0099f);
  // The slivers are gone, and with them nothing one could see.
  KCD2S_CHECK(look.triangles == 24);
  KCD2S_CHECK(std::fabs(look.area - 0.0012f) < 1e-6f);
}

KCD2S_TEST(cloth_mesh, a_rim_keeps_its_place) {
  const Cloth cloth = sheet(4, {0.0f, 0.001f, 0.02f});
  const Look look = joined(cloth, 0.004f);
  KCD2S_CHECK(look.whole);
  KCD2S_CHECK(look.triangles == 8);
  KCD2S_CHECK(std::fabs(look.area - 0.0008f) < 1e-6f);
}

KCD2S_TEST(cloth_mesh, a_small_scrap_does_not_disappear) {
  const Cloth scrap{{{0.0f, 0.0f, 0.0f}, {0.001f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.001f}}, {{0, 1, 2}}};
  KCD2S_CHECK(joined(scrap, 0.004f).triangles == 1);
  // A strip narrower than the shortest edge would be joined across; its rims stay apart.
  const Look strip = joined(sheet(10, {0.0f, 0.002f}), 0.004f);
  KCD2S_CHECK(strip.whole);
  KCD2S_CHECK(strip.triangles >= 1);
}

KCD2S_TEST(cloth_mesh, long_edges_stay) {
  const Cloth cloth = sheet(3, {0.0f, 0.01f, 0.02f});
  const JoinedCloth result = join_cloth(cloth.points, cloth.triangles);
  KCD2S_CHECK(result.triangles.size() == cloth.triangles.size());
  for (std::uint32_t point = 0; point < cloth.points.size(); ++point) {
    KCD2S_CHECK(result.on[point] == point);
  }
}

KCD2S_TEST(cloth_mesh, edges_that_lie_together_share_no_third_triangle) {
  // Three flaps along one line, the ends of the second and third 0.05 mm beside it.
  const Cloth flaps{{{0.0f, 0.0f, 0.0f},
                     {0.02f, 0.0f, 0.0f},
                     {0.01f, 0.0f, 0.02f},
                     {0.0f, 0.00005f, 0.0f},
                     {0.02f, 0.00005f, 0.0f},
                     {0.01f, 0.0f, -0.02f},
                     {0.0f, -0.00005f, 0.0f},
                     {0.02f, -0.00005f, 0.0f},
                     {0.01f, -0.01f, 0.01f}},
                    {{0, 1, 2}, {4, 3, 5}, {6, 7, 8}}};
  const Look look = joined(flaps, 0.004f);
  KCD2S_CHECK(look.whole);
  KCD2S_CHECK(look.triangles == 2);
  // The tip of the flap left out lies on what is still there.
  const JoinedCloth result = join_cloth(flaps.points, flaps.triangles);
  KCD2S_CHECK(result.on[8] == 2);
}

KCD2S_TEST(cloth_mesh, no_point_holds_a_whole_outline) {
  // A disc of 6 cm whose 40 rim points all hang on the one in the middle.
  Cloth disc;
  disc.points.push_back({});
  for (std::uint32_t step = 0; step < 40; ++step) {
    const float angle = 6.2831853f * float(step) / 40.0f;
    disc.points.push_back({0.03f * std::cos(angle), 0.0f, 0.03f * std::sin(angle)});
    disc.triangles.push_back({0, step + 1, (step + 1) % 40 + 1});
  }
  const float before = 20.0f * 0.03f * 0.03f * std::sin(6.2831853f / 40.0f);
  const Look look = joined(disc, 0.004f);
  KCD2S_CHECK(look.whole);
  KCD2S_CHECK(look.most_edges <= 8);
  KCD2S_CHECK(look.triangles == 40);
  KCD2S_CHECK(std::fabs(look.area - before) < before * 1e-3f);
}

KCD2S_TEST(cloth_mesh, a_sliver_leaves_no_cloth) {
  // Cut off so close to the edge that two of its corners are one point.
  const std::vector<Vector3> points = {
      {0.0f, 0.0f, 0.0f}, {0.00005f, 0.0f, 0.0f}, {0.0f, 0.05f, 0.0f}};
  KCD2S_CHECK(join_cloth(points, {{0, 1, 2}}).triangles.empty());
}
