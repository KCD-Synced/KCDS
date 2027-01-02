#include "horse_passenger.hpp"

#include <cstddef>
#include <string>

#include "../physics/line_of_sight.hpp"
#include "../props/prop_entity.hpp"

namespace kcds::runtime::attach::horse_passenger {
namespace {

// The joint the game seats a rider on, and IDefaultSkeleton's slot of a joint's place at rest.
constexpr char kRiderJoint[] = "Rider";
constexpr int kJointAtRest = 8;
// CEntity: DetachThis and GetParent, and the flag that keeps the place in the world.
constexpr std::size_t kDetachThis = 24;
constexpr std::size_t kGetParent = 27;
constexpr std::int32_t kKeepWorldPlace = 1;
// An entity's id (CEntity).
constexpr std::size_t kEntityId = 12;
// The point (no mesh, no physics) a passenger hangs from, itself hung from the horse. A body hung
// straight from a horse counts as its rider: the game then asks the horse for the state of a ride
// that is not there, and faults on a horse nobody rides.
constexpr char kSeatClass[] = "TagPoint";
constexpr char kSeatName[] = "kcds_horse_seat_";
// Getting down: how far beside the seat, how far behind it, and how far down the ground is
// looked for (metres).
constexpr float kBeside = 1.0f;
constexpr float kBehind = 1.4f;
constexpr float kGroundSearch = 4.0f;

struct AttachParams {
  std::int32_t flags;
  const char* bone;
};
using AttachChild = bool(__fastcall*)(void* parent, void* child, const AttachParams* params);
using Detach = void(__fastcall*)(void* entity, int flags, int reason);
using GetParent = void*(__fastcall*)(void* entity);

Natives natives;

template <typename Function>
Function slot(void* entity, std::size_t index) {
  return (*reinterpret_cast<Function**>(entity))[index];
}

void* parent_of(void* entity) {
  return slot<GetParent>(entity, kGetParent)(entity);
}

std::string seat_name(void* horse) {
  const auto id =
      *reinterpret_cast<const std::uint32_t*>(static_cast<std::uint8_t*>(horse) + kEntityId);
  return kSeatName + std::to_string(id);
}

// The horse's empty entity, made when it is not there yet; null when it cannot be.
void* seat_entity(void* horse) {
  const std::string name = seat_name(horse);
  if (void* made = props::entity::find(name)) {
    return made;
  }
  float position[3];
  props::entity::world_position(horse, position);
  void* made = props::entity::spawn_class(name, kSeatClass, position);
  if (made) {
    const AttachParams params{kKeepWorldPlace, nullptr};
    reinterpret_cast<AttachChild>(natives.attach_child)(horse, made, &params);
  }
  return made;
}

}  // namespace

void install(const Natives& given) {
  natives = given;
}

bool seat_of(const kcd2s::integration::PlayerAttach& order, horse_seat::Place& seat) {
  using horse_seat::Place;
  void* horse = natives.horse_entity ? natives.horse_entity(order.target) : nullptr;
  if (!horse) {
    return false;
  }
  Place body;
  Place joint;
  Place rest;
  props::entity::world_pose(horse, body.t, body.q);
  if (!props::entity::joint_pose(horse, kRiderJoint, joint.t, joint.q) ||
      !props::entity::default_joint(horse, kRiderJoint, kJointAtRest, rest.t, rest.q)) {
    return false;
  }
  const Place in_horse =
      animation::paired_start::compose(animation::paired_start::inverse(body), joint);
  const Place offset = horse_seat::offset_place(order.right, order.forward, order.up, order.yaw);
  seat = horse_seat::seat_in_world(body, rest, in_horse, offset);
  return true;
}

void hang(void* body, const kcd2s::integration::PlayerAttach& order) {
  void* horse = natives.horse_entity ? natives.horse_entity(order.target) : nullptr;
  if (!horse || !natives.attach_child || hangs_from(body, horse)) {
    return;
  }
  let_go(body);
  void* seat = seat_entity(horse);
  if (!seat) {
    return;
  }
  const AttachParams params{kKeepWorldPlace, nullptr};
  reinterpret_cast<AttachChild>(natives.attach_child)(seat, body, &params);
}

void let_go(void* body) {
  if (parent_of(body)) {
    slot<Detach>(body, kDetachThis)(body, kKeepWorldPlace, 0);
  }
}

bool hangs_from(void* body, void* horse) {
  void* seat = parent_of(body);
  return seat && parent_of(seat) == horse;
}

void horse_gone(void* horse) {
  props::entity::remove(seat_name(horse));
}

horse_seat::Place ground_beside(const horse_seat::Place& seat) {
  using horse_seat::Place;
  const Place upright = animation::paired_start::heading_only(seat);
  const Place sides[] = {
      horse_seat::offset_place(-kBeside, 0.0f, 0.0f, 0.0f),
      horse_seat::offset_place(kBeside, 0.0f, 0.0f, 0.0f),
      horse_seat::offset_place(0.0f, -kBehind, 0.0f, 0.0f),
      horse_seat::offset_place(0.0f, 0.0f, 0.0f, 0.0f),
  };
  for (const Place& side : sides) {
    Place down = animation::paired_start::compose(upright, side);
    float distance = 0.0f;
    if (physics::first_hit(upright.t, down.t, distance)) {
      continue;
    }
    const float below[3] = {down.t[0], down.t[1], down.t[2] - kGroundSearch};
    if (physics::first_hit(down.t, below, distance)) {
      down.t[2] -= distance;
      return down;
    }
  }
  return upright;
}

void ask_to_leave(std::uint32_t horse) {
  if (natives.ask_to_leave) {
    natives.ask_to_leave(horse);
  }
}

}  // namespace kcds::runtime::attach::horse_passenger
