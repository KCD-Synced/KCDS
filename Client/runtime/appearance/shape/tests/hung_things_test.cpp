#include "../hung_things.hpp"

#include <cmath>
#include <utility>

#include "kcd2s/testkit.hpp"

using namespace kcds::runtime::appearance;

namespace {

// Upright squares that face y, each held by one joint.
struct Piece {
  refit::SkinFile skin;
  cut::SkinSurface surface;

  void square(float y, float from, float size, std::uint16_t joint) {
    const auto first = std::uint32_t(skin.influences.size());
    for (const auto& [x, z] : {std::pair{0.0f, from}, std::pair{size, from},
                               std::pair{0.0f, from + size}, std::pair{size, from + size}}) {
      skin.positions.insert(skin.positions.end(), {x, y, z});
      skin.influences.push_back({{joint, 0, 0, 0}, {1.0f, 0.0f, 0.0f, 0.0f}});
    }
    for (const std::uint32_t corner : {0, 1, 2, 2, 1, 3}) {
      surface.indices.push_back(first + corner);
    }
    surface.positions = skin.positions;
  }
};

constexpr std::uint16_t kSpine = 0;
constexpr std::uint16_t kStrap = 1;
constexpr std::uint16_t kPouch = 2;
constexpr std::uint16_t kSimulated = 3;

// Vertices 0 to 3 are the dress, 4 to 11 the front and back of the pouch, 12 to 15 its strap, held
// by half at the upper end, and 16 to 19 cloth of the simulation.
Piece dress_with_pouch() {
  Piece piece;
  piece.skin.joints = {{"Spine", -1, {}},
                       {"dress_pouch_01", 0, {}},
                       {"dress_pouch_02_end", 1, {}},
                       {"vcloth_joint_0", 0, {}}};
  piece.square(0.0f, 0.0f, 1.0f, kSpine);
  piece.square(0.02f, 0.4f, 0.1f, kPouch);
  piece.square(0.06f, 0.4f, 0.1f, kPouch);
  piece.square(0.02f, 0.5f, 0.05f, kStrap);
  for (const std::size_t vertex : {14, 15}) {
    piece.skin.influences[vertex] = {{kStrap, kSpine, 0, 0}, {0.5f, 0.5f, 0.0f, 0.0f}};
  }
  piece.square(0.02f, 0.1f, 0.1f, kSimulated);
  return piece;
}

// Farther the higher and the farther out a place lies.
std::vector<Vector3> growth(const Piece& piece) {
  std::vector<Vector3> moves;
  for (std::size_t at = 0; at < piece.skin.positions.size(); at += 3) {
    moves.push_back(
        {0.0f, 0.1f * piece.skin.positions[at + 2] + piece.skin.positions[at + 1], 0.0f});
  }
  return moves;
}

shape::ShapeFile body() {
  shape::ShapeFile file;
  file.joints = {{"Spine", shape::ShapeFile::kTrunk}};
  return file;
}

}  // namespace

KCD2S_TEST(hung_things, a_pouch_goes_in_one_piece_as_its_back_does) {
  const Piece piece = dress_with_pouch();
  const auto hung = shape::things_hung(body(), piece.skin, piece.surface);
  KCD2S_CHECK(hung && hung->things.size() == 1);
  if (!hung) {
    return;
  }
  // Neither the dress nor its simulated cloth.
  KCD2S_CHECK(hung->things.front().size() == 12 && hung->things.front().front().first == 4);
  auto moves = growth(piece);
  const auto before = moves;
  shape::keep_whole(*hung, moves);
  const float together = moves[4][1];
  // Its back would have gone 6 to 7 cm out, its front up to 11.
  KCD2S_CHECK(together > 0.066f && together < 0.0701f);
  for (std::size_t vertex = 4; vertex < 14; ++vertex) {
    KCD2S_CHECK(moves[vertex][0] == 0.0f && moves[vertex][1] == together);
  }
  KCD2S_CHECK(std::fabs(moves[14][1] - (together + before[14][1]) / 2) < 1e-6f);
  for (const std::size_t vertex : {0, 1, 2, 3, 16, 17, 18, 19}) {
    KCD2S_CHECK(moves[vertex] == before[vertex]);
  }
}

KCD2S_TEST(hung_things, what_is_sewn_to_the_cloth_bends_with_it) {
  Piece piece;
  piece.skin.joints = {{"Spine", -1, {}}, {"hood_tail_01", 0, {}}};
  piece.square(0.0f, 0.0f, 1.0f, 0);
  piece.skin.influences.back().joints[0] = 1;
  KCD2S_CHECK(!shape::things_hung(body(), piece.skin, piece.surface));
}

KCD2S_TEST(hung_things, a_braid_bends_with_what_it_lies_on) {
  shape::ShapeFile file = body();
  file.joints.emplace("Spine4", shape::ShapeFile::kTrunk);
  file.joints.emplace("Head", shape::ShapeFile::kTrunk);
  Piece braid = dress_with_pouch();
  braid.skin.joints[0].name = "Spine4";
  KCD2S_CHECK(!shape::things_hung(file, braid.skin, braid.surface));
  braid.skin.joints = {
      {"Spine4", -1, {}}, {"Head", 0, {}}, {"braid_01", 1, {}}, {"braid_end", 2, {}}};
  KCD2S_CHECK(!shape::things_hung(file, braid.skin, braid.surface));
}

KCD2S_TEST(hung_things, a_boot_is_no_thing_hung_on_the_foot) {
  Piece boot = dress_with_pouch();
  boot.skin.joints[0].name = "LeftFoot";
  boot.skin.joints[kStrap].name = "LeftToeBase";
  shape::ShapeFile file = body();
  file.joints.emplace("LeftFoot", 0);
  KCD2S_CHECK(!shape::things_hung(file, boot.skin, boot.surface));
  // A file that only makes legs longer names no more than the bones it does that to.
  boot.skin.joints = {
      {"Spine", -1, {}}, {"LeftLeg", 0, {}}, {"LeftFoot", 1, {}}, {"LeftToeBase", 2, {}}};
  file = body();
  file.bones.push_back({});
  file.bones.back().joint = "LeftLeg";
  KCD2S_CHECK(!shape::things_hung(file, boot.skin, boot.surface));
}

KCD2S_TEST(hung_things, a_thing_that_does_not_move_stays) {
  const Piece piece = dress_with_pouch();
  const auto hung = shape::things_hung(body(), piece.skin, piece.surface);
  std::vector<Vector3> moves(piece.skin.influences.size(), Vector3{});
  shape::keep_whole(*hung, moves);
  for (const Vector3& move : moves) {
    KCD2S_CHECK(move == Vector3{});
  }
}
