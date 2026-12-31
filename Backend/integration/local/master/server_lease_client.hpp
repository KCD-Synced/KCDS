#pragma once
// Online server lease acquisition, periodic renewal (5m interval, 15m TTL), and live revocation
// polling (15s interval) against KCDS-Master.
//
// Wire contract:
//   POST /v1/server/lease
//     req: {token, serverPubKey, timestamp, nonce, port, hostComponents[], sig, name, listed,
//           players, maxPlayers, version, sinceEpoch[, publicAddress]}
//     sig: Ed25519 by serverPubKey over:
//          "kcds-lease-v2\n" + serverPubKey + "\n" + ts + "\n" + nonce + "\n" + port + "\n" +
//          sortedComponentsJoinedByComma [+ "\n" + publicAddress]
//     resp 200: {lease:{v:2, kid, payload:<b64url JSON>, sig:<b64url 64B>},
//                revocationEpoch, revocations:[...]}
//     resp 403: {error:"server_banned"|"token_revoked"|"operator_banned"|"operator_not_in_guild",
//                reason:"..."}
//   GET /v1/revocations?since=<epoch>
//     resp 200: {epoch, items:[{epoch, scope, kind, value}]}
//
// SECURITY: serverToken is NEVER logged to stdout, stderr, or error strings.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <ctime>
#include <functional>
#include <iostream>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifdef _WIN32
#include "kcd2s/platform/http_win.hpp"
#else
#include "kcd2s/platform/http_curl.hpp"
#endif

#include "kcd2s/core/crypto/ed25519.hpp"
#include "kcd2s/core/version.hpp"
#include "kcd2s/sdk/nui.hpp"
#include "kcd2s/sdk/value.hpp"
#include "kcd2s/transport/handshake.hpp"
#include "../licence_verifier.hpp"
#include "server_identity.hpp"

namespace kcd2s::local::master {

using kcd2s::local::RevocationItem;

struct LeaseHttpResponse {
  int status = 0;
  std::string body;
  std::string error;
};

using LeaseHttpFn = std::function<LeaseHttpResponse(const char* method, const std::string& url,
                                                    const std::string& body)>;

struct ServerLeaseConfig {
  std::string master_url = core::kPinnedMasterUrl;
  std::string server_token;  // NEVER log
  ServerIdentity identity;
  std::vector<std::string> host_components;
  std::uint16_t port = 7777;
  std::string public_address;
  std::string name = "KCDS server";
  bool listed = false;
  int max_players = 32;
  std::string version;
  // Optional overrides for deterministic unit tests (ignored for master_url in strict release).
  std::vector<core::PinnedMasterKey> master_keys;
  LeaseHttpFn http_transport;
  std::function<std::int64_t()> unix_clock;
  double renew_interval_seconds = 300.0;  // 5 minutes (15-minute lease TTL)
  double revocation_poll_seconds = 15.0;  // 15 seconds mid-session eviction SLA
};

namespace lease_detail {

inline std::string json_escape(std::string_view value) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out = "\"";
  for (unsigned char c : value) {
    if (c == '"' || c == '\\') {
      out.push_back('\\');
      out.push_back(static_cast<char>(c));
    } else if (c < 0x20) {
      out += "\\u00";
      out.push_back(kHex[c >> 4]);
      out.push_back(kHex[c & 0x0F]);
    } else {
      out.push_back(static_cast<char>(c));
    }
  }
  out.push_back('"');
  return out;
}

inline const sdk::Value* map_field(const sdk::Value& v, std::string_view key) {
  if (v.tag() != sdk::Tag::Map) {
    return nullptr;
  }
  for (const auto& [k, val] : v.as_map()) {
    if (k == key) {
      return &val;
    }
  }
  return nullptr;
}

inline std::string map_str(const sdk::Value& v, std::string_view key) {
  const auto* f = map_field(v, key);
  return f && f->tag() == sdk::Tag::Str ? f->as_str() : std::string();
}

inline std::int64_t map_int(const sdk::Value& v, std::string_view key, std::int64_t def = 0) {
  const auto* f = map_field(v, key);
  if (!f) {
    return def;
  }
  if (f->tag() == sdk::Tag::Int) {
    return f->as_int();
  }
  if (f->tag() == sdk::Tag::Double) {
    return static_cast<std::int64_t>(f->as_double());
  }
  return def;
}

inline bool map_bool(const sdk::Value& v, std::string_view key, bool def = false) {
  const auto* f = map_field(v, key);
  return f && f->tag() == sdk::Tag::Bool ? f->as_bool() : def;
}

inline bool is_ban_error_code(std::string_view code) {
  return code == "server_banned" || code == "token_revoked" || code == "operator_banned" ||
         code == "operator_not_in_guild";
}

inline std::string default_ban_message(std::string_view code) {
  if (code == "token_revoked") {
    return "This server's registration token has been revoked.";
  }
  if (code == "operator_banned") {
    return "This server's operator has been globally banned from KCDS.";
  }
  if (code == "operator_not_in_guild") {
    return "This server's operator is no longer a member of the official KCDS Discord.";
  }
  return "This server is not authorized or has been banned from KCDS.";
}

inline LeaseHttpResponse default_http_request(const char* method, const std::string& url,
                                              const std::string& body) {
#ifdef _WIN32
  const auto r = platform::http_win::request(method, url, body, 8000, 256 * 1024);
#else
  const auto r = platform::http_curl::request(method, url, body, 8000, 256 * 1024);
#endif
  return LeaseHttpResponse{r.status, r.body, r.error};
}

inline std::string random_nonce_b64url() {
  std::uint8_t bytes[16]{};
  detail::fill_secure_random(bytes, sizeof(bytes));
  return core::crypto::base64url_encode(bytes, sizeof(bytes));
}

}  // namespace lease_detail

