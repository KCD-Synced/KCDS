// Winsock before Windows.h (see client_internal.hpp): the game's console slot.
#include "../../core/client_internal.hpp"

#include "../../core/natives.hpp"
#include "cut_quality.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <string>

namespace kcds::runtime::appearance::cut {
namespace {

using game_client::slot;

std::filesystem::path setting_path() {
  const char* base = std::getenv("LOCALAPPDATA");
  if (!base || !*base) {
    return {};
  }
  return std::filesystem::path(base) / "KCDS" / "model-cuts.json";
}

Quality read_choice() {
  const auto path = setting_path();
  if (path.empty()) {
    return Quality::Auto;
  }
  std::ifstream file(path);
  char start = 0;
  char colon = 0;
  std::string key;
  int choice = 0;
  file >> start >> std::quoted(key) >> colon >> choice;
  const bool known =
      file && key == "quality" && choice >= int(Quality::Auto) && choice <= int(Quality::Low);
  return known ? Quality(choice) : Quality::Auto;
}

Quality& chosen() {
  static Quality value = read_choice();
  return value;
}

// IConsole GetCVar (slot 23), ICVar GetIVal (slot 2).
Quality games_own() {
  using GetCVar = void*(__fastcall*)(void* console, const char* name);
  using GetInt = int(__fastcall*)(void* variable);
  void* console = game_client::console_slot ? *game_client::console_slot : nullptr;
  void* detail = console ? slot<GetCVar>(console, 23)(console, "sys_spec_Characters") : nullptr;
  return detail ? quality_for(slot<GetInt>(detail, 2)(detail)) : Quality::High;
}

}  // namespace

Quality chosen_quality() {
  return chosen();
}

Quality quality() {
  return chosen() == Quality::Auto ? games_own() : chosen();
}

void choose_quality(Quality value) {
  chosen() = value;
  const auto path = setting_path();
  if (path.empty()) {
    return;
  }
  std::error_code error;
  std::filesystem::create_directories(path.parent_path(), error);
  std::ofstream file(path);
  file << "{\"quality\": " << int(value) << "}\n";
}

}  // namespace kcds::runtime::appearance::cut
