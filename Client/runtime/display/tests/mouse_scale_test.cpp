#include "../mouse_scale.hpp"

#include <cmath>

#include "kcd2s/testkit.hpp"

namespace display = kcds::runtime::display;

namespace {

bool same(display::Scale a, display::Scale b) {
  return std::fabs(a.x - b.x) < 1e-6f && std::fabs(a.y - b.y) < 1e-6f;
}

// What the game works out for a 1440-line desktop with a taskbar.
constexpr display::Scale kGame{1.0f, 1333.0f / 1440.0f};

}  // namespace

KCD2S_TEST(mouse_scale, a_window_as_large_as_the_menus_needs_none) {
  KCD2S_CHECK(same(display::borderless_mouse_scale({2560, 1440}, {2560, 1440}, kGame), {1, 1}));
  KCD2S_CHECK(same(display::borderless_mouse_scale({5120, 1440}, {5120, 1440}, kGame), {1, 1}));
}

KCD2S_TEST(mouse_scale, menus_of_another_size_are_scaled_to_the_window) {
  KCD2S_CHECK(
      same(display::borderless_mouse_scale({2560, 1440}, {1280, 960}, kGame), {2.0f, 1.5f}));
}

KCD2S_TEST(mouse_scale, the_games_own_stays_while_a_size_is_unknown) {
  KCD2S_CHECK(same(display::borderless_mouse_scale({0, 0}, {2560, 1440}, kGame), kGame));
  KCD2S_CHECK(same(display::borderless_mouse_scale({2560, 1440}, {2560, 0}, kGame), kGame));
}
