// A template's rooms placed where its prefab stands, and who is inside them.
#include "../interior_rooms.hpp"

#include "kcd2s/testkit.hpp"

namespace rooms = kcds::runtime::prefabs::rooms;

namespace {

// A room of a city house's template (its upper floor): the area's place, its outline, its height.
rooms::Area upper_room() {
  rooms::Area area;
  area.position[0] = -5.5f;
  area.position[1] = -2.38f;
  area.position[2] = 4.84f;
  area.points = {
      {0.0f, 0.0f, 0.0f}, {0.0f, -2.98f, -0.1f}, {5.32f, -2.97f, -0.1f}, {5.32f, 0.0f, -0.1f}};
  area.height = 4.15f;
  return area;
}

}  // namespace

KCD2S_TEST(interior_rooms, a_room_stands_where_its_prefab_does) {
  const float at[3] = {100.0f, 200.0f, 50.0f};
  const float straight[4] = {0.0f, 0.0f, 0.0f, 1.0f};
  const rooms::Room room = rooms::place(upper_room(), at, straight);
  KCD2S_CHECK(room.outline.size() == 4);
  // In the middle of the room, standing on its floor.
  const float middle[3] = {97.16f, 196.13f, 54.8f};
  KCD2S_CHECK(rooms::inside(room, middle));
  // The same spot a storey down, and a step outside its wall.
  const float below[3] = {97.16f, 196.13f, 50.0f};
  KCD2S_CHECK(!rooms::inside(room, below));
  const float outside[3] = {101.0f, 196.13f, 54.8f};
  KCD2S_CHECK(!rooms::inside(room, outside));
}

KCD2S_TEST(interior_rooms, a_turned_prefab_turns_its_rooms) {
  const float at[3] = {0.0f, 0.0f, 0.0f};
  // A quarter turn about z: x goes to y.
  const float quarter[4] = {0.0f, 0.0f, 0.70710678f, 0.70710678f};
  const rooms::Room room = rooms::place(upper_room(), at, quarter);
  // The middle (-2.84, -3.87) turned to (3.87, -2.84).
  const float middle[3] = {3.87f, -2.84f, 4.8f};
  KCD2S_CHECK(rooms::inside(room, middle));
  const float unturned[3] = {-2.84f, -3.87f, 4.8f};
  KCD2S_CHECK(!rooms::inside(room, unturned));
}

KCD2S_TEST(interior_rooms, an_outline_of_two_points_is_no_room) {
  rooms::Area area = upper_room();
  area.points.resize(2);
  const float at[3] = {0.0f, 0.0f, 0.0f};
  const float straight[4] = {0.0f, 0.0f, 0.0f, 1.0f};
  const rooms::Room room = rooms::place(area, at, straight);
  KCD2S_CHECK(room.outline.empty());
  const float point[3] = {-2.84f, -3.87f, 4.8f};
  KCD2S_CHECK(!rooms::inside(room, point));
}

KCD2S_TEST(interior_rooms, a_union_label_is_read_as_its_parts) {
  const auto found = rooms::labels("private; personal; interior;");
  KCD2S_CHECK(found.size() == 3);
  KCD2S_CHECK(found[2] == "interior");
  KCD2S_CHECK(rooms::labels("").empty());
  KCD2S_CHECK(rooms::labels(" ; ;").empty());
}
