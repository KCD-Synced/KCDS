#include "../swing.hpp"

#include <cmath>

#include "kcd2s/testkit.hpp"

using namespace kcds::runtime::animation;

namespace {

const PendulumValues game{3.0f, 20.0f, 5.0f, 3.0f};

Swing swing(float angle, float stiffness) {
  Swing one;
  one.angle = angle;
  one.stiffness = stiffness;
  return one;
}

bool near(float one, float other) {
  return std::fabs(one - other) < 0.0001f;
}

}  // namespace

KCD2S_TEST(swing, a_joint_swings_as_far_as_the_wish_shows) {
  KCD2S_CHECK(swung(game, {}) == game);
  KCD2S_CHECK(swung(game, {{swing(9.0f, 10.0f), 0.0f}}) == game);
  const PendulumValues half = swung(game, {{swing(9.0f, 10.0f), 0.5f}});
  KCD2S_CHECK(near(half.angle, 6.0f) && near(half.stiffness, 15.0f));
  // What the wish leaves out stays.
  KCD2S_CHECK(near(half.damping, 5.0f) && near(half.gravity, 3.0f));
  const PendulumValues whole = swung(game, {{swing(9.0f, 10.0f), 1.0f}});
  KCD2S_CHECK(near(whole.angle, 9.0f) && near(whole.stiffness, 10.0f));
}

KCD2S_TEST(swing, several_wishes_never_go_beyond_the_furthest) {
  const PendulumValues both = swung(game, {{swing(9.0f, 10.0f), 1.0f}, {swing(1.0f, 40.0f), 1.0f}});
  KCD2S_CHECK(near(both.angle, 5.0f) && near(both.stiffness, 25.0f));
  const PendulumValues parts =
      swung(game, {{swing(9.0f, 10.0f), 0.5f}, {swing(1.0f, 40.0f), 0.25f}});
  KCD2S_CHECK(near(parts.angle, 5.5f) && near(parts.stiffness, 20.0f));
}