// Exact signing message for POST /v1/server/lease.
inline std::string server_lease_request_signing_message(
    std::string_view server_pub_key_b64, std::int64_t timestamp, std::string_view nonce,
    std::uint16_t port, const std::vector<std::string>& sorted_components,
    std::string_view public_address = {}) {
  std::string joined;
  for (std::size_t i = 0; i < sorted_components.size(); ++i) {
    if (i > 0) {
      joined.push_back(',');
    }
    joined.append(sorted_components[i]);
  }
  std::string msg = "kcds-lease-v2\n";
  msg.append(server_pub_key_b64);
  msg.push_back('\n');
  msg.append(std::to_string(timestamp));
  msg.push_back('\n');
  msg.append(nonce);
  msg.push_back('\n');
  msg.append(std::to_string(port));
  msg.push_back('\n');
  msg.append(joined);
  if (!public_address.empty()) {
    msg.push_back('\n');
    msg.append(public_address);
  }
  return msg;
}

class ServerLeaseClient {
 public:
  explicit ServerLeaseClient(ServerLeaseConfig config) : config_(std::move(config)) {
    if constexpr (core::kPinMasterStrict) {
      config_.master_url = core::kPinnedMasterUrl;
    }
    while (!config_.master_url.empty() && config_.master_url.back() == '/') {
      config_.master_url.pop_back();
    }
    const auto first_non_ws = config_.public_address.find_first_not_of(" \t\r\n");
    if (first_non_ws == std::string::npos) {
      config_.public_address.clear();
    } else {
      const auto last_non_ws = config_.public_address.find_last_not_of(" \t\r\n");
      config_.public_address =
          config_.public_address.substr(first_non_ws, last_non_ws - first_non_ws + 1);
    }
    std::sort(config_.host_components.begin(), config_.host_components.end());
    config_.host_components.erase(
        std::unique(config_.host_components.begin(), config_.host_components.end()),
        config_.host_components.end());
    if (config_.master_keys.empty()) {
      config_.master_keys = core::pinned_master_keys();
    }
    if (!config_.http_transport) {
      config_.http_transport = lease_detail::default_http_request;
    }
  }

  ServerLeaseClient(const ServerLeaseClient&) = delete;
  ServerLeaseClient& operator=(const ServerLeaseClient&) = delete;

  ~ServerLeaseClient() {
    stop();
  }

  // Synchronously acquires the initial ServerLease on startup. Returns false (with a safe
  // error message that never contains serverToken) if rejected (403) or unreachable.
  bool acquire_initial_lease(std::string& error_out) {
    return request_lease_once(error_out);
  }

