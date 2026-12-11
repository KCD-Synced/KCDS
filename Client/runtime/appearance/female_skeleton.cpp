#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "female_skeleton.hpp"

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "../files/stored_zip.hpp"
#include "animation_events.hpp"

namespace kcds::runtime::appearance::female_skeleton {
namespace {

// The game's skeletons, and the player woman's copy next to the female one.
constexpr char kFolder[] = "Objects/characters/humans/female/skeleton/";
constexpr char kFemaleChr[] = "Objects/characters/humans/female/skeleton/female.chr";
constexpr char kFemaleCdf[] = "Objects/characters/humans/female/skeleton/female.cdf";
constexpr char kFemaleParams[] = "Objects/characters/humans/female/skeleton/female.chrparams";
constexpr char kMaleParams[] = "Objects/characters/humans/male/skeleton/male.chrparams";
constexpr char kPlayerName[] = "kcds_player_female";
constexpr char kAnimationListStart[] = "<AnimationList>";
constexpr char kAnimationListEnd[] = "</AnimationList>";
constexpr char kFemaleClips[] =
    "<Animation name=\"$TracksDatabase\" path=\"Animations\\humans\\female\\*.dba\" />"
    "<Animation name=\"#filepath\" path=\"Animations\\humans\\female\"/>"
    "<Animation name=\"*\" path=\"*\\*.caf\"/>";
// The animation events (a clip's spawnitem, its sounds, its footsteps) of the male and the female
// clips; a skeleton reads those of one file, its $AnimEventDatabase (animation_events.hpp).
constexpr char kMaleEvents[] = "Animations/humans/male/male.animevents";
constexpr char kFemaleEvents[] = "Animations/humans/female/female.animevents";
constexpr char kEventDatabase[] = "\"$AnimEventDatabase\"";
constexpr wchar_t kPackFolder[] = L"kcds-characters";
constexpr wchar_t kPackName[] = L"female-skeleton.pak";
constexpr std::size_t kMaxFileBytes = 64 * 1024 * 1024;

// ICryPak: +288 FOpen(path, mode, flags), +304 FReadRaw(data, 1, count, file), +368 FGetSize(file),
// +440 FClose(file) (native_ui reads the game's movies the same way), +0x48 OpenPacks(binding
// root, wildcard, flags, full paths) with the mod packs' flags (runtime_branding.cpp).
constexpr std::size_t kPakOpen = 288;
constexpr std::size_t kPakRead = 304;
constexpr std::size_t kPakSize = 368;
constexpr std::size_t kPakClose = 440;
constexpr std::size_t kPakOpenPacks = 0x48;
constexpr unsigned kModPakFlags = 0x10400;

using PakOpen = void*(__fastcall*)(void* pak, const char* path, const char* mode, unsigned flags);
using PakRead = std::size_t(__fastcall*)(void* pak, void* data, std::size_t size, std::size_t count,
                                         void* file);
using PakSize = std::size_t(__fastcall*)(void* pak, void* file);
using PakClose = int(__fastcall*)(void* pak, void* file);
using OpenPacks = bool(__fastcall*)(void* pak, const char* binding_root, const char* wildcard,
                                    unsigned flags, void* full_paths);

template <class Fn>
Fn slot(void* object, std::size_t offset) {
  return reinterpret_cast<Fn>((*reinterpret_cast<void***>(object))[offset / sizeof(void*)]);
}

bool read_game_file(void* pak, const char* path, std::string& out) {
  void* file = slot<PakOpen>(pak, kPakOpen)(pak, path, "rb", 0);
  if (!file) {
    return false;
  }
  const std::size_t size = slot<PakSize>(pak, kPakSize)(pak, file);
  bool done = false;
  if (size > 0 && size <= kMaxFileBytes) {
    out.resize(size);
    done = slot<PakRead>(pak, kPakRead)(pak, out.data(), 1, size, file) == size;
  }
  slot<PakClose>(pak, kPakClose)(pak, file);
  return done;
}

// The female parameters with the skeleton's root under the male name (with_male_root renames it in
// the skeleton): the look and aim IK name it as their reference joint ("Human_Female"), and a
// joint the skeleton does not have disables them (CryAnimation: Look-Poses disabled). A player
// woman's head did not follow where she looked, on her screen or on others', and her bow's aim
// had no aim poses.
std::string with_male_root_joint(std::string params) {
  const std::string female = "\"Human_Female\"";
  const std::string male = "\"Human_Male\"";
  for (std::size_t at = params.find(female); at != std::string::npos;
       at = params.find(female, at + male.size())) {
    params.replace(at, female.size(), male);
  }
  return params;
}

// The female skeleton's parameters (its IK, its limbs) with the male skeleton's animation list in
// place of its own; "" when either has no animation list.
std::string with_male_list(const std::string& female, const std::string& male) {
  const std::size_t female_start = female.find(kAnimationListStart);
  const std::size_t female_end = female.find(kAnimationListEnd);
  const std::size_t male_start = male.find(kAnimationListStart);
  const std::size_t male_end = male.find(kAnimationListEnd);
  if (female_start == std::string::npos || female_end == std::string::npos ||
      male_start == std::string::npos || male_end == std::string::npos ||
      female_end < female_start || male_end < male_start) {
    return {};
  }
  // After the male list, the female clips: the fragments only the game's women have.
  return with_male_root_joint(female.substr(0, female_start)) +
         male.substr(male_start, male_end - male_start) + kFemaleClips +
         with_male_root_joint(female.substr(female_end));
}

// The female skeleton with the male one's root joint name; "" when it has no such root. The male
// blend spaces give their examples no parameters: the engine reads them from each clip's root
// track, found by the skeleton's root name. Under "Human_Female" it found none in the male clips,
// every example counted as standing still, and a woman walking straight ahead played the sidestep
// (legs 90 degrees off, the same motion parameters as a man's). The name's field has a fixed
// size.
std::string with_male_root(const std::string& chr) {
  const std::string female("Human_Female\0", 13);
  const std::size_t at = chr.find(female);
  if (at == std::string::npos || chr.find(female, at + 1) != std::string::npos) {
    return {};
  }
  std::string patched = chr;
  patched.replace(at, female.size(), std::string("Human_Male\0\0\0", 13));
  return patched;
}

// The female character definition with the player's copy of the skeleton as its model; "" when it
// names no female.chr.
std::string with_player_model(const std::string& cdf) {
  std::string lower = cdf;
  for (char& c : lower) {
    if (c >= 'A' && c <= 'Z') {
      c = char(c - 'A' + 'a');
    }
  }
  const std::string model = "female/skeleton/female.chr";
  const std::size_t at = lower.find(model);
  if (at == std::string::npos) {
    return {};
  }
  std::string patched = cdf;
  patched.replace(at, model.size(), std::string("female/skeleton/") + kPlayerName + ".chr");
  return patched;
}

// The parameters with their event database at `path`; "" when they name none.
std::string with_event_database(const std::string& params, const std::string& path) {
  const std::size_t name = params.find(kEventDatabase);
  if (name == std::string::npos) {
    return {};
  }
  const std::size_t key = params.find("path=\"", name);
  const std::size_t element_end = params.find('>', name);
  if (key == std::string::npos || key > element_end) {
    return {};
  }
  const std::size_t value = key + std::strlen("path=\"");
  const std::size_t value_end = params.find('"', value);
  if (value_end == std::string::npos || value_end > element_end) {
    return {};
  }
  std::string patched = params;
  patched.replace(value, value_end - value, path);
  return patched;
}

std::vector<std::uint8_t> bytes_of(const std::string& text) {
  return std::vector<std::uint8_t>(text.begin(), text.end());
}

// Whether the file at `path` holds exactly `bytes`.
bool holds(const std::wstring& path, const std::vector<std::uint8_t>& bytes) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return false;
  }
  std::vector<std::uint8_t> existing((std::istreambuf_iterator<char>(in)),
                                     std::istreambuf_iterator<char>());
  return existing == bytes;
}

