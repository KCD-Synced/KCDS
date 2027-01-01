#include "shaped_skin.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "../cut/skin_rewrite.hpp"
#include "over_body.hpp"
#include "step_room.hpp"
#include "weapon_fit.hpp"

namespace kcds::runtime::appearance::shape {
namespace {

// Moves shorter than this are not seen, metres.
constexpr float kSmallest = 0.0003f;
// The clothes of the game's people; what else a body wears is the body itself.
constexpr const char* kClothing = "/clothing/";
constexpr const char* kBody = "/body/";

}  // namespace

bool is_clothing(const std::string& path) {
  return path.find(kClothing) != std::string::npos;
}

bool is_body(const std::string& path) {
  return !is_clothing(path) && path.find(kBody) != std::string::npos;
}

namespace {

Wear wear_of(const ShapeFile& file, const std::string& path) {
  if (!is_clothing(path)) {
    return Wear::Body;
  }
  const std::string name = model_name(path);
  const bool trousers = file.trousers.count(name.substr(0, name.rfind('.'))) != 0;
  return trousers ? Wear::Trousers : Wear::Hanging;
}

// What the parts of the layers a skin is in do with it, in their order.
std::vector<PartMoves> parts_of(const refit::SkinFile& skin, const cut::SkinSurface& surface,
                                const std::vector<Layer>& layers, const std::string& path) {
  std::vector<PartMoves> all;
  for (const Layer& layer : layers_for(layers, path)) {
    std::vector<std::vector<Vector3>> parts =
        moves_of(*layer.file, skin, wear_of(*layer.file, path), layer.models.empty());
    const std::vector<float> gives = apart_from_folds(*layer.file, skin);
    const std::shared_ptr<const HungThings> hung = things_hung(*layer.file, skin, surface);
    for (std::size_t part = 0; part < parts.size(); ++part) {
      all.push_back({shape_name(layer, layer.file->parts[part].name), std::move(parts[part]), gives,
                     hung, layer.models.empty()});
    }
  }
  return all;
}

void keep_over(const std::vector<BodySkin>& bodies, const std::vector<Layer>& layers,
               const cut::SkinSurface& cloth, std::vector<PartMoves>& parts) {
  for (const BodySkin& body : bodies) {
    std::vector<std::uint8_t> placed;
    if (body.fit) {
      placed = cut::placed_skin(*body.bytes, body.fit->fitted.at(model_name(body.path)));
    }
    const std::vector<std::uint8_t>& bytes = placed.empty() ? *body.bytes : placed;
    refit::SkinFile skin;
    cut::SkinSurface surface;
    if (refit::read_skin(bytes, skin) && cut::read_surface(bytes, surface)) {
      keep_over_body(surface, parts_of(skin, surface, layers, body.path), cloth, parts);
    }
  }
}

// Something worn on a garment goes with it, also where that is moved out over the body.
// False when the carrier cannot be decoded or lacks normals, so keep_over() can still run.
bool go_with(const ClothUnder& cloth, const std::vector<BodySkin>& bodies,
             const std::vector<Layer>& layers, const cut::SkinSurface& thing,
             std::vector<PartMoves>& parts) {
  if (!cloth.bytes || cloth.bytes->empty()) {
    return false;
  }
  refit::SkinFile skin;
  cut::SkinSurface surface;
  if (!refit::read_skin(*cloth.bytes, skin) || !cut::read_surface(*cloth.bytes, surface) ||
      surface.positions.size() < 3 || surface.normals.size() != surface.positions.size()) {
    return false;
  }
  const std::vector<PartMoves> before = parts_of(skin, surface, layers, cloth.path);
  std::vector<PartMoves> after = before;
  keep_over(bodies, layers, surface, after);
  go_with_cloth(surface, before, after, cloth.holds, thing.positions, parts);
  return true;
}

}  // namespace

ShapedSkin shaped_skin(const std::vector<std::uint8_t>& original, const std::vector<Layer>& layers,
                       const std::string& path, const cut::WornOver& over,
                       const std::vector<BodySkin>& bodies, const ClothUnder& cloth) {
  const std::vector<float>* places = fitted_places(layers, path);
  const std::vector<std::uint8_t> fitted =
      places ? cut::placed_skin(original, *places) : std::vector<std::uint8_t>();
  const std::vector<std::uint8_t>& placed = fitted.empty() ? original : fitted;
  const std::vector<std::uint8_t> bared =
      over.cuts.empty() ? std::vector<std::uint8_t>() : cut::bared_skin(placed, over);
  const std::vector<std::uint8_t>& bytes = bared.empty() ? placed : bared;
  refit::SkinFile skin;
  cut::SkinSurface surface;
  std::vector<cut::ReadShape> own;
  if (!refit::read_skin(bytes, skin) || !cut::read_surface(bytes, surface) ||
      !cut::read_shapes(bytes, own)) {
    return {};
  }
  if (std::any_of(own.begin(), own.end(),
                  [](const cut::ReadShape& shape) { return is_shape_name(shape.name); })) {
    return {};
  }
  ShapedSkin shaped;
  shaped.fitted = !fitted.empty();
  shaped.misfit = places && fitted.empty();
  shaped.bared = !bared.empty();
  std::vector<cut::Shape> shapes;
  std::vector<PartMoves> parts = parts_of(skin, surface, layers, path);
  const bool followed = cloth.bytes && go_with(cloth, bodies, layers, surface, parts);
  if (!followed && is_clothing(path)) {
    keep_over(bodies, layers, surface, parts);
    make_room_for_steps(skin, parts);
  }
  for (PartMoves& part : parts) {
    if (part.hung) {
      keep_whole(*part.hung, part.moves);
    }
  }
  leave_weapons_to_joints(skin, parts);
  for (const PartMoves& part : parts) {
    cut::Shape shape;
    for (std::size_t vertex = 0; vertex < part.moves.size(); ++vertex) {
      const Vector3& move = part.moves[vertex];
      if (std::hypot(move[0], move[1], move[2]) >= kSmallest) {
        shape.vertices.push_back(std::uint32_t(vertex));
        shape.moves.push_back(move);
      }
    }
    // A shape without vertices would only cost the engine a look at it.
    if (!shape.vertices.empty()) {
      shapes.push_back(std::move(shape));
      shaped.shapes.push_back(part.shape);
    }
  }
  if (shapes.empty() && !shaped.fitted && !shaped.bared) {
    return shaped;
  }
  std::vector<cut::NamedShape> named;
  for (std::size_t index = 0; index < shapes.size(); ++index) {
    named.push_back({shaped.shapes[index], &shapes[index]});
  }
  shaped.bytes = cut::rewrite_skin(bytes, cut::uncut_mesh(surface), named);
  if (shaped.bytes.empty()) {
    shaped.shapes.clear();
    shaped.fitted = false;
    shaped.bared = false;
  }
  return shaped;
}

}  // namespace kcds::runtime::appearance::shape
