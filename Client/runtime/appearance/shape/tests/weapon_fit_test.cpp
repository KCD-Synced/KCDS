#include "../weapon_fit.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "kcd2s/testkit.hpp"

using namespace kcds::runtime::appearance;
namespace ik = kcds::runtime::animation::hand_ik;

namespace {

shape::Layer growth(const char* path, float by, float spare = 0.0f) {
  auto file = std::make_shared<shape::ShapeFile>();
  file->middle = {0.8f, 0, 1.5f, 0};
  file->spare_share = spare;
  file->spare_most = 0.005f;
  auto& part = file->parts.emplace_back();
  part.name = "fullness";
  part.reshapes = true;
  part.growth = shape::Line{1, 1, {by}};
  return {path, file, {}};
}

Vector3 position(const ik::QuatT& joint) {
  return {joint.t[0], joint.t[1], joint.t[2]};
}

bool near(const Vector3& a, const Vector3& b) {
  return length_of(minus(a, b)) < 1e-5f;
}

// The spine points a quarter turn around at rest and half a turn in the pose.
struct Body {
  const float quarter = std::sqrt(0.5f);
  ik::QuatT spine{{0, 0, quarter, quarter}, {0, 0, 1}};
  std::vector<std::string> names{"Spine",
                                 "LeftWeaponSecondaryBelt",
                                 "LeftWeaponSheath",
                                 "LeftWeaponSlot",
                                 "LeftWeaponEnd",
                                 "LeftHandSlot",
                                 "RightHandSlot",
                                 "BackSlot_bow",
                                 "BackSlot_crossbow",
                                 "BackSlot_shield",
                                 "BackSlot_quiver"};
  std::vector<std::uint16_t> parents{ik::kNoParent, 0, 1, 2, 2, 0, 0, 0, 0, 0, 0};
  std::vector<ik::QuatT> relative{{{0, 0, 1, 0}, {0, 0, 1}},
                                  {{0, 0, 0, 1}, {0, 0.15f, 0}},
                                  {{0, quarter, 0, quarter}, {0, 0.05f, 0}},
                                  {{0, 0, 0, 1}, {-0.03f, 0, 0}},
                                  {{0, 0, 0, 1}, {0.7f, 0, 0}},
                                  {{0, 0, 0, 1}, {0.1f, 0.25f, 0}},
                                  {{0, 0, 0, 1}, {0.1f, -0.25f, 0}},
                                  {{0, 0, 0, 1}, {-0.15f, 0, 0.4f}},
                                  {{0, 0, 0, 1}, {-0.16f, 0, 0.3f}},
                                  {{0, 0, 0, 1}, {-0.17f, 0, 0.2f}},
                                  {{0, 0, 0, 1}, {0, -0.2f, 0.1f}}};
  std::vector<ik::QuatT> absolute = relative;

  explicit Body(bool woman) {
    if (woman) {
      parents[2] = 0;
      relative[2].t[1] = 0.20f;
    }
    for (std::size_t joint = 1; joint < parents.size(); ++joint) {
      absolute[joint] = ik::compose(absolute[parents[joint]], relative[joint]);
    }
  }

  void add(const char* name, std::uint16_t parent, const ik::QuatT& place) {
    names.push_back(name);
    parents.push_back(parent);
    relative.push_back(place);
    absolute.push_back(ik::compose(absolute[parent], place));
  }

  ik::Pose pose() {
    return {relative.data(), absolute.data(), parents.data(), int(parents.size())};
  }

  std::vector<shape::WeaponMount> mounts(const shape::WeaponParts& parts) {
    return shape::weapon_mounts(
        pose(), parts,
        [&](const char* name) {
          const auto found = std::find(names.begin(), names.end(), name);
          return found == names.end() ? -1 : int(found - names.begin());
        },
        [&](int joint) { return joint == 0 ? &spine : nullptr; });
  }
};

}  // namespace

