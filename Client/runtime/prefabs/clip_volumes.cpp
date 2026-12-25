// Winsock before Windows.h (see client_internal.hpp).
#include "../core/client_internal.hpp"

#include "clip_volumes.hpp"

#include <Windows.h>

#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>

#include "../assets/memory_paks.hpp"
#include "../branding/runtime_branding.hpp"
#include "../core/client_state.hpp"
#include "../core/natives.hpp"
#include "../files/stored_zip.hpp"
#include "../level/level_edits.hpp"
#include "../lights/lights.hpp"
#include "../props/prop_entity.hpp"
#include "clip_volume_file.hpp"

namespace kcds::runtime::prefabs::clip_volumes {
namespace {

using kcds::game_client::slot;
namespace file = clip_volume_file;

// IXmlNode: Release (4), getAttr (33), getChildCount (44), getChild (45).
constexpr std::size_t kXmlRelease = 4;
constexpr std::size_t kXmlGetAttr = 33;
constexpr std::size_t kXmlChildCount = 44;
constexpr std::size_t kXmlGetChild = 45;
using XmlRelease = void(__fastcall*)(void* node);
using XmlGetAttr = const char*(__fastcall*)(void* node, const char* key);
using XmlChildCount = int(__fastcall*)(void* node);
using XmlGetChild = void**(__fastcall*)(void* node, void** out, int index);

// CEntity: GetName (18), GetWorldTM (32: a 3x4 matrix by rows), IsHidden (64), GetProxy (74),
// CreateProxy (76: the new proxy in a shared_ptr written to its first argument).
constexpr std::size_t kEntityGetName = 18;
constexpr std::size_t kEntityWorldTm = 32;
constexpr std::size_t kEntityGetProxy = 74;
constexpr std::size_t kEntityCreateProxy = 76;
constexpr int kClipVolumeProxy = 15;
using GetName = const char*(__fastcall*)(void* entity);
using GetWorldTm = const float*(__fastcall*)(void* entity);
using GetProxy = void*(__fastcall*)(void* entity, int type);
struct SharedProxy {
  void* pointer = nullptr;
  void* control = nullptr;
};
using CreateProxy = SharedProxy*(__fastcall*)(void* entity, SharedProxy* out, int type);

// CClipVolumeProxy: Init (8: proxy, entity, spawn params; none of them read but the entity node at
// + 0x78), SerializeXML (13: proxy, node, loading); its entity at + 0x28, the engine's volume at
// + 0x30, the render mesh at + 0x38 and the tree at + 0x40.
constexpr char kClipVolumeProxyClass[] = ".?AVCClipVolumeProxy@@";
constexpr std::size_t kProxyInit = 8;
constexpr std::size_t kProxySerializeXml = 13;
constexpr std::size_t kProxyEntity = 0x28;
constexpr std::size_t kProxyMesh = 0x38;
constexpr std::size_t kProxyTree = 0x40;
constexpr std::size_t kSpawnParamsSize = 0x200;
using ProxyInit = bool(__fastcall*)(void* proxy, void* entity, void* params);
using ProxySerializeXml = void(__fastcall*)(void* proxy, void** node, bool loading);
// The flags a level's export gives its clip volumes.
constexpr char kVolumeFlags[] = "68";

// ISystem from the services (+ 8, slot 19), its LoadXmlFromBuffer (slot 130).
constexpr std::size_t kServicesSystemHolder = 8;
constexpr std::size_t kHolderGetSystem = 19;
constexpr std::size_t kSystemLoadXml = 130;
using GetSystem = void*(__fastcall*)(void* holder);
using LoadXml = void**(__fastcall*)(void* system, void** out, const char* buffer,
                                    std::size_t length, bool reuse_strings, bool quiet);

// I3DEngine GetLevelFilePath (slot 140: the level's folder in front of a file name).
constexpr std::size_t kEngineLevelFilePath = 140;
using LevelFilePath = const char*(__fastcall*)(void* engine, const char* file);

// ICryPak: AdjustFileName (1), OpenPack (6), FOpen (36), FReadRaw (38), FGetSize (46),
// FClose (55); OpenPack's flags as OpenCachePak passes them.
constexpr std::size_t kPakAdjust = 1;
constexpr std::size_t kPakOpenPack = 6;
constexpr std::size_t kPakOpen = 36;
constexpr std::size_t kPakRead = 38;
constexpr std::size_t kPakSize = 46;
constexpr std::size_t kPakClose = 55;
constexpr unsigned kOpenPackFlags = 268502020;
constexpr std::size_t kMostFileBytes = 16u << 20;
using PakAdjust = const char*(__fastcall*)(void* pak, const char* path, char* out, unsigned flags);
using OpenPack = bool(__fastcall*)(void* pak, const char* binding_root, const char* name,
                                   unsigned flags, void* memory, void* out);
using PakFileOpen = void*(__fastcall*)(void* pak, const char* path, const char* mode,
                                       unsigned flags);
using PakRead = std::size_t(__fastcall*)(void* pak, void* data, std::size_t size, std::size_t count,
                                         void* file);
using PakSize = std::size_t(__fastcall*)(void* pak, void* file);
using PakClose = int(__fastcall*)(void* pak, void* file);

// IConsole GetCVar (23); ICVar GetFVal (4), Set(const char*) (9).
constexpr std::size_t kConsoleGetCVar = 23;
constexpr std::size_t kCVarGetFloat = 4;
constexpr std::size_t kCVarSetText = 9;
using GetCVar = void*(__fastcall*)(void* console, const char* name);
using CVarGetFloat = float(__fastcall*)(void* variable);
using CVarSetText = void(__fastcall*)(void* variable, const char* value);
constexpr const char* kIndoorSky = "e_svoTI_IndoorSkyMultiplier";
constexpr const char* kIndoorSun = "e_svoTI_IndoorSunMultiplier";
// In a placed room: the level's voxels have no walls there, so the sky and the sun reach it
// through them; without their light it looks as the level's own rooms do (the lamps and the
// windows light it).
constexpr const char* kPlacedSky = "0.05";
constexpr const char* kPlacedSun = "0.15";
// The game fades the indoor multipliers in and out over these (seconds). A level house's walls
// darken its rooms by themselves already, the fade only finishes it; a placed room is dark only by
// the multipliers, so it fades this fast while the camera is in one and just after it left.
constexpr const char* kFadeIn = "e_svoTI_IndoorFadeInTime";
constexpr const char* kFadeOut = "e_svoTI_IndoorFadeOutTime";
constexpr const char* kPlacedFade = "0.25";
constexpr ULONGLONG kFadeKeptMs = 2000;

// A render node keeps the clip volume it stood in when it last moved, so once a placed house's
// volumes stand its own lights, reflex lights, environment probes and fog (by name) are put a
// centimetre up and back, and so are the lights KCDS shows within this many metres (the lamps a
// script or a World Architect export placed in it).
constexpr const char* kMovedAgain[] = {"envprobe", "fog", "light", "rl_"};
constexpr float kMoveAgainRadius = 25.0f;
constexpr float kNudge = 0.01f;

Logger log_line = nullptr;

struct Volume {
  std::shared_ptr<const std::vector<file::Node>> tree;
  // World to the volume's frame: the inverse of its entity's world matrix.
  float to_local[12] = {};
};
std::map<std::string, std::vector<Volume>> placed;

struct Built {
  std::string path;  // as GeometryFileName has it: "%level%/kcds_clipvolumes/<n>/<file>"
  std::shared_ptr<const std::vector<file::Node>> tree;
};
// By the level's folder and the model's path.
std::map<std::string, Built> built;
int mounts = 0;

bool dimmed = false;
std::string sky_before;
std::string sun_before;
// The game's fade times while the placed ones are set (fast), and when to put them back (0: now
// on, or not set).
bool fast_fade = false;
std::string fade_in_before;
std::string fade_out_before;
ULONGLONG fade_back_at = 0;

const char* rtti_name(void* object) {
  void** vtable = *static_cast<void***>(object);
  const auto* locator = static_cast<const std::uint8_t*>(vtable[-1]);
  if (!locator) {
    return "";
  }
  std::uint32_t descriptor = 0;
  std::memcpy(&descriptor, locator + 12, sizeof(descriptor));
  const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"WHGame.dll"));
  return reinterpret_cast<const char*>(base + descriptor + 16);
}

