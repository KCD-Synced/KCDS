#pragma once
// Compiled C++ JoinPass verifier: runs inside kcd2s-server BEFORE Node IPC reaches
// licence_gate.cjs, preventing tampering with JavaScript resource scripts from bypassing KCDS
// Master's Ed25519 signature, binding, server-pubkey binding, lifetime, or anti-replay checks.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "kcd2s/core/crypto/ed25519.hpp"
#include "kcd2s/core/version.hpp"
#include "kcd2s/sdk/nui.hpp"
#include "kcd2s/sdk/value.hpp"
#include "kcd2s/transport/handshake.hpp"

namespace kcd2s::local {

struct RevocationItem {
  std::int64_t epoch = 0;
  std::string scope;  // "player" or "server"
  std::string kind;   // "account", "discord", "device", "server_id", "token_id", "pubkey"
  std::string value;
};

struct VerifiedJoinPass {
  int version = 0;
  std::string kid;
  std::string store;
  std::string account;
  std::string owner;
  std::string discord;
  std::string device;
  std::string server;
  std::string srv;  // v2 serverPubKey binding (b64url 32B)
  std::string nonce;
  std::string binding;
  std::string strength;
  std::int64_t iat = 0;
  std::int64_t exp = 0;
};

struct LicenceCheckResult {
  bool allowed = false;
  std::string why;
  std::string reason;
  std::optional<VerifiedJoinPass> pass;
};

class LicenceVerifier {
 public:
  static constexpr std::size_t kMaxPassBytes = 1024;
  static constexpr std::int64_t kMaxPassSeconds = 300;
  static constexpr std::int64_t kClockSkewSeconds = 30;
  static constexpr std::int64_t kNonceSlackSeconds = 60;
  static constexpr std::size_t kMaxNonces = 100000;

  LicenceVerifier() : keys_(core::pinned_master_keys()) {
  }

  void set_master_keys(std::vector<core::PinnedMasterKey> keys) {
    keys_ = std::move(keys);
  }

  bool has_keys() const {
    for (const auto& k : keys_) {
      if (k.active()) {
        return true;
      }
    }
    return false;
  }

  void set_own_server_pubkey(std::string pubkey_b64, bool require_srv = false) {
    own_server_pubkey_ = std::move(pubkey_b64);
    require_srv_ = require_srv;
  }

  const std::string& own_server_pubkey() const {
    return own_server_pubkey_;
  }

  void set_expected_listing_id(std::string listing_id) {
    expected_listing_id_ = std::move(listing_id);
  }

  void set_expected_port(std::uint16_t port) {
    expected_port_ = port;
  }

  void set_expected_public_port(std::uint16_t port) {
    expected_public_port_ = port;
  }

  void set_loopback_only(bool enabled) {
    loopback_only_ = enabled;
  }

  void add_expected_address(std::string_view ip) {
    const std::string norm = transport::normalize_ip_address(ip);
    if (!norm.empty() && is_valid_ip_literal(norm) &&
        std::find(expected_addresses_.begin(), expected_addresses_.end(), norm) ==
            expected_addresses_.end()) {
      expected_addresses_.push_back(norm);
    }
  }

