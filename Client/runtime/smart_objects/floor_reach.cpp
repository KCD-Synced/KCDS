#include "floor_reach.hpp"

#include <cstddef>
#include <cstdint>
#include <set>

#include "MinHook.h"

namespace kcds::runtime::smart_objects::floors {
namespace {

// An entity's EntityGuid (IEntity slot 2).
constexpr std::size_t kEntityGuidSlot = 2;
// The refusals logged, one line per entity in a world.
constexpr std::size_t kMostLogged = 256;

using Usable = std::uint32_t(__fastcall*)(void* interactor, const std::uint32_t* candidate,
                                          std::uint32_t category);
using EntityGuid = std::uint64_t(__fastcall*)(void* entity);

Natives natives;
Logger log_line = nullptr;
Usable original_usable = nullptr;
std::set<std::uint32_t> logged;

std::uint64_t guid_of(void* entity) {
  auto* table = *static_cast<void***>(entity);
  return reinterpret_cast<EntityGuid>(table[kEntityGuidSlot])(entity);
}

// Whether the candidate is a placed smart object's entity on another floor than the player.
bool beyond_floor(std::uint32_t id) {
  void* entity = natives.entity(id);
  if (!entity || !natives.placed(guid_of(entity))) {
    return false;
  }
  float feet[3] = {};
  if (!natives.feet(feet)) {
    return false;
  }
  float at[3] = {};
  natives.position(entity, at);
  if (!on_other_floor(feet[2], at[2])) {
    return false;
  }
  if (log_line && logged.size() < kMostLogged && logged.insert(id).second) {
    log_line("SMARTOBJECT use of entity %u passed over: %.2f m from the player's floor", id,
             at[2] - feet[2]);
  }
  return true;
}

std::uint32_t __fastcall hooked_usable(void* interactor, const std::uint32_t* candidate,
                                       std::uint32_t category) {
  const std::uint32_t usable = original_usable(interactor, candidate, category);
  if (usable && candidate && *candidate && beyond_floor(*candidate)) {
    return 0;
  }
  return usable;
}

}  // namespace

bool install(const Natives& given, Logger logger) {
  natives = given;
  log_line = logger;
  if (!natives.usable || !natives.entity || !natives.placed || !natives.feet || !natives.position) {
    return false;
  }
  return MH_CreateHook(natives.usable, reinterpret_cast<void*>(hooked_usable),
                       reinterpret_cast<void**>(&original_usable)) == MH_OK &&
         MH_EnableHook(natives.usable) == MH_OK;
}

bool placed_entity(std::uint32_t id) {
  if (!id || !natives.entity || !natives.placed) {
    return false;
  }
  void* entity = natives.entity(id);
  return entity && natives.placed(guid_of(entity));
}

void reset() {
  logged.clear();
}

}  // namespace kcds::runtime::smart_objects::floors