bool write_file(const std::wstring& path, const std::vector<std::uint8_t>& bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  return static_cast<bool>(out);
}

// %TEMP%\kcds-characters\female-skeleton.pak in UTF-8 for CryPak; "" when it cannot be written.
// Another game on this machine may have it mounted already: the same pack is used as it is, and
// one that differs (another game version's) leaves this game a pack named after its process.
std::string write_pack(const std::vector<std::uint8_t>& bytes) {
  wchar_t temp[MAX_PATH];
  const DWORD length = GetTempPathW(MAX_PATH, temp);
  if (length == 0 || length >= MAX_PATH) {
    return {};
  }
  std::wstring folder = std::wstring(temp) + kPackFolder;
  CreateDirectoryW(folder.c_str(), nullptr);
  std::wstring path = folder + L"\\" + kPackName;
  if (!holds(path, bytes) && !write_file(path, bytes)) {
    path = folder + L"\\female-skeleton-" + std::to_wstring(GetCurrentProcessId()) + L".pak";
    if (!write_file(path, bytes)) {
      return {};
    }
  }
  const int size = WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, nullptr, 0, nullptr, nullptr);
  if (size <= 1) {
    return {};
  }
  std::string utf8(std::size_t(size - 1), '\0');
  WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, utf8.data(), size, nullptr, nullptr);
  return utf8;
}

