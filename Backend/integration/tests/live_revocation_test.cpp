// Live revocation polling via ServerLeaseClient and immediate mid-session eviction on Host.
#include "../local/master/server_identity.hpp"
#include "../local/master/server_lease_client.hpp"
#include "../local/runtime.hpp"
#include "kcd2s/core/crypto/ed25519.hpp"
#include "kcd2s/sdk/nui.hpp"
#include "kcd2s/testkit.hpp"

#include <string>
#include <thread>
#include <vector>

namespace {
using namespace kcd2s::local;
namespace crypto = kcd2s::core::crypto;
namespace transport = kcd2s::transport;

void tick_all(Host& host, Client& a, Client& b, double seconds) {
  const double end = clock_seconds() + seconds;
  while (clock_seconds() < end) {
    host.tick(clock_seconds());
    a.tick(clock_seconds());
    b.tick(clock_seconds());
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
}

std::string make_signed_join_pass(const crypto::Ed25519SecretKey& master_sk,
                                  const std::string& account, const std::string& discord,
                                  const std::string& srv_pub, const std::string& binding,
                                  const std::string& nonce_str, std::int64_t now) {
  const std::string json = "{\"v\":2,\"kid\":\"k1\",\"store\":\"steam\",\"account\":\"" + account +
                           "\",\"discord\":\"" + discord + "\",\"server\":\"srv-live\",\"srv\":\"" +
                           srv_pub + "\",\"iat\":" + std::to_string(now - 5) +
                           ",\"exp\":" + std::to_string(now + 180) + ",\"nonce\":\"" + nonce_str +
                           "\",\"binding\":\"" + binding + "\",\"strength\":\"licence\"}";
  const std::string encoded = crypto::base64url_encode(json);
  const auto sig = crypto::ed25519_sign(
      master_sk, reinterpret_cast<const std::uint8_t*>(encoded.data()), encoded.size());
  return encoded + "." + crypto::base64url_encode(sig.data(), sig.size());
}

}  // namespace

KCD2S_TEST(live_revocation, lease_client_signs_request_verifies_lease_and_evicts_revoked_player) {
  Winsock winsock;
  const std::int64_t kNow = 1800000000;

  crypto::Ed25519Seed master_seed{};
  master_seed.fill(0x61);
  crypto::Ed25519SecretKey master_sk{};
  crypto::Ed25519PublicKey master_pk{};
  crypto::ed25519_key_pair(master_sk, master_pk, master_seed);
  const std::vector<kcd2s::core::PinnedMasterKey> keys = {{"k1", master_pk}};

  const auto identity = master::ServerIdentity::generate();
  Host host("127.0.0.1", 0);
  const std::uint16_t port = host.port();

  // Mock Master HTTP transport verifying POST /v1/server/lease signature and serving revocations.
  bool lease_sig_verified = false;
  int revocation_poll_calls = 0;
  bool revoke_server_next = false;

  master::ServerLeaseConfig cfg;
  cfg.master_url = "https://master.test";
  cfg.server_token = "kcds_srv_secret_do_not_log";
  cfg.identity = identity;
  cfg.host_components = {"mid:aaaa", "disk:bbbb"};
  cfg.port = port;
  cfg.name = "Live Revocation Test";
  cfg.listed = false;
  cfg.max_players = 16;
  cfg.version = "1.4.0.1";
  cfg.master_keys = keys;
  cfg.unix_clock = [kNow] { return kNow; };
  cfg.http_transport = [&](const char* method, const std::string& url,
                           const std::string& body) -> master::LeaseHttpResponse {
    if (std::string(method) == "POST" && url == "https://master.test/v1/server/lease") {
      if (revoke_server_next) {
        return {403, R"({"error":"token_revoked","reason":"Token revoked by operator."})", ""};
      }
      const auto parsed = kcd2s::sdk::json_to_value(body);
      KCD2S_CHECK(parsed.ok);
      const std::string spk = master::lease_detail::map_str(parsed.value, "serverPubKey");
      const std::int64_t ts = master::lease_detail::map_int(parsed.value, "timestamp", 0);
      const std::string req_nonce = master::lease_detail::map_str(parsed.value, "nonce");
      const std::string sig_b64 = master::lease_detail::map_str(parsed.value, "sig");
      const auto sig_bytes = crypto::base64url_decode(sig_b64);
      if (sig_bytes && sig_bytes->size() == 64) {
        crypto::Ed25519Signature sig{};
        std::memcpy(sig.data(), sig_bytes->data(), 64);
        const std::vector<std::string> sorted = {"disk:bbbb", "mid:aaaa"};
        const std::string expected_msg =
            master::server_lease_request_signing_message(spk, ts, req_nonce, port, sorted);
        lease_sig_verified = crypto::ed25519_verify(
            sig, identity.public_key(), reinterpret_cast<const std::uint8_t*>(expected_msg.data()),
            expected_msg.size());
      }
      const std::string payload = "{\"v\":2,\"kid\":\"k1\",\"sid\":\"srv-live\",\"spk\":\"" + spk +
                                  "\",\"ip\":\"203.0.113.20\",\"port\":" + std::to_string(port) +
                                  ",\"hh\":\"hhash\",\"iat\":" + std::to_string(kNow - 10) +
                                  ",\"exp\":" + std::to_string(kNow + 900) + "}";
      const std::string payload_b64 = crypto::base64url_encode(payload);
      const std::string to_sign = "kcds-srv-lease-v2\n" + payload_b64;
      const auto msig = crypto::ed25519_sign(
          master_sk, reinterpret_cast<const std::uint8_t*>(to_sign.data()), to_sign.size());
      const std::string resp = "{\"lease\":{\"v\":2,\"kid\":\"k1\",\"payload\":\"" + payload_b64 +
                               "\",\"sig\":\"" +
                               crypto::base64url_encode(msig.data(), msig.size()) +
                               "\"},\"revocationEpoch\":5,\"revocations\":[]}";
      return {200, resp, ""};
    }
    if (std::string(method) == "GET" && url == "https://master.test/v1/revocations?since=5") {
      ++revocation_poll_calls;
      return {
          200,
          R"({"epoch":6,"items":[{"epoch":6,"scope":"player","kind":"account","value":"steam:76561198000000111"}]})",
          ""};
    }
    return {404, "{}", ""};
  };

  master::ServerLeaseClient lease_client(std::move(cfg));
  std::string err;
  KCD2S_CHECK(lease_client.acquire_initial_lease(err));
  KCD2S_CHECK(lease_sig_verified);
  KCD2S_CHECK_EQ(lease_client.revocation_epoch(), std::int64_t{5});
  KCD2S_CHECK(!lease_client.is_banned());

  host.set_server_identity(identity);
  host.set_server_lease(lease_client.current_lease(), "srv-live");
  host.set_expected_listing_id("srv-live");
  host.enable_native_licence_verifier(keys, identity.public_key_b64url(), true);
  host.set_licence_clock([kNow] { return kNow; });

  // Connect Player A (will be revoked) and Player B (stays connected).
  Client player_a("127.0.0.1", port);
  player_a.set_identity("PlayerA", "76561198000000111", "111000", std::string(64, 'a'));
  player_a.set_licence_request_provider([&](const Client::LicenceRequest& req) {
    return Client::LicenceProof{
        make_signed_join_pass(master_sk, "76561198000000111", "111000",
                              identity.public_key_b64url(), transport::licence_binding(req.nonce),
                              "nonce_player_a_0001", kNow),
        120.0};
  });

  Client player_b("127.0.0.1", port);
  player_b.set_identity("PlayerB", "76561198000000222", "222000", std::string(64, 'b'));
  player_b.set_licence_request_provider([&](const Client::LicenceRequest& req) {
    return Client::LicenceProof{
        make_signed_join_pass(master_sk, "76561198000000222", "222000",
                              identity.public_key_b64url(), transport::licence_binding(req.nonce),
                              "nonce_player_b_0001", kNow),
        120.0};
  });

  tick_all(host, player_a, player_b, 0.3);
  KCD2S_CHECK(player_a.established());
  KCD2S_CHECK(player_b.established());
  KCD2S_CHECK_EQ(host.member_count(), std::size_t{2});

  // Poll revocations once -> Player A is evicted immediately, Player B stays online.
  KCD2S_CHECK(lease_client.poll_revocations_once());
  KCD2S_CHECK_EQ(revocation_poll_calls, 1);
  KCD2S_CHECK_EQ(lease_client.revocation_epoch(), std::int64_t{6});
  const std::size_t kicked = host.apply_revocations(lease_client.take_revocations());
  KCD2S_CHECK_EQ(kicked, std::size_t{1});

  tick_all(host, player_a, player_b, 0.15);
  KCD2S_CHECK_EQ(host.member_count(), std::size_t{1});
  const auto ended_a = player_a.peer().take_session_end();
  KCD2S_CHECK(ended_a.has_value());
  if (ended_a) {
    KCD2S_CHECK(ended_a->kind == kcd2s::integration::SessionEndKind::Banned);
  }
  KCD2S_CHECK(!player_b.peer().take_session_end().has_value());

  // Reconnect attempt by revoked Player A is immediately refused with RefusalReason::Banned.
  Client player_a_retry("127.0.0.1", port);
  player_a_retry.set_identity("PlayerA", "76561198000000111", "111000", std::string(64, 'a'));
  player_a_retry.set_licence_request_provider([&](const Client::LicenceRequest& req) {
    return Client::LicenceProof{
        make_signed_join_pass(master_sk, "76561198000000111", "111000",
                              identity.public_key_b64url(), transport::licence_binding(req.nonce),
                              "nonce_player_a_0002", kNow),
        120.0};
  });
  const double retry_deadline = clock_seconds() + 1.0;
  while (clock_seconds() < retry_deadline && !player_a_retry.last_refusal().has_value()) {
    host.tick(clock_seconds());
    player_a_retry.tick(clock_seconds());
    player_b.tick(clock_seconds());
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  KCD2S_CHECK(!player_a_retry.established());
  KCD2S_CHECK(player_a_retry.last_refusal() == transport::RefusalReason::Banned);

  // Lease renewal returns 403 token_revoked -> server marks banned and evicts Player B too.
  revoke_server_next = true;
  KCD2S_CHECK(!lease_client.renew_once(err));
  KCD2S_CHECK(lease_client.is_banned());
  KCD2S_CHECK_EQ(lease_client.ban_error_code(), std::string("token_revoked"));
  // Ensure serverToken never appears in error text.
  KCD2S_CHECK(err.find("kcds_srv_secret_do_not_log") == std::string::npos);

  host.mark_server_banned(lease_client.ban_reason());
  tick_all(host, player_a_retry, player_b, 0.15);
  KCD2S_CHECK_EQ(host.member_count(), std::size_t{0});
  const auto ended_b = player_b.peer().take_session_end();
  KCD2S_CHECK(ended_b.has_value());
  if (ended_b) {
    KCD2S_CHECK(ended_b->kind == kcd2s::integration::SessionEndKind::Banned);
  }
}

KCD2S_TEST(live_revocation, paginated_revocations_drain_all_pages_without_skipping_items) {
  const auto identity = master::ServerIdentity::generate();
  std::vector<std::string> observed_urls;

  master::ServerLeaseConfig cfg;
  cfg.master_url = "https://master.test";
  cfg.server_token = "kcds_srv_pagination_test";
  cfg.identity = identity;
  cfg.http_transport = [&](const char* method, const std::string& url,
                           const std::string&) -> master::LeaseHttpResponse {
    if (std::string(method) != "GET") {
      return {405, "{}", ""};
    }
    observed_urls.push_back(url);
    if (url == "https://master.test/v1/revocations?since=0") {
      // Simulate 500 items (epochs 1..500) even with a higher reported global epoch (505) to
      // prove client never skips epochs 501..505 on a truncated page.
      std::string body = R"({"epoch":505,"items":[)";
      for (int i = 1; i <= 500; ++i) {
        if (i > 1) {
          body.push_back(',');
        }
        body += R"({"epoch":)" + std::to_string(i) +
                R"(,"scope":"player","kind":"account","value":"steam:)" + std::to_string(1000 + i) +
                R"("})";
      }
      body += "]}";
      return {200, body, ""};
    }
    if (url == "https://master.test/v1/revocations?since=500") {
      std::string body = R"({"epoch":505,"items":[)";
      for (int i = 501; i <= 505; ++i) {
        if (i > 501) {
          body.push_back(',');
        }
        body += R"({"epoch":)" + std::to_string(i) +
                R"(,"scope":"player","kind":"account","value":"steam:)" + std::to_string(1000 + i) +
                R"("})";
      }
      body += "]}";
      return {200, body, ""};
    }
    return {404, "{}", ""};
  };

  master::ServerLeaseClient lease_client(std::move(cfg));
  KCD2S_CHECK(lease_client.poll_revocations_once());
  KCD2S_CHECK_EQ(observed_urls.size(), std::size_t{2});
  KCD2S_CHECK_EQ(lease_client.revocation_epoch(), std::int64_t{505});
  const auto items = lease_client.take_revocations();
  KCD2S_CHECK_EQ(items.size(), std::size_t{505});
  KCD2S_CHECK_EQ(items.front().epoch, std::int64_t{1});
  KCD2S_CHECK_EQ(items.back().epoch, std::int64_t{505});
}

