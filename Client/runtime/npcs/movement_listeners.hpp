// The listeners the navigation module tells when navmesh tiles have streamed in: movement tasks
// (wh::xgenaimodule::navigation::C_MovementTask) waiting for their tiles. A task deleted while it
// waited stayed in the list because its destructor did not unregister it, and the next streamed
// tiles called into the freed task or its destroyed agent.
//
// Portable: the unit test builds it.
#pragma once

#include <cstddef>
#include <cstdint>

namespace kcds::runtime::npcs {

// Keeps, in order, the listeners that pass `is_live`; returns how many remain. When
// `known_task_list` is false, a list with no movement task at all is not the navigation module's
// (the notify routine is shared with other listener lists) and is left untouched. When
// `known_task_list` is true, every non-live listener is removed even if none remain. Calls
// `on_drop` for each listener removed from the list.
template <class IsTaskVtable, class IsLiveTask, class OnDrop>
std::size_t keep_live_movement_tasks(void** listeners, std::size_t count, bool known_task_list,
                                     IsTaskVtable is_task_vtable, IsLiveTask is_live,
                                     OnDrop on_drop) {
  if (!known_task_list) {
    bool any_task = false;
    for (std::size_t index = 0; index < count; ++index) {
      if (listeners[index] && is_task_vtable(listeners[index])) {
        any_task = true;
        break;
      }
    }
    if (!any_task) {
      return count;
    }
  }
  std::size_t kept = 0;
  for (std::size_t index = 0; index < count; ++index) {
    void* listener = listeners[index];
    if (listener && is_live(listener)) {
      listeners[kept] = listener;
      ++kept;
    } else if (listener) {
      on_drop(listener);
    }
  }
  return kept;
}

// Keeps, in order, the listeners whose vtable is a movement task's; returns how many there are
// now. vtable_of(listener) is its vtable, or nullptr when its memory cannot be read. A list
// with no movement task at all is not the navigation module's (the game's code that tells it is
// shared with other lists) and is left as it is.
template <class VtableOf>
std::size_t keep_live_tasks(void** listeners, std::size_t count, const void* task_vtable,
                            VtableOf vtable_of) {
  auto matches_vtable = [&](void* listener) { return vtable_of(listener) == task_vtable; };
  auto ignore_drop = [](void*) {};
  return keep_live_movement_tasks(listeners, count, false, matches_vtable, matches_vtable,
                                  ignore_drop);
}

// Removes every occurrence of `target` from `listeners[0..count)`, preserving order, and adjusts
// the reverse-iteration cursor `active_index` whenever an entry below the cursor is removed.
// Safe when `target` is absent. Returns the new element count.
inline std::size_t remove_listener_entry(void** listeners, std::size_t count, const void* target,
                                         std::int32_t* active_index) {
  if (!listeners || count == 0 || !target) {
    return count;
  }
  const std::int32_t original_active = active_index ? *active_index : -1;
  std::size_t kept = 0;
  for (std::size_t index = 0; index < count; ++index) {
    if (listeners[index] == target) {
      if (active_index && original_active >= 0 &&
          index < static_cast<std::size_t>(original_active)) {
        --(*active_index);
      }
      continue;
    }
    listeners[kept] = listeners[index];
    ++kept;
  }
  return kept;
}

}  // namespace kcds::runtime::npcs
