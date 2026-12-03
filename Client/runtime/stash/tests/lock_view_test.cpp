#include "../lock_view.hpp"

#include "kcd2s/testkit.hpp"

using kcds::runtime::stash::lock_can_be_shown;

KCD2S_TEST(stash_lock_view, a_static_mesh_has_no_lock_to_show) {
  KCD2S_CHECK(!lock_can_be_shown("objects/buildings/furniture/wardrobe_a.cgf"));
  KCD2S_CHECK(!lock_can_be_shown("Objects/Furniture/Cabinet_B.CGF"));
}

KCD2S_TEST(stash_lock_view, a_character_or_animated_model_shows_its_lock) {
  // A character or an animated model in slot 0: no static mesh there.
  KCD2S_CHECK(lock_can_be_shown(""));
  // A static mesh of another kind of file is not known to lack one.
  KCD2S_CHECK(lock_can_be_shown("objects/characters/assets/chest/chest_fancy_b.cga"));
  KCD2S_CHECK(lock_can_be_shown("a.b"));
}
