#include "../bone_stretch.hpp"

#include <cmath>
#include <vector>

#include "kcd2s/testkit.hpp"

namespace stretch = kcds::runtime::animation::bone_stretch;
namespace ik = kcds::runtime::animation::hand_ik;

namespace {

bool near(const ik::QuatT& joint, float x, float y, float z) {
  return std::fabs(joint.t[0] - x) < 1e-5f && std::fabs(joint.t[1] - y) < 1e-5f &&
         std::fabs(joint.t[2] - z) < 1e-5f;
}

}  // namespace

KCD2S_TEST(bone_stretch, a_longer_bone_takes_what_hangs_from_it_along) {
  // A root, an upper arm turned a quarter around z, its roll half way, the forearm and the hand.
  const float quarter = std::sqrt(0.5f);
  std::vector<ik::QuatT> relative = {{{0, 0, 0, 1}, {0, 0, 0}},
                                     {{0, 0, quarter, quarter}, {0, 0, 1}},
                                     {{0, 0, 0, 1}, {0.15f, 0.02f, 0}},
                                     {{0, 0, 0, 1}, {0.3f, 0, 0}},
                                     {{0, 0, 0, 1}, {0.25f, 0, 0}}};
  std::vector<ik::QuatT> absolute = relative;
  const std::vector<std::uint16_t> parents = {ik::kNoParent, 0, 1, 1, 3};
  ik::Pose pose{relative.data(), absolute.data(), parents.data(), int(parents.size())};
  stretch::apply(pose, {{3, 0.1f}});
  KCD2S_CHECK(near(absolute[1], 0, 0, 1));
  KCD2S_CHECK(near(absolute[2], -0.02f, 0.165f, 1));
  KCD2S_CHECK(near(absolute[3], 0, 0.33f, 1));
  KCD2S_CHECK(near(absolute[4], 0, 0.58f, 1));
  // Two bones at once: each joint goes by its own share only.
  stretch::apply(pose, {{1, -0.2f}, {4, 0.2f}});
  KCD2S_CHECK(near(absolute[1], 0, 0, 0.8f));
  KCD2S_CHECK(near(absolute[4], 0, 0.63f, 0.8f));
}
