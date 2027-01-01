#include "skin_binding.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <vector>

#include "skin_buffers.hpp"

namespace kcds::runtime::appearance::skin_binding {
namespace {

// IEntity GetCharacter(slot): the body's character in slot 0.
constexpr std::size_t kEntityCharacter = 101;
// ICharacterInstance GetIAttachmentManager.
constexpr std::size_t kAttachmentManager = 9;
// IAttachmentManager CreateAttachment(name, type), GetInterfaceByName(name) and
// GetInterfaceByIndex(index); RemoveAttachmentByName(name).
constexpr std::size_t kCreateAttachment = 2;
constexpr std::size_t kRemoveAttachment = 4;
constexpr std::size_t kAttachmentByName = 8;
constexpr std::size_t kAttachmentByIndex = 9;
constexpr std::uint32_t kSkinAttachment = 2;
// IAttachment AddBinding(object, skin, flags), its attachment object, its skin interface and
// ClearBinding(flags).
constexpr std::size_t kAddBinding = 26;
constexpr std::size_t kBoundObject = 28;
constexpr std::size_t kSkinInterface = 29;
constexpr std::size_t kClearBinding = 30;
constexpr std::uint32_t kBindFlags = 2048;
// CAttachmentVCLOTH: takes note of the two skins it now has.
constexpr std::size_t kClothSkins = 43;
// Its simulation and that one's mark that it runs.
constexpr std::size_t kClothSimulation = 176;
constexpr std::size_t kSimulationRuns = 532;
// The task that moves its drawn skin, with the simulated points and normals at rest.
constexpr std::size_t kClothTask = 256;
constexpr std::size_t kTaskPoints = 32;
constexpr std::size_t kTaskNormals = 80;
// ICharacterManager LoadModelSKIN(out skin, path, flags).
constexpr std::size_t kLoadSkin = 6;
// CSkin lets go of a reference; loading gave one.
constexpr std::size_t kReleaseSkin = 1;
// A CSKINAttachment: 64 bytes, its attachment's skin interface at + 8; the material drawn for a
// level of detail and the replacement setter.
constexpr std::size_t kSkinObjectBytes = 64;
constexpr std::size_t kSkinObjectOwner = 8;
constexpr std::size_t kReplacements = 16;
constexpr std::size_t kDrawnMaterial = 14;
constexpr std::size_t kReplaceMaterial = 15;

// ISkin interface: the C_MaterialInstance it is drawn with, counted by references (slot 1 adds
// one).
constexpr std::size_t kSkinLook = 48;
constexpr std::size_t kLookAddRef = 1;
// The interface's setter of it, which lets go of the reference it is given, and how that begins
// (-1 for a byte that differs). Skins on simulated cloth have the same one.
constexpr std::size_t kSetSkinLook = 12;
constexpr std::array<int, 24> kSetSkinLookCode = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x83,
                                                  0xC1, 0x30, 0x48, 0x8B, 0xDA, 0xE8, -1,   -1,
                                                  -1,   -1,   0x48, 0x8B, 0x0B, 0x48, 0x85, 0xC9};
// CEntity GetProxy(0), the render node of its render proxy; the node's setter of the look, which
// lets go of the reference it is given.
constexpr std::size_t kEntityProxy = 74;
constexpr std::size_t kNodeSetLook = 22;

// The manager's character (its + 112) with its flags, of which these have the game bind skins
// another way; ICharacterInstance GetIDefaultSkeleton and IDefaultSkeleton's number.
constexpr std::size_t kManagerCharacter = 112;
// The character's CSkeletonAnim, which keeps its animation job; an attachment's manager.
constexpr std::size_t kCharacterAnimation = 0x110;
constexpr std::size_t kAttachmentOwner = 0x30;
constexpr std::size_t kCharacterFlags = 0xA84;
constexpr std::uint32_t kOtherBinding = 0x8000 | 0x10000;
constexpr std::size_t kDefaultSkeleton = 11;
constexpr std::size_t kSkeletonNumber = 21;
// IAttachment's state; the skin interface's test of the joints' table and its taking over.
constexpr std::size_t kAttachmentState = 36;
constexpr std::uint8_t kTableMade = 3;
constexpr std::uint8_t kLeaving = 6;
constexpr std::size_t kTableReady = 17;
constexpr std::size_t kTakeTable = 13;
constexpr std::size_t kHideAttachment = 17;
constexpr std::size_t kHideInShadow = 21;

Natives natives;

template <typename Fn>
Fn slot_of(void* object, std::size_t index) {
  return reinterpret_cast<Fn>((*static_cast<void***>(object))[index]);
}

template <typename T>
T& field_of(void* object, std::size_t offset) {
  return *reinterpret_cast<T*>(static_cast<std::uint8_t*>(object) + offset);
}

struct Vector3 {
  float x;
  float y;
  float z;
};

// An array as the game keeps it.
struct GameArray {
  const Vector3* begin;
  const Vector3* end;
  const Vector3* room;
};

constexpr std::size_t kMaxClothRestPoints = 65536;

std::vector<Vector3> copy_of(const GameArray& array) {
  if (!array.begin || !array.end || array.end < array.begin) {
    return {};
  }
  const auto count = static_cast<std::size_t>(array.end - array.begin);
  if (count > kMaxClothRestPoints) {
    return {};
  }
  return {array.begin, array.end};
}

GameArray view_of(const std::vector<Vector3>& values) {
  const Vector3* end = values.data() + values.size();
  return {values.data(), end, end};
}

// The simulated points and normals of a cloth at rest.
struct ClothRest {
  std::vector<Vector3> points;
  std::vector<Vector3> normals;
};

// What the attachment's task has of them, nothing before its simulation was started.
std::optional<ClothRest> cloth_rest(void* attachment) {
  void* task = field_of<void*>(attachment, kClothTask);
  if (!task || !natives.set_cloth_rest) {
    return std::nullopt;
  }
  ClothRest rest{copy_of(field_of<GameArray>(task, kTaskPoints)),
                 copy_of(field_of<GameArray>(task, kTaskNormals))};
  if (rest.points.empty() || rest.points.size() != rest.normals.size()) {
    return std::nullopt;
  }
  return rest;
}

// Gives the attachment's new task the rest of the one before; false when there is no task.
bool set_cloth_rest(void* attachment, const ClothRest& rest) {
  if (!field_of<void*>(attachment, kClothTask)) {
    return false;
  }
  const GameArray points = view_of(rest.points);
  const GameArray normals = view_of(rest.normals);
  using SetRest =
      void(__fastcall*)(void* attachment, const GameArray* points, const GameArray* normals);
  reinterpret_cast<SetRest>(natives.set_cloth_rest)(attachment, &points, &normals);
  return true;
}

// An attachment's skin interface, or null.
void* skins_of(void* attachment) {
  using Get = void*(__fastcall*)(void* object);
  return attachment ? slot_of<Get>(attachment, kSkinInterface)(attachment) : nullptr;
}

}  // namespace

