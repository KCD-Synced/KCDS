#include "startup_tables.hpp"

#include "table_patch.hpp"
#include "tree_merge.hpp"

#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include "../files/stored_zip.hpp"
#include "../files/zip_read.hpp"
#include "../game_folder/game_folder.hpp"
#include "MinHook.h"

namespace kcds::runtime::startup_tables {
namespace {

// ICryPak OpenPacks (by byte offset in its vtable) and the flags the engine opens a mod's packs
// with (WHGame 1.5.5, as branding/runtime_branding.cpp mounts KCDS's own pack).
constexpr std::size_t kOpenPacksBound = 0x48;
constexpr unsigned kModPakFlags = 0x10400;
using OpenPacksBound = bool(__fastcall*)(void* pak, const char* binding_root, const char* wildcard,
                                         unsigned flags, void* full_paths);
constexpr std::size_t kLongestFolder = 64;
constexpr const wchar_t* kLastServer = L"last-server.txt";
constexpr const char* kRestartNotice =
    "This server has game data of its own (perks, items or clothing). Restart the game to have "
    "them.";

Logger log_line = nullptr;
Notify notify_player = nullptr;
std::mutex state_mutex;
// The server whose patches this start mounted, and those patches (game path, lower case -> text).
std::string mounted_server;
std::map<std::string, std::string> mounted_files;
// The server being joined, and whether the player was told to restart for it.
std::string current_server;
bool told = false;

std::string lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char c) { return char(std::tolower(c)); });
  return text;
}

// A game path in one form: forward slashes, lower case.
std::string normal_path(const std::string& path) {
  std::string out = lower(path);
  std::replace(out.begin(), out.end(), '\\', '/');
  return out;
}

std::filesystem::path base_folder() {
  wchar_t local[MAX_PATH] = {};
  const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
  if (length == 0 || length >= MAX_PATH) {
    return {};
  }
  return std::filesystem::path(local) / L"KCDS" / L"startup-tables";
}

std::string environment(const wchar_t* name) {
  wchar_t value[256] = {};
  const DWORD length = GetEnvironmentVariableW(name, value, 256);
  if (length == 0 || length >= 256) {
    return {};
  }
  std::string out;
  for (DWORD index = 0; index < length; ++index) {
    if (value[index] > 0x7F) {
      return {};
    }
    out += char(value[index]);
  }
  return out;
}