  LicenceCheckResult verify(std::string_view pass_text, std::string_view expected_binding,
                            std::int64_t now_unix = static_cast<std::int64_t>(std::time(nullptr)),
                            std::string_view claimed_steam_id = {}) {
    auto refuse = [](std::string why, std::string reason) {
      return LicenceCheckResult{false, std::move(why), std::move(reason), std::nullopt};
    };

    if (pass_text.empty()) {
      return refuse(
          "missing",
          "This server only lets in a legally owned game: join through the KCDS launcher.");
    }
    if (pass_text.size() > kMaxPassBytes) {
      return refuse("malformed",
                    "Your licence pass is not valid. Rejoin through the KCDS launcher.");
    }

    const std::size_t dot = pass_text.find('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 >= pass_text.size() ||
        pass_text.find('.', dot + 1) != std::string_view::npos) {
      return refuse("malformed",
                    "Your licence pass is not valid. Rejoin through the KCDS launcher.");
    }

    const std::string_view encoded = pass_text.substr(0, dot);
    const std::string_view signed_b64 = pass_text.substr(dot + 1);
    const auto body_bytes = core::crypto::base64url_decode(encoded);
    const auto sig_bytes = core::crypto::base64url_decode(signed_b64);
    if (!body_bytes || !sig_bytes || sig_bytes->size() != 64) {
      return refuse("malformed",
                    "Your licence pass is not valid. Rejoin through the KCDS launcher.");
    }

    const std::string body_text(reinterpret_cast<const char*>(body_bytes->data()),
                                body_bytes->size());
    const sdk::JsonResult parsed = sdk::json_to_value(body_text);
    if (!parsed.ok || parsed.value.tag() != sdk::Tag::Map) {
      return refuse("malformed",
                    "Your licence pass is not valid. Rejoin through the KCDS launcher.");
    }

    auto field = [&](std::string_view name) -> const sdk::Value* {
      for (const auto& [k, v] : parsed.value.as_map()) {
        if (k == name) {
          return &v;
        }
      }
      return nullptr;
    };
    auto get_str = [&](std::string_view name, std::string& out) -> bool {
      const auto* v = field(name);
      if (!v || v->tag() != sdk::Tag::Str) {
        return false;
      }
      out = v->as_str();
      return true;
    };
    auto get_opt_str = [&](std::string_view name, std::string& out) -> bool {
      const auto* v = field(name);
      if (!v) {
        out.clear();
        return true;
      }
      if (v->tag() != sdk::Tag::Str) {
        return false;
      }
      out = v->as_str();
      return true;
    };
    auto get_int = [&](std::string_view name, std::int64_t& out) -> bool {
      const auto* v = field(name);
      if (!v || v->tag() != sdk::Tag::Int) {
        return false;
      }
      out = v->as_int();
      return true;
    };

    VerifiedJoinPass pass;
    std::int64_t v_num = 0;
    if (!get_int("v", v_num) || (v_num != 1 && v_num != 2)) {
      return refuse("malformed",
                    "Your licence pass is not valid. Rejoin through the KCDS launcher.");
    }
    pass.version = static_cast<int>(v_num);
    if (!get_str("kid", pass.kid) || !valid_kid(pass.kid) || !get_str("store", pass.store) ||
        !valid_store(pass.store) || !get_str("account", pass.account) ||
        !valid_account(pass.account) || (pass.store == "steam" && !valid_digits(pass.account)) ||
        !get_opt_str("owner", pass.owner) || (!pass.owner.empty() && !valid_account(pass.owner)) ||
        !get_opt_str("discord", pass.discord) ||
        (!pass.discord.empty() && !valid_digits(pass.discord)) ||
        !get_opt_str("device", pass.device) || !get_str("server", pass.server) ||
        pass.server.empty() || !get_opt_str("srv", pass.srv) || !get_str("nonce", pass.nonce) ||
        !valid_nonce(pass.nonce) || !get_str("binding", pass.binding) ||
        !valid_binding(pass.binding) || !get_str("strength", pass.strength) ||
        !get_int("iat", pass.iat) || !get_int("exp", pass.exp)) {
      return refuse("malformed",
                    "Your licence pass is not valid. Rejoin through the KCDS launcher.");
    }

    // 1. Cryptographic Ed25519 signature verification against pinned Master root keys (k1/k2).
    const auto pubkey = core::find_master_key(keys_, pass.kid);
    if (!pubkey) {
      return refuse(
          "unsigned",
          "Your licence pass was not signed by the KCDS Master. Rejoin through the launcher.");
    }
    core::crypto::Ed25519Signature sig{};
    std::memcpy(sig.data(), sig_bytes->data(), 64);
    if (!core::crypto::ed25519_verify(
            sig, *pubkey, reinterpret_cast<const std::uint8_t*>(encoded.data()), encoded.size())) {
      return refuse(
          "unsigned",
          "Your licence pass was not signed by the KCDS Master. Rejoin through the launcher.");
    }

    // 2. Lifetime check (iat / exp).
    if (pass.iat <= 0 || pass.exp <= pass.iat || pass.exp - pass.iat > kMaxPassSeconds ||
        pass.iat > now_unix + kClockSkewSeconds || now_unix >= pass.exp) {
      return refuse(
          "expired",
          "Your licence pass expired or has an invalid lifetime. Rejoin through the launcher.");
    }

    // 3. Handshake nonce binding check.
    if (!valid_binding(expected_binding) || pass.binding != expected_binding) {
      return refuse("wrongBinding",
                    "Your licence pass is for another connection. Rejoin through the launcher.");
    }

    // 4. Server audience check (pass.server against expected listing ID or addr:<ip>:<port>).
    if (has_server_audience_constraints() && !matches_server_audience(pass.server)) {
      return refuse("wrongServer",
                    "Your licence pass is for another server. Rejoin through the KCDS launcher.");
    }

    // 5. Server public key binding check (v2 JoinPass "srv" field).
    if (!pass.srv.empty()) {
      if (!own_server_pubkey_.empty() && pass.srv != own_server_pubkey_) {
        return refuse("wrongServer",
                      "Your licence pass is for another server. Rejoin through the KCDS launcher.");
      }
    } else if (require_srv_ && !own_server_pubkey_.empty()) {
      return refuse("wrongServer",
                    "Your licence pass is not bound to this server. Rejoin through the launcher.");
    }

    // 6. Strength check.
    if (pass.strength != "licence") {
      return refuse("strength", "Your store could not confirm a current game licence.");
    }

    // 7. Steam account consistency check against claimed handshake Steam ID.
    if (pass.store == "steam" && !claimed_steam_id.empty() && claimed_steam_id != pass.account) {
      return refuse(
          "unsigned",
          "Your licence pass does not match your Steam account. Rejoin through the launcher.");
    }

    // 8. Anti-replay nonce check & consumption.
    if (nonces_.find(pass.nonce) != nonces_.end()) {
      return refuse("reused",
                    "Your licence pass was already used. Rejoin through the KCDS launcher.");
    }
    if (!remember_nonce(pass.nonce, pass.exp, now_unix)) {
      return refuse("capacity",
                    "This server cannot validate another licence pass yet. Please try again.");
    }

    return LicenceCheckResult{true, "", "", std::move(pass)};
  }

