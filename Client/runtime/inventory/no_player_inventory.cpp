#include "no_player_inventory.hpp"

#include <atomic>

#include "MinHook.h"

namespace kcds::runtime::inventory::no_player_inventory {
namespace {

// (actor) -> the inventory the actor's inventory holder gives, or null.
using ActorInventory = void*(__fastcall*)(void* actor);

ActorInventory original_inventory = nullptr;
Logger log_line = nullptr;
std::atomic<bool> logged{false};

void* __fastcall hooked_inventory(void* actor) {
  if (!actor) {
    if (!logged.exchange(true) && log_line) {
      log_line("INVENTORY an inventory was asked of no actor (no local player yet): none given");
    }
    return nullptr;
  }
  return original_inventory(actor);
}

}  // namespace

bool install(void* actor_inventory, Logger logger) {
  log_line = logger;
  if (!actor_inventory) {
    return false;
  }
  return MH_CreateHook(actor_inventory, reinterpret_cast<void*>(&hooked_inventory),
                       reinterpret_cast<void**>(&original_inventory)) == MH_OK &&
         MH_EnableHook(actor_inventory) == MH_OK;
}

}  // namespace kcds::runtime::inventory::no_player_inventory
