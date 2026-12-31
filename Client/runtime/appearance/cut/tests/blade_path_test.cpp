#include <cmath>

#include "../blade_path.hpp"
#include "kcd2s/testkit.hpp"

using namespace kcds::runtime::appearance::cut;
using kcds::runtime::appearance::Vector3;
namespace refit = kcds::runtime::appearance::refit;

namespace {

bool near(const Vector3& a, const Vector3& b) {
  return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]) < 1e-4f;
}

// Two strips of cloth across the front, the outer one 3 cm before the plane, cut level from the
// right to the left of who wears it.
CutMesh strips() {
  CutMesh mesh;
  for (const float y : {-0.03f, 0.02f}) {
    for (int step = 0; step <= 20; ++step) {
      mesh.positions.insert(mesh.positions.end(), {0.2f - 0.02f * float(step), y, 1.0f});
    }
  }
  for (std::uint32_t vertex = 0; vertex < mesh.positions.size() / 3; ++vertex) {
    mesh.sources.push_back({{vertex, 0, 0}, {1.0f, 0.0f, 0.0f}});
  }
  return mesh;
}

CutLine level() {
  CutLine line;
  line.origin = {0.0f, 0.0f, 1.0f};
  line.right = {1.0f, 0.0f, 0.0f};
  line.up = {0.0f, 0.0f, 1.0f};
  line.normal = {0.0f, -1.0f, 0.0f};
  line.points = {{-0.2f, 0.0f}, {0.2f, 0.0f}};
  return line;
}

refit::SkinFile skin_of(std::size_t vertices) {
  refit::SkinFile skin;
  skin.joints.resize(1);
  refit::Influence influence;
  influence.weights[0] = 1.0f;
  skin.influences.assign(vertices, influence);
  return skin;
}

Vector3 turned(const std::array<float, 4>& q, const Vector3& v) {
  const Vector3 t{2 * (q[1] * v[2] - q[2] * v[1]), 2 * (q[2] * v[0] - q[0] * v[2]),
                  2 * (q[0] * v[1] - q[1] * v[0])};
  return {v[0] + q[3] * t[0] + q[1] * t[2] - q[2] * t[1],
          v[1] + q[3] * t[1] + q[2] * t[0] - q[0] * t[2],
          v[2] + q[3] * t[2] + q[0] * t[1] - q[1] * t[0]};
}

}  // namespace

KCD2S_TEST(blade_path, the_blades_go_over_the_outer_cloth) {
  const CutMesh mesh = strips();
  const BladePath path = blade_path(skin_of(mesh.positions.size() / 3), mesh, level());
  KCD2S_CHECK(!path.points.empty() && std::fabs(path.length - 0.4f) < 1e-5f);
  const auto still = [](std::size_t) {
    return refit::Matrix34{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
  };
  KCD2S_CHECK(near(blade_frame(path, 0.0f, still).place, {-0.2f, -0.03f, 1.0f}));
  KCD2S_CHECK(near(blade_frame(path, 0.13f, still).place, {-0.07f, -0.03f, 1.0f}));
  // Cut to its end they stay there.
  const BladeFrame end = blade_frame(path, 9.0f, still);
  KCD2S_CHECK(near(end.place, {0.2f, -0.03f, 1.0f}));
  KCD2S_CHECK(near(turned(end.turn, {1, 0, 0}), {1, 0, 0}));
  KCD2S_CHECK(near(turned(end.turn, {0, 1, 0}), {0, 0, 1}));
  KCD2S_CHECK(near(turned(end.turn, {0, 0, 1}), {0, -1, 0}));
}

KCD2S_TEST(blade_path, the_blades_move_with_the_body) {
  const CutMesh mesh = strips();
  const BladePath path = blade_path(skin_of(mesh.positions.size() / 3), mesh, level());
  // A quarter turn to the left and two metres aside.
  const auto away = [](std::size_t) {
    return refit::Matrix34{0, -1, 0, 2, 1, 0, 0, 0, 0, 0, 1, 0};
  };
  const BladeFrame frame = blade_frame(path, 0.4f, away);
  KCD2S_CHECK(near(frame.place, {2.03f, 0.2f, 1.0f}));
  KCD2S_CHECK(near(turned(frame.turn, {1, 0, 0}), {0, 1, 0}));
  KCD2S_CHECK(near(turned(frame.turn, {0, 0, 1}), {1, 0, 0}));
}

KCD2S_TEST(blade_path, a_skin_of_another_mesh_gives_no_path) {
  KCD2S_CHECK(blade_path(skin_of(3), strips(), level()).points.empty());
}
