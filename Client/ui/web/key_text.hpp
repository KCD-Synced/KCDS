// Translates Windows key presses into Unicode text in the active keyboard layout without relying
// on ANSI WM_CHAR messages or the shared kernel dead-key buffer updated by TranslateMessage.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <string>

namespace kcds::web::key_text {

inline bool is_modifier_key(UINT key) {
  switch (key) {
    case VK_SHIFT:
    case VK_CONTROL:
    case VK_MENU:
    case VK_LSHIFT:
    case VK_RSHIFT:
    case VK_LCONTROL:
    case VK_RCONTROL:
    case VK_LMENU:
    case VK_RMENU:
    case VK_CAPITAL:
    case VK_NUMLOCK:
    case VK_SCROLL:
    case VK_LWIN:
    case VK_RWIN:
      return true;
    default:
      return false;
  }
}

// Combining diacritical mark for a Windows dead-key character, or 0 when none applies.
inline wchar_t combining_mark(wchar_t accent) {
  if (accent >= 0x0300 && accent <= 0x036F) {
    return accent;
  }
  switch (accent) {
    case L'\u00b4':
    case L'\'':
      return L'\u0301';  // acute
    case L'`':
      return L'\u0300';  // grave
    case L'^':
      return L'\u0302';  // circumflex
    case L'~':
      return L'\u0303';  // tilde
    case L'\u02c7':
      return L'\u030c';  // caron
    case L'\u00a8':
    case L'"':
      return L'\u0308';  // diaeresis
    case L'\u02da':
    case L'\u00b0':
      return L'\u030a';  // ring above (degree sign on Czech and Slovak layouts)
    case L'\u02dd':
      return L'\u030b';  // double acute
    case L'\u02d8':
      return L'\u0306';  // breve
    case L'\u02d9':
      return L'\u0307';  // dot above
    case L'\u02db':
      return L'\u0328';  // ogonek
    case L'\u00b8':
      return L'\u0327';  // cedilla
    default:
      return 0;
  }
}

// Composes a pending dead-key accent with the next typed text into a precomposed Unicode
// character when one exists, or falls back to the spacing accent followed by the text.
inline std::wstring compose_dead(wchar_t accent, const std::wstring& typed) {
  if (typed == L" ") {
    return std::wstring(1, accent);
  }
  const wchar_t mark = combining_mark(accent);
  if (!mark) {
    return std::wstring(1, accent) + typed;
  }
  if (typed.size() == 1) {
    const wchar_t sequence[2] = {typed[0], mark};
    wchar_t precomposed[16]{};
    const int length = FoldStringW(MAP_PRECOMPOSED, sequence, 2, precomposed, 16);
    if (length == 1) {
      return std::wstring(precomposed, 1);
    }
  }
  return std::wstring(1, accent) + typed;
}

// Clears any dead key left in Windows' shared kernel keyboard buffer (for example by
// TranslateMessage running before the window procedure sees WM_KEYDOWN) so ToUnicodeEx translates
// the current key press on its own.
inline void clear_kernel_dead_key(HKL layout) {
  BYTE empty[256]{};
  wchar_t probe[8]{};
  const int count = ToUnicodeEx(VK_SPACE, 0x39, empty, probe, 8, 4, layout);
  if (count != 1 || probe[0] != L' ') {
    ToUnicodeEx(VK_SPACE, 0x39, empty, probe, 8, 0, layout);
  }
}

// Translates one key press in `layout` using `state` and caller-owned `dead_accent`.
// Ignores Ctrl-only or Alt-only shortcuts while keeping AltGr (Ctrl+Alt).
inline std::wstring translate(const BYTE* state, HKL layout, UINT key, UINT scan,
                              wchar_t& dead_accent) {
  if (!state || is_modifier_key(key)) {
    return {};
  }
  const bool control = (state[VK_CONTROL] & 0x80) != 0;
  const bool alt = (state[VK_MENU] & 0x80) != 0;
  if (control != alt) {
    return {};
  }
  clear_kernel_dead_key(layout);
  wchar_t characters[8]{};
  const int count = ToUnicodeEx(key, scan, state, characters, 8, 4, layout);
  if (count < 0) {
    const wchar_t accent = characters[0];
    if (dead_accent != 0) {
      const std::wstring pair = {dead_accent, accent};
      dead_accent = 0;
      return pair;
    }
    dead_accent = accent;
    return {};
  }
  if (count == 0) {
    return {};
  }
  std::wstring typed(characters, characters + std::min(count, 8));
  if (typed.size() == 1 && (typed[0] < 0x20 || typed[0] == 0x7F)) {
    dead_accent = 0;
    return typed;
  }
  if (dead_accent == 0) {
    return typed;
  }
  const wchar_t accent = dead_accent;
  dead_accent = 0;
  return compose_dead(accent, typed);
}

// Resolves a key's scan code in `layout`, falling back to `fallback_scan` when unmapped.
inline UINT scan_code_in(HKL layout, UINT key, UINT fallback_scan) {
  const UINT mapped = MapVirtualKeyExW(key, MAPVK_VK_TO_VSC, layout) & 0xFF;
  return mapped != 0 ? mapped : fallback_scan;
}

// Chromium's Windows off-screen key handler narrows windows_key_code to an 8-bit key code, so
// non-ASCII characters whose low byte matches VK_BACK (0x08) or VK_ESCAPE (0x1B) are misread
// as editing or cancel keys and dropped unless committed through IME text.
inline bool needs_ime_commit_in_cef_osr(wchar_t unit) {
  if (unit <= 0xFF) {
    return false;
  }
  const unsigned low_byte = static_cast<unsigned>(unit) & 0xFFu;
  return low_byte == VK_BACK || low_byte == VK_ESCAPE;
}

}  // namespace kcds::web::key_text
