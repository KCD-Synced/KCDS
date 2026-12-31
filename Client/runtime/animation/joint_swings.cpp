#include "joint_swings.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <unordered_map>

#include "../appearance/skin_binding.hpp"
#include "../core/log.hpp"

namespace kcds::runtime::animation::joint_swings {
namespace {

namespace binding = appearance::skin_binding;

// IAttachment: its type (0 for one on a joint) and its simulation (null for one that does not
// swing).
constexpr std::size_t kGetType = 5;
constexpr std::size_t kSimulation = 32;
constexpr std::uint32_t kJointAttachment = 0;
// The simulation's values. The cosines of the angle and of its half stand beside it.
constexpr std::size_t kMaxAngle = 0x20;
constexpr std::size_t kGravity = 0x3C;
constexpr std::size_t kDamping = 0x40;
constexpr std::size_t kStiffness = 0x44;
constexpr std::size_t kClampType = 0x74;
constexpr std::size_t kAngleCosine = 0x84;
constexpr std::size_t kHalfAngleCosine = 0x88;
constexpr float kSmallestAngle = 0.01f;
constexpr float kRadians = 0.01745329238f;
// A pendulum in a cone, a half cone or a plane.
constexpr std::int32_t kFirstPendulum = 1;
constexpr std::int32_t kLastPendulum = 3;
// No value of a pendulum is larger; one that is was not read from a pendulum.
constexpr float kMostValue = 10000.0f;
constexpr float kSameCosine = 0.001f;

struct Pendulum {
  std::uint8_t* values = nullptr;
};

// How a joint swung before, and how it was made to.
struct Changed {
  const void* simulation = nullptr;
  PendulumValues own;
  PendulumValues given;
};

std::unordered_map<void*, std::map<std::string, Changed>> bodies;
bool told = false;

template <typename Fn>
Fn slot_of(void* object, std::size_t index) {
  return reinterpret_cast<Fn>((*static_cast<void***>(object))[index]);
}

float& value(const Pendulum& pendulum, std::size_t offset) {
  return *reinterpret_cast<float*>(pendulum.values + offset);
}

PendulumValues values_of(const Pendulum& pendulum) {
  return {value(pendulum, kMaxAngle), value(pendulum, kStiffness), value(pendulum, kDamping),
          value(pendulum, kGravity)};
}

float radians_of(float angle) {
  return std::max(angle, kSmallestAngle) * kRadians;
}

// Whether what was read is a pendulum's: its numbers, and the cosine that goes with its angle.
bool is_sound(const Pendulum& pendulum) {
  const PendulumValues values = values_of(pendulum);
  for (const float one : {values.angle, values.stiffness, values.damping, values.gravity}) {
    // Also false for what is no number.
    if (!(one >= -kMostValue && one <= kMostValue)) {
      return false;
    }
  }
  return std::fabs(value(pendulum, kAngleCosine) - std::cos(radians_of(values.angle))) <
         kSameCosine;
}

Pendulum pendulum_of(void* manager, const std::string& joint) {
  void* attachment = binding::named_attachment(manager, joint.c_str());
  using GetType = std::uint32_t(__fastcall*)(void* attachment);
  if (!attachment || slot_of<GetType>(attachment, kGetType)(attachment) != kJointAttachment) {
    return {};
  }
  using Simulation = void*(__fastcall*)(void* attachment);
  const Pendulum pendulum{
      static_cast<std::uint8_t*>(slot_of<Simulation>(attachment, kSimulation)(attachment))};
  if (!pendulum.values) {
    return {};
  }
  const auto type = *reinterpret_cast<const std::int32_t*>(pendulum.values + kClampType);
  if (type < kFirstPendulum || type > kLastPendulum || !is_sound(pendulum)) {
    if (!told) {
      told = true;
      game_client::log("SWING %s does not swing as this version of the client knows it",
                       joint.c_str());
    }
    return {};
  }
  return pendulum;
}

// The cosines are written here and not by the attachment's own update after a change (IAttachment
// slot 33): that one also makes the list of what the joint may hit anew, and an animation job can
// be reading it. A job that sees only some of these numbers changed swings the joint a little
// otherwise for a frame.
void give(const Pendulum& pendulum, const PendulumValues& values) {
  value(pendulum, kMaxAngle) = values.angle;
  value(pendulum, kStiffness) = values.stiffness;
  value(pendulum, kDamping) = values.damping;
  value(pendulum, kGravity) = values.gravity;
  value(pendulum, kAngleCosine) = std::cos(radians_of(values.angle));
  value(pendulum, kHalfAngleCosine) = std::cos(radians_of(values.angle) * 0.5f);
}

}  // namespace

void keep(void* entity, const Swings& swings) {
  const auto known = bodies.find(entity);
  if (swings.empty() && known == bodies.end()) {
    return;
  }
  void* manager = binding::attachment_manager(entity);
  if (!manager) {
    return;
  }
  std::map<std::string, std::vector<SwingShare>> wishes;
  if (known != bodies.end()) {
    for (const auto& [joint, changed] : known->second) {
      wishes[joint];
    }
  }
  for (const auto& [joint, wish] : swings) {
    wishes[joint].push_back(wish);
  }
  std::map<std::string, Changed> kept;
  for (const auto& [joint, wanted] : wishes) {
    const Pendulum pendulum = pendulum_of(manager, joint);
    const Changed* before = nullptr;
    if (known != bodies.end()) {
      const auto found = known->second.find(joint);
      before = found == known->second.end() ? nullptr : &found->second;
    }
    if (!pendulum.values) {
      // It may only be away for now and come back as it was made to swing.
      if (before) {
        kept.emplace(joint, *before);
      }
      continue;
    }
    const PendulumValues now = values_of(pendulum);
    // The body can have been given another character, whose joints swing as the game has it.
    const bool same = before && before->simulation == pendulum.values && before->given == now;
    Changed changed = same ? *before : Changed{pendulum.values, now, now};
    const PendulumValues next = swung(changed.own, wanted);
    if (!(next == now)) {
      give(pendulum, next);
      changed.given = next;
    }
    if (!wanted.empty()) {
      kept.emplace(joint, changed);
    }
  }
  if (kept.empty()) {
    bodies.erase(entity);
  } else {
    bodies[entity] = std::move(kept);
  }
}

bool changed(void* entity) {
  return bodies.count(entity) != 0;
}

void forget(void* entity) {
  bodies.erase(entity);
}

void reset() {
  bodies.clear();
}

}  // namespace kcds::runtime::animation::joint_swings
