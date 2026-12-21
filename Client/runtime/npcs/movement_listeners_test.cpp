// A freed movement task is taken out of the navigation module's listeners; other lists are left.
#include "movement_listeners.hpp"

#include <cstdint>
#include <map>
#include <vector>

#include "kcd2s/testkit.hpp"

using kcds::runtime::npcs::keep_live_movement_tasks;
using kcds::runtime::npcs::keep_live_tasks;
using kcds::runtime::npcs::remove_listener_entry;

namespace {

int task_table = 0;
int other_table = 0;

struct Tables {
  std::map<void*, const void*> of;
  const void* operator()(void* listener) const {
    const auto found = of.find(listener);
    return found == of.end() ? nullptr : found->second;
  }
};

}  // namespace

KCD2S_TEST(movement_listeners, freed_tasks_are_taken_out_in_order) {
  int a = 0;
  int b = 0;
  int c = 0;
  int d = 0;
  Tables tables;
  tables.of[&a] = &task_table;
  // Its memory taken by another object: another vtable.
  tables.of[&b] = &other_table;
  tables.of[&c] = &task_table;
  // Its memory gone: nothing readable.
  void* list[] = {&a, &b, &c, &d};
  const std::size_t kept = keep_live_tasks(list, 4, &task_table, tables);
  KCD2S_CHECK_EQ(kept, std::size_t(2));
  KCD2S_CHECK(list[0] == &a);
  KCD2S_CHECK(list[1] == &c);
}

KCD2S_TEST(movement_listeners, a_list_without_a_task_is_left_as_it_is) {
  int a = 0;
  int b = 0;
  Tables tables;
  tables.of[&a] = &other_table;
  tables.of[&b] = &other_table;
  void* list[] = {&a, &b};
  KCD2S_CHECK_EQ(keep_live_tasks(list, 2, &task_table, tables), std::size_t(2));
  KCD2S_CHECK(list[0] == &a);
  KCD2S_CHECK(list[1] == &b);
  KCD2S_CHECK_EQ(keep_live_tasks(list, 0, &task_table, tables), std::size_t(0));
}

KCD2S_TEST(movement_listeners, live_tasks_stay) {
  int a = 0;
  int b = 0;
  Tables tables;
  tables.of[&a] = &task_table;
  tables.of[&b] = &task_table;
  void* list[] = {&a, &b};
  KCD2S_CHECK_EQ(keep_live_tasks(list, 2, &task_table, tables), std::size_t(2));
}

KCD2S_TEST(movement_listeners, known_nav_list_clears_when_all_tasks_are_freed) {
  int a = 0;
  int b = 0;
  void* list[] = {&a, &b};
  std::vector<void*> dropped;
  const std::size_t kept = keep_live_movement_tasks(
      list, 2, true, [](void*) { return false; }, [](void*) { return false; },
      [&](void* listener) { dropped.push_back(listener); });
  KCD2S_CHECK_EQ(kept, std::size_t(0));
  KCD2S_CHECK_EQ(dropped.size(), std::size_t(2));
  KCD2S_CHECK(dropped[0] == &a);
  KCD2S_CHECK(dropped[1] == &b);
}

KCD2S_TEST(movement_listeners, drops_task_whose_agent_is_invalid_even_with_matching_vtable) {
  int live = 0;
  int dead_agent = 0;
  void* list[] = {&live, &dead_agent};
  std::vector<void*> dropped;
  const std::size_t kept = keep_live_movement_tasks(
      list, 2, false, [](void*) { return true; }, [&](void* p) { return p == &live; },
      [&](void* listener) { dropped.push_back(listener); });
  KCD2S_CHECK_EQ(kept, std::size_t(1));
  KCD2S_CHECK(list[0] == &live);
  KCD2S_CHECK_EQ(dropped.size(), std::size_t(1));
  KCD2S_CHECK(dropped[0] == &dead_agent);
}

KCD2S_TEST(movement_listeners, remove_listener_entry_updates_cursor_and_ignores_missing) {
  int a = 0;
  int b = 0;
  int c = 0;
  int missing = 0;
  void* list[] = {&a, &b, &c};
  std::int32_t cursor = 2;

  // Missing element leaves list and cursor unchanged without underflowing.
  KCD2S_CHECK_EQ(remove_listener_entry(list, 3, &missing, &cursor), std::size_t(3));
  KCD2S_CHECK_EQ(cursor, std::int32_t(2));

  // Removing an element below the reverse-iteration cursor shifts the cursor down.
  KCD2S_CHECK_EQ(remove_listener_entry(list, 3, &a, &cursor), std::size_t(2));
  KCD2S_CHECK(list[0] == &b);
  KCD2S_CHECK(list[1] == &c);
  KCD2S_CHECK_EQ(cursor, std::int32_t(1));

  // Removing the element at the cursor itself leaves the cursor at the same index.
  KCD2S_CHECK_EQ(remove_listener_entry(list, 2, &c, &cursor), std::size_t(1));
  KCD2S_CHECK(list[0] == &b);
  KCD2S_CHECK_EQ(cursor, std::int32_t(1));
}
