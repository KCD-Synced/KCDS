// Strict localhost isolation: bind guard, loopback-only UDP filtering, serverToken parsing,
// and client refusal of unsigned non-loopback servers while allowing unsigned 127.0.0.1.
#include "../local/config/server_json.hpp"
#include "../local/master/server_identity.hpp"
#include "../local/runtime.hpp"
#include "kcd2s/core/crypto/ed25519.hpp"
#include "kcd2s/testkit.hpp"

#include <string>
#include <thread>
#include <vector>

namespace {
using namespace kcd2s::local;
namespace crypto = kcd2s::core::crypto;
namespace transport = kcd2s::transport;

void tick_both(Host& host, Client& client, double seconds) {
  const double end = clock_seconds() + seconds;
  while (clock_seconds() < end) {
    host.tick(clock_seconds());
    client.tick(clock_seconds());
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
}
}  // namespace

KCD2S_TEST(localhost_isolation, strict_loopback_bind_rejects_wildcard_and_lan) {
  KCD2S_CHECK(master::is_strict_loopback_bind("127.0.0.1"));
  KCD2S_CHECK(master::is_strict_loopback_bind("::1"));
  KCD2S_CHECK(master::is_strict_loopback_bind("[::1]"));
  KCD2S_CHECK(master::is_strict_loopback_bind("::ffff:127.0.0.1"));

  KCD2S_CHECK(!master::is_strict_loopback_bind("0.0.0.0"));
  KCD2S_CHECK(!master::is_strict_loopback_bind("::"));
  KCD2S_CHECK(!master::is_strict_loopback_bind("192.168.1.50"));
  KCD2S_CHECK(!master::is_strict_loopback_bind("203.0.113.5"));
  KCD2S_CHECK(!master::is_strict_loopback_bind("127.0.0.2"));
  KCD2S_CHECK(!master::is_strict_loopback_bind(""));
}

KCD2S_TEST(localhost_isolation, server_json_reads_server_token_without_overriding_env) {
  std::vector<std::string> problems;
  const auto file = config::read_server_file(
      R"({"bind":"0.0.0.0","serverToken":"kcds_srv_example_token"})",
      [](const char*) { return false; }, problems);
  KCD2S_CHECK(problems.empty());
  bool found = false;
  for (const auto& [k, v] : file.variables) {
    if (k == "KCDS_SERVER_TOKEN" && v == "kcds_srv_example_token") {
      found = true;
    }
  }
  KCD2S_CHECK(found);

  // Environment variable takes precedence over server.json.
  problems.clear();
  const auto overridden = config::read_server_file(
      R"({"serverToken":"from_file"})",
      [](const char* name) { return std::string(name) == "KCDS_SERVER_TOKEN"; }, problems);
  KCD2S_CHECK(problems.empty());
  KCD2S_CHECK(overridden.variables.empty());
}

KCD2S_TEST(localhost_isolation, loopback_socket_allows_loopback_and_blocks_remote_egress) {
  Winsock winsock;
  UdpSocket sock(address("127.0.0.1", 0));
  sock.set_loopback_only(true);
  KCD2S_CHECK(sock.loopback_only());

  KCD2S_CHECK(is_loopback_sockaddr(address("127.0.0.1", 7777)));
  KCD2S_CHECK(!is_loopback_sockaddr(address("192.168.1.10", 7777)));
  KCD2S_CHECK(!is_loopback_sockaddr(address("203.0.113.10", 7777)));
  KCD2S_CHECK(!is_loopback_sockaddr(address("0.0.0.0", 7777)));

  const Datagram payload = {'h', 'i'};
  // Non-loopback sends are explicitly blocked in loopback-only mode.
  KCD2S_CHECK(!sock.send(address("203.0.113.10", 7777), payload));
  KCD2S_CHECK(!sock.try_send(address("192.168.1.10", 7777), payload));

  // Loopback traffic still works normally.
  UdpSocket peer(address("127.0.0.1", 0));
  KCD2S_CHECK(sock.send(address("127.0.0.1", peer.local_port()), payload));
  sockaddr_in from{};
  Datagram got;
  KCD2S_CHECK(peer.recv(from, got));
  KCD2S_CHECK(got == payload);
}

KCD2S_TEST(localhost_isolation, unsigned_server_allowed_on_loopback_and_refused_on_remote) {
  Winsock winsock;
  Host host("127.0.0.1", 0);
  host.set_loopback_only(true);

  // 1. Loopback client connects to unsigned loopback server cleanly.
  Client local_client("127.0.0.1", host.port());
  tick_both(host, local_client, 0.2);
  KCD2S_CHECK(local_client.established());
  KCD2S_CHECK_EQ(host.member_count(), std::size_t{1});

  // 2. Non-loopback client refuses an unsigned server (missing SERVER_LEASE) with ServerBanned.
  crypto::Ed25519Seed seed{};
  seed.fill(0x33);
  crypto::Ed25519SecretKey sk{};
  crypto::Ed25519PublicKey pk{};
  crypto::ed25519_key_pair(sk, pk, seed);

  Client remote_client("127.0.0.1", host.port());
  remote_client.configure_server_lease_verification("203.0.113.55", host.port(),
                                                    {kcd2s::core::PinnedMasterKey{"k1", pk}});
  remote_client.set_server_lease_timeout(0.08);
  tick_both(host, remote_client, 0.25);
  KCD2S_CHECK(!remote_client.established());
  KCD2S_CHECK(remote_client.last_refusal() == transport::RefusalReason::ServerBanned);
  KCD2S_CHECK_EQ(host.member_count(), std::size_t{1});
}