 private:
  static bool valid_store(std::string_view s) {
    return s == "steam" || s == "gog" || s == "epic" || s == "xbox";
  }

  static bool valid_kid(std::string_view s) {
    if (s.empty() || s.size() > 32) {
      return false;
    }
    for (char c : s) {
      if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_')) {
        return false;
      }
    }
    return true;
  }

  static bool valid_account(std::string_view s) {
    if (s.empty() || s.size() > 128) {
      return false;
    }
    for (char c : s) {
      const auto b = static_cast<unsigned char>(c);
      if (b < 0x21 || b > 0x7E) {
        return false;
      }
    }
    return true;
  }

  static bool valid_digits(std::string_view s) {
    if (s.empty() || s.size() > 20) {
      return false;
    }
    for (char c : s) {
      if (c < '0' || c > '9') {
        return false;
      }
    }
    return true;
  }

  static bool valid_nonce(std::string_view s) {
    if (s.size() < 16 || s.size() > 128) {
      return false;
    }
    for (char c : s) {
      if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_')) {
        return false;
      }
    }
    return true;
  }

  static bool valid_binding(std::string_view s) {
    if (s.size() != 16) {
      return false;
    }
    for (char c : s) {
      if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
        return false;
      }
    }
    return true;
  }

  static bool is_valid_ipv4(std::string_view s) {
    if (s.empty() || s.size() > 15) {
      return false;
    }
    int parts = 0;
    std::size_t pos = 0;
    while (pos <= s.size()) {
      const std::size_t dot = s.find('.', pos);
      const std::string_view part =
          dot == std::string_view::npos ? s.substr(pos) : s.substr(pos, dot - pos);
      if (part.empty() || part.size() > 3 || (part.size() > 1 && part[0] == '0')) {
        return false;
      }
      int val = 0;
      for (char c : part) {
        if (c < '0' || c > '9') {
          return false;
        }
        val = val * 10 + (c - '0');
      }
      if (val > 255) {
        return false;
      }
      ++parts;
      if (dot == std::string_view::npos) {
        break;
      }
      pos = dot + 1;
    }
    return parts == 4;
  }

  static bool is_valid_ipv6(std::string_view s) {
    if (s.size() < 2 || s.size() > 45 || s.find(':') == std::string_view::npos) {
      return false;
    }
    bool seen_double_colon = false;
    int groups = 0;
    std::size_t i = 0;
    if (s.rfind("::", 0) == 0) {
      seen_double_colon = true;
      i = 2;
      if (i == s.size()) {
        return true;
      }
    } else if (s[0] == ':') {
      return false;
    }
    while (i < s.size()) {
      const std::size_t colon = s.find(':', i);
      const std::string_view token =
          colon == std::string_view::npos ? s.substr(i) : s.substr(i, colon - i);
      if (token.empty()) {
        return false;
      }
      if (token.find('.') != std::string_view::npos) {
        if (colon != std::string_view::npos || !is_valid_ipv4(token)) {
          return false;
        }
        groups += 2;
        break;
      }
      if (token.size() > 4) {
        return false;
      }
      for (char c : token) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
          return false;
        }
      }
      ++groups;
      if (colon == std::string_view::npos) {
        break;
      }
      if (colon + 1 < s.size() && s[colon + 1] == ':') {
        if (seen_double_colon) {
          return false;
        }
        seen_double_colon = true;
        i = colon + 2;
        if (i == s.size()) {
          break;
        }
      } else {
        i = colon + 1;
        if (i == s.size()) {
          return false;
        }
      }
    }
    return seen_double_colon ? (groups < 8) : (groups == 8);
  }

  static bool is_valid_ip_literal(std::string_view norm) {
    return is_valid_ipv4(norm) || is_valid_ipv6(norm);
  }

  static bool parse_addr_audience(std::string_view server, std::string& ip_out,
                                  std::uint16_t& port_out) {
    if (server.size() > 128 || server.rfind("addr:", 0) != 0) {
      return false;
    }
    const std::string_view rest = server.substr(5);
    const std::size_t last_colon = rest.rfind(':');
    if (last_colon == std::string_view::npos || last_colon == 0 || last_colon + 1 >= rest.size()) {
      return false;
    }
    const std::string_view host_part = rest.substr(0, last_colon);
    const std::string_view port_part = rest.substr(last_colon + 1);
    if (port_part.empty() || port_part.size() > 5) {
      return false;
    }
    std::uint32_t parsed_port = 0;
    for (char c : port_part) {
      if (c < '0' || c > '9') {
        return false;
      }
      parsed_port = parsed_port * 10u + static_cast<std::uint32_t>(c - '0');
    }
    if (parsed_port < 1u || parsed_port > 65535u) {
      return false;
    }
    const bool bracketed =
        host_part.size() >= 2 && host_part.front() == '[' && host_part.back() == ']';
    if (!bracketed && (host_part.find('[') != std::string_view::npos ||
                       host_part.find(']') != std::string_view::npos)) {
      return false;
    }
    const std::string norm = transport::normalize_ip_address(host_part);
    if (!is_valid_ip_literal(norm)) {
      return false;
    }
    ip_out = norm;
    port_out = static_cast<std::uint16_t>(parsed_port);
    return true;
  }

  bool has_server_audience_constraints() const {
    return !expected_listing_id_.empty() || expected_port_ != 0 || loopback_only_ ||
           !expected_addresses_.empty();
  }

  bool matches_server_audience(std::string_view server) const {
    if (!loopback_only_ && !expected_listing_id_.empty() && server == expected_listing_id_) {
      return true;
    }
    std::string addr_ip;
    std::uint16_t addr_port = 0;
    if (!parse_addr_audience(server, addr_ip, addr_port)) {
      return false;
    }
    const bool port_ok =
        expected_port_ == 0 || addr_port == expected_port_ ||
        (!loopback_only_ && expected_public_port_ != 0 && addr_port == expected_public_port_);
    if (!port_ok) {
      return false;
    }
    if (loopback_only_) {
      return transport::is_strict_loopback_ip(addr_ip);
    }
    if (!expected_addresses_.empty()) {
      if (transport::is_strict_loopback_ip(addr_ip)) {
        return true;
      }
      return std::find(expected_addresses_.begin(), expected_addresses_.end(), addr_ip) !=
             expected_addresses_.end();
    }
    return true;
  }

  bool remember_nonce(const std::string& nonce, std::int64_t exp, std::int64_t now_unix) {
    if (nonces_.size() >= kMaxNonces) {
      for (auto it = nonces_.begin(); it != nonces_.end();) {
        if (it->second <= now_unix) {
          it = nonces_.erase(it);
        } else {
          ++it;
        }
      }
      if (nonces_.size() >= kMaxNonces) {
        return false;
      }
    }
    nonces_[nonce] = exp + kNonceSlackSeconds;
    return true;
  }

  std::vector<core::PinnedMasterKey> keys_;
  std::string own_server_pubkey_;
  bool require_srv_ = false;
  std::string expected_listing_id_;
  std::uint16_t expected_port_ = 0;
  std::uint16_t expected_public_port_ = 0;
  bool loopback_only_ = false;
  std::vector<std::string> expected_addresses_;
  std::unordered_map<std::string, std::int64_t> nonces_;
};

}  // namespace kcd2s::local
