#include "prefab_links.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "../core/natives.hpp"

namespace kcds::runtime::prefabs::links {
namespace {

using kcds::game_client::resolve_unique;

// A trigger area's start asks whether a union joins it: it loads the link manager global (+ 81)
// and looks in its waiting links (+ 120).
constexpr char kUnionMemberCheck[] =
    "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B 02 48 8B CA 48 8B F2 FF 50 18 48 8B 08 "
    "4C 8B 81 C0 00 00 00 48 8B C8 41 FF D0 3D A4 FC E0 87 74 12 32 C0 48 8B 5C 24 30 48 8B 74 "
    "24 38 48 83 C4 20 5F C3 48 8B 05 ?? ?? ?? ?? 48 8B CE 48 8B 3D ?? ?? ?? ?? 48 8B 98 E0 00 "
    "00 00";
constexpr int kManagerLoad = 81;
constexpr int kManagerLoadEnd = 85;
constexpr std::size_t kWaitingLinks = 120;
// The level loader's add of one waiting link: (waiting links, source EntityGuid, target
// EntityGuid, the link's name as the game's string), the record kept once per pair.
constexpr char kAddWaitingLink[] =
    "48 89 5C 24 18 48 89 54 24 10 55 56 57 41 56 41 57 48 8B EC 48 83 EC 40 4C 8B F1 33 DB 49 "
    "8B F8 48 8B F2 48 8D 55 38 48 B9 25 23 22 84 E4 9C F2 CB 4D 8B F9 44 8D 43 08 E8";
constexpr char kMakeString[] =
    "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 48 83 EC 20 44 8B 05 ?? ?? ?? ?? 48 8B F1";
constexpr char kFreeString[] = "48 83 EC 28 48 8B 09 48 83 C1 F4 E8";

// The built template's entities: 200-byte entries at + 0 to + 8, each with its EntityGuid at + 8
// and the XML node of its template object at + 144.
constexpr std::size_t kEntities = 0;
constexpr std::size_t kEntitiesEnd = 8;
constexpr std::size_t kEntrySize = 200;
constexpr std::size_t kEntryGuid = 8;
constexpr std::size_t kEntryNode = 144;
// IXmlNode: Release (4), isTag (8), getAttr (33, "" when none), getChildCount (44),
// getChild (45, which adds a reference).
constexpr std::size_t kXmlRelease = 4;
constexpr std::size_t kXmlIsTag = 8;
constexpr std::size_t kXmlGetAttr = 33;
constexpr std::size_t kXmlChildCount = 44;
constexpr std::size_t kXmlGetChild = 45;

using AddWaitingLink = void(__fastcall*)(void* links, std::uint64_t source, std::uint64_t target,
                                         void** name);
using MakeString = void**(__fastcall*)(void** string, const char* text);
using FreeString = void(__fastcall*)(void** string);
using XmlRelease = void(__fastcall*)(void* node);
using XmlIsTag = bool(__fastcall*)(void* node, const char* tag);
using XmlGetAttr = const char*(__fastcall*)(void* node, const char* key);
using XmlChildCount = int(__fastcall*)(void* node);
using XmlGetChild = void**(__fastcall*)(void* node, void** out, int index);

Logger log_line = nullptr;
std::uint8_t** manager_global = nullptr;
AddWaitingLink add_waiting_link = nullptr;
MakeString make_string = nullptr;
FreeString free_string = nullptr;
// The links added so far (source, target, name): the game appends a name to a pair's record on
// every add, so a prefab placed again under the same name adds none twice.
std::set<std::tuple<std::uint64_t, std::uint64_t, std::string>> added;

// A link one of the template's objects holds: its object's Id, its target's and its name.
struct Link {
  std::string source;
  std::string target;
  std::string name;
};

std::string attribute(void* node, const char* key) {
  const char* value = kcds::game_client::slot<XmlGetAttr>(node, kXmlGetAttr)(node, key);
  return value ? std::string(value) : std::string();
}

// Calls `visit` with each child of the node; the child is released after.
template <typename Visit>
void each_child(void* node, Visit visit) {
  const int count = kcds::game_client::slot<XmlChildCount>(node, kXmlChildCount)(node);
  const auto get_child = kcds::game_client::slot<XmlGetChild>(node, kXmlGetChild);
  for (int index = 0; index < count; ++index) {
    void* child = nullptr;
    get_child(node, &child, index);
    if (!child) {
      continue;
    }
    visit(child);
    kcds::game_client::slot<XmlRelease>(child, kXmlRelease)(child);
  }
}

bool is_tag(void* node, const char* tag) {
  return kcds::game_client::slot<XmlIsTag>(node, kXmlIsTag)(node, tag);
}

// The links the template's objects hold in their EntityLinks.
std::vector<Link> template_links(void* objects) {
  std::vector<Link> links;
  each_child(objects, [&](void* object) {
    const std::string source = attribute(object, "Id");
    if (source.empty()) {
      return;
    }
    each_child(object, [&](void* part) {
      if (!is_tag(part, "EntityLinks")) {
        return;
      }
      each_child(part, [&](void* link) {
        Link found;
        found.source = source;
        found.target = attribute(link, "TargetId");
        found.name = attribute(link, "Name");
        if (!found.target.empty() && !found.name.empty()) {
          links.push_back(std::move(found));
        }
      });
    });
  });
  return links;
}

}  // namespace

bool install(Logger logger) {
  log_line = logger;
  manager_global = reinterpret_cast<std::uint8_t**>(
      resolve_unique("PrefabLinkManager", kUnionMemberCheck, kManagerLoad, kManagerLoadEnd));
  add_waiting_link =
      reinterpret_cast<AddWaitingLink>(resolve_unique("PrefabAddWaitingLink", kAddWaitingLink));
  make_string = reinterpret_cast<MakeString>(resolve_unique("PrefabLinkString", kMakeString));
  free_string = reinterpret_cast<FreeString>(resolve_unique("PrefabLinkStringFree", kFreeString));
  const bool found = manager_global && add_waiting_link && make_string && free_string;
  if (log_line) {
    log_line("PREFABS links %s", found ? "found" : "not found");
  }
  return found;
}

int add(std::uint8_t* built, void* objects) {
  std::uint8_t* manager = manager_global ? *manager_global : nullptr;
  if (!built || !objects || !manager || !add_waiting_link) {
    return 0;
  }
  // The EntityGuid each template object's entity gets, by the object's Id.
  std::map<std::string, std::uint64_t> guid_of;
  auto* begin = *reinterpret_cast<std::uint8_t**>(built + kEntities);
  auto* end = *reinterpret_cast<std::uint8_t**>(built + kEntitiesEnd);
  for (std::uint8_t* entry = begin; entry && entry < end; entry += kEntrySize) {
    void* node = *reinterpret_cast<void**>(entry + kEntryNode);
    if (!node) {
      continue;
    }
    const std::string id = attribute(node, "Id");
    if (!id.empty()) {
      guid_of[id] = *reinterpret_cast<std::uint64_t*>(entry + kEntryGuid);
    }
  }
  if (guid_of.empty()) {
    return 0;
  }
  int count = 0;
  for (const Link& link : template_links(objects)) {
    const auto source = guid_of.find(link.source);
    const auto target = guid_of.find(link.target);
    if (source == guid_of.end() || target == guid_of.end()) {
      continue;
    }
    const auto key = std::make_tuple(source->second, target->second, link.name);
    if (!added.insert(key).second) {
      continue;
    }
    void* name = nullptr;
    make_string(&name, link.name.c_str());
    add_waiting_link(manager + kWaitingLinks, source->second, target->second, &name);
    free_string(&name);
    ++count;
  }
  return count;
}

}  // namespace kcds::runtime::prefabs::links
