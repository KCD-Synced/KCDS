#include "bared_body.hpp"

#include <algorithm>
#include <array>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../core/log.hpp"
#include "../../level/model_parts.hpp"
#include "../../props/prop_entity.hpp"
#include "../background_jobs.hpp"
#include "../game_skins.hpp"
#include "../shape/shape_layers.hpp"
#include "../skin_binding.hpp"
#include "uncovered.hpp"
#include "worn_skin.hpp"

namespace kcds::runtime::appearance::cut::bared_body {
namespace {

namespace binding = skin_binding;
namespace parts = level::parts;

using Bytes = std::vector<std::uint8_t>;

// Where the game has the parts of a man's body, what all of them are drawn with, and the heads.
// Every man is made of the same parts; his complexion is in how they are dyed.
constexpr const char* kBodyFolder = "objects/characters/humans/male/body/";
constexpr const char* kBodyMaterial = "objects/characters/humans/male/body/male_body_mat";
constexpr const char* kHeadFolder = "objects/characters/humans/male/head/";
constexpr std::array<const char*, 5> kParts = {"male_body_torso.skin", "male_body_arms.skin",
                                               "male_body_legs.skin", "male_body_hands.skin",
                                               "male_body_feet.skin"};
// What the names of their attachments begin with.
constexpr const char* kPrefix = "kcds_bared_";

// How often a body is looked at when it seems to wear the same.
constexpr double kLookSeconds = 2.0;
// A skin nobody wore or wanted for this long is freed.
constexpr double kIdleSeconds = 30.0;
constexpr std::size_t kMostWorking = 2;

// What some cuts bare of one part, for everyone who wears the same.
struct Made {
  std::string part;
  std::shared_future<Bytes> work;
  bool done = false;
  // The path it is mounted at, for as long as it is kept: the shapes are made from it.
  std::string path;
  // Null when nothing of the part is bared.
  std::shared_ptr<void> skin;
  // Somebody wore or wanted it since free_idle.
  bool used = true;
};

struct Put {
  const Made* made = nullptr;
  bool refused = false;
};

struct Body {
  std::uint32_t entity_id = 0;
  void* manager = nullptr;
  // By the names of their attachments.
  std::map<std::string, Put> put;
  // What bared them, worn::state_of() and the layers when the body was looked at.
  std::vector<std::shared_ptr<const Uncovered>> cuts;
  std::uint64_t worn = 0;
  unsigned layered = 0;
  double looked_at = -1.0;
  // Nothing it should wear is still being made.
  bool ready = false;
  bool shown = true;
};

std::unordered_map<void*, Body> bodies;
// By the part and all that covers and bares it. The addresses stay.
std::unordered_map<std::string, Made> made;
// The game's own skins of the parts.
std::map<std::string, std::shared_ptr<const Bytes>> files;
BackgroundJobs<Bytes> writing{"bared body", kMostWorking};
// Held, once it was needed.
void* material_of_body = nullptr;
unsigned mounted_count = 0;
double freed_at = 0.0;

std::string attachment_of(const std::string& part) {
  return kPrefix + part.substr(0, part.rfind('.'));
}

std::string id_of(const std::string& part, const WornOver& over) {
  std::string id = part;
  for (const auto& cut : over.cuts) {
    id += "|" + std::to_string(cut->id);
  }
  for (const auto& cloth : over.clothes) {
    id += "|" + cloth->path + ">" + cloth->fit;
  }
  return id;
}

std::shared_ptr<const Bytes> file_of(const std::string& part) {
  std::shared_ptr<const Bytes>& file = files[part];
  if (!file) {
    file = std::make_shared<const Bytes>(game_skins::read(kBodyFolder + part));
    if (file->empty()) {
      game_client::log("BARED %s could not be read", part.c_str());
    }
  }
  return file;
}

void release(Made& one) {
  one.skin.reset();
  if (!one.path.empty()) {
    game_skins::release(one.path);
    one.path.clear();
  }
}

// Mounts and loads what was written.
void take(Made& one) {
  const Bytes skin = one.work.get();
  one.work = {};
  one.done = true;
  if (skin.empty()) {
    return;
  }
  // Below a folder for the body, so the shapes of the body reshape it too.
  one.path = game_skins::mount(
      "kcds_bared/" + std::to_string(++mounted_count) + "/body/" + one.part, skin);
  one.skin = one.path.empty() ? nullptr : binding::hold_skin(one.path);
  if (!one.skin) {
    release(one);
    game_client::log("BARED %s: the game did not load it", one.part.c_str());
  }
}

// What shows of the part, or null while it is made.
Made* made_for(const std::string& part, const WornOver& over) {
  const auto [found, first] = made.try_emplace(id_of(part, over));
  Made& one = found->second;
  one.used = true;
  if (!first) {
    return one.done ? &one : nullptr;
  }
  if (!writing.busy() && game_skins::room()) {
    one.part = part;
    one.work = writing.start([file = file_of(part), over] { return bared_part(*file, over); });
  }
  if (!one.work.valid()) {
    // Tried again in a later frame.
    made.erase(found);
  }
  return nullptr;
}

// The files of the parts name it without a folder, so a copy of ours does not find it by itself.
void* body_material() {
  if (!material_of_body) {
    material_of_body = props::entity::load_material(kBodyMaterial);
    parts::hold(material_of_body);
  }
  return material_of_body;
}

// What the bared skins are drawn with, as the rest of him is.
struct Complexion {
  void* material = nullptr;
  // The worn skin they are dyed as, if any.
  void* as = nullptr;
};

// That of a part of the body he still has, or of his head when gloves and boots leave him none.
Complexion complexion_of(const std::vector<worn::Worn>& skins) {
  void* head = nullptr;
  for (const worn::Worn& one : skins) {
    const std::string path = shape::original_of(one.path);
    if (path.starts_with(kBodyFolder)) {
      return {binding::drawn_material(one.object, 0), one.attachment};
    }
    // A head lies in a folder of its name, beside its eyes and teeth.
    const std::string name = path.substr(path.find_last_of('/') + 1);
    const std::string stem = name.substr(0, name.rfind('.'));
    if (path == kHeadFolder + stem + "/" + name) {
      head = one.attachment;
    }
  }
  return {body_material(), head};
}

void give_complexion(void* attachment, const Complexion& complexion) {
  void* object = binding::bound_object(attachment);
  for (int lod = 0; complexion.material && lod < binding::kLods; ++lod) {
    if (binding::replacement(object, lod) != complexion.material) {
      binding::replace_material(object, lod, complexion.material);
    }
  }
  binding::dye_skin_like(attachment, complexion.as);
}

bool put_on(void* manager, const std::string& name, const Made& one) {
  void* attachment = binding::own_attachment(manager, name.c_str());
  if (!attachment || binding::leaving(attachment)) {
    return false;
  }
  if (binding::bound_object(attachment)) {
    binding::clear(attachment);
  }
  worn::blend_shapes_of(manager, attachment, one.skin.get());
  if (!binding::bind(attachment, one.skin.get()) || !binding::bound_object(attachment)) {
    binding::remove(manager, name.c_str());
    return false;
  }
  return true;
}

void take_off(void* manager, const std::string& name) {
  if (void* attachment = binding::named_attachment(manager, name.c_str())) {
    worn::forget_attachment(manager, attachment);
    binding::remove(manager, name.c_str());
  }
}

void take_off_all(void* manager, const Body& body) {
  if (manager && manager == body.manager) {
    for (const auto& [name, put] : body.put) {
      take_off(manager, name);
    }
  }
}

// Whether the game has the part on the body itself.
bool has_part(const std::vector<worn::Worn>& skins, const std::string& part) {
  return std::any_of(skins.begin(), skins.end(), [&](const worn::Worn& one) {
    return shape::original_of(one.path) == kBodyFolder + part;
  });
}

void look_at(void* manager, Body& body, const std::vector<shape::Layer>& layers) {
  const std::vector<worn::Worn> skins = worn::skins(manager);
  const std::optional<WornOver> over = shape::worn_over(skins, layers, body.cuts);
  body.ready = over.has_value();
  if (!over) {
    return;
  }
  const Complexion complexion = complexion_of(skins);
  std::map<std::string, Put> put;
  for (const char* part : kParts) {
    if (has_part(skins, part)) {
      continue;
    }
    const std::string name = attachment_of(part);
    const auto before = body.put.find(name);
    const Made* one = made_for(part, *over);
    if (!one) {
      body.ready = false;
      // What it had there stays until then.
      if (before != body.put.end()) {
        put.insert(*before);
      }
      continue;
    }
    if (!one->skin) {
      continue;
    }
    void* attachment = binding::named_attachment(manager, name.c_str());
    const bool on = attachment && binding::bound_object(attachment);
    const bool same = before != body.put.end() && before->second.made == one;
    if (same && (on || before->second.refused)) {
      put.insert(*before);
      continue;
    }
    const bool taken = put_on(manager, name, *one);
    if (!taken) {
      game_client::log("BARED %s: the game did not put it on", part);
    }
    put[name] = {one, !taken};
  }
  for (const auto& [name, had] : body.put) {
    if (put.count(name) == 0) {
      take_off(manager, name);
    }
  }
  body.put = std::move(put);
  // Also of those that stay: a part the game put on again since has another one.
  for (const auto& [name, one] : body.put) {
    void* attachment = binding::named_attachment(manager, name.c_str());
    if (attachment && !one.refused) {
      give_complexion(attachment, complexion);
    }
  }
  body.worn = worn::state_of(manager);
}

// Frees the skins nobody wore or wanted since the last time.
void free_idle(double now) {
  if (now - freed_at < kIdleSeconds) {
    return;
  }
  freed_at = now;
  std::vector<const Made*> on;
  for (const auto& [entity, body] : bodies) {
    for (const auto& [name, put] : body.put) {
      on.push_back(put.made);
    }
  }
  std::erase_if(made, [&](auto& entry) {
    Made& one = entry.second;
    if (!one.done || std::exchange(one.used, false) ||
        std::find(on.begin(), on.end(), &one) != on.end()) {
      return false;
    }
    release(one);
    return true;
  });
}

}  // namespace

void show(std::uint32_t player, void* entity, void* body_entity, const shape::Cuts& cuts,
          double now) {
  // Without a cut it is taken off in keep_shown.
  if (!binding::installed() || !entity || cuts.uncovered.empty()) {
    return;
  }
  void* manager = binding::attachment_manager(entity);
  const auto layers = shape::layers_on(player, body_entity);
  if (!manager) {
    return;
  }
  Body& body = bodies[entity];
  const auto id = props::entity::id_of(entity);
  if (body.entity_id != id || body.manager != manager) {
    body = Body{};
    body.entity_id = id;
    body.manager = manager;
  }
  body.shown = true;
  if (!layers) {
    return;
  }
  const bool same = body.cuts == cuts.uncovered && body.layered == layers->number;
  if (same && body.ready && now - body.looked_at < kLookSeconds &&
      body.worn == worn::state_of(manager)) {
    return;
  }
  body.cuts = cuts.uncovered;
  body.layered = layers->number;
  body.looked_at = now;
  look_at(manager, body, layers->layers);
}

void keep_shown(double now) {
  std::erase_if(bodies, [](auto& entry) {
    Body& body = entry.second;
    if (std::exchange(body.shown, false)) {
      return false;
    }
    // A body may have left view or been destroyed. Only touch a live entity still wearing them.
    void* entity = props::entity::by_id(body.entity_id);
    if (entity && entity == entry.first) {
      take_off_all(binding::attachment_manager(entity), body);
    }
    return true;
  });
  writing.free_done();
  if (game_skins::room()) {
    const auto ready = std::find_if(made.begin(), made.end(), [](const auto& entry) {
      return entry.second.work.valid() && is_done(entry.second.work);
    });
    if (ready != made.end()) {
      take(ready->second);
    }
  }
  free_idle(now);
}

void reset() {
  bodies.clear();
  for (auto& [id, one] : made) {
    release(one);
  }
  made.clear();
  files.clear();
  parts::release(std::exchange(material_of_body, nullptr));
}

}  // namespace kcds::runtime::appearance::cut::bared_body
