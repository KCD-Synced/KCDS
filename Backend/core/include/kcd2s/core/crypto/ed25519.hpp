#ifndef KCD2S_CORE_CRYPTO_ED25519_HPP
#define KCD2S_CORE_CRYPTO_ED25519_HPP

// Standard RFC 8032 Ed25519 (SHA-512 + Curve25519 via vendored Monocypher primitives) and
// canonical base64url / hex encoding helpers used for ServerLease, JoinPass, and server identity
// signatures across Master, server, and client.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kcd2s::core::crypto {

using Sha512Digest = std::array<std::uint8_t, 64>;
using Ed25519Seed = std::array<std::uint8_t, 32>;
using Ed25519PublicKey = std::array<std::uint8_t, 32>;
using Ed25519SecretKey = std::array<std::uint8_t, 64>;  // seed[0..31] || public_key[32..63]
using Ed25519Signature = std::array<std::uint8_t, 64>;

// Streaming FIPS 180-4 SHA-512.
class Sha512 {
 public:
  Sha512();
  void update(const std::uint8_t* data, std::size_t length);
  Sha512Digest finish();

 private:
  void process(const std::uint8_t* block);

  std::array<std::uint64_t, 8> state_;
  std::array<std::uint8_t, 128> buffer_{};
  std::size_t buffered_ = 0;
  std::uint64_t total_low_ = 0;
  std::uint64_t total_high_ = 0;
};

Sha512Digest sha512(const std::uint8_t* data, std::size_t length);

// RFC 8032 Ed25519 key derivation from a 32-byte seed. Does not erase `seed`.
void ed25519_key_pair(Ed25519SecretKey& secret_key, Ed25519PublicKey& public_key,
                      const Ed25519Seed& seed);

// RFC 8032 Ed25519 deterministic signature of `message` under `secret_key`.
Ed25519Signature ed25519_sign(const Ed25519SecretKey& secret_key, const std::uint8_t* message,
                              std::size_t message_size);

// RFC 8032 Ed25519 verification. Returns true iff `signature` is valid for `message` under
// `public_key`.
bool ed25519_verify(const Ed25519Signature& signature, const Ed25519PublicKey& public_key,
                    const std::uint8_t* message, std::size_t message_size);

// Securely zeroes sensitive memory.
void wipe_memory(void* ptr, std::size_t size);

// Unpadded URL-safe base64 (RFC 4648 §5). Decode enforces canonical encoding (no padding, no
// stray bits, exact round-trip).
std::string base64url_encode(const std::uint8_t* data, std::size_t length);
std::string base64url_encode(std::string_view text);
std::optional<std::vector<std::uint8_t>> base64url_decode(std::string_view text);

// Lowercase hex helpers.
std::string hex_encode(const std::uint8_t* data, std::size_t length);
std::optional<std::vector<std::uint8_t>> hex_decode(std::string_view text);

// SHA-256 of `text` as 64 lowercase hex characters.
std::string sha256_hex(std::string_view text);

}  // namespace kcd2s::core::crypto

#endif  // KCD2S_CORE_CRYPTO_ED25519_HPP
