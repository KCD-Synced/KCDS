#include "../memory_pak_registry.hpp"

#include "kcd2s/testkit.hpp"

using kcds::runtime::assets::memory_paks::MemoryPakRegistry;

namespace {

using Block = MemoryPakRegistry::Block;

Block* mount(MemoryPakRegistry& registry, const std::string& name) {
  Block* mounted = nullptr;
  registry.open(name, [&](Block* block) {
    mounted = block;
    return char{1};
  });
  return mounted;
}

}  // namespace

KCD2S_TEST(memory_pak_registry, a_hundred_rejoins_share_one_block) {
  MemoryPakRegistry registry({3});
  const auto name = registry.provide_virtual("server/stream", {1, 2, 3});
  Block* original = mount(registry, name);
  KCD2S_CHECK(original != nullptr);
  for (int join = 0; join < 100; ++join) {
    const auto next = registry.provide_virtual("server/stream", {1, 2, 3});
    KCD2S_CHECK(next != name);
    KCD2S_CHECK(mount(registry, next) == original);
  }
  const auto stats = registry.stats();
  KCD2S_CHECK_EQ(stats.bytes, std::size_t{3});
  KCD2S_CHECK_EQ(stats.blocks, std::size_t{1});
  KCD2S_CHECK_EQ(stats.generations, std::size_t{101});
}

KCD2S_TEST(memory_pak_registry, reverting_gets_a_new_name_and_the_original_bytes) {
  MemoryPakRegistry registry({});
  const auto first = registry.provide_virtual("a/pack", {1});
  Block* v1 = mount(registry, first);
  const auto changed = registry.provide_virtual("a/pack", {2});
  Block* v2 = mount(registry, changed);
  const auto reverted = registry.provide_virtual("a/pack", {1});
  KCD2S_CHECK(first != changed && first != reverted && changed != reverted);
  KCD2S_CHECK(v1 && v2 && v1 != v2);
  KCD2S_CHECK(mount(registry, reverted) == v1);
  KCD2S_CHECK(mount(registry, first) == v1);
  KCD2S_CHECK(mount(registry, changed) == v2);
  KCD2S_CHECK_EQ(registry.stats().bytes, std::size_t{2});
  KCD2S_CHECK_EQ(registry.stats().blocks, std::size_t{2});
}

KCD2S_TEST(memory_pak_registry, normalized_names_and_studio_replacements_keep_old_blocks_live) {
  MemoryPakRegistry registry({});
  const auto name = registry.provide_virtual("My/Pack", {1});
  Block* first = mount(registry, name);
  KCD2S_CHECK(mount(registry, "Data/KCDS-Memory/1/my/PACK.pak") == first);
  KCD2S_CHECK(mount(registry, name + ".old") == nullptr);
  KCD2S_CHECK(registry.provide("levels/studio/level.pak", {2}));
  Block* old = mount(registry, "DATA\\Levels\\Studio\\Level.pak");
  KCD2S_CHECK(registry.provide("LEVELS/STUDIO/LEVEL.PAK", {1}));
  KCD2S_CHECK(mount(registry, "data/levels/studio/level.pak") == first);
  KCD2S_CHECK(registry.owns(old));
  KCD2S_CHECK(old && old->data[0] == 2);
  KCD2S_CHECK(!registry.owns(&registry));
  KCD2S_CHECK(!registry.owns(nullptr));
}

KCD2S_TEST(memory_pak_registry, rejects_sizes_that_cannot_fit_the_game_field) {
  KCD2S_CHECK(MemoryPakRegistry::valid_size(INT32_MAX));
  KCD2S_CHECK(!MemoryPakRegistry::valid_size(std::size_t{INT32_MAX} + 1));
  KCD2S_CHECK(!MemoryPakRegistry::valid_size(SIZE_MAX));
  MemoryPakRegistry registry({});
  KCD2S_CHECK(registry.provide_virtual("empty", {}).empty());
  KCD2S_CHECK_EQ(registry.stats().blocks, std::size_t{0});
}

