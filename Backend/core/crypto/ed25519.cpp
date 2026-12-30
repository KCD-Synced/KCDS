#include "kcd2s/core/crypto/ed25519.hpp"

#include <algorithm>
#include <cstring>

#include "kcd2s/core/crypto/sha256.hpp"
#include "third_party/monocypher/monocypher.h"

namespace kcd2s::core::crypto {
namespace {

// FIPS 180-4 §4.2.3 SHA-512 round constants.
constexpr std::uint64_t kSha512Round[80] = {
    0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL, 0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL,
    0x3956c25bf348b538ULL, 0x59f111f1b605d019ULL, 0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL,
    0xd807aa98a3030242ULL, 0x12835b0145706fbeULL, 0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL,
    0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL, 0x9bdc06a725c71235ULL, 0xc19bf174cf692694ULL,
    0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL, 0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
    0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL, 0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL,
    0x983e5152ee66dfabULL, 0xa831c66d2db43210ULL, 0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL,
    0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL, 0x06ca6351e003826fULL, 0x142929670a0e6e70ULL,
    0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL, 0x4d2c6dfc5ac42aedULL, 0x53380d139d95b3dfULL,
    0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL, 0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
    0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL, 0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL,
    0xd192e819d6ef5218ULL, 0xd69906245565a910ULL, 0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL,
    0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL, 0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL,
    0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL, 0x5b9cca4f7763e373ULL, 0x682e6ff3d6b2b8a3ULL,
    0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL, 0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
    0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL, 0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL,
    0xca273eceea26619cULL, 0xd186b8c721c0c207ULL, 0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL,
    0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL, 0x113f9804bef90daeULL, 0x1b710b35131c471bULL,
    0x28db77f523047d84ULL, 0x32caab7b40c72493ULL, 0x3c9ebe0a15c9bebcULL, 0x431d67c49c100d4cULL,
    0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL, 0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL,
};

constexpr std::size_t kSha512BlockBytes = 128;

constexpr std::uint64_t rotr64(std::uint64_t value, int bits) {
  return (value >> bits) | (value << (64 - bits));
}

void hash_reduce_sha512(std::uint8_t out[32], const std::uint8_t* a, std::size_t a_size,
                        const std::uint8_t* b, std::size_t b_size, const std::uint8_t* c,
                        std::size_t c_size) {
  Sha512 ctx;
  if (a && a_size > 0) {
    ctx.update(a, a_size);
  }
  if (b && b_size > 0) {
    ctx.update(b, b_size);
  }
  if (c && c_size > 0) {
    ctx.update(c, c_size);
  }
  Sha512Digest digest = ctx.finish();
  crypto_eddsa_reduce(out, digest.data());
  crypto_wipe(digest.data(), digest.size());
}

}  // namespace

Sha512::Sha512()
    : state_{0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL, 0x3c6ef372fe94f82bULL,
             0xa54ff53a5f1d36f1ULL, 0x510e527fade682d1ULL, 0x9b05688c2b3e6c1fULL,
             0x1f83d9abfb41bd6bULL, 0x5be0cd19137e2179ULL} {
}

void Sha512::process(const std::uint8_t* block) {
  std::uint64_t w[80];
  for (int i = 0; i < 16; ++i) {
    w[i] = (std::uint64_t(block[8 * i]) << 56) | (std::uint64_t(block[8 * i + 1]) << 48) |
           (std::uint64_t(block[8 * i + 2]) << 40) | (std::uint64_t(block[8 * i + 3]) << 32) |
           (std::uint64_t(block[8 * i + 4]) << 24) | (std::uint64_t(block[8 * i + 5]) << 16) |
           (std::uint64_t(block[8 * i + 6]) << 8) | std::uint64_t(block[8 * i + 7]);
  }
  for (int i = 16; i < 80; ++i) {
    const std::uint64_t s0 = rotr64(w[i - 15], 1) ^ rotr64(w[i - 15], 8) ^ (w[i - 15] >> 7);
    const std::uint64_t s1 = rotr64(w[i - 2], 19) ^ rotr64(w[i - 2], 61) ^ (w[i - 2] >> 6);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  std::uint64_t a = state_[0];
  std::uint64_t b = state_[1];
  std::uint64_t c = state_[2];
  std::uint64_t d = state_[3];
  std::uint64_t e = state_[4];
  std::uint64_t f = state_[5];
  std::uint64_t g = state_[6];
  std::uint64_t h = state_[7];
  for (int i = 0; i < 80; ++i) {
    const std::uint64_t sum1 = rotr64(e, 14) ^ rotr64(e, 18) ^ rotr64(e, 41);
    const std::uint64_t ch = (e & f) ^ (~e & g);
    const std::uint64_t t1 = h + sum1 + ch + kSha512Round[i] + w[i];
    const std::uint64_t sum0 = rotr64(a, 28) ^ rotr64(a, 34) ^ rotr64(a, 39);
    const std::uint64_t maj = (a & b) ^ (a & c) ^ (b & c);
    const std::uint64_t t2 = sum0 + maj;
    h = g;
    g = f;
    f = e;
    e = d + t1;
    d = c;
    c = b;
    b = a;
    a = t1 + t2;
  }
  state_[0] += a;
  state_[1] += b;
  state_[2] += c;
  state_[3] += d;
  state_[4] += e;
  state_[5] += f;
  state_[6] += g;
  state_[7] += h;
  crypto_wipe(w, sizeof(w));
}

void Sha512::update(const std::uint8_t* data, std::size_t length) {
  const std::uint64_t prev = total_low_;
  total_low_ += static_cast<std::uint64_t>(length);
  if (total_low_ < prev) {
    ++total_high_;
  }
  while (length > 0) {
    const std::size_t take = std::min(length, kSha512BlockBytes - buffered_);
    std::memcpy(buffer_.data() + buffered_, data, take);
    buffered_ += take;
    data += take;
    length -= take;
    if (buffered_ == kSha512BlockBytes) {
      process(buffer_.data());
      buffered_ = 0;
    }
  }
}

Sha512Digest Sha512::finish() {
  const std::uint64_t bits_high = (total_high_ << 3) | (total_low_ >> 61);
  const std::uint64_t bits_low = total_low_ << 3;
  const std::uint8_t one = 0x80;
  const std::uint8_t zero = 0x00;
  update(&one, 1);
  while (buffered_ != kSha512BlockBytes - 16) {
    update(&zero, 1);
  }
  std::uint8_t length_be[16];
  for (int i = 0; i < 8; ++i) {
    length_be[i] = static_cast<std::uint8_t>(bits_high >> (56 - 8 * i));
    length_be[8 + i] = static_cast<std::uint8_t>(bits_low >> (56 - 8 * i));
  }
  update(length_be, sizeof(length_be));
  Sha512Digest digest{};
  for (int i = 0; i < 8; ++i) {
    for (int j = 0; j < 8; ++j) {
      digest[8 * i + j] = static_cast<std::uint8_t>(state_[i] >> (56 - 8 * j));
    }
  }
  return digest;
}

Sha512Digest sha512(const std::uint8_t* data, std::size_t length) {
  Sha512 hash;
  if (data && length > 0) {
    hash.update(data, length);
  }
  return hash.finish();
}

void ed25519_key_pair(Ed25519SecretKey& secret_key, Ed25519PublicKey& public_key,
                      const Ed25519Seed& seed) {
  Sha512Digest az = sha512(seed.data(), seed.size());
  std::uint8_t scalar[32];
  crypto_eddsa_trim_scalar(scalar, az.data());
  crypto_eddsa_scalarbase(public_key.data(), scalar);
  std::memcpy(secret_key.data(), seed.data(), 32);
  std::memcpy(secret_key.data() + 32, public_key.data(), 32);
  crypto_wipe(az.data(), az.size());
  crypto_wipe(scalar, sizeof(scalar));
}

Ed25519Signature ed25519_sign(const Ed25519SecretKey& secret_key, const std::uint8_t* message,
                              std::size_t message_size) {
  Sha512Digest az = sha512(secret_key.data(), 32);
  std::uint8_t scalar[32];
  crypto_eddsa_trim_scalar(scalar, az.data());

  std::uint8_t r[32];
  hash_reduce_sha512(r, az.data() + 32, 32, message, message_size, nullptr, 0);

  std::uint8_t R[32];
  crypto_eddsa_scalarbase(R, r);

  std::uint8_t hram[32];
  hash_reduce_sha512(hram, R, 32, secret_key.data() + 32, 32, message, message_size);

  Ed25519Signature sig{};
  std::memcpy(sig.data(), R, 32);
  crypto_eddsa_mul_add(sig.data() + 32, hram, scalar, r);

  crypto_wipe(az.data(), az.size());
  crypto_wipe(scalar, sizeof(scalar));
  crypto_wipe(r, sizeof(r));
  return sig;
}

bool ed25519_verify(const Ed25519Signature& signature, const Ed25519PublicKey& public_key,
                    const std::uint8_t* message, std::size_t message_size) {
  std::uint8_t hram[32];
  hash_reduce_sha512(hram, signature.data(), 32, public_key.data(), 32, message, message_size);
  return crypto_eddsa_check_equation(signature.data(), public_key.data(), hram) == 0;
}

void wipe_memory(void* ptr, std::size_t size) {
  crypto_wipe(ptr, size);
}

std::string base64url_encode(const std::uint8_t* data, std::size_t length) {
  static constexpr char kAlphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  std::string out;
  out.reserve((length * 4 + 2) / 3);
  std::size_t i = 0;
  while (i + 3 <= length) {
    const std::uint32_t v =
        (std::uint32_t(data[i]) << 16) | (std::uint32_t(data[i + 1]) << 8) | data[i + 2];
    out.push_back(kAlphabet[(v >> 18) & 63]);
    out.push_back(kAlphabet[(v >> 12) & 63]);
    out.push_back(kAlphabet[(v >> 6) & 63]);
    out.push_back(kAlphabet[v & 63]);
    i += 3;
  }
  const std::size_t rem = length - i;
  if (rem == 1) {
    const std::uint32_t v = std::uint32_t(data[i]) << 16;
    out.push_back(kAlphabet[(v >> 18) & 63]);
    out.push_back(kAlphabet[(v >> 12) & 63]);
  } else if (rem == 2) {
    const std::uint32_t v = (std::uint32_t(data[i]) << 16) | (std::uint32_t(data[i + 1]) << 8);
    out.push_back(kAlphabet[(v >> 18) & 63]);
    out.push_back(kAlphabet[(v >> 12) & 63]);
    out.push_back(kAlphabet[(v >> 6) & 63]);
  }
  return out;
}

std::string base64url_encode(std::string_view text) {
  return base64url_encode(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
}

std::optional<std::vector<std::uint8_t>> base64url_decode(std::string_view text) {
  if (text.size() % 4 == 1) {
    return std::nullopt;
  }
  auto decode_char = [](char c) -> int {
    if (c >= 'A' && c <= 'Z')
      return c - 'A';
    if (c >= 'a' && c <= 'z')
      return c - 'a' + 26;
    if (c >= '0' && c <= '9')
      return c - '0' + 52;
    if (c == '-')
      return 62;
    if (c == '_')
      return 63;
    return -1;
  };
  std::vector<std::uint8_t> out;
  out.reserve((text.size() * 3) / 4);
  std::size_t i = 0;
  while (i + 4 <= text.size()) {
    const int a = decode_char(text[i]);
    const int b = decode_char(text[i + 1]);
    const int c = decode_char(text[i + 2]);
    const int d = decode_char(text[i + 3]);
    if (a < 0 || b < 0 || c < 0 || d < 0) {
      return std::nullopt;
    }
    const std::uint32_t v = (std::uint32_t(a) << 18) | (std::uint32_t(b) << 12) |
                            (std::uint32_t(c) << 6) | std::uint32_t(d);
    out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<std::uint8_t>(v & 0xFF));
    i += 4;
  }
  const std::size_t rem = text.size() - i;
  if (rem == 2) {
    const int a = decode_char(text[i]);
    const int b = decode_char(text[i + 1]);
    if (a < 0 || b < 0 || (b & 0x0F) != 0) {
      return std::nullopt;
    }
    out.push_back(static_cast<std::uint8_t>((a << 2) | (b >> 4)));
  } else if (rem == 3) {
    const int a = decode_char(text[i]);
    const int b = decode_char(text[i + 1]);
    const int c = decode_char(text[i + 2]);
    if (a < 0 || b < 0 || c < 0 || (c & 0x03) != 0) {
      return std::nullopt;
    }
    out.push_back(static_cast<std::uint8_t>((a << 2) | (b >> 4)));
    out.push_back(static_cast<std::uint8_t>(((b & 0x0F) << 4) | (c >> 2)));
  }
  return out;
}

std::string hex_encode(const std::uint8_t* data, std::size_t length) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  out.reserve(length * 2);
  for (std::size_t i = 0; i < length; ++i) {
    out.push_back(kHex[data[i] >> 4]);
    out.push_back(kHex[data[i] & 0x0F]);
  }
  return out;
}

std::optional<std::vector<std::uint8_t>> hex_decode(std::string_view text) {
  if (text.size() % 2 != 0) {
    return std::nullopt;
  }
  auto nibble = [](char c) -> int {
    if (c >= '0' && c <= '9')
      return c - '0';
    if (c >= 'a' && c <= 'f')
      return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
      return c - 'A' + 10;
    return -1;
  };
  std::vector<std::uint8_t> out;
  out.reserve(text.size() / 2);
  for (std::size_t i = 0; i < text.size(); i += 2) {
    const int hi = nibble(text[i]);
    const int lo = nibble(text[i + 1]);
    if (hi < 0 || lo < 0) {
      return std::nullopt;
    }
    out.push_back(static_cast<std::uint8_t>((hi << 4) | lo));
  }
  return out;
}

std::string sha256_hex(std::string_view text) {
  const auto digest = sha256(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
  return hex_encode(digest.data(), digest.size());
}

}  // namespace kcd2s::core::crypto
