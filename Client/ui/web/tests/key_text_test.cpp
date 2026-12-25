#include "../key_text.hpp"

#include <array>
#include <string>

#include "kcd2s/testkit.hpp"

namespace key_text = kcds::web::key_text;

namespace {

struct ScopedLayout {
  HKL handle = nullptr;
  explicit ScopedLayout(const wchar_t* klid) : handle(LoadKeyboardLayoutW(klid, KLF_NOTELLSHELL)) {
  }
  ~ScopedLayout() {
    if (handle) {
      UnloadKeyboardLayout(handle);
    }
  }
};

std::array<BYTE, 256> key_state(bool shift, bool caps, bool altgr) {
  std::array<BYTE, 256> state{};
  if (shift) {
    state[VK_SHIFT] = 0x80;
    state[VK_LSHIFT] = 0x80;
  }
  if (caps) {
    state[VK_CAPITAL] = 0x01;
  }
  if (altgr) {
    state[VK_CONTROL] = 0x80;
    state[VK_LCONTROL] = 0x80;
    state[VK_MENU] = 0x80;
    state[VK_RMENU] = 0x80;
  }
  return state;
}

// Simulates Windows' message loop running TranslateMessage (updating the shared kernel dead-key
// buffer) immediately before the window procedure translates WM_KEYDOWN.
std::wstring press_after_translate_message(HKL layout, UINT vk, bool shift, bool caps, bool altgr,
                                           wchar_t& dead) {
  auto state = key_state(shift, caps, altgr);
  const UINT scan = key_text::scan_code_in(layout, vk, 0);
  wchar_t tm_chars[8]{};
  ToUnicodeEx(vk, scan, state.data(), tm_chars, 8, 0, layout);
  return key_text::translate(state.data(), layout, vk, scan, dead);
}

}  // namespace

