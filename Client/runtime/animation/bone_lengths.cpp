#include "bone_lengths.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <new>
#include <unordered_map>

#include "../appearance/shape/weapon_fit.hpp"
#include "../core/natives.hpp"
#include "bone_stretch.hpp"
#include "upper_body.hpp"

namespace kcds::runtime::animation::bone_lengths {
namespace {

using game_client::slot;
namespace shape = appearance::shape;

// The same slots and places as hand_targets.cpp uses.
constexpr std::size_t kGetCharacterSlot = 101;
constexpr std::size_t kDefaultSkeletonSlot = 11;
constexpr std::size_t kJointIdByNameSlot = 7;
constexpr std::size_t kDefaultAbsoluteSlot = 8;
constexpr std::size_t kPushStageModifierSlot = 37;
constexpr int kDrawnPoseStage = 2;
constexpr char kModifierName[] = "KCDS bone lengths";
// Each arm's forearm, hand and the root of its middle finger, which stays in the palm. The hand's
// slot is elsewhere while no clip holds an item in it.
constexpr const char* kArms[2][3] = {{"RightForeArm", "RightHand", "RightHandMiddle1"},
                                     {"LeftForeArm", "LeftHand", "LeftHandMiddle1"}};
constexpr std::size_t kSkeletonJoints = 8;
constexpr std::size_t kJointSize = 48;
constexpr std::size_t kJointParent = 22;
constexpr int kMaxJoints = 1024;
constexpr std::size_t kParamsCharacter = 0;
constexpr std::size_t kParamsPose = 8;
constexpr std::size_t kPoseBuffer = 32;
constexpr std::size_t kPoseAbsoluteOffset = 8;

template <class T>
T read(const void* base, std::size_t offset) {
  return *reinterpret_cast<const T*>(static_cast<const char*>(base) + offset);
}

// The game's IAnimationPoseModifier, as its feet lock lays it out (see upper_body.cpp). One per
// character.
class LengthModifier {
 public:
  virtual void* query_interface(const void* /*interface_id*/) const {
    return const_cast<LengthModifier*>(this);
  }
  virtual void* query_composite(const char* /*name*/) const {
    return nullptr;
  }
  virtual void* factory() const {
    return nullptr;
  }
  virtual ~LengthModifier() = default;
  virtual bool prepare(const void* /*params*/) {
    return true;
  }
  virtual bool execute(const void* params) {
    if (!params) {
      return false;
    }
    void* character = read<void*>(params, kParamsCharacter);
    void* pose_object = read<void*>(params, kParamsPose);
    using Getter = void*(__fastcall*)(void* object);
    void* skeleton = character ? slot<Getter>(character, kDefaultSkeletonSlot)(character) : nullptr;
    if (!skeleton || !pose_object || !learn(skeleton)) {
      return false;
    }
    const auto raw_buffer = read<std::uintptr_t>(pose_object, kPoseBuffer);
    if (!raw_buffer) {
      return false;
    }
    const auto buffer = (raw_buffer + 3) & ~std::uintptr_t(3);
    const auto offset = read<std::uintptr_t>(pose_object, kPoseAbsoluteOffset);
    hand_ik::Pose pose;
    pose.relative = reinterpret_cast<hand_ik::QuatT*>(buffer);
    pose.absolute = reinterpret_cast<hand_ik::QuatT*>(offset + buffer);
    pose.parents = parents_.data();
    pose.count = int(parents_.size());
    update(skeleton, pose);
    if (!stretches_.empty()) {
      bone_stretch::apply(pose, stretches_);
    }
    for (const auto& mount : mounts_) {
      const auto by = mount.apply(pose);
      for (const auto& arm : arms_) {
        shape::bring_hand(pose, arm, mount, by);
      }
    }
    return !stretches_.empty() || !mounts_.empty();
  }
  virtual void synchronize() {
  }
  virtual void memory_usage(void* /*sizer*/) const {
  }

  void set(const std::shared_ptr<const Changes>& changes) {
    std::lock_guard<std::mutex> lock(mutex_);
    changes_ = changes;
  }

 private:
  void update(void* skeleton, const hand_ik::Pose& pose) {
    std::shared_ptr<const Changes> next;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (changes_ == applied_) {
        return;
      }
      next = changes_;
    }
    stretches_.clear();
    for (const auto& [name, share] : next->lengths) {
      const int joint = joint_id(skeleton, name);
      if (joint >= 0) {
        stretches_.push_back({joint, share});
      }
    }
    if (!next->weapons) {
      mounts_.clear();
      arms_.clear();
    } else if (!applied_ || next->weapons != applied_->weapons) {
      using DefaultJoint = const hand_ik::QuatT*(__fastcall*)(void*, std::int16_t);
      const auto rest = slot<DefaultJoint>(skeleton, kDefaultAbsoluteSlot);
      mounts_ = shape::weapon_mounts(
          pose, *next->weapons, [&](const char* name) { return joint_id(skeleton, name); },
          [&](int joint) { return rest(skeleton, std::int16_t(joint)); });
      learn_arms(skeleton);
    }
    for (auto& mount : mounts_) {
      mount.blend(next->weights);
    }
    applied_ = std::move(next);
  }