KCD2S_TEST(live_revocation, host_revocation_cache_is_bounded_and_ttl_evicted) {
  Winsock winsock;
  Host host("127.0.0.1", 0);
  host.set_revocation_cache_limits(10.0, 4);

  std::vector<RevocationItem> batch;
  for (int i = 1; i <= 6; ++i) {
    batch.push_back(RevocationItem{i, "player", "account", "steam:acc" + std::to_string(i)});
  }
  host.apply_revocations(batch, 100.0);
  // Bounded to max_entries (4), never grows unboundedly.
  KCD2S_CHECK_EQ(host.revoked_cache_size(), std::size_t{4});

  // After TTL expires, stale entries are pruned when new revocations arrive.
  host.apply_revocations({RevocationItem{7, "player", "account", "steam:fresh"}}, 115.0);
  KCD2S_CHECK_EQ(host.revoked_cache_size(), std::size_t{1});
}

KCD2S_TEST(live_revocation, lease_client_public_address_signing_and_json_parity) {
  const std::int64_t kNow = 1800000000;
  crypto::Ed25519Seed master_seed{};
  master_seed.fill(0x63);
  crypto::Ed25519SecretKey master_sk{};
  crypto::Ed25519PublicKey master_pk{};
  crypto::ed25519_key_pair(master_sk, master_pk, master_seed);
  const std::vector<kcd2s::core::PinnedMasterKey> keys = {{"k1", master_pk}};
  const auto identity = master::ServerIdentity::generate();

  // Direct signing message parity: empty public_address must match legacy exact string without
  // trailing newline; non-empty appends "\n" + public_address.
  const std::vector<std::string> comps = {"disk:b", "mid:a"};
  const std::string legacy_msg =
      master::server_lease_request_signing_message("spk123", 1700000000, "nonce1", 7777, comps);
  KCD2S_CHECK_EQ(legacy_msg, std::string("kcds-lease-v2\nspk123\n1700000000\nnonce1\n7777\ndisk:b,"
                                         "mid:a"));
  const std::string pub_msg = master::server_lease_request_signing_message(
      "spk123", 1700000000, "nonce1", 7777, comps, "my-realm.gl.at.ply.gg:12345");
  KCD2S_CHECK_EQ(pub_msg, legacy_msg + "\nmy-realm.gl.at.ply.gg:12345");

  auto run_case = [&](const std::string& configured_public_address,
                      const std::string& expected_public_address) {
    bool saw_public_field = false;
    std::string observed_public_address;
    bool sig_ok = false;

    master::ServerLeaseConfig cfg;
    cfg.master_url = "https://master.test";
    cfg.server_token = "kcds_srv_pub_test";
    cfg.identity = identity;
    cfg.host_components = {"mid:a", "disk:b"};
    cfg.port = 7777;
    cfg.public_address = configured_public_address;
    cfg.version = "1.4.0.1";
    cfg.master_keys = keys;
    cfg.unix_clock = [kNow] { return kNow; };
    cfg.http_transport = [&](const char* method, const std::string& url,
                             const std::string& body) -> master::LeaseHttpResponse {
      if (std::string(method) != "POST" || url != "https://master.test/v1/server/lease") {
        return {404, "{}", ""};
      }
      const auto parsed = kcd2s::sdk::json_to_value(body);
      KCD2S_CHECK(parsed.ok);
      const auto* pub_field = master::lease_detail::map_field(parsed.value, "publicAddress");
      saw_public_field = (pub_field != nullptr);
      if (pub_field && pub_field->tag() == kcd2s::sdk::Tag::Str) {
        observed_public_address = pub_field->as_str();
      }
      const std::string spk = master::lease_detail::map_str(parsed.value, "serverPubKey");
      const std::int64_t ts = master::lease_detail::map_int(parsed.value, "timestamp", 0);
      const std::string req_nonce = master::lease_detail::map_str(parsed.value, "nonce");
      const std::string sig_b64 = master::lease_detail::map_str(parsed.value, "sig");
      const auto sig_bytes = crypto::base64url_decode(sig_b64);
      if (sig_bytes && sig_bytes->size() == 64) {
        crypto::Ed25519Signature sig{};
        std::memcpy(sig.data(), sig_bytes->data(), 64);
        const std::string expected_msg = master::server_lease_request_signing_message(
            spk, ts, req_nonce, 7777, comps, expected_public_address);
        sig_ok = crypto::ed25519_verify(sig, identity.public_key(),
                                        reinterpret_cast<const std::uint8_t*>(expected_msg.data()),
                                        expected_msg.size());
      }
      const std::string lease_ip =
          expected_public_address.empty() ? "203.0.113.20" : "209.25.140.16";
      const std::uint16_t lease_port = expected_public_address.empty() ? 7777 : 12345;
      std::string payload = "{\"v\":2,\"kid\":\"k1\",\"sid\":\"srv-pub\",\"spk\":\"" + spk +
                            "\",\"ip\":\"" + lease_ip + "\",\"port\":" + std::to_string(lease_port);
      if (!expected_public_address.empty()) {
        payload += ",\"host\":\"my-realm.gl.at.ply.gg\"";
      }
      payload += ",\"hh\":\"hhash\",\"iat\":" + std::to_string(kNow - 10) +
                 ",\"exp\":" + std::to_string(kNow + 900) + "}";
      const std::string payload_b64 = crypto::base64url_encode(payload);
      const std::string to_sign = "kcds-srv-lease-v2\n" + payload_b64;
      const auto msig = crypto::ed25519_sign(
          master_sk, reinterpret_cast<const std::uint8_t*>(to_sign.data()), to_sign.size());
      const std::string resp = "{\"lease\":{\"v\":2,\"kid\":\"k1\",\"payload\":\"" + payload_b64 +
                               "\",\"sig\":\"" +
                               crypto::base64url_encode(msig.data(), msig.size()) +
                               "\"},\"revocationEpoch\":1,\"revocations\":[]}";
      return {200, resp, ""};
    };

    master::ServerLeaseClient client(std::move(cfg));
    std::string err;
    KCD2S_CHECK(client.acquire_initial_lease(err));
    KCD2S_CHECK(sig_ok);
    KCD2S_CHECK_EQ(saw_public_field, !expected_public_address.empty());
    KCD2S_CHECK_EQ(observed_public_address, expected_public_address);
    const auto decoded = client.decoded_lease();
    KCD2S_CHECK(decoded.has_value());
    if (decoded) {
      KCD2S_CHECK_EQ(decoded->host, expected_public_address.empty()
                                        ? std::string()
                                        : std::string("my-realm.gl.at.ply.gg"));
    }
  };

  run_case("", "");
  run_case("  my-realm.gl.at.ply.gg:12345  ", "my-realm.gl.at.ply.gg:12345");
}