KCD2S_TEST(web_key_text, czech_and_slovak_diacritics_compose_cleanly) {
  // Lowercase and uppercase Czech and Slovak letters built from dead keys and combining marks.
  KCD2S_CHECK(key_text::compose_dead(L'\u02c7', L"e") == L"\u011b");
  KCD2S_CHECK(key_text::compose_dead(L'\u02c7', L"E") == L"\u011a");
  KCD2S_CHECK(key_text::compose_dead(L'\u030c', L"e") == L"\u011b");
  KCD2S_CHECK(key_text::compose_dead(L'\u030c', L"E") == L"\u011a");
  KCD2S_CHECK(key_text::compose_dead(L'\u02c7', L"s") == L"\u0161");
  KCD2S_CHECK(key_text::compose_dead(L'\u02c7', L"S") == L"\u0160");
  KCD2S_CHECK(key_text::compose_dead(L'\u02c7', L"c") == L"\u010d");
  KCD2S_CHECK(key_text::compose_dead(L'\u02c7', L"C") == L"\u010c");
  KCD2S_CHECK(key_text::compose_dead(L'\u02c7', L"r") == L"\u0159");
  KCD2S_CHECK(key_text::compose_dead(L'\u02c7', L"R") == L"\u0158");
  KCD2S_CHECK(key_text::compose_dead(L'\u02c7', L"z") == L"\u017e");
  KCD2S_CHECK(key_text::compose_dead(L'\u02c7', L"Z") == L"\u017d");
  KCD2S_CHECK(key_text::compose_dead(L'\u02c7', L"d") == L"\u010f");
  KCD2S_CHECK(key_text::compose_dead(L'\u02c7', L"D") == L"\u010e");
  KCD2S_CHECK(key_text::compose_dead(L'\u02c7', L"t") == L"\u0165");
  KCD2S_CHECK(key_text::compose_dead(L'\u02c7', L"T") == L"\u0164");
  KCD2S_CHECK(key_text::compose_dead(L'\u02c7', L"n") == L"\u0148");
  KCD2S_CHECK(key_text::compose_dead(L'\u02c7', L"N") == L"\u0147");
  KCD2S_CHECK(key_text::compose_dead(L'\u02c7', L"l") == L"\u013e");
  KCD2S_CHECK(key_text::compose_dead(L'\u02c7', L"L") == L"\u013d");
  KCD2S_CHECK(key_text::compose_dead(L'\u00b4', L"y") == L"\u00fd");
  KCD2S_CHECK(key_text::compose_dead(L'\u00b4', L"Y") == L"\u00dd");
  KCD2S_CHECK(key_text::compose_dead(L'\u00b4', L"a") == L"\u00e1");
  KCD2S_CHECK(key_text::compose_dead(L'\u00b4', L"A") == L"\u00c1");
  KCD2S_CHECK(key_text::compose_dead(L'\u00b4', L"i") == L"\u00ed");
  KCD2S_CHECK(key_text::compose_dead(L'\u00b4', L"I") == L"\u00cd");
  KCD2S_CHECK(key_text::compose_dead(L'\u00b4', L"e") == L"\u00e9");
  KCD2S_CHECK(key_text::compose_dead(L'\u00b4', L"E") == L"\u00c9");
  KCD2S_CHECK(key_text::compose_dead(L'\u00b4', L"o") == L"\u00f3");
  KCD2S_CHECK(key_text::compose_dead(L'\u00b4', L"O") == L"\u00d3");
  KCD2S_CHECK(key_text::compose_dead(L'\u00b4', L"u") == L"\u00fa");
  KCD2S_CHECK(key_text::compose_dead(L'\u00b4', L"U") == L"\u00da");
  KCD2S_CHECK(key_text::compose_dead(L'\u00b4', L"l") == L"\u013a");
  KCD2S_CHECK(key_text::compose_dead(L'\u00b4', L"L") == L"\u0139");
  KCD2S_CHECK(key_text::compose_dead(L'\u00b4', L"r") == L"\u0155");
  KCD2S_CHECK(key_text::compose_dead(L'\u00b4', L"R") == L"\u0154");
  // Czech and Slovak ring dead key reports U+00B0 (degree sign) as well as U+02DA.
  KCD2S_CHECK(key_text::compose_dead(L'\u00b0', L"u") == L"\u016f");
  KCD2S_CHECK(key_text::compose_dead(L'\u00b0', L"U") == L"\u016e");
  KCD2S_CHECK(key_text::compose_dead(L'\u02da', L"u") == L"\u016f");
  KCD2S_CHECK(key_text::compose_dead(L'\u02da', L"U") == L"\u016e");
  KCD2S_CHECK(key_text::compose_dead(L'^', L"o") == L"\u00f4");
  KCD2S_CHECK(key_text::compose_dead(L'^', L"O") == L"\u00d4");
  KCD2S_CHECK(key_text::compose_dead(L'\u00a8', L"a") == L"\u00e4");
  KCD2S_CHECK(key_text::compose_dead(L'\u00a8', L"A") == L"\u00c4");
  // Dead accent + space yields the accent itself; uncomposable pair keeps both characters.
  KCD2S_CHECK(key_text::compose_dead(L'\u02c7', L" ") == L"\u02c7");
  KCD2S_CHECK(key_text::compose_dead(L'\u02c7', L"q") == L"\u02c7q");
}

