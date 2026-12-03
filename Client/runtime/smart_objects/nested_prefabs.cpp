#include "nested_prefabs.hpp"

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "MinHook.h"

namespace kcds::runtime::smart_objects::nested_prefabs {
namespace {

using Compile = bool(__fastcall*)(void* compiled, void* source);
using Release = void(__fastcall*)(void* node);
using GetAttr = const char*(__fastcall*)(void* node, const char* key);
using RemoveChild = void(__fastcall*)(void* node, void* const* child);
using ChildCount = int(__fastcall*)(void* node);
using GetChild = void**(__fastcall*)(void* node, void** child, int index);

constexpr std::size_t kRelease = 4;
constexpr std::size_t kGetAttr = 33;
constexpr std::size_t kRemoveChild = 40;
constexpr std::size_t kChildCount = 44;
constexpr std::size_t kGetChild = 45;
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

// Takes the nested prefabs out of a template's objects; how many it took.
int take_nested(void* objects) {
  const int count = slot<ChildCount>(objects, kChildCount)(objects);
  if (count <= 0 || count > kObjectsMax) {
    return 0;
  }
  int taken = 0;
  // From the last, so the indexes not yet looked at stay where they are.
  for (int index = count - 1; index >= 0; --index) {
    void* child = nullptr;
    slot<GetChild>(objects, kGetChild)(objects, &child, index);
    if (!child) {
      continue;
    }
    const char* type = slot<GetAttr>(child, kGetAttr)(child, "Type");
    if (type && _stricmp(type, "Prefab") == 0) {
      slot<RemoveChild>(objects, kRemoveChild)(objects, &child);
      ++taken;
    }
    slot<Release>(child, kRelease)(child);
  }
  return taken;
}

bool __fastcall hooked_compile(void* compiled, void* source) {
  void* objects =
      source ? *reinterpret_cast<void**>(static_cast<std::uint8_t*>(source) + kSourceObjects)
             : nullptr;
  if (objects) {
    const int taken = take_nested(objects);
    if (taken > 0 && log_line) {
      log_line("SMARTOBJECT a template's %d nested prefabs left out of its runtime build", taken);
    }
  }
  return original_compile(compiled, source);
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
