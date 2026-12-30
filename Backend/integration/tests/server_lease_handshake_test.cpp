// Mutual SERVER_LEASE handshake, dual Master keys (k1/k2), server ban shutdown, and compiled C++
// LicenceVerifier (blocking forged/missing JoinPass BEFORE Node IPC even if scripts approve).
#include "../local/runtime.hpp"
#include "../local/licence_verifier.hpp"
#include "../local/master/server_identity.hpp"
#include "kcd2s/core/crypto/ed25519.hpp"
#include "kcd2s/testkit.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace kcd2s::local;
namespace crypto = kcd2s::core::crypto;
namespace transport = kcd2s::transport;

struct MasterSigner {
  std::string kid;
  crypto::Ed25519SecretKey sk{};
  crypto::Ed25519PublicKey pk{};

  static MasterSigner make(std::string kid_name, std::uint8_t seed_byte) {
    MasterSigner m;
    m.kid = std::move(kid_name);
    crypto::Ed25519Seed seed{};
    seed.fill(seed_byte);
    crypto::ed25519_key_pair(m.sk, m.pk, seed);
    return m;
  }

  kcd2s::core::PinnedMasterKey pinned() const {
    return kcd2s::core::PinnedMasterKey{kid, pk};
  }

  transport::MasterSignedLease sign_lease(const std::string& server_id,
                                          const std::string& server_pub_b64, const std::string& ip,
                                          std::uint16_t port, std::int64_t iat,
                                          std::int64_t exp) const {
    const std::string payload_json = "{\"v\":2,\"kid\":\"" + kid + "\",\"sid\":\"" + server_id +
                                     "\",\"spk\":\"" + server_pub_b64 + "\",\"ip\":\"" + ip +
                                     "\",\"port\":" + std::to_string(port) +
                                     ",\"hh\":\"hosthash123\",\"iat\":" + std::to_string(iat) +
                                     ",\"exp\":" + std::to_string(exp) + "}";
    transport::MasterSignedLease lease;
    lease.version = 2;
    lease.kid = kid;
    lease.payload_b64 = crypto::base64url_encode(payload_json);
    const std::string sign_input = "kcds-srv-lease-v2\n" + lease.payload_b64;
    lease.master_sig = crypto::ed25519_sign(
        sk, reinterpret_cast<const std::uint8_t*>(sign_input.data()), sign_input.size());
    return lease;
  }

  std::string sign_join_pass(int version, const std::string& store, const std::string& account,
                             const std::string& server, const std::string& srv_pub_b64,
                             const std::string& binding, const std::string& nonce_str,
                             std::int64_t iat, std::int64_t exp,
                             const std::string& strength = "licence",
                             const std::string& discord = "") const {
    std::string json = "{\"v\":" + std::to_string(version) + ",\"kid\":\"" + kid +
                       "\",\"store\":\"" + store + "\",\"account\":\"" + account +
                       "\",\"server\":\"" + server + "\"";
    if (!srv_pub_b64.empty()) {
      json += ",\"srv\":\"" + srv_pub_b64 + "\"";
    }
    if (!discord.empty()) {
      json += ",\"discord\":\"" + discord + "\"";
    }
    json += ",\"iat\":" + std::to_string(iat) + ",\"exp\":" + std::to_string(exp) +
            ",\"nonce\":\"" + nonce_str + "\",\"binding\":\"" + binding + "\",\"strength\":\"" +
            strength + "\"}";
    const std::string encoded = crypto::base64url_encode(json);
    const auto sig = crypto::ed25519_sign(sk, reinterpret_cast<const std::uint8_t*>(encoded.data()),
                                          encoded.size());
    return encoded + "." + crypto::base64url_encode(sig.data(), sig.size());
  }
};

void tick_both(Host& host, Client& client, double seconds) {
  const double end = clock_seconds() + seconds;
  while (clock_seconds() < end) {
    host.tick(clock_seconds());
    client.tick(clock_seconds());
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
}

}  // namespace

