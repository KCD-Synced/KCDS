// RFC 8032 §7.1 Ed25519 test vectors, SHA-512, and canonical base64url tests.
#include "kcd2s/core/crypto/ed25519.hpp"

#include <cstring>

#include "kcd2s/testkit.hpp"

using namespace kcd2s::core::crypto;

namespace {

template <std::size_t N>
std::array<std::uint8_t, N> must_hex(std::string_view hex) {
  const auto bytes = hex_decode(hex);
  std::array<std::uint8_t, N> out{};
  if (bytes && bytes->size() == N) {
    std::memcpy(out.data(), bytes->data(), N);
  }
  return out;
}

}  // namespace

KCD2S_TEST(ed25519, sha512_matches_fips_vectors) {
  const auto empty = sha512(nullptr, 0);
  KCD2S_CHECK_EQ(hex_encode(empty.data(), empty.size()),
                 std::string("cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce"
                             "47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e"));

  const char abc[] = "abc";
  const auto abc_hash = sha512(reinterpret_cast<const std::uint8_t*>(abc), 3);
  KCD2S_CHECK_EQ(hex_encode(abc_hash.data(), abc_hash.size()),
                 std::string("ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
                             "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f"));
}

KCD2S_TEST(ed25519, rfc8032_test_vectors_sign_and_verify) {
  // RFC 8032 §7.1 TEST 1 (empty message)
  {
    const auto seed =
        must_hex<32>("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60");
    const auto expected_pk =
        must_hex<32>("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a");
    const auto expected_sig = must_hex<64>(
        "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e06522490155"
        "5fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b");

    Ed25519SecretKey sk{};
    Ed25519PublicKey pk{};
    ed25519_key_pair(sk, pk, seed);
    KCD2S_CHECK(pk == expected_pk);

    const auto sig = ed25519_sign(sk, nullptr, 0);
    KCD2S_CHECK(sig == expected_sig);
    KCD2S_CHECK(ed25519_verify(sig, pk, nullptr, 0));

    auto tampered = sig;
    tampered[0] ^= 0x01;
    KCD2S_CHECK(!ed25519_verify(tampered, pk, nullptr, 0));
  }

  // RFC 8032 §7.1 TEST 2 (1-byte message 0x72)
  {
    const auto seed =
        must_hex<32>("4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb");
    const auto expected_pk =
        must_hex<32>("3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c");
    const auto expected_sig = must_hex<64>(
        "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da"
        "085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00");
    const std::uint8_t msg[1] = {0x72};

    Ed25519SecretKey sk{};
    Ed25519PublicKey pk{};
    ed25519_key_pair(sk, pk, seed);
    KCD2S_CHECK(pk == expected_pk);

    const auto sig = ed25519_sign(sk, msg, 1);
    KCD2S_CHECK(sig == expected_sig);
    KCD2S_CHECK(ed25519_verify(sig, pk, msg, 1));
    const std::uint8_t wrong_msg[1] = {0x73};
    KCD2S_CHECK(!ed25519_verify(sig, pk, wrong_msg, 1));
  }

  // RFC 8032 §7.1 TEST 3 (2-byte message 0xaf82)
  {
    const auto seed =
        must_hex<32>("c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7");
    const auto expected_pk =
        must_hex<32>("fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025");
    const auto expected_sig = must_hex<64>(
        "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac"
        "18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a");
    const std::uint8_t msg[2] = {0xaf, 0x82};

    Ed25519SecretKey sk{};
    Ed25519PublicKey pk{};
    ed25519_key_pair(sk, pk, seed);
    KCD2S_CHECK(pk == expected_pk);
    const auto sig = ed25519_sign(sk, msg, 2);
    KCD2S_CHECK(sig == expected_sig);
    KCD2S_CHECK(ed25519_verify(sig, pk, msg, 2));
  }
}

KCD2S_TEST(ed25519, base64url_roundtrip_and_canonical_rejection) {
  for (std::string_view sample : {"", "f", "fo", "foo", "foob", "fooba", "foobar"}) {
    const std::string encoded = base64url_encode(sample);
    const auto decoded = base64url_decode(encoded);
    KCD2S_CHECK(decoded.has_value());
    if (decoded) {
      KCD2S_CHECK_EQ(std::string(decoded->begin(), decoded->end()), std::string(sample));
    }
  }
  // Padding and non-canonical trailing bits must be rejected.
  KCD2S_CHECK(!base64url_decode("Zm9v=").has_value());
  KCD2S_CHECK(!base64url_decode("a").has_value());
  KCD2S_CHECK(!base64url_decode("AB").has_value());  // non-zero low 4 bits
}
