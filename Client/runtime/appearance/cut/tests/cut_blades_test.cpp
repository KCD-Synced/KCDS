#include "../cut_blades.hpp"

#include <cmath>

#include "../cut_opening.hpp"
#include "kcd2s/testkit.hpp"

using kcds::runtime::appearance::cut::Blades;

namespace {

bool near(double a, double b) {
  return std::fabs(a - b) < 1e-6;
}

}  // namespace

KCD2S_TEST(cut_blades, they_go_to_the_end_and_on) {
  Blades blades;
  blades.go_through(10.0, 0.3, 0.05, 3.0);
  KCD2S_CHECK(near(blades.at(9.0), 0.0) && near(blades.at(11.0), 0.1));
  // On past the end, so the last cloth opens too.
  KCD2S_CHECK(near(blades.at(14.0), 0.4));
}

KCD2S_TEST(cut_blades, a_script_leads_them) {
  Blades blades;
  blades.go(0.0, 0.1, 2.0);
  KCD2S_CHECK(near(blades.at(1.0), 0.05) && near(blades.at(9.0), 0.1));
  // Sent on half way: no jump.
  blades.go(1.0, 0.25, 4.0);
  KCD2S_CHECK(near(blades.at(1.0), 0.05) && near(blades.at(5.0), 0.25));
  // Back, and on again.
  blades.go(6.0, 0.05, 2.0);
  KCD2S_CHECK(near(blades.at(7.0), 0.15) && near(blades.at(9.0), 0.05));
  blades.go(7.0, 0.25, 1.0);
  KCD2S_CHECK(near(blades.at(7.5), 0.2) && near(blades.at(8.0), 0.25));
  // Already at the end of a line of 0.25 m: the last cloth still opens.
  blades.go_through(8.0, 0.25, 0.05, 1.0);
  KCD2S_CHECK(near(blades.at(9.0), 0.3));
}

KCD2S_TEST(cut_blades, the_last_cloth_opens_soon_after_the_blades) {
  using namespace kcds::runtime::appearance::cut;
  for (const std::size_t steps : {6u, 10u, 16u}) {
    Opening opening;
    opening.steps.resize(steps);
    opening.length = 1.0f;
    opening.lag = 0.005f;
    const auto open_at = [&](const Blades& blades, double now) {
      return settled(opening_weights(opening, float(blades.at(now)) / opening.length));
    };
    // Led to the end before, it only opens its last cloth.
    for (const double end : {1.0, 0.9999}) {
      Blades led;
      led.rest(end);
      led.go_through(0.0, 1.0, tail_of(opening), 3.0);
      KCD2S_CHECK(!open_at(led, 0.8) && open_at(led, 1.01));
    }
    Blades whole;
    whole.go_through(0.0, 1.0, tail_of(opening), 3.0);
    KCD2S_CHECK(near(whole.at(1.5), 0.5) && near(whole.at(3.0), 1.0));
    KCD2S_CHECK(!open_at(whole, 3.0) && open_at(whole, 4.01));
  }
}

KCD2S_TEST(cut_blades, they_wait_for_another_skin) {
  Blades blades;
  blades.go(0.0, 0.2, 2.0);
  blades.rest(blades.at(1.0));
  KCD2S_CHECK(near(blades.at(5.0), 0.1));
  blades.go(6.0, 0.2, 1.0);
  KCD2S_CHECK(near(blades.at(6.5), 0.15));
}
