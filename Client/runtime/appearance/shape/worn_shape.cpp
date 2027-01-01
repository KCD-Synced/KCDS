#include "worn_shape.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../animation/bone_lengths.hpp"
#include "../../animation/joint_swings.hpp"
#include "../../core/log.hpp"
#include "../cut/bared_body.hpp"
#include "../cut/worn_skin.hpp"
#include "../background_jobs.hpp"
#include "../game_skins.hpp"
#include "../skin_binding.hpp"
#include "kcd2s/integration/model_shapes.hpp"
#include "shape_files.hpp"
#include "shaped_skin.hpp"
#include "weapon_fit.hpp"

namespace kcds::runtime::appearance::shape {
namespace {

namespace binding = skin_binding;
namespace bone_lengths = animation::bone_lengths;
namespace joint_swings = animation::joint_swings;
namespace integration = kcd2s::integration;
namespace worn = cut::worn;

using Bytes = std::vector<std::uint8_t>;
// How far a shape shows, by its name.
struct Weight {
  float from = 0.0f;
  float now = 0.0f;
  float to = 0.0f;
  // Seconds.
  double duration = 0.0;
  // When it began to change; -1 while the skins are made ready for it.
  double started = -1.0;
  // The share of `now` that shows (hold_lengths).
  float held = 1.0f;
  // It moves something of the skins, and not only how joints swing.
  bool on_skins = true;

