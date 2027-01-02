#include "player_attach.hpp"

#include <intrin.h>

#include <cmath>
#include <cstddef>
#include <cstring>
#include <unordered_map>
#include <vector>

#include "horse_passenger.hpp"

namespace kcds::runtime::attach {
namespace {

// CEntity: SetWorldTM(matrix, reason), GetWorldTM; its physics component's EnablePhysics(bool).
constexpr std::size_t kSetWorldTM = 240;
constexpr std::size_t kGetWorldTM = 256;
constexpr std::size_t kEnablePhysics = 192;
constexpr double kPi = 3.14159265358979323846;
// The actions an attached player keeps: looking around and the menus.
constexpr const char* kKeptPrefixes[] = {"rotate", "menu", "pause"};
constexpr unsigned kPressed = 1;
constexpr unsigned kReleased = 2;

using SetWorldTM = void(__fastcall*)(void* entity, const float* matrix, unsigned reason);
using GetWorldTM = const float*(__fastcall*)(void* entity);
using EnablePhysics = void(__fastcall*)(void* component, bool enable);
struct SharedPointer {
  void* object;
  void* control;
};
using PhysicsComponent = SharedPointer*(__fastcall*)(void* entity, SharedPointer* out, int create);

Natives natives;
Logger log_line = nullptr;
// The order about the local player, and those about the others.
kcd2s::integration::PlayerAttach order;
std::unordered_map<std::uint32_t, kcd2s::integration::PlayerAttach> others;
// The body whose physics this took away, while attached.
void* held_body = nullptr;
// The replicas whose physics this took away, by player, and whether they hang from a horse.
struct HeldReplica {
  void* entity = nullptr;
  bool on_horse = false;
};
std::unordered_map<std::uint32_t, HeldReplica> held_replicas;
// The local player's seat behind the saddle, as last placed there.
bool local_on_horse = false;
horse_seat::Place local_seat;

template <typename Function>
Function slot(void* object, std::size_t offset) {
  return *reinterpret_cast<Function*>(*static_cast<std::uint8_t**>(object) + offset);
}

void set_physics(void* entity, bool enable) {
  if (!natives.physics_component) {
    return;
  }
  SharedPointer component{};
  reinterpret_cast<PhysicsComponent>(natives.physics_component)(entity, &component, 1);
  if (!component.object) {
    return;
  }
  slot<EnablePhysics>(component.object, kEnablePhysics)(component.object, enable);
  // The getter hands out a reference: the control block's release, as std::shared_ptr's.
  if (component.control) {
    auto* counts =
        reinterpret_cast<volatile long*>(static_cast<std::uint8_t*>(component.control) + 8);
    if (_InterlockedDecrement(counts) == 0) {
      slot<void(__fastcall*)(void*)>(component.control, 0)(component.control);
      auto* weak =
          reinterpret_cast<volatile long*>(static_cast<std::uint8_t*>(component.control) + 12);
      if (_InterlockedDecrement(weak) == 0) {
        slot<void(__fastcall*)(void*)>(component.control, 8)(component.control);
      }
    }
  }
}

bool on_horse(const kcd2s::integration::PlayerAttach& given) {
  return given.target != 0 && (given.flags & kcd2s::integration::kAttachToHorse) != 0;
}

// Places a body as `place`, tilted as it is.
void put(void* body, const horse_seat::Place& place) {
  const float x = place.q[0];
  const float y = place.q[1];
  const float z = place.q[2];
  const float w = place.q[3];
  const float matrix[12] = {
      1 - 2 * (y * y + z * z), 2 * (x * y - z * w),     2 * (x * z + y * w),     place.t[0],
      2 * (x * y + z * w),     1 - 2 * (x * x + z * z), 2 * (y * z - x * w),     place.t[1],
      2 * (x * z - y * w),     2 * (y * z + x * w),     1 - 2 * (x * x + y * y), place.t[2]};
  slot<SetWorldTM>(body, kSetWorldTM)(body, matrix, 0);
}

// The local player gets down from behind the saddle: upright on the ground beside the horse.
void step_down(void* body) {
  if (!local_on_horse) {
    return;
  }
  local_on_horse = false;
  horse_passenger::let_go(body);
  put(body, horse_passenger::ground_beside(local_seat));
}

void release_body() {
  if (!held_body) {
    return;
  }
  step_down(held_body);
  set_physics(held_body, true);
  held_body = nullptr;
  if (log_line) {
    log_line("ATTACH body released");
  }
}

}  // namespace

void install(const Natives& given, Logger logger) {
  natives = given;
  log_line = logger;
}

void apply_order(const kcd2s::integration::PlayerAttach& given) {
  if (given.flags & kcd2s::integration::kAttachIsLocalPlayer) {
    order = given;
  } else if (given.target == 0) {
    others.erase(given.player);
  } else {
    others[given.player] = given;
  }
}

void clear() {
  order = {};
  others.clear();
  // The world is going: its entities go with it.
  held_body = nullptr;
  held_replicas.clear();
  local_on_horse = false;
}

namespace {

// The attached replicas without physics; one no longer attached gets it back.
void keep_replicas() {
  for (auto it = held_replicas.begin(); it != held_replicas.end();) {
    void* entity = natives.replica_entity(it->first);
    if (others.count(it->first) && entity == it->second.entity) {
      ++it;
      continue;
    }
    if (entity == it->second.entity && entity) {
      if (it->second.on_horse) {
        horse_passenger::let_go(entity);
      }
      set_physics(entity, true);
    }
    it = held_replicas.erase(it);
  }
  for (const auto& [player, attached] : others) {
    (void)attached;
    if (held_replicas.count(player)) {
      continue;
    }
    if (void* entity = natives.replica_entity(player)) {
      set_physics(entity, false);
      held_replicas[player] = {entity, false};
      if (log_line) {
        log_line("ATTACH replica of player %u: physics off", unsigned(player));
      }
    }
  }
}

}  // namespace

const kcd2s::integration::PlayerAttach* order_of(std::uint32_t player) {
  const auto found = others.find(player);
  if (found == others.end() || on_horse(found->second)) {
    return nullptr;
  }
  return &found->second;
}

bool is_horse_passenger(std::uint32_t player) {
  const auto found = others.find(player);
  return found != others.end() && on_horse(found->second);
}

bool passenger_seat(std::uint32_t player, horse_seat::Place& seat) {
  const auto found = others.find(player);
  return found != others.end() && on_horse(found->second) &&
         horse_passenger::seat_of(found->second, seat);
}

void keep_on_horse(std::uint32_t player, void* body) {
  const auto found = others.find(player);
  const auto held = held_replicas.find(player);
  if (found == others.end() || held == held_replicas.end() || held->second.entity != body) {
    return;
  }
  if (on_horse(found->second)) {
    horse_passenger::hang(body, found->second);
    held->second.on_horse = true;
  }
}

bool local_passenger() {
  return on_horse(order);
}

void horse_leaving(void* horse_entity) {
  if (!horse_entity) {
    return;
  }
  if (void* body = natives.local_entity ? natives.local_entity() : nullptr;
      body && local_on_horse && horse_passenger::hangs_from(body, horse_entity)) {
    horse_passenger::let_go(body);
  }
  for (const auto& [player, held] : held_replicas) {
    if (held.on_horse && natives.replica_entity(player) == held.entity &&
        horse_passenger::hangs_from(held.entity, horse_entity)) {
      horse_passenger::let_go(held.entity);
    }
  }
  horse_passenger::horse_gone(horse_entity);
}

bool local_pose(BodyPose& pose) {
  void* body = natives.local_entity ? natives.local_entity() : nullptr;
  if (!body) {
    return false;
  }
  const float* matrix = slot<GetWorldTM>(body, kGetWorldTM)(body);
  pose.x = matrix[3];
  pose.y = matrix[7];
  pose.z = matrix[11];
  pose.heading = static_cast<float>(std::atan2(double(matrix[4]), double(matrix[0])));
  return true;
}

BodyPose beside(const kcd2s::integration::PlayerAttach& given, const BodyPose& target) {
  const double c = std::cos(double(target.heading));
  const double s = std::sin(double(target.heading));
  BodyPose pose;
  pose.x = target.x + static_cast<float>(given.right * c - given.forward * s);
  pose.y = target.y + static_cast<float>(given.right * s + given.forward * c);
  pose.z = target.z + given.up;
  pose.heading = target.heading + static_cast<float>(double(given.yaw) * kPi / 180.0);
  return pose;
}

void frame(bool in_world) {
  if (!in_world || !natives.local_entity || !natives.replica_entity) {
    held_body = nullptr;
    return;
  }
  keep_replicas();
  if (order.target == 0) {
    release_body();
    return;
  }
  void* body = natives.local_entity();
  const bool behind_saddle = on_horse(order);
  void* target = behind_saddle ? nullptr : natives.replica_entity(order.target);
  horse_seat::Place seat;
  const bool known = behind_saddle ? horse_passenger::seat_of(order, seat) : target != nullptr;
  if (!body || !known) {
    return;
  }
  if (held_body != body) {
    set_physics(body, false);
    held_body = body;
    if (log_line) {
      log_line("ATTACH body attached to %s %u", behind_saddle ? "horse" : "player",
               unsigned(order.target));
    }
  }
  if (behind_saddle) {
    put(body, seat);
    horse_passenger::hang(body, order);
    local_seat = seat;
    local_on_horse = true;
    return;
  }
  // From a horse straight to a player.
  step_down(body);
  const float* from = slot<GetWorldTM>(target, kGetWorldTM)(target);
  // The target's heading: the rows of its matrix, flat on the ground.
  BodyPose seen;
  seen.x = from[3];
  seen.y = from[7];
  seen.z = from[11];
  seen.heading = static_cast<float>(std::atan2(double(from[4]), double(from[0])));
  const BodyPose place = beside(order, seen);
  // The body turns with the target whatever the look: a rider stays on the shoulders the right way.
  const float c = std::cos(place.heading);
  const float s = std::sin(place.heading);
  const float matrix[12] = {c, -s, 0, place.x, s, c, 0, place.y, 0, 0, 1, place.z};
  slot<SetWorldTM>(body, kSetWorldTM)(body, matrix, 0);
}

bool free_look_wanted() {
  return order.target != 0 && !on_horse(order) &&
         (order.flags & kcd2s::integration::kAttachFollowLook) == 0;
}

bool refuse_action(const char* action, unsigned mode) {
  if (order.target == 0 || !action || mode == kReleased) {
    return false;
  }
  if (on_horse(order) && mode == kPressed && std::strcmp(action, "use") == 0) {
    horse_passenger::ask_to_leave(order.target);
    return true;
  }
  for (const char* prefix : kKeptPrefixes) {
    if (std::strncmp(action, prefix, std::strlen(prefix)) == 0) {
      // look 'follow': no looking around either.
      const bool turning = std::strncmp(action, "rotate", 6) == 0;
      return turning && (order.flags & kcd2s::integration::kAttachFollowLook) != 0;
    }
  }
  return true;
}

}  // namespace kcds::runtime::attach