KCD2S_TEST(weapon_fit, the_sword_and_sheath_move_once_on_either_skeleton) {
  const auto parts = shape::weapon_parts({growth("body", 0.3f, 0.1f)});
  for (bool woman : {false, true}) {
    Body body(woman);
    auto pose = body.pose();
    const auto before = body.absolute;
    const auto relative = body.relative;
    for (auto& mount : body.mounts(parts)) {
      mount.blend({1.0f});
      mount.apply(pose);
    }
    // A 20 cm radius grows by 6 cm, with 5 mm more for the clothes.
    const auto by = [&](int joint) {
      return minus(position(body.absolute[joint]), position(before[joint]));
    };
    for (int joint : {2, 3, 4}) {
      KCD2S_CHECK(near(by(joint), {0, -0.065f, 0}));
    }
    KCD2S_CHECK(near(by(1), {0, woman ? -0.0495f : -0.065f, 0}));
    const auto axis = [](const auto& joints) {
      return minus(position(joints[4]), position(joints[2]));
    };
    const auto gap = [](const auto& joints) {
      return length_of(minus(position(joints[3]), position(joints[2])));
    };
    KCD2S_CHECK(near(axis(body.absolute), axis(before)));
    KCD2S_CHECK(std::fabs(gap(body.absolute) - gap(before)) < 1e-6f);
    for (int joint : {0, 5, 6}) {
      KCD2S_CHECK(by(joint) == Vector3{});
    }
    for (int joint = 1; joint < pose.count; ++joint) {
      const auto placed = ik::compose(body.absolute[pose.parents[joint]], body.relative[joint]);
      KCD2S_CHECK(near(position(placed), position(body.absolute[joint])));
      KCD2S_CHECK(std::equal(before[joint].q, before[joint].q + 4, body.absolute[joint].q));
      for (int part = 0; part < 4; ++part) {
        KCD2S_CHECK(std::fabs(relative[joint].q[part] - body.relative[joint].q[part]) < 1e-6f);
      }
    }
    KCD2S_CHECK(near(by(7), {0.0495f, 0, 0}));
    KCD2S_CHECK(near(by(8), {0.0528f, 0, 0}));
    KCD2S_CHECK(near(by(9), {0.056f, 0, 0}));
    KCD2S_CHECK(near(by(10), {0, 0.065f, 0}));
  }
}

KCD2S_TEST(weapon_fit, an_axe_and_a_dagger_move_out_with_the_belt_they_hang_on) {
  const auto parts = shape::weapon_parts({growth("body", 0.3f, 0.1f)});
  Body body(true);
  const int root = int(body.names.size());
  body.add("RightWeaponRoot", 0, {{0, 0, 0, 1}, {0.1f, -0.15f, 0}});
  body.add("RightWeaponSlot", std::uint16_t(root), {{0, 0, 0, 1}, {0, -0.05f, -0.4f}});
  body.add("DaggerSlot", 0, {{0, 0, 0, 1}, {0.1f, 0.1f, 0}});
  auto pose = body.pose();
  const auto before = body.absolute;
  const auto relative = body.relative;
  for (auto& mount : body.mounts(parts)) {
    mount.blend({1.0f});
    mount.apply(pose);
  }
  const auto move = [&](int joint) {
    return minus(position(body.absolute[joint]), position(before[joint]));
  };
  KCD2S_CHECK(length_of(move(root)) > 0.01f);
  KCD2S_CHECK(length_of(move(root + 2)) > 0.01f);
  // The axe hangs from its belt as before, so it takes the same step once.
  KCD2S_CHECK(near(move(root), move(root + 1)));
  KCD2S_CHECK(near(position(body.relative[root + 1]), position(relative[root + 1])));
}

