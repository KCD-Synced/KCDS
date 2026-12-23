// Whether a script animation takes the up and down of the player's camera. A fragment or clip a
// script plays moves the body's head, and the game's view follows the head: a cutscene's clip bowed
// it so far that the third-person camera looked straight down. Under such a request the third
// person keeps only the view's heading, a little down (third_person.cpp). A request that only puts
// tags on the body (a walk style, a carried lamp or basket) or one put back after it ended plays
// nothing of its own: the body walks and looks as the game's, and the player keeps the pitch. A
// request with lockRotation keeps the levelled view as before. Pure.
#pragma once

namespace kcds::runtime::camera::script_pitch {

// The running request as the camera sees it.
struct Request {
  // A request runs on the local body (and neither NoClip nor a scripted shot has the camera).
  bool running = false;
  // It plays a fragment or a clip on the body, and was not put back after it ended (restore).
  bool plays_on_body = false;
  // playAnimation lockRotation.
  bool lock_rotation = false;
};

// Whether the request plays something of its own on the body.
inline bool plays_on_body(bool has_fragment, bool has_clip, bool restored) {
  if (restored) {
    return false;
  }
  return has_fragment || has_clip;
}

// Whether the camera's pitch is levelled for the request.
inline bool levels_view(const Request& request) {
  if (!request.running) {
    return false;
  }
  if (request.lock_rotation) {
    return true;
  }
  return request.plays_on_body;
}

}  // namespace kcds::runtime::camera::script_pitch
