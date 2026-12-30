// Winsock before Windows.h (see client_internal.hpp).
#include "../core/client_internal.hpp"

#include "display_install.hpp"

#include "../core/log.hpp"
#include "../core/natives.hpp"
#include "window_mode.hpp"

namespace kcds::game_client {

void install_display() {
  kcds::runtime::display::window_mode::Natives natives;
  // mov rcx,[rcx+330h]; mov dl,0Ch (page 12) into the page preparation right after the prologue.
  natives.graphics_page = resolve_unique(
      "GraphicsSettingsPage",
      "48 8B C4 55 53 56 57 41 54 41 55 41 56 41 57 48 8D 68 A1 48 81 EC D8 00 00 00 48 8B F9 0F "
      "29 70 A8 48 8B 89 30 03 00 00 B2 0C");
  // The profile save writes res_x, res_y and res_fs one after the other; the call that writes
  // res_y gives the attribute writer.
  natives.write_int_attribute = resolve_unique(
      "ProfileWriteIntAttribute",
      "48 8B 8F 98 01 00 00 48 8B 01 FF 50 10 4C 8D 45 28 48 8B CB 48 8D 15 ?? ?? ?? ?? 89 45 28 "
      "E8 ?? ?? ?? ?? 4C 8D 45 B8 48 8D 15 ?? ?? ?? ?? 48 8B CB E8",
      31, 35);
  // The hardware mouse's own function, which only its handling of a mouse message calls.
  natives.mouse_scale = resolve_unique(
      "MenuMouseScale",
      "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 41 56 41 57 48 83 EC 50 48 8B 0D ?? ?? ?? "
      "?? 4C 8B FA 0F 29 74 24 40 48 8D 15 ?? ?? ?? ?? F3 0F 10 35");
  // gEnv->pRenderer as the flow node Image:ScreenFader loads it.
  natives.renderer = static_cast<void* const*>(resolve_unique(
      "MenuRenderer", "48 8B 0D ?? ?? ?? ?? 4C 8D 44 24 30 0F 10 47 7C 41 B1 01 48 8D 15", 3, 7));
  const bool installed = kcds::runtime::display::window_mode::install(natives);
  log("DISPLAY borderless window choice %s", installed ? "installed" : "unavailable");
  log("DISPLAY borderless window mouse %s",
      kcds::runtime::display::window_mode::install_mouse_scale(natives) ? "installed"
                                                                        : "unavailable");
}

}  // namespace kcds::game_client
