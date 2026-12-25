// The ragdoll pose as it travels between games: a tag, then the transform of every physics part
// of an articulated body relative to the body (pe_params_part: its position, then its rotation;
// trample.cpp reads and sets them).
//
//   "KSR1"  the parts in the order the sender's body holds them, one transform each. A player's
//           pose, sent with every state of a lying player.
//   "KSR2"  each part's id (the joint of the skeleton it belongs to) before its transform. A dead
//           NPC's pose, sent once. The receiver sets each part by its id, so a body whose parts
//           are held in another order, or that has a part more or less than the sender's,
//           still lays every joint where the sender's lies; a part it does not have is left
//           out. Laid out by order, every part after the first difference would take the
//           transform of another joint, and the skin stretched between joints set metres apart.
//
// Pure, no game access: tested in ragdoll_pose_test.cpp.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

namespace kcds::runtime::ragdoll_pose {

inline constexpr std::size_t kTagSize = 4;
inline constexpr char kByOrderTag[] = "KSR1";
inline constexpr char kByIdTag[] = "KSR2";
// One part's transform: its position (3 floats) and rotation (4 floats).
inline constexpr std::size_t kTransformSize = 28;
inline constexpr std::size_t kPartIdSize = 4;

enum class Form {
  Invalid,
  ByOrder,
  ById,
};

inline std::size_t entry_size(Form form) {
  if (form == Form::ById) {
    return kPartIdSize + kTransformSize;
  }
  return kTransformSize;
}

// The pose's form: Invalid unless it has a known tag and at least one whole part.
inline Form form_of(std::string_view pose) {
  if (pose.size() <= kTagSize) {
    return Form::Invalid;
  }
  Form form = Form::Invalid;
  if (pose.compare(0, kTagSize, kByOrderTag) == 0) {
    form = Form::ByOrder;
  } else if (pose.compare(0, kTagSize, kByIdTag) == 0) {
    form = Form::ById;
  } else {
    return Form::Invalid;
  }
  if ((pose.size() - kTagSize) % entry_size(form) != 0) {
    return Form::Invalid;
  }
  return form;
}

// The number of parts the pose holds, 0 for an invalid one.
inline unsigned part_count(std::string_view pose) {
  const Form form = form_of(pose);
  if (form == Form::Invalid) {
    return 0;
  }
  return unsigned((pose.size() - kTagSize) / entry_size(form));
}

// One part of a pose: set by its id (`by_id`) or by its place in the body's parts (`key` is then
// the index), and where its transform's bytes start.
struct Part {
  bool by_id = false;
  std::int32_t key = 0;
  const char* transform = nullptr;
};

// The pose's `index`th part; false past its last part or for an invalid pose.
inline bool part_at(std::string_view pose, unsigned index, Part& part) {
  const Form form = form_of(pose);
  if (form == Form::Invalid || index >= part_count(pose)) {
    return false;
  }
  const char* entry = pose.data() + kTagSize + std::size_t(index) * entry_size(form);
  part = Part{};
  if (form == Form::ById) {
    part.by_id = true;
    std::memcpy(&part.key, entry, kPartIdSize);
    part.transform = entry + kPartIdSize;
  } else {
    part.key = std::int32_t(index);
    part.transform = entry;
  }
  return true;
}

// Starts a pose of the form (its tag alone).
inline std::string begin(Form form) {
  return std::string(form == Form::ById ? kByIdTag : kByOrderTag, kTagSize);
}

// Adds a part to a pose begun with `begin`: its id (left out of a ByOrder pose) and transform.
inline void append(std::string& pose, Form form, std::int32_t id, const void* transform) {
  if (form == Form::ById) {
    pose.append(reinterpret_cast<const char*>(&id), kPartIdSize);
  }
  pose.append(static_cast<const char*>(transform), kTransformSize);
}

}  // namespace kcds::runtime::ragdoll_pose