void install(const Natives& given) {
  natives = given;
}

bool installed() {
  return natives.character_manager && natives.allocate && natives.skin_attachment &&
         natives.finish_pose;
}

void* attachment_manager(void* entity) {
  if (!entity) {
    return nullptr;
  }
  using GetCharacter = void*(__fastcall*)(void* entity, int slot);
  void* character = slot_of<GetCharacter>(entity, kEntityCharacter)(entity, 0);
  if (!character) {
    return nullptr;
  }
  using Get = void*(__fastcall*)(void* object);
  return slot_of<Get>(character, kAttachmentManager)(character);
}

void* named_attachment(void* manager, const char* name) {
  using ByName = void*(__fastcall*)(void* manager, const char* name);
  return slot_of<ByName>(manager, kAttachmentByName)(manager, name);
}

void* own_attachment(void* manager, const char* name) {
  void* attachment = named_attachment(manager, name);
  if (attachment) {
    return attachment;
  }
  using Create = void*(__fastcall*)(void* manager, const char* name, std::uint32_t type);
  return slot_of<Create>(manager, kCreateAttachment)(manager, name, kSkinAttachment);
}

void* attachment_at(void* manager, std::uint32_t index) {
  using ByIndex = void*(__fastcall*)(void* manager, std::uint32_t index);
  return slot_of<ByIndex>(manager, kAttachmentByIndex)(manager, index);
}

void* bound_object(void* attachment) {
  using Get = void*(__fastcall*)(void* attachment);
  return slot_of<Get>(attachment, kBoundObject)(attachment);
}

bool skin_object(void* object) {
  return object && natives.skin_object_table &&
         *static_cast<void**>(object) == natives.skin_object_table;
}

void* load_skin(const std::string& path) {
  void* manager = natives.character_manager ? *natives.character_manager : nullptr;
  if (!manager) {
    return nullptr;
  }
  void* skin = nullptr;
  using LoadSkin =
      void**(__fastcall*)(void* manager, void** out, const char* path, std::uint32_t flags);
  slot_of<LoadSkin>(manager, kLoadSkin)(manager, &skin, path.c_str(), 0);
  return skin;
}