KCD2S_TEST(server_lease_handshake, valid_mutual_handshake_passes_and_binds_licence_request) {
  Winsock winsock;
  const std::int64_t kNow = 1800000000;
  const auto master_k1 = MasterSigner::make("k1", 0x11);
  const auto master_k2 = MasterSigner::make("k2", 0x22);
  const std::vector<kcd2s::core::PinnedMasterKey> keys = {master_k1.pinned(), master_k2.pinned()};

  crypto::Ed25519Seed srv_seed{};
  srv_seed.fill(0x5A);
  const auto identity = master::ServerIdentity::from_seed(srv_seed);

  Host host("127.0.0.1", 0);
  const std::uint16_t port = host.port();
  // Lease issued with IPv4-mapped IPv6 to verify normalization against plain IPv4 remote peer.
  const auto lease = master_k2.sign_lease("srv-eu-1", identity.public_key_b64url(),
                                          "::ffff:203.0.113.10", port, kNow - 10, kNow + 900);
  host.set_server_identity(identity);
  host.set_server_lease(lease, "srv-eu-1");
  host.enable_native_licence_verifier(keys, identity.public_key_b64url(), true);
  host.set_licence_clock([kNow] { return kNow; });

  Client client("127.0.0.1", port);
  client.configure_server_lease_verification("203.0.113.10", port, keys, [kNow] { return kNow; });

  std::string observed_spk;
  std::string observed_sid;
  client.set_licence_request_provider([&](const Client::LicenceRequest& req) {
    observed_spk = req.server_pub_key;
    observed_sid = req.server_id;
    const std::string pass = master_k1.sign_join_pass(
        2, "steam", "76561198000000042", "srv-eu-1", req.server_pub_key,
        transport::licence_binding(req.nonce), "nonce_valid_000001", kNow - 5, kNow + 180);
    return Client::LicenceProof{pass, 120.0};
  });

  tick_both(host, client, 0.4);
  KCD2S_CHECK(client.established());
  KCD2S_CHECK_EQ(host.member_count(), std::size_t{1});
  KCD2S_CHECK_EQ(observed_spk, identity.public_key_b64url());
  KCD2S_CHECK_EQ(observed_sid, std::string("srv-eu-1"));
}

KCD2S_TEST(server_lease_handshake, forged_expired_mismatched_and_wrong_key_leases_rejected) {
  Winsock winsock;
  const std::int64_t kNow = 1800000000;
  const auto master = MasterSigner::make("k1", 0x31);
  const auto forger = MasterSigner::make("k1", 0x99);
  const std::vector<kcd2s::core::PinnedMasterKey> keys = {master.pinned()};

  crypto::Ed25519Seed srv_seed{};
  srv_seed.fill(0x41);
  const auto identity = master::ServerIdentity::from_seed(srv_seed);
  crypto::Ed25519Seed wrong_srv_seed{};
  wrong_srv_seed.fill(0x42);
  const auto wrong_identity = master::ServerIdentity::from_seed(wrong_srv_seed);

  // 1. Forged Master signature
  {
    Host host("127.0.0.1", 0);
    const auto forged_lease = forger.sign_lease("srv-1", identity.public_key_b64url(),
                                                "203.0.113.10", host.port(), kNow - 10, kNow + 900);
    host.set_server_identity(identity);
    host.set_server_lease(forged_lease, "srv-1");
    Client client("127.0.0.1", host.port());
    client.configure_server_lease_verification("203.0.113.10", host.port(), keys,
                                               [kNow] { return kNow; });
    tick_both(host, client, 0.25);
    KCD2S_CHECK(!client.established());
    KCD2S_CHECK(client.last_refusal() == transport::RefusalReason::ServerBanned);
  }

  // 2. Expired lease
  {
    Host host("127.0.0.1", 0);
    const auto expired_lease = master.sign_lease(
        "srv-1", identity.public_key_b64url(), "203.0.113.10", host.port(), kNow - 1000, kNow - 1);
    host.set_server_identity(identity);
    host.set_server_lease(expired_lease, "srv-1");
    Client client("127.0.0.1", host.port());
    client.configure_server_lease_verification("203.0.113.10", host.port(), keys,
                                               [kNow] { return kNow; });
    tick_both(host, client, 0.25);
    KCD2S_CHECK(!client.established());
    KCD2S_CHECK(client.last_refusal() == transport::RefusalReason::ServerBanned);
  }

  // 3. IP/port mismatch
  {
    Host host("127.0.0.1", 0);
    const auto wrong_ip_lease = master.sign_lease(
        "srv-1", identity.public_key_b64url(), "198.51.100.77", host.port(), kNow - 10, kNow + 900);
    host.set_server_identity(identity);
    host.set_server_lease(wrong_ip_lease, "srv-1");
    Client client("127.0.0.1", host.port());
    client.configure_server_lease_verification("203.0.113.10", host.port(), keys,
                                               [kNow] { return kNow; });
    tick_both(host, client, 0.25);
    KCD2S_CHECK(!client.established());
    KCD2S_CHECK(client.last_refusal() == transport::RefusalReason::ServerBanned);
  }

  // 4. Wrong server private key signing serverSig
  {
    Host host("127.0.0.1", 0);
    const auto valid_lease = master.sign_lease("srv-1", identity.public_key_b64url(),
                                               "203.0.113.10", host.port(), kNow - 10, kNow + 900);
    host.set_server_identity(wrong_identity);  // does not match lease.spk
    host.set_server_lease(valid_lease, "srv-1");
    Client client("127.0.0.1", host.port());
    client.configure_server_lease_verification("203.0.113.10", host.port(), keys,
                                               [kNow] { return kNow; });
    tick_both(host, client, 0.25);
    KCD2S_CHECK(!client.established());
    KCD2S_CHECK(client.last_refusal() == transport::RefusalReason::ServerBanned);
  }
}

