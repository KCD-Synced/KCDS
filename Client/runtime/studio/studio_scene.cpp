// Winsock before Windows.h (see client_internal.hpp).
#include "../core/client_internal.hpp"

#include "studio_scene.hpp"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "../assets/asset_container.hpp"
#include "../files/zip_read.hpp"
#include "../game_folder/game_folder.hpp"
#include "../maps/custom_maps.hpp"
#include "../maps/level_marker.hpp"
#include "studio_discovery.hpp"
#include "studio_level.hpp"
#include "../assets/memory_paks.hpp"
#include "../core/log.hpp"
#include "../identity/hardware_id.hpp"
#include "../core/natives.hpp"
#include "../world/world_clock.hpp"
#include "../world/world_weather.hpp"
#include "studio_floor.hpp"

namespace kcds::runtime::studio {
namespace {

// The middle of the floor's first sector (make_studio_level.py: FLOOR_HEIGHT 32, sectors of
// 64 m; the game draws the sector from 0 to 64 m, the body at 64 stood on its corner), a little
// above it so the body lands.
constexpr float kStageX = 32.0f;
constexpr float kStageY = 32.0f;
constexpr float kStageZ = 32.1f;

// The studio's light: noon of the debug start's own day (it starts at day 1, 9:00), the clock
// stopped, no clouds.
constexpr std::uint32_t kStudioDay = 1;
constexpr float kStudioHour = 12.0f;
constexpr const char* kStudioWeather = "cloudless_sunny";

// The game lists its levels when it starts (CLevelSystem scan): each folder of Levels/ with a
// level.pak the file system finds is a level. The studio's folder is found in a marker pack of
// KCDS's own (maps/level_marker.hpp), never as a file in the game's folder (a Microsoft Store /
// Xbox Game Pass install is read-only); the level itself comes from memory when the game opens that
// pak (assets/memory_paks).
// The running game's install folder, for both Bin\<build>\ and Microsoft Store / Xbox layouts.
std::wstring game_folder() {
  return kcds::runtime::game_folder::root().wstring();
}

// Formats a path for log output without code-page conversion exceptions.
std::string log_path(const std::filesystem::path& path) {
  const std::wstring wide = path.wstring();
  if (wide.empty()) {
    return {};
  }
  const int needed =
      WideCharToMultiByte(CP_UTF8, 0, wide.data(), int(wide.size()), nullptr, 0, nullptr, nullptr);
  if (needed <= 0) {
    return "<unprintable path>";
  }
  std::string utf8(std::size_t(needed), '\0');
  WideCharToMultiByte(CP_UTF8, 0, wide.data(), int(wide.size()), utf8.data(), needed, nullptr,
                      nullptr);
  return utf8;
}

// The game's ICryPak::OpenPacks (vtable + 0x48): (binding root, wildcard, flags, full paths), with
// the flags the engine opens a mod's paks with.
using OpenPacksFn = bool(__fastcall*)(void* pak, const char* binding_root, const char* wildcard,
                                      unsigned flags, void* full_paths);
constexpr std::size_t kPakOpenPacksSlot = 0x48;
constexpr unsigned kModPakFlags = 0x10400;
// The marker pack's folder under %LOCALAPPDATA%\KCDS\markers, which is also the stem of its file.
constexpr const wchar_t* kMarkerScope = L"studio";
// How long a studio world waits for the game to list its level, asking again every second; after
// that it gives up with an error instead of an endless loading screen.
constexpr double kListingWaitSeconds = 30.0;
constexpr double kListingRetrySeconds = 1.0;

// The level's discovery (studio_discovery.hpp), the wait of a world for it, and the notice a failed
// start leaves for the player. All under one lock: the browser thread (a start from the menu), the
// engine thread (the world's start) and the early hooks come here.
std::mutex discovery_mutex;
Discovery discovery;
ReadyWait ready_wait(kListingWaitSeconds, kListingRetrySeconds);
std::string error_detail;
std::string notice;
LevelState logged_state = LevelState::Uninitialized;

// The studio's level made from the player's own klaster level (studio_level.hpp), read from its
// level.pak on disk only where needed; nullopt when that pak is missing or does not read.
std::optional<std::vector<std::uint8_t>> level_from_game_files() {
  const std::wstring folder = game_folder();
  if (folder.empty()) {
    return std::nullopt;
  }
  const std::wstring path = folder + L"\\Data\\Levels\\klaster\\level.pak";
  std::ifstream pak(std::filesystem::path(path), std::ios::binary);
  if (!pak) {
    return std::nullopt;
  }
  pak.seekg(0, std::ios::end);
  const std::uint64_t size = std::uint64_t(pak.tellg());
  const files::ZipReadAt read = [&pak](std::uint64_t offset, std::size_t length,
                                       std::vector<std::uint8_t>& out) {
    out.resize(length);
    pak.clear();
    pak.seekg(std::streamoff(offset));
    if (length == 0) {
      return bool(pak);
    }
    pak.read(reinterpret_cast<char*>(out.data()), std::streamsize(length));
    return std::size_t(pak.gcount()) == length;
  };
  return level::build(read, size);
}

// The level's bytes (a sealed copy of this machine's when there is one, else made from the
// player's own game files) handed to the game from memory. Nothing is written to the game's folder.
LevelError provision_bytes() {
  // A sealed copy made on this machine (Dev/tools/assets/kcds_studio, kcds-asset-seal
  // --this-machine) when there is one: a developer's own.
  std::optional<std::vector<std::uint8_t>> pak;
  const char* local = std::getenv("LOCALAPPDATA");
  const std::string path =
      std::string(local ? local : "") + "\\KCDS\\studio\\kcds_studio.kcdsasset";
  std::ifstream file(path, std::ios::binary);
  if (local && file) {
    const std::vector<std::uint8_t> sealed((std::istreambuf_iterator<char>(file)),
                                           std::istreambuf_iterator<char>());
    const std::string secret = "kcds-studio-local:" + identity::hardware_id();
    pak = assets::container::open(sealed, kLevel, secret);
    if (!pak) {
      game_client::log("STUDIO level %s does not open (another machine's, or changed)",
                       path.c_str());
    }
  }
  // Otherwise (every player) the level is made now from the player's own game files.
  if (!pak) {
    pak = level_from_game_files();
    if (!pak) {
      const std::filesystem::path base = kcds::runtime::game_folder::root();
      const std::string expected =
          base.empty() ? std::string("<unknown>")
                       : log_path(base / L"Data" / L"Levels" / L"klaster" / L"level.pak");
      error_detail = expected + " is missing or does not read";
      game_client::log("STUDIO level could not be made: %s", error_detail.c_str());
      return LevelError::LevelUnavailable;
    }
    game_client::log("STUDIO level made from the game's files, %zu bytes", pak->size());
  } else {
    game_client::log("STUDIO level opened in memory, %zu bytes", pak->size());
  }
  if (!assets::memory_paks::provide(std::string("levels/") + kLevel + "/level.pak",
                                    std::move(*pak))) {
    return LevelError::LevelPakRejected;
  }
  return LevelError::None;
}

// What the discovery asks of the game (studio_discovery.hpp Discovery::provide).
struct GameOps {
  bool memory_paks_available() {
    return assets::memory_paks::available();
  }
  LevelError provision_level() {
    return provision_bytes();
  }
  bool listed() {
    return maps::custom::listed(kLevel);
  }
  bool listing_failed() {
    return maps::custom::listing_failed(kLevel);
  }
  void request_listing() {
    maps::custom::request_listing(kLevel);
    game_client::log(
        "STUDIO level marker was not mounted at startup: a rescan of the levels asked");
  }
};

// One attempt, with the lock held; logs the state when it changed.
bool provide_locked(bool ask_listing) {
  GameOps ops;
  error_detail.clear();
  const bool ready = discovery.provide(ops, ask_listing);
  const LevelState state = discovery.state();
  if (state != logged_state) {
    logged_state = state;
    if (discovery.error() == LevelError::None) {
      game_client::log("STUDIO level %s", describe(state));
    } else {
      game_client::log("STUDIO level %s: %s", describe(state), describe(discovery.error()));
    }
  }
  return ready;
}

}  // namespace

bool requested() {
  const char* value = std::getenv("KCDS_ASSET_STUDIO");
  return value && std::string(value) == "1";
}

void mount_marker(void* pak, const char* binding_root) {
  if (!pak || !binding_root) {
    return;
  }
  // The marker pack lies in KCDS's own folder (maps/level_marker.hpp), never in the game's. The
  // game's scan of its levels, which comes after this, lists the studio's level from it.
  const std::filesystem::path folder =
      maps::marker::folder_for(maps::marker::local_app_data(), kMarkerScope);
  if (!folder.empty()) {
    maps::marker::remove_earlier(folder, kMarkerScope);
  }
  const maps::marker::Placement placed =
      maps::marker::place(folder, kMarkerScope, GetCurrentProcessId(), 1,
                          maps::marker::pack_bytes({std::string(kLevel)}));
  bool mounted = false;
  if (placed.ok()) {
    auto open_packs = game_client::slot<OpenPacksFn>(pak, kPakOpenPacksSlot / sizeof(void*));
    mounted = open_packs(pak, binding_root, placed.path.c_str(), kModPakFlags, nullptr);
  }
  const std::string why = placed.ok() ? "the game did not open the marker pack" : placed.error;
  {
    std::lock_guard<std::mutex> lock(discovery_mutex);
    discovery.marker_result(mounted);
    error_detail = mounted ? std::string() : why;
  }
  if (mounted) {
    game_client::log("STUDIO level marker pack mounted (%s)", placed.path.c_str());
  } else {
    game_client::log("STUDIO level marker pack NOT mounted: %s", why.c_str());
  }
}

bool provide_level() {
  std::lock_guard<std::mutex> lock(discovery_mutex);
  return provide_locked(true);
}

bool provide_level_early() {
  std::lock_guard<std::mutex> lock(discovery_mutex);
  return provide_locked(false);
}

LevelState level_state() {
  std::lock_guard<std::mutex> lock(discovery_mutex);
  return discovery.state();
}

bool level_ready() {
  std::lock_guard<std::mutex> lock(discovery_mutex);
  return discovery.ready();
}

std::string level_error() {
  std::lock_guard<std::mutex> lock(discovery_mutex);
  if (discovery.error() == LevelError::None) {
    return {};
  }
  std::string text = describe(discovery.error());
  if (!error_detail.empty()) {
    text += " (" + error_detail + ")";
  }
  return text;
}

Gate world_gate(double now) {
  ReadyWait::Step step = ReadyWait::Step::Wait;
  {
    std::lock_guard<std::mutex> lock(discovery_mutex);
    if (discovery.ready()) {
      ready_wait.reset();
      return Gate::Ready;
    }
    step = ready_wait.step(now);
  }
  if (step == ReadyWait::Step::Wait) {
    return Gate::Waiting;
  }
  if (step == ReadyWait::Step::Retry) {
    const bool ready = provide_level();
    std::lock_guard<std::mutex> lock(discovery_mutex);
    if (ready) {
      ready_wait.reset();
      return Gate::Ready;
    }
    // Only a wait for the game's listing is a wait; any other failure is final for this world.
    if (discovery.error() == LevelError::ListingPending) {
      return Gate::Waiting;
    }
  }
  std::lock_guard<std::mutex> lock(discovery_mutex);
  ready_wait.reset();
  return Gate::Failed;
}

void report_failure(const std::string& reason) {
  game_client::log("STUDIO start failed: %s", reason.c_str());
  post_notice("The Asset/Animation Studio could not start: " + reason + ".");
}

void post_notice(const std::string& message) {
  std::lock_guard<std::mutex> lock(discovery_mutex);
  notice = message;
}

std::string take_notice() {
  std::lock_guard<std::mutex> lock(discovery_mutex);
  std::string out;
  out.swap(notice);
  return out;
}

namespace {

// Once per studio world: the player put in the middle, the clock set and the sky held (leave
// makes them due again).
bool staged = false;
bool clock_set = false;
bool sky_held = false;

}  // namespace

void stage_player(void* local_entity) {
  if (staged || !local_entity) {
    return;
  }
  staged = true;
  // As the script's SetWorldPos: the entity's world matrix (slot 32)
  // with a new translation, set through SetWorldTM (slot 30) for reason 0x400000.
  using game_client::slot;
  const float* current = slot<const float*(__fastcall*)(void*)>(local_entity, 32)(local_entity);
  if (!current) {
    game_client::log("STUDIO player has no world matrix");
    return;
  }
  float matrix[12];
  std::memcpy(matrix, current, sizeof(matrix));
  const float from[3] = {matrix[3], matrix[7], matrix[11]};
  matrix[3] = kStageX;
  matrix[7] = kStageY;
  matrix[11] = kStageZ;
  slot<void(__fastcall*)(void*, const float*, unsigned)>(local_entity, 30)(
      local_entity, matrix, game_client::kScriptSetWorldPosReason);
  game_client::log("STUDIO player staged at (%.1f %.1f %.1f) from (%.1f %.1f %.1f)", kStageX,
                   kStageY, kStageZ, from[0], from[1], from[2]);
}

void keep_light() {
  if (!clock_set) {
    kcd2s::integration::WorldTime noon;
    noon.day = kStudioDay;
    noon.hour = kStudioHour;
    noon.timeScale = 0.0f;
    clock_set = world::apply(noon);
    if (clock_set) {
      game_client::log("STUDIO clock at noon, stopped");
    }
  }
  if (!sky_held) {
    kcd2s::integration::WorldWeather sky;
    sky.preset = kStudioWeather;
    world::hold(sky);
    sky_held = true;
  }
}

void leave() {
  staged = false;
  clock_set = false;
  sky_held = false;
  floor::leave();
}

}  // namespace kcds::runtime::studio
