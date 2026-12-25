// The game's transform manager: owners (actors, AI objects) whose position its update, on a
// worker thread, reads each frame for their subscribers.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <vector>

namespace kcds::game_client {

void cancel_transform_subscriptions(const void* object, std::size_t size);

// The bytes of a C_Player (its actor creator's allocation).
constexpr std::size_t kPlayerBytes = 3584;

// The base bytes of a C_AIObject and the offset of its owned transform provider pointer.
constexpr std::size_t kAIObjectBytes = 32;
constexpr std::size_t kAIObjectTransformProvider = 24;

// The transform manager's active and pending sorted owner vectors, their updating flag, and
// native record strides.
constexpr std::size_t kTransformActiveTable = 8;
constexpr std::size_t kTransformPendingTable = 32;
constexpr std::size_t kTransformUpdatingFlag = 56;
constexpr std::size_t kTransformEntryBytes = 32;
constexpr std::size_t kTransformRecordBytes = 56;
constexpr std::size_t kMaxTransformEntries = 65536;
constexpr std::size_t kMaxTransformRecordsPerEntry = 4096;

struct TransformRegistration {
  void* owner = nullptr;
  int kind = 0;
  std::uint8_t callback[32]{};
};

// True when `candidate` lies inside the `size` bytes starting at `object`.
inline bool transform_owner_in_range(const void* candidate, const void* object, std::size_t size) {
  if (!candidate || !object || size == 0) {
    return false;
  }
  const auto first = reinterpret_cast<std::uintptr_t>(object);
  const auto at = reinterpret_cast<std::uintptr_t>(candidate);
  return at >= first && at - first < size;
}

struct TransformRange {
  const void* object;
  std::size_t size;
};

inline bool transform_updating(const volatile std::uint8_t* manager) {
  return manager[kTransformUpdatingFlag] != 0;
}

// An incomplete snapshot cannot establish that the worker has released every owner.
inline bool collect_transform_registrations(const std::uint8_t* manager,
                                            std::initializer_list<TransformRange> ranges,
                                            std::vector<TransformRegistration>& out) {
  if (!manager || transform_updating(manager)) {
    return false;
  }
  for (std::size_t offset : {kTransformActiveTable, kTransformPendingTable}) {
    const std::uint8_t* entries = nullptr;
    std::size_t count = 0;
    std::memcpy(&entries, manager + offset, sizeof(entries));
    std::memcpy(&count, manager + offset + sizeof(entries), sizeof(count));
    if (count > kMaxTransformEntries || (count && !entries)) {
      return false;
    }
    for (std::size_t i = 0; i < count; ++i) {
      const auto* entry = entries + i * kTransformEntryBytes;
      void* owner = nullptr;
      std::memcpy(&owner, entry, sizeof(owner));
      bool matches = false;
      for (const auto& range : ranges) {
        if (transform_owner_in_range(owner, range.object, range.size)) {
          matches = true;
          break;
        }
      }
      if (!matches) {
        continue;
      }
      const std::uint8_t* begin = nullptr;
      const std::uint8_t* end = nullptr;
      std::memcpy(&begin, entry + 8, sizeof(begin));
      std::memcpy(&end, entry + 16, sizeof(end));
      if (begin == end) {
        continue;
      }
      const auto span =
          reinterpret_cast<std::uintptr_t>(end) - reinterpret_cast<std::uintptr_t>(begin);
      if (!begin || !end || (span % kTransformRecordBytes) != 0 ||
          span / kTransformRecordBytes > kMaxTransformRecordsPerEntry) {
        return false;
      }
      for (const auto* record = begin; record < end; record += kTransformRecordBytes) {
        TransformRegistration r;
        r.owner = owner;
        std::memcpy(&r.kind, record, sizeof(r.kind));
        std::memcpy(r.callback, record + 8, sizeof(r.callback));
        out.push_back(r);
      }
    }
  }
  return !transform_updating(manager);
}

// Native cancellation can defer erasure. Only a fresh, idle snapshot proves the owners are
// clear. Keep the replica alive for the next frame if any registration survives.
template <class Cancel>
bool drain_transform_subscriptions(std::uint8_t* manager,
                                   std::initializer_list<TransformRange> ranges, Cancel cancel) {
  std::vector<TransformRegistration> registrations;
  if (!collect_transform_registrations(manager, ranges, registrations)) {
    return false;
  }
  if (registrations.empty()) {
    return true;
  }
  for (const auto& registration : registrations) {
    if (transform_updating(manager)) {
      return false;
    }
    cancel(manager, registration.owner, registration.kind, registration.callback);
  }
  registrations.clear();
  return collect_transform_registrations(manager, ranges, registrations) && registrations.empty();
}

// Destructor-path cancellation cannot refuse release. Still cancel every matching registration
// across both tables even when the worker is updating or an unrelated entry is malformed.
template <class Cancel>
std::size_t cancel_transform_registrations(std::uint8_t* manager,
                                           std::initializer_list<TransformRange> ranges,
                                           Cancel cancel) {
  if (!manager) {
    return 0;
  }
  std::vector<TransformRegistration> registrations;
  for (std::size_t offset : {kTransformActiveTable, kTransformPendingTable}) {
    const std::uint8_t* entries = nullptr;
    std::size_t count = 0;
    std::memcpy(&entries, manager + offset, sizeof(entries));
    std::memcpy(&count, manager + offset + sizeof(entries), sizeof(count));
    if (!entries || count == 0) {
      continue;
    }
    for (std::size_t i = 0; i < count; ++i) {
      const auto* entry = entries + i * kTransformEntryBytes;
      void* owner = nullptr;
      std::memcpy(&owner, entry, sizeof(owner));
      bool matches = false;
      for (const auto& range : ranges) {
        if (transform_owner_in_range(owner, range.object, range.size)) {
          matches = true;
          break;
        }
      }
      if (!matches) {
        continue;
      }
      const std::uint8_t* begin = nullptr;
      const std::uint8_t* end = nullptr;
      std::memcpy(&begin, entry + 8, sizeof(begin));
      std::memcpy(&end, entry + 16, sizeof(end));
      if (!begin || !end || end <= begin) {
        continue;
      }
      const auto span =
          reinterpret_cast<std::uintptr_t>(end) - reinterpret_cast<std::uintptr_t>(begin);
      if ((span % kTransformRecordBytes) != 0 ||
          span / kTransformRecordBytes > kMaxTransformRecordsPerEntry) {
        continue;
      }
      for (const auto* record = begin; record < end; record += kTransformRecordBytes) {
        TransformRegistration r;
        r.owner = owner;
        std::memcpy(&r.kind, record, sizeof(r.kind));
        std::memcpy(r.callback, record + 8, sizeof(r.callback));
        registrations.push_back(r);
      }
    }
  }
  for (const auto& registration : registrations) {
    cancel(manager, registration.owner, registration.kind, registration.callback);
  }
  return registrations.size();
}

}  // namespace kcds::game_client
