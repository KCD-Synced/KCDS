#include "wall_materials.hpp"

#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../native_ui/native_ui.hpp"

namespace kcds::runtime::props::walls {
namespace {

constexpr const char* kDefaultSurface = "mat_default";
// The game's own material that draws nothing: the walls' look when a file of ours is not there.
constexpr const char* kNodrawMaterial = "objects/editor/nodraw";

// Surface type -> the material mounted for it ("" when mounting failed).
std::unordered_map<std::string, std::string> mounted;

std::string material_file(const std::string& surface) {
  return "<Material MtlFlags=\"525312\" Shader=\"Nodraw\" SurfaceType=\"" + surface +
         "\" Diffuse=\"1,1,1\" Specular=\"0,0,0\" Opacity=\"1\" Shininess=\"10\" GenMask=\"0\" "
         "StringGenMask=\"\" vertModifType=\"0\" LayerAct=\"1\">\n"
         "  <Textures />\n"
         "</Material>\n";
}

}  // namespace

std::string material_of(const std::string& surface) {
  const std::string type = valid_surface(surface) ? surface : kDefaultSurface;
  const auto found = mounted.find(type);
  if (found != mounted.end()) {
    return found->second.empty() ? kNodrawMaterial : found->second;
  }
  const std::string text = material_file(type);
  std::vector<std::pair<std::string, std::vector<std::uint8_t>>> entries;
  entries.emplace_back("kcds_walls/" + type + ".mtl",
                       std::vector<std::uint8_t>(text.begin(), text.end()));
  const bool done = native_ui::mount_files("_kcds/walls/" + type, "objects/", entries);
  const std::string material = done ? "objects/kcds_walls/" + type : std::string();
  mounted[type] = material;
  return material.empty() ? kNodrawMaterial : material;
}

}  // namespace kcds::runtime::props::walls