  // Starts the background renewal (every 5m) and revocation polling (every 15s) thread.
  void start() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (worker_.joinable()) {
      return;
    }
    stopping_ = false;
    worker_ = std::thread([this] { run(); });
  }

  void stop() {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      stopping_ = true;
    }
    wake_.notify_all();
    if (worker_.joinable()) {
      worker_.join();
    }
  }

  void set_players(int count) {
    players_.store(count < 0 ? 0 : count, std::memory_order_relaxed);
  }

  bool is_banned() const {
    return banned_.load(std::memory_order_acquire);
  }

  std::string ban_error_code() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return ban_error_code_;
  }

  std::string ban_reason() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return ban_reason_;
  }

  std::optional<transport::MasterSignedLease> current_lease() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return current_lease_;
  }

  std::optional<transport::DecodedServerLease> decoded_lease() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return decoded_lease_;
  }

  std::int64_t revocation_epoch() const {
    return revocation_epoch_.load(std::memory_order_acquire);
  }

  std::vector<RevocationItem> take_revocations() {
    std::lock_guard<std::mutex> lock(state_mutex_);
    std::vector<RevocationItem> out;
    out.swap(pending_revocations_);
    return out;
  }

  // Synchronous single-step helpers for deterministic tests.
  bool renew_once(std::string& error_out) {
    return request_lease_once(error_out);
  }

  // Master paginates /v1/revocations at LIMIT 500; drain multiple pages per poll without ever
  // advancing the cursor past the last item of a truncated page.
  static constexpr std::size_t kRevocationPageLimit = 500;
  static constexpr std::size_t kMaxRevocationPagesPerPoll = 16;

  bool poll_revocations_once() {
    for (std::size_t page = 0; page < kMaxRevocationPagesPerPoll; ++page) {
      const std::int64_t since = revocation_epoch_.load(std::memory_order_acquire);
      const std::string url = config_.master_url + "/v1/revocations?since=" + std::to_string(since);
      const LeaseHttpResponse resp = config_.http_transport("GET", url, "");
      if (!resp.error.empty() || resp.status != 200) {
        return page > 0;
      }
      const sdk::JsonResult parsed = sdk::json_to_value(resp.body);
      if (!parsed.ok || parsed.value.tag() != sdk::Tag::Map) {
        return page > 0;
      }
      const std::int64_t reported_epoch = lease_detail::map_int(parsed.value, "epoch", since);
      const bool has_more = lease_detail::map_bool(parsed.value, "hasMore", false);
      const auto* items = lease_detail::map_field(parsed.value, "items");
      const RevocationBatchResult batch =
          items ? consume_revocation_array(*items) : RevocationBatchResult{};
      const bool truncated = has_more || batch.item_count >= kRevocationPageLimit;
      const std::int64_t next_epoch =
          advance_revocation_epoch(since, reported_epoch, batch, truncated);
      if (!truncated || next_epoch <= since) {
        return true;
      }
    }
    return true;
  }

 private:
  struct RevocationBatchResult {
    std::size_t item_count = 0;
    std::int64_t max_item_epoch = 0;
  };

  std::int64_t advance_revocation_epoch(std::int64_t since, std::int64_t reported_epoch,
                                        const RevocationBatchResult& batch, bool truncated) {
    // When a page is truncated (LIMIT 500 or hasMore=true), advance strictly to the highest
    // epoch actually received in items so items 501+ are never skipped even if an older Master
    // reports a higher global MAX(epoch).
    std::int64_t target = since;
    if (truncated && batch.max_item_epoch > 0) {
      target = std::max(since, batch.max_item_epoch);
    } else {
      target = std::max({since, batch.max_item_epoch, reported_epoch});
    }
    if (target > since) {
      revocation_epoch_.store(target, std::memory_order_release);
    }
    return target;
  }

  std::int64_t now_unix() const {
    return config_.unix_clock ? config_.unix_clock()
                              : static_cast<std::int64_t>(std::time(nullptr));
  }

  void set_banned(std::string code, std::string reason) {
    {
      std::lock_guard<std::mutex> lock(state_mutex_);
      ban_error_code_ = std::move(code);
      ban_reason_ =
          reason.empty() ? lease_detail::default_ban_message(ban_error_code_) : std::move(reason);
    }
    banned_.store(true, std::memory_order_release);
  }

  RevocationBatchResult consume_revocation_array(const sdk::Value& arr) {
    RevocationBatchResult result;
    if (arr.tag() != sdk::Tag::Array) {
      return result;
    }
    std::string my_sid;
    {
      std::lock_guard<std::mutex> lock(state_mutex_);
      if (decoded_lease_) {
        my_sid = decoded_lease_->server_id;
      }
    }
    const std::string& my_spk = config_.identity.public_key_b64url();
    std::vector<RevocationItem> newly_seen;
    for (const sdk::Value& entry : arr.as_array()) {
      if (entry.tag() != sdk::Tag::Map) {
        continue;
      }
      ++result.item_count;
      RevocationItem item;
      item.epoch = lease_detail::map_int(entry, "epoch", 0);
      item.scope = lease_detail::map_str(entry, "scope");
      item.kind = lease_detail::map_str(entry, "kind");
      item.value = lease_detail::map_str(entry, "value");
      if (item.epoch > result.max_item_epoch) {
        result.max_item_epoch = item.epoch;
      }
      if (item.scope == "server") {
        const bool hits_us = (item.kind == "pubkey" && item.value == my_spk) ||
                             (item.kind == "server_id" && !my_sid.empty() && item.value == my_sid);
        if (hits_us) {
          set_banned("server_banned", "This server has been banned or revoked by KCDS Master.");
        } else {
          // Server-scoped revocations by token_id, host_component, ip, or operator_discord trigger
          // an immediate lease re-check so revocations take effect within one 15s poll cycle.
          force_renew_.store(true, std::memory_order_release);
          wake_.notify_all();
        }
      }
      if (!item.scope.empty() && !item.kind.empty() && !item.value.empty()) {
        newly_seen.push_back(std::move(item));
      }
    }
    if (!newly_seen.empty()) {
      std::lock_guard<std::mutex> lock(state_mutex_);
      for (auto& item : newly_seen) {
        pending_revocations_.push_back(std::move(item));
      }
    }
    return result;
  }

  bool request_lease_once(std::string& error_out) {
    if (!config_.identity.valid() || config_.server_token.empty()) {
      error_out = "missing server token or server identity";
      return false;
    }
    const std::int64_t ts = now_unix();
    const std::string nonce = lease_detail::random_nonce_b64url();
    const std::string& spk = config_.identity.public_key_b64url();
    const std::string sign_msg = server_lease_request_signing_message(
        spk, ts, nonce, config_.port, config_.host_components, config_.public_address);
    const auto sig_bytes = config_.identity.sign(sign_msg);
    const std::string sig_b64 = core::crypto::base64url_encode(sig_bytes.data(), sig_bytes.size());

    std::string body = "{";
    body += "\"token\":" + lease_detail::json_escape(config_.server_token);
    body += ",\"serverPubKey\":" + lease_detail::json_escape(spk);
    body += ",\"timestamp\":" + std::to_string(ts);
    body += ",\"nonce\":" + lease_detail::json_escape(nonce);
    body += ",\"port\":" + std::to_string(config_.port);
    body += ",\"hostComponents\":[";
    for (std::size_t i = 0; i < config_.host_components.size(); ++i) {
      if (i > 0) {
        body.push_back(',');
      }
      body += lease_detail::json_escape(config_.host_components[i]);
    }
    body += "]";
    body += ",\"sig\":" + lease_detail::json_escape(sig_b64);
    body += ",\"name\":" + lease_detail::json_escape(config_.name);
    body += ",\"listed\":";
    body += config_.listed ? "true" : "false";
    body += ",\"players\":" + std::to_string(players_.load(std::memory_order_relaxed));
    body += ",\"maxPlayers\":" + std::to_string(config_.max_players);
    body += ",\"version\":" + lease_detail::json_escape(config_.version);
    body += ",\"sinceEpoch\":" + std::to_string(revocation_epoch_.load(std::memory_order_acquire));
    if (!config_.public_address.empty()) {
      body += ",\"publicAddress\":" + lease_detail::json_escape(config_.public_address);
    }
    body += "}";

    const std::string url = config_.master_url + "/v1/server/lease";
    const LeaseHttpResponse resp = config_.http_transport("POST", url, body);
    core::crypto::wipe_memory(body.data(), body.size());
    if (!resp.error.empty()) {
      error_out = "Master lease request failed: " + resp.error;
      return false;
    }
    const sdk::JsonResult parsed = sdk::json_to_value(resp.body);
    if (resp.status == 403) {
      std::string code = "server_banned";
      std::string reason;
      if (parsed.ok && parsed.value.tag() == sdk::Tag::Map) {
        const std::string err = lease_detail::map_str(parsed.value, "error");
        if (!err.empty()) {
          code = err;
        }
        reason = lease_detail::map_str(parsed.value, "reason");
      }
      if (lease_detail::is_ban_error_code(code)) {
        set_banned(code, reason);
      }
      error_out = code + (reason.empty() ? std::string() : ": " + reason);
      return false;
    }
    if (resp.status != 200 || !parsed.ok || parsed.value.tag() != sdk::Tag::Map) {
      error_out = "Master lease rejected with HTTP " + std::to_string(resp.status);
      return false;
    }

    const auto* lease_obj = lease_detail::map_field(parsed.value, "lease");
    if (!lease_obj || lease_obj->tag() != sdk::Tag::Map) {
      error_out = "Master lease response missing lease object";
      return false;
    }
    transport::MasterSignedLease signed_lease;
    signed_lease.version = static_cast<std::uint8_t>(lease_detail::map_int(*lease_obj, "v", 0));
    signed_lease.kid = lease_detail::map_str(*lease_obj, "kid");
    signed_lease.payload_b64 = lease_detail::map_str(*lease_obj, "payload");
    const std::string master_sig_b64 = lease_detail::map_str(*lease_obj, "sig");
    const auto master_sig = core::crypto::base64url_decode(master_sig_b64);
    if (!master_sig || master_sig->size() != 64) {
      error_out = "Master lease signature malformed";
      return false;
    }
    std::memcpy(signed_lease.master_sig.data(), master_sig->data(), 64);

    // Verify Master signature if Master public keys are configured (always in release builds).
    transport::DecodedServerLease decoded;
    if (!config_.master_keys.empty() || core::kPinMasterStrict) {
      std::string verify_err;
      if (!transport::verify_master_lease(signed_lease, config_.master_keys, ts, decoded,
                                          verify_err)) {
        error_out = "ServerLease verification failed: " + verify_err;
        return false;
      }
      if (decoded.server_pub_key_b64 != spk) {
        error_out = "ServerLease bound to another server public key";
        return false;
      }
    }

    {
      std::lock_guard<std::mutex> lock(state_mutex_);
      current_lease_ = std::move(signed_lease);
      if (!decoded.server_id.empty()) {
        decoded_lease_ = std::move(decoded);
      }
    }

    const std::int64_t prev_epoch = revocation_epoch_.load(std::memory_order_acquire);
    const std::int64_t rev_epoch =
        lease_detail::map_int(parsed.value, "revocationEpoch", prev_epoch);
    const bool has_more = lease_detail::map_bool(parsed.value, "hasMore", false);
    const auto* revs = lease_detail::map_field(parsed.value, "revocations");
    const RevocationBatchResult batch =
        revs ? consume_revocation_array(*revs) : RevocationBatchResult{};
    const bool truncated = has_more || batch.item_count >= kRevocationPageLimit;
    advance_revocation_epoch(prev_epoch, rev_epoch, batch, truncated);
    return true;
  }

  void run() {
    auto next_renew =
        std::chrono::steady_clock::now() +
        std::chrono::milliseconds(static_cast<int>(config_.renew_interval_seconds * 1000.0));
    auto next_poll =
        std::chrono::steady_clock::now() +
        std::chrono::milliseconds(static_cast<int>(config_.revocation_poll_seconds * 1000.0));

    std::unique_lock<std::mutex> lock(mutex_);
    while (!stopping_ && !banned_.load(std::memory_order_acquire)) {
      const auto now = std::chrono::steady_clock::now();
      if (now >= next_renew || force_renew_.exchange(false, std::memory_order_acq_rel)) {
        lock.unlock();
        std::string err;
        if (!request_lease_once(err)) {
          std::cerr << "LEASE renewal failed: " << err << std::endl;
        }
        lock.lock();
        next_renew =
            std::chrono::steady_clock::now() +
            std::chrono::milliseconds(static_cast<int>(config_.renew_interval_seconds * 1000.0));
      } else if (now >= next_poll) {
        lock.unlock();
        poll_revocations_once();
        lock.lock();
        next_poll =
            std::chrono::steady_clock::now() +
            std::chrono::milliseconds(static_cast<int>(config_.revocation_poll_seconds * 1000.0));
      }
      const auto wake_at = std::min(next_renew, next_poll);
      wake_.wait_until(lock, wake_at, [this] {
        return stopping_ || banned_.load(std::memory_order_acquire) ||
               force_renew_.load(std::memory_order_acquire);
      });
    }
  }

  ServerLeaseConfig config_;
  std::atomic<int> players_{0};
  std::atomic<bool> banned_{false};
  std::atomic<bool> force_renew_{false};
  std::atomic<std::int64_t> revocation_epoch_{0};
  mutable std::mutex state_mutex_;
  std::optional<transport::MasterSignedLease> current_lease_;
  std::optional<transport::DecodedServerLease> decoded_lease_;
  std::string ban_error_code_;
  std::string ban_reason_;
  std::vector<RevocationItem> pending_revocations_;
  std::mutex mutex_;
  std::condition_variable wake_;
  bool stopping_ = false;
  std::thread worker_;
};

}  // namespace kcd2s::local::master