std::string read_text(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// Publish a complete file in one rename. A failed write or close leaves the previous
// version intact. A temporary file never matches the startup XML scan.
bool replace_file(const std::filesystem::path& file, const char* data, std::size_t size) {
  std::error_code error;
  std::filesystem::create_directories(file.parent_path(), error);
  if (error) {
    return false;
  }
  std::filesystem::path temporary = file;
  temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L"." +
               std::to_wstring(GetCurrentThreadId()) + L".tmp";
  std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
  if (!out) {
    return false;
  }
  out.write(data, static_cast<std::streamsize>(size));
  out.close();
  if (out && MoveFileExW(temporary.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING)) {
    return true;
  }
  std::filesystem::remove(temporary, error);
  return false;
}

bool keep_patch(const std::filesystem::path& file, const std::string& text) {
  std::error_code error;
  if (std::filesystem::file_size(file, error) == text.size() && !error && read_text(file) == text) {
    return true;
  }
  return replace_file(file, text.data(), text.size());
}

// The server this start is for: the launcher's join target, else the last server joined, else the
// launcher's configured server.
std::string start_server(const std::filesystem::path& base) {
  std::string folder = server_folder(environment(L"KCDS_JOIN_ADDRESS"));
  if (folder.empty()) {
    folder = server_folder(read_text(base / kLastServer));
  }
  if (folder.empty()) {
    folder = server_folder(environment(L"KCDS_SERVER_ADDRESS"));
  }
  return folder;
}

// A path as a narrow string CryPak opens (plain ASCII only), empty for another.
std::string narrow(const std::filesystem::path& path) {
  std::string out;
  for (const wchar_t c : path.wstring()) {
    if (c > 0x7F) {
      return {};
    }
    out += char(c);
  }
  return out;
}

// The game's own text of a table (its game path) from the game's Data/Tables.pak; nullopt when the
// pack or the table cannot be read.
std::optional<std::string> game_table(const std::string& game_path) {
  const std::filesystem::path root = game_folder::root();
  if (root.empty()) {
    return std::nullopt;
  }
  const std::filesystem::path pack = root / L"Data" / L"Tables.pak";
  std::ifstream in(pack, std::ios::binary);
  std::error_code error;
  const std::uint64_t size = std::filesystem::file_size(pack, error);
  if (!in || error) {
    return std::nullopt;
  }
  const files::ZipReadAt read = [&in](std::uint64_t offset, std::size_t length,
                                      std::vector<std::uint8_t>& out) {
    out.resize(length);
    in.clear();
    in.seekg(std::streamoff(offset));
    in.read(reinterpret_cast<char*>(out.data()), std::streamsize(length));
    return in.gcount() == std::streamsize(length);
  };
  const auto entries = files::zip_entries(read, size);
  if (!entries) {
    return std::nullopt;
  }
  const std::string wanted = normal_path(game_path);
  for (const files::ZipEntry& entry : *entries) {
    if (normal_path(entry.name) != wanted) {
      continue;
    }
    const auto bytes = files::zip_entry_bytes(read, entry);
    if (!bytes) {
      return std::nullopt;
    }
    return std::string(bytes->begin(), bytes->end());
  }
  return std::nullopt;
}

// A mod's patches of the clothing table (CharacterComponent__*.xml) merged into the game's own
// table, which the pack then holds in their place: the game would read each patch as trees of
// its own beside the table's (tree_merge.hpp). Patches it cannot merge stay as they are.
void merge_tree_tables(std::vector<std::pair<std::string, std::vector<std::uint8_t>>>& entries,
                       const char* folder) {
  std::vector<std::string> patches;
  for (const auto& [path, bytes] : entries) {
    if (is_tree_patch(path)) {
      patches.emplace_back(bytes.begin(), bytes.end());
    }
  }
  if (patches.empty()) {
    return;
  }
  const std::optional<std::string> table = game_table(kTreeTable);
  const std::optional<std::string> merged =
      table ? merge_tree_patches(*table, patches) : std::nullopt;
  if (log_line) {
    log_line("STARTUP TABLES %s: %zu clothing patch(es) %s", folder, patches.size(),
             !table    ? "left as they are: the game's CharacterComponent.xml was not read"
             : !merged ? "left as they are: they are not XML of the table's form"
                       : "merged into the game's CharacterComponent.xml");
  }
  if (!merged) {
    return;
  }
  entries.erase(std::remove_if(entries.begin(), entries.end(),
                               [](const auto& entry) { return is_tree_patch(entry.first); }),
                entries.end());
  entries.emplace_back(kTreeTable, std::vector<std::uint8_t>(merged->begin(), merged->end()));
}

// The game's table patch listing (a table's path, the list to fill, its mods): every
// table type has its own copy of the load (is one of about 80), and every copy lists the
// table's <Table>__*.xml patches here, through the game's CryPak. The game reads nearly all its
// tables before the engine mounts the mods' packs, so the pack is mounted at the
// first listing, through that CryPak (its global), bound where a mod's packs are.
using PatchList = std::intptr_t(__fastcall*)(void* table, void* list, void* mods);
PatchList original_patch_list = nullptr;
void* const* crypak_global = nullptr;
constexpr const char* kDataRoot = "data";

std::intptr_t __fastcall first_patch_list(void* table, void* list, void* mods) {
  if (crypak_global && *crypak_global) {
    mount(*crypak_global, kDataRoot, log_line);
  }
  // The table's path (a CryString), read before the listing takes it.
  const char* path = table ? *static_cast<const char* const*>(table) : nullptr;
  const std::string name = path ? lower(path) : std::string();
  const std::intptr_t result = original_patch_list(table, list, mods);
  // The patches of the perk, item and clothing tables as the game lists them (a std::set of
  // CryStrings: head node, size; a node's left +0, right +16, is-nil +25, value +32), in the log.
  const bool logged = name.find("rpg\\perk.xml") != std::string::npos ||
                      name.find("item\\item.xml") != std::string::npos ||
                      name.find("charactercomponent.xml") != std::string::npos;
  if (log_line && logged && list) {
    auto* head = *static_cast<std::uint8_t* const*>(list);
    const std::size_t size =
        *reinterpret_cast<const std::size_t*>(static_cast<std::uint8_t*>(list) + 8);
    std::string names;
    std::vector<std::uint8_t*> stack;
    std::uint8_t* node = head ? *reinterpret_cast<std::uint8_t**>(head + 8) : nullptr;
    while ((node && !node[25]) || !stack.empty()) {
      while (node && !node[25]) {
        stack.push_back(node);
        node = *reinterpret_cast<std::uint8_t**>(node);
      }
      node = stack.back();
      stack.pop_back();
      const char* text = *reinterpret_cast<const char* const*>(node + 32);
      names += text ? text : "?";
      names += ' ';
      node = *reinterpret_cast<std::uint8_t**>(node + 16);
    }
    log_line("STARTUP TABLES %s: %zu patch(es): %s", name.c_str(), size, names.c_str());
  }
  return result;
}

}  // namespace

void hook_table_loads(void* listing, void* const* crypak, Logger logger) {
  if (!log_line) {
    log_line = logger;
  }
  if (!listing || !crypak || original_patch_list) {
    return;
  }
  crypak_global = crypak;
  const bool hooked = MH_CreateHook(listing, reinterpret_cast<void*>(&first_patch_list),
                                    reinterpret_cast<void**>(&original_patch_list)) == MH_OK &&
                      MH_EnableHook(listing) == MH_OK;
  if (log_line) {
    log_line("STARTUP TABLES the game's table patch listing hooked=%u", unsigned(hooked));
  }
}

