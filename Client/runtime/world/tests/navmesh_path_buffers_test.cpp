#include "../navmesh_path_buffers.hpp"

#include <cstdint>
#include <vector>

#include "kcd2s/testkit.hpp"

namespace {

using namespace kcds::runtime::world::navmesh_paths;

constexpr std::uint32_t kCanary = 0xA55A1234u;
constexpr std::uint32_t kSuccess = 0x40000000u;
constexpr std::uint32_t kGoalPolygon = 42;

static_assert(PathBuffers{}.points.size() == 2048 * 3);
static_assert(PathBuffers{}.refs.size() == 2048);
static_assert(PathBuffers{}.polygons.size() == 2048);

struct GuardedBuffers {
  std::uint32_t before = kCanary;
  PathBuffers buffers{};
  std::uint32_t after = kCanary;
};

// Model the native writer's fixed limit independently of the caller's buffer sizes.
void write_corners(float* points, std::uint32_t* refs, int count, int /*most*/) {
  for (int i = 0; i < count && i < 2048; ++i) {
    points[3 * i] = float(i);
    points[3 * i + 1] = -float(i);
    points[3 * i + 2] = 7.0f;
    refs[i] = std::uint32_t(i + 1);
  }
}

}  // namespace

KCD2S_TEST(navmesh_path_buffers, native_writes_fit_even_when_the_requested_limit_is_ignored) {
  GuardedBuffers guarded;
  auto& buffers = guarded.buffers;
  buffers.polygons[0] = kGoalPolygon;
  const auto corridor = read_corridor(buffers, 1, kGoalPolygon, kSuccess).value();
  for (int count : {255, 256, 257, 802, 2047, 2048}) {
    write_corners(buffers.points.data(), buffers.refs.data(), count, 256);
    KCD2S_CHECK_EQ(guarded.before, kCanary);
    KCD2S_CHECK_EQ(guarded.after, kCanary);
    KCD2S_CHECK_EQ(buffers.polygons[0], kGoalPolygon);
    const float goal[] = {float(count - 1), -float(count - 1), 7.0f};
    Path path;
    KCD2S_CHECK(copy_points(buffers, count, corridor, kSuccess, goal, path));
    KCD2S_CHECK(path.status == Path::Status::Found);
    KCD2S_CHECK(path.reaches);
    KCD2S_CHECK(path.complete == (count < 2048));
    KCD2S_CHECK_EQ(path.points.size(), std::size_t(count) * 3);
    for (std::size_t i = 0; i < std::size_t(count); ++i) {
      KCD2S_CHECK_EQ(path.points.at(3 * i), float(i));
      KCD2S_CHECK_EQ(path.points.at(3 * i + 1), -float(i));
      KCD2S_CHECK_EQ(path.points.at(3 * i + 2), 7.0f);
      KCD2S_CHECK_EQ(buffers.refs[i], std::uint32_t(i + 1));
    }
  }
}

KCD2S_TEST(navmesh_path_buffers, invalid_counts_are_rejected_before_reading_or_copying) {
  PathBuffers buffers{};
  buffers.polygons[0] = kGoalPolygon;
  const auto corridor = read_corridor(buffers, 1, kGoalPolygon, kSuccess).value();
  const float goal[] = {1, 2, 3};
  for (int count : {0, -1, 2049}) {
    KCD2S_CHECK(!read_corridor(buffers, count, kGoalPolygon, kSuccess));
    Path path;
    KCD2S_CHECK(!copy_points(buffers, count, corridor, kSuccess, goal, path));
    KCD2S_CHECK(path.status == Path::Status::Failed);
    KCD2S_CHECK(path.points.empty());
    KCD2S_CHECK(!path.reaches);
  }
}

