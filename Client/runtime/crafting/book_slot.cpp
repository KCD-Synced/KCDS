#include "book_slot.hpp"

#include <cmath>
#include <cstdint>

#include "../props/prop_entity.hpp"
#include "MinHook.h"

namespace kcds::runtime::crafting::book_slot {
namespace {

namespace entity = props::entity;

// (table entity, thing entity): both IEntity.
using PlaceAtSlot = std::int64_t(__fastcall*)(void* table, void* thing);

// How near the table's origin a thing must land to count as put at a helper the model lacks
// (metres): the lookup gives the origin itself, a real helper is never that near.
constexpr float kAtOrigin = 0.001f;

PlaceAtSlot original_place = nullptr;
Logger log_line = nullptr;
bool logged = false;

float distance(const float a[3], const float b[3]) {
  const float x = a[0] - b[0];
  const float y = a[1] - b[1];
  const float z = a[2] - b[2];
  return std::sqrt(x * x + y * y + z * z);
}

std::int64_t __fastcall hooked_place(void* table, void* thing) {
  if (!table || !thing) {
    return original_place(table, thing);
  }
  float was_at[3] = {};
  float was_turned[4] = {};
  entity::world_pose(thing, was_at, was_turned);
  const std::int64_t result = original_place(table, thing);
  float table_at[3] = {};
  float now_at[3] = {};
  entity::world_position(table, table_at);
  entity::world_position(thing, now_at);
  if (distance(now_at, table_at) > kAtOrigin || distance(was_at, table_at) <= kAtOrigin) {
    return result;
  }
  entity::place_in_world(thing, was_at, was_turned);
  if (!logged && log_line) {
    logged = true;
    log_line("ALCHEMY a table's model has no place for one of its things: it stays where it was");
  }
  return result;
}

}  // namespace

bool install(void* place_at_slot, Logger logger) {
  log_line = logger;
  if (!place_at_slot) {
    return false;
  }
  return MH_CreateHook(place_at_slot, reinterpret_cast<void*>(&hooked_place),
                       reinterpret_cast<void**>(&original_place)) == MH_OK &&
         MH_EnableHook(place_at_slot) == MH_OK;
}

}  // namespace kcds::runtime::crafting::book_slot
