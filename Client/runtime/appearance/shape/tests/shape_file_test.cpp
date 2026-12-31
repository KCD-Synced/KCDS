#include "../shape_file.hpp"

#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "../../../files/base64.hpp"
#include "kcd2s/testkit.hpp"

using namespace kcds::runtime::appearance::shape;
using kcds::runtime::appearance::Vector3;
namespace refit = kcds::runtime::appearance::refit;
namespace files = kcds::runtime::files;

namespace {

// A grid of 2 x 2 x 2 points, a metre apart, whose moves grow from 0 at x = 0 to `most` tenths of
// a millimetre forward at x = 1.
std::string grid(int most) {
  std::vector<std::uint8_t> bytes;
  for (int point = 0; point < 8; ++point) {
    const int forward = point % 2 == 1 ? most : 0;
    for (const int value : {0, forward, 0}) {
      const auto word = std::uint16_t(std::int16_t(value));
      bytes.push_back(std::uint8_t(word & 0xff));
      bytes.push_back(std::uint8_t(word >> 8));
    }
  }
  return R"({"from":[0,0,0],"step":1,"size":[2,2,2],"data":")" + files::encode_base64(bytes) +
         "\"}";
}

std::string text(const std::string& parts) {
  return R"({"version":1,"middle":[0.9,0,1.4,0.1],
    "limbs":{"arm":{"from":[0.2,0,1.4],"to":[0.7,0,1.4]},
             "leg":{"from":[0.1,0,0.9],"to":[0.1,0,0.1],"leg":true}},
    "joints":{"Hips":"trunk","Arm":"arm","UpLeg":"leg"},
    "parts":)" +
         parts + "}";
}

bool read(const std::string& json, ShapeFile& file) {
  std::string error;
  return parse_shape_file({json.begin(), json.end()}, file, error);
}

// Vertices that each follow one joint: 0 the hips, 1 the arm, 2 the leg, 3 a strap on the arm.
refit::SkinFile skin(const std::vector<std::pair<Vector3, int>>& vertices) {
  refit::SkinFile skin;
  skin.joints = {{"Hips", -1, {}}, {"Arm", 0, {}}, {"UpLeg", 0, {}}, {"Strap", 1, {}}};
  for (const auto& [place, follows] : vertices) {
    skin.positions.insert(skin.positions.end(), place.begin(), place.end());
    skin.influences.push_back({{std::uint16_t(follows)}, {1.0f}});
  }
  return skin;
}

bool near(const Vector3& move, const Vector3& wanted) {
  return std::fabs(move[0] - wanted[0]) < 1e-5f && std::fabs(move[1] - wanted[1]) < 1e-5f &&
         std::fabs(move[2] - wanted[2]) < 1e-5f;
}

}  // namespace

KCD2S_TEST(shape_file, a_trunk_grows_by_its_height_and_its_grid) {
  ShapeFile file;
  KCD2S_CHECK(read(text(R"({"belly":{"growth":{"from":1,"step":0.1,"values":[0.1,0.3]},"moves":)" +
                        grid(100) + "}}"),
                   file));
  // Half way between the values, the trunk's middle 0.03 m forward there.
  const auto moves = moves_of(file, skin({{{0.5f, 0.2f, 1.05f}, 0}}), Wear::Body);
  KCD2S_CHECK(moves.size() == 1 && near(moves[0][0], {0.1f, 0.2f * 0.17f + 0.005f, 0.0f}));
  // Past the ends it goes on as at the ends.
  const auto past = moves_of(file, skin({{{2.0f, 0.1f, 1.8f}, 0}}), Wear::Body);
  KCD2S_CHECK(near(past[0][0], {0.6f, 0.01f, 0.0f}));
}

KCD2S_TEST(shape_file, a_limb_grows_from_its_middle_line) {
  ShapeFile file;
  KCD2S_CHECK(read(text(R"({"arms":{"limbs":{"arm":[0,0.2,0.4]}}})"), file));
  const auto moves = moves_of(
      file, skin({{{0.45f, 0.05f, 1.4f}, 1}, {{0.45f, 0.05f, 1.41f}, 0}, {{0.7f, 0.0f, 1.35f}, 3}}),
      Wear::Body);
  KCD2S_CHECK(near(moves[0][0], {0.0f, 0.01f, 0.0f}));
  // The trunk beside the arm stays, and a strap goes with the arm it hangs on.
  KCD2S_CHECK(near(moves[0][1], {0.0f, 0.0f, 0.0f}));
  KCD2S_CHECK(near(moves[0][2], {0.0f, 0.0f, -0.02f}));
}