KCD2S_TEST(navmesh_path_buffers, a_full_or_truncated_path_must_end_at_the_goal_to_reach_it) {
  PathBuffers buffers{};
  buffers.polygons[0] = kGoalPolygon;
  const auto corridor = read_corridor(buffers, 1, kGoalPolygon, kSuccess).value();
  const float goal[] = {1, 2, 3};
  for (int count : {802, 2048}) {
    for (auto status : {kSuccess, kSuccess | kBufferTooSmall}) {
      if (count < 2048 && status == kSuccess) {
        continue;
      }
      float* last = buffers.points.data() + 3 * (count - 1);
      last[0] = 1;
      last[1] = 2;
      last[2] = 3.06f;
      Path path;
      KCD2S_CHECK(copy_points(buffers, count, corridor, status, goal, path));
      KCD2S_CHECK(!path.complete && !path.reaches);
      KCD2S_CHECK_EQ(path.detail, status & kBufferTooSmall);
      last[2] = 3.04f;
      KCD2S_CHECK(copy_points(buffers, count, corridor, status, goal, path));
      KCD2S_CHECK(!path.complete && path.reaches);
    }
  }
}

KCD2S_TEST(navmesh_path_buffers, search_and_straight_path_details_are_combined) {
  PathBuffers buffers{};
  const float goal[] = {10, 0, 0};
  Path path;
  const auto partial = read_corridor(buffers, 1, kGoalPolygon, kSuccess | kPartialResult).value();
  KCD2S_CHECK(copy_points(buffers, 1, partial, kSuccess, goal, path));
  KCD2S_CHECK(path.complete && !path.reaches);
  KCD2S_CHECK_EQ(path.detail, kPartialResult);

  const auto exhausted = read_corridor(buffers, 1, kGoalPolygon, kSuccess | kOutOfNodes).value();
  KCD2S_CHECK(copy_points(buffers, 1, exhausted, kSuccess, goal, path));
  KCD2S_CHECK(!path.complete && !path.reaches);
  KCD2S_CHECK(
      copy_points(buffers, 1, exhausted, kSuccess | kBufferTooSmall | kPartialResult, goal, path));
  KCD2S_CHECK_EQ(path.detail, kOutOfNodes | kBufferTooSmall | kPartialResult);

  buffers.polygons.back() = kGoalPolygon;
  const auto full = read_corridor(buffers, 2048, kGoalPolygon, kSuccess).value();
  KCD2S_CHECK(full.reaches && !full.complete);
  const auto cut = read_corridor(buffers, 1, kGoalPolygon, kSuccess | kBufferTooSmall).value();
  KCD2S_CHECK(!cut.complete);

  buffers.polygons[0] = kGoalPolygon;
  const auto reaches = read_corridor(buffers, 1, kGoalPolygon, kSuccess).value();
  KCD2S_CHECK(copy_points(buffers, 1, reaches, kSuccess | kPartialResult, goal, path));
  KCD2S_CHECK(path.complete && !path.reaches);
  KCD2S_CHECK(copy_points(buffers, 1, reaches, kSuccess | kOutOfNodes, goal, path));
  KCD2S_CHECK(!path.complete && !path.reaches);
}

KCD2S_TEST(navmesh_path_buffers, short_queries_do_not_keep_long_query_points_or_flags) {
  PathBuffers buffers{};
  Path path;
  const float goal[] = {5, 6, 7};
  for (int repeat = 0; repeat < 3; ++repeat) {
    buffers.polygons[801] = kGoalPolygon;
    const auto long_way = read_corridor(buffers, 802, kGoalPolygon, kSuccess).value();
    write_corners(buffers.points.data(), buffers.refs.data(), 802, 256);
    KCD2S_CHECK(copy_points(buffers, 802, long_way, kSuccess | kBufferTooSmall, goal, path));
    KCD2S_CHECK(!path.complete && !path.reaches);
    KCD2S_CHECK_EQ(path.points.size(), 802u * 3);

    buffers.polygons[0] = kGoalPolygon;
    const auto short_way = read_corridor(buffers, 1, kGoalPolygon, kSuccess).value();
    buffers.points[0] = 5;
    buffers.points[1] = 6;
    buffers.points[2] = 7;
    KCD2S_CHECK(copy_points(buffers, 1, short_way, kSuccess, goal, path));
    KCD2S_CHECK(path.complete && path.reaches);
    KCD2S_CHECK_EQ(path.detail, 0u);
    KCD2S_CHECK(path.points == std::vector<float>({5, 6, 7}));
  }
}