KCD2S_TEST(web_key_text, czech_qwertz_direct_and_dead_keys_survive_translate_message) {
  ScopedLayout czech(L"00000405");
  KCD2S_CHECK(czech.handle != nullptr);
  wchar_t dead = 0;

  // Direct top-row and bracket keys, lowercase and uppercase via Caps Lock.
  const UINT direct_keys[] = {'2', '3', '4', '5', '6', '7', '8', '9', '0', VK_OEM_4, VK_OEM_1};
  std::wstring lower;
  std::wstring upper;
  for (UINT vk : direct_keys) {
    lower += press_after_translate_message(czech.handle, vk, false, false, false, dead);
    upper += press_after_translate_message(czech.handle, vk, false, true, false, dead);
  }
  KCD2S_CHECK(lower == L"\u011b\u0161\u010d\u0159\u017e\u00fd\u00e1\u00ed\u00e9\u00fa\u016f");
  KCD2S_CHECK(upper == L"\u011a\u0160\u010c\u0158\u017d\u00dd\u00c1\u00cd\u00c9\u00da\u016e");
  KCD2S_CHECK(dead == 0);

  // Caron dead key (Shift + VK_OEM_2 on CZ QWERTZ) + e / E must produce U+011B / U+011A, not
  // plain 'e' / 'E', even when TranslateMessage already populated the kernel dead-key buffer.
  KCD2S_CHECK(
      press_after_translate_message(czech.handle, VK_OEM_2, true, false, false, dead).empty());
  KCD2S_CHECK(dead == L'\u02c7');
  KCD2S_CHECK(press_after_translate_message(czech.handle, 'E', false, false, false, dead) ==
              L"\u011b");
  KCD2S_CHECK(dead == 0);

  // Full caron set (lowercase and uppercase).
  const UINT caron_letters[] = {'E', 'S', 'C', 'R', 'Z', 'D', 'T', 'N', 'L'};
  std::wstring caron_lower;
  std::wstring caron_upper;
  for (UINT vk : caron_letters) {
    KCD2S_CHECK(
        press_after_translate_message(czech.handle, VK_OEM_2, true, false, false, dead).empty());
    caron_lower += press_after_translate_message(czech.handle, vk, false, false, false, dead);
    KCD2S_CHECK(
        press_after_translate_message(czech.handle, VK_OEM_2, true, false, false, dead).empty());
    caron_upper += press_after_translate_message(czech.handle, vk, true, false, false, dead);
  }
  KCD2S_CHECK(caron_lower == L"\u011b\u0161\u010d\u0159\u017e\u010f\u0165\u0148\u013e");
  KCD2S_CHECK(caron_upper == L"\u011a\u0160\u010c\u0158\u017d\u010e\u0164\u0147\u013d");

  // Acute dead key (plain VK_OEM_2) + y, a, i, e, o, u, l, r.
  const UINT acute_letters[] = {'Y', 'A', 'I', 'E', 'O', 'U', 'L', 'R'};
  std::wstring acute_lower;
  std::wstring acute_upper;
  for (UINT vk : acute_letters) {
    KCD2S_CHECK(
        press_after_translate_message(czech.handle, VK_OEM_2, false, false, false, dead).empty());
    acute_lower += press_after_translate_message(czech.handle, vk, false, false, false, dead);
    KCD2S_CHECK(
        press_after_translate_message(czech.handle, VK_OEM_2, false, false, false, dead).empty());
    acute_upper += press_after_translate_message(czech.handle, vk, true, false, false, dead);
  }
  KCD2S_CHECK(acute_lower == L"\u00fd\u00e1\u00ed\u00e9\u00f3\u00fa\u013a\u0155");
  KCD2S_CHECK(acute_upper == L"\u00dd\u00c1\u00cd\u00c9\u00d3\u00da\u0139\u0154");

  // Ring dead key (Shift + VK_OEM_3 -> U+00B0) + u / U.
  KCD2S_CHECK(
      press_after_translate_message(czech.handle, VK_OEM_3, true, false, false, dead).empty());
  KCD2S_CHECK(press_after_translate_message(czech.handle, 'U', false, false, false, dead) ==
              L"\u016f");
  KCD2S_CHECK(
      press_after_translate_message(czech.handle, VK_OEM_3, true, false, false, dead).empty());
  KCD2S_CHECK(press_after_translate_message(czech.handle, 'U', true, false, false, dead) ==
              L"\u016e");

  // Circumflex (AltGr + 3) + o / O, and diaeresis (VK_OEM_5) + a / A.
  KCD2S_CHECK(press_after_translate_message(czech.handle, '3', false, false, true, dead).empty());
  KCD2S_CHECK(press_after_translate_message(czech.handle, 'O', false, false, false, dead) ==
              L"\u00f4");
  KCD2S_CHECK(press_after_translate_message(czech.handle, '3', false, false, true, dead).empty());
  KCD2S_CHECK(press_after_translate_message(czech.handle, 'O', true, false, false, dead) ==
              L"\u00d4");
  KCD2S_CHECK(
      press_after_translate_message(czech.handle, VK_OEM_5, false, false, false, dead).empty());
  KCD2S_CHECK(press_after_translate_message(czech.handle, 'A', false, false, false, dead) ==
              L"\u00e4");
  KCD2S_CHECK(
      press_after_translate_message(czech.handle, VK_OEM_5, false, false, false, dead).empty());
  KCD2S_CHECK(press_after_translate_message(czech.handle, 'A', true, false, false, dead) ==
              L"\u00c4");

  // Double dead key emits both accents; control keys clear a pending dead key without prepending.
  KCD2S_CHECK(
      press_after_translate_message(czech.handle, VK_OEM_2, true, false, false, dead).empty());
  KCD2S_CHECK(press_after_translate_message(czech.handle, VK_OEM_2, true, false, false, dead) ==
              L"\u02c7\u02c7");
  KCD2S_CHECK(dead == 0);
  KCD2S_CHECK(
      press_after_translate_message(czech.handle, VK_OEM_2, true, false, false, dead).empty());
  KCD2S_CHECK(press_after_translate_message(czech.handle, VK_RETURN, false, false, false, dead) ==
              L"\r");
  KCD2S_CHECK(dead == 0);
  KCD2S_CHECK(
      press_after_translate_message(czech.handle, VK_OEM_2, true, false, false, dead).empty());
  KCD2S_CHECK(press_after_translate_message(czech.handle, VK_BACK, false, false, false, dead) ==
              L"\b");
  KCD2S_CHECK(dead == 0);
  KCD2S_CHECK(
      press_after_translate_message(czech.handle, VK_OEM_2, true, false, false, dead).empty());
  KCD2S_CHECK(press_after_translate_message(czech.handle, VK_ESCAPE, false, false, false, dead) ==
              L"\x1b");
  KCD2S_CHECK(dead == 0);

  // Fallback scan code is returned when the layout has no mapping for a key.
  KCD2S_CHECK_EQ(key_text::scan_code_in(czech.handle, VK_NONAME, 0x55), 0x55u);
  KCD2S_CHECK_EQ(key_text::scan_code_in(czech.handle, '2', 0), 0x03u);

  // Ctrl-only shortcuts produce no text.
  auto ctrl_c = key_state(false, false, false);
  ctrl_c[VK_CONTROL] = 0x80;
  ctrl_c[VK_LCONTROL] = 0x80;
  KCD2S_CHECK(key_text::translate(ctrl_c.data(), czech.handle, 'C', 0x2E, dead).empty());
}

