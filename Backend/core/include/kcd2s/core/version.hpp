#ifndef KCD2S_CORE_VERSION_HPP
#define KCD2S_CORE_VERSION_HPP

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

// The build's handshake key, injected by CMake: SHA-256 of the release build secret
// and the wire label (KCD2S_BUILD_SALT), derived at configure time. Only these 32 bytes are
// compiled in, never the secret or the label, and SHA-256 does not run backwards, so the salt
// cannot be worked out from a binary. A client and a server interoperate only when built with the
// same key: the handshake's CHALLENGE_RESPONSE carries an HMAC under it (transport/handshake.hpp).
//
// KCDS_BUILD_FINGERPRINT (32 bits of a hash of the key) travels in CONNECT_REQUEST so a client of
// another build is turned away early; it reveals nothing about the key. The fallbacks keep a lone
// translation unit (a test not linking kcd2s::flags) compiling; CMake always sets both.
#ifndef KCDS_HANDSHAKE_KEY
#define KCDS_HANDSHAKE_KEY                                                                        \
  0x6b, 0x63, 0x64, 0x73, 0x2d, 0x64, 0x65, 0x76, 0x2d, 0x6b, 0x65, 0x79, 0x00, 0x00, 0x00, 0x00, \
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,   \
      0x00
#endif
#ifndef KCDS_BUILD_FINGERPRINT
#define KCDS_BUILD_FINGERPRINT 0x6b636473u
#endif
#ifndef KCDS_RELEASE_BUILD
#define KCDS_RELEASE_BUILD 0
#endif
#ifndef KCDS_PINNED_MASTER_URL
#define KCDS_PINNED_MASTER_URL "https://master.kcdsynced.com"
#endif
#ifndef KCDS_MASTER_PUBKEY_K1_BYTES
#define KCDS_MASTER_PUBKEY_K1_BYTES                                                               \
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,   \
      0x00
#endif
#ifndef KCDS_MASTER_PUBKEY_K2_BYTES
#define KCDS_MASTER_PUBKEY_K2_BYTES                                                               \
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,   \
      0x00
#endif

namespace kcd2s::core {

// Returns the KCD2-Synced core library version string.
const char* version();

// The build's 32-byte handshake key.
inline constexpr std::array<std::uint8_t, 32> kHandshakeKey = {KCDS_HANDSHAKE_KEY};
inline const std::array<std::uint8_t, 32>& handshake_key() {
  return kHandshakeKey;
}

// The build fingerprint carried in the KSTP CONNECT_REQUEST: the server turns away a client whose
// fingerprint is not its own build's. A quick compatibility gate; the HMAC proof is the real check.
constexpr std::uint32_t kBuildFingerprint = KCDS_BUILD_FINGERPRINT;
constexpr std::uint32_t build_fingerprint() {
  return kBuildFingerprint;
}

// Official Master URL pinned in release builds.
inline constexpr const char* kPinnedMasterUrl = KCDS_PINNED_MASTER_URL;

// True in published release builds (KCDS_RELEASE_BUILD=ON).
inline constexpr bool kReleaseBuild = (KCDS_RELEASE_BUILD != 0);

// Strict Master URL and key pinning: enforced in release builds unless explicitly built with
// KCDS_DEV_BUILD.
inline constexpr bool kPinMasterStrict =
#if defined(KCDS_RELEASE_BUILD) && KCDS_RELEASE_BUILD && !defined(KCDS_DEV_BUILD)
    true;
#else
    false;
#endif

struct PinnedMasterKey {
  std::string_view kid;
  std::array<std::uint8_t, 32> ed25519{};

  constexpr bool active() const {
    for (std::uint8_t b : ed25519) {
      if (b != 0) {
        return true;
      }
    }
    return false;
  }
};

// Dual pinned Master Ed25519 root public keys: k1 (active) and k2 (standby rotation slot).
inline constexpr std::array<PinnedMasterKey, 2> kPinnedMasterKeys = {{
    {"k1", {KCDS_MASTER_PUBKEY_K1_BYTES}},
    {"k2", {KCDS_MASTER_PUBKEY_K2_BYTES}},
}};

inline std::vector<PinnedMasterKey> pinned_master_keys() {
  std::vector<PinnedMasterKey> out;
  for (const auto& key : kPinnedMasterKeys) {
    if (key.active()) {
      out.push_back(key);
    }
  }
  return out;
}

inline bool has_pinned_master_key() {
  return std::any_of(kPinnedMasterKeys.begin(), kPinnedMasterKeys.end(),
                     [](const PinnedMasterKey& k) { return k.active(); });
}

inline std::optional<std::array<std::uint8_t, 32>> find_master_key(
    const std::vector<PinnedMasterKey>& keys, std::string_view kid) {
  for (const auto& key : keys) {
    if (key.active() && key.kid == kid) {
      return key.ed25519;
    }
  }
  return std::nullopt;
}

}  // namespace kcd2s::core

#endif  // KCD2S_CORE_VERSION_HPP
