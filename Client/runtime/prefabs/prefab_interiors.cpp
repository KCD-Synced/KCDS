#include "prefab_interiors.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <vector>

#include "../local_player/local_body.hpp"
#include "../world/interior.hpp"
#include "interior_rooms.hpp"
#include "template_xml.hpp"

namespace kcds::runtime::prefabs::interiors {
namespace {

// The label of an AreaUnion whose rooms are a building's inside, and the link that joins a room.
constexpr char kInteriorLabel[] = "interior";
constexpr char kMemberLink[] = "area_union_member";
// The most room points read from one outline (a room is a few corners).
constexpr std::size_t kMostPoints = 64;

Logger log_line = nullptr;
// Each placed prefab's interior rooms, by its name.
std::map<std::string, std::vector<rooms::Room>> placed;
// Whether the player was in one at the last frame.
bool was_inside = false;

// What the template says of one of its objects, as far as rooms go.
struct Object {
  std::string id;
  std::string entity_class;
  rooms::Area area;
  std::vector<std::string> labels;
  std::vector<std::string> members;
};

Object read_object(void* node) {
  Object object;
  object.id = xml::attribute(node, "Id");
  object.entity_class = xml::attribute(node, "EntityClass");
  xml::numbers(xml::attribute(node, "Pos"), object.area.position, 3);
  float editor_turn[4] = {};
  if (xml::numbers(xml::attribute(node, "Rotate"), editor_turn, 4)) {
    // The editor writes w, x, y, z.
    object.area.rotation[0] = editor_turn[1];
    object.area.rotation[1] = editor_turn[2];
    object.area.rotation[2] = editor_turn[3];
    object.area.rotation[3] = editor_turn[0];
  }
  xml::numbers(xml::attribute(node, "Height"), &object.area.height, 1);
  xml::each_child(node, [&](void* part) {
    if (xml::is_tag(part, "Properties")) {
      object.labels = rooms::labels(xml::attribute(part, "Label"));
      return;
    }
    if (xml::is_tag(part, "Points")) {
      xml::each_child(part, [&](void* point) {
        std::array<float, 3> at{};
        if (object.area.points.size() < kMostPoints &&
            xml::numbers(xml::attribute(point, "Pos"), at.data(), 3)) {
          object.area.points.push_back(at);
        }
      });
      return;
    }
    if (xml::is_tag(part, "EntityLinks")) {
      xml::each_child(part, [&](void* link) {
        if (xml::attribute(link, "Name") == kMemberLink) {
          object.members.push_back(xml::attribute(link, "TargetId"));
        }
      });
    }
  });
  return object;
}

}  // namespace

void install(Logger logger) {
  log_line = logger;
}

int add(const std::string& name, void* objects, const float at[3], const float turn[4]) {
  placed.erase(name);
  if (!objects) {
    return 0;
  }
  std::vector<Object> all;
  xml::each_child(objects, [&](void* node) { all.push_back(read_object(node)); });
  // The rooms an interior union joins.
  std::set<std::string> interior_rooms;
  for (const Object& object : all) {
    const bool interior = std::find(object.labels.begin(), object.labels.end(), kInteriorLabel) !=
                          object.labels.end();
    if (object.entity_class == "AreaUnion" && interior) {
      interior_rooms.insert(object.members.begin(), object.members.end());
    }
  }
  std::vector<rooms::Room> kept;
  for (const Object& object : all) {
    if (interior_rooms.count(object.id) == 0) {
      continue;
    }
    rooms::Room room = rooms::place(object.area, at, turn);
    if (!room.outline.empty()) {
      kept.push_back(std::move(room));
    }
  }
  const int count = static_cast<int>(kept.size());
  if (!kept.empty()) {
    placed[name] = std::move(kept);
    if (log_line) {
      log_line("PREFABS %s: %d interior rooms", name.c_str(), count);
    }
  }
  return count;
}

void remove(const std::string& name) {
  placed.erase(name);
}

void frame() {
  if (placed.empty() && !was_inside) {
    return;
  }
  bool inside = false;
  const auto body = kcds::runtime::local_body::latest();
  if (body) {
    const float feet[3] = {body->position.x, body->position.y, body->position.z};
    for (const auto& [name, kept] : placed) {
      for (const rooms::Room& room : kept) {
        if (rooms::inside(room, feet)) {
          inside = true;
          break;
        }
      }
      if (inside) {
        break;
      }
    }
  }
  if (inside != was_inside) {
    kcds::runtime::world::interior::hold(inside);
    was_inside = inside;
    if (log_line) {
      log_line("PREFABS player %s a placed building's rooms", inside ? "entered" : "left");
    }
  }
}

void reset() {
  placed.clear();
  was_inside = false;
}

}  // namespace kcds::runtime::prefabs::interiors
