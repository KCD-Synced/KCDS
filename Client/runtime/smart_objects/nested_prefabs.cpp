#include "nested_prefabs.hpp"

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "MinHook.h"

namespace kcds::runtime::smart_objects::nested_prefabs {
namespace {

using Compile = bool(__fastcall*)(void* compiled, void* source);
using Release = void(__fastcall*)(void* node);
using GetAttr = const char*(__fastcall*)(void* node, const char* key);
using ChildCount = int(__fastcall*)(void* node);
using GetChild = void**(__fastcall*)(void* node, void** child, int index);

constexpr std::size_t kAddRef = 3;
constexpr std::size_t kRelease = 4;
constexpr std::size_t kGetAttr = 33;
constexpr std::size_t kChildCount = 44;
constexpr std::size_t kGetChild = 45;
// The slots the stand-in node has (every IXmlNode call up to past getChild).
constexpr std::size_t kStandInSlots = 64;
// The library record's "Objects" node (an XmlNodeRef).
constexpr std::size_t kSourceObjects = 24;
// A template has at most this many objects worth looking at.
constexpr int kObjectsMax = 4096;

Compile original_compile = nullptr;
Logger log_line = nullptr;

template <class Fn>
Fn slot(void* node, std::size_t index) {
  return reinterpret_cast<Fn>((*static_cast<void***>(node))[index]);
}

// The template's objects as the compile sees them: the real node's children but its nested
// prefabs. The compile takes a reference (AddRef, Release), counts the children and gets each.
struct StandIn {
  void** vtable = nullptr;
  void* objects = nullptr;
  std::vector<int> kept;
};

std::uintptr_t __fastcall stand_in_nothing(void*) {
  return 0;
}

int __fastcall stand_in_count(StandIn* node) {
  return static_cast<int>(node->kept.size());
}

void** __fastcall stand_in_child(StandIn* node, void** child, int index) {
  *child = nullptr;
  if (index < 0 || index >= static_cast<int>(node->kept.size())) {
    return child;
  }
  return slot<GetChild>(node->objects, kGetChild)(node->objects, child, node->kept[index]);
}

void** stand_in_vtable() {
  static void* table[kStandInSlots] = {};
  if (!table[0]) {
    for (void*& entry : table) {
      entry = reinterpret_cast<void*>(&stand_in_nothing);
    }
    table[kChildCount] = reinterpret_cast<void*>(&stand_in_count);
    table[kGetChild] = reinterpret_cast<void*>(&stand_in_child);
  }
  return table;
}

// The indexes of a template's objects that are not nested prefabs; how many were.
int keep_all_but_nested(void* objects, std::vector<int>& kept) {
  const int count = slot<ChildCount>(objects, kChildCount)(objects);
  if (count <= 0 || count > kObjectsMax) {
    return 0;
  }
  int nested = 0;
  for (int index = 0; index < count; ++index) {
    void* child = nullptr;
    slot<GetChild>(objects, kGetChild)(objects, &child, index);
    if (!child) {
      continue;
    }
    const char* type = slot<GetAttr>(child, kGetAttr)(child, "Type");
    if (type && _stricmp(type, "Prefab") == 0) {
      ++nested;
    } else {
      kept.push_back(index);
    }
    slot<Release>(child, kRelease)(child);
  }
  return nested;
}

bool __fastcall hooked_compile(void* compiled, void* source) {
  auto** objects_at =
      source ? reinterpret_cast<void**>(static_cast<std::uint8_t*>(source) + kSourceObjects)
             : nullptr;
  void* objects = objects_at ? *objects_at : nullptr;
  if (!objects) {
    return original_compile(compiled, source);
  }
  StandIn stand_in;
  const int nested = keep_all_but_nested(objects, stand_in.kept);
  if (nested == 0) {
    return original_compile(compiled, source);
  }
  // The compile reads the objects through the stand-in, then the record has its own node back.
  stand_in.vtable = stand_in_vtable();
  stand_in.objects = objects;
  *objects_at = &stand_in;
  const bool compiled_well = original_compile(compiled, source);
  *objects_at = objects;
  if (log_line) {
    log_line("SMARTOBJECT a template's %d nested prefabs left out of its runtime build (%s)",
             nested, compiled_well ? "compiled" : "not compiled");
  }
  return compiled_well;
}

}  // namespace

bool install(void* compile_template, Logger logger) {
  log_line = logger;
  if (!compile_template) {
    return false;
  }
  if (MH_CreateHook(compile_template, reinterpret_cast<void*>(&hooked_compile),
                    reinterpret_cast<void**>(&original_compile)) != MH_OK ||
      MH_EnableHook(compile_template) != MH_OK) {
    original_compile = nullptr;
    return false;
  }
  return true;
}

}  // namespace kcds::runtime::smart_objects::nested_prefabs
