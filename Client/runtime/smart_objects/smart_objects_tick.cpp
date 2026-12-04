// Winsock before Windows.h (see client_internal.hpp).
#include "../core/client_internal.hpp"

#include "smart_objects_tick.hpp"

#include <mutex>
#include <vector>

#include "../core/log.hpp"
#include "../core/natives.hpp"
#include "../local_player/local_body.hpp"
#include "../props/prop_entity.hpp"
#include "floor_reach.hpp"
#include "nested_prefabs.hpp"
#include "placed_smart_objects.hpp"

namespace kcds::game_client {

namespace {

// The script binding Game.SpawnPrefab's body: the prefab system's global (rel32 at +
// 71, the mov ending at + 75) and the call of the prefab manager's spawn (rel32 at + 110, ending
// at + 114).
constexpr const char* kSpawnPrefabBinding =
    "48 89 5C 24 08 57 48 83 EC 50 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 44 24 40 48 8B FA 49 8B "
    "C9 48 8D 54 24 30 49 8B D8 E8 ?? ?? ?? ?? 84 C0 74 42 48 8B 0D ?? ?? ?? ?? 8B D3 48 8B 01 "
    "FF 50 70 48 85 C0 74 2E 48 8B 0D ?? ?? ?? ?? 48 8D 54 24 30 8A 84 24 88 00 00 00 44 8B C3 "
    "44 8B 8C 24 80 00 00 00 88 44 24 20 48 8B 89 50 01 00 00 E8";
// A prefab template compiled from its XML for the runtime build (compiled, library record), which
// gives up at a nested prefab (nested_prefabs.hpp).
constexpr const char* kCompileTemplate =
    "48 8B C4 55 53 56 57 41 56 41 57 48 8D A8 B8 FE FF FF 48 81 EC 18 02 00 00 0F 29 78 B8 48 8B "
    "DA 44 0F 29 48 A8 4C 8B F1 44 0F 29 50 98 48 83 C2 10 44 0F 29 58 88 48 83 C1 48";
// A prefab instance taken down: its child instances, entities and brushes.
constexpr const char* kClearInstance =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 41 56 41 57 48 83 EC 20 48 8B 59 70 48 8B "
    "F1 48 3B 5E 78 74 13 48 8B 0B 48 85 C9 74 05 E8";

// The player interactor's usable check of a candidate (interactor, candidate, category).
constexpr const char* kInteractorUsable =
    "48 89 5C 24 08 48 89 74 24 10 55 57 41 56 48 8B EC 48 81 EC 80 00 00 00 48 8B FA 4C 8B F1 "
    "41 8B D0 E8 ?? ?? ?? ?? 48 8B CF 48 8B F0 4C 8B 00 49 8B 58 58 E8";

bool tried = false;
void* floors_entity_system = nullptr;

// Placed smart objects are used only from their own floor (floor_reach.hpp).
void install_floors(void* entity_system) {
  namespace floors = kcds::runtime::smart_objects::floors;
  floors_entity_system = entity_system;
  floors::Natives natives;
  natives.usable = resolve_unique("InteractorUsable", kInteractorUsable);
  natives.entity = [](std::uint32_t id) -> void* { return get_entity(floors_entity_system, id); };
  natives.placed = kcds::runtime::smart_objects::placed_guid;
  natives.feet = [](float position[3]) {
    const auto body = kcds::runtime::local_body::latest();
    if (!body) {
      return false;
    }
    position[0] = body->position.x;
    position[1] = body->position.y;
    position[2] = body->position.z;
    return true;
  };
  natives.position = kcds::runtime::props::entity::world_position;
  log("SMARTOBJECT floors %s", floors::install(natives, log) ? "installed" : "unavailable");
}

void install_once(void* entity_system) {
  if (tried || !entity_system) {
    return;
  }
  tried = true;
  install_floors(entity_system);
  kcds::runtime::smart_objects::Natives natives;
  natives.spawn_prefab = resolve_unique("PrefabSpawn", kSpawnPrefabBinding, 110, 114);
  natives.prefab_system =
      static_cast<void* const*>(resolve_unique("PrefabSystem", kSpawnPrefabBinding, 71, 75));
  natives.clear_instance = resolve_unique("PrefabInstanceClear", kClearInstance);
  natives.entity_system = entity_system;
  log("SMARTOBJECT %s",
      kcds::runtime::smart_objects::install(natives, log) ? "installed" : "unavailable");
  const bool nested = kcds::runtime::smart_objects::nested_prefabs::install(
      resolve_unique("PrefabTemplateCompile", kCompileTemplate), log);
  log("SMARTOBJECT nested prefabs %s", nested ? "left out of runtime builds" : "unhandled");
}

}  // namespace

void tick_smart_objects(const Frame& frame) {
  std::vector<kcd2s::integration::SmartObjectOrder> orders;
  {
    std::lock_guard<std::mutex> lock(network_mutex);
    if (client) {
      orders = client->peer().take_smart_objects();
    }
  }
  if (orders.empty()) {
    return;
  }
  install_once(frame.entity_system);
  kcds::runtime::smart_objects::apply(orders);
}

}  // namespace kcds::game_client
