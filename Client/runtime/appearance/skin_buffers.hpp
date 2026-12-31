// Room for the vertices of a skin put on in place of a smaller one (WHGame 1.5.5).
//
// The renderer keeps a buffer of skinned vertices for each attachment, as large as the skin it
// first drew there, and frees it once the attachment was not drawn for a frame. It does not look at
// the size again: the vertices a larger skin has beyond it are drawn at the body's feet. So the
// first time the renderer asks for the buffer of an attachment whose skin was changed and finds one
// that is too small, that buffer is freed the way the renderer does it, and it makes a new one.
#pragma once

namespace kcds::runtime::appearance::skin_buffers {

struct Natives {
  // The renderer's compute skinning storage: finds or makes an attachment's buffer.
  void* find_or_make = nullptr;
  // Takes the entry of an attachment out of the storage's map of buffers.
  void* erase = nullptr;
};

// False when a function is missing: vertices a cut adds then show at the feet for a while.
bool install(const Natives& natives);

// The attachment was given another skin. Engine thread.
void skin_changed(const void* attachment);

}  // namespace kcds::runtime::appearance::skin_buffers