KCD2S_TEST(memory_pak_registry, copy_checks_both_ends_without_wrapping) {
  MemoryPakRegistry registry({});
  Block* block = mount(registry, registry.provide_virtual("pack", {1, 2, 3}));
  KCD2S_CHECK(block);
  if (!block) {
    return;
  }
  std::uint8_t out[2] = {};
  KCD2S_CHECK(block->copy(out, 1, 2));
  KCD2S_CHECK(block->copy(nullptr, 3, 0));
  KCD2S_CHECK(!block->copy(nullptr, 0, 1));
  KCD2S_CHECK(!block->copy(out, 2, 2));
  KCD2S_CHECK(!block->copy(out, 4, 0));
  KCD2S_CHECK(!block->copy(out, SIZE_MAX, 1));
  KCD2S_CHECK(!block->copy(out, 1, SIZE_MAX));
  KCD2S_CHECK(out[0] == 2 && out[1] == 3);
}

KCD2S_TEST(memory_pak_registry, budget_rejection_keeps_the_live_block_and_name) {
  MemoryPakRegistry registry({3});
  const auto name = registry.provide_virtual("pack", {1, 2});
  Block* live = mount(registry, name);
  KCD2S_CHECK(registry.provide_virtual("another", {3, 4}).empty());
  KCD2S_CHECK(!registry.discard_virtual(name));
  KCD2S_CHECK(registry.owns(live));
  KCD2S_CHECK(mount(registry, name) == live);
  KCD2S_CHECK_EQ(registry.stats().bytes, std::size_t{2});
  KCD2S_CHECK_EQ(registry.stats().generations, std::size_t{1});
  KCD2S_CHECK(!registry.prepare_unload());
}

KCD2S_TEST(memory_pak_registry, blocks_and_names_have_independent_limits) {
  MemoryPakRegistry registry({8, 1, 2});
  const auto name = registry.provide_virtual("a", {1});
  KCD2S_CHECK(!name.empty());
  KCD2S_CHECK(registry.provide_virtual("b", {2}).empty());
  KCD2S_CHECK(!registry.provide_virtual("c", {1}).empty());
  KCD2S_CHECK(registry.provide_virtual("d", {1}).empty());
  KCD2S_CHECK(registry.discard_virtual(name));
  KCD2S_CHECK(!registry.provide_virtual("d", {1}).empty());
  KCD2S_CHECK_EQ(registry.stats().blocks, std::size_t{1});
}

KCD2S_TEST(memory_pak_registry, a_swap_check_does_not_close_the_registry_or_commit_the_swap) {
  MemoryPakRegistry registry({2});
  const std::string path = "levels/studio/level.pak";
  KCD2S_CHECK(!registry.provide(path, {1, 2, 3}));
  KCD2S_CHECK(registry.provide(path, {1}));
  KCD2S_CHECK(registry.can_unload());
  // A mount between the initial check and the loader's callback must still veto the swap.
  Block* live = mount(registry, path);
  KCD2S_CHECK(live);
  KCD2S_CHECK(!registry.can_unload());
  KCD2S_CHECK(!registry.prepare_unload());
  KCD2S_CHECK(registry.provide(path, {2}));
  KCD2S_CHECK(mount(registry, path) != nullptr);
  KCD2S_CHECK(registry.owns(live));
}

KCD2S_TEST(memory_pak_registry, failed_opens_return_their_budget_and_cancel_unused_names) {
  MemoryPakRegistry registry({2, 1, 1});
  const auto name = registry.provide_virtual("bad", {1, 2});
  const auto failed = registry.open(name, [&](Block* block) {
    KCD2S_CHECK(registry.owns(block));
    KCD2S_CHECK(!registry.discard_virtual(name));
    KCD2S_CHECK(!registry.can_unload());
    KCD2S_CHECK(!registry.prepare_unload());
    return char{0};
  });
  KCD2S_CHECK(failed && *failed == 0);
  KCD2S_CHECK(mount(registry, name) == nullptr);
  KCD2S_CHECK_EQ(registry.stats().bytes, std::size_t{0});
  KCD2S_CHECK_EQ(registry.stats().blocks, std::size_t{0});
  KCD2S_CHECK_EQ(registry.stats().generations, std::size_t{0});
  const auto next = registry.provide_virtual("bad", {3, 4});
  KCD2S_CHECK(name != next);
  KCD2S_CHECK(registry.discard_virtual(next));
  KCD2S_CHECK(!registry.discard_virtual(next));
  KCD2S_CHECK(registry.can_unload());
  KCD2S_CHECK(registry.prepare_unload());
  KCD2S_CHECK(registry.provide_virtual("late", {1}).empty());
}

