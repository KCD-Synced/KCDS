// Zero-copy NPC state decoding and revision-keyed cache for NPC replicas.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "../../../Backend/integration/local/animation.hpp"
#include "kcd2s/core/bits.hpp"
#include "kcd2s/core/ids.hpp"
#include "kcd2s/integration/chat.hpp"
#include "kcd2s/integration/horse.hpp"
#include "kcd2s/integration/npc.hpp"

namespace kcds::runtime::npcs {

// Decodes an encoded NPC_STATE payload directly from a byte buffer without copying into a
// temporary vector.
inline bool decode_npc_state_bytes(const std::uint8_t* bytes, std::size_t size,
                                   kcd2s::integration::NpcState& out) {
  namespace integration = kcd2s::integration;
  namespace core = kcd2s::core;
  if (!bytes || size < 2) {
    return false;
  }
  const std::size_t length = std::size_t(bytes[size - 2]) | (std::size_t(bytes[size - 1]) << 8);
  if (length > integration::kNpcHandsMax || length + 2 > size) {
    return false;
  }
  const std::size_t body_end = size - 2 - length;
  core::BitReader r(bytes, body_end);
  if (r.read_bits(32) != integration::kNpcStateMagic) {
    return false;
  }
  integration::NpcState decoded;
  decoded.revision = std::uint32_t(r.read_bits(32));
  decoded.epoch = std::uint32_t(r.read_bits(32));
  decoded.source = std::uint32_t(r.read_bits(32));
  decoded.npc = std::uint32_t(r.read_bits(32));
  decoded.sequence = r.read_bits(64);
  decoded.position = integration::horse_vec(r);
  decoded.rotation = integration::horse_quat(r);
  decoded.velocity = integration::horse_vec(r);
  decoded.motion_rotation = integration::horse_quat(r);
  decoded.motion_type = std::uint32_t(r.read_bits(8));
  decoded.motion_flags = std::uint32_t(r.read_bits(8));
  const auto valid = r.read_bits(8);
  decoded.motion_valid = valid == 1;
  decoded.mask = std::uint32_t(r.read_bits(32));
  for (auto& f : decoded.params) {
    f = integration::horse_float(r);
  }
  if (valid > 1 || !integration::chat_string(r, decoded.animations, 1220) || r.overrun() ||
      r.bits_remaining() != 0 || !integration::valid_body_state(decoded, decoded.npc)) {
    return false;
  }
  decoded.hands.assign(reinterpret_cast<const char*>(bytes + body_end), length);
  if (!integration::valid_npc_hands(decoded.hands)) {
    return false;
  }
  out = std::move(decoded);
  return true;
}

// Per-replica cache of the latest decoded NpcState and AnimationState, keyed by the entity's
// replication revision along with the expected world revision, epoch and simulator id.
struct NpcStateCache {
  bool populated = false;
  std::uint64_t entity_revision = 0;
  std::uint32_t requested_revision = 0;
  std::uint32_t epoch = 0;
  kcd2s::core::EntityId simulator = 0;
  bool valid = false;
  kcd2s::integration::NpcState state{};
  kcd2s::local::AnimationState animations{};

  // Returns true when the cached state is valid for the supplied keys and payload. Re-decodes
  // immediately whenever the entity revision or authority tuple changes.
  bool update(std::uint64_t rev, std::uint32_t req_rev, std::uint32_t ep, kcd2s::core::EntityId sim,
              std::string_view raw) {
    if (populated && entity_revision == rev && requested_revision == req_rev && epoch == ep &&
        simulator == sim) {
      return valid;
    }
    populated = true;
    entity_revision = rev;
    requested_revision = req_rev;
    epoch = ep;
    simulator = sim;
    valid = false;
    state = {};
    animations = {};
    if (raw.empty()) {
      return false;
    }
    kcd2s::integration::NpcState decoded;
    if (!decode_npc_state_bytes(reinterpret_cast<const std::uint8_t*>(raw.data()), raw.size(),
                                decoded)) {
      return false;
    }
    if (decoded.epoch != ep || decoded.source != sim || decoded.revision != req_rev) {
      return false;
    }
    const auto clips = kcd2s::local::decode_animation(decoded.animations);
    if (!clips) {
      return false;
    }
    state = std::move(decoded);
    animations = *clips;
    valid = true;
    return true;
  }

  void clear() {
    *this = {};
  }
};

}  // namespace kcds::runtime::npcs
