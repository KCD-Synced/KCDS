// Reading a prefab template's objects: the game's read-only XML nodes (IXmlNode).
//
// Engine thread.
#pragma once

#include <cstddef>
#include <cstdlib>
#include <string>

#include "../core/natives.hpp"

namespace kcds::runtime::prefabs::xml {

// IXmlNode: Release (4), isTag (8), getAttr (33, "" when none), getChildCount (44),
// getChild (45, which adds a reference).
constexpr std::size_t kRelease = 4;
constexpr std::size_t kIsTag = 8;
constexpr std::size_t kGetAttr = 33;
constexpr std::size_t kChildCount = 44;
constexpr std::size_t kGetChild = 45;

using Release = void(__fastcall*)(void* node);
using IsTag = bool(__fastcall*)(void* node, const char* tag);
using GetAttr = const char*(__fastcall*)(void* node, const char* key);
using ChildCount = int(__fastcall*)(void* node);
using GetChild = void**(__fastcall*)(void* node, void** out, int index);

inline std::string attribute(void* node, const char* key) {
  const char* value = kcds::game_client::slot<GetAttr>(node, kGetAttr)(node, key);
  return value ? std::string(value) : std::string();
}

inline bool is_tag(void* node, const char* tag) {
  return kcds::game_client::slot<IsTag>(node, kIsTag)(node, tag);
}

// Calls `visit` with each child of the node; the child is released after.
template <typename Visit>
void each_child(void* node, Visit visit) {
  const int count = kcds::game_client::slot<ChildCount>(node, kChildCount)(node);
  const auto get_child = kcds::game_client::slot<GetChild>(node, kGetChild);
  for (int index = 0; index < count; ++index) {
    void* child = nullptr;
    get_child(node, &child, index);
    if (!child) {
      continue;
    }
    visit(child);
    kcds::game_client::slot<Release>(child, kRelease)(child);
  }
}

// `count` numbers of a "x,y,z" attribute into `out`; false when it has fewer.
inline bool numbers(const std::string& text, float* out, int count) {
  const char* at = text.c_str();
  for (int index = 0; index < count; ++index) {
    char* end = nullptr;
    out[index] = std::strtof(at, &end);
    if (end == at) {
      return false;
    }
    at = *end == ',' ? end + 1 : end;
  }
  return true;
}

}  // namespace kcds::runtime::prefabs::xml
