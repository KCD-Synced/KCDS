#include "skin_buffers.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <unordered_map>

#include "../core/engine_stop.hpp"
#include "MinHook.h"

namespace kcds::runtime::appearance::skin_buffers {
namespace {

// The storage: its map of buffers by attachment (a hash map; the list of its nodes, whose head it
// points to), and the lock both are used under.
constexpr std::size_t kBuffers = 0x48;
constexpr std::size_t kBufferList = 0x50;
constexpr std::size_t kLock = 0x90;
// A node of the list: the one after it, its attachment and its buffer.
constexpr std::size_t kNodeNext = 0x00;
constexpr std::size_t kNodeAttachment = 0x10;
constexpr std::size_t kNodeBuffer = 0x18;
// The vertices a buffer has room for.
constexpr std::size_t kBufferVertices = 0x190;
// The renderer is a frame behind and can still ask for the skin before, so a change is remembered
// for a while.
constexpr std::uint64_t kRememberedMs = 1000;

using FindOrMake = void*(__fastcall*)(std::uint8_t* storage, void* pass, std::uint64_t frame,
                                      const void* attachment, std::uint32_t vertices);
using Erase = std::size_t(__fastcall*)(void* buffers, const void* const* attachment);
FindOrMake find_or_make = nullptr;
Erase erase = nullptr;

std::mutex changed_mutex;
// The attachments whose skin was changed, each with the time it is forgotten.
std::unordered_map<const void*, std::uint64_t> changed;
std::atomic<bool> any_changed = false;

template <class T>
T read(const void* object, std::size_t offset) {
  return *reinterpret_cast<const T*>(static_cast<const std::uint8_t*>(object) + offset);
}

bool was_changed(const void* attachment) {
  if (!any_changed.load(std::memory_order_acquire)) {
    return false;
  }
  const std::uint64_t now = GetTickCount64();
  std::lock_guard<std::mutex> lock(changed_mutex);
  std::erase_if(changed, [now](const auto& one) { return one.second < now; });
  any_changed.store(!changed.empty(), std::memory_order_release);
  return changed.count(attachment) != 0;
}

void free_if_small(std::uint8_t* storage, const void* attachment, std::uint32_t vertices) {
  if (!storage || !attachment || !erase) {
    return;
  }
  auto* lock = reinterpret_cast<SRWLOCK*>(storage + kLock);
  AcquireSRWLockExclusive(lock);
  const auto* head = read<const std::uint8_t*>(storage, kBufferList);
  if (head) {
    for (const auto* node = read<const std::uint8_t*>(head, kNodeNext); node && node != head;
         node = read<const std::uint8_t*>(node, kNodeNext)) {
      if (read<const void*>(node, kNodeAttachment) != attachment) {
        continue;
      }
      const auto* buffer = read<const std::uint8_t*>(node, kNodeBuffer);
      if (buffer && read<std::uint32_t>(buffer, kBufferVertices) < vertices) {
        erase(storage + kBuffers, &attachment);
      }
      break;
    }
  }
  ReleaseSRWLockExclusive(lock);
}

void* __fastcall hooked_find_or_make(std::uint8_t* storage, void* pass, std::uint64_t frame,
                                     const void* attachment, std::uint32_t vertices) {
  if (!kcds::game_client::engine_stop::adapter_stopped() && was_changed(attachment)) {
    free_if_small(storage, attachment, vertices);
  }
  return find_or_make(storage, pass, frame, attachment, vertices);
}

}  // namespace

bool install(const Natives& natives) {
  if (!natives.find_or_make || !natives.erase) {
    return false;
  }
  erase = reinterpret_cast<Erase>(natives.erase);
  if (MH_CreateHook(natives.find_or_make, reinterpret_cast<void*>(hooked_find_or_make),
                    reinterpret_cast<void**>(&find_or_make)) != MH_OK) {
    return false;
  }
  if (MH_EnableHook(natives.find_or_make) != MH_OK) {
    MH_RemoveHook(natives.find_or_make);
    return false;
  }
  return true;
}

void skin_changed(const void* attachment) {
  std::lock_guard<std::mutex> lock(changed_mutex);
  changed[attachment] = GetTickCount64() + kRememberedMs;
  any_changed.store(true, std::memory_order_release);
}

}  // namespace kcds::runtime::appearance::skin_buffers
