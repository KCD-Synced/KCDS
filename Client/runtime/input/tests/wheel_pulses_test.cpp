#include "../wheel_pulses.hpp"

#include <cstdio>

namespace {

int failures = 0;

void expect(bool condition, const char* what) {
  if (!condition) {
    std::printf("FAIL %s\n", what);
    ++failures;
  }
}

// The presses of the next steps with the wheel at rest.
int presses(kcds::runtime::input::WheelPulses& wheel, std::int64_t turned) {
  int count = 0;
  for (int step = 0; step < 40; ++step) {
    const bool before = wheel.up() || wheel.down();
    wheel.step(turned, true);
    const bool now = wheel.up() || wheel.down();
    expect(!(before && now), "a release between two presses");
    count += now ? 1 : 0;
  }
  return count;
}

}  // namespace

int main() {
  using kcds::runtime::input::WheelPulses;
  {
    WheelPulses wheel;
    wheel.step(1200, true);
    expect(!wheel.up() && !wheel.down(), "what was turned before the first step is no press");
    wheel.step(1320, true);
    expect(wheel.up() && !wheel.down(), "one notch away is up");
    wheel.step(1320, true);
    expect(!wheel.up(), "and is released at the next step");
    wheel.step(1200, true);
    expect(wheel.down() && !wheel.up(), "one notch back is down");
  }
  {
    WheelPulses wheel;
    wheel.step(0, true);
    expect(presses(wheel, 360) == 3, "three notches at once are three presses");
    expect(presses(wheel, 360 + 60) == 0, "half a notch is none yet");
    expect(presses(wheel, 360 + 120) == 1, "its other half completes it");
    expect(presses(wheel, 360 + 120 + 12000) == WheelPulses::kMostWaiting, "a long spin is capped");
  }
  {
    WheelPulses wheel;
    wheel.step(0, true);
    wheel.step(600, true);
    wheel.step(480, true);
    wheel.step(480, true);
    expect(wheel.down(), "turning back drops the notches that still waited");
    wheel.step(960, false);
    expect(!wheel.up() && !wheel.down(), "closed: nothing is held");
    expect(presses(wheel, 960) == 0, "and what was turned meanwhile is dropped");
  }
  if (failures == 0) {
    std::printf("wheel_pulses: all passed\n");
  }
  return failures == 0 ? 0 : 1;
}
