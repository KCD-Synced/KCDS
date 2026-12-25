#include "ragdoll_pose.hpp"

#include <array>
#include <cstring>
#include <string>

#include "kcd2s/testkit.hpp"

namespace {

using namespace kcds::runtime::ragdoll_pose;

// A part's transform whose first float tells it apart.
std::array<float, 7> transform(float marker) {
  return {marker, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
}

float first_float(const char* transform) {
  float value = 0;
  std::memcpy(&value, transform, sizeof(value));
  return value;
}

}  // namespace

KCD2S_TEST(ragdoll_pose, by_order_pose_reads_its_parts_by_index) {
  std::string pose = begin(Form::ByOrder);
  const auto a = transform(1.5f);
  const auto b = transform(2.5f);
  append(pose, Form::ByOrder, 40, a.data());
  append(pose, Form::ByOrder, 41, b.data());
  KCD2S_CHECK(pose.size() == kTagSize + 2 * kTransformSize);
  KCD2S_CHECK(form_of(pose) == Form::ByOrder);
  KCD2S_CHECK(part_count(pose) == 2);
  Part part;
  KCD2S_CHECK(part_at(pose, 1, part));
  KCD2S_CHECK(!part.by_id);
  KCD2S_CHECK(part.key == 1);
  KCD2S_CHECK(first_float(part.transform) == 2.5f);
  KCD2S_CHECK(!part_at(pose, 2, part));
}

KCD2S_TEST(ragdoll_pose, by_id_pose_carries_each_parts_id) {
  std::string pose = begin(Form::ById);
  const auto a = transform(1.5f);
  const auto b = transform(2.5f);
  append(pose, Form::ById, 7, a.data());
  append(pose, Form::ById, 23, b.data());
  KCD2S_CHECK(pose.size() == kTagSize + 2 * (kPartIdSize + kTransformSize));
  KCD2S_CHECK(form_of(pose) == Form::ById);
  KCD2S_CHECK(part_count(pose) == 2);
  Part part;
  KCD2S_CHECK(part_at(pose, 0, part));
  KCD2S_CHECK(part.by_id);
  KCD2S_CHECK(part.key == 7);
  KCD2S_CHECK(first_float(part.transform) == 1.5f);
  KCD2S_CHECK(part_at(pose, 1, part));
  KCD2S_CHECK(part.key == 23);
  KCD2S_CHECK(first_float(part.transform) == 2.5f);
}

KCD2S_TEST(ragdoll_pose, broken_or_unknown_poses_are_refused) {
  KCD2S_CHECK(form_of("") == Form::Invalid);
  // A tag alone holds no part.
  KCD2S_CHECK(form_of("KSR1") == Form::Invalid);
  KCD2S_CHECK(form_of("KSR2") == Form::Invalid);
  KCD2S_CHECK(form_of("KSR9" + std::string(kTransformSize, '\0')) == Form::Invalid);
  // A by-order part read as by-id is short of its id, and the other way round.
  KCD2S_CHECK(form_of("KSR2" + std::string(kTransformSize, '\0')) == Form::Invalid);
  KCD2S_CHECK(form_of("KSR1" + std::string(kPartIdSize + kTransformSize, '\0')) == Form::Invalid);
  KCD2S_CHECK(part_count("KSR1" + std::string(kTransformSize + 1, '\0')) == 0);
  Part part;
  KCD2S_CHECK(!part_at("KSR2", 0, part));
}
