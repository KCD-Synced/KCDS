// Winsock before Windows.h (see client_internal.hpp).
#include "../core/client_internal.hpp"

#include "remote_lifecycle.hpp"
#include "remote_interactor_lifetime.hpp"
#include "remote_ui_role.hpp"
#include "transform_subscriptions.hpp"

#include "../core/engine_loop.hpp"
#include "../core/log.hpp"
#include "../core/natives.hpp"
#include "replica_autonomy.hpp"
#include "replica_spawn.hpp"

#include <cstring>
#include <mutex>
#include <unordered_map>

namespace kcds::game_client {

// C_AIObject owns its transform provider at +24. Channel-0 Player
// construction can leave transform subscribers alive after that provider dies.
// Cancel each native registration before its native destructor clears the owner.
AIObjectCtor original_ai_object_ctor;
AIObjectDtor original_ai_object_dtor;
CancelTransform cancel_transform;
void** transform_manager_slot;
// The AI module (its global) keeps every AIObject in a spatial grid at + 112
// (C_RegularGridDynamic<C_AIObject*>), which the module's update walks each frame for the actors
// around the player (->). A replica's AIObject is taken out of it before it
// is destroyed (safe for one not in the grid): the game's own despawn does that, our
// replica removal did not, and the next frame read the freed object.
constexpr std::size_t kAIModuleGrid = 112;
std::uint8_t** ai_module_slot = nullptr;
AIGridRemove ai_grid_remove = nullptr;
std::mutex ai_lifetime_mutex;
std::unordered_map<void*, void*> remote_ai_objects;
void* __fastcall hooked_ai_object_ctor(void* self, const void* id, void* owner) {
  auto result = original_ai_object_ctor(self, id, owner);
  if (spawning_remote && result) {
    std::lock_guard<std::mutex> lock(ai_lifetime_mutex);
    remote_ai_objects[result] = owner;
    log("REMOTE native AIObject=%p transform owner=%p", result, owner);
  }
  return result;
}
namespace {

// When the transform manager is running its worker update, cancellation defers erasing the owner
// until the update finishes. Wait briefly on the frame thread so an object about to be destroyed
// is removed synchronously rather than read after it is freed.
void wait_for_transform_manager_idle(const std::uint8_t* manager) {
  if (!manager || GetCurrentThreadId() != frame_thread.load()) {
    return;
  }
  if (!transform_updating(manager)) {
    return;
  }
  constexpr ULONGLONG kMaxWaitMs = 50;
  const ULONGLONG deadline = GetTickCount64() + kMaxWaitMs;
  while (transform_updating(manager) && GetTickCount64() < deadline) {
    YieldProcessor();
    SwitchToThread();
  }
}

void cancel_transform_range(const void* object, std::size_t size, bool log_always) {
  if (!object || size == 0 || !transform_manager_slot || !cancel_transform) {
    return;
  }
  auto manager = static_cast<std::uint8_t*>(*transform_manager_slot);
  if (!manager) {
    return;
  }
  wait_for_transform_manager_idle(manager);
  const std::size_t cancelled =
      cancel_transform_registrations(manager, {{object, size}}, cancel_transform);
  if (log_always || cancelled > 0) {
    log("REMOTE native transform cleanup object=%p bytes=%zu cancelled=%zu updating=%u", object,
        size, cancelled, unsigned(transform_updating(manager)));
  }
}

}  // namespace

void cancel_transform_subscriptions(const void* object, std::size_t size) {
  cancel_transform_range(object, size, true);
}

bool prepare_replica_retirement(const Remote& remote) {
  // The NPC manager checks this flag before unregistering an NPC and removing its perception
  // pairs. Defer here while the entire body is still live. A destructor cannot refuse release.
  constexpr std::size_t kCanUnregister = 40;
  auto* npcs = static_cast<std::uint8_t*>(local_view_wrapper);
  if (GetCurrentThreadId() != frame_thread.load() || !npcs || !native_npc_lookup ||
      slot<NativeNpcLookup>(npcs, 4) != native_npc_lookup || !npcs[kCanUnregister] ||
      !transform_manager_slot || !cancel_transform) {
    return false;
  }
  auto* manager = static_cast<std::uint8_t*>(*transform_manager_slot);
  if (!manager || transform_updating(manager)) {
    return false;
  }
  auto* npc = static_cast<std::uint8_t*>(native_npc_lookup(npcs, &remote.engine_id));
  void* provider = nullptr;
  if (npc) {
    // The actor getter dispatches directly through the provider.
    std::memcpy(&provider, npc + kAIObjectTransformProvider, sizeof(provider));
    if (!provider || !native_npc_actor || native_npc_actor(npc) != remote.actor) {
      return false;
    }
  }
  return drain_transform_subscriptions(
      manager, {{remote.actor, kPlayerBytes}, {npc, kAIObjectBytes}, {provider, 1}},
      cancel_transform);
}

std::int64_t __fastcall hooked_ai_object_dtor(void* self) {
  if (!self) {
    return original_ai_object_dtor(self);
  }
  bool remote = false;
  void* saved_owner = nullptr;
  {
    std::lock_guard<std::mutex> lock(ai_lifetime_mutex);
    const auto found = remote_ai_objects.find(self);
    if (found != remote_ai_objects.end()) {
      remote = true;
      saved_owner = found->second;
      remote_ai_objects.erase(found);
    }
  }
  // C_AIObject holds its owned transform provider pointer at +24 and deletes it inside its
  // destructor. Read it before destruction so any subscriptions keyed by the AIObject or its
  // provider are cancelled while both are still valid.
  void* provider = nullptr;
  std::memcpy(&provider, static_cast<const std::uint8_t*>(self) + kAIObjectTransformProvider,
              sizeof(provider));
  // Every AIObject that goes on the frame's thread leaves the transform manager and the grid, not
  // only the ones built during remote spawn: a removed player's body has AIObjects made after its
  // spawn too, and leaving any of them registered crashed the worker transform update or the next
  // grid walk. Another thread's object is not touched.
  const bool on_frame_thread = GetCurrentThreadId() == frame_thread.load();
  if (remote || on_frame_thread) {
    cancel_transform_range(self, kAIObjectBytes, remote);
    if (provider && !transform_owner_in_range(provider, self, kAIObjectBytes)) {
      cancel_transform_range(provider, 1, false);
    }
    if (saved_owner && saved_owner != provider &&
        !transform_owner_in_range(saved_owner, self, kAIObjectBytes)) {
      cancel_transform_range(saved_owner, 1, false);
    }
  }
  void* grid = nullptr;
  if ((remote || on_frame_thread) && ai_module_slot && ai_grid_remove) {
    std::uint8_t* module = *ai_module_slot;
    grid = module ? *reinterpret_cast<void**>(module + kAIModuleGrid) : nullptr;
    if (grid) {
      ai_grid_remove(grid, self);
      if (remote) {
        log("REMOTE native AIObject=%p left the AI grid", self);
      }
    }
  }
  const std::int64_t result = original_ai_object_dtor(self);
  // The destructor's own work can move the object once more, and the grid's update puts a moved
  // object back into its new cell: taken out again after it, or the grid kept the destroyed
  // object and a walk of it (a time skip's search for smart objects) called into it. The removal
  // reads only the grid and the object's address, so it is safe after the destructor too.
  if (grid) {
    ai_grid_remove(grid, self);
  }
  return result;
}

PlayerCtor original_player_ctor;
void* actor_hit;
void* actor_deactivate;
void* actor_update;
void* actor_tick;
void* actor_reset;
void* actor_init;
void* actor_post_init;
void* actor_release;
void* actor_event;
void* actor_activate;
// shows 289 primary C_Player entries before the next RTTI locator.
// Keep C_Player's RTTI and body factory; only remote lifecycle uses the shared
// C_Actor implementations instead of singleton UI/input registration.
void* remote_player_table[290]{};

namespace {

void* construct_player_with_ui_scope(void* self) {
  const auto* previous =
      kcds::runtime::replicas::begin_remote_player_construction(self, spawning_remote);
  void* player = nullptr;
  __try {
    player = original_player_ctor(self);
  } __finally {
    // The engine adapter catches native SEH outside this call. Restore the previous TLS scope
    // on that unwind too; /EHsc alone would leave a C++ RAII guard active after an engine fault.
    kcds::runtime::replicas::end_remote_player_construction(previous);
  }
  return player;
}

}  // namespace

void* __fastcall hooked_player_ctor(void* self) {
  auto player = construct_player_with_ui_scope(self);
  if (spawning_remote && player) {
    auto original = *reinterpret_cast<void***>(player);
    if (!remote_player_table[1]) {
      std::memcpy(remote_player_table, original - 1, sizeof(remote_player_table));
      remote_player_table[1 + 1] = actor_event;
      remote_player_table[1 + 7] = actor_init;
      remote_player_table[1 + 8] = actor_post_init;
      remote_player_table[1 + 14] = remote_interactor_release_target();
      remote_player_table[1 + 187] = actor_activate;
      remote_player_table[1 + 188] = actor_deactivate;
      remote_player_table[1 + 225] = actor_hit;
      remote_player_table[1 + 154] = actor_reset;
      remote_player_table[1 + 217] = actor_tick;
      remote_player_table[1 + 22] = actor_update;
    }
    *reinterpret_cast<void***>(player) = remote_player_table + 1;
    log("REMOTE C_Player role installed body=%p; local lifecycle unchanged", player);
  }
  return player;
}

}  // namespace kcds::game_client
