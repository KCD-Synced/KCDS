#include "visibility.hpp"

#include <cstring>
#include <unordered_map>
#include <unordered_set>

namespace kcds::runtime::appearance::visibility {
namespace {

using SetInvisible = void(__fastcall*)(void* entity, bool invisible, bool recursive);
using IsInvisible = bool(__fastcall*)(void* entity);

constexpr std::size_t kSetInvisibleSlot = 65;
constexpr std::size_t kIsInvisibleSlot = 66;
constexpr std::size_t kChildren = 152;
// Deeper than anything attached to a body (a prop in a hand, an item on a belt).
constexpr int kMaxDepth = 4;
// More children than any body has; a longer list is not one.
constexpr std::size_t kMaxChildren = 256;

// IEntity GetCharacter(slot), the body's character in slot 0; ICharacterInstance
// GetIAttachmentManager; IAttachmentManager GetInterfaceByIndex (null past the end); IAttachment
// HideAttachment, IsAttachmentHidden and HideInShadow.
constexpr std::size_t kGetCharacter = 101;
constexpr int kCharacterSlot = 0;
constexpr std::size_t kAttachmentManager = 9;
constexpr std::size_t kAttachmentByIndex = 9;
constexpr std::size_t kHideAttachment = 17;
constexpr std::size_t kIsAttachmentHidden = 18;
constexpr std::size_t kHideInShadow = 21;
// A character carries far fewer attachments than this.
constexpr unsigned kMaxAttachments = 512;

// A body and the entities and attachments of it this module hid.
struct Body {
  void* entity = nullptr;
  std::unordered_set<void*> hidden;
  std::unordered_set<void*> hidden_attachments;
};

Body local_body;
std::unordered_map<std::uint32_t, Body> replicas;
std::unordered_map<std::uint32_t, Body> arriving;

template <class T>
T read(const void* object, std::size_t offset) {
  T value;
  std::memcpy(&value, static_cast<const std::uint8_t*>(object) + offset, sizeof(value));
  return value;
}

template <class Fn>
Fn slot(void* object, std::size_t index) {
  return reinterpret_cast<Fn>((*reinterpret_cast<void***>(object))[index]);
}

bool invisible(void* entity) {
  return slot<IsInvisible>(entity, kIsInvisibleSlot)(entity);
}

void set_invisible(void* entity, bool value) {
  slot<SetInvisible>(entity, kSetInvisibleSlot)(entity, value, false);
}

template <class Visit>
void each_child(void* entity, Visit visit) {
  void* const* list = read<void* const*>(entity, kChildren);
  if (!list) {
    return;
  }
  void* const* begin = static_cast<void* const*>(list[0]);
  void* const* end = static_cast<void* const*>(list[1]);
  if (!begin || end < begin || std::size_t(end - begin) > kMaxChildren) {
    return;
  }
  for (void* const* child = begin; child != end; ++child) {
    if (*child) {
      visit(*child);
    }
  }
}

void hide_tree(Body& body, void* entity, int depth) {
  if (!invisible(entity)) {
    set_invisible(entity, true);
    body.hidden.insert(entity);
  }
  if (depth < kMaxDepth) {
    each_child(entity, [&](void* child) { hide_tree(body, child, depth + 1); });
  }
}

void reveal_tree(Body& body, void* entity, int depth) {
  if (body.hidden.count(entity) && invisible(entity)) {
    set_invisible(entity, false);
  }
  if (depth < kMaxDepth) {
    each_child(entity, [&](void* child) { reveal_tree(body, child, depth + 1); });
  }
}

void keep(Body& body, void* entity, bool visible) {
  if (body.entity != entity) {
    // A new body: nothing of it is hidden yet, and the old one's entities may be gone.
    body = Body{};
    body.entity = entity;
  }
  if (!entity) {
    return;
  }
  if (!visible) {
    hide_tree(body, entity, 0);
  } else if (!body.hidden.empty()) {
    reveal_tree(body, entity, 0);
    body.hidden.clear();
  }
}

// The character's attachments: its skins (the body, head and clothes) and what is bound to its
// joints.
template <class Visit>
void each_attachment(void* entity, Visit visit) {
  using GetCharacter = void*(__fastcall*)(void*, int);
  using GetManager = void*(__fastcall*)(void*);
  using ByIndex = void*(__fastcall*)(void*, unsigned);
  void* character = slot<GetCharacter>(entity, kGetCharacter)(entity, kCharacterSlot);
  void* manager = character ? slot<GetManager>(character, kAttachmentManager)(character) : nullptr;
  if (!manager) {
    return;
  }
  for (unsigned index = 0; index < kMaxAttachments; ++index) {
    void* attachment = slot<ByIndex>(manager, kAttachmentByIndex)(manager, index);
    if (!attachment) {
      return;
    }
    visit(attachment);
  }
}

void hide_attachment(void* attachment, bool hidden) {
  using Hide = void(__fastcall*)(void*, std::uint32_t);
  slot<Hide>(attachment, kHideAttachment)(attachment, hidden ? 1 : 0);
  slot<Hide>(attachment, kHideInShadow)(attachment, hidden ? 1 : 0);
}

bool attachment_hidden(void* attachment) {
  using IsHidden = std::uint32_t(__fastcall*)(void*);
  return slot<IsHidden>(attachment, kIsAttachmentHidden)(attachment) != 0;
}

// Hides a body by its attachments and the entities attached to it, never by its own entity: an
// invisible entity's character is not animated, so the local player's movement, which comes from
// its animation, stopped while it was hidden. Kept every frame, so what is put on or attached
// later is hidden too.
void keep_animated(Body& body, void* entity, bool visible) {
  if (body.entity != entity) {
    body = Body{};
    body.entity = entity;
  }
  if (!entity) {
    return;
  }
  if (!visible) {
    each_attachment(entity, [&](void* attachment) {
      if (!attachment_hidden(attachment)) {
        hide_attachment(attachment, true);
        body.hidden_attachments.insert(attachment);
      }
    });
    each_child(entity, [&](void* child) { hide_tree(body, child, 1); });
    return;
  }
  if (!body.hidden_attachments.empty()) {
    // Only those still on the body are shown again (a new look rebuilt the others).
    each_attachment(entity, [&](void* attachment) {
      if (body.hidden_attachments.count(attachment)) {
        hide_attachment(attachment, false);
      }
    });
    body.hidden_attachments.clear();
  }
  if (!body.hidden.empty()) {
    each_child(entity, [&](void* child) { reveal_tree(body, child, 1); });
    body.hidden.clear();
  }
}

}  // namespace

void keep_local(void* entity, bool visible) {
  keep_animated(local_body, entity, visible);
}

void keep_arriving(std::uint32_t player, void* entity, bool drawn) {
  if (!drawn) {
    keep_animated(arriving[player], entity, false);
    return;
  }
  const auto found = arriving.find(player);
  if (found != arriving.end()) {
    keep_animated(found->second, entity, true);
    arriving.erase(found);
  }
}

void keep_replica(std::uint32_t player, void* entity, bool visible) {
  keep(replicas[player], entity, visible);
}

void forget(std::uint32_t player) {
  replicas.erase(player);
  arriving.erase(player);
}

}  // namespace kcds::runtime::appearance::visibility