std::string lower(std::string text) {
  for (char& c : text) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return text;
}

bool read_game_file(const std::string& path, std::vector<std::uint8_t>& out) {
  void* pak = branding::game_pak();
  if (!pak) {
    return false;
  }
  void* handle = slot<PakFileOpen>(pak, kPakOpen)(pak, path.c_str(), "rb", 0);
  if (!handle) {
    return false;
  }
  const std::size_t size = slot<PakSize>(pak, kPakSize)(pak, handle);
  bool done = false;
  if (size > 0 && size <= kMostFileBytes) {
    out.resize(size);
    done = slot<PakRead>(pak, kPakRead)(pak, out.data(), 1, size, handle) == size;
  }
  slot<PakClose>(pak, kPakClose)(pak, handle);
  return done;
}

std::string level_folder() {
  void* engine = kcds::game_client::engine_3d_slot ? *kcds::game_client::engine_3d_slot : nullptr;
  const char* folder =
      engine ? slot<LevelFilePath>(engine, kEngineLevelFilePath)(engine, "") : nullptr;
  return folder ? std::string(folder) : std::string();
}

// The volume file of a template's model, made and served once per level: its GeometryFileName,
// empty when it cannot be made.
const Built* volume_for(const std::string& model) {
  const std::string folder = level_folder();
  if (folder.empty() || model.empty()) {
    return nullptr;
  }
  const std::string key = lower(folder) + "|" + lower(model);
  if (const auto found = built.find(key); found != built.end()) {
    return found->second.path.empty() ? nullptr : &found->second;
  }
  Built& made = built[key];
  std::vector<std::uint8_t> model_file;
  std::vector<std::uint8_t> mesh_file;
  if (!read_game_file(model, model_file)) {
    if (log_line) {
      log_line("CLIP VOLUMES %s: no model file", model.c_str());
    }
    return nullptr;
  }
  // The mesh is in the .cgfm beside the model; an older model holds it itself.
  if (!read_game_file(model + "m", mesh_file)) {
    mesh_file = model_file;
  }
  file::Mesh mesh;
  if (!file::read_mesh(mesh_file, mesh)) {
    if (log_line) {
      log_line("CLIP VOLUMES %s: no mesh in it", model.c_str());
    }
    return nullptr;
  }
  auto tree = std::make_shared<const std::vector<file::Node>>(file::build_tree(mesh));
  const auto bytes = file::volume_file(mesh_file, model_file, *tree);
  if (tree->empty() || bytes.empty()) {
    return nullptr;
  }
  void* pak = branding::game_pak();
  if (!pak || !assets::memory_paks::available()) {
    return nullptr;
  }
  const std::size_t slash = model.find_last_of("/\\");
  const std::string name = slash == std::string::npos ? model : model.substr(slash + 1);
  const std::string number = std::to_string(++mounts);
  const std::string relative = "kcds_clipvolumes/" + number + "/";
  const std::string pack = assets::memory_paks::provide_virtual(
      "kcds_clipvolume_" + number, files::stored_zip(lower(name), bytes));
  char resolved[2048] = {};
  const char* adjusted =
      slot<PakAdjust>(pak, kPakAdjust)(pak, (folder + relative).c_str(), resolved, 0);
  std::string binding = adjusted ? adjusted : "";
  if (!binding.empty() && binding.back() != '\\' && binding.back() != '/') {
    binding += '\\';
  }
  if (pack.empty() || binding.empty() ||
      !slot<OpenPack>(pak, kPakOpenPack)(pak, binding.c_str(), pack.c_str(), kOpenPackFlags,
                                         nullptr, nullptr)) {
    if (log_line) {
      log_line("CLIP VOLUMES %s: its pak did not open", model.c_str());
    }
    return nullptr;
  }
  made.path = "%level%/" + relative + lower(name);
  made.tree = std::move(tree);
  if (log_line) {
    log_line("CLIP VOLUMES %s: %zu planes, served as %s", model.c_str(), made.tree->size(),
             made.path.c_str());
  }
  return &made;
}

