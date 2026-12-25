// Winsock before Windows.h (see client_internal.hpp).
#include "../core/client_internal.hpp"

#include "audio_install.hpp"

#include <charconv>

#include "../branding/runtime_branding.hpp"
#include "../core/log.hpp"
#include "../core/natives.hpp"
#include "../props/placed_props.hpp"
#include "../vfx/placed_objects_tick.hpp"
#include "resource_audio.hpp"

namespace kcds::game_client {

namespace {

// The engine allocates the pool once, after reading the startup configuration.
// Match the development launcher's budget and preserve a larger configured pool.
bool audio_pool_setting(std::string& name, std::string& value) {
  constexpr unsigned pool_kib = 256 * 1024;
  name = "s_FmodPrimaryPoolSize";
  const auto current = kcds::runtime::branding::cvar_value(name.c_str());
  unsigned configured = 0;
  std::from_chars(current.data(), current.data() + current.size(), configured);
  if (configured >= pool_kib) {
    return false;
  }
  value = std::to_string(pool_kib);
  return true;
}

// Register before the startup hooks run. The adapter thread can start too late.
const bool pool_registered =
    kcds::runtime::branding::add_startup_setting_source(audio_pool_setting);

}  // namespace

void install_audio() {
  if (!pool_registered) {
    log("AUDIO could not register the startup pool setting");
  }
  // The audio system itself is the stations' (crafting/sounds.hpp); a free proxy's trigger takes
  // the empty callback infos (SAudioCallBackInfos::GetEmptyObject), as the whistle's.
  kcds::runtime::audio::Natives natives;
  // An entity by its network id: the local player's own body, another body (player, NPC, horse),
  // or a server prop.
  natives.body_of = [](std::uint32_t network_id) -> void* {
    if (network_id == std::uint32_t(local_network_id.load())) {
      void* actor = local_combat_actor.load();
      return actor ? *reinterpret_cast<void**>(static_cast<std::uint8_t*>(actor) + 56) : nullptr;
    }
    if (void* body = placed_body_entity(network_id)) {
      return body;
    }
    return kcds::runtime::props::placed::entity_of(network_id);
  };
  natives.empty_callback = resolve_unique(
      "AudioEmptyCallback",
      "48 83 EC 28 8B 0D ?? ?? ?? ?? 65 48 8B 04 25 58 00 00 00 BA 18 00 00 00 48 8B 04 C8 8B 04 "
      "02 39 05 ?? ?? ?? ?? 7F ?? 48 8D 05 ?? ?? ?? ?? 48 83 C4 28 C3 48 8D 0D ?? ?? ?? ?? E8 ?? "
      "?? ?? ?? 83 3D ?? ?? ?? ?? FF 75 ?? 0F 57 C0 48");
  natives.log = log;
  kcds::runtime::audio::install(natives);
  log("AUDIO resource sounds %s", natives.empty_callback ? "installed" : "without positions");
}

}  // namespace kcds::game_client
