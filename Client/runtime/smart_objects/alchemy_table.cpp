#include "alchemy_table.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

#include "../props/prop_entity.hpp"
#include "alchemy_table_parts.hpp"

namespace kcds::runtime::smart_objects::alchemy_table {
namespace {

namespace entity = props::entity;

constexpr std::size_t kNameMax = 96;
constexpr std::size_t kPathMax = 160;
// The slot of the table's entity the stove is shown in once slot 0 has the things' places.
constexpr int kStoveSlot = 1;

void* named(const std::vector<void*>& entities, std::string_view name) {
  const auto found = std::find_if(entities.begin(), entities.end(), [&](void* candidate) {
    return entity::name_of(candidate, kNameMax) == name;
  });
  return found == entities.end() ? nullptr : *found;
}

bool same_path(std::string_view a, std::string_view b) {
  return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](unsigned char x, unsigned char y) {
    return std::tolower(x) == std::tolower(y);
  });
}

void make_phial(void* phial, const Phial& what) {
  if (!phial) {
    return;
  }
  entity::set_script_properties(phial, {{.key = "alchemy_type", .number = float(what.type)},
                                        {.key = "slot_name", .text = what.place}});
  entity::show_mesh(phial, kPhialModel);
}

}  // namespace

bool complete(const std::vector<void*>& entities) {
  void* table = named(entities, kTable);
  if (!table || !same_path(entity::mesh_file(table, kPathMax), kStove)) {
    return false;
  }
  if (entity::show_mesh(table, kPlaces)) {
    entity::show_mesh(table, std::string(kStove), kStoveSlot);
  }
  void* halter = named(entities, kHalter);
  if (halter && !entity::character(halter)) {
    entity::load_character(halter, 0, kHalterModel);
  }
  if (void* bellows = named(entities, kBellows)) {
    entity::load_character(bellows, 0, kBellowsModel);
  }
  for (const Phial& phial : kPhials) {
    make_phial(named(entities, phial.entity), phial);
  }
  for (const Link& link : kLinks) {
    entity::link(named(entities, link.from), named(entities, link.to), link.name);
  }
  return true;
}

}  // namespace kcds::runtime::smart_objects::alchemy_table