void* load_xml(const std::string& text) {
  void* services = kcds::game_client::get_services ? kcds::game_client::get_services() : nullptr;
  void* holder =
      services
          ? *reinterpret_cast<void**>(static_cast<std::uint8_t*>(services) + kServicesSystemHolder)
          : nullptr;
  void* system = holder ? slot<GetSystem>(holder, kHolderGetSystem)(holder) : nullptr;
  if (!system) {
    return nullptr;
  }
  void* root = nullptr;
  slot<LoadXml>(system, kSystemLoadXml)(system, &root, text.data(), text.size(), false, true);
  return root;
}

// std::_Ref_count_base: _Destroy (slot 0), _Delete_this (slot 1), the counts at + 8 and + 12.
void release(SharedProxy& shared) {
  if (!shared.control) {
    return;
  }
  auto* counts = reinterpret_cast<volatile long*>(static_cast<std::uint8_t*>(shared.control) + 8);
  if (InterlockedDecrement(&counts[0]) == 0) {
    slot<void(__fastcall*)(void*)>(shared.control, 0)(shared.control);
    if (InterlockedDecrement(&counts[1]) == 0) {
      slot<void(__fastcall*)(void*)>(shared.control, 1)(shared.control);
    }
  }
  shared = {};
}

// The entity's clip volume proxy, made and initialised when it has none.
void* proxy_of(void* entity) {
  void* proxy = slot<GetProxy>(entity, kEntityGetProxy)(entity, kClipVolumeProxy);
  if (!proxy) {
    SharedProxy made;
    slot<CreateProxy>(entity, kEntityCreateProxy)(entity, &made, kClipVolumeProxy);
    release(made);
    proxy = slot<GetProxy>(entity, kEntityGetProxy)(entity, kClipVolumeProxy);
  }
  if (!proxy || std::strcmp(rtti_name(proxy), kClipVolumeProxyClass) != 0) {
    return nullptr;
  }
  if (!*reinterpret_cast<void**>(static_cast<std::uint8_t*>(proxy) + kProxyEntity)) {
    alignas(16) std::uint8_t params[kSpawnParamsSize] = {};
    slot<ProxyInit>(proxy, kProxyInit)(proxy, entity, params);
  }
  return proxy;
}

