#include "worn_skin.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../../core/log.hpp"
#include "../../core/natives.hpp"
#include "../../level/model_parts.hpp"
#include "../shape/shape_layers.hpp"
#include "../skin_binding.hpp"
#include "quiet_body.hpp"

namespace kcds::runtime::appearance::cut::worn {
namespace {

using game_client::slot;

namespace binding = skin_binding;
namespace parts = level::parts;

// IAttachment's state and the one it has once its skin has taken over its table of joints.
constexpr std::size_t kAttachmentState = 36;
constexpr std::uint8_t kTableTaken = 4;
constexpr std::size_t kSetFlags = 7;
constexpr std::size_t kGetFlags = 8;
constexpr std::size_t kClothAnimation = 27;
constexpr std::size_t kSkinInterface = 29;
constexpr std::size_t kSkinOf = 2;
constexpr std::size_t kShapesOf = 3;
constexpr std::size_t kSkinFile = 4;
constexpr std::size_t kSetWeight = 1;
constexpr std::size_t kMakeStates = 2;
constexpr std::size_t kForgetStates = 3;
constexpr std::uint32_t kBlendShapes = 0x40 | 0x80;
// More attachments than any body has.
constexpr std::uint32_t kMostAttachments = 512;
constexpr std::size_t kLongestPath = 512;

constexpr std::size_t kAttachmentName = 2;
constexpr const char* kNextPrefix = "kcds_next_";
constexpr int kMostFramesToReady = 30;
// What the names of all attachments of ours begin with.
constexpr const char* kOurPrefix = "kcds_";

using Get = void*(__fastcall*)(void* object);

// The skins being readied, by the attachment they are for.
struct Next {
  void* skin = nullptr;
  int frames = 0;
  void* manager = nullptr;
  std::string name;
  bool asked = true;
};
std::unordered_map<void*, Next> nexts;

// What is remembered of a body whose skins are swapped.
struct Swapped {
  unsigned count = 0;
  // The flags shapes needed and the game had not given, by attachment.
  std::unordered_map<void*, std::uint32_t> added_flags;
  // Its body was there since forget_gone().
  bool seen = true;
  // heed_dressing() is called for it, and ready() was since.
  bool heeded = false;
  bool asked = false;
  QuietBody quiet;
};
// By the body's attachment manager.
std::unordered_map<void*, Swapped> swapped;

void* skin_interface(void* attachment) {
  return attachment ? slot<Get>(attachment, kSkinInterface)(attachment) : nullptr;
}

void* skin_in(void* attachment) {
  void* skins = skin_interface(attachment);
  return skins ? slot<Get>(skins, kSkinOf)(skins) : nullptr;
}

void* shapes_in(void* attachment) {
  void* skins = skin_interface(attachment);
  return skins ? slot<Get>(skins, kShapesOf)(skins) : nullptr;
}

std::string plain(std::string path) {
  for (char& c : path) {
    c = c == '\\' ? '/' : char(std::tolower(static_cast<unsigned char>(c)));
  }
  return path;
}

std::string file_of(void* skin) {
  using File = const char*(__fastcall*)(void* skin);
  const char* path = skin ? slot<File>(skin, kSkinFile)(skin) : nullptr;
  return path ? plain(std::string(path, strnlen(path, kLongestPath))) : std::string();
}

std::string name_of(void* attachment) {
  using GetName = const char*(__fastcall*)(void* attachment);
  const char* name = slot<GetName>(attachment, kAttachmentName)(attachment);
  return name ? name : "";
}

std::string next_name(void* attachment) {
  return kNextPrefix + name_of(attachment);
}

// What the game does before it binds a skin when it dresses a body: the shapes' states of the skin
// before are forgotten, the new skin's made, and the attachment told to blend them.
void ready_shapes(void* attachment, void* skin,
                  std::unordered_map<void*, std::uint32_t>& added_flags) {
  void* states = shapes_in(attachment);
  if (!states && binding::cloth_attachment(attachment)) {
    using MakeAnimation = void(__fastcall*)(void* attachment, void* skin);
    slot<MakeAnimation>(attachment, kClothAnimation)(attachment, skin);
    states = shapes_in(attachment);
  }
  if (!states) {
    return;
  }
  using Forget = void(__fastcall*)(void* states);
  using Make = int(__fastcall*)(void* states, void* skin);
  slot<Forget>(states, kForgetStates)(states);
  const bool blends = slot<Make>(states, kMakeStates)(states, skin) > 0;
  using GetFlags = std::uint32_t(__fastcall*)(void* attachment);
  using SetFlags = void(__fastcall*)(void* attachment, std::uint32_t flags);
  const std::uint32_t flags = slot<GetFlags>(attachment, kGetFlags)(attachment);
  if (blends) {
    // What the attachment lacks for them, taken away again with the shapes.
    const std::uint32_t lacking = kBlendShapes & ~flags;
    if (lacking != 0) {
      added_flags[attachment] = lacking;
      slot<SetFlags>(attachment, kSetFlags)(attachment, flags | lacking);
    }
  } else if (const auto added = added_flags.find(attachment); added != added_flags.end()) {
    slot<SetFlags>(attachment, kSetFlags)(attachment, flags & ~added->second);
    added_flags.erase(added);
  }
}

void drop(void* manager, const std::string& name) {
  if (binding::named_attachment(manager, name.c_str())) {
    binding::remove(manager, name.c_str());
  }
}

template <typename Predicate>
void drop_if(Predicate should_drop) {
  // Removing an attachment can call back into us. Finish changing the map first.
  std::vector<Next> removed;
  std::erase_if(nexts, [&](auto& entry) {
    if (!should_drop(entry.second)) {
      return false;
    }
    removed.push_back(std::move(entry.second));
    return true;
  });
  for (const Next& next : removed) {
    drop(next.manager, next.name);
  }
}

// Whether the game puts clothes on the body or takes some off.
bool being_dressed(void* manager) {
  using GetState = std::uint8_t(__fastcall*)(void* attachment);
  for (std::uint32_t index = 0; index < kMostAttachments; ++index) {
    void* attachment = binding::attachment_at(manager, index);
    if (!attachment) {
      break;
    }
    if (!skin_interface(attachment) || !binding::bound_object(attachment) ||
        name_of(attachment).rfind(kOurPrefix, 0) == 0) {
      continue;
    }
    // Clearing a binding leaves an empty skin attachment in state zero.
    const auto state = slot<GetState>(attachment, kAttachmentState)(attachment);
    if ((state > 0 && state < kTableTaken) || binding::leaving(attachment)) {
      return true;
    }
  }
  return false;
}

}  // namespace

std::vector<Worn> skins(void* manager) {
  std::vector<Worn> found;
  for (std::uint32_t index = 0; index < kMostAttachments; ++index) {
    void* attachment = binding::attachment_at(manager, index);
    if (!attachment) {
      break;
    }
    void* object = binding::bound_object(attachment);
    if (!binding::skin_object(object) || binding::leaving(attachment)) {
      continue;
    }
    const std::string name = name_of(attachment);
    if (name.starts_with(kNextPrefix)) {
      continue;
    }
    Worn& worn = found.emplace_back(manager, attachment, object, file_of(skin_in(attachment)));
    worn.thing = is_thing(name, worn.path);
  }
  return found;
}

void* skin_of(const Worn& worn) {
  return skin_in(worn.attachment);
}

bool still_worn(void* manager, const Worn& worn) {
  if (!manager) {
    return false;
  }
  for (std::uint32_t index = 0; index < kMostAttachments; ++index) {
    void* attachment = binding::attachment_at(manager, index);
    if (!attachment) {
      break;
    }
    if (attachment == worn.attachment) {
      void* object = binding::bound_object(attachment);
      return object == worn.object && binding::skin_object(object) &&
             !binding::leaving(attachment) && file_of(skin_in(attachment)) == worn.path;
    }
  }
  return false;
}

bool is_model(const std::string& path, const std::string& model) {
  return shape::model_name(path) == plain(model);
}

void heed_dressing(void* manager) {
  if (!manager) {
    return;
  }
  Swapped& body = swapped[manager];
  body.seen = true;
  body.heeded = true;
  const bool asked = std::exchange(body.asked, false);
  const bool beside = std::any_of(nexts.begin(), nexts.end(), [manager](const auto& entry) {
    return entry.second.manager == manager;
  });
  const bool dressed = (asked || beside) && being_dressed(manager);
  body.quiet.frame(asked, dressed);
  if (!dressed) {
    return;
  }
  // The game makes one skeleton for every skin on the body, those beside its pieces too. The new
  // clothes do not fit one made with the skins of the old ones, and it takes them off for good.
  drop_if([manager](const Next& next) { return next.manager == manager; });
}

bool ready(const Worn& worn, void* skin) {
  Swapped& body = swapped[worn.manager];
  body.asked = true;
  if (body.heeded && !body.quiet.quiet()) {
    // On timeout let the caller swap directly without adding a skin while the game dresses it.
    return body.quiet.timed_out();
  }
  const std::string name = next_name(worn.attachment);
  Next& next = nexts[worn.attachment];
  // An attachment of another body can lie where one that is gone was.
  if (next.skin != skin || next.manager != worn.manager || next.name != name) {
    next = {skin, 0, worn.manager, name};
  }
  next.asked = true;
  if (next.frames > kMostFramesToReady) {
    return true;
  }
  ++next.frames;
  void* beside = binding::own_attachment(worn.manager, name.c_str());
  if (!beside) {
    return true;
  }
  if (skin_in(beside) != skin) {
    if (!binding::bind(beside, skin)) {
      // An empty one would keep the game from dressing the body.
      next.frames = kMostFramesToReady + 1;
      drop(worn.manager, name);
      return true;
    }
    binding::hide(beside);
  }
  return binding::drawable(worn.manager, beside);
}

void drop_unasked(void* manager) {
  if (const auto body = swapped.find(manager); body != swapped.end()) {
    body->second.seen = true;
    if (!body->second.added_flags.empty()) {
      std::unordered_set<void*> alive;
      for (std::uint32_t index = 0; index < kMostAttachments; ++index) {
        void* attachment = binding::attachment_at(manager, index);
        if (!attachment) {
          break;
        }
        alive.insert(attachment);
      }
      std::erase_if(body->second.added_flags,
                    [&](const auto& entry) { return !alive.contains(entry.first); });
    }
  }
  drop_if([manager](Next& next) {
    return next.manager == manager && !std::exchange(next.asked, false);
  });
}

bool swap(Worn& worn, void* skin, const std::string& path) {
  if (!skin || binding::leaving(worn.attachment)) {
    return false;
  }
  Swapped& body = swapped[worn.manager];
  ++body.count;
  // The game frees the object bound before with the references it holds.
  std::array<void*, binding::kLods> materials{};
  for (int lod = 0; lod < binding::kLods; ++lod) {
    materials[std::size_t(lod)] = binding::drawn_material(worn.object, lod);
    parts::hold(materials[std::size_t(lod)]);
  }
  binding::finish_pose(worn.manager);
  ready_shapes(worn.attachment, skin, body.added_flags);
  const bool bound = binding::bind(worn.attachment, skin, true);
  worn.object = binding::bound_object(worn.attachment);
  if (bound) {
    worn.path = plain(path);
    for (int lod = 0; lod < binding::kLods; ++lod) {
      // Our skins have one level of detail, which every level is then drawn with.
      void* material = materials[std::size_t(lod)] ? materials[std::size_t(lod)] : materials[0];
      if (material) {
        binding::replace_material(worn.object, lod, material);
      }
    }
  }
  for (void* material : materials) {
    parts::release(material);
  }
  // A skin on an attachment of ours is never drawn again when its table is taken over here. The
  // game takes it itself at once.
  const bool ours = name_of(worn.attachment).rfind(kOurPrefix, 0) == 0;
  if (bound && !ours && !binding::draw_now(worn.manager, worn.attachment)) {
    game_client::log("CUT %s: its new skin is drawn some frames late", worn.path.c_str());
  }
  if (auto next = nexts.extract(worn.attachment); !next.empty()) {
    // The skin has its table from here on, so the one beside may go.
    drop(next.mapped().manager, next.mapped().name);
  }
  return bound;
}

void blend_shapes_of(void* manager, void* attachment, void* skin) {
  if (!manager || !attachment || !skin) {
    return;
  }
  binding::finish_pose(manager);
  ready_shapes(attachment, skin, swapped[manager].added_flags);
}

void forget_attachment(void* manager, void* attachment) {
  if (!manager || !attachment) {
    return;
  }
  if (const auto body = swapped.find(manager); body != swapped.end()) {
    body->second.added_flags.erase(attachment);
  }
}

unsigned swaps(void* manager) {
  const auto body = swapped.find(manager);
  return body == swapped.end() ? 0 : body->second.count;
}

std::uint64_t state_of(void* manager) {
  // FNV-1a over the addresses.
  std::uint64_t state = 14695981039346656037ull;
  const auto add = [&](const void* address) {
    state = (state ^ reinterpret_cast<std::uintptr_t>(address)) * 1099511628211ull;
  };
  for (std::uint32_t index = 0; index < kMostAttachments; ++index) {
    void* attachment = binding::attachment_at(manager, index);
    if (!attachment) {
      break;
    }
    void* object = binding::bound_object(attachment);
    add(attachment);
    add(object);
    if (binding::skin_object(object)) {
      add(binding::leaving(attachment) ? nullptr : skin_in(attachment));
    }
  }
  return state;
}

bool simulated(const Worn& worn) {
  return binding::cloth_attachment(worn.attachment);
}

void set_weight(const Worn& worn, const std::string& shape, float weight) {
  set_weight(worn.attachment, shape, weight);
}

void set_weight(void* attachment, const std::string& shape, float weight) {
  void* skin = skin_in(attachment);
  void* states = shapes_in(attachment);
  if (!skin || !states) {
    return;
  }
  using SetWeight = void(__fastcall*)(void* states, void* skin, const char* name, float weight);
  slot<SetWeight>(states, kSetWeight)(states, skin, shape.c_str(), weight);
}

void forget_gone() {
  std::erase_if(swapped, [](auto& body) { return !std::exchange(body.second.seen, false); });
  std::erase_if(nexts, [](const auto& next) { return !swapped.contains(next.second.manager); });
}

void forget() {
  nexts.clear();
  swapped.clear();
}

}  // namespace kcds::runtime::appearance::cut::worn