std::shared_ptr<void> hold_skin(const std::string& path) {
  // Made after every object of this library that can hold a skin, so it goes before them: what
  // they still hold when the game ends is left alone.
  static bool ending = false;
  static const struct Ending {
    ~Ending() {
      ending = true;
    }
  } watch;
  void* skin = load_skin(path);
  if (!skin) {
    return nullptr;
  }
  return {skin, [](void* held) {
            using Release = void(__fastcall*)(void* skin);
            if (!ending) {
              slot_of<Release>(held, kReleaseSkin)(held);
            }
          }};
}

bool cloth_attachment(void* attachment) {
  return attachment && natives.cloth_attachment_table &&
         *static_cast<void**>(attachment) == natives.cloth_attachment_table;
}

void finish_pose(void* manager) {
  auto* character = manager ? field_of<std::uint8_t*>(manager, kManagerCharacter) : nullptr;
  if (character && natives.finish_pose) {
    using Finish = void(__fastcall*)(void* animation);
    reinterpret_cast<Finish>(natives.finish_pose)(character + kCharacterAnimation);
  }
}

bool bind(void* attachment, void* skin, bool cloth_goes_on) {
  // AddBinding on one that leaves throws while it holds the body's lock.
  if (!installed() || !attachment || leaving(attachment)) {
    return false;
  }
  finish_pose(field_of<void*>(attachment, kAttachmentOwner));
  using Allocate = void*(__fastcall*)(std::size_t size);
  void* memory = reinterpret_cast<Allocate>(natives.allocate)(kSkinObjectBytes);
  if (!memory) {
    return false;
  }
  using Construct = void*(__fastcall*)(void* memory);
  void* object = reinterpret_cast<Construct>(natives.skin_attachment)(memory);
  using Get = void*(__fastcall*)(void* attachment);
  void* owner = slot_of<Get>(attachment, kSkinInterface)(attachment);
  if (owner) {
    using AddRef = void(__fastcall*)(void* owner);
    slot_of<AddRef>(owner, 0)(owner);
  }
  *reinterpret_cast<void**>(static_cast<std::uint8_t*>(object) + kSkinObjectOwner) = owner;
  void* simulation = cloth_goes_on && cloth_attachment(attachment)
                         ? field_of<void*>(attachment, kClothSimulation)
                         : nullptr;
  std::optional<ClothRest> rest;
  if (simulation && field_of<std::uint8_t>(simulation, kSimulationRuns) != 0) {
    rest = cloth_rest(attachment);
  }
  if (rest) {
    field_of<std::uint8_t>(simulation, kSimulationRuns) = 0;
  }
  using AddBinding =
      std::uint32_t(__fastcall*)(void* attachment, void* object, void* skin, std::uint32_t flags);
  const bool bound =
      slot_of<AddBinding>(attachment, kAddBinding)(attachment, object, skin, kBindFlags) != 0;
  if (rest && (!bound || set_cloth_rest(attachment, *rest))) {
    field_of<std::uint8_t>(simulation, kSimulationRuns) = 1;
  }
  if (bound) {
    skin_buffers::skin_changed(attachment);
  }
  if (bound && cloth_attachment(attachment)) {
    using Note = void(__fastcall*)(void* attachment);
    slot_of<Note>(attachment, kClothSkins)(attachment);
  }
  return bound;
}

bool drawable(void* manager, void* attachment) {
  if (!manager || !attachment) {
    return false;
  }
  using Get = void*(__fastcall*)(void* object);
  auto* character =
      *reinterpret_cast<std::uint8_t**>(static_cast<std::uint8_t*>(manager) + kManagerCharacter);
  void* skins = slot_of<Get>(attachment, kSkinInterface)(attachment);
  if (!character || !skins ||
      (*reinterpret_cast<std::uint32_t*>(character + kCharacterFlags) & kOtherBinding) != 0) {
    return false;
  }
  void* skeleton = slot_of<Get>(character, kDefaultSkeleton)(character);
  if (!skeleton) {
    return false;
  }
  using GetNumber = std::uint32_t(__fastcall*)(void* skeleton);
  using TableReady = bool(__fastcall*)(void* skins, const std::uint32_t* skeleton);
  const std::uint32_t number = slot_of<GetNumber>(skeleton, kSkeletonNumber)(skeleton);
  return slot_of<TableReady>(skins, kTableReady)(skins, &number);
}

