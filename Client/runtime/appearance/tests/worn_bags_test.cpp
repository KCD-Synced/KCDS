#include "../worn_bags.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

#include "kcd2s/testkit.hpp"

namespace worn_bags = kcds::runtime::appearance::worn_bags;

namespace {

constexpr std::size_t kGroups = 2568;
constexpr std::size_t kBag = 2578;
constexpr std::size_t kPouch = 2590;
using Actor = std::array<std::uint8_t, 2600>;

int calls = 0;

// The game's setters keep the state they were given.
void set_pouch(void* groups, bool state) {
  static_cast<std::uint8_t*>(groups)[kPouch - kGroups] = state;
  ++calls;
}

void set_bag(void* groups, bool state) {
  static_cast<std::uint8_t*>(groups)[kBag - kGroups] = state;
  ++calls;
}

}  // namespace

KCD2S_TEST(worn_bags, a_replica_is_told_its_owners_state_once) {
  KCD2S_CHECK(worn_bags::install(&set_pouch, &set_bag, nullptr));
  const int body = 0;
  for (int states = 0; states < 4; ++states) {
    Actor owner{};
    owner[kPouch] = states & 1;
    owner[kBag] = states >> 1;
    const std::int64_t field = worn_bags::capture(owner.data());
    KCD2S_CHECK(field != 0);
    // Also with both states 0, as a new actor has them: its body was not told yet.
    Actor replica{};
    calls = 0;
    worn_bags::apply(1, replica.data(), &body, field);
    KCD2S_CHECK(replica == owner);
    KCD2S_CHECK(calls == 2);
    worn_bags::apply(1, replica.data(), &body, field);
    KCD2S_CHECK(calls == 2);
    worn_bags::forget(1);
  }
}

KCD2S_TEST(worn_bags, a_replica_is_told_again_with_a_new_body_or_state) {
  worn_bags::install(&set_pouch, &set_bag, nullptr);
  const int bodies[2] = {};
  Actor owner{};
  Actor replica{};
  worn_bags::apply(1, replica.data(), &bodies[0], worn_bags::capture(owner.data()));
  calls = 0;
  worn_bags::apply(1, replica.data(), &bodies[1], worn_bags::capture(owner.data()));
  KCD2S_CHECK(calls == 2);
  // Its owner takes a pouch.
  owner[kPouch] = 1;
  worn_bags::apply(1, replica.data(), &bodies[1], worn_bags::capture(owner.data()));
  KCD2S_CHECK(calls == 4);
  KCD2S_CHECK(replica == owner);
  // The game gives the replica a state of its own.
  replica[kPouch] = 0;
  worn_bags::apply(1, replica.data(), &bodies[1], worn_bags::capture(owner.data()));
  KCD2S_CHECK(calls == 6);
  KCD2S_CHECK(replica == owner);
  worn_bags::forget(1);
}

KCD2S_TEST(worn_bags, nothing_is_told_without_a_report_a_body_or_a_setter) {
  worn_bags::install(&set_pouch, &set_bag, nullptr);
  const int body = 0;
  Actor owner{};
  owner[kPouch] = 1;
  const std::int64_t field = worn_bags::capture(owner.data());
  Actor replica{};
  calls = 0;
  KCD2S_CHECK(worn_bags::capture(nullptr) == 0);
  worn_bags::apply(1, replica.data(), &body, 0);
  worn_bags::apply(1, replica.data(), nullptr, field);
  KCD2S_CHECK(!worn_bags::install(&set_pouch, nullptr, nullptr));
  worn_bags::apply(1, replica.data(), &body, field);
  KCD2S_CHECK(calls == 0);
}

KCD2S_TEST(worn_bags, unknown_bits_are_rejected_without_calling_setters) {
  KCD2S_CHECK(worn_bags::install(&set_pouch, &set_bag, nullptr));
  const int body = 0;
  Actor replica{};
  calls = 0;
  for (const std::int64_t invalid : {std::int64_t{8}, std::int64_t{9}, std::int64_t{15},
                                     std::int64_t{-1}, std::int64_t{0x105}}) {
    worn_bags::apply(1, replica.data(), &body, invalid);
  }
  KCD2S_CHECK(calls == 0);
  KCD2S_CHECK(replica[kPouch] == 0 && replica[kBag] == 0);
  // A valid report still applies once, and subsequent invalid values do not re-trigger setters.
  Actor owner{};
  owner[kPouch] = 1;
  const std::int64_t valid = worn_bags::capture(owner.data());
  worn_bags::apply(1, replica.data(), &body, valid);
  KCD2S_CHECK(calls == 2);
  KCD2S_CHECK(replica == owner);
  worn_bags::apply(1, replica.data(), &body, valid | std::int64_t{8});
  worn_bags::apply(1, replica.data(), &body, std::int64_t{-1});
  KCD2S_CHECK(calls == 2);
  KCD2S_CHECK(replica == owner);
  worn_bags::forget(1);
}
