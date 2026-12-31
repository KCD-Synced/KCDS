#include "memory_paks.hpp"

#include <atomic>
#include <charconv>
#include <cstddef>
#include <utility>

#include "../loader_link/payload_link.hpp"
#include "memory_pak_registry.hpp"
#include "MinHook.h"

namespace kcds::runtime::assets::memory_paks {
namespace {

using MemoryBlock = MemoryPakRegistry::Block;
static_assert(offsetof(MemoryBlock, references) == 8);
static_assert(offsetof(MemoryBlock, data) == 0x10);
static_assert(offsetof(MemoryBlock, size) == 0x18);

void* __fastcall block_destroy(MemoryBlock* block, unsigned flags) {
  (void)flags;
  return block;
}

void __fastcall block_delete(MemoryBlock* block) {
  (void)block;
}

const void* __fastcall block_data(MemoryBlock* block) {
  return block->data;
}

std::int32_t __fastcall block_size(MemoryBlock* block) {
  return block->size;
}

void __fastcall block_copy(MemoryBlock* block, void* destination, std::size_t offset,
                           std::size_t size) {
  block->copy(destination, offset, size);
}

void* const kBlockVtable[] = {
    reinterpret_cast<void*>(&block_destroy), reinterpret_cast<void*>(&block_delete),
    reinterpret_cast<void*>(&block_data),    reinterpret_cast<void*>(&block_size),
    reinterpret_cast<void*>(&block_copy),
};

MemoryPakRegistry::Limits pak_limits() {
  MemoryPakRegistry::Limits limits;
  char value[24] = {};
  const DWORD length = GetEnvironmentVariableA("KCDS_MEMORY_PAK_MIB", value, sizeof(value));
  if (length && length < sizeof(value)) {
    std::size_t mib = 0;
    const auto parsed = std::from_chars(value, value + length, mib);
    constexpr std::size_t kMiB = 1024 * 1024;
    if (parsed.ec == std::errc{} && parsed.ptr == value + length && mib && mib <= SIZE_MAX / kMiB) {
      limits.bytes = mib * kMiB;
    }
  }
  return limits;
}

const auto limits = pak_limits();
MemoryPakRegistry registry(limits, kBlockVtable);
Logger write_log = nullptr;
std::atomic<bool> installed{false};

using OpenPack = char(__fastcall*)(void* pak, const char* root, const char* name, unsigned flags,
                                   void* data);
OpenPack original_open = nullptr;
OpenPack inner_open = nullptr;

void log_rejection(const std::string& key, std::size_t size) {
  if (write_log) {
    const auto used = registry.stats();
    write_log(
        "ASSETS refused memory pak %s (%zu bytes, maximum %d). Using %zu/%zu bytes, "
        "%zu/%zu blocks, %zu/%zu names. Restart the game to clear mounted packs.",
        key.c_str(), size, INT32_MAX, used.bytes, limits.bytes, used.blocks, limits.blocks,
        used.generations, limits.generations);
  }
}

char __fastcall hooked_open(void* pak, const char* root, const char* name, unsigned flags,
                            void* data) {
  if (!data && name) {
    const auto result = registry.open(name, [&](MemoryBlock* block) {
      const char opened = inner_open(pak, root, name, flags, block);
      if (write_log) {
        write_log("ASSETS pak %s opened from memory (%d bytes): %d", name, block->size,
                  int(opened));
      }
      return opened;
    });
    if (result) {
      return *result;
    }
  }
  return original_open(pak, root, name, flags, data);
}

// The archive's unload from memory (the archive's cache, its file's memory block
// at + 64) lets go of the block and reads from the pak's file again. The game does it with a
// level's pak once the level is loaded. A pak of KCDS's has no file,
// so its archive keeps its block.
using UnloadFromMemory = void(__fastcall*)(std::uint8_t* cache);
UnloadFromMemory original_unload = nullptr;

void __fastcall hooked_unload(std::uint8_t* cache) {
  if (registry.owns(*reinterpret_cast<void* const*>(cache + 64))) {
    return;
  }
  original_unload(cache);
}

}  // namespace

bool install(const Resolver& resolve, Logger logger) {
  write_log = logger;
  // The level's pak open calls the public open; calls the inner one.
  void* public_open = resolve(
      "CCryPak::OpenPack", "4C 8B C7 48 8B D3 49 8B CE E8 ?? ?? ?? ?? 40 8A E8 4D 85 FF", 10, 14);
  void* inner = resolve("CCryPak::OpenPackCommon",
                        "4C 8B 85 90 01 00 00 45 8B CC 49 8B D7 4C 89 6C 24 20 48 8B CE E8 ?? ?? "
                        "?? ?? 8A D8",
                        22, 26);
  void* unload = resolve("ZipDir::Cache::UnloadFromMemory",
                         "48 89 5C 24 08 57 48 83 EC 20 48 8B 99 ?? 09 00 00 48 8B F9 48 8D 4B 08 "
                         "E8 ?? ?? ?? ?? 48 8D 4F 08 E8 ?? ?? ?? ?? 48 8D 4B 08 48 8B 5C 24 30",
                         -1, 0);
  if (!public_open || !inner || !unload) {
    write_log("ASSETS memory paks unavailable");
    return false;
  }
  inner_open = reinterpret_cast<OpenPack>(inner);
  if (MH_CreateHook(unload, reinterpret_cast<void*>(&hooked_unload),
                    reinterpret_cast<void**>(&original_unload)) != MH_OK ||
      MH_EnableHook(unload) != MH_OK ||
      MH_CreateHook(public_open, reinterpret_cast<void*>(&hooked_open),
                    reinterpret_cast<void**>(&original_open)) != MH_OK ||
      MH_EnableHook(public_open) != MH_OK) {
    write_log("ASSETS memory paks hook failed");
    return false;
  }
  // Pausing hooks does not revoke a cache's direct calls through kBlockVtable. Until the
  // loader owns both callbacks and storage, unloading this DLL would strand those pointers.
  loader_link::set_unload_guard([](loader_link::UnloadPhase phase) {
    const bool prepare = phase == loader_link::UnloadPhase::Prepare;
    if (!(prepare ? registry.prepare_unload() : registry.can_unload())) {
      if (write_log) {
        write_log("ASSETS CryPak still uses memory paks. Restart the game to switch versions.");
      }
      return false;
    }
    if (prepare) {
      installed = false;
    }
    return true;
  });
  installed = true;
  write_log("ASSETS memory paks installed");
  return true;
}

bool available() {
  return installed;
}

std::string provide_virtual(const std::string& key, std::vector<std::uint8_t> bytes) {
  const auto size = bytes.size();
  std::string name = registry.provide_virtual(key, std::move(bytes));
  if (name.empty()) {
    log_rejection(key, size);
  }
  return name;
}

void discard_virtual(const std::string& name) {
  registry.discard_virtual(name);
}

bool close_virtual(const std::string& name, const std::function<bool()>& close) {
  return registry.close_virtual(name, close);
}

bool provide(const std::string& path_end, std::vector<std::uint8_t> bytes) {
  const auto size = bytes.size();
  if (!registry.provide(path_end, std::move(bytes))) {
    log_rejection(path_end, size);
    return false;
  }
  return true;
}

}  // namespace kcds::runtime::assets::memory_paks