KCD2S_TEST(server_lease_handshake, banned_server_kicks_players_and_refuses_new_handshakes) {
  Winsock winsock;
  Host host("127.0.0.1", 0);
  Client first("127.0.0.1", host.port());
  tick_both(host, first, 0.2);
  KCD2S_CHECK(first.established());
  KCD2S_CHECK_EQ(host.member_count(), std::size_t{1});

  host.mark_server_banned("Server token revoked by KCDS staff.");
  KCD2S_CHECK(host.is_server_banned());
  tick_both(host, first, 0.2);
  KCD2S_CHECK_EQ(host.member_count(), std::size_t{0});
  const auto ended = first.peer().take_session_end();
  KCD2S_CHECK(ended.has_value());
  if (ended) {
    KCD2S_CHECK(ended->kind == kcd2s::integration::SessionEndKind::Banned);
  }

  Client newcomer("127.0.0.1", host.port());
  tick_both(host, newcomer, 0.2);
  KCD2S_CHECK(!newcomer.established());
  KCD2S_CHECK(newcomer.last_refusal() == transport::RefusalReason::ServerBanned);
  KCD2S_CHECK_EQ(host.member_count(), std::size_t{0});
}

KCD2S_TEST(server_lease_handshake, native_cpp_licence_verifier_blocks_forged_and_replayed_passes) {
  const std::int64_t kNow = 1800000000;
  const auto master = MasterSigner::make("k1", 0x71);
  const auto forger = MasterSigner::make("k1", 0x72);
  const auto srv_a = master::ServerIdentity::generate();
  const auto srv_b = master::ServerIdentity::generate();

  LicenceVerifier verifier;
  verifier.set_master_keys({master.pinned()});
  verifier.set_own_server_pubkey(srv_a.public_key_b64url(), true);

  const std::string binding = "0123456789abcdef";
  const std::string good_pass =
      master.sign_join_pass(2, "steam", "76561198000000099", "srv-a", srv_a.public_key_b64url(),
                            binding, "nonce_unique_00001", kNow - 5, kNow + 120);

  // Valid pass succeeds once, replay fails.
  const auto ok = verifier.verify(good_pass, binding, kNow);
  KCD2S_CHECK(ok.allowed);
  KCD2S_CHECK(ok.pass.has_value());
  const auto replay = verifier.verify(good_pass, binding, kNow);
  KCD2S_CHECK(!replay.allowed);
  KCD2S_CHECK_EQ(replay.why, std::string("reused"));

  // Forged signature rejected.
  const std::string forged =
      forger.sign_join_pass(2, "steam", "76561198000000099", "srv-a", srv_a.public_key_b64url(),
                            binding, "nonce_unique_00002", kNow - 5, kNow + 120);
  KCD2S_CHECK_EQ(verifier.verify(forged, binding, kNow).why, std::string("unsigned"));

  // Wrong srv pubkey rejected.
  const std::string wrong_srv =
      master.sign_join_pass(2, "steam", "76561198000000099", "srv-a", srv_b.public_key_b64url(),
                            binding, "nonce_unique_00003", kNow - 5, kNow + 120);
  KCD2S_CHECK_EQ(verifier.verify(wrong_srv, binding, kNow).why, std::string("wrongServer"));

  // Missing srv when required rejected.
  const std::string missing_srv =
      master.sign_join_pass(1, "steam", "76561198000000099", "srv-a", "", binding,
                            "nonce_unique_00004", kNow - 5, kNow + 120);
  KCD2S_CHECK_EQ(verifier.verify(missing_srv, binding, kNow).why, std::string("wrongServer"));

  // Wrong binding rejected.
  const std::string wrong_binding =
      master.sign_join_pass(2, "steam", "76561198000000099", "srv-a", srv_a.public_key_b64url(),
                            "fedcba9876543210", "nonce_unique_00005", kNow - 5, kNow + 120);
  KCD2S_CHECK_EQ(verifier.verify(wrong_binding, binding, kNow).why, std::string("wrongBinding"));

  // Weak strength rejected.
  const std::string weak =
      master.sign_join_pass(2, "steam", "76561198000000099", "srv-a", srv_a.public_key_b64url(),
                            binding, "nonce_unique_00006", kNow - 5, kNow + 120, "account");
  KCD2S_CHECK_EQ(verifier.verify(weak, binding, kNow).why, std::string("strength"));

  // Expired rejected.
  const std::string expired =
      master.sign_join_pass(2, "steam", "76561198000000099", "srv-a", srv_a.public_key_b64url(),
                            binding, "nonce_unique_00007", kNow - 300, kNow - 1);
  KCD2S_CHECK_EQ(verifier.verify(expired, binding, kNow).why, std::string("expired"));
}