KCD2S_TEST(shape_file, a_limb_has_a_grid_of_its_own) {
  ShapeFile file;
  KCD2S_CHECK(read(text(R"({"sleeve":{"limbMoves":{"arm":)" + grid(1000) + "}}}"), file));
  const auto moves =
      moves_of(file, skin({{{0.5f, 0.0f, 0.5f}, 1}, {{0.5f, 0.0f, 0.5f}, 0}}), Wear::Hanging);
  KCD2S_CHECK(near(moves[0][0], {0.0f, 0.05f, 0.0f}));
  // The trunk at the same place stays.
  KCD2S_CHECK(near(moves[0][1], {0.0f, 0.0f, 0.0f}));
}

KCD2S_TEST(shape_file, what_lies_between_trunk_and_limb_is_in_a_fold) {
  ShapeFile file;
  KCD2S_CHECK(read(text(R"({"sleeve":{"limbs":{"arm":[0.5]}}})"), file));
  refit::SkinFile piece = skin({{{0.5f, 0.0f, 0.5f}, 1}, {{0.5f, 0.0f, 0.5f}, 0}, {{0, 0, 0}, 0}});
  piece.influences[2].joints[1] = 1;
  piece.influences[2].weights[0] = piece.influences[2].weights[1] = 0.5f;
  KCD2S_CHECK((apart_from_folds(file, piece) == std::vector<float>{1.0f, 1.0f, 0.0f}));
}

KCD2S_TEST(shape_file, a_piece_that_hangs_goes_with_the_trunk) {
  ShapeFile file;
  KCD2S_CHECK(read(text(R"({"belly":{"moves":)" + grid(0) + R"(,"hanging":)" + grid(1000) +
                        R"(,"limbs":{"leg":[0.5]}}})"),
                   file));
  // Cloth on the leg: a skirt takes the grid that hangs, trousers widen with the leg.
  const refit::SkinFile cloth = skin({{{0.2f, 0.0f, 0.5f}, 2}});
  KCD2S_CHECK(near(moves_of(file, cloth, Wear::Hanging)[0][0], {0.0f, 0.02f, 0.0f}));
  KCD2S_CHECK(near(moves_of(file, cloth, Wear::Trousers)[0][0], {0.05f, 0.0f, 0.0f}));
}

KCD2S_TEST(shape_file, what_is_worn_goes_further_than_the_body) {
  ShapeFile file;
  std::string json = text(R"({"belly":{"growth":{"from":1,"step":1,"values":[0.2]}}})");
  json.insert(1, R"("spare":{"share":0.1,"most":0.005},)");
  KCD2S_CHECK(read(json, file));
  const refit::SkinFile both = skin({{{0.1f, 0.0f, 0.9f}, 0}, {{0.5f, 0.0f, 0.9f}, 0}});
  KCD2S_CHECK(near(moves_of(file, both, Wear::Body)[0][0], {0.02f, 0.0f, 0.0f}));
  KCD2S_CHECK(near(moves_of(file, both, Wear::Hanging)[0][0], {0.022f, 0.0f, 0.0f}));
  // Never by more than the most.
  KCD2S_CHECK(near(moves_of(file, both, Wear::Trousers)[0][1], {0.105f, 0.0f, 0.0f}));
}

KCD2S_TEST(shape_file, trousers_are_named) {
  ShapeFile file;
  std::string named = text(R"({"arms":{"limbs":{"arm":[0.1]}}})");
  named.insert(1, R"("trousers":["hose01_m01"],)");
  KCD2S_CHECK(read(named, file));
  KCD2S_CHECK(file.trousers.count("hose01_m01") == 1 && file.trousers.size() == 1);
}

KCD2S_TEST(shape_file, what_lies_along_a_bone_stretches_with_it) {
  ShapeFile file;
  std::string json = text(R"({"tall":{"lengths":{"Arm":0.1}}})");
  json.insert(1, R"("bones":{"Arm":{"parent":"Hips","from":[0,0,0],"to":[0.4,0,0]}},)");
  KCD2S_CHECK(read(json, file));
  refit::SkinFile piece = skin({{{0.2f, 0.1f, 0.0f}, 0},
                                {{0.6f, 0.0f, 0.0f}, 0},
                                {{0.4f, 0.1f, 0.0f}, 1},
                                {{0.3f, 0.0f, 0.0f}, 3}});
  // The strap hangs beside the bone, a quarter along it.
  piece.joints[3].parent = 0;
  piece.joints[3].bind[3] = 0.1f;
  const auto moves = moves_of(file, piece, Wear::Body);
  KCD2S_CHECK(near(moves[0][0], {0.02f, 0.0f, 0.0f}));
  KCD2S_CHECK(near(moves[0][1], {0.04f, 0.0f, 0.0f}));
  // What follows the joint at the end goes with it in the pose, the strap by its quarter.
  KCD2S_CHECK(near(moves[0][2], {0.0f, 0.0f, 0.0f}));
  KCD2S_CHECK(near(moves[0][3], {0.02f, 0.0f, 0.0f}));
  // A layer for some models changes no bones.
  KCD2S_CHECK(near(moves_of(file, piece, Wear::Body, false)[0][0], {0.0f, 0.0f, 0.0f}));
  json.replace(json.find("0.1}}}"), 3, "0.6");
  KCD2S_CHECK(!read(json, file));
  KCD2S_CHECK(!read(text(R"({"tall":{"lengths":{"Arm":0.1}}})"), file));
}