KCD2S_TEST(weapon_fit, a_bent_trunk_does_not_change_how_far_a_womans_scabbard_goes) {
  // Her scabbard hangs on the spine in her skeleton, and is placed on the joint above it.
  const auto parts = shape::weapon_parts({growth("body", 0.3f, 0.1f)});
  const ik::QuatT upper_rest{{0, 0, 0, 1}, {0, 0, 1.1f}};
  const ik::QuatT on_upper{{0, 0, 0, 1}, {0.1f, 0.2f, -0.1f}};
  const auto way = [&](const ik::QuatT& upper) {
    Body body(true);
    const int joint = int(body.names.size());
    body.add("Spine1", 0, {});
    body.absolute[joint] = upper;
    body.absolute[2] = ik::compose(upper, on_upper);
    const auto mounts = shape::weapon_mounts(
        body.pose(), parts,
        [&](const char* name) {
          const auto found = std::find(body.names.begin(), body.names.end(), name);
          return found == body.names.end() ? -1 : int(found - body.names.begin());
        },
        [&](int at) { return at == joint ? &upper_rest
                             : at == 0   ? &body.spine
                                         : nullptr; });
    const auto scabbard =
        std::find_if(mounts.begin(), mounts.end(),
                     [](const shape::WeaponMount& mount) { return mount.pivot == 2; });
    return scabbard == mounts.end() ? Vector3{} : scabbard->ways[0].by;
  };
  const Vector3 upright = way(upper_rest);
  KCD2S_CHECK(length_of(upright) > 0.01f);
  const float half = 0.4f;
  KCD2S_CHECK(near(way({{std::sin(half), 0, 0, std::cos(half)}, {0, 0.2f, 0.7f}}), upright));
}

KCD2S_TEST(weapon_fit, a_scabbard_swung_by_a_crouch_goes_as_far_as_when_he_stands) {
  const auto parts = shape::weapon_parts({growth("body", 0.3f, 0.1f)});
  const Body standing(false);
  const auto way = [&](float angle) {
    Body body(false);
    body.relative[1].t[0] += angle * 0.05f;
    const ik::QuatT swing{{std::sin(angle / 2), 0, 0, std::cos(angle / 2)}, {}};
    body.relative[2] = ik::compose(body.relative[2], swing);
    for (std::size_t joint = 1; joint < body.parents.size(); ++joint) {
      body.absolute[joint] = ik::compose(body.absolute[body.parents[joint]], body.relative[joint]);
    }
    const auto mounts = shape::weapon_mounts(
        body.pose(), parts,
        [&](const char* name) {
          const auto found = std::find(body.names.begin(), body.names.end(), name);
          return found == body.names.end() ? -1 : int(found - body.names.begin());
        },
        [&](int joint) { return &standing.absolute[joint]; });
    const auto scabbard =
        std::find_if(mounts.begin(), mounts.end(),
                     [](const shape::WeaponMount& mount) { return mount.pivot == 2; });
    return scabbard == mounts.end() ? shape::WeaponWay{} : scabbard->ways[0];
  };
  const auto upright = way(0.0f);
  const auto crouched = way(0.35f);
  KCD2S_CHECK(length_of(upright.by) > 0.01f);
  KCD2S_CHECK(near(upright.by, crouched.by));
  KCD2S_CHECK(near(upright.turn, crouched.turn));
}

KCD2S_TEST(weapon_fit, a_separate_tip_and_slot_still_follow_the_sheath) {
  Body body(false);
  // The slot and tip are on a different branch with its own turn.
  body.names.emplace_back("Hips");
  body.parents.push_back(0);
  body.relative.push_back({{0, 0, body.quarter, body.quarter}, {0, 0, -0.1f}});
  body.absolute.push_back(ik::compose(body.absolute[0], body.relative.back()));
  for (int joint : {3, 4}) {
    body.parents[joint] = 11;
    body.relative[joint] = ik::relative_to(body.absolute.back(), body.absolute[joint]);
  }
  auto pose = body.pose();
  const auto before = body.absolute;
  for (auto& mount : body.mounts(shape::weapon_parts({growth("body", 0.3f)}))) {
    mount.blend({1.0f});
    mount.apply(pose);
  }
  for (int joint : {2, 3, 4}) {
    const auto placed = ik::compose(body.absolute[pose.parents[joint]], body.relative[joint]);
    KCD2S_CHECK(near(position(placed), position(body.absolute[joint])));
    KCD2S_CHECK(near(minus(position(placed), position(before[joint])), {0, -0.06f, 0}));
  }
}

