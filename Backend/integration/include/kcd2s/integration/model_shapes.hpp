// The NetworkPlayer field "modelShapes": how the models on a player's body are reshaped
// (Player.setModelShape). The server writes it, every client shows it on that player's body.
//
// The field: "" for none, else <longest> and its layers with ';' between them: <longest> how much
// longer or shorter all layers together may make a bone (Player.setShapeLimits), in thousandths of
// its length. A layer is
// <name>|<duration>|<file>|<models> and |<part>=<amount> for each part that shows: <duration> the
// milliseconds a change to it takes, <file> the streamed file its parts are described in
// (Client/runtime/appearance/shape/shape_file.hpp), <models> the models it is for with ',' between
// them or empty for all, <amount> thousandths of the whole part.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "kcd2s/integration/field_text.hpp"

namespace kcd2s::integration {

inline constexpr std::size_t kMaxModelShapesField = 2000;
inline constexpr std::size_t kMaxShapeLayers = 8;
inline constexpr std::size_t kMaxShapeModels = 16;
inline constexpr std::size_t kMaxShapeParts = 8;
inline constexpr std::size_t kMaxShapeName = 24;
inline constexpr std::size_t kMaxShapeModel = 96;
inline constexpr std::size_t kMaxShapeFile = 160;
inline constexpr std::int64_t kMaxShapeDurationMs = 60000;
// The most a server can let a bone grow or shrink, as a share of its length.
inline constexpr float kMostLength = 0.5f;

struct ShapePart {
  std::string name;
  // 0 to 1.
  float amount = 0.0f;
};

struct ShapeLayer {
  std::string name;
  // Seconds.
  float duration = 0.0f;
  std::string file;
  // The file names of the models' skins; empty for everything on the body.
  std::vector<std::string> models;
  std::vector<ShapePart> parts;
};

struct ModelShapes {
  // How much longer or shorter the layers together may make a bone, as a share of its length.
  float longest = 0.0f;
  std::vector<ShapeLayer> layers;
};

// The name of a layer or a part: lower case letters, digits and '_'.
inline bool is_shape_name(std::string_view name) {
  return !name.empty() && name.size() <= kMaxShapeName &&
         std::all_of(name.begin(), name.end(), [](char c) {
           return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
         });
}

inline bool is_shape_path(std::string_view path) {
  return std::all_of(path.begin(), path.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.' ||
           c == '/';
  });
}

inline bool is_shape_model(std::string_view name) {
  return name.size() > 5 && name.size() <= kMaxShapeModel && name.ends_with(".skin") &&
         name.find('/') == std::string_view::npos && is_shape_path(name);
}

// The path of a streamed file, objects/kcds/<resource>/<name>.json in lower case. No folder or
// name in it begins with a dot, so a file has one path only.
inline bool is_shape_file(std::string_view path) {
  if (path.size() > kMaxShapeFile || !path.starts_with("objects/kcds/") ||
      !path.ends_with(".json") || !is_shape_path(path)) {
    return false;
  }
  const std::vector<std::string_view> names = field_text::split(path, '/');
  return names.size() >= 4 && std::none_of(names.begin(), names.end(), [](std::string_view name) {
           return name.empty() || name.front() == '.';
         });
}

inline bool parse_shape_layer(std::string_view text, ShapeLayer& layer) {
  const std::vector<std::string_view> pieces = field_text::split(text, '|');
  std::int64_t duration = 0;
  if (pieces.size() < 4 || pieces.size() > 4 + kMaxShapeParts || !is_shape_name(pieces[0]) ||
      !field_text::read_number(pieces[1], 0, kMaxShapeDurationMs, duration) ||
      !is_shape_file(pieces[2])) {
    return false;
  }
  layer.name = pieces[0];
  layer.duration = float(duration) / 1000.0f;
  layer.file = pieces[2];
  if (!pieces[3].empty()) {
    for (const std::string_view model : field_text::split(pieces[3], ',')) {
      if (!is_shape_model(model) || layer.models.size() == kMaxShapeModels) {
        return false;
      }
      layer.models.emplace_back(model);
    }
  }
  for (std::size_t index = 4; index < pieces.size(); ++index) {
    const std::size_t equals = pieces[index].find('=');
    if (equals == std::string_view::npos) {
      return false;
    }
    const std::string_view name = pieces[index].substr(0, equals);
    const bool twice = std::any_of(layer.parts.begin(), layer.parts.end(),
                                   [&](const ShapePart& part) { return part.name == name; });
    std::int64_t amount = 0;
    if (twice || !is_shape_name(name) ||
        !field_text::read_number(pieces[index].substr(equals + 1), 0, 1000, amount)) {
      return false;
    }
    layer.parts.push_back({std::string(name), float(amount) / 1000.0f});
  }
  return true;
}

// False for a field no server writes.
inline bool parse_model_shapes_field(std::string_view field, ModelShapes& shapes) {
  shapes = {};
  if (field.empty()) {
    return true;
  }
  if (field.size() > kMaxModelShapesField) {
    return false;
  }
  const std::vector<std::string_view> pieces = field_text::split(field, ';');
  std::int64_t longest = 0;
  if (pieces.size() < 2 ||
      !field_text::read_number(pieces.front(), 0, std::int64_t(kMostLength * 1000.0f), longest)) {
    return false;
  }
  shapes.longest = float(longest) / 1000.0f;
  std::vector<ShapeLayer>& layers = shapes.layers;
  for (std::size_t index = 1; index < pieces.size(); ++index) {
    ShapeLayer layer;
    if (layers.size() == kMaxShapeLayers || !parse_shape_layer(pieces[index], layer) ||
        std::any_of(layers.begin(), layers.end(),
                    [&](const ShapeLayer& other) { return other.name == layer.name; })) {
      return false;
    }
    layers.push_back(std::move(layer));
  }
  return true;
}

}  // namespace kcd2s::integration
