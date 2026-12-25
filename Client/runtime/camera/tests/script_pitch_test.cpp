#include "../script_pitch.hpp"

#include "kcd2s/testkit.hpp"

namespace pitch = kcds::runtime::camera::script_pitch;

KCD2S_TEST(script_pitch, a_walk_style_of_tags_only_leaves_the_pitch_to_the_player) {
  pitch::Request request;
  request.running = true;
  request.plays_on_body = pitch::plays_on_body(false, false, false);
  KCD2S_CHECK(!request.plays_on_body);
  KCD2S_CHECK(!pitch::levels_view(request));
}

KCD2S_TEST(script_pitch, a_fragment_or_a_clip_levels_the_view) {
  pitch::Request request;
  request.running = true;
  request.plays_on_body = pitch::plays_on_body(true, false, false);
  KCD2S_CHECK(pitch::levels_view(request));
  request.plays_on_body = pitch::plays_on_body(false, true, false);
  KCD2S_CHECK(pitch::levels_view(request));
}

KCD2S_TEST(script_pitch, a_request_put_back_after_it_ended_plays_nothing) {
  pitch::Request request;
  request.running = true;
  request.plays_on_body = pitch::plays_on_body(true, true, true);
  KCD2S_CHECK(!pitch::levels_view(request));
}

KCD2S_TEST(script_pitch, lock_rotation_keeps_the_levelled_view_even_with_tags_only) {
  pitch::Request request;
  request.running = true;
  request.plays_on_body = pitch::plays_on_body(false, false, false);
  request.lock_rotation = true;
  KCD2S_CHECK(pitch::levels_view(request));
}

KCD2S_TEST(script_pitch, no_request_leaves_the_view_alone) {
  pitch::Request request;
  request.plays_on_body = true;
  request.lock_rotation = true;
  KCD2S_CHECK(!pitch::levels_view(request));
}
