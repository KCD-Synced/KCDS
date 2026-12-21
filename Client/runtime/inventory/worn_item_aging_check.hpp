// Checks that every worn item in a C_Inventory has a matching record in the person's worn-item
// record list before the game's time-skip aging step runs. Reads the inventory's own item vector
// directly instead of allocating an iterator or calling item-quality getters, so every worn item
// the aging step itself visits is inspected safely.
//
// Portable: the unit test builds it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace kcds::runtime::inventory::worn_aging {

// C_Inventory's item pointer vector iterated by its ForEachItem virtual method (+ 0x20..+ 0x28).
constexpr std::size_t kInventoryItemsBegin = 0x20;
constexpr std::size_t kInventoryItemsEnd = 0x28;
// C_Item fields: its 16-byte GUID at + 56 and its flags byte at + 96 (0x10 means worn).
constexpr std::size_t kItemGuid = 56;
constexpr std::size_t kItemFlags = 96;
constexpr std::uint8_t kWornFlag = 0x10;
// Worn-item record layout: 248 bytes per entry, matching item GUID at + 64.
constexpr std::size_t kRecordBytes = 248;
constexpr std::size_t kRecordGuid = 64;
// Upper bounds for sanity-checking native pointer ranges.
constexpr std::size_t kMostItems = 16384;
constexpr std::size_t kMostRecords = 4096;

inline bool has_worn_record(const void* const* records, const std::uint8_t* item) {
  if (!records || !item) {
    return false;
  }
  const auto* begin = static_cast<const std::uint8_t*>(records[0]);
  const auto* end = static_cast<const std::uint8_t*>(records[1]);
  if (!begin || end <= begin) {
    return false;
  }
  const auto span = static_cast<std::size_t>(end - begin);
  if ((span % kRecordBytes) != 0 || span / kRecordBytes > kMostRecords) {
    return false;
  }
  for (const std::uint8_t* record = begin; record + kRecordBytes <= end; record += kRecordBytes) {
    if (std::memcmp(record + kRecordGuid, item + kItemGuid, 16) == 0) {
      return true;
    }
  }
  return false;
}

// True when every worn item in the inventory's own item vector has a matching record. Returns
// false if the inventory vector is malformed or any worn item lacks a record.
inline bool every_worn_item_has_record(const void* inventory, const void* const* records) {
  if (!inventory || !records) {
    return false;
  }
  const auto* inv_bytes = static_cast<const std::uint8_t*>(inventory);
  const std::uint8_t* raw_begin = nullptr;
  const std::uint8_t* raw_end = nullptr;
  std::memcpy(&raw_begin, inv_bytes + kInventoryItemsBegin, sizeof(raw_begin));
  std::memcpy(&raw_end, inv_bytes + kInventoryItemsEnd, sizeof(raw_end));
  if (raw_begin == raw_end) {
    return true;
  }
  if (!raw_begin || raw_end < raw_begin) {
    return false;
  }
  const auto byte_span = static_cast<std::size_t>(raw_end - raw_begin);
  if ((byte_span % sizeof(void*)) != 0 || byte_span / sizeof(void*) > kMostItems) {
    return false;
  }
  const std::size_t count = byte_span / sizeof(void*);
  for (std::size_t index = 0; index < count; ++index) {
    const std::uint8_t* item = nullptr;
    std::memcpy(&item, raw_begin + index * sizeof(void*), sizeof(item));
    if (!item || (item[kItemFlags] & kWornFlag) == 0) {
      continue;
    }
    if (!has_worn_record(records, item)) {
      return false;
    }
  }
  return true;
}

}  // namespace kcds::runtime::inventory::worn_aging