KCD2S_TEST(weapon_fit, weights_blend_once_per_whole_body_shape_including_those_leaving) {
  auto first = growth("body", 0.3f, 0.1f);
  auto second = growth("hips", 0.1f);
  second.leaves = true;
  auto only_cloth = growth("coat", 0.8f);
  only_cloth.models = {"coat.skin"};
  const auto parts = shape::weapon_parts({first, second, first, only_cloth});
  KCD2S_CHECK(parts.size() == 2);
  Body body(false);
  auto mounts = body.mounts(parts);
  for (float weight : {0.0f, 0.3f, 1.0f, 0.0f}) {
    Body next(false);
    auto pose = next.pose();
    const float hips = weight == 1.0f ? 1.0f : 0.0f;
    for (auto& mount : mounts) {
      mount.blend({weight, hips});
      mount.apply(pose);
    }
    const Vector3 by = minus(position(next.absolute[3]), position(body.absolute[3]));
    KCD2S_CHECK(near(by, {0, -0.065f * weight - 0.02f * hips, 0}));
  }
}

KCD2S_TEST(weapon_fit, a_move_is_sampled_at_rest_and_turns_with_the_parent) {
  auto file = std::make_shared<shape::ShapeFile>();
  file->middle = {0.8f, 0, 1.5f, 0};
  // All goes to the left: out on one side and in on the other. The spine is already turned when the
  // mount is learned.
  file->parts.emplace_back().moves = shape::Grid{{}, 1, {1, 1, 1}, {-300, 0, 0}};
  Body body(true);
  const auto parts = shape::weapon_parts({{"body", file, {}}});
  auto mounts = body.mounts(parts);
  Body turned(true);
  turned.absolute[0] = turned.relative[0] = turned.spine;
  auto pose = turned.pose();
  for (int joint = 1; joint < pose.count; ++joint) {
    pose.absolute[joint] = ik::compose(pose.absolute[pose.parents[joint]], pose.relative[joint]);
  }
  const auto before = turned.absolute;
  for (auto& mount : mounts) {
    mount.blend({0.5f});
    mount.apply(pose);
  }
  KCD2S_CHECK(near(minus(position(turned.absolute[3]), position(before[3])), {-0.015f, 0, 0}));
  KCD2S_CHECK(near(minus(position(turned.absolute[10]), position(before[10])), {-0.01125f, 0, 0}));
}

KCD2S_TEST(weapon_fit, the_farther_of_body_and_hanging_cloth_sets_the_outward_move) {
  shape::ShapeFile file;
  file.middle = {0.8f, 0, 1.5f, 0};
  shape::FilePart part;
  part.moves = shape::Grid{{}, 1, {1, 1, 1}, {500, -200, 300}};
  part.hanging = shape::Grid{{}, 1, {1, 1, 1}, {200, -400, 0}};
  KCD2S_CHECK(near(shape::weapon_move(file, part, {0, -0.15f, 1}), {0, -0.04f, 0}));
  KCD2S_CHECK(near(shape::weapon_move(file, part, {0.2f, 0, 1}), {0.05f, 0, 0}));
  // Where the body goes in, the weapon goes in less than it.
  KCD2S_CHECK(near(shape::weapon_move(file, part, {-0.2f, 0, 1}), {0.015f, 0, 0}));
}

