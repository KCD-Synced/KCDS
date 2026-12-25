#include "../epic_catalog.hpp"

#include <algorithm>
#include <set>
#include <string_view>

#include "kcd2s/testkit.hpp"

namespace identity = kcds::runtime::identity;

namespace {

bool is_lower_hex_id(std::string_view value) {
  if (value.size() != 32) {
    return false;
  }
  return std::all_of(value.begin(), value.end(), [](unsigned char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
  });
}

}  // namespace

KCD2S_TEST(epic_catalog, namespace_and_items_are_valid_and_unique) {
  KCD2S_CHECK(is_lower_hex_id(identity::kEpicCatalogNamespace));
  KCD2S_CHECK(!identity::kEpicCatalogItems.empty());
  KCD2S_CHECK(identity::kEpicCatalogItems.size() <= identity::kMaxEpicCatalogItems);

  std::set<std::string_view> seen;
  for (const char* item : identity::kEpicCatalogItems) {
    KCD2S_CHECK(item != nullptr);
    const std::string_view id(item);
    KCD2S_CHECK(is_lower_hex_id(id));
    KCD2S_CHECK(seen.insert(id).second);
  }
}

KCD2S_TEST(epic_catalog, includes_base_and_prepurchase_game_items) {
  const auto has_item = [](std::string_view target) {
    return std::any_of(identity::kEpicCatalogItems.begin(), identity::kEpicCatalogItems.end(),
                       [target](const char* item) { return std::string_view(item) == target; });
  };
  KCD2S_CHECK(has_item("f885cfa7f3974f46abfbf4ae5dcb11a0"));
  KCD2S_CHECK(has_item("d7a97fd7d48c4963bdae64681e4cd874"));
}
