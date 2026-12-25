#include "dead_body.hpp"

#include "kcd2s/testkit.hpp"

namespace {

using namespace kcds::runtime::npcs::dead_body;

int first = 0;
int second = 0;

KCD2S_TEST(dead_body, a_dead_body_with_a_new_skeleton_came_back) {
  KCD2S_CHECK(came_back(true, &first, &second, false));
  KCD2S_CHECK(came_back(true, nullptr, &second, false));
}

KCD2S_TEST(dead_body, a_dead_body_shown_again_with_its_skeleton_came_back) {
  KCD2S_CHECK(came_back(true, &first, &first, true));
}

KCD2S_TEST(dead_body, a_dead_body_that_keeps_its_skeleton_did_not_come_back) {
  KCD2S_CHECK(!came_back(true, &first, &first, false));
}

KCD2S_TEST(dead_body, a_dead_body_without_a_skeleton_waits_for_one) {
  KCD2S_CHECK(!came_back(true, &first, nullptr, false));
  KCD2S_CHECK(!came_back(true, &first, nullptr, true));
}

KCD2S_TEST(dead_body, a_living_body_never_comes_back_as_dead) {
  KCD2S_CHECK(!came_back(false, &first, &second, true));
}

KCD2S_TEST(dead_body, a_body_that_came_back_is_laid_out_once_it_is_there_and_shown) {
  KCD2S_CHECK(can_lay_out_again(true, true, false));
  KCD2S_CHECK(!can_lay_out_again(false, true, false));
  KCD2S_CHECK(!can_lay_out_again(true, false, false));
  KCD2S_CHECK(!can_lay_out_again(true, true, true));
}

KCD2S_TEST(dead_body, the_simulator_captures_only_while_no_pose_is_reported) {
  KCD2S_CHECK(simulator_pose(false, false) == SimulatorPose::Capture);
  KCD2S_CHECK(simulator_pose(true, false) == SimulatorPose::LayOut);
  KCD2S_CHECK(simulator_pose(true, true) == SimulatorPose::Keep);
}

KCD2S_TEST(dead_body, a_ragdoll_is_made_one_anew_through_alive_then_ragdoll) {
  KCD2S_CHECK(lay_out_step(false, true, true) == LayOutStep::Unragdoll);
  KCD2S_CHECK(lay_out_step(true, false, true) == LayOutStep::Ragdoll);
  // The ragdoll step comes first: a body that came back again meanwhile still finishes it.
  KCD2S_CHECK(lay_out_step(true, true, true) == LayOutStep::Ragdoll);
  KCD2S_CHECK(lay_out_step(false, false, true) == LayOutStep::None);
  // A hidden or missing body waits.
  KCD2S_CHECK(lay_out_step(true, true, false) == LayOutStep::None);
}

KCD2S_TEST(dead_body, a_standing_skeleton_is_laid_out_again_a_few_times) {
  KCD2S_CHECK(lay_out_once_more(1.2f, 1));
  KCD2S_CHECK(!lay_out_once_more(0.1f, 1));
  KCD2S_CHECK(!lay_out_once_more(-1.0f, 1));
  KCD2S_CHECK(!lay_out_once_more(1.2f, kMaxLayOutAttempts));
}

std::string pose_of(std::initializer_list<std::pair<int, float>> parts) {
  namespace rp = kcds::runtime::ragdoll_pose;
  std::string pose = rp::begin(rp::Form::ById);
  for (const auto& [id, x] : parts) {
    const float transform[7] = {x, 0, 0, 0, 0, 0, 1};
    rp::append(pose, rp::Form::ById, id, transform);
  }
  return pose;
}

KCD2S_TEST(dead_body, parts_are_compared_by_id) {
  const std::string laid = pose_of({{1, 0.0f}, {2, 1.0f}});
  KCD2S_CHECK(std::fabs(largest_part_move(laid, pose_of({{2, 1.5f}, {1, 0.1f}})) - 0.5f) < 1e-5f);
  KCD2S_CHECK(largest_part_move(laid, laid) == 0.0f);
  KCD2S_CHECK(largest_part_move(laid, pose_of({{7, 0.0f}})) < 0.0f);
}

}  // namespace