  float shown() const {
    return now * held;
  }
};
using Weights = std::map<std::string, Weight>;

// Where a shape is to go, and in how many seconds.
struct Target {
  float to = 0.0f;
  double duration = 0.0;
};
using Targets = std::map<std::string, Target>;

// How often a body is looked at for pieces put on since, and how often also when it seems to wear
// the same: something new can lie at the address of the old.
constexpr double kCheckSeconds = 0.25;
constexpr double kLookSeconds = 2.0;
// Skins with cuts have the shapes already (cut/worn_cut.cpp).
constexpr const char* kShapes = "objects/kcds_shapes/";
constexpr const char* kCuts = "objects/kcds_cuts/";

// A layer that is taken away goes back in this many seconds.
constexpr double kAwaySeconds = 2.0;
// Layers that were taken away and still show, on one body. The oldest beyond them goes at once.
constexpr std::size_t kMostLeaving = 8;
// The most skins kept at a time.
constexpr std::size_t kMostSkins = 2048;
// A skin nobody wore or wanted for this long is freed.
constexpr double kIdleSeconds = 30.0;
// The same while there are as many as may be kept, as after one crowd made way for another.
constexpr double kIdleSecondsWhenFull = 3.0;
// Skins written at the same time.
constexpr std::size_t kMostWorking = 4;

// A skin of the game with our shapes, for everyone who wears it.
struct Shaped {
  // The skin it was made from.
  std::string original;
  std::shared_future<std::shared_ptr<ShapedSkin>> work;
  bool done = false;
  std::string path;
  std::vector<std::string> shapes;
  // It looks another way than the original also while no shape has a weight.
  bool fitted = false;
  // Null when nothing of the skin moves or is bared.
  std::shared_ptr<void> skin;
  // Somebody wore or wanted it since free_idle.
  bool used = true;
};

// Something read from a skin of the game.
template <class T>
struct Kept {
  std::shared_ptr<const T> read;
  // Somebody asked for it since free_idle.
  bool used = true;
};

// A bone a shape makes longer, by a share of its length when the shape shows all the way.
struct LongerBone {
  std::string shape;
  std::string joint;
  float share = 0.0f;
};

// A joint a shape lets swing another way.
struct SwingingJoint {
  std::string shape;
  std::string joint;
  animation::Swing swing;
};

struct Body {
  void* entity = nullptr;
  // The field it came with, whose shape shows at once; what changes from then on is seen changing.
  std::string first;
  // The field that shows, or is on its way; none until the files of the first are read.
  std::optional<std::string> field;
  // The shape it came with is not there yet; what changes meanwhile waits for it.
  bool arrives = true;
  std::vector<integration::ShapeLayer> order;
  // Those before the field that still show, the oldest first, and the layers of the field.
  std::vector<Layer> layers;
  // Another one after each change of the layers.
  unsigned layered = 0;
  // What the cuts in its clothes bare.
  Cuts cuts;
  Weights weights;
  // The parts that change the drawn pose and what shows of them now.
  std::vector<LongerBone> bones;
  std::shared_ptr<const WeaponParts> weapons;
  std::shared_ptr<const bone_lengths::Changes> pose;
  // How much longer or shorter they may get, as a share of their length.
  float longest = 0.0f;
  std::vector<SwingingJoint> swinging;
  double checked_at = -1.0;
  double looked_at = -1.0;
  // worn::swaps() and worn::state_of() when its skins were looked at.
  unsigned swaps = 0;
  std::uint64_t worn = 0;
  bool looked = false;
  bool ready = false;
  // The skins the game did not put on it, by path; tried again after the next change.
  std::set<std::string> refused;
  // A layer places vertices itself or a cut bares some, or did and a skin still wears that.
  bool fits = false;
  bool changing = false;
  bool too_many = false;
};

std::unordered_map<std::uint32_t, Body> bodies;
// By the skin's path and its layers.
std::unordered_map<std::string, Shaped> shaped;
// The same by the path our skin is mounted at.
std::unordered_map<std::string, Shaped*> mounted;
// What the things (things/worn_things.hpp) are worn on, by the paths of their skins.
std::unordered_map<std::string, ClothUnder> cloths_under;
// The clothes worn with cut ones, by path and layers.
std::unordered_map<std::string, Kept<cut::Cloth>> clothes;
// The skins of the bodies themselves, by path; empty for one that could not be read.
std::unordered_map<std::string, Kept<Bytes>> body_files;
// Those of `shaped` that are being written.
std::vector<Shaped*> working;
BackgroundJobs<std::shared_ptr<ShapedSkin>> writing{"shaped skin", kMostWorking};
unsigned mounted_count = 0;
unsigned layered_count = 0;
// When free_idle last did.
double freed_at = 0.0;
// How many times in a row it found no room for more skins. The first time only forgets who wore
// them, so there really is none from the second on.
unsigned full_after = 0;

bool full() {
  return mounted.size() >= kMostSkins;
}

bool is_below(const std::string& path, const char* folder) {
  return path.rfind(folder, 0) == 0;
}

std::string name_of(const std::string& path) {
  return path.substr(path.find_last_of('/') + 1);
}

// Mounts and loads what was written for one skin.
void take_skin(Shaped& one) {
  const std::shared_ptr<ShapedSkin> written = one.work.get();
  one.work = {};
  one.done = true;
  if (!written) {
    return;
  }
  ShapedSkin& skin = *written;
  if (skin.misfit) {
    game_client::log("SHAPE %s: the layer's file fits another model of that name",
                     one.original.c_str());
  }
  if (skin.bytes.empty()) {
    return;
  }
  // The file keeps its name, so a piece is still found by it.
  one.path = game_skins::mount(
      "kcds_shapes/" + std::to_string(++mounted_count) + "/" + name_of(one.original), skin.bytes);
  one.skin = one.path.empty() ? nullptr : binding::hold_skin(one.path);
  game_skins::release(one.path);
  if (!one.skin) {
    game_client::log("SHAPE %s: the game did not load it with shapes", one.original.c_str());
    return;
  }
  one.shapes = std::move(skin.shapes);
  one.fitted = skin.fitted || skin.bared;
  mounted[one.path] = &one;
}

// Takes the next skin that is written, one a frame, also when nobody waits for it any more.
void take_next_skin() {
  writing.free_done();
  if (!game_skins::room()) {
    return;
  }
  const auto ready = std::find_if(working.begin(), working.end(),
                                  [](const Shaped* one) { return is_done(one->work); });
  if (ready != working.end()) {
    take_skin(**ready);
    working.erase(ready);
  }
}

// The skin at `path` with the shapes of the layers it is in and what the cuts bare of it once it is
// made, or null while it is not.
Shaped* shaped_for(const std::string& path, const std::vector<Layer>& layers,
                   const cut::WornOver& over, const std::vector<BodySkin>& under) {
  std::string key = path + "|" + layers_id(layers, path);
  for (const auto& cut : over.cuts) {
    key += "|" + std::to_string(cut->id);
  }
  for (const auto& cloth : over.clothes) {
    key += "|" + cloth->path + ">" + cloth->fit;
  }
  for (const BodySkin& skin : under) {
    key += "|" + skin.path + ">" + std::to_string(reinterpret_cast<std::uintptr_t>(skin.fit.get()));
  }
  const auto known = shaped.find(key);
  if (known != shaped.end()) {
    known->second.used = true;
    return known->second.done ? &known->second : nullptr;
  }
  if (working.size() >= kMostWorking || writing.busy()) {
    return nullptr;
  }
  if (full()) {
    if (full_after < 2) {
      return nullptr;
    }
    // Shown as the game has it, and asked for again when the body is looked at.
    static Shaped none;
    if (!none.done) {
      none.done = true;
      game_client::log("SHAPE %zu skins are reshaped, no more are for now", kMostSkins);
    }
    return &none;
  }
  Shaped& one = shaped[key];
  one.original = path;
  Bytes skin = game_skins::read(path);
  if (skin.empty()) {
    one.done = true;
    game_client::log("SHAPE %s could not be read", path.c_str());
    return &one;
  }
  const auto lies_on = cloths_under.find(path);
  const ClothUnder cloth = lies_on == cloths_under.end() ? ClothUnder() : lies_on->second;
  one.work = writing.start([skin = std::move(skin), layers, path, over, under, cloth] {
    return std::make_shared<ShapedSkin>(shaped_skin(skin, layers, path, over, under, cloth));
  });
  if (!one.work.valid()) {
    // Tried again in a later frame.
    shaped.erase(key);
    return nullptr;
  }
  working.push_back(&one);
  return nullptr;
}

// The game's own skin again, for a piece no layer fits and no cut bares any more.
Shaped* unfitted(const std::string& path) {
  Shaped& one = shaped[path];
  if (!one.skin) {
    one.original = path;
    one.path = path;
    one.skin = binding::hold_skin(path);
    one.done = true;
  }
  one.used = true;
  return &one;
}

using Bares = std::vector<std::shared_ptr<const cut::Uncovered>>;

bool is_cut(const Bares& cuts, const std::string& path) {
  return std::any_of(cuts.begin(), cuts.end(),
                     [&](const auto& cut) { return worn::is_model(path, cut->model); });
}

// What a body should wear for the game's skin `original`: a skin without one when nothing changes
// it, null while it is made.
Shaped* wanted(const Body& body, const std::string& original,
               const std::optional<cut::WornOver>& over,
               const std::optional<std::vector<BodySkin>>& body_skins) {
  static Shaped unchanged;
  const std::vector<Layer> layers = layers_for(body.layers, original);
  const bool grows = is_clothing(original) && !layers.empty();
  if (!over || (grows && !body_skins)) {
    return nullptr;
  }
  const std::vector<BodySkin> under = grows ? *body_skins : std::vector<BodySkin>();
  // Nothing covers or bares itself.
  cut::WornOver others = *over;
  std::erase_if(others.cuts, [&](const auto& cut) { return worn::is_model(original, cut->model); });
  std::erase_if(others.clothes, [&](const auto& cloth) { return cloth->path == original; });
  if (!others.cuts.empty()) {
    Shaped* bared = shaped_for(original, layers, others, under);
    if (!bared || bared->skin) {
      return bared;
    }
  }
  return layers.empty() ? &unchanged : shaped_for(original, layers, {}, under);
}

// The skins of a body that have our shapes. Puts the next one that takes other shapes than it has
// on in place of the one worn, one a frame; the body is ready when none is left. Until then a skin
// keeps the shapes it has.
std::vector<worn::Worn> make_ready(void* manager, Body& body) {
  std::vector<worn::Worn> all = worn::skins(manager);
  const std::optional<cut::WornOver> over = worn_over(all, body.layers, body.cuts.uncovered);
  const std::optional<std::vector<BodySkin>> under = body_under(all, body.layers);
  std::vector<worn::Worn> skins;
  body.ready = body.cuts.ready && body.cuts.layered == body.layered;
  for (worn::Worn& one : all) {
    if (one.path.empty()) {
      continue;
    }
    const auto worn_shaped = mounted.find(one.path);
    const bool known = worn_shaped != mounted.end();
    if (is_below(one.path, kCuts) || (!known && is_below(one.path, kShapes))) {
      skins.push_back(one);
      continue;
    }
    const std::string original = known ? worn_shaped->second->original : one.path;
    Shaped* next = wanted(body, original, over, under);
    // One that was only given shapes keeps them, without weights it looks like the game's own.
    const bool back = next && !next->skin && known && worn_shaped->second->fitted;
    const bool fits =
        next && !back &&
        (!next->skin || next->path == one.path || body.refused.count(next->path) != 0);
    next = back ? unfitted(original) : next;
    if (!fits && (!next || (next->skin && body.ready && !worn::ready(one, next->skin.get())))) {
      body.ready = false;
    }
    bool shapes = known;
    if (!fits && next && next->skin && body.ready) {
      body.ready = false;
      if (worn::swap(one, next->skin.get(), next->path)) {
        shapes = !back;
      } else {
        game_client::log("SHAPE %s: the game did not put it on with shapes", original.c_str());
        body.refused.insert(next->path);
      }
    }
    if (shapes) {
      skins.push_back(one);
    }
  }
  return skins;
}

bool files_ready(const std::vector<integration::ShapeLayer>& layers) {
  // All of them are asked for, so they are read at the same time.
  return std::count_if(layers.begin(), layers.end(), [](const auto& layer) {
           return files::ready(layer.file);
         }) == std::ptrdiff_t(layers.size());
}

// How far each part of a layer shows, by the name of its shape.
std::map<std::string, float> amounts_of(const integration::ShapeLayer& ordered) {
  std::map<std::string, float> amounts;
  const Layer layer{ordered.file, files::at(ordered.file), ordered.models};
  for (const integration::ShapePart& part : ordered.parts) {
    if (layer.file) {
      amounts[shape_name(layer, part.name)] += part.amount;
    }
  }
  return amounts;
}

// The shapes the field gives a place to go. The parts of a layer that is ordered anew, also with
// another file, change in the layer's time; where several layers change one, in the longest.
Targets targets_of(const Body& body, const std::vector<integration::ShapeLayer>& order) {
  Targets targets;
  std::map<std::string, std::map<std::string, float>> before;
  for (const integration::ShapeLayer& layer : body.order) {
    before[layer.name] = amounts_of(layer);
  }
  const auto change = [&](const std::string& shape, double duration) {
    targets[shape].duration = std::max(targets[shape].duration, duration);
  };
  for (const integration::ShapeLayer& layer : order) {
    std::map<std::string, float>& had = before[layer.name];
    for (const auto& [shape, amount] : amounts_of(layer)) {
      targets[shape].to = std::min(1.0f, targets[shape].to + amount);
      if (had[shape] != amount) {
        change(shape, double(layer.duration));
      }
      had.erase(shape);
    }
    for (const auto& [shape, amount] : had) {
      change(shape, double(layer.duration));
    }
    before.erase(layer.name);
  }
  for (const auto& [name, shapes] : before) {
    for (const auto& [shape, amount] : shapes) {
      change(shape, kAwaySeconds);
    }
  }
  return targets;
}

// A shape that already goes where it is to go keeps its time.
void retarget(Weight& weight, const Target& target, bool seen) {
  if (weight.to == target.to) {
    return;
  }
  weight.from = weight.now;
  weight.to = target.to;
  weight.duration = seen ? target.duration : 0.0;
  weight.started = -1.0;
}

// The layers of the field after those before it that still show.
std::vector<Layer> layers_after(Body& body, const std::vector<integration::ShapeLayer>& order) {
  std::vector<Layer> layers;
  for (const integration::ShapeLayer& ordered : order) {
    Layer layer{ordered.file, files::at(ordered.file), ordered.models};
    if (layer.file) {
      layers.push_back(std::move(layer));
    }
  }
  std::vector<Layer> leaving;
  for (const Layer& layer : body.layers) {
    const bool stays = std::any_of(layers.begin(), layers.end(), [&](const Layer& kept) {
      return layer_id(kept) == layer_id(layer);
    });
    const std::vector<FilePart>& parts = layer.file->parts;
    const bool shows = std::any_of(parts.begin(), parts.end(), [&](const FilePart& part) {
      const auto had = body.weights.find(shape_name(layer, part.name));
      return had != body.weights.end() && had->second.now > 0.0f;
    });
    if (!stays && shows) {
      leaving.push_back(layer);
      leaving.back().leaves = true;
    }
  }
  while (leaving.size() > kMostLeaving) {
    for (const FilePart& part : leaving.front().file->parts) {
      const auto had = body.weights.find(shape_name(leaving.front(), part.name));
      if (had != body.weights.end()) {
        had->second = Weight{};
      }
    }
    leaving.erase(leaving.begin());
  }
  layers.insert(layers.begin(), leaving.begin(), leaving.end());
  return layers;
}

bool places_vertices(const std::vector<Layer>& layers) {
  return std::any_of(layers.begin(), layers.end(), [](const Layer& layer) {
    return !layer.leaves && !layer.file->fitted.empty();
  });
}

std::vector<LongerBone> longer_bones(const std::vector<Layer>& layers) {
  std::map<std::string, std::vector<LongerBone>> by_shape;
  for (const Layer& layer : layers) {
    if (!layer.models.empty()) {
      continue;
    }
    for (const FilePart& part : layer.file->parts) {
      // The same file in two layers is one set of shapes.
      std::vector<LongerBone>& bones = by_shape[shape_name(layer, part.name)];
      bones.clear();
      for (std::size_t bone = 0; bone < part.lengths.size(); ++bone) {
        if (part.lengths[bone] != 0.0f) {
          bones.push_back(
              {shape_name(layer, part.name), layer.file->bones[bone].joint, part.lengths[bone]});
        }
      }
    }
  }
  std::vector<LongerBone> all;
  for (const auto& [shape, bones] : by_shape) {
    all.insert(all.end(), bones.begin(), bones.end());
  }
  return all;
}

std::vector<SwingingJoint> swinging_joints(const std::vector<Layer>& layers) {
  std::vector<SwingingJoint> all;
  std::set<std::string> known;
  for (const Layer& layer : layers) {
    // The same file in two layers is one set of shapes.
    if (!layer.models.empty() || !known.insert(layer_id(layer)).second) {
      continue;
    }
    for (const FilePart& part : layer.file->parts) {
      for (const auto& [joint, swing] : part.swings) {
        all.push_back({shape_name(layer, part.name), joint, swing});
      }
    }
  }
  return all;
}

// How much longer and how much shorter the shapes that show make one bone.
struct Change {
  float longer = 0.0f;
  float shorter = 0.0f;
};

// Layers that make a bone longer or shorter than it may be are shown in part, on the skins and on
// the joints alike. What lengthens and what shortens a bone is held apart: a shape held for another
// bone's sake would otherwise leave the one against it too strong.
void hold_lengths(Body& body) {
  std::map<std::string, Change> changes;
  for (const LongerBone& bone : body.bones) {
    if (const auto weight = body.weights.find(bone.shape); weight != body.weights.end()) {
      weight->second.held = 1.0f;
      const float by = weight->second.now * bone.share;
      Change& change = changes[bone.joint];
      (by > 0.0f ? change.longer : change.shorter) += std::fabs(by);
    }
  }
  for (const LongerBone& bone : body.bones) {
    const auto weight = body.weights.find(bone.shape);
    const Change& change = changes[bone.joint];
    const float sum = bone.share > 0.0f ? change.longer : change.shorter;
    if (weight != body.weights.end() && sum > body.longest) {
      weight->second.held = std::min(weight->second.held, body.longest / sum);
    }
  }
}

std::vector<std::pair<std::string, float>> weights_of(const Body& body) {
  std::vector<std::pair<std::string, float>> all;
  for (const auto& [name, weight] : body.weights) {
    if (weight.on_skins) {
      all.emplace_back(name, weight.shown());
    }
  }
  return all;
}

// How much longer the shapes of a body's skins, as far as they show, make its bones.
bone_lengths::Lengths lengths_of(const Body& body) {
  std::map<std::string, float> shares;
  for (const LongerBone& bone : body.bones) {
    const auto weight = body.weights.find(bone.shape);
    if (weight != body.weights.end() && weight->second.now > 0.0f) {
      shares[bone.joint] += weight->second.shown() * bone.share;
    }
  }
  return {shares.begin(), shares.end()};
}

// Publish the same weights the skins got. At rest the jobs keep the same moves.
void update_pose(Body& body) {
  if (body.bones.empty() && !body.weapons && !body.pose) {
    return;
  }
  bone_lengths::Changes changes;
  changes.lengths = lengths_of(body);
  if (body.weapons) {
    changes.weights.reserve(body.weapons->size());
    for (const WeaponPart& part : *body.weapons) {
      const auto weight = body.weights.find(part.shape);
      const float shown = weight == body.weights.end() ? 0.0f : weight->second.shown();
      changes.weights.push_back(shown);
      if (shown > 0.0f) {
        changes.weapons = body.weapons;
      }
    }
  }
  if (body.pose && *body.pose == changes) {
    return;
  }
  if (!changes.lengths.empty() || changes.weapons) {
    body.pose = std::make_shared<const bone_lengths::Changes>(std::move(changes));
    bone_lengths::keep(body.entity, body.pose);
  } else if (body.pose) {
    bone_lengths::forget(body.entity);
    body.pose.reset();
  }
}

bool same_layers(const std::vector<Layer>& some, const std::vector<Layer>& others) {
  return std::equal(
      some.begin(), some.end(), others.begin(), others.end(), [](const Layer& a, const Layer& b) {
        return a.path == b.path && a.file == b.file && a.models == b.models && a.leaves == b.leaves;
      });
}

joint_swings::Swings swings_of(const Body& body) {
  joint_swings::Swings swings;
  for (const SwingingJoint& one : body.swinging) {
    const auto weight = body.weights.find(one.shape);
    if (weight != body.weights.end() && weight->second.now > 0.0f) {
      swings.push_back({one.joint, {one.swing, weight->second.shown()}});
    }
  }
  return swings;
}

void swing(const Body& body) {
  if (!body.swinging.empty() || joint_swings::changed(body.entity)) {
    joint_swings::keep(body.entity, swings_of(body));
  }
}

void take_field(Body& body, std::vector<integration::ShapeLayer> order, bool seen) {
  std::erase_if(body.weights,
                [](const auto& one) { return one.second.now <= 0.0f && one.second.to <= 0.0f; });
  const Targets targets = targets_of(body, order);
  for (const auto& [name, target] : targets) {
    if (target.to > 0.0f || body.weights.count(name) != 0) {
      retarget(body.weights[name], target, seen);
    }
  }
  std::vector<Layer> layers = layers_after(body, order);
  // Often only the amounts change, and what was made for the layers stays right.
  if (!same_layers(layers, body.layers)) {
    body.layered = ++layered_count;
    WeaponParts parts = weapon_parts(layers);
    body.weapons = parts.empty() ? nullptr : std::make_shared<const WeaponParts>(std::move(parts));
  }
  body.layers = std::move(layers);
  body.fits = body.fits || places_vertices(body.layers);
  body.bones = longer_bones(body.layers);
  body.swinging = swinging_joints(body.layers);
  for (const Layer& layer : body.layers) {
    for (const FilePart& part : layer.file->parts) {
      const auto weight = body.weights.find(shape_name(layer, part.name));
      if (weight != body.weights.end()) {
        weight->second.on_skins = part.reshapes;
      }
    }
  }
  body.order = std::move(order);
  body.changing = true;
  body.refused.clear();
  body.looked = false;
  body.ready = false;
}

// Takes a field once the files of its layers are read; `seen`: it changes before the player's eyes.
void take_new(Body& body, const std::string& field, bool seen) {
  integration::ModelShapes shapes;
  if (!integration::parse_model_shapes_field(field, shapes)) {
    if (!body.field) {
      body.field.emplace();
    }
    return;
  }
  // The limit holds at once. Without layers the last ones still go back, no faster than before.
  if (!shapes.layers.empty()) {
    body.changing = body.changing || body.longest != shapes.longest;
    body.longest = shapes.longest;
  }
  if (files_ready(shapes.layers)) {
    body.field = field;
    take_field(body, std::move(shapes.layers), seen);
  }
}

// A change begins once the skins are ready for it, all its shapes together.
void change(Body& body, double now) {
  body.changing = false;
  for (auto& [name, weight] : body.weights) {
    if (weight.now == weight.to) {
      continue;
    }
    if (weight.started < 0.0 && body.ready) {
      weight.started = now;
    }
    if (weight.started < 0.0) {
      body.changing = true;
      continue;
    }
    const double part = weight.duration > 0.0 ? (now - weight.started) / weight.duration : 1.0;
    if (part >= 1.0) {
      weight.now = weight.to;
      continue;
    }
    body.changing = true;
    const auto t = float(std::max(part, 0.0));
    weight.now = weight.from + (weight.to - weight.from) * t * t * (3.0f - 2.0f * t);
  }
}

// Gives every skin the weights of its shapes; one the body has no weight for goes to nothing.
void put_weights(Body& body, const std::vector<worn::Worn>& skins) {
  // The cuts come first: what opens has to open whole.
  std::size_t in_use = body.cuts.shapes;
  const auto put = [&](const worn::Worn& one, const std::string& shape, float weight) {
    const bool fits = weight <= 0.0f || ++in_use <= worn::kMostShapes;
    worn::set_weight(one, shape, fits ? weight : 0.0f);
  };
  for (const worn::Worn& one : skins) {
    const auto known = mounted.find(one.path);
    if (known == mounted.end()) {
      // A cut skin: which of the shapes it has is not known here.
      for (const auto& [name, weight] : body.weights) {
        if (weight.on_skins) {
          put(one, name, weight.shown());
        }
      }
      continue;
    }
    for (const std::string& shape : known->second->shapes) {
      const auto weight = body.weights.find(shape);
      put(one, shape, weight == body.weights.end() ? 0.0f : weight->second.shown());
    }
  }
  if (in_use > worn::kMostShapes && !body.too_many) {
    body.too_many = true;
    game_client::log("SHAPE a body has %zu shapes in use, more than %zu are not shown", in_use,
                     worn::kMostShapes);
  }
}

// Frees the skins that nobody wore or wanted since the last time, and what was read of others.
void free_idle(double now) {
  if (now - freed_at < (full() ? kIdleSecondsWhenFull : kIdleSeconds)) {
    return;
  }
  freed_at = now;
  for (const auto& [player, body] : bodies) {
    void* manager = body.entity ? binding::attachment_manager(body.entity) : nullptr;
    if (!manager || mounted.empty()) {
      continue;
    }
    for (const worn::Worn& one : worn::skins(manager)) {
      if (const auto known = mounted.find(one.path); known != mounted.end()) {
        known->second->used = true;
      }
    }
  }
  std::erase_if(shaped, [](auto& entry) {
    Shaped& one = entry.second;
    if (!one.done || std::exchange(one.used, false)) {
      return false;
    }
    if (const auto known = mounted.find(one.path);
        known != mounted.end() && known->second == &one) {
      mounted.erase(known);
    }
    return true;
  });
  const auto unused = [](auto& entry) { return !std::exchange(entry.second.used, false); };
  std::erase_if(clothes, unused);
  std::erase_if(body_files, unused);
  files::free_idle();
  full_after = full() ? full_after + 1 : 0;
}

}  // namespace

std::optional<LayersOn> layers_on(std::uint32_t player, void* entity) {
  const auto body = bodies.find(player);
  if (body == bodies.end() || body->second.entity != entity || !body->second.field) {
    return std::nullopt;
  }
  return LayersOn{body->second.layered, body->second.layers};
}

std::optional<std::vector<BodySkin>> body_under(const std::vector<worn::Worn>& skins,
                                                const std::vector<Layer>& layers) {
  std::vector<BodySkin> under;
  if (layers.empty()) {
    return under;
  }
  std::set<std::string> paths;
  for (const worn::Worn& one : skins) {
    const std::string path = original_of(one.path);
    // What a cut bares of a part lies under clothes without that part.
    if (is_body(path) && !is_below(path, cut::bared_body::kFolder)) {
      paths.insert(path);
    }
  }
  for (const std::string& path : paths) {
    const auto [known, first] = body_files.try_emplace(path);
    if (first) {
      known->second.read = std::make_shared<const Bytes>(game_skins::read(path));
      return std::nullopt;
    }
    known->second.used = true;
    if (!known->second.read->empty()) {
      const Layer* fits = fitting_layer(layers, path);
      under.push_back({path, known->second.read, fits ? fits->file : nullptr});
    }
  }
  return under;
}

std::optional<cut::WornOver> worn_over(const std::vector<worn::Worn>& skins,
                                       const std::vector<Layer>& all_layers, const Bares& cuts) {
  cut::WornOver over;
  if (cuts.empty()) {
    return over;
  }
  std::set<std::string> paths;
  for (const worn::Worn& one : skins) {
    const std::string path = original_of(one.path);
    if (is_clothing(path) && !is_below(path, kCuts) && !is_cut(cuts, path)) {
      paths.insert(path);
    }
  }
  over.cuts = cuts;
  for (const std::string& path : paths) {
    const std::vector<Layer> layers = layers_for(all_layers, path);
    const auto [known, first] = clothes.try_emplace(path + "|" + layers_id(layers, path));
    if (first) {
      const Layer* fits = fitting_layer(layers, path);
      const std::vector<float>* places = fitted_places(layers, path);
      known->second.read = std::make_shared<const cut::Cloth>(
          cut::Cloth{path, fits ? fits->path : std::string(),
                     cut::surface_of(game_skins::read(path), places)});
      return std::nullopt;
    }
    known->second.used = true;
    over.clothes.push_back(known->second.read);
  }
  return over;
}

std::vector<std::pair<std::string, float>> shown_weights(std::uint32_t player) {
  const auto body = bodies.find(player);
  return body == bodies.end() ? std::vector<std::pair<std::string, float>>()
                              : weights_of(body->second);
}

std::vector<std::pair<std::string, float>> coming_weights(std::uint32_t player) {
  const auto known = bodies.find(player);
  if (known == bodies.end()) {
    return {};
  }
  Body body = known->second;
  for (auto& [name, weight] : body.weights) {
    weight.now = weight.to;
  }
  hold_lengths(body);
  return weights_of(body);
}

std::shared_ptr<const bone_lengths::Changes> shown_pose(std::uint32_t player) {
  const auto body = bodies.find(player);
  return body == bodies.end() ? nullptr : body->second.pose;
}

joint_swings::Swings shown_swings(std::uint32_t player) {
  const auto body = bodies.find(player);
  return body == bodies.end() ? joint_swings::Swings() : swings_of(body->second);
}

std::vector<std::shared_ptr<const things::Thing>> shown_things(std::uint32_t player) {
  std::vector<std::shared_ptr<const things::Thing>> shown;
  const auto known = bodies.find(player);
  if (known == bodies.end()) {
    return shown;
  }
  std::set<std::string> seen;
  for (const Layer& layer : known->second.layers) {
    // The same file in two layers is one set of shapes.
    if (layer.leaves || !seen.insert(layer_id(layer)).second) {
      continue;
    }
    for (const FilePart& part : layer.file->parts) {
      const auto weight = known->second.weights.find(shape_name(layer, part.name));
      if (weight == known->second.weights.end() || weight->second.to <= 0.0f) {
        continue;
      }
      for (const things::Thing& thing : part.things) {
        // Holds the file as long as somebody has the thing.
        shown.emplace_back(layer.file, &thing);
      }
    }
  }
  return shown;
}

void lay_on(const std::string& path, ClothUnder cloth) {
  if (cloth.bytes) {
    cloths_under[path] = std::move(cloth);
  } else {
    cloths_under.erase(path);
  }
}

std::string original_of(const std::string& path) {
  const auto known = mounted.find(path);
  return known == mounted.end() ? path : known->second->original;
}

void show(std::uint32_t player, void* entity, const std::string& field, const Cuts& cuts,
          double now) {
  if (!binding::installed()) {
    return;
  }
  // Every body is known from the first frame it is seen, so a change made later is seen.
  const auto [found, first] = bodies.try_emplace(player);
  Body& body = found->second;
  const bool changed_body = first || body.entity != entity;
  if (changed_body) {
    if (body.pose) {
      bone_lengths::forget(body.entity);
    }
    joint_swings::forget(body.entity);
    body = Body{};
    body.entity = entity;
    body.first = field;
  }
  if (!entity) {
    return;
  }
  if (!body.field) {
    take_new(body, body.first, false);
  }
  if (!body.arrives && body.field != field) {
    take_new(body, field, true);
  }
  const bool other_cuts = body.cuts.uncovered != cuts.uncovered;
  body.cuts = cuts;
  if (other_cuts) {
    body.fits = true;
    body.refused.clear();
    body.looked = false;
    body.ready = false;
  }
  const bool shows =
      body.fits || std::any_of(body.weights.begin(), body.weights.end(), [](const auto& one) {
        return one.second.now > 0.0f || one.second.to > 0.0f;
      });
  // Without a shape to show the body is looked at once: its skins may still have the weights they
  // had when it was last here. The last change to nothing is written the frame it ends.
  const bool due = shows && now - body.checked_at >= kCheckSeconds;
  // Also in a frame nothing else is done in: the body can have been given another character.
  if (body.pose) {
    bone_lengths::keep(body.entity, body.pose);
  }
  swing(body);
  const bool at_rest = body.looked && !(shows && !body.ready) && !body.changing;
  if (at_rest && !shows) {
    return;
  }
  void* manager = binding::attachment_manager(entity);
  if (!manager) {
    return;
  }
  if (at_rest && body.swaps == worn::swaps(manager)) {
    if (!due) {
      return;
    }
    body.checked_at = now;
    if (now - body.looked_at < kLookSeconds && body.worn == worn::state_of(manager)) {
      return;
    }
  }
  // The game frees what a skin is worn with whenever the body is dressed, so nothing of it is kept
  // from one look to the next.
  const std::vector<worn::Worn> skins = make_ready(manager, body);
  body.looked = true;
  body.fits =
      body.fits && (!body.ready || !body.cuts.uncovered.empty() || places_vertices(body.layers));
  body.checked_at = now;
  body.looked_at = now;
  if (body.changing) {
    change(body, now);
    hold_lengths(body);
    update_pose(body);
  }
  put_weights(body, skins);
  const bool there = body.field && !body.changing && (body.ready || !body.fits);
  body.arrives = body.arrives && !there;
  swing(body);
  body.swaps = worn::swaps(manager);
  body.worn = worn::state_of(manager);
}

void keep_only(const std::vector<std::uint32_t>& shown, double now) {
  std::erase_if(bodies, [&](const auto& body) {
    const bool gone = !std::binary_search(shown.begin(), shown.end(), body.first);
    if (gone && body.second.pose) {
      bone_lengths::forget(body.second.entity);
    }
    if (gone) {
      joint_swings::forget(body.second.entity);
    }
    return gone;
  });
  take_next_skin();
  free_idle(now);
}

void reset() {
  bodies.clear();
  bone_lengths::reset();
  joint_swings::reset();
  working.clear();
  // Another server can stream other files at the same paths.
  mounted.clear();
  shaped.clear();
  cloths_under.clear();
  clothes.clear();
  body_files.clear();
  files::reset();
}

}  // namespace kcds::runtime::appearance::shape