KCD2S_TEST(web_key_text, czech_qwerty_programmers_and_slovak_layouts) {
  ScopedLayout qwerty(L"00010405");
  KCD2S_CHECK(qwerty.handle != nullptr);
  wchar_t dead = 0;
  // Direct '2', and caron dead key (Shift + VK_OEM_PLUS) + e / E.
  KCD2S_CHECK(press_after_translate_message(qwerty.handle, '2', false, false, false, dead) ==
              L"\u011b");
  KCD2S_CHECK(
      press_after_translate_message(qwerty.handle, VK_OEM_PLUS, true, false, false, dead).empty());
  KCD2S_CHECK(press_after_translate_message(qwerty.handle, 'E', false, false, false, dead) ==
              L"\u011b");
  KCD2S_CHECK(
      press_after_translate_message(qwerty.handle, VK_OEM_PLUS, true, false, false, dead).empty());
  KCD2S_CHECK(press_after_translate_message(qwerty.handle, 'E', true, false, false, dead) ==
              L"\u011a");

  // Czech Programmers: AltGr + '2' produces U+011B.
  ScopedLayout programmers(L"00020405");
  KCD2S_CHECK(programmers.handle != nullptr);
  KCD2S_CHECK(press_after_translate_message(programmers.handle, '2', false, false, true, dead) ==
              L"\u011b");

  // Slovak QWERTZ: direct top row, bracket keys (u-acute, a-diaeresis, o-circumflex, n-caron),
  // dead-key compositions (lowercase and uppercase), and AltGr + V -> '@'.
  ScopedLayout slovak(L"0000041B");
  KCD2S_CHECK(slovak.handle != nullptr);
  const UINT slovak_direct[] = {'2', '3', '4',      '5',      '6',      '7',     '8',
                                '9', '0', VK_OEM_4, VK_OEM_6, VK_OEM_1, VK_OEM_5};
  std::wstring slovak_lower;
  for (UINT vk : slovak_direct) {
    slovak_lower += press_after_translate_message(slovak.handle, vk, false, false, false, dead);
  }
  KCD2S_CHECK(slovak_lower ==
              L"\u013e\u0161\u010d\u0165\u017e\u00fd\u00e1\u00ed\u00e9\u00fa\u00e4\u00f4\u0148");
  KCD2S_CHECK(
      press_after_translate_message(slovak.handle, VK_OEM_8, true, false, false, dead).empty());
  KCD2S_CHECK(press_after_translate_message(slovak.handle, 'E', false, false, false, dead) ==
              L"\u011b");
  KCD2S_CHECK(
      press_after_translate_message(slovak.handle, VK_OEM_8, true, false, false, dead).empty());
  KCD2S_CHECK(press_after_translate_message(slovak.handle, 'L', true, false, false, dead) ==
              L"\u013d");
  KCD2S_CHECK(
      press_after_translate_message(slovak.handle, VK_OEM_8, false, false, false, dead).empty());
  KCD2S_CHECK(press_after_translate_message(slovak.handle, 'R', false, false, false, dead) ==
              L"\u0155");
  KCD2S_CHECK(
      press_after_translate_message(slovak.handle, VK_OEM_8, false, false, false, dead).empty());
  KCD2S_CHECK(press_after_translate_message(slovak.handle, 'L', false, false, false, dead) ==
              L"\u013a");
  KCD2S_CHECK(press_after_translate_message(slovak.handle, 'V', false, false, true, dead) == L"@");
}