void install(Logger logger, Notify notify) {
  log_line = logger;
  notify_player = notify;
}

std::string server_folder(const std::string& address) {
  std::string out;
  for (const char raw : address) {
    const char c = char(std::tolower(static_cast<unsigned char>(raw)));
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-') {
      out += c;
    } else if (c == ':') {
      out += '_';
    } else if (c == '\r' || c == '\n' || c == ' ') {
      continue;
    } else {
      return {};
    }
  }
  if (out.size() > kLongestFolder || out.find("..") != std::string::npos) {
    return {};
  }
  return out;
}

void mount(void* pak, const char* binding_root, Logger logger) {
  if (!log_line) {
    log_line = logger;
  }
  // Once a start: at the game's first table load, else after the mods' packs.
  static bool attempted = false;
  if (attempted) {
    return;
  }
  attempted = true;
  const std::filesystem::path base = base_folder();
  if (!pak || !binding_root || base.empty()) {
    return;
  }
  const std::string folder = start_server(base);
  if (folder.empty()) {
    return;
  }
  const std::filesystem::path kept = base / folder;
  std::vector<std::pair<std::string, std::vector<std::uint8_t>>> entries;
  std::map<std::string, std::string> files;
  std::error_code error;
  for (const auto& entry : std::filesystem::recursive_directory_iterator(kept, error)) {
    if (!entry.is_regular_file(error)) {
      continue;
    }
    const std::string game_path =
        std::filesystem::relative(entry.path(), kept, error).generic_string();
    if (error || !is_table_patch(game_path)) {
      continue;
    }
    const std::string text = read_text(entry.path());
    entries.emplace_back(game_path, std::vector<std::uint8_t>(text.begin(), text.end()));
    files[normal_path(game_path)] = text;
  }
  if (entries.empty()) {
    return;
  }
  std::sort(entries.begin(), entries.end(), [](const auto& left, const auto& right) {
    return normal_path(left.first) < normal_path(right.first);
  });
  merge_tree_tables(entries, folder.c_str());
  const std::filesystem::path pack = base / (folder + ".pak");
  {
    const std::vector<std::uint8_t> bytes = files::stored_zip_entries(entries);
    if (!replace_file(pack, reinterpret_cast<const char*>(bytes.data()), bytes.size())) {
      if (log_line) {
        log_line("STARTUP TABLES %s: could not write the startup pack", folder.c_str());
      }
      return;
    }
  }
  const std::string pack_path = narrow(pack);
  const auto open_packs = reinterpret_cast<OpenPacksBound>(
      (*reinterpret_cast<void***>(pak))[kOpenPacksBound / sizeof(void*)]);
  const bool opened =
      !pack_path.empty() && open_packs(pak, binding_root, pack_path.c_str(), kModPakFlags, nullptr);
  if (opened) {
    std::lock_guard<std::mutex> lock(state_mutex);
    mounted_server = folder;
    mounted_files = std::move(files);
  }
  if (log_line) {
    log_line("STARTUP TABLES %s: %zu table patch(es) %s from %s at %s", folder.c_str(),
             entries.size(), opened ? "mounted" : "NOT mounted", pack_path.c_str(), binding_root);
  }
}

void joining(const std::string& address) {
  const std::string folder = server_folder(address);
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    current_server = folder;
    told = false;
  }
  const std::filesystem::path base = base_folder();
  if (folder.empty() || base.empty()) {
    return;
  }
  if (!replace_file(base / kLastServer, address.data(), address.size()) && log_line) {
    log_line("STARTUP TABLES could not save the last server");
  }
}

bool keep(const std::string& path, const std::string& text) {
  if (!is_table_patch(path)) {
    return false;
  }
  std::string folder;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    folder = current_server;
  }
  const std::filesystem::path base = base_folder();
  const std::string normalized = normal_path(path);
  if (folder.empty() || base.empty() || !keep_patch(base / folder / normalized, text)) {
    if (log_line) {
      log_line("STARTUP TABLES %s: could not save %s", folder.c_str(), path.c_str());
    }
    // The caller still needs to know this is a startup patch, even when storage failed.
    return true;
  }
  bool loaded = false;
  bool tell = false;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    const auto mounted = mounted_files.find(normalized);
    loaded = mounted_server == folder && mounted != mounted_files.end() && mounted->second == text;
    tell = current_server == folder && !loaded && !told;
    if (tell) {
      told = true;
    }
  }
  if (log_line) {
    log_line("STARTUP TABLES %s: %s kept, %s", folder.c_str(), path.c_str(),
             loaded ? "loaded at this start" : "for the next start");
  }
  if (tell && notify_player) {
    notify_player(kRestartNotice);
  }
  return true;
}

}  // namespace kcds::runtime::startup_tables
