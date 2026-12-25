#include "../tree_merge.hpp"

#include <string>

#include "kcd2s/testkit.hpp"

using kcds::runtime::startup_tables::is_tree_patch;
using kcds::runtime::startup_tables::merge_tree_patches;

namespace {

// A table shaped like the game's CharacterComponent.xml.
const std::string kTable =
    "<?xml version=\"1.0\" encoding=\"us-ascii\"?>\n"
    "<database name=\"barbora\">\n"
    "<CharacterComponents version=\"6\">\n"
    "<Component Name=\"Male\" Race=\"Human\" Gender=\"Male\">\n"
    "<DerivedComponents>\n"
    "<Component Name=\"Clothing\" FilePath=\"humans/male/clothing/\">\n"
    "<DerivedComponents>\n"
    "<Clothing Name=\"TunicShort\" ArmorType=\"TunicShort\">\n"
    "<Elements><SkinElement EquipmentPart=\"torso\" Model=\"a.skin\" /></Elements>\n"
    "<DerivedComponents>\n"
    "<Clothing Name=\"TunicShort05_m01\" ArmorType=\"LeatherApron\" />\n"
    "</DerivedComponents>\n"
    "</Clothing>\n"
    "</DerivedComponents>\n"
    "</Component>\n"
    "</DerivedComponents>\n"
    "</Component>\n"
    "<!-- the women -->\n"
    "<Component Name=\"Female\" Race=\"Human\" Gender=\"Female\" />\n"
    "</CharacterComponents>\n"
    "</database>\n";

std::size_t count(const std::string& text, const std::string& part) {
  std::size_t found = 0;
  for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) {
    ++found;
  }
  return found;
}

}  // namespace

KCD2S_TEST(tree_merge, a_new_clothing_goes_under_the_real_nodes_of_its_path) {
  const std::string patch =
      "<database name=\"barbora\"><CharacterComponents>"
      "<Component Name=\"Male\" Race=\"Human\"><DerivedComponents>"
      "<Component Name=\"Clothing\"><DerivedComponents>"
      "<Clothing Name=\"TunicShort\"><DerivedComponents>"
      "<Clothing Name=\"mod_apron\" ArmorType=\"LeatherApron\">"
      "<Elements><SkinElement EquipmentPart=\"torso\" Model=\"apron.skin\" /></Elements>"
      "</Clothing>"
      "</DerivedComponents></Clothing>"
      "</DerivedComponents></Component>"
      "</DerivedComponents></Component>"
      "</CharacterComponents></database>";
  const auto merged = merge_tree_patches(kTable, {patch});
  KCD2S_CHECK(merged.has_value());
  // The path's nodes are not copied: one of each, with their own values kept.
  KCD2S_CHECK_EQ(count(*merged, "Name=\"Male\""), 1u);
  KCD2S_CHECK_EQ(count(*merged, "Name=\"Clothing\""), 1u);
  KCD2S_CHECK_EQ(count(*merged, "Name=\"TunicShort\""), 1u);
  KCD2S_CHECK(merged->find("FilePath=\"humans/male/clothing/\"") != std::string::npos);
  KCD2S_CHECK(merged->find("Gender=\"Male\"") != std::string::npos);
  // The new clothing sits after its sibling, inside TunicShort's DerivedComponents.
  const std::size_t sibling = merged->find("Name=\"TunicShort05_m01\"");
  const std::size_t added = merged->find("Name=\"mod_apron\"");
  const std::size_t list_end = merged->find("</DerivedComponents>", sibling);
  KCD2S_CHECK(sibling != std::string::npos && added != std::string::npos);
  KCD2S_CHECK(sibling < added && added < list_end);
  KCD2S_CHECK(merged->find("Model=\"apron.skin\"") != std::string::npos);
  // The rest of the table is as it was: the comment, the women, the declaration.
  KCD2S_CHECK(merged->find("<!-- the women -->") != std::string::npos);
  KCD2S_CHECK(merged->find("Name=\"Female\"") != std::string::npos);
  KCD2S_CHECK(merged->rfind("<?xml version=\"1.0\" encoding=\"us-ascii\"?>", 0) == 0);
}

