// Voice is heard from the player's head, whatever the camera does, and faces as the camera does.
#include "listener_place.hpp"

#include <cmath>

#include "kcd2s/testkit.hpp"

using kcd2s::core::Vec3;
using kcds::runtime::voice::kStandingHeadMetres;
using kcds::runtime::voice::listen_from;
using kcds::runtime::voice::ListenerPlace;

namespace {

void view_at(float matrix[12], float x, float y, float z) {
  for (int index = 0; index < 12; ++index) {
    matrix[index] = 0.0f;
  }
  matrix[0] = matrix[5] = matrix[10] = 1.0f;
  matrix[3] = x;
  matrix[7] = y;
  matrix[11] = z;
}

// The same place, turned to face -Y.
void turned_view_at(float matrix[12], float x, float y, float z) {
  view_at(matrix, x, y, z);
  matrix[0] = matrix[5] = -1.0f;
}

bool stands_at(const float* view, float x, float y, float z) {
  return std::fabs(view[3] - x) < 0.001f && std::fabs(view[7] - y) < 0.001f &&
         std::fabs(view[11] - z) < 0.001f;
}

}  // namespace

KCD2S_TEST(listener_place, heard_from_the_head_and_not_the_camera) {
  ListenerPlace place;
  const Vec3 feet{10.0f, 20.0f, 5.0f};
  const Vec3 head{10.1f, 20.2f, 6.1f};
  // The third person's camera behind the body, then a free camera far over it.
  float behind[12];
  float above[12];
  view_at(behind, 10.4f, 16.0f, 6.8f);
  view_at(above, 60.0f, 20.0f, 90.0f);
  KCD2S_CHECK(stands_at(listen_from(place, behind, &feet, head), 10.1f, 20.2f, 6.1f));
  KCD2S_CHECK(stands_at(listen_from(place, above, &feet, head), 10.1f, 20.2f, 6.1f));
}

KCD2S_TEST(listener_place, faces_as_the_camera_does) {
  ListenerPlace place;
  const Vec3 feet;
  float ahead[12];
  float back[12];
  view_at(ahead, 0.0f, -2.4f, 1.8f);
  turned_view_at(back, 0.0f, 2.4f, 1.8f);
  KCD2S_CHECK_EQ(listen_from(place, ahead, &feet, std::nullopt)[5], 1.0f);
  KCD2S_CHECK_EQ(listen_from(place, back, &feet, std::nullopt)[5], -1.0f);
}

KCD2S_TEST(listener_place, the_inventory_studio_keeps_the_world_turn) {
  ListenerPlace place;
  float world[12];
  float studio[12];
  view_at(world, 754.8f, 3348.8f, 143.6f);
  turned_view_at(studio, -3909.4f, -4001.7f, 51.3f);
  const Vec3 feet{754.7f, 3348.8f, 142.0f};
  listen_from(place, world, &feet, std::nullopt);
  const float* heard = listen_from(place, studio, &feet, std::nullopt);
  KCD2S_CHECK_EQ(heard[5], 1.0f);
  KCD2S_CHECK(stands_at(heard, 754.7f, 3348.8f, 142.0f + kStandingHeadMetres));
  // The body carried on (a cart, a horse) while the screen is open: heard from where it is now.
  const Vec3 moved{760.0f, 3350.0f, 142.0f};
  KCD2S_CHECK(stands_at(listen_from(place, studio, &moved, std::nullopt), 760.0f, 3350.0f,
                        142.0f + kStandingHeadMetres));
  // Closed again: the world camera's turn.
  float turned[12];
  turned_view_at(turned, 760.0f, 3350.0f, 143.6f);
  KCD2S_CHECK_EQ(listen_from(place, turned, &moved, std::nullopt)[5], -1.0f);
}

KCD2S_TEST(listener_place, a_head_of_another_place_is_not_used) {
  ListenerPlace place;
  float camera[12];
  view_at(camera, 0.0f, 0.0f, 1.7f);
  const Vec3 feet;
  const Vec3 head{400.0f, 0.0f, 0.0f};
  KCD2S_CHECK(stands_at(listen_from(place, camera, &feet, head), 0.0f, 0.0f, kStandingHeadMetres));
}

KCD2S_TEST(listener_place, without_a_body_the_camera_is_heard_from) {
  ListenerPlace place;
  float first[12];
  float far[12];
  view_at(first, 0.0f, 0.0f, 0.0f);
  view_at(far, 5000.0f, 0.0f, 0.0f);
  KCD2S_CHECK(stands_at(listen_from(place, far, nullptr, std::nullopt), 5000.0f, 0.0f, 0.0f));
  KCD2S_CHECK(stands_at(listen_from(place, first, nullptr, std::nullopt), 0.0f, 0.0f, 0.0f));
}