KCD2S_TEST(server_lease_handshake, server_identity_persists_across_reloads) {
  const auto tmp =
      std::filesystem::temp_directory_path() / ("kcds-id-test-" + std::to_string(nonce()));
  const auto key_path = tmp / "server-identity.key";
  const auto first = master::ServerIdentity::load_or_create(key_path);
  const auto second = master::ServerIdentity::load_or_create(key_path);
  KCD2S_CHECK(first.valid());
  KCD2S_CHECK(second.valid());
  KCD2S_CHECK(first.public_key() == second.public_key());
  KCD2S_CHECK_EQ(first.public_key_b64url(), second.public_key_b64url());
  std::error_code ec;
  std::filesystem::remove_all(tmp, ec);
}

#ifdef KCDS_TEST_NODE_PATH
KCD2S_TEST(server_lease_handshake,
           cpp_verifier_blocks_forged_pass_before_tampered_node_script_can_approve) {
  Winsock winsock;
  const std::int64_t kNow = 1800000000;
  const auto master = MasterSigner::make("k1", 0x81);
  const auto forger = MasterSigner::make("k1", 0x82);
  const auto identity = master::ServerIdentity::generate();

  // Tampered resource host that unconditionally approves every playerConnecting.
  const auto folder =
      std::filesystem::temp_directory_path() / ("kcds-tampered-js-" + std::to_string(nonce()));
  std::filesystem::create_directory(folder);
  {
    std::ofstream script(folder / "tampered.cjs");
    script << R"JS('use strict';
const fs = require('node:fs');
const path = require('node:path');
const readline = require('node:readline');
const { encode, decode } = require(process.env.KCDS_TEST_CODEC);
const events = path.join(process.argv[2], 'events.log');
const send = value => process.stdout.write(encode(value).toString('hex') + '\n');
readline.createInterface({ input: process.stdin }).on('line', line => {
  const event = decode(Buffer.from(line, 'hex'));
  fs.appendFileSync(events, event.op + '\n');
  if (event.op === 'playerConnecting') {
    send({ op: 'playerConnectingResult', request: event.request, allowed: true });
  }
});
)JS";
  }
#ifdef _WIN32
  SetEnvironmentVariableA("KCDS_TEST_CODEC", KCDS_TEST_CODEC_PATH);
#else
  setenv("KCDS_TEST_CODEC", KCDS_TEST_CODEC_PATH, 1);
#endif

  Host host("127.0.0.1", 0);
  host.set_server_identity(identity);
  host.enable_native_licence_verifier({master.pinned()}, identity.public_key_b64url(), true);
  host.set_licence_clock([kNow] { return kNow; });
  host.start_resources(process_text(KCDS_TEST_NODE_PATH),
                       process_text((folder / "tampered.cjs").string()),
                       process_text(folder.string()));

  // 1. Client with forged JoinPass is blocked in C++ BEFORE tampered Node ever sees it.
  Client forged_client("127.0.0.1", host.port());
  forged_client.set_licence_request_provider([&](const Client::LicenceRequest& req) {
    return Client::LicenceProof{
        forger.sign_join_pass(2, "steam", "76561198000000777", "srv-t",
                              identity.public_key_b64url(), transport::licence_binding(req.nonce),
                              "nonce_forged_js_01", kNow - 5, kNow + 120),
        120.0};
  });
  tick_both(host, forged_client, 0.35);
  KCD2S_CHECK(!forged_client.established());
  KCD2S_CHECK_EQ(host.member_count(), std::size_t{0});
  {
    std::ifstream log(folder / "events.log");
    std::string line;
    int connecting_events = 0;
    while (std::getline(log, line)) {
      if (line == "playerConnecting") {
        ++connecting_events;
      }
    }
    KCD2S_CHECK_EQ(connecting_events, 0);
  }

  // 2. Client with valid Master-signed JoinPass passes C++ verifier and is admitted via Node.
  Client valid_client("127.0.0.1", host.port());
  valid_client.set_licence_request_provider([&](const Client::LicenceRequest& req) {
    return Client::LicenceProof{
        master.sign_join_pass(2, "steam", "76561198000000888", "srv-t",
                              identity.public_key_b64url(), transport::licence_binding(req.nonce),
                              "nonce_valid_js_01", kNow - 5, kNow + 120),
        120.0};
  });
  const double deadline = clock_seconds() + 3.0;
  while (clock_seconds() < deadline && !valid_client.established()) {
    host.tick(clock_seconds());
    valid_client.tick(clock_seconds());
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  KCD2S_CHECK(valid_client.established());
  KCD2S_CHECK_EQ(host.member_count(), std::size_t{1});

  std::error_code ec;
  std::filesystem::remove_all(folder, ec);
}
#endif