  void learn_arms(void* skeleton) {
    arms_.clear();
    for (const auto& [fore, hand, grip] : kArms) {
      hand_ik::Chain arm;
      if (hand_ik::find_chain(parents_.data(), int(parents_.size()), joint_id(skeleton, fore),
                              joint_id(skeleton, hand), joint_id(skeleton, grip), arm)) {
        arms_.push_back(std::move(arm));
      }
    }
  }

  bool matches_skeleton(void* skeleton) const {
    if (skeleton != skeleton_ || parents_.empty()) {
      return false;
    }
    const auto joints = read<const char*>(skeleton, kSkeletonJoints);
    if (!joints) {
      return false;
    }
    const int count = *reinterpret_cast<const int*>(joints - sizeof(int));
    if (count <= 0 || count > kMaxJoints || count != int(parents_.size())) {
      return false;
    }
    for (int joint = 0; joint < count; ++joint) {
      if (read<std::uint16_t>(joints, std::size_t(joint) * kJointSize + kJointParent) !=
          parents_[joint]) {
        return false;
      }
    }
    return true;
  }

  // The joints' parents, once per skeleton. False for one whose joints are not in order.
  bool learn(void* skeleton) {
    if (matches_skeleton(skeleton)) {
      return true;
    }
    skeleton_ = skeleton;
    parents_.clear();
    joint_ids_.clear();
    applied_.reset();
    const auto joints = read<const char*>(skeleton, kSkeletonJoints);
    if (!joints) {
      return false;
    }
    const int count = *reinterpret_cast<const int*>(joints - sizeof(int));
    if (count <= 0 || count > kMaxJoints) {
      return false;
    }
    std::vector<std::uint16_t> parents;
    parents.reserve(std::size_t(count));
    for (int joint = 0; joint < count; ++joint) {
      const auto parent =
          read<std::uint16_t>(joints, std::size_t(joint) * kJointSize + kJointParent);
      if (parent != hand_ik::kNoParent && parent >= joint) {
        return false;
      }
      parents.push_back(parent);
    }
    parents_ = std::move(parents);
    return true;
  }

  int joint_id(void* skeleton, const std::string& name) {
    const auto [found, first] = joint_ids_.try_emplace(name, -1);
    if (first) {
      using JointId = std::int16_t(__fastcall*)(void* skeleton, const char* name);
      const int id = slot<JointId>(skeleton, kJointIdByNameSlot)(skeleton, name.c_str());
      found->second = id >= 0 && id < int(parents_.size()) ? id : -1;
    }
    return found->second;
  }

  std::mutex mutex_;
  std::shared_ptr<const Changes> changes_;
  // Only the animation job touches the learned joints and the moves on their axes.
  std::shared_ptr<const Changes> applied_;
  std::vector<bone_stretch::Stretch> stretches_;
  std::vector<shape::WeaponMount> mounts_;
  std::vector<hand_ik::Chain> arms_;
  const void* skeleton_ = nullptr;
  std::vector<std::uint16_t> parents_;
  std::unordered_map<std::string, int> joint_ids_;
};

struct Body {
  void* character = nullptr;
  std::shared_ptr<LengthModifier> modifier;
  std::shared_ptr<const Changes> changes;
};

// By entity (engine thread).
std::unordered_map<void*, Body> bodies;
// By character: the modifiers the passes push (the animation jobs read it).
std::mutex pushed_mutex;
std::unordered_map<void*, std::shared_ptr<LengthModifier>> pushed;

void on_pass(void* character, void* animation) {
  std::shared_ptr<LengthModifier> modifier;
  {
    std::lock_guard<std::mutex> lock(pushed_mutex);
    const auto found = pushed.find(character);
    if (found == pushed.end()) {
      return;
    }
    modifier = found->second;
  }
  using Push = bool(__fastcall*)(void* animation, int stage, void* modifier, const char* name);
  using Shared = std::shared_ptr<LengthModifier>;
  // The push takes the std::shared_ptr by value: the copy is the callee's to let go.
  alignas(Shared) unsigned char storage[sizeof(Shared)];
  auto* copy = new (storage) Shared(std::move(modifier));
  slot<Push>(animation, kPushStageModifierSlot)(animation, kDrawnPoseStage, copy, kModifierName);
}

}  // namespace

void install() {
  upper_body::add_pass_listener(&on_pass);
}

void keep(void* entity, const std::shared_ptr<const Changes>& changes) {
  using GetCharacter = void*(__fastcall*)(void* entity, int slot);
  void* character = entity ? slot<GetCharacter>(entity, kGetCharacterSlot)(entity, 0) : nullptr;
  Body& body = bodies[entity];
  if (body.modifier && character == body.character) {
    if (body.changes != changes) {
      body.modifier->set(changes);
      body.changes = changes;
    }
    return;
  }
  // A job can still be at work on the character before with the old one.
  body.modifier = std::make_shared<LengthModifier>();
  body.modifier->set(changes);
  body.changes = changes;
  std::lock_guard<std::mutex> lock(pushed_mutex);
  pushed.erase(body.character);
  body.character = character;
  if (character) {
    pushed[character] = body.modifier;
  }
}

void forget(void* entity) {
  const auto found = bodies.find(entity);
  if (found == bodies.end()) {
    return;
  }
  std::lock_guard<std::mutex> lock(pushed_mutex);
  pushed.erase(found->second.character);
  bodies.erase(found);
}

void reset() {
  bodies.clear();
  std::lock_guard<std::mutex> lock(pushed_mutex);
  pushed.clear();
}

}  // namespace kcds::runtime::animation::bone_lengths
