// A skin of the game with shapes that reshape it, one for each part of the layers it is in
// (shape_layers.hpp). Until a shape has a weight the skin looks as it did, or as a layer fits it.
//
// Plain data, no game calls: any thread.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../cut/uncovered.hpp"
#include "shape_layers.hpp"

namespace kcds::runtime::appearance::shape {

struct ShapedSkin {
  // Empty when nothing of the skin moves or is bared, it has such shapes already or it is not a
  // skin this can write.
  std::vector<std::uint8_t> bytes;
  // The names of the shapes it got; a part that moves nothing of it has none.
  std::vector<std::string> shapes;
  // Its vertices lie where a layer places them.
  bool fitted = false;
  // A layer places another number of vertices than it has, so none is placed.
  bool misfit = false;
  // Cuts in what is worn over it bare some of its vertices.
  bool bared = false;
};

// A skin of the body itself, which the clothes over it have to cover also as it grows.
struct BodySkin {
  std::string path;
  std::shared_ptr<const std::vector<std::uint8_t>> bytes;
  // The file that places its vertices, if one does.
  std::shared_ptr<const ShapeFile> fit;
};

// Whether the skin at a game path is worn, and not the body itself or its hair.
bool is_clothing(const std::string& path);

// Whether it is the body itself.
bool is_body(const std::string& path);

// `path`: where the game has the skin, which tells the layers it is in, and a piece that is worn
// from the body. `over`: what is worn over it. `bodies`: for clothes, the body they are worn on.
ShapedSkin shaped_skin(const std::vector<std::uint8_t>& bytes, const std::vector<Layer>& layers,
                       const std::string& path, const cut::WornOver& over = {},
                       const std::vector<BodySkin>& bodies = {});

}  // namespace kcds::runtime::appearance::shape
