#include "release_flush_guard.hpp"

#include <vector>

#include "MinHook.h"

namespace kcds::runtime::render::release_flush_guard {
namespace {

constexpr const char* kFlushPattern =
    "48 89 5C 24 10 48 89 6C 24 18 56 57 41 54 41 56 41 57 48 83 EC 60 48 8B 01 48 8B F9 8B F2 "
    "48 8D 2C F0 48 8D 8D A8 29 00 00";
constexpr const char* kEnqueuePattern =
    "48 89 5C 24 08 48 89 74 24 18 48 89 54 24 10 57 48 83 EC 30 48 8B 02 48 8B CA 48 8B 1D ?? "
    "?? ?? ?? 48 8B FA FF 50 18 48 8B 8B F8 00 00 00";

// The flush: the renderer's address (held), the list (0 or 1).
using Flush = void(__fastcall*)(void** renderer, unsigned list);
// The enqueue: an unused first argument, the resource.
using Enqueue = void(__fastcall*)(void* unused, void* resource);

struct Kept {
  void* unused;
  void* resource;
};

Logger log_line = nullptr;
Flush original_flush = nullptr;
Enqueue original_enqueue = nullptr;

// Per thread: how deep in a flush this thread is, and the releases it handed in meanwhile.
thread_local int flushing = 0;
thread_local std::vector<Kept> kept;
thread_local bool told = false;

void __fastcall guarded_enqueue(void* unused, void* resource) {
  if (flushing > 0) {
    kept.push_back({unused, resource});
    return;
  }
  original_enqueue(unused, resource);
}

void __fastcall guarded_flush(void** renderer, unsigned list) {
  ++flushing;
  original_flush(renderer, list);
  --flushing;
  if (flushing > 0 || kept.empty()) {
    return;
  }
  std::vector<Kept> releases;
  releases.swap(kept);
  if (log_line && !told) {
    told = true;
    log_line("RENDER release flush handed on %zu release(s) after the list lock", releases.size());
  }
  for (const Kept& release : releases) {
    original_enqueue(release.unused, release.resource);
  }
}

}  // namespace

void install(FindUnique find_unique, Logger logger) {
  if (!find_unique || original_flush || original_enqueue) {
    return;
  }
  log_line = logger;
  void* flush = find_unique("RenderReleaseFlush", kFlushPattern);
  void* enqueue = find_unique("RenderReleaseEnqueue", kEnqueuePattern);
  if (!flush || !enqueue) {
    if (log_line) {
      log_line("RENDER release functions not uniquely identified: no guard");
    }
    return;
  }
  // Enqueue passes through until flush starts collecting releases. Enable it first.
  const bool enqueue_created = MH_CreateHook(enqueue, reinterpret_cast<void*>(&guarded_enqueue),
                                             reinterpret_cast<void**>(&original_enqueue)) == MH_OK;
  const bool flush_created =
      enqueue_created && MH_CreateHook(flush, reinterpret_cast<void*>(&guarded_flush),
                                       reinterpret_cast<void**>(&original_flush)) == MH_OK;
  const bool enqueue_enabled = flush_created && MH_EnableHook(enqueue) == MH_OK;
  const bool hooked = enqueue_enabled && MH_EnableHook(flush) == MH_OK;
  if (!hooked) {
    if (enqueue_enabled) {
      MH_DisableHook(enqueue);
    }
    if (flush_created && MH_RemoveHook(flush) == MH_OK) {
      original_flush = nullptr;
    }
    if (enqueue_created && MH_RemoveHook(enqueue) == MH_OK) {
      original_enqueue = nullptr;
    }
    if (log_line && (original_flush || original_enqueue)) {
      log_line("RENDER release flush guard rollback incomplete");
    }
  }
  if (log_line) {
    log_line("RENDER release flush guard hooked=%u", unsigned(hooked));
  }
}

}  // namespace kcds::runtime::render::release_flush_guard
