// Worn-item aging checks every worn item in C_Inventory's own vector against the record list
// without calling into item-quality getters or skipping worn-only items.
#include "../worn_item_aging_check.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

#include "kcd2s/testkit.hpp"

using kcds::runtime::inventory::worn_aging::every_worn_item_has_record;
using kcds::runtime::inventory::worn_aging::has_worn_record;
using kcds::runtime::inventory::worn_aging::kInventoryItemsBegin;
using kcds::runtime::inventory::worn_aging::kInventoryItemsEnd;
using kcds::runtime::inventory::worn_aging::kItemFlags;
using kcds::runtime::inventory::worn_aging::kItemGuid;
using kcds::runtime::inventory::worn_aging::kRecordBytes;
using kcds::runtime::inventory::worn_aging::kRecordGuid;
using kcds::runtime::inventory::worn_aging::kWornFlag;

namespace {

struct FakeItem {
  alignas(16) std::uint8_t bytes[128]{};

  FakeItem(std::uint8_t guid_tag, bool worn) {
    std::memset(bytes + kItemGuid, guid_tag, 16);
    bytes[kItemFlags] = worn ? kWornFlag : 0;
  }
};

struct FakeRecord {
  alignas(8) std::uint8_t bytes[kRecordBytes]{};

  explicit FakeRecord(std::uint8_t guid_tag) {
    std::memset(bytes + kRecordGuid, guid_tag, 16);
  }
};
static_assert(sizeof(FakeRecord) == kRecordBytes, "FakeRecord must match native record stride");

struct FakeInventory {
  alignas(16) std::uint8_t bytes[64]{};

  void set_items(void* const* begin, void* const* end) {
    std::memcpy(bytes + kInventoryItemsBegin, &begin, sizeof(begin));
    std::memcpy(bytes + kInventoryItemsEnd, &end, sizeof(end));
  }
};

}  // namespace

KCD2S_TEST(worn_item_aging, allows_when_every_worn_item_has_a_record) {
  FakeItem coat(0x11, true);
  FakeItem apple(0x22, false);
  FakeItem boots(0x33, true);
  void* items[] = {coat.bytes, apple.bytes, boots.bytes};

  FakeInventory inventory;
  inventory.set_items(items, items + 3);

  FakeRecord records_buf[] = {FakeRecord(0x33), FakeRecord(0x11)};
  const void* records[] = {records_buf[0].bytes, records_buf[0].bytes + sizeof(records_buf)};

  KCD2S_CHECK(every_worn_item_has_record(inventory.bytes, records));
}

KCD2S_TEST(worn_item_aging, rejects_worn_item_missing_from_records) {
  FakeItem coat(0x11, true);
  FakeItem worn_without_record(0x44, true);
  void* items[] = {coat.bytes, worn_without_record.bytes};

  FakeInventory inventory;
  inventory.set_items(items, items + 2);

  FakeRecord records_buf[] = {FakeRecord(0x11)};
  const void* records[] = {records_buf[0].bytes, records_buf[0].bytes + sizeof(records_buf)};

  KCD2S_CHECK(!every_worn_item_has_record(inventory.bytes, records));
}

KCD2S_TEST(worn_item_aging, allows_empty_inventory_and_rejects_empty_records_with_worn_item) {
  FakeInventory empty;
  const void* empty_records[] = {nullptr, nullptr};
  KCD2S_CHECK(every_worn_item_has_record(empty.bytes, empty_records));

  FakeItem hat(0x55, true);
  void* items[] = {hat.bytes};
  FakeInventory with_hat;
  with_hat.set_items(items, items + 1);
  KCD2S_CHECK(!every_worn_item_has_record(with_hat.bytes, empty_records));
}

KCD2S_TEST(worn_item_aging, rejects_malformed_record_and_item_ranges) {
  FakeItem hat(0x66, true);
  void* items[] = {hat.bytes};
  FakeInventory inventory;
  inventory.set_items(items, items + 1);

  // Unaligned record span cannot be trusted.
  alignas(16) std::uint8_t raw_records[kRecordBytes + 5]{};
  std::memset(raw_records + kRecordGuid, 0x66, 16);
  const void* unaligned_records[] = {raw_records, raw_records + kRecordBytes + 5};
  KCD2S_CHECK(!has_worn_record(unaligned_records, hat.bytes));
  KCD2S_CHECK(!every_worn_item_has_record(inventory.bytes, unaligned_records));

  // Inverted item vector range.
  FakeInventory bad_inventory;
  bad_inventory.set_items(items + 1, items);
  FakeRecord ok_record(0x66);
  const void* valid_records[] = {ok_record.bytes, ok_record.bytes + sizeof(ok_record)};
  KCD2S_CHECK(!every_worn_item_has_record(bad_inventory.bytes, valid_records));
}