// The inverse of a rigid world matrix (3x4 by rows, its scale kept).
void invert(const float m[12], float out[12]) {
  const float a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9],
              i = m[10];
  const float determinant = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
  const float scale = determinant != 0.0f ? 1.0f / determinant : 0.0f;
  const float inverse[9] = {
      (e * i - f * h) * scale, (c * h - b * i) * scale, (b * f - c * e) * scale,
      (f * g - d * i) * scale, (a * i - c * g) * scale, (c * d - a * f) * scale,
      (d * h - e * g) * scale, (b * g - a * h) * scale, (a * e - b * d) * scale};
  for (int row = 0; row < 3; ++row) {
    out[row * 4 + 0] = inverse[row * 3 + 0];
    out[row * 4 + 1] = inverse[row * 3 + 1];
    out[row * 4 + 2] = inverse[row * 3 + 2];
    out[row * 4 + 3] =
        -(inverse[row * 3 + 0] * m[3] + inverse[row * 3 + 1] * m[7] + inverse[row * 3 + 2] * m[11]);
  }
}

bool moved_again(const char* entity_name) {
  const std::string name = lower(entity_name ? entity_name : "");
  for (const char* prefix : kMovedAgain) {
    if (name.rfind(prefix, 0) == 0) {
      return true;
    }
  }
  return false;
}

