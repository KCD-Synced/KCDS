#include "../shadow_model.hpp"

#include <string>

#include "kcd2s/testkit.hpp"

using kcds::runtime::props::take_shadow_mark;
using kcds::runtime::props::with_shadow_mark;

KCD2S_TEST(props_shadow_model, a_marked_model_casts_no_shadow) {
  std::string model = "objects/manmade/common_furniture/barrels/barrel_a.cgf;noshadow";
  KCD2S_CHECK(!take_shadow_mark(model));
  KCD2S_CHECK(model == "objects/manmade/common_furniture/barrels/barrel_a.cgf");
  KCD2S_CHECK(with_shadow_mark(model, false) ==
              "objects/manmade/common_furniture/barrels/barrel_a.cgf;noshadow");
}

KCD2S_TEST(props_shadow_model, any_other_model_casts_shadows_as_it_is) {
  std::string model = "objects/manmade/common_furniture/barrels/barrel_a.cgf";
  KCD2S_CHECK(take_shadow_mark(model));
  KCD2S_CHECK(model == "objects/manmade/common_furniture/barrels/barrel_a.cgf");
  std::string prefab = "prefab:{0E5C0D52-1E9B-4F47-9A0D-6F0B0C1D2E3F};nodoors";
  KCD2S_CHECK(take_shadow_mark(prefab));
  KCD2S_CHECK(prefab == "prefab:{0E5C0D52-1E9B-4F47-9A0D-6F0B0C1D2E3F};nodoors");
  std::string empty;
  KCD2S_CHECK(take_shadow_mark(empty));
  KCD2S_CHECK(with_shadow_mark(model, true) == model);
}
