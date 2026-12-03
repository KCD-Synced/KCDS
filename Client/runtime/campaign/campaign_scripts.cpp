#include "campaign_scripts.hpp"

#include <cstdint>
#include <cstring>
#include <mutex>
#include <string_view>

#include "MinHook.h"
#include "script_blocks.hpp"

namespace kcds::runtime::campaign {
namespace {

// A module's path (a CryString, "brambora::Barbora::kutnohorsko::tarasMura"), as its constructor
// makes it.
constexpr std::size_t kModulePath = 136;
constexpr std::size_t kLongestPath = 512;

using ActivateModule = void(__fastcall*)(void* module);
ActivateModule original_activate = nullptr;
Logger log_line = nullptr;
std::mutex blocked_mutex;
std::vector<std::string> blocked;

std::string_view path_of(void* module) {
  const char* text = nullptr;
  std::memcpy(&text, static_cast<std::uint8_t*>(module) + kModulePath, sizeof(text));
  return text ? std::string_view(text, strnlen(text, kLongestPath)) : std::string_view();
}

// A blocked module is not activated, and with it none of the modules inside it: its scripts never
// run (triggers, cutscenes, dialogs and the quest itself).
void __fastcall activate(void* module) {
  if (module) {
    const std::string_view path = path_of(module);
    std::lock_guard<std::mutex> lock(blocked_mutex);
    if (const std::string* by = blocked_by(path, blocked)) {
      if (log_line) {
        log_line("CAMPAIGN the game's scripts %.*s not started (blockedScripts %s)",
                 int(path.size()), path.data(), by->c_str());
      }
      return;
    }
  }
  original_activate(module);
}

}  // namespace

bool install(void* activate_module, Logger logger) {
  log_line = logger;
  if (!activate_module) {
    return false;
  }
  return MH_CreateHook(activate_module, reinterpret_cast<void*>(activate),
                       reinterpret_cast<void**>(&original_activate)) == MH_OK &&
         MH_EnableHook(activate_module) == MH_OK;
}

void set_blocked(const std::vector<std::string>& paths) {
  std::lock_guard<std::mutex> lock(blocked_mutex);
  blocked = paths;
}

}  // namespace kcds::runtime::campaign