// The hand cues the male clips borrow, read at mount.
std::map<std::string, std::vector<animation_events::LentCue>> lent;

}  // namespace

bool mount(void* pak, const char* binding_root, Logger logger) {
  if (!pak || !binding_root) {
    return false;
  }
  std::string chr;
  std::string cdf;
  std::string female_params;
  std::string male_params;
  if (!read_game_file(pak, kFemaleChr, chr) || !read_game_file(pak, kFemaleCdf, cdf) ||
      !read_game_file(pak, kFemaleParams, female_params) ||
      !read_game_file(pak, kMaleParams, male_params)) {
    if (logger) {
      logger("APPEARANCE female skeleton: the game's skeleton files are not readable");
    }
    return false;
  }
  std::string params = with_male_list(female_params, male_params);
  const std::string player_cdf = with_player_model(cdf);
  const std::string player_chr = with_male_root(chr);
  if (params.empty() || player_cdf.empty() || player_chr.empty()) {
    if (logger) {
      logger("APPEARANCE female skeleton: the game's skeleton files are not as expected");
    }
    return false;
  }
  const std::string base = std::string(kFolder) + kPlayerName;
  std::vector<std::pair<std::string, std::vector<std::uint8_t>>> entries = {
      {base + ".chr", bytes_of(player_chr)},
      {base + ".cdf", bytes_of(player_cdf)},
  };
  // Both clip sets' events, in a file of the pack the parameters name; the male events alone
  // when the game's files are not as expected.
  std::string male_events;
  std::string female_events;
  std::string events;
  if (read_game_file(pak, kMaleEvents, male_events) &&
      read_game_file(pak, kFemaleEvents, female_events)) {
    events = animation_events::merged(male_events, female_events);
    lent = animation_events::lent_cues(male_events, female_events);
  }
  const std::string events_params =
      events.empty() ? std::string() : with_event_database(params, base + ".animevents");
  if (!events_params.empty()) {
    params = events_params;
    entries.push_back({base + ".animevents", bytes_of(events)});
  }
  if (logger) {
    logger("APPEARANCE female skeleton: animation events %s; %zu male clips borrow hand cues",
           events_params.empty() ? "of the male clips only" : "of the male and female clips",
           lent.size());
  }
  entries.push_back({base + ".chrparams", bytes_of(params)});
  const std::vector<std::uint8_t> pack = files::stored_zip_entries(entries);
  const std::string path = write_pack(pack);
  if (path.empty()) {
    if (logger) {
      logger("APPEARANCE female skeleton: the pack could not be written");
    }
    return false;
  }
  const bool opened =
      slot<OpenPacks>(pak, kPakOpenPacks)(pak, binding_root, path.c_str(), kModPakFlags, nullptr);
  if (logger) {
    logger("APPEARANCE female skeleton: the player's skeleton %s (%s)",
           opened ? "mounted" : "not mounted", path.c_str());
  }
  return opened;
}

const std::map<std::string, std::vector<animation_events::LentCue>>& lent_cues() {
  return lent;
}

}  // namespace kcds::runtime::appearance::female_skeleton
