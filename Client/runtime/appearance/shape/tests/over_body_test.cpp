#include "../over_body.hpp"

#include <algorithm>
#include <cmath>

#include "../../cut/cloth_surface.hpp"
#include "kcd2s/testkit.hpp"

using namespace kcds::runtime::appearance;
using shape::PartMoves;

namespace {

constexpr float kWide = 0.2f;

// An upright square in front of the y axis, `cells` along each side, facing y.
cut::SkinSurface square(int cells, float y) {
  cut::SkinSurface surface;
  for (int row = 0; row <= cells; ++row) {
    for (int column = 0; column <= cells; ++column) {
      surface.positions.insert(surface.positions.end(), {kWide * float(column) / float(cells), y,
                                                         kWide * float(row) / float(cells)});
      surface.normals.insert(surface.normals.end(), {0.0f, 1.0f, 0.0f});
    }
  }
  const auto vertex = [&](int row, int column) {
    return std::uint32_t(row * (cells + 1) + column);
  };
  for (int row = 0; row < cells; ++row) {
    for (int column = 0; column < cells; ++column) {
      for (const std::uint32_t corner :
           {vertex(row, column), vertex(row, column + 1), vertex(row + 1, column),
            vertex(row + 1, column), vertex(row, column + 1), vertex(row + 1, column + 1)}) {
        surface.indices.push_back(corner);
      }
    }
  }
  return surface;
}

// Grows a round bump in the middle, as a file's grid does.
PartMoves bump(const cut::SkinSurface& surface) {
  PartMoves part{"bump", {}, std::vector<float>(surface.positions.size() / 3, 1.0f)};
  for (std::size_t at = 0; at < surface.positions.size(); at += 3) {
    const float x = (surface.positions[at] - kWide / 2) / 0.05f;
    const float z = (surface.positions[at + 2] - kWide / 2) / 0.05f;
    part.moves.push_back({0.0f, 0.06f * std::exp(-x * x - z * z), 0.0f});
  }
  return part;
}

// How far the body comes through the cloth, with `amount` of the part.
float through(const cut::SkinSurface& body, const PartMoves& body_part,
              const cut::SkinSurface& cloth, const PartMoves& cloth_part, float amount) {
  std::vector<float> places = cloth.positions;
  for (std::size_t at = 0; at < places.size(); ++at) {
    places[at] += amount * cloth_part.moves[at / 3][at % 3];
  }
  const cut::ClothSurface surface(places, cloth.indices);
  float most = -1.0f;
  for (std::size_t vertex = 0; vertex < body_part.moves.size(); ++vertex) {
    const float* place = &body.positions[vertex * 3];
    const auto far =
        surface.over({place[0], place[1] + amount * body_part.moves[vertex][1], place[2]},
                     {0.0f, 1.0f, 0.0f}, -0.1f, 0.1f);
    most = std::max(most, far ? -*far : -1.0f);
  }
  return most;
}

}  // namespace

KCD2S_TEST(over_body, a_body_that_grows_round_stays_under_coarse_cloth) {
  const cut::SkinSurface body = square(40, 0.0f);
  const cut::SkinSurface cloth = square(5, 0.002f);
  const PartMoves grown = bump(body);
  std::vector<PartMoves> parts = {bump(cloth)};
  KCD2S_CHECK(through(body, grown, cloth, parts[0], 1.0f) > 0.004f);
  shape::keep_over_body(body, {grown}, cloth, parts);
  for (const float amount : {0.25f, 0.5f, 1.0f}) {
    KCD2S_CHECK(through(body, grown, cloth, parts[0], amount) < 0.0f);
  }
  // The corners, where nothing grows, stay.
  KCD2S_CHECK(parts[0].moves.front()[1] < 0.001f && parts[0].moves.back()[1] < 0.001f);
}

KCD2S_TEST(over_body, cloth_the_body_does_not_reach_keeps_its_moves) {
  const cut::SkinSurface body = square(40, 0.0f);
  const cut::SkinSurface cloth = square(5, 0.035f);
  std::vector<PartMoves> parts = {bump(cloth), {"other", bump(cloth).moves, bump(cloth).gives}};
  const std::vector<PartMoves> before = parts;
  shape::keep_over_body(body, {bump(body)}, cloth, parts);
  KCD2S_CHECK(parts[0].moves == before[0].moves);
  // Nor does a part change that the body has not.
  const cut::SkinSurface tight = square(5, 0.002f);
  shape::keep_over_body(body, {bump(body)}, tight, parts);
  KCD2S_CHECK(parts[0].moves != before[0].moves);
  KCD2S_CHECK(parts[1].moves == before[1].moves);
}

