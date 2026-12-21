// The game's transform manager: owners (actors, AI objects) whose position its update, on a
// worker thread, reads each frame for their subscribers.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace kcds::game_client {

// Cancels every transform subscription whose owner lies in the `size` bytes at `object` (the
// object and the interfaces inside it), before the object is freed. Returns how many were
// cancelled.
std::size_t cancel_transform_subscriptions(const void* object, std::size_t size);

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

// Snapshots every transform subscription in the manager's active and pending owner vectors whose
// owner lies within the `size` bytes at `object`. Safe against empty or malformed ranges.
inline void collect_transform_registrations(const std::uint8_t* manager, const void* object,
                                            std::size_t size,
                                            std::vector<TransformRegistration>& out) {
  if (!manager || !object || size == 0) {
    return;
  }
  for (std::size_t offset : {kTransformActiveTable, kTransformPendingTable}) {
    const std::uint8_t* entries = nullptr;
    std::size_t count = 0;
    std::memcpy(&entries, manager + offset, sizeof(entries));
    std::memcpy(&count, manager + offset + sizeof(entries), sizeof(count));
    if (!entries || count == 0 || count > kMaxTransformEntries) {
      continue;
    }
    for (std::size_t i = 0; i < count; ++i) {
      const auto* entry = entries + i * kTransformEntryBytes;
      void* owner = nullptr;
      std::memcpy(&owner, entry, sizeof(owner));
      if (!transform_owner_in_range(owner, object, size)) {
        continue;
      }
      const std::uint8_t* begin = nullptr;
      const std::uint8_t* end = nullptr;
      std::memcpy(&begin, entry + 8, sizeof(begin));
      std::memcpy(&end, entry + 16, sizeof(end));
      if (!begin || end < begin) {
        continue;
      }
      const auto span = static_cast<std::size_t>(end - begin);
      if (span == 0 || (span % kTransformRecordBytes) != 0 ||
          span / kTransformRecordBytes > kMaxTransformRecordsPerEntry) {
        continue;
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
}

}  // namespace kcds::game_client