KCD2S_TEST(memory_pak_registry, failed_opens_cannot_retire_a_successful_handoff) {
  MemoryPakRegistry registry({});
  const auto name = registry.provide_virtual("one", {3});
  const auto alias = registry.provide_virtual("two", {3});
  registry.open(name, [&](Block* block) {
    KCD2S_CHECK(mount(registry, name) == block);
    return char{0};
  });
  registry.open(alias, [](Block*) { return char{0}; });
  KCD2S_CHECK(mount(registry, alias) == nullptr);
  KCD2S_CHECK(registry.owns(mount(registry, name)));
  KCD2S_CHECK_EQ(registry.stats().bytes, std::size_t{1});
  KCD2S_CHECK_EQ(registry.stats().generations, std::size_t{1});
}

KCD2S_TEST(memory_pak_registry, a_reference_retained_on_failure_prevents_reclamation) {
  MemoryPakRegistry registry({1});
  const auto name = registry.provide_virtual("pack", {1});
  Block* retained = nullptr;
  registry.open(name, [&](Block* block) {
    retained = block;
    block->references = Block::kInitialReferences + 1;
    return char{0};
  });
  KCD2S_CHECK(registry.owns(retained));
  KCD2S_CHECK_EQ(registry.stats().generations, std::size_t{0});
  KCD2S_CHECK(registry.provide_virtual("other", {2}).empty());
  KCD2S_CHECK(!registry.prepare_unload());
}

KCD2S_TEST(memory_pak_registry, replacing_a_studio_path_during_an_open_keeps_the_handoff) {
  MemoryPakRegistry registry({});
  const std::string path = "levels/studio/level.pak";
  KCD2S_CHECK(registry.provide(path, {1}));
  Block* first = nullptr;
  registry.open(path, [&](Block* block) {
    first = block;
    KCD2S_CHECK(registry.provide(path, {2}));
    KCD2S_CHECK(registry.owns(first));
    return char{1};
  });
  Block* second = mount(registry, path);
  KCD2S_CHECK(registry.owns(first));
  KCD2S_CHECK(second && second != first && second->data[0] == 2);
  KCD2S_CHECK_EQ(registry.stats().blocks, std::size_t{2});
}

// An archive of the game's takes a reference to its bytes and gives it back when it is closed.
void hold(Block* block) {
  block->references = block->references + 1;
}

bool let_go(Block* block) {
  block->references = block->references - 1;
  return true;
}

KCD2S_TEST(memory_pak_registry, a_closed_pack_gives_its_bytes_back) {
  MemoryPakRegistry registry({3});
  const auto name = registry.provide_virtual("pack", {1, 2, 3});
  KCD2S_CHECK(!registry.close_virtual(name, [] { return true; }));
  Block* block = mount(registry, name);
  hold(block);
  KCD2S_CHECK(!registry.close_virtual(name, [] { return false; }));
  // The game knows no pack by this name and says it is closed.
  KCD2S_CHECK(!registry.close_virtual(name, [] { return true; }));
  KCD2S_CHECK(registry.owns(block) && !registry.can_unload());
  KCD2S_CHECK(registry.close_virtual(name, [&] { return let_go(block); }));
  KCD2S_CHECK(!registry.owns(block) && registry.can_unload());
  KCD2S_CHECK_EQ(registry.stats().bytes, std::size_t{0});
  KCD2S_CHECK(!registry.provide_virtual("pack", {4, 5, 6}).empty());
}

KCD2S_TEST(memory_pak_registry, a_closed_pack_keeps_bytes_the_game_or_another_pack_still_uses) {
  MemoryPakRegistry registry({});
  const auto held = registry.provide_virtual("held", {1});
  Block* block = mount(registry, held);
  hold(block);
  hold(block);
  KCD2S_CHECK(registry.close_virtual(held, [&] { return let_go(block); }));
  KCD2S_CHECK(registry.owns(block) && !registry.can_unload());
  let_go(block);
  KCD2S_CHECK(registry.can_unload() && !registry.owns(block));

  const auto first = registry.provide_virtual("first", {2});
  const auto second = registry.provide_virtual("second", {2});
  Block* shared = mount(registry, first);
  KCD2S_CHECK(mount(registry, second) == shared);
  hold(shared);
  hold(shared);
  KCD2S_CHECK(registry.close_virtual(first, [&] { return let_go(shared); }));
  KCD2S_CHECK(registry.owns(shared));
  KCD2S_CHECK(registry.close_virtual(second, [&] { return let_go(shared); }));
  KCD2S_CHECK(!registry.owns(shared));
}
