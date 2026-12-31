// Winsock before Windows.h (see client_internal.hpp).
#include "../core/client_internal.hpp"

#include "cloth.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <optional>
#include <vector>

#include "../core/log.hpp"
#include "../core/natives.hpp"
#include "../props/prop_entity.hpp"
#include "../props/prop_physics.hpp"

namespace kcds::runtime::physical_props::cloth {
namespace {

using game_client::slot;

constexpr std::size_t kGetGeomManager = 4;
constexpr std::size_t kCreateMesh = 3;
constexpr std::size_t kRegisterGeometry = 7;
constexpr std::size_t kEntityGetStatObj = 103;
constexpr std::size_t kSetPhysGeom = 27;
constexpr int kMeshSlot = 0;
constexpr int kDefaultPhysGeom = 0x1000;
// CreateMesh's flags (as reads them): 0x20 an OBB tree, 0x40 an AABB tree (it builds
// the better one), 0x8000 the vertex map kept. Without a tree the mesh has no bounding box and the
// soft body's AddGeometry faults on it.
constexpr int kMeshFlags = 0x20 | 0x40 | 0x8000;

// strided_pointer: the data and the bytes from one item to the next.
struct Strided {
  const void* data;
  std::int32_t stride;
  std::int32_t unused;
};

// SMeshBVParams as CreateMesh reads it (three words).
struct BoundingParams {
  std::int32_t min_triangles;
  std::int32_t max_triangles;
  float favour_box;
};

using GetGeomManager = void*(__fastcall*)(void* world);
using CreateMesh = void*(__fastcall*)(void* manager, const Strided* vertices,
                                      const Strided* indices, const char* materials,
                                      const int* foreign_ids, int triangles, int flags,
                                      float tolerance, const BoundingParams* params);
using RegisterGeometry = void*(__fastcall*)(void* manager, void* geometry, int surface,
                                            const int* materials, int count);
using GetStatObj = void*(__fastcall*)(void* entity, int slot);
using GetPhysics = void*(__fastcall*)(void* entity);
using GetType = int(__fastcall*)(void* body);
using GetStatus = int(__fastcall*)(void* body, void* status);
using PhysicsCall = int(__fastcall*)(void* body, const void* params, int thread_safe);
using SetPhysGeom = void(__fastcall*)(void* model, void* geometry, int type);
// IGeometry::SetForeignData (slot 38, + 304; the physics proxy's sync calls it).
constexpr std::size_t kGeometrySetForeignData = 38;
using SetForeignData = void(__fastcall*)(void* geometry, void* data, int id);

constexpr std::size_t kEntityGetPhysics = 79;
constexpr std::size_t kPhysicsGetType = 1;
constexpr std::size_t kPhysicsAction = 7;
constexpr std::uint32_t kActionAwake = 8;
constexpr std::uint32_t kUnusedFloat = 0xFFBFFFFF;
constexpr int kSoftType = 8;
constexpr std::uint32_t kActionAttachPoints = 11;
constexpr std::intptr_t kTiedToWorld = -10;
constexpr std::uint32_t kUnusedInt = 0x80000000;
// pe_params_foreign_data: whom the body tells that it moved, an entity (2).
constexpr std::uint32_t kParamsForeignData = 11;
constexpr std::int32_t kForeignEntity = 2;
// pe_params_softbody.
constexpr std::size_t kPhysicsSetParams = 4;
constexpr std::uint32_t kParamsSoftBody = 17;
constexpr std::size_t kSoftWords = 32;
constexpr std::size_t kSoftThickness = 4 / 4;
constexpr std::size_t kSoftFriction = 20 / 4;
constexpr std::size_t kSoftAirResistance = 28 / 4;
constexpr std::size_t kSoftIterations = 48 / 4;
constexpr std::size_t kSoftMeets = 72 / 4;
constexpr std::size_t kSoftBending = 80 / 4;
constexpr std::size_t kSoftShearing = 84 / 4;
// Tuned in the game: stiffer cloth starts to tremble, softer cloth falls flat.
constexpr float kStiffness = 25.0f;
constexpr float kThickness = 0.02f;
constexpr float kFriction = 1.0f;
constexpr float kAirResistance = 1.0f;
// pe_simulation_params, with the damping that brings a cloth to rest.
constexpr std::uint32_t kParamsSimulation = 10;
constexpr std::size_t kSimulationDamping = 16 / 4;
constexpr std::size_t kSimulationWholeNumbers[] = {1, 15, 16, 18};
constexpr float kDamping = 3.0f;
constexpr float kLandedDamping = 40.0f;
constexpr std::uint32_t kAllButCharacters = 0x100 | 1 | 2 | 4;
// The bodies of a character's bones, which have its shape. The upright cylinder it walks with would
// push the cloth out of its hand.
constexpr std::uint32_t kBones = 16;
// The body's simulation class (byte + 71; -1 while its physics is off, 7 and more while it goes
// away) and its attached-vertex count (+ 380, what pe_action_attach_points leaves there).
constexpr std::size_t kSimulationClass = 71;
constexpr std::uint8_t kSuspended = 0xFF;
constexpr std::uint8_t kFirstGone = 7;
constexpr std::size_t kAttachedCount = 380;
// The body's flags (+ 0x84) and the one that keeps it out of the simulation while the camera does
// not see it, taken away with pe_params_flags (15; the mask its flags are kept with + 12).
constexpr std::size_t kFlags = 0x84;
constexpr std::uint32_t kUnseen = 0x10000;
constexpr std::uint32_t kParamsFlags = 15;
// pe_status_softvtx (17): takes the points' places on the body (+ 0x08, bytes from one to the next
// + 0x10) and the body's own place (+ 0x58). The body keeps the rest of each point (+ 0x158, their
// count + 0x170, 0xA0 bytes each): + 0x44 its first edge and + 0x50 the body it touches. The place
// it keeps there is off by as much as the cloth was carried about by its held points. Points
// without an edge, the doubles at seams, are not simulated and stay behind.
// The status can also lock the points (+ 0x38), but it counts that lock without an atomic
// instruction while the physics takes it with one: a count lost between them would stop the physics
// for good. So they are read as they are, some perhaps already a step further than others.
constexpr std::size_t kPhysicsGetStatus = 6;
constexpr std::int32_t kStatusPoints = 17;
constexpr std::size_t kStatusBytes = 256;
constexpr std::size_t kStatusCount = 0x04;
constexpr std::size_t kStatusPlaces = 0x08;
constexpr std::size_t kStatusStride = 0x10;
constexpr std::size_t kStatusPlace = 0x58;
constexpr std::int32_t kMinPlaceStride = int(sizeof(std::array<float, 3>));
constexpr std::size_t kPoints = 0x158;
constexpr std::size_t kPointCount = 0x170;
constexpr std::size_t kPointBytes = 0xA0;
constexpr std::size_t kPointEdge = 0x44;
constexpr std::size_t kPointTouches = 0x50;
constexpr std::uint32_t kNoEdge = 0xFFFF0000;
constexpr std::int32_t kMostPoints = 0x10000;
// The entity's physics proxy (CEntity slot 74, proxy 1) with its EnablePhysics (slot 24).
constexpr std::size_t kEntityGetProxy = 74;
constexpr int kPhysicsProxy = 1;
constexpr std::size_t kEnablePhysics = 24;
using GetProxy = void*(__fastcall*)(void* entity, int type);
using EnablePhysics = void(__fastcall*)(void* proxy, bool enable);

void* const* world_slot = nullptr;

// The cloth made last, until its pinned vertices hold.
struct Cloth {
  void* entity = nullptr;
  std::vector<int> pinned;
  bool attached = false;
};
std::optional<Cloth> cloth_made;

template <class T>
T read(const void* base, std::size_t offset) {
  T value;
  std::memcpy(&value, static_cast<const std::uint8_t*>(base) + offset, sizeof(value));
  return value;
}

void* body_of(void* entity) {
  return entity ? slot<GetPhysics>(entity, kEntityGetPhysics)(entity) : nullptr;
}

// pe_action_attach_points: the vertices held where they are, tied to the world. The game's
// change-request gate runs it at once, queues it while the world steps, and drops
// it (answering 1 all the same) while the body's physics is off: so tick() sends it again until
// the body counts the vertices attached.
// No vertices: those attached are let go. `places`: x y z of each in the world, null where they
// are.
void attach(void* body, const std::vector<int>& pinned, const float* places = nullptr) {
  alignas(8) std::uint8_t action[48] = {};
  const std::int32_t type = kActionAttachPoints;
  const std::intptr_t world = pinned.empty() ? 0 : kTiedToWorld;
  const std::int32_t any_part = std::int32_t(kUnusedInt);
  const int* numbers = pinned.empty() ? nullptr : pinned.data();
  const std::intptr_t where = places ? std::intptr_t(places) : -1;
  const std::int32_t count = std::int32_t(pinned.size());
  std::memcpy(action + 0, &type, 4);
  std::memcpy(action + 8, &world, 8);
  std::memcpy(action + 16, &any_part, 4);
  std::memcpy(action + 24, &numbers, 8);
  std::memcpy(action + 32, &where, 8);
  std::memcpy(action + 40, &count, 4);
  slot<PhysicsCall>(body, kPhysicsAction)(body, action, 0);
  const std::uint32_t awake[3] = {kActionAwake, 1, kUnusedFloat};
  slot<PhysicsCall>(body, kPhysicsAction)(body, awake, 0);
}

std::int32_t attached_count(const void* body) {
  return read<std::int32_t>(body, kAttachedCount);
}

}  // namespace

void install(void* const* physical_world) {
  world_slot = physical_world;
}

void keep_on(void* entity) {
  void* body = body_of(entity);
  if (!body || static_cast<const std::uint8_t*>(body)[kSimulationClass] != kSuspended) {
    return;
  }
  void* proxy = slot<GetProxy>(entity, kEntityGetProxy)(entity, kPhysicsProxy);
  if (proxy) {
    slot<EnablePhysics>(proxy, kEnablePhysics)(proxy, true);
  }
}

void keep_moving(void* entity) {
  keep_on(entity);
  void* body = body_of(entity);
  if (!body || (read<std::uint32_t>(body, kFlags) & kUnseen) == 0) {
    return;
  }
  alignas(16) const std::uint32_t params[8] = {kParamsFlags, kUnusedInt, 0, ~kUnseen};
  slot<PhysicsCall>(body, kPhysicsSetParams)(body, params, 0);
}

ClothPoints points_of(void* entity) {
  ClothPoints points;
  void* body = body_of(entity);
  if (!body || slot<GetType>(body, kPhysicsGetType)(body) != kSoftType) {
    return points;
  }
  alignas(16) std::uint8_t status[kStatusBytes] = {};
  std::memcpy(status, &kStatusPoints, sizeof(kStatusPoints));
  if (slot<GetStatus>(body, kPhysicsGetStatus)(body, status) == 0) {
    return points;
  }
  const auto* first = read<const std::uint8_t*>(body, kPoints);
  const auto body_count = read<std::int32_t>(body, kPointCount);
  const auto status_count = read<std::int32_t>(status, kStatusCount);
  const auto* places = read<const std::uint8_t*>(status, kStatusPlaces);
  const auto stride = read<std::int32_t>(status, kStatusStride);
  const auto place = read<std::array<float, 3>>(status, kStatusPlace);
  const std::int32_t count = std::min(body_count, status_count);
  if (first && places && stride >= kMinPlaceStride && count > 0 && count <= kMostPoints) {
    points.reserve(std::size_t(count));
    for (std::int32_t index = 0; index < count; ++index) {
      const std::uint8_t* point = first + std::size_t(index) * kPointBytes;
      if (read<std::uint32_t>(point, kPointEdge) == kNoEdge) {
        continue;
      }
      auto at = read<std::array<float, 3>>(places, std::size_t(index) * std::size_t(stride));
      for (std::size_t axis = 0; axis < 3; ++axis) {
        at[axis] += place[axis];
      }
      points.push_back({at, read<const void*>(point, kPointTouches) != nullptr});
    }
  }
  return points;
}

void* give_collision(void* entity, const std::vector<float>& vertices,
                     const std::vector<std::uint16_t>& indices) {
  void* world = world_slot ? *world_slot : nullptr;
  if (!entity || !world || vertices.size() < 9 || indices.size() < 3 || indices.size() % 3) {
    game_client::log("PHYSICS MESH: no entity, physics or mesh");
    return nullptr;
  }
  void* manager = slot<GetGeomManager>(world, kGetGeomManager)(world);
  void* model = slot<GetStatObj>(entity, kEntityGetStatObj)(entity, kMeshSlot);
  if (!manager || !model) {
    game_client::log("PHYSICS MESH: no geometry manager (%p) or model (%p)", manager, model);
    return nullptr;
  }
  const Strided points{vertices.data(), sizeof(float) * 3, 0};
  const Strided corners{indices.data(), sizeof(std::uint16_t), 0};
  const BoundingParams params{2, 4, 1.0f};
  const int triangles = int(indices.size() / 3);
  void* geometry = slot<CreateMesh>(manager, kCreateMesh)(
      manager, &points, &corners, nullptr, nullptr, triangles, kMeshFlags, 0.0f, &params);
  void* physics = nullptr;
  if (geometry) {
    physics = slot<RegisterGeometry>(manager, kRegisterGeometry)(manager, geometry, 0, nullptr, 0);
  }
  if (!physics) {
    game_client::log("PHYSICS MESH: the game made no geometry of %d triangles", triangles);
    return nullptr;
  }
  slot<SetPhysGeom>(model, kSetPhysGeom)(model, physics, kDefaultPhysGeom);
  return geometry;
}

namespace {

// The entity's soft body made of the mesh; null (logged) when the game made none.
void* make_soft(void* entity, const std::vector<float>& vertices,
                const std::vector<std::uint16_t>& indices, float mass) {
  void* geometry = give_collision(entity, vertices, indices);
  if (!geometry) {
    game_client::log("CLOTH: no physics mesh");
    return nullptr;
  }
  void* model = slot<GetStatObj>(entity, kEntityGetStatObj)(entity, kMeshSlot);
  const int triangles = int(indices.size() / 3);
  // The mesh's foreign data is its model, as a model loaded from a .cgf has it: the model's
  // SyncToRenderMesh draws the cloth's vertices only while it finds itself (or the
  // model it was cloned from, +544) there (null without this, the cloth stayed flat).
  slot<SetForeignData>(geometry, kGeometrySetForeignData)(geometry, model, 0);
  const bool soft = props::entity::physicalize(entity, props::entity::Physics::Soft, mass);
  void* body = body_of(entity);
  const int type = body ? slot<GetType>(body, kPhysicsGetType)(body) : -1;
  game_client::log("CLOTH: %d triangles, %.2f kg: %s, body %p type %d", triangles, mass,
                   soft ? "soft" : "not physicalized", body, type);
  return soft && type == kSoftType ? body : nullptr;
}

}  // namespace

bool make(void* entity, const std::vector<float>& vertices,
          const std::vector<std::uint16_t>& indices, float mass, const std::vector<int>& pinned) {
  if (!make_soft(entity, vertices, indices, mass)) {
    cloth_made.reset();
    return false;
  }
  cloth_made = Cloth{entity, pinned, false};
  tick();
  return true;
}

namespace {

// The game notes a soft body's entity only at an event a piece made in play does not get; without
// it the body falls and its model stays drawn where it was.
void own_body(void* entity, void* body) {
  alignas(8) std::uint8_t params[32] = {};
  const std::int32_t every_flag = -1;
  std::memcpy(params + 0, &kParamsForeignData, 4);
  std::memcpy(params + 8, &entity, 8);
  std::memcpy(params + 16, &kForeignEntity, 4);
  std::memcpy(params + 24, &every_flag, 4);
  slot<PhysicsCall>(body, kPhysicsSetParams)(body, params, 0);
}

void damp(void* body, float damping) {
  alignas(16) std::uint32_t params[kSoftWords];
  std::fill(std::begin(params), std::end(params), kUnusedFloat);
  params[0] = kParamsSimulation;
  for (const std::size_t word : kSimulationWholeNumbers) {
    params[word] = kUnusedInt;
  }
  params[kSimulationDamping] = std::bit_cast<std::uint32_t>(damping);
  slot<PhysicsCall>(body, kPhysicsSetParams)(body, params, 0);
}

}  // namespace

bool drape(void* entity, const std::vector<float>& vertices,
           const std::vector<std::uint16_t>& indices, float mass) {
  void* body = make_soft(entity, vertices, indices, mass);
  if (!body) {
    return false;
  }
  own_body(entity, body);
  alignas(16) std::uint32_t params[kSoftWords];
  std::fill(std::begin(params), std::end(params), kUnusedFloat);
  params[0] = kParamsSoftBody;
  params[kSoftThickness] = std::bit_cast<std::uint32_t>(kThickness);
  params[kSoftFriction] = std::bit_cast<std::uint32_t>(kFriction);
  params[kSoftAirResistance] = std::bit_cast<std::uint32_t>(kAirResistance);
  params[kSoftIterations] = kUnusedInt;
  params[kSoftMeets] = kAllButCharacters;
  params[kSoftBending] = std::bit_cast<std::uint32_t>(kStiffness);
  params[kSoftShearing] = std::bit_cast<std::uint32_t>(kStiffness);
  slot<PhysicsCall>(body, kPhysicsSetParams)(body, params, 0);
  damp(body, kDamping);
  props::physics::pass_characters(body);
  return true;
}

void meet_characters(void* entity, bool meet) {
  void* body = body_of(entity);
  if (!body) {
    return;
  }
  alignas(16) std::uint32_t params[kSoftWords];
  std::fill(std::begin(params), std::end(params), kUnusedFloat);
  params[0] = kParamsSoftBody;
  params[kSoftIterations] = kUnusedInt;
  params[kSoftMeets] = kAllButCharacters | (meet ? kBones : 0u);
  slot<PhysicsCall>(body, kPhysicsSetParams)(body, params, 0);
  props::physics::pass_characters(body, !meet);
}

void settle(void* entity, float share) {
  if (void* body = body_of(entity)) {
    damp(body, kDamping + (kLandedDamping - kDamping) * share);
  }
}

bool let_go(void* entity, const std::vector<int>& holds) {
  void* body = body_of(entity);
  if (!body) {
    return false;
  }
  keep_moving(entity);
  const bool held = attached_count(body) > 0;
  attach(body, held ? std::vector<int>{} : holds);
  return held;
}

void hold(void* entity, const std::vector<int>& vertices, const std::array<float, 3>& place) {
  void* body = body_of(entity);
  if (!body || vertices.empty()) {
    return;
  }
  keep_moving(entity);
  std::vector<float> places;
  places.reserve(vertices.size() * 3);
  for (std::size_t vertex = 0; vertex < vertices.size(); ++vertex) {
    places.insert(places.end(), place.begin(), place.end());
  }
  attach(body, vertices, places.data());
}

void tick() {
  if (!cloth_made) {
    return;
  }
  void* body = body_of(cloth_made->entity);
  if (!body) {
    return;
  }
  keep_on(cloth_made->entity);
  if (cloth_made->attached || cloth_made->pinned.empty()) {
    return;
  }
  if (attached_count(body) > 0) {
    cloth_made->attached = true;
    game_client::log("CLOTH: %d vertices held", attached_count(body));
    return;
  }
  const std::uint8_t simulation = static_cast<const std::uint8_t*>(body)[kSimulationClass];
  if (simulation < kFirstGone) {
    attach(body, cloth_made->pinned);
  }
}

void forget(void* entity) {
  if (cloth_made && (!entity || cloth_made->entity == entity)) {
    cloth_made.reset();
  }
}

}  // namespace kcds::runtime::physical_props::cloth
