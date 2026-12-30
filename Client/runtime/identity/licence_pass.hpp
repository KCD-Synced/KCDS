// Silent licence proof for one server handshake. Uses only the running game's
// online platform session; never opens a browser or reads launcher credentials.
// Blocking on a dedicated worker: the game thread continues pumping SDK callbacks.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace kcds::runtime::identity {

using Logger = void (*)(const char* format, ...);

// A display hint until the server derives authoritative identity from a signed pass.
std::string steam_id();

// Whether the game's Steam session says this account has one of KCD2's DLCs (ISteamApps
// BIsDlcInstalled, a Steam app id); nullopt for a game without Steam (Epic, Microsoft Store).
// The game's own word, so the server checks the pass instead (the Master reads Steam's signed
// ticket); this keeps the game itself from loading a DLC's level it does not own.
std::optional<bool> steam_dlc_owned(std::uint32_t app);

// Why no pass could be had, for the player: the Master's central ban list, a banned/revoked
// server, or this copy of the game could not be proven an original one.
struct LicenceRefusal {
  bool banned = false;
  // The Master refused because the target server/token/operator is banned or unauthorized.
  bool server_banned = false;
  // The Master refused only the check of Kingdom Come: Deliverance (asked with kcd1).
  bool kcd1 = false;
  std::string text;
};

// binding is the 16-character lowercase hex server handshake nonce; address the server's
// "ip:port" as dialled, the pass's audience when the Master does not list it. Returns an
// empty string on unavailable/unsupported proof or refusal, which fails admission. When the
// copy cannot be proven or the Master's central ban list refuses the player or server, refusal
// gets what to tell them (an unreachable Master is not a refusal: the server says why then).
// kcd1: the server has the Kingdom Come: Deliverance map (it refused with
// RefusalReason::Kcd1Required); the Master checks the player owns that game on Steam and the pass
// says so, or refusal says why not.
// server_pub_key / server_id: from the verified SERVER_LEASE when connecting to an online server,
// passed to /v1/licence/challenge so Master binds v2 JoinPass ("srv") and re-checks server bans.
std::string licence_pass(const std::string& master_url, const std::string& address,
                         const std::string& listing, const std::string& binding, Logger log,
                         std::int64_t* expires = nullptr, LicenceRefusal* refusal = nullptr,
                         bool kcd1 = false, const std::string& server_pub_key = {},
                         const std::string& server_id = {});

}  // namespace kcds::runtime::identity
