#include "../uncovered.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "kcd2s/testkit.hpp"

namespace cut = kcds::runtime::appearance::cut;
using kcds::runtime::appearance::Vector3;

namespace {

constexpr int kColumns = 24;
constexpr int kRows = 40;
constexpr Vector3 kOut = {1.0f, 0.0f, 0.0f};
constexpr Vector3 kUp = {0.0f, 1.0f, 0.0f};

// A skirt: a tube round the z axis from the ground to one metre.
void skirt(std::vector<float>& positions, std::vector<std::uint32_t>& indices, float radius) {
  for (int row = 0; row <= kRows; ++row) {
    for (int column = 0; column < kColumns; ++column) {
      const float angle = 6.2831853f * float(column) / float(kColumns);
      positions.insert(positions.end(), {radius * std::cos(angle), radius * std::sin(angle),
                                         float(row) / float(kRows)});
    }
  }
  for (int row = 0; row < kRows; ++row) {
    for (int column = 0; column < kColumns; ++column) {
      const auto at = [](int r, int c) { return std::uint32_t(r * kColumns + c % kColumns); };
      const std::uint32_t a = at(row, column);
      const std::uint32_t b = at(row, column + 1);
      const std::uint32_t c = at(row + 1, column + 1);
      const std::uint32_t d = at(row + 1, column);
      indices.insert(indices.end(), {a, b, c, a, c, d});
    }
  }
}

cut::Uncovered cut_at(float radius, std::vector<cut::Point2> points) {
  std::vector<float> positions;
  std::vector<std::uint32_t> indices;
  skirt(positions, indices, radius);
  cut::CutLine line;
  line.points = std::move(points);
  line.depth = 1.0f;
  cut::CutMesh mesh;
  if (!cut::cut_mesh(positions, indices, line, mesh)) {
    return {};
  }
  std::vector<float> opened = mesh.positions;
  // The two sides of the cut part by 6 cm each.
  for (std::size_t vertex = 0; vertex < mesh.sides.size(); ++vertex) {
    opened[vertex * 3] += 0.06f * float(mesh.sides[vertex]);
  }
  return cut::uncovered_by(mesh, opened);
}

}  // namespace

KCD2S_TEST(uncovered, the_legs_show_where_the_skirt_fell) {
  // Drawn from left to right, so what is below falls.
  const cut::Uncovered skirt = cut_at(0.2f, {{-0.5f, 0.51f}, {0.5f, 0.51f}});
  KCD2S_CHECK(!skirt.fallen.empty());
  KCD2S_CHECK(cut::bares(skirt, {0.1f, 0.0f, 0.1f}));
  KCD2S_CHECK(cut::bares(skirt, {0.1f, 0.0f, 0.45f}));
  // One looks up between the legs, and a little where the cloth lies nearer.
  KCD2S_CHECK(cut::bares(skirt, {0.02f, 0.0f, 0.53f}));
  KCD2S_CHECK(cut::bares(skirt, {0.02f, 0.0f, 0.85f}));
  KCD2S_CHECK(cut::bares(skirt, {0.17f, 0.0f, 0.57f}));
  KCD2S_CHECK(!cut::bares(skirt, {0.17f, 0.0f, 0.8f}));
  KCD2S_CHECK(!cut::bares(skirt, {0.1f, 0.0f, 2.0f}));
  // Above its waist the body was never under it.
  KCD2S_CHECK(!cut::bares(skirt, {0.1f, 0.0f, 1.2f}));
  // Nor a hand beside it, at the height of the cut.
  KCD2S_CHECK(!cut::bares(skirt, {0.4f, 0.0f, 0.51f}));
}

KCD2S_TEST(uncovered, only_what_the_fallen_part_covered_shows) {
  // Drawn from right to left, so what is above falls.
  const cut::Uncovered skirt = cut_at(0.2f, {{0.5f, 0.51f}, {-0.5f, 0.51f}});
  KCD2S_CHECK(cut::bares(skirt, {0.1f, 0.0f, 0.9f}));
  KCD2S_CHECK(cut::bares(skirt, {0.19f, 0.0f, 0.7f}));
  KCD2S_CHECK(!cut::bares(skirt, {0.1f, 0.0f, 1.2f}));
}

KCD2S_TEST(uncovered, nothing_sticks_out_of_a_tight_hem) {
  cut::Uncovered skirt = cut_at(0.2f, {{-0.5f, 0.51f}, {0.5f, 0.51f}});
  KCD2S_CHECK(cut::bares(skirt, {0.19f, 0.0f, 0.3f}));
  KCD2S_CHECK(!cut::bares(skirt, {0.19f, 0.0f, 0.6f}));
  // Nor out of cloth that waits to fall.
  skirt.hangs = true;
  KCD2S_CHECK(!cut::bares(skirt, {0.19f, 0.0f, 0.3f}));
  KCD2S_CHECK(cut::bares(skirt, {0.1f, 0.0f, 0.3f}));
}

KCD2S_TEST(uncovered, legs_close_under_the_hem_are_tucked_in) {
  const auto skirt =
      std::make_shared<cut::Uncovered>(cut_at(0.2f, {{-0.5f, 0.51f}, {0.5f, 0.51f}}));
  const cut::WornOver over{{skirt}, {}};
  // Close under the cloth, at the hem, below it and where the cloth hangs loose.
  const float under = cut::tucked(over, {0.19f, 0.0f, 0.575f}, kOut);
  KCD2S_CHECK(under > 0.025f && under <= 0.03f + 1e-5f);
  const float at_hem = cut::tucked(over, {0.19f, 0.0f, 0.51f}, kOut);
  KCD2S_CHECK(at_hem > 0.0f && at_hem < under);
  KCD2S_CHECK(cut::tucked(over, {0.19f, 0.0f, 0.47f}, kOut) == 0.0f);
  KCD2S_CHECK(cut::tucked(over, {0.1f, 0.0f, 0.575f}, kOut) == 0.0f);
}

