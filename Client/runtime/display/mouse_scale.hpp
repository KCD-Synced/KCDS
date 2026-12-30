// What the game divides the mouse's place in the window by before its menus get it.
#pragma once

namespace kcds::runtime::display {

struct Size {
  int width = 0;
  int height = 0;
};

struct Scale {
  float x = 1.0f;
  float y = 1.0f;
};

// The borderless window's scale is its own size over the menus', whatever the desktop leaves free.
// The game's own scale stays while either size is unknown.
inline Scale borderless_mouse_scale(Size window, Size menus, Scale game) {
  if (window.width <= 0 || window.height <= 0 || menus.width <= 0 || menus.height <= 0) {
    return game;
  }
  return {float(window.width) / float(menus.width), float(window.height) / float(menus.height)};
}

}  // namespace kcds::runtime::display
