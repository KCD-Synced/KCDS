// Paths on the game's navmesh for scripts: whether a place can be walked to from another, and the
// way as points (WHGame, wh::xgenaimodule's Detour).
//
// The game plans its NPCs' paths with jobs that run a Detour query over several frames: a query
// object (184 bytes; its pool holds 15, built by its constructor) is set up on the navmesh with a
// node pool (init), the start and the goal are put on their nearest polygons, then the sliced A*
// runs (initSlicedFindPath, updateSlicedFindPath until it is no longer in progress,
// finalizeSlicedFindPath: the polygons from the start, and the point it ended on) and the
// polygons become points (findStraightPath). A path to a goal it cannot reach ends on the polygon
// nearest to it. Warhorse's search asks the agent it plans for (the query's + 128, an entity id)
// whether each step is at the goal and fails without one: KCDS's searches name an id of their own,
// which the game's agent lookup answers with KCDS's goal check (a hook). KCDS keeps a query
// object of its own (the game's pool is shared with its AI) and runs the steps over engine
// frames, on the first of the navmeshes the game's AI asks of that has both ends
// (navmesh_holes.hpp).
//
// Engine thread.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace kcd2s::sdk {
class Value;
}

namespace kcds::runtime::world::navmesh_paths {

using Logger = void (*)(const char* format, ...);

// Finds the game's query functions; false when any is missing (paths are then unknown).
bool install(Logger log);

// On both Steam and Epic, findStraightPath can write 2048 corners and their references even
// when given a smaller limit. The polygon search has its own fixed output capacity.
inline constexpr std::size_t kEngineMaxPoints = 2048;
inline constexpr std::size_t kEngineMaxPolygons = 2048;

struct Path {
  enum class Status { Found, NoNavmesh, StartOff, GoalOff, Failed };
  Status status = Status::Failed;
  // Whether the returned corners reach the goal on the navmesh.
  bool reaches = false;
  // False when nodes ran out or the polygon or corner buffer may have cut the path short.
  bool complete = true;
  // Search iterations and Detour detail flags from the search and straight path, for the log.
  int iterations = 0;
  std::uint32_t detail = 0;
  // Time spent working on the query, excluding waits between frames.
  double search_ms = 0;
  // The requested destination after snapping an NPC walk to walkable ground. A partial
  // path can end short of this, and a walk planned by the game still needs this goal.
  float destination[3] = {};
  // Up to kEngineMaxPoints corners, each stored as x, y, z.
  std::vector<float> points;
};

// How far a start or goal may be from the navmesh in metres, twice that up and down.
constexpr float kNearReach = 3.0f;

// Synchronous, engine thread only. Frame work uses the scheduler below.
Path find(const float from[3], const float to[3]);

// How far a walk's goal can move to reach walkable ground, in metres along each axis.
inline constexpr float kNpcGoalSnapHalf[3] = {2.0f, 2.0f, 2.5f};

struct NpcOrder {
  std::uint32_t npc_id;
  std::uint32_t epoch;
  std::uint32_t order_sequence;

  bool operator==(const NpcOrder&) const = default;
};

// Engine thread only. A route stays here until the simulator checks its current order and
// takes it. A replacement or cancellation also discards a finished route awaiting collection.
bool request_route(NpcOrder order, const float from[3], const float to[3]);
std::optional<Path> take_route(NpcOrder order);
void cancel_route(std::uint32_t npc_id);

// A client script's question (Client/resources/terrain.cjs), a syncRequest: any thread; it is
// answered on the engine thread (frame) and the reply sent with pump.
//   { op: 'localNavmeshPath', from: {x,y,z}, to: {x,y,z} } -> { status, reaches, points }
//     (points: [[x, y, z]])
//   { op: 'localNavmeshNearest', at: {x,y,z}, reach } -> [x, y, z] or null
bool handle_runtime_message(const kcd2s::sdk::Value& message);
void frame(bool in_world);
void pump(const std::function<bool(const kcd2s::sdk::Value&)>& send);

// The world went: the query is set up again on the next world's navmesh.
void reset();

}  // namespace kcds::runtime::world::navmesh_paths
