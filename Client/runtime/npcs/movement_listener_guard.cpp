#include "movement_listener_guard.hpp"

#include <windows.h>

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "../core/natives.hpp"
#include "MinHook.h"
#include "movement_listeners.hpp"

namespace kcds::runtime::npcs {
namespace {

using Notify = std::int64_t(__fastcall*)(void* owner);
using TaskDtor = void(__fastcall*)(void* task);
using GetTileListenerList = void*(__fastcall*)(void* ai_impl);

// The owner's listener list at + 0x158; the list keeps its listeners in a vector at + 8 to + 16,
// its active reverse-iteration index at + 0x20, and its spinlock at + 0x28.
constexpr std::size_t kListenerList = 0x158;
constexpr std::size_t kVectorBegin = 0x08;
constexpr std::size_t kVectorEnd = 0x10;
constexpr std::size_t kActiveIndex = 0x20;
constexpr std::size_t kListSpinLock = 0x28;
// A list longer than this is no listener list of the navigation module's.
constexpr std::size_t kMostListeners = 4096;

// C_MovementTask fields: its agent pointer at + 8 and its tile-listener registration flag at
// + 0x28F.
constexpr std::size_t kTaskAgent = 0x08;
constexpr std::size_t kTaskRegistered = 0x28F;
constexpr std::size_t kTaskMinReadableBytes = 0x290;

// The AI module global keeps its implementation at + 0x78, whose vtable slot 8 (+ 0x40) returns
// the navigation tile listener list.
constexpr std::size_t kAiModuleImpl = 0x78;
constexpr std::size_t kTileListenerListSlot = 8;

constexpr char kMovementTaskDtorPattern[] =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 48 8D B9 30 01 00 00 48 8B F1 "
    "48 8D 05 ?? ?? ?? ?? 48 89 01 48 8B 6F 08";
constexpr char kMovementTaskUnregisterPattern[] =
    "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 80 B9 8F 02 00 00 00 48 8B F1 74 38 48 8B 05 "
    "?? ?? ?? ?? 48 8B 48 78 48 8B 01 FF 50 40";

Notify original_notify = nullptr;
TaskDtor original_task_dtor = nullptr;
void** ai_module_slot = nullptr;
const void* movement_task_vtable = nullptr;
ListenerLogger write_log = nullptr;
std::atomic<void*> nav_listener_list{nullptr};
std::atomic<unsigned> notify_depth{0};
std::atomic<DWORD> notify_thread{0};
std::atomic<unsigned> logged{0};
std::atomic<unsigned> dtor_logged{0};
constexpr unsigned kMaxLogged = 8;

template <class T>
T& field(void* object, std::size_t offset) {
  return *reinterpret_cast<T*>(static_cast<std::uint8_t*>(object) + offset);
}

bool memory_accessible(const void* address, std::size_t bytes, DWORD allowed_protect) {
  MEMORY_BASIC_INFORMATION info{};
  if (!address || bytes == 0 || VirtualQuery(address, &info, sizeof(info)) != sizeof(info)) {
    return false;
  }
  if (info.State != MEM_COMMIT || (info.Protect & allowed_protect) == 0 ||
      (info.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) {
    return false;
  }
  const auto end = static_cast<const std::uint8_t*>(info.BaseAddress) + info.RegionSize;
  const auto start = static_cast<const std::uint8_t*>(address);
  return start <= end && static_cast<std::size_t>(end - start) >= bytes;
}

bool memory_readable(const void* address, std::size_t bytes) {
  constexpr DWORD kReadable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                              PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
  return memory_accessible(address, bytes, kReadable);
}

bool memory_writable(const void* address, std::size_t bytes) {
  constexpr DWORD kWritable =
      PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
  return memory_accessible(address, bytes, kWritable);
}

// The object's vtable, or nullptr when its first 8 bytes are not readable memory (a freed task's
// page may be gone).
const void* readable_vtable(void* object) {
  if (!memory_readable(object, sizeof(void*))) {
    return nullptr;
  }
  return *static_cast<const void* const*>(object);
}

bool vtable_in_game_image(const void* vtable) {
  if (!vtable) {
    return false;
  }
  if (!kcds::game_client::image || kcds::game_client::image_size == 0) {
    return memory_readable(vtable, sizeof(void*));
  }
  const auto base = reinterpret_cast<std::uintptr_t>(kcds::game_client::image);
  const auto at = reinterpret_cast<std::uintptr_t>(vtable);
  return at >= base && at - base <= kcds::game_client::image_size - sizeof(void*);
}

bool is_task_vtable(void* listener) {
  return readable_vtable(listener) == movement_task_vtable;
}

// A movement task is safe to notify only when its memory is readable through its registration
// flag, it still holds the movement task vtable, it is still marked registered, and its agent
// pointer is readable with a vtable in the game image.
bool is_live_movement_task(void* listener) {
  if (!memory_readable(listener, kTaskMinReadableBytes)) {
    return false;
  }
  if (*static_cast<const void* const*>(listener) != movement_task_vtable) {
    return false;
  }
  if (static_cast<const std::uint8_t*>(listener)[kTaskRegistered] == 0) {
    return false;
  }
  void* agent = field<void*>(listener, kTaskAgent);
  const void* agent_vtable = readable_vtable(agent);
  return vtable_in_game_image(agent_vtable);
}

// Clears the registration flag on a dropped task whose memory is still writable with the task
// vtable so the engine's own unregister never attempts to erase an entry that is already gone.
void clear_dropped_task_flag(void* listener) {
  if (memory_writable(listener, kTaskMinReadableBytes) &&
      *static_cast<const void* const*>(listener) == movement_task_vtable) {
    static_cast<std::uint8_t*>(listener)[kTaskRegistered] = 0;
  }
}

void* current_nav_listener_list() {
  if (void* cached = nav_listener_list.load(std::memory_order_acquire)) {
    return cached;
  }
  if (!ai_module_slot || !*ai_module_slot) {
    return nullptr;
  }
  auto* module = static_cast<std::uint8_t*>(*ai_module_slot);
  void* impl = field<void*>(module, kAiModuleImpl);
  if (!impl) {
    return nullptr;
  }
  void* list = kcds::game_client::slot<GetTileListenerList>(impl, kTileListenerListSlot)(impl);
  if (list) {
    nav_listener_list.store(list, std::memory_order_release);
  }
  return list;
}

class ListSpinLockGuard {
 public:
  explicit ListSpinLockGuard(void* list)
      : lock_(list ? reinterpret_cast<volatile LONG*>(static_cast<std::uint8_t*>(list) +
                                                      kListSpinLock)
                   : nullptr) {
    if (lock_) {
      while (InterlockedExchange(lock_, 1) != 0) {
        YieldProcessor();
      }
    }
  }

  ~ListSpinLockGuard() {
    if (lock_) {
      InterlockedExchange(lock_, 0);
    }
  }

  ListSpinLockGuard(const ListSpinLockGuard&) = delete;
  ListSpinLockGuard& operator=(const ListSpinLockGuard&) = delete;

 private:
  volatile LONG* lock_ = nullptr;
};

void wait_for_other_thread_notify() {
  const DWORD self_thread = GetCurrentThreadId();
  if (notify_depth.load(std::memory_order_acquire) == 0 ||
      notify_thread.load(std::memory_order_acquire) == self_thread) {
    return;
  }
  constexpr ULONGLONG kMaxWaitMs = 50;
  const ULONGLONG deadline = GetTickCount64() + kMaxWaitMs;
  while (notify_depth.load(std::memory_order_acquire) > 0 &&
         notify_thread.load(std::memory_order_acquire) != self_thread &&
         GetTickCount64() < deadline) {
    YieldProcessor();
    SwitchToThread();
  }
}

std::int64_t invoke_tracked_notify(void* owner) {
  notify_thread.store(GetCurrentThreadId(), std::memory_order_release);
  notify_depth.fetch_add(1, std::memory_order_acq_rel);
  std::int64_t result = 0;
  __try {
    result = original_notify(owner);
  } __finally {
    if (notify_depth.fetch_sub(1, std::memory_order_acq_rel) == 1) {
      notify_thread.store(0, std::memory_order_release);
    }
  }
  return result;
}

void __fastcall hooked_movement_task_dtor(void* task) {
  if (task) {
    const bool was_registered = static_cast<const std::uint8_t*>(task)[kTaskRegistered] != 0;
    std::size_t removed = 0;
    if (void* list = current_nav_listener_list()) {
      ListSpinLockGuard guard(list);
      void** begin = field<void**>(list, kVectorBegin);
      void**& end = field<void**>(list, kVectorEnd);
      if (begin && end > begin && std::size_t(end - begin) <= kMostListeners) {
        const std::size_t count = std::size_t(end - begin);
        auto* active_index =
            reinterpret_cast<std::int32_t*>(static_cast<std::uint8_t*>(list) + kActiveIndex);
        const std::size_t kept = remove_listener_entry(begin, count, task, active_index);
        if (kept != count) {
          end = begin + kept;
          removed = count - kept;
        }
      }
      static_cast<std::uint8_t*>(task)[kTaskRegistered] = 0;
    } else if (was_registered) {
      static_cast<std::uint8_t*>(task)[kTaskRegistered] = 0;
    }
    if (removed > 0 && write_log && dtor_logged.fetch_add(1) < kMaxLogged) {
      write_log("NPC NAV unregistered destroyed movement task from tile listeners");
    }
    if (removed > 0 || was_registered) {
      wait_for_other_thread_notify();
    }
  }
  original_task_dtor(task);
}

std::int64_t __fastcall guarded_notify(void* owner) {
  void* list = owner ? field<void*>(owner, kListenerList) : nullptr;
  bool is_nav_list = false;
  if (list) {
    void* known = current_nav_listener_list();
    if (known && list == known) {
      is_nav_list = true;
    } else {
      void** begin = field<void**>(list, kVectorBegin);
      void** end = field<void**>(list, kVectorEnd);
      if (begin && end > begin && std::size_t(end - begin) <= kMostListeners) {
        const std::size_t count = std::size_t(end - begin);
        for (std::size_t index = 0; index < count; ++index) {
          if (begin[index] && is_task_vtable(begin[index])) {
            nav_listener_list.store(list, std::memory_order_release);
            is_nav_list = true;
            break;
          }
        }
      }
    }
  }
  if (is_nav_list) {
    std::size_t removed = 0;
    {
      ListSpinLockGuard guard(list);
      void** begin = field<void**>(list, kVectorBegin);
      void**& end = field<void**>(list, kVectorEnd);
      if (begin && end > begin && std::size_t(end - begin) <= kMostListeners) {
        const std::size_t count = std::size_t(end - begin);
        const std::size_t kept = keep_live_movement_tasks(
            begin, count, true, is_task_vtable, is_live_movement_task, clear_dropped_task_flag);
        if (kept != count) {
          end = begin + kept;
          removed = count - kept;
        }
      }
    }
    if (removed > 0 && write_log && logged.fetch_add(1) < kMaxLogged) {
      write_log("NPC NAV %llu freed movement task(s) taken out of the tile listeners",
                static_cast<unsigned long long>(removed));
    }
    return invoke_tracked_notify(owner);
  }
  return original_notify(owner);
}

}  // namespace

bool install_movement_listener_guard(void* notify, const void* task_vtable, ListenerLogger logger) {
  write_log = logger;
  movement_task_vtable = task_vtable;
  if (!notify || !task_vtable) {
    return false;
  }
  if (MH_CreateHook(notify, reinterpret_cast<void*>(guarded_notify),
                    reinterpret_cast<void**>(&original_notify)) != MH_OK ||
      MH_EnableHook(notify) != MH_OK) {
    return false;
  }
  ai_module_slot = static_cast<void**>(kcds::game_client::resolve_unique(
      "MovementTaskNavModule", kMovementTaskUnregisterPattern, 30, 34));
  void* task_dtor = kcds::game_client::resolve_unique("MovementTaskDtor", kMovementTaskDtorPattern);
  if (task_dtor &&
      MH_CreateHook(task_dtor, reinterpret_cast<void*>(hooked_movement_task_dtor),
                    reinterpret_cast<void**>(&original_task_dtor)) == MH_OK &&
      MH_EnableHook(task_dtor) == MH_OK) {
    if (write_log) {
      write_log("NPC NAV movement task destructor unregister installed");
    }
  }
  return true;
}

}  // namespace kcds::runtime::npcs
