// Where voice is heard from: the place is the local player's own head, the way it faces is the view
// camera's. The server measures who is in earshot from the body too, so how loud a voice is and
// which walls muffle it do not change with the camera: not with the third person's distance, a free
// camera, a camera shot or the game's screens, whose studio is kilometres from the world. The
// camera's turn keeps a voice on the side of the screen its talker is drawn on.
//
// Portable: the unit test builds it.
#pragma once

#include <algorithm>
#include <optional>

#include "kcd2s/core/math.hpp"

namespace kcds::runtime::voice {

// Farther than this from the player's body, the camera is not a view of the world around them: its
// turn is a studio's, and the last one from the world is kept.
inline constexpr float kStudioMetres = 500.0f;
// The head's height over the feet when the skeleton does not tell where it is, and a talker's.
inline constexpr float kStandingHeadMetres = 1.65f;
// A head farther than this from the feet belongs to a pose of another place (a teleport's frame).
inline constexpr float kHeadReachMetres = 3.0f;

// The last view heard from, as the view matrix (3 x 4, the place in its column 3).
struct ListenerPlace {
  bool known = false;
  float matrix[12] = {};
};

// The view to hear from now: the camera's turn, at the player's head. `feet` is null outside a
// world, where the camera's own place is used, and `head` is empty when the skeleton does not tell.
inline const float* listen_from(ListenerPlace& place, const float camera[12],
                                const kcd2s::core::Vec3* feet,
                                const std::optional<kcd2s::core::Vec3>& head) {
  using kcd2s::core::distance_sq;
  const kcd2s::core::Vec3 camera_at{camera[3], camera[7], camera[11]};
  const bool in_studio = feet && distance_sq(camera_at, *feet) > kStudioMetres * kStudioMetres;
  if (!place.known || !in_studio) {
    std::copy(camera, camera + 12, place.matrix);
    place.known = true;
  }
  if (feet) {
    const bool head_known =
        head && distance_sq(*head, *feet) <= kHeadReachMetres * kHeadReachMetres;
    const kcd2s::core::Vec3 at =
        head_known ? *head : kcd2s::core::Vec3{feet->x, feet->y, feet->z + kStandingHeadMetres};
    place.matrix[3] = at.x;
    place.matrix[7] = at.y;
    place.matrix[11] = at.z;
  }
  return place.matrix;
}

}  // namespace kcds::runtime::voice
