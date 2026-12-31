// The layers that reshape the models on a body (Player.setModelShape), as the shapes its skins
// need for them.
//
// Each part of a layer is a shape of the skins the layer is for. Two layers with the same file and
// models are one: their amounts add up.
//
// Plain data, no game calls: any thread.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "shape_file.hpp"

namespace kcds::runtime::appearance::shape {

struct Layer {
  // The path of its file.
  std::string path;
  std::shared_ptr<const ShapeFile> file;
  // The file names of the skins it is for; empty for every skin.
  std::vector<std::string> models;
  // It was taken away: its parts still go back, but it places no vertices any more.
  bool leaves = false;
};

// The name of a skin's file as the game's own piece has it: in lower case, without the prefix of a
// piece fitted to the other gender (refit/women_pieces.hpp).
std::string model_name(const std::string& path);

// Whether the layer reshapes the skin at `path`.
bool is_for(const Layer& layer, const std::string& path);

// The same for layers whose shapes are the same.
std::string layer_id(const Layer& layer);

// The name of the shape of a part. The game's own shapes all have names that start with '#'.
std::string shape_name(const Layer& layer, const std::string& part);

// Whether a shape of a skin is one of these.
bool is_shape_name(const std::string& name);

// The layers that reshape the skin at `path`, the last of those that are one. Empty when none does.
std::vector<Layer> layers_for(const std::vector<Layer>& layers, const std::string& path);

// The last layer that places the vertices of the skin at `path` (ShapeFile::fitted), and where;
// null when none does.
const Layer* fitting_layer(const std::vector<Layer>& layers, const std::string& path);
const std::vector<float>* fitted_places(const std::vector<Layer>& layers, const std::string& path);

// One text for all the layers do to the skin at `path`: skins with the same are alike.
std::string layers_id(const std::vector<Layer>& layers, const std::string& path);

// Whether a skin made for the layers `made` can show the layers `now` as well: it has the shapes of
// all of them, and its vertices are where they place them.
bool has_shapes(const std::vector<Layer>& made, const std::vector<Layer>& now,
                const std::string& path);

}  // namespace kcds::runtime::appearance::shape
