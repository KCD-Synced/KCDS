// Winsock before Windows.h (see client_internal.hpp).
#include "../core/client_internal.hpp"

#include "skin_binding_install.hpp"

#include "../core/log.hpp"
#include "../core/natives.hpp"
#include "kcd2s/bridge/sigscan.hpp"
#include "skin_binding.hpp"
#include "skin_buffers.hpp"

namespace kcds::game_client {

namespace {

// CSKINAttachment's constructor: its vtable, a reference slot, a small array.
constexpr const char* kSkinAttachmentConstructor =
    "40 53 48 83 EC 20 BA 08 00 00 00 48 C7 41 08 00 00 00 00 48 8D 05 ?? ?? ?? ?? 48 8B D9 48 "
    "89 01 4C 8D 0D ?? ?? ?? ?? 48 83 C1 10 44 8D 42 FE E8";

void install_skin_buffers() {
  namespace skin_buffers = kcds::runtime::appearance::skin_buffers;
  skin_buffers::Natives buffers;
  buffers.find_or_make = resolve_unique(
      "SkinnedVerticesFindOrMake",
      "48 89 5C 24 10 4C 89 4C 24 20 55 56 57 41 54 41 55 41 56 41 57 48 8B EC 48 83 EC 60 4C 8D "
      "B9 90 00 00 00");
  // The storage's own clean-up calls it (at + 144).
  buffers.erase = resolve_unique(
      "SkinnedVerticesErase",
      "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 48 83 EC 20 48 8D B1 90 00 00 00", 145, 149);
  if (!skin_buffers::install(buffers)) {
    log("SKIN buffers were not found: vertices a cut adds show at the feet for a while");
  }
}

}  // namespace

void install_skin_binding() {
  kcds::runtime::appearance::skin_binding::Natives skin;
  // The character manager (qword_185189BE0), read by its accessor as animation/human_overlay
  // finds it.
  skin.character_manager = static_cast<void* const*>(resolve_unique(
      "SkinBindingCharacterManager",
      "48 8B 05 ?? ?? ?? ?? 48 05 C8 01 00 00 C3 CC CC 48 8B 81 A0 03 00 00 C3", 3, 7));
  skin.allocate =
      resolve_unique("SkinBindingAllocate",
                     "40 53 48 83 EC 20 83 3D ?? ?? ?? ?? 00 48 8B D9 75 05 E8 ?? ?? ?? ?? 48 8B "
                     "05 ?? ?? ?? ?? 48 8D 54 24 38 45 33 C0 FF D0");
  skin.skin_attachment = resolve_unique("SkinBindingAttachment", kSkinAttachmentConstructor);
  // The vtable the constructor puts in (its lea, the operand at + 22).
  skin.skin_object_table =
      resolve_unique("SkinBindingAttachmentTable", kSkinAttachmentConstructor, 22, 26);
  const std::size_t cloth = kcd2s::bridge::rtti_vtable(
      image, image_size, reinterpret_cast<std::uintptr_t>(image), ".?AVCAttachmentVCLOTH@@");
  skin.cloth_attachment_table = cloth == kcd2s::bridge::knpos ? nullptr : image + cloth;
  if (!skin.cloth_attachment_table) {
    log("SKIN binding: simulated cloth was not found, so its cuts are not shown");
  }
  skin.set_cloth_rest =
      resolve_unique("SkinBindingClothRest",
                     "48 89 5C 24 08 57 48 83 EC 20 48 8B 99 00 01 00 00 49 8B F8 48 8D 4B 20");
  if (!skin.set_cloth_rest) {
    log("SKIN binding: a cloth's rest was not found, so cloth that is cut falls anew");
  }
  skin.own_look =
      resolve_unique("SkinBindingNodeLook", "48 89 5C 24 08 57 48 83 EC 30 48 8D 41 B0");
  if (!skin.own_look) {
    log("SKIN binding: a render node's look was not found, so cut pieces fall undyed");
  }
  // CSkeletonAnim: waits for the job of its character, when there is one, and ends it.
  skin.finish_pose = resolve_unique(
      "SkinBindingFinishPose",
      "48 83 EC 28 48 8B 89 E8 04 00 00 E8 ?? ?? ?? ?? 48 85 C0 75 05 48 83 C4 28 C3");
  if (!skin.character_manager || !skin.allocate || !skin.skin_attachment || !skin.finish_pose) {
    log("SKIN binding functions missing: no skins or crowns can be worn");
  }
  if (!skin.skin_object_table) {
    log("SKIN binding: the skin attachment's table was not found, so no hair loses its crown");
  }
  kcds::runtime::appearance::skin_binding::install(skin);
  install_skin_buffers();
}

}  // namespace kcds::game_client
