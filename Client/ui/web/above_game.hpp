// The threads that carry a page's keys, clicks and frames run above the game's busy threads.
//
// The game keeps dozens of threads busy at above-normal and highest priority, and with no frame
// cap they take every core. A thread at normal priority then runs only when Windows lifts a
// starved thread for a moment, every few seconds: typing into a page, a click in a menu or a
// minigame's next frame showed seconds late while the game ran smoothly behind them, until the
// game lost the foreground for a moment (Alt+Tab, a click on another screen).
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace kcds::web {

// The calling thread: one step above the game's above-normal threads, level with its highest.
inline void run_above_game() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
}

}  // namespace kcds::web