KCD2S_TEST(over_body, a_seam_stays_closed) {
  const cut::SkinSurface body = square(40, 0.0f);
  cut::SkinSurface cloth = square(5, 0.002f);
  // Every triangle gets corners of its own.
  cut::SkinSurface apart;
  for (const std::uint32_t vertex : cloth.indices) {
    apart.indices.push_back(std::uint32_t(apart.indices.size()));
    apart.positions.insert(apart.positions.end(), cloth.positions.begin() + vertex * 3,
                           cloth.positions.begin() + vertex * 3 + 3);
    apart.normals.insert(apart.normals.end(), {0.0f, 1.0f, 0.0f});
  }
  std::vector<PartMoves> whole = {bump(cloth)};
  std::vector<PartMoves> split = {bump(apart)};
  shape::keep_over_body(body, {bump(body)}, cloth, whole);
  shape::keep_over_body(body, {bump(body)}, apart, split);
  for (std::size_t at = 0; at < cloth.indices.size(); ++at) {
    KCD2S_CHECK(split[0].moves[at] == whole[0].moves[cloth.indices[at]]);
  }
}

KCD2S_TEST(over_body, a_seam_between_other_joints_stays_closed) {
  const cut::SkinSurface body = square(40, 0.0f);
  cut::SkinSurface cloth = square(5, 0.002f);
  // The corner in the middle a second time; it lies in a fold as far as its own joints go.
  const std::size_t middle = cloth.positions.size() / 6;
  for (std::size_t axis = 0; axis < 3; ++axis) {
    cloth.positions.push_back(cloth.positions[middle * 3 + axis]);
    cloth.normals.push_back(cloth.normals[middle * 3 + axis]);
  }
  std::vector<PartMoves> parts = {bump(cloth)};
  parts[0].gives.back() = 0.0f;
  shape::keep_over_body(body, {bump(body)}, cloth, parts);
  KCD2S_CHECK(parts[0].moves.back() == parts[0].moves[middle]);
}

KCD2S_TEST(over_body, a_lining_does_not_hide_the_cloth_over_it) {
  const cut::SkinSurface body = square(40, 0.0f);
  const cut::SkinSurface outer = square(5, 0.002f);
  cut::SkinSurface cloth = square(5, 0.001f);
  for (float& axis : cloth.normals) {
    axis = -axis;
  }
  const auto lining = std::uint32_t(cloth.positions.size() / 3);
  cloth.positions.insert(cloth.positions.end(), outer.positions.begin(), outer.positions.end());
  cloth.normals.insert(cloth.normals.end(), outer.normals.begin(), outer.normals.end());
  for (const std::uint32_t vertex : outer.indices) {
    cloth.indices.push_back(lining + vertex);
  }
  std::vector<PartMoves> parts = {bump(cloth)};
  shape::keep_over_body(body, {bump(body)}, cloth, parts);
  std::vector<PartMoves> alone = {bump(outer)};
  shape::keep_over_body(body, {bump(body)}, outer, alone);
  KCD2S_CHECK(
      std::equal(alone[0].moves.begin(), alone[0].moves.end(), parts[0].moves.begin() + lining));
}

KCD2S_TEST(over_body, only_cloth_that_faces_as_the_body_does_is_moved) {
  const cut::SkinSurface body = square(40, 0.0f);
  cut::SkinSurface beside = square(5, 0.002f);
  for (float& axis : beside.normals) {
    axis = -axis;
  }
  std::vector<PartMoves> parts = {bump(beside)};
  shape::keep_over_body(body, {bump(body)}, beside, parts);
  KCD2S_CHECK(parts[0].moves == bump(beside).moves);
}

KCD2S_TEST(over_body, a_seam_to_another_skin_stays_near_it) {
  // The whole body moves out, the cloth not at all.
  const cut::SkinSurface body = square(40, 0.0f);
  const cut::SkinSurface cloth = square(5, 0.002f);
  const PartMoves out{
      "out", std::vector<Vector3>(body.positions.size() / 3, {0.0f, 0.02f, 0.0f}), {}};
  const std::size_t vertices = cloth.positions.size() / 3;
  std::vector<PartMoves> parts = {
      {"out", std::vector<Vector3>(vertices), std::vector<float>(vertices, 1.0f)}};
  // One in a fold takes nothing of it.
  parts[0].gives[15] = 0.0f;
  shape::keep_over_body(body, {out}, cloth, parts);
  KCD2S_CHECK(std::fabs(parts[0].moves.front()[1]) < 0.0021f);
  KCD2S_CHECK(std::fabs(parts[0].moves[14][1] - 0.02f) < 0.001f);
  KCD2S_CHECK(parts[0].moves[15][1] == 0.0f);
}
