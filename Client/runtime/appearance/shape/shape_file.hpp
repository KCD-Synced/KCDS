// The parts of a body a resource describes itself (Player.setModelShape's `file`), as a file it
// streams: how far every place of the body goes when a part is grown all the way.
//
// A place on the trunk goes away from the trunk's middle by the part's `growth` at its height and
// by the part's `moves`, a grid of moves in the space around the body. A place on a limb goes away
// from the limb's middle line by the limb's growth there, and by a grid of its own. What a vertex
// belongs to is told by the joints it follows, so a sleeve goes with the arm and not with the waist
// it hangs beside. A piece that hangs, such as a skirt, goes with the trunk down to its hem, also
// where it follows the legs, and can have a grid of its own, `hanging`: it falls straight from a
// belly where a skin turns back below it.
//
// A file can also place every vertex of a worn model itself, for a piece fitted to a body by hand:
// `fitted`. The other shapes then grow from there.
//
// The file is JSON. Metres, on the body as its skeleton stands at rest: x to the side, y the way
// it faces, z up from the feet.
//   version  1
//   middle   [height, depth, height, depth]: the trunk's middle line, at the hips and at the neck
//   limbs    { <limb>: { from: [x, y, z], to: [x, y, z], leg?: true } }
//   joints   { <joint>: <limb> or "trunk" }, every joint of the body. One of a piece that is not
//            the body's (a strap, a pouch) goes with the nearest above it that is.
//            A small thing that hangs there goes in one piece (hung_things.hpp).
//   bones    { <joint>: { parent: <joint>, from: [x, y, z], to: [x, y, z] } }, optional: the bones
//            whose lengths parts change, each by the joint it ends at, with the joint it hangs from
//            and the places of both.
//   trousers [<name>], optional: the worn skins that follow the legs, by the names of their files
//            in lower case without the ending. All others hang.
//   spare    { share, most }, optional: what is worn over the body goes further from the middle
//            than the body does, by this share of its move and at most so many metres, so the body
//            does not come through where the two are bent differently.
//   fitted   { <model>: places }, optional: where the vertices of a worn .skin lie, by the name of
//            its file in lower case, as base64 of signed 16-bit numbers, little endian, x y z of
//            each vertex in tenths of a millimetre. A model with another number of vertices is left
//            alone. A file with these needs nothing else but its version.
//   parts    { <part>: { growth?: { from, step, values }, moves?: grid, hanging?: grid,
//                        limbs?: { <limb>: values }, limbMoves?: { <limb>: grid }, lengths?: {
//                        <joint>: share }, swings?: { <joint>: { angle?, stiffness?, damping?,
//                        gravity? } } } }
//     growth and a limb's values are shares of the distance from the middle: 0.1 widens by a
//     tenth. The values of a limb are spread evenly from its `from` to its `to`.
//     a grid is { from: [x, y, z], step, size: [x, y, z], data }: the moves as base64 of signed
//     16-bit numbers, little endian, x y z of each point in tenths of a millimetre, x running
//     first, then y, then z.
//     lengths make bones of the file longer or shorter by a share of their length, 0.5 at most and
//     no more than the server allows (Player.setShapeLimits).
//     What lies along one stretches with it, what hangs from its end goes along. Longer legs lift
//     nobody by themselves: the bone to the hips needs its share too. Only a layer for the whole
//     body changes them.
//     swings tell how joints the game itself lets swing (a woman's breasts) do so once the part
//     shows all the way, between that and the game's own way as far as it shows: the `angle` they
//     go at most, in degrees, how firmly they are pulled back (`stiffness`), how soon they come to
//     rest (`damping`) and how heavily they hang (`gravity`), in the game's own units (30 degrees,
//     30 of damping and 100 of the others at most). What is left out stays as the game has it. Only
//     a layer for the whole body changes them. A file whose parts have nothing but swings needs no
//     middle and no joints.
//   What a part or a file has beside these is left alone, so files can hold more later.
//   Beyond its ends a list or a grid goes on as at its end.
//
// Plain data, no game calls: any thread.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../../animation/swing.hpp"
#include "../refit/skin_file.hpp"
#include "../vectors.hpp"

namespace kcds::runtime::appearance::shape {

// Values at even steps.
struct Line {
  float from = 0.0f;
  float step = 1.0f;
  std::vector<float> values;
};

struct Grid {
  Vector3 from{};
  float step = 1.0f;
  std::array<std::size_t, 3> size{};
  // Tenths of a millimetre, x y z of each point.
  std::vector<std::int16_t> data;
};

struct FileLimb {
  Vector3 from{};
  Vector3 to{};
  bool leg = false;
};

struct FileBone {
  std::string joint;
  std::string parent;
  Vector3 from{};
  Vector3 to{};
};

struct FilePart {
  std::string name;
  std::optional<Line> growth;
  std::optional<Grid> moves;
  std::optional<Grid> hanging;
  // One for each of the file's limbs; empty for one that stays.
  std::vector<std::vector<float>> limbs;
  std::vector<std::optional<Grid>> limb_moves;
  // One for each of the file's bones.
  std::vector<float> lengths;
  std::vector<std::pair<std::string, animation::Swing>> swings;
  // Whether it moves vertices or joints apart, not only how joints swing.
  bool reshapes = false;
};

// What a skin is on the body: it tells how it goes with the shape.
enum class Wear { Body, Trousers, Hanging };

struct ShapeFile {
  // The trunk's middle line: height and depth at the hips and at the neck.
  std::array<float, 4> middle{};
  std::vector<FileLimb> limbs;
  std::vector<FileBone> bones;
  // The number of its limb for each joint, kTrunk for the trunk's.
  static constexpr int kTrunk = -1;
  std::unordered_map<std::string, int> joints;
  std::unordered_set<std::string> trousers;
  float spare_share = 0.0f;
  float spare_most = 0.0f;
  std::vector<FilePart> parts;
  // x y z of each vertex, by the name of the skin's file.
  std::unordered_map<std::string, std::vector<float>> fitted;
};

// Joints whose swing one part changes.
inline constexpr std::size_t kMostSwings = 8;
// Degrees.
inline constexpr float kMostSwingAngle = 30.0f;
inline constexpr float kMostSwingForce = 100.0f;
// More would make the game's own steps overshoot where frames are long.
inline constexpr float kMostSwingDamping = 30.0f;
inline constexpr std::size_t kMostFileBytes = 8 * 1024 * 1024;

// False for a file that is not one, with the reason in `error`.
bool parse_shape_file(const std::vector<std::uint8_t>& bytes, ShapeFile& file, std::string& error);

// The level way to a place from the trunk's middle line (ShapeFile::middle).
Vector3 off_trunk(const std::array<float, 4>& middle, const Vector3& place);

// The moves of every vertex of a skin for each part of the file, in the file's order. The parts'
// lengths take part where the layer is for the `whole_body`.
std::vector<std::vector<Vector3>> moves_of(const ShapeFile& file, const refit::SkinFile& skin,
                                           Wear wear, bool whole_body = true);

// How far a rigid mount goes at its resting place, out with a body that grows and in with one that
// gets slimmer, so that it stays clear of the body and of its clothes.
Vector3 weapon_move(const ShapeFile& file, const FilePart& part, const Vector3& place);

// How far each vertex of a skin lies from the folds between the trunk and the limbs, such as the
// armpit: 1 for one that belongs to the trunk or to a limb alone, 0 for one between them.
std::vector<float> apart_from_folds(const ShapeFile& file, const refit::SkinFile& skin);

}  // namespace kcds::runtime::appearance::shape