KCD2S_TEST(tree_merge, a_patch_changes_values_of_a_node_it_names) {
  const std::string patch =
      "<database name='barbora'><CharacterComponents><Component Name='Male'><DerivedComponents>"
      "<Component Name='Clothing'><DerivedComponents><Clothing Name='TunicShort'>"
      "<DerivedComponents><Clothing Name='TunicShort05_m01' ArmorType='TunicShort' Extra='1'/>"
      "</DerivedComponents></Clothing></DerivedComponents></Component></DerivedComponents>"
      "</Component></CharacterComponents></database>";
  const auto merged = merge_tree_patches(kTable, {patch});
  KCD2S_CHECK(merged.has_value());
  KCD2S_CHECK(merged->find("Name='TunicShort05_m01' ArmorType='TunicShort' Extra='1'") !=
              std::string::npos);
  KCD2S_CHECK_EQ(count(*merged, "TunicShort05_m01"), 1u);
}

KCD2S_TEST(tree_merge, a_list_of_unnamed_entries_replaces_the_tables) {
  const std::string patch =
      "<database><CharacterComponents><Component Name=\"Male\"><DerivedComponents>"
      "<Component Name=\"Clothing\"><DerivedComponents><Clothing Name=\"TunicShort\">"
      "<Elements><SkinElement EquipmentPart=\"torso\" Model=\"b.skin\" /></Elements>"
      "</Clothing></DerivedComponents></Component></DerivedComponents></Component>"
      "</CharacterComponents></database>";
  const auto merged = merge_tree_patches(kTable, {patch});
  KCD2S_CHECK(merged.has_value());
  KCD2S_CHECK(merged->find("a.skin") == std::string::npos);
  KCD2S_CHECK_EQ(count(*merged, "b.skin"), 1u);
}

KCD2S_TEST(tree_merge, patches_merge_in_order_and_a_new_root_is_added) {
  const std::string first =
      "<database><CharacterComponents><Component Name=\"Goat\" Race=\"Goat\" />"
      "</CharacterComponents></database>";
  const std::string second =
      "<database><CharacterComponents><Component Name=\"Goat\" Gender=\"Male\" />"
      "</CharacterComponents></database>";
  const auto merged = merge_tree_patches(kTable, {first, second});
  KCD2S_CHECK(merged.has_value());
  KCD2S_CHECK_EQ(count(*merged, "Name=\"Goat\""), 1u);
  KCD2S_CHECK(merged->find("<Component Name=\"Goat\" Race=\"Goat\" Gender=\"Male\" />") !=
              std::string::npos);
}

KCD2S_TEST(tree_merge, text_that_is_not_a_table_is_refused) {
  KCD2S_CHECK(!merge_tree_patches(kTable, {"<database><CharacterComponents>"}).has_value());
  KCD2S_CHECK(!merge_tree_patches(kTable, {"<other />"}).has_value());
  KCD2S_CHECK(!merge_tree_patches("<database><a></b></database>", {}).has_value());
  KCD2S_CHECK(!merge_tree_patches(kTable, {"<database x=1 />"}).has_value());
  // No patch: the table as it was.
  KCD2S_CHECK(merge_tree_patches(kTable, {}).value() == kTable);
}

KCD2S_TEST(tree_merge, only_character_component_patches_are_merged) {
  KCD2S_CHECK(is_tree_patch("Libs/Tables/Character/CharacterComponent__shirtless.xml"));
  KCD2S_CHECK(is_tree_patch("libs\\tables\\character\\charactercomponent__mod.XML"));
  KCD2S_CHECK(!is_tree_patch("Libs/Tables/Character/CharacterComponent.xml"));
  KCD2S_CHECK(!is_tree_patch("Libs/Tables/Character/CharacterComponent__.xml"));
  KCD2S_CHECK(!is_tree_patch("Libs/Tables/item/item__mod.xml"));
  KCD2S_CHECK(!is_tree_patch("Libs/Tables/Character/sub/CharacterComponent__mod.xml"));
}

KCD2S_TEST(tree_merge, preserves_utf8_bom_and_comment_only_containers) {
  const std::string bom_table = std::string("\xEF\xBB\xBF", 3) + kTable;
  const std::string patch =
      "<database name=\"barbora\"><CharacterComponents>"
      "<Component Name=\"Male\"><DerivedComponents>"
      "<!-- unchanged children -->"
      "</DerivedComponents></Component>"
      "</CharacterComponents></database>";
  const auto merged = merge_tree_patches(bom_table, {patch});
  KCD2S_CHECK(merged.has_value());
  KCD2S_CHECK(merged->rfind("\xEF\xBB\xBF<?xml", 0) == 0);
  KCD2S_CHECK(merged->find("Name=\"TunicShort05_m01\"") != std::string::npos);
  KCD2S_CHECK(merged->find("Name=\"Clothing\"") != std::string::npos);
}