KCD2S_TEST(weapon_fit, a_weapon_goes_out_with_the_thigh_under_the_skirt) {
  shape::ShapeFile file;
  file.middle = {0.9f, 0, 1.5f, 0};
  file.limbs = {{{-0.1f, 0, 0.9f}, {-0.1f, 0, 0.5f}, true},
                {{0.1f, 0, 0.9f}, {0.1f, 0, 0.5f}, true}};
  shape::FilePart part;
  part.growth = shape::Line{0, 1, {0.1f}};
  part.limbs = {{}, {0.0f, 0.16f}};
  part.limb_moves.resize(2);
  const auto out = [&](float x, float z) {
    return length_of(shape::weapon_move(file, part, {x, 0, z}));
  };
  // Half way down the right thigh its skirt, 10 cm outside the weapon, goes less far than the
  // trunk.
  KCD2S_CHECK(std::fabs(out(0.25f, 0.7f) - 0.025f) < 1e-5f);
  part.limbs[1] = {0.4f};
  KCD2S_CHECK(std::fabs(out(0.25f, 0.7f) - 0.1f) < 1e-5f);
  // No more than 10 cm farther than the trunk.
  part.limbs[1] = {0.8f};
  KCD2S_CHECK(std::fabs(out(0.25f, 0.7f) - 0.125f) < 1e-5f);
  // Neither above the legs nor over the one that stays.
  KCD2S_CHECK(std::fabs(out(0.25f, 1.0f) - 0.025f) < 1e-5f);
  KCD2S_CHECK(std::fabs(out(-0.25f, 0.7f) - 0.025f) < 1e-5f);
}

KCD2S_TEST(weapon_fit, a_slimmer_body_takes_its_weapons_closer_and_leans_none_into_it) {
  const auto parts = shape::weapon_parts({growth("slim", -0.2f, 0)});
  Body body(false);
  auto pose = body.pose();
  const auto before = body.absolute;
  for (auto& mount : body.mounts(parts)) {
    mount.blend({1.0f});
    mount.apply(pose);
    KCD2S_CHECK(length_of(mount.way.turn) == 0.0f);
  }
  const auto from_middle = [](const ik::QuatT& joint) {
    return std::hypot(joint.t[0], joint.t[1]);
  };
  for (const int joint : {2, 7, 8, 9, 10}) {
    KCD2S_CHECK(from_middle(body.absolute[joint]) < from_middle(before[joint]) - 0.01f);
  }
  // The sword stays in its scabbard.
  KCD2S_CHECK(near(minus(position(body.absolute[3]), position(body.absolute[2])),
                   minus(position(before[3]), position(before[2]))));
}

KCD2S_TEST(weapon_fit, a_scabbard_leans_out_with_a_skirt_and_keeps_the_sword_in_it) {
  auto file = std::make_shared<shape::ShapeFile>();
  file->middle = {0.8f, 0, 1.5f, 0};
  // The hips grow by a fifth and what is 20 cm lower by half of its distance.
  file->parts.emplace_back().growth = shape::Line{0.8f, 0.2f, {0.5f, 0.2f}};
  Body body(false);
  auto pose = body.pose();
  const auto before = body.absolute;
  const auto parts = shape::weapon_parts({{"body", file, {}}});
  for (auto& mount : body.mounts(parts)) {
    mount.blend({0.5f});
    const shape::WeaponMove move = mount.apply(pose);
    for (const int joint : mount.carried) {
      const Vector3 place = position(body.absolute[joint]);
      KCD2S_CHECK(near(move.after(position(before[joint])), place));
      KCD2S_CHECK(near(move.before(place), position(before[joint])));
    }
  }
  const auto way = [](const auto& joints, int from, int to) {
    return minus(position(joints[to]), position(joints[from]));
  };
  // The mouth goes as the hips do, the far end farther and the hilt less far.
  const Vector3 mouth = minus(position(body.absolute[2]), position(before[2]));
  const Vector3 tip = minus(position(body.absolute[4]), position(before[4]));
  const Vector3 hilt = minus(position(body.absolute[3]), position(before[3]));
  KCD2S_CHECK(near(mouth, {0, -0.02f, 0}));
  KCD2S_CHECK(tip[1] < -0.06f);
  KCD2S_CHECK(hilt[1] > -0.02f && hilt[1] < -0.01f);
  // Rigid: no length and no angle between the two changes.
  KCD2S_CHECK(std::fabs(length_of(way(body.absolute, 2, 4)) - 0.7f) < 1e-5f);
  const auto gap = ik::relative_to(body.absolute[2], body.absolute[3]);
  KCD2S_CHECK(near(position(gap), {-0.03f, 0, 0}));
  KCD2S_CHECK(std::fabs(gap.q[3]) > 0.99999f);
}