std::map<std::string, std::string> volume_models(void* objects) {
  std::map<std::string, std::string> models;
  if (!objects) {
    return models;
  }
  const int count = slot<XmlChildCount>(objects, kXmlChildCount)(objects);
  const auto get_child = slot<XmlGetChild>(objects, kXmlGetChild);
  for (int index = 0; index < count; ++index) {
    void* child = nullptr;
    get_child(objects, &child, index);
    if (!child) {
      continue;
    }
    const auto attr = slot<XmlGetAttr>(child, kXmlGetAttr);
    const char* type = attr(child, "Type");
    const char* name = attr(child, "Name");
    const char* model = attr(child, "SourceGeometry");
    if (type && std::strcmp(type, "ClipVolume") == 0 && name && *name && model && *model) {
      models[name] = model;
    }
    slot<XmlRelease>(child, kXmlRelease)(child);
  }
  return models;
}

void set_text(const char* name, const std::string& value) {
  void* console = kcds::game_client::console_slot ? *kcds::game_client::console_slot : nullptr;
  void* variable = console ? slot<GetCVar>(console, kConsoleGetCVar)(console, name) : nullptr;
  if (variable) {
    slot<CVarSetText>(variable, kCVarSetText)(variable, value.c_str());
  }
}

std::string get_text(const char* name) {
  void* console = kcds::game_client::console_slot ? *kcds::game_client::console_slot : nullptr;
  void* variable = console ? slot<GetCVar>(console, kConsoleGetCVar)(console, name) : nullptr;
  if (!variable) {
    return {};
  }
  char text[32] = {};
  std::snprintf(text, sizeof(text), "%g", slot<CVarGetFloat>(variable, kCVarGetFloat)(variable));
  return text;
}

void fade(bool fast) {
  if (fast == fast_fade) {
    return;
  }
  if (fast) {
    fade_in_before = get_text(kFadeIn);
    fade_out_before = get_text(kFadeOut);
    if (fade_in_before.empty() || fade_out_before.empty()) {
      return;
    }
    set_text(kFadeIn, kPlacedFade);
    set_text(kFadeOut, kPlacedFade);
  } else {
    set_text(kFadeIn, fade_in_before);
    set_text(kFadeOut, fade_out_before);
  }
  fast_fade = fast;
}

void dim(bool on) {
  if (on) {
    fade(true);
    fade_back_at = 0;
  } else if (dimmed) {
    fade_back_at = GetTickCount64() + kFadeKeptMs;
  } else if (fade_back_at != 0 && GetTickCount64() >= fade_back_at) {
    fade(false);
    fade_back_at = 0;
  }
  if (on == dimmed) {
    return;
  }
  if (on) {
    sky_before = get_text(kIndoorSky);
    sun_before = get_text(kIndoorSun);
    if (sky_before.empty() || sun_before.empty()) {
      return;
    }
    set_text(kIndoorSky, kPlacedSky);
    set_text(kIndoorSun, kPlacedSun);
  } else {
    set_text(kIndoorSky, sky_before);
    set_text(kIndoorSun, sun_before);
  }
  dimmed = on;
  if (log_line) {
    log_line("CLIP VOLUMES camera %s a placed room (sky %s, sun %s)", on ? "in" : "out of",
             on ? kPlacedSky : sky_before.c_str(), on ? kPlacedSun : sun_before.c_str());
  }
}

}  // namespace

void install(Logger logger) {
  log_line = logger;
}

