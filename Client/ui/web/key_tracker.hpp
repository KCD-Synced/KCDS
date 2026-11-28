// Which presses, held-key repeats and releases of the keyboard a focused page is given.
//
// The page keyboard's thread reads the keyboard's state and asks this tracker what each read
// means. A key that already reads as held when the page takes the keyboard was not pressed for
// the page: it is neither typed nor repeated, and its release is not handed on either. Only a
// press seen while the page has the keyboard types and, held, repeats. Otherwise a key Windows
// reports as held without anyone pressing it (one that another program sent down and never up)
// repeated into the page for as long as it had the keyboard.
#pragma once

#include <cstdint>

namespace kcds::web::page_keyboard {

class KeyTracker {
 public:
  enum class Action { kNone, kPress, kRepeat, kRelease };

  // A held key types again after this long, then this often (ms), as Windows' own repeat does.
  static constexpr std::uint64_t kRepeatDelayMs = 500;
  static constexpr std::uint64_t kRepeatEveryMs = 33;

  // The page took the keyboard; `held` says which keys read as held at that moment.
  template <typename Held>
  void take(Held held) {
    for (int key = 1; key < kKeys; ++key) {
      down_[key] = false;
      ignored_[key] = held(key);
    }
  }

  // One read of `key`. `repeats` is false for keys that never repeat (modifiers).
  Action read(int key, bool pressed, std::uint64_t now, bool repeats) {
    if (ignored_[key]) {
      if (!pressed) {
        ignored_[key] = false;  // let go: its next press is the page's
      }
      return Action::kNone;
    }
    if (pressed && !down_[key]) {
      down_[key] = true;
      next_repeat_[key] = now + kRepeatDelayMs;
      return Action::kPress;
    }
    if (!pressed && down_[key]) {
      down_[key] = false;
      return Action::kRelease;
    }
    if (pressed && repeats && now >= next_repeat_[key]) {
      next_repeat_[key] = now + kRepeatEveryMs;
      return Action::kRepeat;
    }
    return Action::kNone;
  }

  // The page lost the keyboard: calls `release` for every key it was handed down and not up.
  template <typename Release>
  void let_go(Release release) {
    for (int key = 1; key < kKeys; ++key) {
      ignored_[key] = false;
      if (down_[key]) {
        down_[key] = false;
        release(key);
      }
    }
  }

 private:
  static constexpr int kKeys = 256;
  bool down_[kKeys] = {};
  bool ignored_[kKeys] = {};
  std::uint64_t next_repeat_[kKeys] = {};
};

}  // namespace kcds::web::page_keyboard
