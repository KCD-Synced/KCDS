#include "../script_blocks.hpp"

#include <string>
#include <vector>

#include "kcd2s/testkit.hpp"

using kcds::runtime::campaign::blocked_by;

KCD2S_TEST(campaign_script_blocks, a_module_and_those_inside_it_are_blocked) {
  const std::vector<std::string> blocked = {"kutnohorsko::tarasMura"};
  KCD2S_CHECK(blocked_by("brambora::Barbora::kutnohorsko::tarasMura", blocked) == &blocked[0]);
  KCD2S_CHECK(blocked_by("brambora::Barbora::kutnohorsko::tarasMura::hlavni_cast_questu",
                         blocked) == &blocked[0]);
  // Without case.
  KCD2S_CHECK(blocked_by("brambora::Barbora::Kutnohorsko::TarasMura", blocked) != nullptr);
}

KCD2S_TEST(campaign_script_blocks, other_modules_start) {
  const std::vector<std::string> blocked = {"kutnohorsko::tarasMura"};
  // The parent, a sibling, and one whose name only begins the same.
  KCD2S_CHECK(blocked_by("brambora::Barbora::kutnohorsko", blocked) == nullptr);
  KCD2S_CHECK(blocked_by("brambora::Barbora::kutnohorsko::bratriZCimburka", blocked) == nullptr);
  KCD2S_CHECK(blocked_by("brambora::Barbora::kutnohorsko::tarasMuraX", blocked) == nullptr);
  // The game's root module has no name.
  KCD2S_CHECK(blocked_by("", blocked) == nullptr);
  KCD2S_CHECK(blocked_by("brambora::Barbora::kutnohorsko::tarasMura", {}) == nullptr);
}
