#include "../input_names.hpp"

#include <cstdio>
#include <cstring>

namespace {

int failures = 0;

void expect(bool condition, const char* what) {
  if (!condition) {
    std::printf("FAIL %s\n", what);
    ++failures;
  }
}

}  // namespace

int main() {
  using namespace kcds::runtime::keybinds;
  const auto is = [](const char* name, InputKind kind, unsigned code) {
    const Input input = input_named(name);
    expect(input.kind == kind && input.code == code, name);
  };
  is("b", InputKind::Scan, 0x30);
  is("comma", InputKind::Scan, 0x33);
  is("f1", InputKind::Virtual, 0x70);
  is("f9", InputKind::Virtual, 0x78);
  is("f24", InputKind::Virtual, 0x87);
  is("np_7", InputKind::Virtual, 0x67);
  is("np_add", InputKind::Virtual, 0x6B);
  is("insert", InputKind::Virtual, 0x2D);
  is("up", InputKind::Virtual, 0x26);
  is("mouse4", InputKind::Virtual, 0x05);
  is("mwheel_up", InputKind::Wheel, kWheelUp);
  is("mwheel_down", InputKind::Wheel, kWheelDown);
  is("xi_a", InputKind::Pad, 0x1000);
  is("xi_triggerr_btn", InputKind::Pad, kPadRightTrigger);
  for (const char* unknown : {"", "f0", "f25", "f1x", "mouse6", "maxis_x", "F5"}) {
    is(unknown, InputKind::None, 0);
  }
  expect(pad_button_name(0) == nullptr, "no button held");
  expect(std::strcmp(pad_button_name(0x8000), "xi_y") == 0, "the Y button");
  expect(std::strcmp(pad_button_name(kPadLeftTrigger), "xi_triggerl_btn") == 0, "the left trigger");
  if (failures == 0) {
    std::printf("input_names: all passed\n");
  }
  return failures == 0 ? 0 : 1;
}
