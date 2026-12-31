#include "shape_layers.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <set>

namespace kcds::runtime::appearance::shape {
namespace {

constexpr const char* kShapePrefix = "#kcds_shape_";
constexpr const char* kFittedPrefixes[] = {"kcds_female_", "kcds_male_"};

// Whether all a file tells is how joints swing, which no skin needs shapes for.
bool only_swings(const ShapeFile& file) {
  return file.fitted.empty() && !file.parts.empty() &&
         std::none_of(file.parts.begin(), file.parts.end(),
                      [](const FilePart& part) { return part.reshapes; });
}

}  // namespace

std::string model_name(const std::string& path) {
  std::string name = path.substr(path.find_last_of("/\\") + 1);
  std::transform(name.begin(), name.end(), name.begin(),
                 [](unsigned char letter) { return char(std::tolower(letter)); });
  for (const std::string prefix : kFittedPrefixes) {
    if (name.starts_with(prefix)) {
      return name.substr(prefix.size());
    }
  }
  return name;
}

bool is_for(const Layer& layer, const std::string& path) {
  return layer.models.empty() || std::find(layer.models.begin(), layer.models.end(),
                                           model_name(path)) != layer.models.end();
}

std::string layer_id(const Layer& layer) {
  std::string id = layer.path;
  for (const std::string& model : std::set<std::string>(layer.models.begin(), layer.models.end())) {
    id += "," + model;
  }
  return id;
}

std::string shape_name(const Layer& layer, const std::string& part) {
  // The engine finds a shape by its name, which has to be short: the layer goes in as its hash
  // (FNV-1a, 64 bits).
  std::uint64_t hash = 14695981039346656037ull;
  for (const char letter : layer_id(layer)) {
    hash = (hash ^ std::uint8_t(letter)) * 1099511628211ull;
  }
  char text[17];
  std::snprintf(text, sizeof(text), "%016llx", static_cast<unsigned long long>(hash));
  return std::string(kShapePrefix) + text + "_" + part;
}

bool is_shape_name(const std::string& name) {
  return name.starts_with(kShapePrefix);
}

std::vector<Layer> layers_for(const std::vector<Layer>& layers, const std::string& path) {
  std::vector<Layer> found;
  std::set<std::string> known;
  for (auto layer = layers.rbegin(); layer != layers.rend(); ++layer) {
    if (layer->file && !only_swings(*layer->file) && is_for(*layer, path) &&
        known.insert(layer_id(*layer)).second) {
      found.push_back(*layer);
    }
  }
  std::reverse(found.begin(), found.end());
  return found;
}

const Layer* fitting_layer(const std::vector<Layer>& layers, const std::string& path) {
  const auto last = std::find_if(layers.rbegin(), layers.rend(), [&](const Layer& layer) {
    return layer.file && !layer.leaves && is_for(layer, path) &&
           layer.file->fitted.count(model_name(path)) != 0;
  });
  return last == layers.rend() ? nullptr : &*last;
}

const std::vector<float>* fitted_places(const std::vector<Layer>& layers, const std::string& path) {
  const Layer* layer = fitting_layer(layers, path);
  return layer ? &layer->file->fitted.at(model_name(path)) : nullptr;
}

std::string layers_id(const std::vector<Layer>& layers, const std::string& path) {
  std::set<std::string> ids;
  for (const Layer& layer : layers) {
    ids.insert(layer_id(layer));
  }
  const Layer* fits = fitting_layer(layers, path);
  std::string all = fits ? fits->path : std::string();
  for (const std::string& id : ids) {
    all += ";" + id;
  }
  return all;
}

bool has_shapes(const std::vector<Layer>& made, const std::vector<Layer>& now,
                const std::string& path) {
  if (fitted_places(made, path) != fitted_places(now, path)) {
    return false;
  }
  const std::vector<Layer> had = layers_for(made, path);
  const std::vector<Layer> wanted = layers_for(now, path);
  return std::all_of(wanted.begin(), wanted.end(), [&](const Layer& layer) {
    return std::any_of(had.begin(), had.end(),
                       [&](const Layer& one) { return layer_id(one) == layer_id(layer); });
  });
}

}  // namespace kcds::runtime::appearance::shape