KCD2S_TEST(web_key_text, cef_osr_ime_commit_filter) {
  KCD2S_CHECK(key_text::needs_ime_commit_in_cef_osr(L'\u011b'));
  KCD2S_CHECK(key_text::needs_ime_commit_in_cef_osr(L'\u0108'));
  KCD2S_CHECK(key_text::needs_ime_commit_in_cef_osr(L'\u0408'));
  KCD2S_CHECK(key_text::needs_ime_commit_in_cef_osr(L'\u041b'));

  KCD2S_CHECK(!key_text::needs_ime_commit_in_cef_osr(wchar_t(0x08)));
  KCD2S_CHECK(!key_text::needs_ime_commit_in_cef_osr(wchar_t(0x0D)));
  KCD2S_CHECK(!key_text::needs_ime_commit_in_cef_osr(wchar_t(0x1B)));
  const wchar_t direct_cz_sk[] = {
      L'\u011a',  // E-caron uppercase
      L'\u010d',  // c-caron (low byte 0x0D)
      L'\u010f',  // d-caron
      L'\u0148',  // n-caron
      L'\u0159',  // r-caron
      L'\u0161',  // s-caron
      L'\u0165',  // t-caron
      L'\u016f',  // u-ring
      L'\u017e',  // z-caron
      L'\u013e',  // l-caron
      L'\u013a',  // l-acute
      L'\u0155',  // r-acute
      L'\u00e4',  // a-diaeresis
      L'\u00f4',  // o-circumflex
      L'\u00e1',  // a-acute
      L'\u00e9',  // e-acute
      L'\u00ed',  // i-acute
      L'\u00f3',  // o-acute
      L'\u00fa',  // u-acute
      L'\u00fd',  // y-acute
      L'a',
  };
  for (wchar_t ch : direct_cz_sk) {
    KCD2S_CHECK(!key_text::needs_ime_commit_in_cef_osr(ch));
  }
}
