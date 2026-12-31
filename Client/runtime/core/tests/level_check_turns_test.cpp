#include "../level_check_turns.hpp"

#include <algorithm>
#include <cstdio>
#include <vector>

using kcds::runtime::level_checks::Check;
using kcds::runtime::level_checks::Turns;

namespace {

int failures = 0;

void expect(bool condition, const char* what) {
  if (!condition) {
    std::printf("FAILED: %s\n", what);
    ++failures;
  }
}

void one_look_a_frame_in_the_order_asked() {
  Turns turns;
  turns.begin_frame();
  expect(turns.take(Check::LevelEdits), "the first to ask looks");
  expect(!turns.take(Check::Doors), "a second look waits");
  expect(!turns.take(Check::Graves), "a third look waits");

  // The level edits are due again at once and ask first, but the doors have waited longer.
  turns.begin_frame();
  expect(!turns.take(Check::LevelEdits), "the next frame belongs to the one that waited");
  expect(turns.take(Check::Doors), "the doors look in the second frame");
  expect(!turns.take(Check::Graves), "one look a frame");

  turns.begin_frame();
  expect(!turns.take(Check::LevelEdits), "the graves asked before");
  expect(turns.take(Check::Graves), "the graves look in the third frame");

  turns.begin_frame();
  expect(turns.take(Check::LevelEdits), "then the level edits again");
}

void a_check_that_stopped_asking_holds_nobody_up() {
  Turns turns;
  turns.begin_frame();
  expect(turns.take(Check::Doors), "the doors look");
  expect(!turns.take(Check::Chests), "the chests wait");
  // The chests were all found: they do not ask any more.
  turns.begin_frame();
  expect(!turns.take(Check::Doors), "their frame is kept for them once");
  turns.begin_frame();
  expect(turns.take(Check::Doors), "and no longer");
}

// The checks as the client runs them, at 60 frames a second for a minute, all due at first.
void every_check_keeps_its_pace() {
  struct Regular {
    Check check;
    int period;
    int due = 0;
    int looks = 0;
    int latest = 0;
  };
  std::vector<Regular> regular = {{Check::LevelEdits, 2000},
                                  {Check::HandTools, 500},
                                  {Check::Chests, 1000},
                                  {Check::Doors, 500},
                                  {Check::Graves, 500}};
  Turns turns;
  int most_in_a_frame = 0;
  for (int now = 0; now < 60000; now += 16) {
    turns.begin_frame();
    int looks = 0;
    for (Regular& each : regular) {
      if (now >= each.due && turns.take(each.check)) {
        each.latest = (std::max)(each.latest, now - each.due);
        each.due = now + each.period;
        ++each.looks;
        ++looks;
      }
    }
    most_in_a_frame = (std::max)(most_in_a_frame, looks);
  }
  expect(most_in_a_frame == 1, "never two looks in one frame");
  for (const Regular& each : regular) {
    expect(each.latest <= 16 * int(regular.size()), "a look waits a few frames at most");
    expect(each.looks >= 60000 / (each.period + 16 * int(regular.size())), "none falls behind");
  }
}

}  // namespace

int main() {
  one_look_a_frame_in_the_order_asked();
  a_check_that_stopped_asking_holds_nobody_up();
  every_check_keeps_its_pace();
  if (failures == 0) {
    std::printf("level check turns: ok\n");
  }
  return failures == 0 ? 0 : 1;
}