bool draw_now(void* manager, void* attachment) {
  using Get = void*(__fastcall*)(void* object);
  using GetState = std::uint8_t(__fastcall*)(void* attachment);
  using TakeTable = void(__fastcall*)(void* skins);
  if (!drawable(manager, attachment) ||
      slot_of<GetState>(attachment, kAttachmentState)(attachment) != kTableMade) {
    return false;
  }
  void* skins = slot_of<Get>(attachment, kSkinInterface)(attachment);
  slot_of<TakeTable>(skins, kTakeTable)(skins);
  return true;
}

void hide(void* attachment) {
  using Hide = void(__fastcall*)(void* attachment, std::uint32_t hidden);
  slot_of<Hide>(attachment, kHideAttachment)(attachment, 1);
  slot_of<Hide>(attachment, kHideInShadow)(attachment, 1);
}

void clear(void* attachment) {
  finish_pose(field_of<void*>(attachment, kAttachmentOwner));
  using ClearBinding = void(__fastcall*)(void* attachment, std::uint32_t flags);
  slot_of<ClearBinding>(attachment, kClearBinding)(attachment, 0);
}

void remove(void* manager, const char* name) {
  finish_pose(manager);
  using Remove = std::int32_t(__fastcall*)(void* manager, const char* name);
  slot_of<Remove>(manager, kRemoveAttachment)(manager, name);
}

bool leaving(void* attachment) {
  if (!attachment) {
    return true;
  }
  using GetState = std::uint8_t(__fastcall*)(void* attachment);
  return slot_of<GetState>(attachment, kAttachmentState)(attachment) >= kLeaving;
}

void* drawn_material(void* object, int lod) {
  if (!skin_object(object) || lod < 0 || lod >= kLods) {
    return nullptr;
  }
  using Get = void*(__fastcall*)(void* object, std::uint32_t lod);
  return slot_of<Get>(object, kDrawnMaterial)(object, std::uint32_t(lod));
}

void* replacement(void* object, int lod) {
  if (!skin_object(object) || lod < 0 || lod >= kLods) {
    return nullptr;
  }
  return *reinterpret_cast<void**>(static_cast<std::uint8_t*>(object) + kReplacements +
                                   std::size_t(lod) * sizeof(void*));
}

void replace_material(void* object, int lod, void* material) {
  if (!skin_object(object) || lod < 0 || lod >= kLods) {
    return;
  }
  using Set = void(__fastcall*)(void* object, void* material, std::uint32_t lod);
  slot_of<Set>(object, kReplaceMaterial)(object, material, std::uint32_t(lod));
}

bool dye_like(void* entity, void* attachment) {
  if (!entity || !attachment || !natives.own_look) {
    return false;
  }
  void* skins = skins_of(attachment);
  if (!skins) {
    return false;
  }
  void* look = field_of<void*>(skins, kSkinLook);
  using GetProxy = void*(__fastcall*)(void* entity, int type);
  void* node = look ? slot_of<GetProxy>(entity, kEntityProxy)(entity, 0) : nullptr;
  using SetLook = void(__fastcall*)(void* node, void** look);
  if (!node || slot_of<const void*>(node, kNodeSetLook) != natives.own_look) {
    return false;
  }
  using AddRef = void(__fastcall*)(void* look);
  slot_of<AddRef>(look, kLookAddRef)(look);
  slot_of<SetLook>(node, kNodeSetLook)(node, &look);
  return true;
}

bool dye_skin_like(void* attachment, void* as) {
  void* skins = skins_of(attachment);
  void* others = skins_of(as);
  void* look = others ? field_of<void*>(others, kSkinLook) : nullptr;
  if (!skins || !look) {
    return false;
  }
  if (field_of<void*>(skins, kSkinLook) == look) {
    return true;
  }
  const auto* code = slot_of<const std::uint8_t*>(skins, kSetSkinLook);
  if (!std::equal(kSetSkinLookCode.begin(), kSetSkinLookCode.end(), code,
                  [](int known, std::uint8_t byte) { return known < 0 || known == int(byte); })) {
    return false;
  }
  using AddRef = void(__fastcall*)(void* look);
  slot_of<AddRef>(look, kLookAddRef)(look);
  using SetLook = void(__fastcall*)(void* skins, void** look);
  slot_of<SetLook>(skins, kSetSkinLook)(skins, &look);
  return true;
}

}  // namespace kcds::runtime::appearance::skin_binding
