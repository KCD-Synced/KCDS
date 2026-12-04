#include "../core/client_internal.hpp"

#include "sync_partner_guard.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "../core/log.hpp"
#include "../core/natives.hpp"
#include "MinHook.h"

namespace kcds::game_client {
namespace {

// The alignment update (alignment, the owner's game object, its frame data, frame time): false
// when the alignment is over. The alignment starts with the partner's entity id.
using AlignmentUpdate = bool(__fastcall*)(std::uint32_t* alignment, void* owner, void* frame,
                                          float frame_seconds);

// Where the update reads the game's entity system: its `mov rcx, [rip + disp32]`.
constexpr std::size_t kEntitySystemLoad = 27;
constexpr std::size_t kLoadLength = 7;

AlignmentUpdate original_update = nullptr;
void* const* entity_system = nullptr;
bool logged = false;

bool __fastcall hooked_update(std::uint32_t* alignment, void* owner, void* frame,
                              float frame_seconds) {
  void* const system = entity_system ? *entity_system : nullptr;
  if (alignment && system && !get_entity(system, *alignment)) {
    if (!logged) {
      logged = true;
      log("COMBAT a synced action's partner %u is gone: the action ends", *alignment);
    }
    return false;
  }
  return original_update(alignment, owner, frame, frame_seconds);
}

}  // namespace

bool install_sync_partner_guard() {
  void* const update = resolve_unique(
      "SyncAlignmentUpdate",
      "48 8B C4 48 89 58 08 48 89 68 10 48 89 70 18 57 48 83 EC 40 48 8B F9 0F 29 70 E8 48 8B 0D "
      "?? ?? ?? ?? 48 8B F2 0F 28 F3 49 8B E8 8B 17 48 8B 01");
  if (update) {
    // The same entity system the update itself looks the partner up in.
    const auto* load = static_cast<const std::uint8_t*>(update) + kEntitySystemLoad;
    std::int32_t displacement = 0;
    std::memcpy(&displacement, load + 3, sizeof(displacement));
    entity_system = reinterpret_cast<void* const*>(load + kLoadLength + displacement);
  }
  const bool installed = update &&
                         MH_CreateHook(update, reinterpret_cast<void*>(&hooked_update),
                                       reinterpret_cast<void**>(&original_update)) == MH_OK &&
                         MH_EnableHook(update) == MH_OK;
  log("COMBAT synced action partner guard %s", installed ? "installed" : "unavailable");
  return installed;
}

}  // namespace kcds::game_client
