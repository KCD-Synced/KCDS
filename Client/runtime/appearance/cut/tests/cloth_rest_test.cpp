#include <cmath>

#include "../cloth_rest.hpp"
#include "kcd2s/testkit.hpp"

using kcds::runtime::appearance::cut::ClothRest;
using kcds::runtime::physical_props::ClothPoints;

namespace {

// Ten points in a column; those that would be below the ground lie on it.
ClothPoints column(float low) {
  ClothPoints points(10);
  for (int point = 0; point < 10; ++point) {
    const float height = low + 0.05f * float(point);
    points[std::size_t(point)] = {{0.0f, 0.0f, std::max(height, 0.0f)}, height <= 0.0f};
  }
  return points;
}

struct Fall {
  double landed = 0.0;
  double rests = 0.0;
};

// Falls from 1 m; the physics of `slowness` runs that much slower than time.
Fall fall(double frame, double slowness = 1.0) {
  ClothRest rest;
  Fall times;
  for (double now = 0.0; now < 8.0 && !rest.rests(); now += frame) {
    if (!rest.due(now)) {
      continue;
    }
    const double time = now / slowness;
    rest.look(column(float(1.0 - 4.905 * time * time)), now);
    if (rest.landed_at() && times.landed == 0.0) {
      times.landed = *rest.landed_at();
    }
    times.rests = now;
  }
  return times;
}

}  // namespace

KCD2S_TEST(cloth_rest, cloth_lands_on_the_ground_and_rests_after_it) {
  // The column's middle is down after 0.5 s, its top after 0.55 s.
  for (const double frame : {1.0 / 60.0, 1.0 / 15.0, 1.0 / 8.0}) {
    const Fall times = fall(frame);
    KCD2S_CHECK(times.landed > 0.5 && times.landed < 0.85);
    KCD2S_CHECK(times.rests > times.landed && times.rests < 1.1);
  }
}

KCD2S_TEST(cloth_rest, slow_physics_does_not_stop_it_in_the_air) {
  KCD2S_CHECK(fall(1.0 / 8.0, 3.0).landed > 1.5);
}

KCD2S_TEST(cloth_rest, cloth_that_hangs_still_has_not_landed) {
  ClothRest rest;
  for (int look = 0; look < 20; ++look) {
    rest.look(column(0.3f), look * 0.1);
  }
  KCD2S_CHECK(!rest.landed_at() && !rest.rests());
}
