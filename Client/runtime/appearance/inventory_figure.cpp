#include "inventory_figure.hpp"

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../animation/bone_lengths.hpp"
#include "../animation/joint_swings.hpp"
#include "../core/log.hpp"
#include "cut/worn_cut.hpp"
#include "cut/worn_skin.hpp"
#include "shape/worn_shape.hpp"
#include "skin_binding.hpp"

namespace kcds::runtime::appearance::inventory_figure {
namespace {

namespace binding = skin_binding;
namespace bone_lengths = animation::bone_lengths;
namespace worn = cut::worn;

// The figure whose bones have other lengths now.
void* stretched = nullptr;
// The game's own path of each skin put on the figure, by the path it has. The body may no longer
// wear it.
std::map<std::string, std::string> given;
// Skins the game did not take.
std::set<std::string> refused;
// The weights its shapes were given last, by the shapes' names.
std::map<std::string, float> weights;

// A skin of the figure and what it should be.
struct Change {
  worn::Worn* worn = nullptr;
  void* skin = nullptr;
  std::string path;
  std::string original;
  // The game's own skin, held until it is put on.
  std::shared_ptr<void> own;
};

std::string original_of(std::uint32_t player, const std::string& path) {
  const auto known = given.find(path);
  return known != given.end() ? known->second : shape::original_of(cut::original_of(player, path));
}

std::vector<Change> changes_of(std::vector<worn::Worn>& figure, const std::vector<worn::Worn>& body,
                               std::uint32_t player) {
  std::map<std::string, const worn::Worn*> on_body;
  for (const worn::Worn& one : body) {
    if (!one.path.empty()) {
      on_body.emplace(original_of(player, one.path), &one);
    }
  }
  std::vector<Change> changes;
  for (worn::Worn& one : figure) {
    const std::string original = original_of(player, one.path);
    const auto same = on_body.find(original);
    Change change{
        &one, nullptr, same != on_body.end() ? same->second->path : original, original, {}};
    if (one.path.empty() || change.path == one.path || refused.count(change.path) != 0) {
      continue;
    }
    if (same != on_body.end()) {
      change.skin = worn::skin_of(*same->second);
    } else {
      change.own = binding::hold_skin(original);
      change.skin = change.own.get();
    }
    if (change.skin) {
      changes.push_back(std::move(change));
    }
  }
  return changes;
}

// Puts them on once each can be drawn at once; false until then.
bool put_on(const std::vector<Change>& changes) {
  bool ready = true;
  for (const Change& change : changes) {
    ready = worn::ready(*change.worn, change.skin) && ready;
  }
  if (!ready) {
    return false;
  }
  for (const Change& change : changes) {
    if (!worn::swap(*change.worn, change.skin, change.path)) {
      refused.insert(change.path);
      game_client::log("FIGURE %s: the game did not put it on", change.path.c_str());
    } else if (change.path != change.original) {
      given[change.path] = change.original;
    }
  }
  return true;
}

// A shape the body has no weight for any more goes to nothing, but not before the figure wears what
// the body does (`same`): the skin it still has on would close a cut that is done.
void put_weights(const std::vector<worn::Worn>& skins, std::uint32_t player, bool same) {
  if (same) {
    for (auto& [name, weight] : weights) {
      weight = 0.0f;
    }
  }
  for (const auto& shown : {cut::shown_weights(player), shape::shown_weights(player)}) {
    for (const auto& [name, weight] : shown) {
      weights[name] = weight;
    }
  }
  for (const auto& [name, weight] : weights) {
    for (const worn::Worn& one : skins) {
      worn::set_weight(one, name, weight);
    }
  }
  std::erase_if(weights, [](const auto& entry) { return entry.second <= 0.0f; });
}

void leave() {
  if (stretched) {
    bone_lengths::forget(stretched);
    stretched = nullptr;
  }
  refused.clear();
}

}  // namespace

void show(void* figure, void* body, std::uint32_t player) {
  void* manager = binding::installed() ? binding::attachment_manager(figure) : nullptr;
  void* of_body = manager ? binding::attachment_manager(body) : nullptr;
  if (!of_body) {
    leave();
    return;
  }
  if (stretched != figure) {
    leave();
  }
  std::vector<worn::Worn> skins = worn::skins(manager);
  const bool same = put_on(changes_of(skins, worn::skins(of_body), player));
  worn::drop_unasked(manager);
  std::erase_if(given, [&](const auto& entry) {
    return std::none_of(skins.begin(), skins.end(),
                        [&](const worn::Worn& one) { return one.path == entry.first; });
  });
  put_weights(skins, player, same);
  animation::joint_swings::keep(figure, shape::shown_swings(player));
  const bone_lengths::Lengths lengths = shape::shown_lengths(player);
  if (!lengths.empty()) {
    stretched = figure;
    bone_lengths::keep(figure, lengths);
  } else if (stretched) {
    bone_lengths::forget(stretched);
    stretched = nullptr;
  }
}

void reset() {
  stretched = nullptr;
  given.clear();
  refused.clear();
  weights.clear();
}

}  // namespace kcds::runtime::appearance::inventory_figure
