// Skinned meshes worn on a body the game's own way, as its clothing puts on a piece: the character
// manager's LoadModelSKIN (ICharacterManager slot 6), a CSKINAttachment (64 bytes of the game's
// allocator, its constructor) holding the attachment's skin interface (IAttachment slot 29) with a
// reference, and IAttachment AddBinding (slot 26: object, skin, flags 2048). An attachment of our
// own is made once with IAttachmentManager CreateAttachment (slot 2, name and type 2 for a skin,
// as the attachment list loader does) and found again by name (slot 8); taking a skin off is its
// ClearBinding (slot 30).
//
// A bound skin's attachment object (IAttachment slot 28) draws each of its six levels of detail
// with a replacement material when one is set (CSKINAttachment slot 15, set; slot 14, the one
// drawn: the replacement, else the skin's own).
//
// Simulated cloth (a coat's skirts) is an attachment of its own class, CAttachmentVCLOTH: the same
// interfaces, but it keeps the drawn skin beside the skin it simulates. AddBinding gives it another
// drawn skin and starts the simulation anew; its slot 43 then notes the names of the two skins.
// What moves the drawn skin with the simulated one is a task of the attachment (+ 256), made anew
// by AddBinding too. It looks up which simulated points a drawn vertex goes with from the points
// (+ 32) and normals (+ 80) at rest, which only the start of a simulation gives it: without them
// the cloth hangs still.
//
// Engine thread.
#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace kcds::runtime::appearance::skin_binding {

struct Natives {
  void* const* character_manager = nullptr;      // the game's character manager
  void* allocate = nullptr;                      // the game's allocator: memory of `size` bytes
  void* skin_attachment = nullptr;               // CSKINAttachment constructor
  void* finish_pose = nullptr;                   // waits for a character's animation job
  void* skin_object_table = nullptr;             // CSKINAttachment's vtable, which it puts in
  const void* cloth_attachment_table = nullptr;  // CAttachmentVCLOTH's vtable
  void* set_cloth_rest = nullptr;                // copies points and normals into a cloth's task
  const void* own_look = nullptr;                // a render node's setter of the look it draws with
};

// The levels of detail a skin attachment object draws.
inline constexpr int kLods = 6;

void install(const Natives& natives);
bool installed();

// The attachment manager of the body's character (entity slot 0), or null.
void* attachment_manager(void* entity);

// The body's skin attachment named `name`, made the first time; null when it cannot be made.
void* own_attachment(void* manager, const char* name);

// The body's attachment named `name`, or null when it has none.
void* named_attachment(void* manager, const char* name);

// The manager's attachment number `index`, or null past the last one.
void* attachment_at(void* manager, std::uint32_t index);

// The attachment object bound to an attachment (a CSKINAttachment for a skin), or null.
void* bound_object(void* attachment);

// Whether an attachment object is a skin's (a CSKINAttachment): only those draw with a replacement
// material.
bool skin_object(void* object);

// The game's skin at `path` (loaded once by the character manager, which keeps it), or null.
void* load_skin(const std::string& path);

// The same for a skin of ours: the game frees it once neither this nor an attachment holds it.
// Engine thread, the last copy too.
std::shared_ptr<void> hold_skin(const std::string& path);

// Whether the attachment is simulated cloth.
bool cloth_attachment(void* attachment);

// Waits for the animation job of the manager's character and takes over its pose, as the game does
// before it changes a body itself; returns at once when none is at work. The job moves simulated
// cloth with the attachment's task, which AddBinding frees without waiting for it: a body changed
// under its job crashes the game. bind(), clear() and remove() call it.
void finish_pose(void* manager);

// Puts the skin on the attachment; false when the game refused it. On simulated cloth it is the
// drawn skin, which must have the joints of the one before; `cloth_goes_on` lets the cloth move on
// as it hangs, where AddBinding would start it anew: it does so while the simulation (the
// attachment + 176) is marked as running (+ 532), a mark this takes away for the call. The new task
// then gets the rest of the old one. Cloth whose task has none starts anew.
bool bind(void* attachment, void* skin, bool cloth_goes_on = false);

// Whether what the game draws the attachment's skin with is made: a table from the skin's joints to
// the body's, which another thread and the renderer make over some frames (the skin interface's
// slot 17 with the skeleton's number, IDefaultSkeleton slot 21). Until then nothing is drawn. The
// skin keeps the table for every attachment of the body it is on.
bool drawable(void* manager, void* attachment);

// Has a skin just bound drawn in this very frame when its table is made: takes the table over, as
// a later update of the body would (the skin interface's slot 13, once the attachment's state,
// slot 36, is 3). False when the game goes on by itself.
bool draw_now(void* manager, void* attachment);

// Keeps what is on the attachment from being drawn, and its shadow.
void hide(void* attachment);

// Takes the attachment's skin off.
void clear(void* attachment);

// Takes an attachment of our own off the body. An empty one must not stay: a body that is dressed
// anew shows its new clothes once every attachment it has is ready to be drawn.
void remove(void* manager, const char* name);

// Whether the game is taking what the attachment holds off, for clothes that are put on in its
// place. Nothing may be bound to it any more.
bool leaving(void* attachment);

// The material an attachment object draws level `lod` with (its replacement, else the skin's
// own), or null.
void* drawn_material(void* object, int lod);

// The replacement material level `lod` is drawn with (the object's own field), or null when it
// draws the skin's own.
void* replacement(void* object, int lod);

// Draws level `lod` with `material`, which the object takes a reference to; null goes back to the
// skin's own.
void replace_material(void* object, int lod, void* material);

// Dyes a model of an entity as the attachment's skin is dyed. The colours a piece of clothing gets
// are not in its material but in a C_MaterialInstance its skin interface holds (+ 48), drawn with
// the material; an entity's render node takes one too (slot 22). They share it from then on, so
// what dyes the clothing later dyes the model as well. False when the skin has none or
// the entity is not drawn as expected.
bool dye_like(void* entity, void* attachment);

// Dyes the skin on `attachment` as the one on `as` is: a body's complexion too is such an instance.
// The game gives a piece a new one whenever it puts it on, so this is asked for again then. False
// when the other has none or the game's setter is not as expected.
bool dye_skin_like(void* attachment, void* as);

}  // namespace kcds::runtime::appearance::skin_binding
