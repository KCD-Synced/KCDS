// The controller buttons held now (XInput).
#pragma once

namespace kcds::runtime::input {

// The buttons held on any connected controller: XInput's button bits, with the triggers as
// keybinds::kPadLeftTrigger and kPadRightTrigger. A slot without a controller is asked again only
// every few seconds, since XInput looks for new hardware each time. Any thread.
unsigned pad_buttons();

}  // namespace kcds::runtime::input