KCD2S_TEST(uncovered, the_nearest_place_is_found) {
  std::vector<Vector3> places;
  for (int index = 0; index < 500; ++index) {
    const float at = float(index);
    places.push_back({std::sin(at * 1.3f), 0.2f * std::cos(at * 2.1f), std::sin(at * 0.7f) + 1.0f});
  }
  const cut::NearPlaces near(places);
  for (int index = 0; index < 200; ++index) {
    const float at = float(index);
    const Vector3 from = {1.3f * std::cos(at), 0.3f * std::sin(at * 3.0f), 0.012f * at - 0.2f};
    float nearest = 0.45f;
    for (const Vector3& place : places) {
      nearest =
          std::min(nearest, std::hypot(place[0] - from[0], place[1] - from[1], place[2] - from[2]));
    }
    KCD2S_CHECK(std::fabs(near.distance(from, 0.45f) - nearest) < 1e-5f);
  }
  KCD2S_CHECK(cut::NearPlaces().distance({0.0f, 0.0f, 0.0f}, 0.5f) == 0.5f);
}

KCD2S_TEST(uncovered, a_slit_shows_what_lies_in_it) {
  const cut::Uncovered skirt = cut_at(0.2f, {{0.01f, -0.1f}, {0.01f, 0.5f}});
  KCD2S_CHECK(skirt.fallen.empty());
  KCD2S_CHECK(cut::bares(skirt, {0.03f, -0.185f, 0.2f}));
  KCD2S_CHECK(!cut::bares(skirt, {0.03f, -0.185f, 0.8f}));
  KCD2S_CHECK(!cut::bares(skirt, {0.185f, 0.0f, 0.2f}));
}

KCD2S_TEST(uncovered, a_place_shows_only_when_every_piece_over_it_is_open) {
  const auto upper = std::make_shared<cut::Uncovered>();
  upper->model = "upper.skin";
  upper->fallen = std::vector<Vector3>{{0.0f, 0.0f, 0.0f}};
  const auto lower = std::make_shared<cut::Uncovered>();
  lower->model = "lower.skin";
  lower->kept = std::vector<Vector3>{{0.0f, 0.01f, 0.0f}};
  KCD2S_CHECK(cut::is_bared({{upper}, {}}, {0.0f, 0.02f, 0.0f}, kUp));
  KCD2S_CHECK(!cut::is_bared({{upper, lower}, {}}, {0.0f, 0.02f, 0.0f}, kUp));
  // Another cut in the lower piece bares it there too.
  const auto second = std::make_shared<cut::Uncovered>();
  second->model = "lower.skin";
  second->fallen = std::vector<Vector3>{{0.0f, 0.01f, 0.0f}};
  KCD2S_CHECK(cut::is_bared({{upper, lower, second}, {}}, {0.0f, 0.02f, 0.0f}, kUp));
  // Clothes without a cut cover what lies straight under them, not what is beside them.
  const auto patch_at = [](float x) {
    return std::make_shared<const cut::Cloth>(cut::Cloth{
        "boot.skin", "",
        cut::ClothSurface({x - 0.02f, 0.03f, -0.02f, x + 0.02f, 0.03f, -0.02f, x, 0.03f, 0.02f},
                          {0, 1, 2})});
  };
  KCD2S_CHECK(!cut::is_bared({{upper}, {patch_at(0.0f)}}, {0.0f, 0.02f, 0.0f}, kUp));
  KCD2S_CHECK(cut::is_bared({{upper}, {patch_at(0.03f)}}, {0.0f, 0.02f, 0.0f}, kUp));
  // What shows at their border all the same is moved in under them.
  KCD2S_CHECK(cut::tucked({{upper}, {patch_at(0.0f)}}, {0.0f, 0.02f, 0.0f}, kUp) > 0.025f);
  KCD2S_CHECK(cut::tucked({{upper}, {patch_at(0.03f)}}, {0.0f, 0.02f, 0.0f}, kUp) == 0.0f);
}

KCD2S_TEST(uncovered, cloth_over_a_place_is_found_at_any_height) {
  std::vector<float> positions;
  std::vector<std::uint32_t> indices;
  skirt(positions, indices, 0.2f);
  const cut::ClothSurface cloth(positions, indices);
  for (int step = 0; step < 50; ++step) {
    const float height = 0.01f + 0.0195f * float(step);
    const auto far = cloth.over({0.17f, 0.0f, height}, kOut, -0.01f, 0.04f);
    KCD2S_CHECK(far && std::fabs(*far - 0.03f) < 1e-4f);
    KCD2S_CHECK(cloth.over({0.205f, 0.0f, height}, kOut, -0.01f, 0.04f).has_value());
    KCD2S_CHECK(!cloth.over({0.1f, 0.0f, height}, kOut, -0.01f, 0.04f));
  }
  KCD2S_CHECK(!cloth.over({0.17f, 0.0f, 1.2f}, kOut, -0.01f, 0.04f));
  KCD2S_CHECK(!cut::ClothSurface().over({0.0f, 0.0f, 0.0f}, kOut, -0.01f, 0.04f));
}