int add(const std::string& name, const std::vector<std::uint64_t>& guids, void* objects) {
  const auto models = volume_models(objects);
  if (models.empty()) {
    return 0;
  }
  const auto found = level::entities_by_guid(guids);
  std::vector<Volume> volumes;
  for (const auto& [guid, entity] : found) {
    const char* entity_name = slot<GetName>(entity, kEntityGetName)(entity);
    const auto model = entity_name ? models.find(entity_name) : models.end();
    if (model == models.end()) {
      continue;
    }
    const Built* volume = volume_for(model->second);
    void* proxy = volume ? proxy_of(entity) : nullptr;
    if (!proxy) {
      continue;
    }
    void* node = load_xml("<Entity><ClipVolume GeometryFileName=\"" + volume->path + "\" Flags=\"" +
                          kVolumeFlags + "\"/></Entity>");
    if (!node) {
      continue;
    }
    slot<ProxySerializeXml>(proxy, kProxySerializeXml)(proxy, &node, true);
    slot<XmlRelease>(node, kXmlRelease)(node);
    auto* bytes = static_cast<std::uint8_t*>(proxy);
    if (!*reinterpret_cast<void**>(bytes + kProxyMesh) ||
        !*reinterpret_cast<void**>(bytes + kProxyTree)) {
      if (log_line) {
        log_line("CLIP VOLUMES %s: %s did not load %s", name.c_str(), entity_name,
                 volume->path.c_str());
      }
      continue;
    }
    Volume placed_volume;
    placed_volume.tree = volume->tree;
    invert(slot<GetWorldTm>(entity, kEntityWorldTm)(entity), placed_volume.to_local);
    volumes.push_back(std::move(placed_volume));
  }
  if (volumes.empty()) {
    return 0;
  }
  for (const auto& [guid, entity] : found) {
    if (moved_again(slot<GetName>(entity, kEntityGetName)(entity))) {
      float position[3];
      float rotation[4];
      props::entity::world_pose(entity, position, rotation);
      const float nudged[3] = {position[0], position[1], position[2] + kNudge};
      props::entity::place_in_world(entity, nudged, rotation);
      props::entity::place_in_world(entity, position, rotation);
    }
  }
  const float* first =
      slot<GetWorldTm>(found.begin()->second, kEntityWorldTm)(found.begin()->second);
  const float middle[3] = {first[3], first[7], first[11]};
  const auto lit = lights::refresh_near(middle, kMoveAgainRadius);
  const int count = static_cast<int>(volumes.size());
  // Which of the scripts' lights near it stand in one of its rooms: a light outside every room
  // lights the rooms around it through their walls (a lamp in a wall, under a floor).
  if (log_line) {
    for (const auto& at : lit) {
      int room = -1;
      for (std::size_t index = 0; index < volumes.size() && room < 0; ++index) {
        const float* m = volumes[index].to_local;
        const float local[3] = {m[0] * at[0] + m[1] * at[1] + m[2] * at[2] + m[3],
                                m[4] * at[0] + m[5] * at[1] + m[6] * at[2] + m[7],
                                m[8] * at[0] + m[9] * at[1] + m[10] * at[2] + m[11]};
        if (file::inside(*volumes[index].tree, local)) {
          room = static_cast<int>(index);
        }
      }
      log_line("CLIP VOLUMES %s: light at %.2f %.2f %.2f %s", name.c_str(), at[0], at[1], at[2],
               room < 0 ? "in none of its rooms" : ("in room " + std::to_string(room)).c_str());
    }
  }
  placed[name] = std::move(volumes);
  if (log_line) {
    log_line("CLIP VOLUMES %s: %d of %zu volumes registered", name.c_str(), count, models.size());
  }
  return count;
}

void remove(const std::string& name) {
  placed.erase(name);
}

void frame() {
  if (placed.empty() && !dimmed && fade_back_at == 0) {
    return;
  }
  bool inside = false;
  if (kcds::game_client::view_matrix_valid) {
    const auto& view = kcds::game_client::view_matrix;
    const float at[3] = {view[3], view[7], view[11]};
    for (const auto& [name, volumes] : placed) {
      for (const Volume& volume : volumes) {
        const float* m = volume.to_local;
        const float local[3] = {m[0] * at[0] + m[1] * at[1] + m[2] * at[2] + m[3],
                                m[4] * at[0] + m[5] * at[1] + m[6] * at[2] + m[7],
                                m[8] * at[0] + m[9] * at[1] + m[10] * at[2] + m[11]};
        if (file::inside(*volume.tree, local)) {
          inside = true;
          break;
        }
      }
      if (inside) {
        break;
      }
    }
  }
  dim(inside);
}

void reset() {
  placed.clear();
  dim(false);
  fade(false);
  fade_back_at = 0;
}

}  // namespace kcds::runtime::prefabs::clip_volumes
