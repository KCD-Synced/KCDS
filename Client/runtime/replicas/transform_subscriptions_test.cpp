// Transform subscription matching covers an AIObject and its transform provider slot, leaves
// adjacent objects untouched, and ignores malformed native vectors.
#include "transform_subscriptions.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

#include "kcd2s/testkit.hpp"

using kcds::game_client::collect_transform_registrations;
using kcds::game_client::kAIObjectBytes;
using kcds::game_client::kAIObjectTransformProvider;
using kcds::game_client::kTransformActiveTable;
using kcds::game_client::kTransformEntryBytes;
using kcds::game_client::kTransformPendingTable;
using kcds::game_client::kTransformRecordBytes;
using kcds::game_client::transform_owner_in_range;
using kcds::game_client::TransformRegistration;

namespace {

struct FakeRecord {
  alignas(8) std::uint8_t bytes[kTransformRecordBytes]{};

  FakeRecord(int kind, std::uint8_t tag) {
    std::memcpy(bytes, &kind, sizeof(kind));
    std::memset(bytes + 8, tag, 32);
  }
};

struct FakeEntry {
  alignas(8) std::uint8_t bytes[kTransformEntryBytes]{};

  FakeEntry(void* owner, const std::uint8_t* begin, const std::uint8_t* end) {
    std::memcpy(bytes, &owner, sizeof(owner));
    std::memcpy(bytes + 8, &begin, sizeof(begin));
    std::memcpy(bytes + 16, &end, sizeof(end));
  }
};

void set_table(std::uint8_t* manager, std::size_t offset, const FakeEntry* entries,
               std::size_t count) {
  std::memcpy(manager + offset, &entries, sizeof(entries));
  std::memcpy(manager + offset + sizeof(entries), &count, sizeof(count));
}

}  // namespace

KCD2S_TEST(transform_subscriptions, range_covers_ai_object_and_provider_slot) {
  alignas(16) std::uint8_t ai_object[64]{};
  KCD2S_CHECK(transform_owner_in_range(ai_object, ai_object, kAIObjectBytes));
  KCD2S_CHECK(
      transform_owner_in_range(ai_object + kAIObjectTransformProvider, ai_object, kAIObjectBytes));
  KCD2S_CHECK(transform_owner_in_range(ai_object + kAIObjectBytes - 1, ai_object, kAIObjectBytes));
  KCD2S_CHECK(!transform_owner_in_range(ai_object + kAIObjectBytes, ai_object, kAIObjectBytes));
  KCD2S_CHECK(!transform_owner_in_range(ai_object + kAIObjectTransformProvider, ai_object, 1));
  KCD2S_CHECK(!transform_owner_in_range(nullptr, ai_object, kAIObjectBytes));
  KCD2S_CHECK(!transform_owner_in_range(ai_object, nullptr, kAIObjectBytes));
  KCD2S_CHECK(!transform_owner_in_range(ai_object, ai_object, 0));
}

KCD2S_TEST(transform_subscriptions, collects_active_and_pending_for_ai_object_span) {
  alignas(16) std::uint8_t ai_object[64]{};
  alignas(16) std::uint8_t neighbor[32]{};
  FakeRecord active_records[] = {FakeRecord(2, 0x11), FakeRecord(5, 0x22)};
  FakeRecord provider_slot_records[] = {FakeRecord(4, 0x33)};
  FakeRecord neighbor_records[] = {FakeRecord(1, 0x44)};

  FakeEntry active_entries[] = {
      FakeEntry(ai_object, active_records[0].bytes,
                active_records[0].bytes + sizeof(active_records)),
      FakeEntry(neighbor, neighbor_records[0].bytes,
                neighbor_records[0].bytes + sizeof(neighbor_records)),
  };
  FakeEntry pending_entries[] = {
      FakeEntry(ai_object + kAIObjectTransformProvider, provider_slot_records[0].bytes,
                provider_slot_records[0].bytes + sizeof(provider_slot_records)),
  };

  alignas(16) std::uint8_t manager[128]{};
  set_table(manager, kTransformActiveTable, active_entries, 2);
  set_table(manager, kTransformPendingTable, pending_entries, 1);

  std::vector<TransformRegistration> found;
  collect_transform_registrations(manager, ai_object, kAIObjectBytes, found);
  KCD2S_CHECK_EQ(found.size(), std::size_t(3));
  KCD2S_CHECK(found[0].owner == ai_object);
  KCD2S_CHECK_EQ(found[0].kind, 2);
  KCD2S_CHECK_EQ(found[0].callback[0], std::uint8_t(0x11));
  KCD2S_CHECK(found[1].owner == ai_object);
  KCD2S_CHECK_EQ(found[1].kind, 5);
  KCD2S_CHECK_EQ(found[1].callback[0], std::uint8_t(0x22));
  KCD2S_CHECK(found[2].owner == ai_object + kAIObjectTransformProvider);
  KCD2S_CHECK_EQ(found[2].kind, 4);
  KCD2S_CHECK_EQ(found[2].callback[0], std::uint8_t(0x33));
}

KCD2S_TEST(transform_subscriptions, ignores_malformed_and_empty_tables) {
  alignas(16) std::uint8_t ai_object[32]{};
  alignas(16) std::uint8_t raw_records[kTransformRecordBytes + 7]{};
  FakeEntry bad_entries[] = {
      // Inverted range.
      FakeEntry(ai_object, raw_records + kTransformRecordBytes, raw_records),
      // Unaligned record span.
      FakeEntry(ai_object, raw_records, raw_records + kTransformRecordBytes + 7),
      // Null begin pointer.
      FakeEntry(ai_object, nullptr, raw_records),
  };

  alignas(16) std::uint8_t manager[128]{};
  set_table(manager, kTransformActiveTable, bad_entries, 3);
  set_table(manager, kTransformPendingTable, nullptr, 5);

  std::vector<TransformRegistration> found;
  collect_transform_registrations(manager, ai_object, kAIObjectBytes, found);
  KCD2S_CHECK_EQ(found.size(), std::size_t(0));
}