KCD2S_TEST(shape_file, a_part_tells_how_joints_swing) {
  ShapeFile file;
  // Nothing else is needed, and what is not known yet is left alone.
  KCD2S_CHECK(read(R"({"version":1,"parts":{"loose":{"later":1,
    "swings":{"LeftBreast":{"angle":8,"stiffness":6.5}}}}})",
                   file));
  const FilePart& loose = file.parts[0];
  KCD2S_CHECK(!loose.reshapes && loose.swings.size() == 1);
  KCD2S_CHECK(loose.swings[0].first == "LeftBreast");
  KCD2S_CHECK(loose.swings[0].second.angle == 8.0f && loose.swings[0].second.stiffness == 6.5f);
  KCD2S_CHECK(!loose.swings[0].second.damping && !loose.swings[0].second.gravity);
  KCD2S_CHECK(moves_of(file, skin({{{0.0f, 0.1f, 1.2f}, 0}}), Wear::Body).empty());
  KCD2S_CHECK(!read(R"({"version":1,"parts":{"a":{"swings":{"X":{"angle":31}}}}})", file));
  KCD2S_CHECK(!read(R"({"version":1,"parts":{"a":{"swings":{"X":{"damping":31}}}}})", file));
  KCD2S_CHECK(!read(R"({"version":1,"parts":{"a":{"swings":{"X":3}}}})", file));
  // A part that also moves something needs the body.
  KCD2S_CHECK(!read(R"({"version":1,"parts":{"a":{"swings":{},
    "growth":{"from":0,"step":1,"values":[0.1]}}}})",
                    file));
}

KCD2S_TEST(shape_file, a_file_can_place_the_vertices_of_a_model) {
  ShapeFile file;
  // One vertex at 0.0001, 0.0256 and -0.0001 m.
  const std::string places = R"({"version":1,"fitted":{"coat01.skin":"AQAAAf//"}})";
  KCD2S_CHECK(read(places, file));
  const std::vector<float>& coat = file.fitted["coat01.skin"];
  KCD2S_CHECK(coat.size() == 3 && near({coat[0], coat[1], coat[2]}, {0.0001f, 0.0256f, -0.0001f}));
  KCD2S_CHECK(!read(R"({"version":1,"fitted":{"coat01.skin":"AQAAAQ=="}})", file));
  KCD2S_CHECK(!read(R"({"version":1,"fitted":{"a/coat01.skin":"AQAAAf//"}})", file));
  KCD2S_CHECK(!read(R"({"version":1,"fitted":{}})", file));
}

KCD2S_TEST(shape_file, files_that_are_none_are_refused) {
  ShapeFile file;
  const std::string part = R"({"arms":{"limbs":{"arm":[0.1]}}})";
  KCD2S_CHECK(read(text(part), file));
  std::string other_version = text(part);
  other_version.replace(other_version.find(":1"), 2, ":2");
  KCD2S_CHECK(!read(other_version, file));
  std::string short_grid = grid(1);
  short_grid.replace(short_grid.find("[2,2,2]"), 7, "[2,2,3]");
  for (const std::string& parts :
       {std::string("{}"), std::string(R"({"Arms":{}})"), std::string(R"({"arms":[]})"),
        std::string(R"({"arms":{"limbs":{"tail":[0.1]}}})"),
        std::string(R"({"arms":{"limbs":{"arm":[]}}})"),
        std::string(R"({"arms":{"growth":{"from":0,"step":0,"values":[1]}}})"),
        R"({"arms":{"moves":)" + short_grid + "}}"}) {
    KCD2S_CHECK(!read(text(parts), file));
  }
  KCD2S_CHECK(!read("", file));
  // A limb without a length, a number beyond all bodies and more parts than a layer can have.
  std::string no_limb = text(part);
  no_limb.replace(no_limb.find("[0.7,0,1.4]"), 11, "[0.2,1e-30,1.4]");
  KCD2S_CHECK(!read(no_limb, file));
  KCD2S_CHECK(!read(text(R"({"arms":{"limbs":{"arm":[-3e38,3e38]}}})"), file));
  std::string many;
  for (int number = 0; number < 9; ++number) {
    many += (number == 0 ? "\"p" : ",\"p") + std::to_string(number) + "\":{}";
  }
  KCD2S_CHECK(!read(text("{" + many + "}"), file));
}
