#include "../retired_entities.hpp"

#include <string>
#include <vector>

#include "kcd2s/testkit.hpp"

using kcds::runtime::props::retired::kRetireFrames;
using kcds::runtime::props::retired::Queue;

KCD2S_TEST(props_retired_entities, a_hidden_entity_waits_its_frames) {
  Queue queue;
  queue.add("kcds_placer_7_1_0", 100);
  KCD2S_CHECK(queue.take_due(100).empty());
  KCD2S_CHECK(queue.take_due(100 + kRetireFrames - 1).empty());
  const std::vector<std::string> due = queue.take_due(100 + kRetireFrames);
  KCD2S_CHECK(due.size() == 1);
  KCD2S_CHECK(due.front() == "kcds_placer_7_1_0");
  KCD2S_CHECK(queue.size() == 0);
  KCD2S_CHECK(queue.take_due(200).empty());
}

KCD2S_TEST(props_retired_entities, each_leaves_on_its_own_frame_in_order) {
  Queue queue;
  queue.add("a", 10);
  queue.add("b", 12);
  queue.add("c", 10);
  const std::vector<std::string> first = queue.take_due(10 + kRetireFrames);
  KCD2S_CHECK(first.size() == 2);
  KCD2S_CHECK(first[0] == "a");
  KCD2S_CHECK(first[1] == "c");
  KCD2S_CHECK(queue.size() == 1);
  KCD2S_CHECK(queue.take_due(11 + kRetireFrames).empty());
  const std::vector<std::string> second = queue.take_due(12 + kRetireFrames);
  KCD2S_CHECK(second.size() == 1);
  KCD2S_CHECK(second[0] == "b");
}

KCD2S_TEST(props_retired_entities, a_late_frame_takes_everything_due) {
  Queue queue;
  queue.add("a", 1);
  queue.add("b", 2);
  KCD2S_CHECK(queue.take_due(1000).size() == 2);
  KCD2S_CHECK(queue.size() == 0);
}