KCD2S_TEST(weapon_fit, an_axe_and_a_quiver_lean_out_with_a_skirt_but_a_bow_does_not) {
  auto file = std::make_shared<shape::ShapeFile>();
  file->middle = {0.8f, 0, 1.5f, 0};
  file->parts.emplace_back().growth = shape::Line{0.8f, 0.2f, {0.5f, 0.2f}};
  Body body(true);
  const int axe = int(body.names.size());
  body.add("RightWeaponRoot", 0, {{0, 0, 0, 1}, {0, -0.2f, 0}});
  for (const auto& mount : body.mounts(shape::weapon_parts({{"body", file, {}}}))) {
    const float lean = length_of(mount.ways[0].turn);
    if (mount.pivot == axe || mount.pivot == 10) {
      KCD2S_CHECK(lean > 0.05f);
    } else if (mount.pivot == 7) {
      KCD2S_CHECK(lean == 0.0f);
    }
  }
}

KCD2S_TEST(weapon_fit, an_axe_leans_by_the_place_where_the_skirt_comes_closest) {
  auto file = std::make_shared<shape::ShapeFile>();
  file->middle = {0.5f, 0, 1.5f, 0};
  // The skirt stays as it is as far down as a scabbard looks, and grows below that.
  file->parts.emplace_back().growth = shape::Line{0.7f, 0.1f, {0.3f, 0.1f, 0.1f}};
  Body body(true);
  const int axe = int(body.names.size());
  body.add("RightWeaponRoot", 0, {{0, 0, 0, 1}, {0, -0.2f, 0}});
  for (const auto& mount : body.mounts(shape::weapon_parts({{"body", file, {}}}))) {
    if (mount.pivot == axe) {
      // 4 cm more, 30 cm down.
      KCD2S_CHECK(std::fabs(length_of(mount.ways[0].turn) - 0.04f / 0.3f) < 1e-3f);
    }
  }
}

KCD2S_TEST(weapon_fit, a_weapon_below_the_hips_goes_as_far_as_the_room_for_a_step) {
  auto file = std::make_shared<shape::ShapeFile>();
  file->middle = {0.5f, 0, 1.5f, 0};
  // Grows by a fifth down to 90 cm and by half from 80 cm down.
  file->parts.emplace_back().growth = shape::Line{0.8f, 0.1f, {0.5f, 0.2f}};
  const auto parts = shape::weapon_parts({{"body", file, {}}});
  const auto out_at = [&](float hips_height) {
    Body body(false);
    const int hips = int(body.names.size());
    body.add("Hips", 0, {});
    const int axe = int(body.names.size());
    body.add("RightWeaponRoot", std::uint16_t(hips), {{0, 0, 0, 1}, {0, -0.2f, -0.1f}});
    const ik::QuatT at_rest{{0, 0, 0, 1}, {0, 0, hips_height}};
    body.absolute[hips] = at_rest;
    body.absolute[axe].t[0] = 0.0f;
    body.absolute[axe].t[1] = -0.2f;
    body.absolute[axe].t[2] = 0.9f;
    const auto mounts = shape::weapon_mounts(
        body.pose(), parts,
        [&](const char* name) {
          const auto found = std::find(body.names.begin(), body.names.end(), name);
          return found == body.names.end() ? -1 : int(found - body.names.begin());
        },
        [&](int joint) { return joint == hips ? &at_rest
                                : joint == 0  ? &body.spine
                                              : nullptr; });
    const auto mount =
        std::find_if(mounts.begin(), mounts.end(),
                     [&](const shape::WeaponMount& one) { return one.pivot == axe; });
    return mount == mounts.end() ? 0.0f : length_of(mount->ways[0].by);
  };
  // Above the hips no skirt makes room. Below them it widens little by little, up to what a step
  // reaches.
  KCD2S_CHECK(std::fabs(out_at(0.85f) - 0.04f) < 1e-4f);
  KCD2S_CHECK(std::fabs(out_at(0.94f) - 0.06f) < 1e-4f);
  KCD2S_CHECK(std::fabs(out_at(1.1f) - 0.10f) < 1e-3f);
}

