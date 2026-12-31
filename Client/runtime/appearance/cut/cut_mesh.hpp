// Cutting a skinned mesh along a line drawn on it, as scissors cut cloth.
//
// The line lies on a plane laid against the mesh (an origin, the plane's two axes and its
// normal), in metres. Every layer of cloth no deeper than `depth` from the plane is cut: the
// line's points become vertices, every edge the line crosses is split where it crosses, and the
// triangles on the two sides then stop sharing vertices along the line. Nothing moves: right
// after the cut the mesh looks exactly as before (cut_opening.hpp opens it).
//
// A vertex of the cut mesh is a mix of at most three vertices of one original triangle, so
// anything a vertex carries (skinning weights, texture coordinates, colours) can be carried over.
// The original vertices keep their numbers.
//
// Plain math, no game calls: any thread.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "../vectors.hpp"

namespace kcds::runtime::appearance::cut {

using Point2 = std::array<float, 2>;

// What an open line from edge to edge takes off, seen in the direction it is drawn.
enum class Falls { Right, Left, Smaller };

struct CutLine {
  Vector3 origin{};
  // Unit vectors at right angles: the plane's two axes and its normal, out of the cloth.
  Vector3 right{1, 0, 0};
  Vector3 up{0, 0, 1};
  Vector3 normal{0, -1, 0};
  // Metres along `right` and `up`. A closed line returns from the last point to the first.
  std::vector<Point2> points;
  bool closed = false;
  Falls falls = Falls::Right;
  // How far from the plane, on either side of it, cloth is still cut.
  float depth = 0.06f;
};

// Where a vertex of the cut mesh comes from: original vertices and their shares, which add up to
// one. An unused place has the share 0.
struct Source {
  std::array<std::uint32_t, 3> vertices{};
  std::array<float, 3> shares{1.0f, 0.0f, 0.0f};
};

struct CutMesh {
  // One per vertex, the original vertices first.
  std::vector<Source> sources;
  std::vector<float> positions;
  // Three per triangle; the triangles keep the order of the ones they came from.
  std::vector<std::uint32_t> indices;
  // The original triangle of each triangle.
  std::vector<std::uint32_t> triangle_sources;
  // Whether each triangle belongs to a piece the line cut off: the one inside a closed line, or the
  // one CutLine::falls says.
  std::vector<std::uint8_t> cut_off;
  // For each vertex on the cut its side of the line (+1 left of the direction drawn, -1 right);
  // 0 away from the cut and where the two sides still hold together.
  std::vector<std::int8_t> sides;
  // Whether the cloth is cut through to an edge at the line's first and last point.
  bool open_start = false;
  bool open_end = false;
};

// The length of the line in metres, with the way back to the first point when it is closed.
float line_length(const CutLine& line);

// Where on the line the point nearest to `point` lies (metres from its start), how far away it is
// and on which side: left of the direction drawn is positive.
struct Nearest {
  float along = 0.0f;
  float distance = 0.0f;
  float side = 0.0f;
  Point2 direction{1, 0};
};
Nearest nearest_on(const CutLine& line, const Point2& point);

// `point` on the line's plane.
Point2 project(const CutLine& line, const float* point);

// Cuts the mesh (x y z of each vertex, three vertex numbers per triangle). False when the line is
// not a usable one, an index is out of range or the line touches no cloth.
bool cut_mesh(const std::vector<float>& positions, const std::vector<std::uint32_t>& indices,
              const CutLine& line, CutMesh& result);

}  // namespace kcds::runtime::appearance::cut
