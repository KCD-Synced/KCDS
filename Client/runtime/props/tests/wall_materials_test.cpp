#include "../wall_materials.hpp"

#include <string>

#include "kcd2s/testkit.hpp"

using kcds::runtime::props::walls::kMaxSurfaceBytes;
using kcds::runtime::props::walls::valid_surface;

// A wall's surface type names one of the game's: "mat_" and lower-case letters, digits or "_",
// nothing that could leave the material file's attribute or name a path.
KCD2S_TEST(wall_materials, surface_names) {
  KCD2S_CHECK(valid_surface("mat_default"));
  KCD2S_CHECK(valid_surface("mat_wood"));
  KCD2S_CHECK(valid_surface("mat_stairs_stone"));
  KCD2S_CHECK(!valid_surface(""));
  KCD2S_CHECK(!valid_surface("mat_"));
  KCD2S_CHECK(!valid_surface("wood"));
  KCD2S_CHECK(!valid_surface("mat_Wood"));
  KCD2S_CHECK(!valid_surface("mat_wood\" Shader=\"Illum"));
  KCD2S_CHECK(!valid_surface("mat_../x"));
  KCD2S_CHECK(!valid_surface("mat_" + std::string(kMaxSurfaceBytes, 'a')));
}