KCD2S_TEST(weapon_fit, only_the_body_share_of_a_strap_takes_the_skin_move) {
  refit::SkinFile skin;
  skin.joints = {{"Spine", -1, {}},
                 {"LeftWeaponSheath", 0, {}},
                 {"LeftWeaponEnd", 1, {}},
                 {"Strap", 1, {}},
                 {"LeftHandSlot", 0, {}}};
  skin.influences = {{{1, 2}, {0.4f, 0.6f}},
                     {{0, 1, 2}, {0.25f, 0.5f, 0.25f}},
                     {{3}, {1}},
                     {{0}, {1}},
                     {{4}, {1}}};
  const Vector3 move{0.04f, 0.02f, 0};
  std::vector<shape::PartMoves> parts(2);
  parts[0].moves.assign(skin.influences.size(), move);
  parts[1] = parts[0];
  parts[0].whole_body = true;
  shape::leave_weapons_to_joints(skin, parts);
  const auto& moves = parts[0].moves;
  KCD2S_CHECK(moves[0] == Vector3{} && moves[2] == Vector3{});
  KCD2S_CHECK(near(moves[1], {0.01f, 0.005f, 0}));
  KCD2S_CHECK(moves[3] == move && moves[4] == move);
  for (const auto& unchanged : parts[1].moves) {
    KCD2S_CHECK(unchanged == move);
  }
}

KCD2S_TEST(weapon_fit, a_hand_at_the_hilt_goes_with_it_and_one_away_stays) {
  Body body(false);
  const Vector3 by{0, -0.06f, 0};
  const Vector3 hilt = position(body.absolute[3]);
  const auto palm_after = [&](const Vector3& palm, const Vector3& move) {
    // An arm bent at the elbow with the palm 10 cm below the wrist.
    std::vector<std::uint16_t> parents{ik::kNoParent, 0, 1, 2, ik::kNoParent};
    const float x = palm[0];
    const float y = palm[1];
    const float z = palm[2];
    std::vector<ik::QuatT> absolute{{{0, 0, 0, 1}, {x, y + 0.2f, z + 0.5f}},
                                    {{0, 0, 0, 1}, {x + 0.2f, y + 0.2f, z + 0.3f}},
                                    {{0, 0, 0, 1}, {x, y, z + 0.1f}},
                                    {{0, 0, 0, 1}, {x, y, z}},
                                    {{0, 0, 0, 1}, {hilt[0], hilt[1] + move[1], hilt[2]}}};
    std::vector<ik::QuatT> relative = absolute;
    for (int joint : {1, 2, 3}) {
      relative[joint] = ik::relative_to(absolute[parents[joint]], absolute[joint]);
    }
    ik::Pose pose{relative.data(), absolute.data(), parents.data(), int(parents.size())};
    ik::Chain arm;
    KCD2S_CHECK(ik::find_chain(pose.parents, pose.count, 1, 2, 3, arm));
    shape::WeaponMount mount{};
    mount.held_at = {4};
    shape::WeaponMove made;
    made.by = move;
    shape::bring_hand(pose, arm, mount, made);
    KCD2S_CHECK(std::fabs(absolute[2].q[3]) > 0.9999f);
    return position(absolute[3]);
  };
  const auto off = [&](float away) { return Vector3{hilt[0] + away, hilt[1], hilt[2]}; };
  KCD2S_CHECK(near(minus(palm_after(off(0.03f), by), off(0.03f)), by));
  KCD2S_CHECK(near(minus(palm_after(off(0.225f), by), off(0.225f)), {0, -0.03f, 0}));
  KCD2S_CHECK(palm_after(off(0.31f), by) == off(0.31f));
  KCD2S_CHECK(palm_after(off(0.03f), {}) == off(0.03f));
  const auto mounts = body.mounts(shape::weapon_parts({growth("body", 0.3f)}));
  const bool on_hilt = std::any_of(mounts.begin(), mounts.end(), [](const auto& mount) {
    return mount.held_at == std::vector<int>{2, 3};
  });
  KCD2S_CHECK(on_hilt);
}
