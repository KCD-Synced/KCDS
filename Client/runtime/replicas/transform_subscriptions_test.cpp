// Transform subscription matching covers an AIObject and its transform provider slot, leaves
// adjacent objects untouched, and ignores malformed native vectors.
#include "transform_subscriptions.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

#include "kcd2s/testkit.hpp"

using kcds::game_client::collect_transform_registrations;
using kcds::game_client::drain_transform_subscriptions;
using kcds::game_client::kAIObjectBytes;
using kcds::game_client::kAIObjectTransformProvider;
using kcds::game_client::kTransformActiveTable;
using kcds::game_client::kTransformEntryBytes;
using kcds::game_client::kTransformPendingTable;
using kcds::game_client::kTransformRecordBytes;
using kcds::game_client::kTransformUpdatingFlag;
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
  KCD2S_CHECK(collect_transform_registrations(manager, {{ai_object, kAIObjectBytes}}, found));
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

KCD2S_TEST(transform_subscriptions, malformed_tables_cannot_confirm_retirement) {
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
  std::vector<TransformRegistration> found;
  for (const auto& entry : bad_entries) {
    set_table(manager, kTransformActiveTable, &entry, 1);
    KCD2S_CHECK(!collect_transform_registrations(manager, {{ai_object, kAIObjectBytes}}, found));
  }
  set_table(manager, kTransformActiveTable, nullptr, 0);
  set_table(manager, kTransformPendingTable, nullptr, 5);
  KCD2S_CHECK(!collect_transform_registrations(manager, {{ai_object, kAIObjectBytes}}, found));
  set_table(manager, kTransformPendingTable, nullptr, 0);
  KCD2S_CHECK(collect_transform_registrations(manager, {{ai_object, kAIObjectBytes}}, found));
  KCD2S_CHECK_EQ(found.size(), std::size_t(0));
}

KCD2S_TEST(transform_subscriptions, an_ignored_cancellation_keeps_the_body_until_retry) {
  std::uint8_t manager[128]{}, actor{};
  FakeRecord record(3, 0x11);
  FakeEntry entry(&actor, record.bytes, record.bytes + sizeof(record.bytes));
  set_table(manager, kTransformActiveTable, &entry, 1);
  const auto ignored = [](auto...) {};
  KCD2S_CHECK(!drain_transform_subscriptions(manager, {{&actor, 1}}, ignored));
  const auto remove = [&](auto* table, void* owner, int kind, const void* callback) {
    KCD2S_CHECK(owner == &actor);
    KCD2S_CHECK_EQ(kind, 3);
    KCD2S_CHECK(std::memcmp(callback, record.bytes + 8, 32) == 0);
    set_table(table, kTransformActiveTable, nullptr, 0);
  };
  KCD2S_CHECK(drain_transform_subscriptions(manager, {{&actor, 1}}, remove));
}

KCD2S_TEST(transform_subscriptions, a_busy_worker_defers_retirement_even_without_registrations) {
  std::uint8_t manager[128]{};
  int player;
  unsigned calls = 0;
  const auto cancel = [&](auto...) { ++calls; };
  manager[kTransformUpdatingFlag] = 1;
  KCD2S_CHECK(!drain_transform_subscriptions(manager, {{&player, sizeof(player)}}, cancel));
  manager[kTransformUpdatingFlag] = 0;
  KCD2S_CHECK(drain_transform_subscriptions(manager, {{&player, sizeof(player)}}, cancel));
  KCD2S_CHECK_EQ(calls, 0u);
}

KCD2S_TEST(transform_subscriptions, retirement_waits_for_pending_provider_after_compaction) {
  std::uint8_t manager[128]{};
  std::uint8_t actor[64]{}, npc[kAIObjectBytes]{}, provider{}, other{};
  FakeRecord record(2, 0x11);
  const auto* end = record.bytes + sizeof(record.bytes);
  FakeEntry active[] = {
      {actor + 8, record.bytes, end}, {npc, record.bytes, end}, {&other, record.bytes, end}};
  FakeEntry pending(&provider, record.bytes, end);
  set_table(manager, kTransformActiveTable, active, 3);
  set_table(manager, kTransformPendingTable, &pending, 1);
  const std::initializer_list<kcds::game_client::TransformRange> ranges = {
      {actor, sizeof(actor)}, {npc, sizeof(npc)}, {&provider, 1}};
  unsigned calls = 0;
  const auto cancel = [&](auto* table, void* owner, int, const void*) {
    ++calls;
    if (owner == actor + 8) {
      set_table(table, kTransformActiveTable, active + 1, 2);
    } else if (owner == npc) {
      set_table(table, kTransformActiveTable, active + 2, 1);
    }
  };
  KCD2S_CHECK(!drain_transform_subscriptions(manager, ranges, cancel));
  KCD2S_CHECK_EQ(calls, 3u);
  set_table(manager, kTransformPendingTable, nullptr, 0);
  KCD2S_CHECK(drain_transform_subscriptions(manager, ranges, cancel));
  KCD2S_CHECK_EQ(calls, 3u);
}

KCD2S_TEST(transform_subscriptions, update_during_cancellation_stops_the_batch) {
  std::uint8_t manager[128]{}, actor{};
  FakeRecord records[] = {{1, 0x11}, {2, 0x22}};
  FakeEntry entry(&actor, records[0].bytes, records[1].bytes + kTransformRecordBytes);
  set_table(manager, kTransformActiveTable, &entry, 1);
  unsigned calls = 0;
  const auto cancel = [&](auto* table, void*, int, const void*) {
    ++calls;
    table[kTransformUpdatingFlag] = 1;
  };
  KCD2S_CHECK(!drain_transform_subscriptions(manager, {{&actor, 1}}, cancel));
  KCD2S_CHECK_EQ(calls, 1u);
}

KCD2S_TEST(transform_subscriptions, unconditional_cancel_runs_while_updating_and_skips_bad_entry) {
  alignas(16) std::uint8_t ai_object[kAIObjectBytes]{};
  alignas(16) std::uint8_t raw_bad[kTransformRecordBytes + 3]{};
  FakeRecord good_record(7, 0x55);
  FakeEntry active_entries[] = {
      // Malformed unaligned entry must not prevent cancelling the valid entry after it.
      FakeEntry(ai_object, raw_bad, raw_bad + kTransformRecordBytes + 3),
      FakeEntry(ai_object, good_record.bytes, good_record.bytes + sizeof(good_record.bytes)),
  };
  alignas(16) std::uint8_t manager[128]{};
  set_table(manager, kTransformActiveTable, active_entries, 2);
  manager[kTransformUpdatingFlag] = 1;
  unsigned calls = 0;
  const auto cancel = [&](auto*, void* owner, int kind, const void* callback) {
    ++calls;
    KCD2S_CHECK(owner == ai_object);
    KCD2S_CHECK_EQ(kind, 7);
    KCD2S_CHECK(std::memcmp(callback, good_record.bytes + 8, 32) == 0);
  };
  KCD2S_CHECK_EQ(kcds::game_client::cancel_transform_registrations(
                     manager, {{ai_object, kAIObjectBytes}}, cancel),
                 std::size_t(1));
  KCD2S_CHECK_EQ(calls, 1u);
}
