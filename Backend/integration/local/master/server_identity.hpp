#pragma once
// Persistent Ed25519 server identity (server-identity.key, mode 0600 on POSIX), multi-component
// salted SHA-256 host machine fingerprinting (Linux + Windows), and strict loopback checks.

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <winioctl.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "kcd2s/core/crypto/ed25519.hpp"
#include "kcd2s/transport/handshake.hpp"

namespace kcd2s::local::master {

namespace detail {

inline void fill_secure_random(std::uint8_t* out, std::size_t len) {
  if (!out || len == 0) {
    return;
  }
#ifdef _WIN32
  using BCryptGenRandomFn = long(WINAPI*)(void*, unsigned char*, unsigned long, unsigned long);
  if (HMODULE mod = LoadLibraryA("bcrypt.dll")) {
    auto fn = reinterpret_cast<BCryptGenRandomFn>(GetProcAddress(mod, "BCryptGenRandom"));
    // BCRYPT_USE_SYSTEM_PREFERRED_RNG = 0x00000002
    const bool ok = fn && fn(nullptr, out, static_cast<unsigned long>(len), 0x00000002UL) == 0;
    FreeLibrary(mod);
    if (ok) {
      return;
    }
  }
#else
  {
    std::ifstream urandom("/dev/urandom", std::ios::binary);
    if (urandom.read(reinterpret_cast<char*>(out), static_cast<std::streamsize>(len))) {
      return;
    }
  }
#endif
  std::random_device rd;
  for (std::size_t i = 0; i < len; ++i) {
    out[i] = static_cast<std::uint8_t>(rd() & 0xFF);
  }
}

inline std::string trim_ascii(std::string_view text) {
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) {
    text.remove_prefix(1);
  }
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
    text.remove_suffix(1);
  }
  return std::string(text);
}

inline std::string lower_ascii(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (char c : text) {
    out.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
  }
  return out;
}

inline bool degenerate_hw_value(std::string_view value) {
  const std::string lower = lower_ascii(trim_ascii(value));
  if (lower.empty()) {
    return true;
  }
  if (lower == "none" || lower == "default string" || lower == "to be filled by o.e.m." ||
      lower == "system serial number" || lower == "not specified" || lower == "n/a" ||
      lower == "unknown" || lower == "0" || lower == "00:00:00:00:00:00") {
    return true;
  }
  bool all_zero = true;
  bool all_f = true;
  for (char c : lower) {
    if (c == '-' || c == ':' || c == ' ') {
      continue;
    }
    if (c != '0') {
      all_zero = false;
    }
    if (c != 'f') {
      all_f = false;
    }
  }
  return all_zero || all_f;
}

inline std::string read_small_text_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return {};
  }
  std::string content;
  char buf[4096];
  in.read(buf, sizeof(buf));
  content.assign(buf, static_cast<std::size_t>(in.gcount()));
  return trim_ascii(content);
}

}  // namespace detail

// True ONLY when `bind_ip` is strictly loopback ("127.0.0.1" or "::1").
inline bool is_strict_loopback_bind(std::string_view bind_ip) {
  return transport::is_strict_loopback_ip(bind_ip);
}

// Salted SHA-256 hash of a single host fingerprint component: "<prefix>:<64 hex>".
// Returns empty string for empty or degenerate placeholder values.
inline std::string hash_host_component(std::string_view prefix, std::string_view raw_value) {
  const std::string clean = detail::trim_ascii(raw_value);
  if (prefix.empty() || detail::degenerate_hw_value(clean)) {
    return {};
  }
  const std::string norm = detail::lower_ascii(clean);
  std::string input = "kcds-host-v1:";
  input.append(prefix);
  input.push_back(':');
  input.append(norm);
  return std::string(prefix) + ":" + core::crypto::sha256_hex(input);
}

// Collects deterministic, sorted, deduplicated salted SHA-256 host machine fingerprint components.
inline std::vector<std::string> collect_host_components() {
  std::set<std::string> components;
  auto add = [&](std::string_view prefix, std::string_view raw) {
    const std::string hashed = hash_host_component(prefix, raw);
    if (!hashed.empty()) {
      components.insert(hashed);
    }
  };

#ifdef _WIN32
  // 1. HKLM\SOFTWARE\Microsoft\Cryptography\MachineGuid
  {
    char value[128] = {};
    DWORD size = sizeof(value);
    if (RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography", "MachineGuid",
                     RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, value,
                     &size) == ERROR_SUCCESS) {
      add("mguid", value);
    }
  }
  // 2. SMBIOS Type 1 (System UUID) & Type 2 (Baseboard Serial)
  {
    constexpr DWORD kRawSmbios = 'RSMB';
    const UINT size = GetSystemFirmwareTable(kRawSmbios, 0, nullptr, 0);
    if (size >= 8) {
      std::vector<std::uint8_t> table(size);
      if (GetSystemFirmwareTable(kRawSmbios, 0, table.data(), size) == size) {
        std::size_t at = 8;
        while (at + 4 <= table.size()) {
          const std::uint8_t type = table[at];
          const std::uint8_t length = table[at + 1];
          if (length < 4 || at + length > table.size()) {
            break;
          }
          if (type == 1 && length >= 24) {
            add("smbios", core::crypto::hex_encode(&table[at + 8], 16));
          }
          if (type == 2 && length >= 8) {
            const std::uint8_t serial_idx = table[at + 7];
            if (serial_idx > 0) {
              std::size_t str_pos = at + length;
              std::uint8_t cur = 1;
              while (str_pos < table.size() && table[str_pos] != 0) {
                const std::size_t start = str_pos;
                while (str_pos < table.size() && table[str_pos] != 0) {
                  ++str_pos;
                }
                if (cur == serial_idx) {
                  add("board", std::string_view(reinterpret_cast<const char*>(&table[start]),
                                                str_pos - start));
                  break;
                }
                ++cur;
                ++str_pos;
              }
            }
          }
          std::size_t next = at + length;
          while (next + 1 < table.size() && (table[next] != 0 || table[next + 1] != 0)) {
            ++next;
          }
          at = next + 2;
        }
      }
    }
  }
  // 3. Boot/system disk serial via IOCTL_STORAGE_QUERY_PROPERTY (fallback: system volume serial)
  {
    bool got_disk = false;
    HANDLE drive = CreateFileA("\\\\.\\PhysicalDrive0", 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_EXISTING, 0, nullptr);
    if (drive != INVALID_HANDLE_VALUE) {
      STORAGE_PROPERTY_QUERY query{};
      query.PropertyId = StorageDeviceProperty;
      query.QueryType = PropertyStandardQuery;
      std::vector<std::uint8_t> buf(1024, 0);
      DWORD returned = 0;
      if (DeviceIoControl(drive, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), buf.data(),
                          static_cast<DWORD>(buf.size()), &returned, nullptr) &&
          returned >= sizeof(STORAGE_DEVICE_DESCRIPTOR)) {
        const auto* desc = reinterpret_cast<const STORAGE_DEVICE_DESCRIPTOR*>(buf.data());
        if (desc->SerialNumberOffset > 0 && desc->SerialNumberOffset < returned) {
          const char* raw = reinterpret_cast<const char*>(buf.data() + desc->SerialNumberOffset);
          const std::size_t max_len = returned - desc->SerialNumberOffset;
          const std::size_t len = strnlen(raw, max_len);
          const std::string serial = detail::trim_ascii(std::string_view(raw, len));
          if (!detail::degenerate_hw_value(serial)) {
            add("disk", serial);
            got_disk = true;
          }
        }
      }
      CloseHandle(drive);
    }
    if (!got_disk) {
      DWORD volume_serial = 0;
      if (GetVolumeInformationA("C:\\", nullptr, 0, &volume_serial, nullptr, nullptr, nullptr, 0) &&
          volume_serial != 0) {
        add("disk", std::to_string(volume_serial));
      }
    }
  }
  // 4. Primary non-loopback NIC MAC addresses via iphlpapi.dll
  {
    using GetAdaptersAddressesFn =
        ULONG(WINAPI*)(ULONG, ULONG, PVOID, PIP_ADAPTER_ADDRESSES, PULONG);
    if (HMODULE mod = LoadLibraryA("iphlpapi.dll")) {
      auto fn =
          reinterpret_cast<GetAdaptersAddressesFn>(GetProcAddress(mod, "GetAdaptersAddresses"));
      if (fn) {
        ULONG buf_len = 16384;
        std::vector<std::uint8_t> buf(buf_len);
        const ULONG flags =
            GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
        ULONG res = fn(AF_UNSPEC, flags, nullptr,
                       reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()), &buf_len);
        if (res == ERROR_BUFFER_OVERFLOW) {
          buf.resize(buf_len);
          res = fn(AF_UNSPEC, flags, nullptr, reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()),
                   &buf_len);
        }
        if (res == ERROR_SUCCESS) {
          for (auto* a = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()); a; a = a->Next) {
            if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK || a->IfType == IF_TYPE_TUNNEL ||
                a->PhysicalAddressLength != 6) {
              continue;
            }
            add("mac", core::crypto::hex_encode(a->PhysicalAddress, a->PhysicalAddressLength));
          }
        }
      }
      FreeLibrary(mod);
    }
  }
#else
  // Linux host machine components:
  // 1. /etc/machine-id (fallback /var/lib/dbus/machine-id)
  std::string mid = detail::read_small_text_file("/etc/machine-id");
  if (mid.empty()) {
    mid = detail::read_small_text_file("/var/lib/dbus/machine-id");
  }
  add("mid", mid);

  // 2. DMI product_uuid, board_serial, product_serial
  add("dmi", detail::read_small_text_file("/sys/class/dmi/id/product_uuid"));
  add("board", detail::read_small_text_file("/sys/class/dmi/id/board_serial"));
  add("serial", detail::read_small_text_file("/sys/class/dmi/id/product_serial"));

  // 3. Root filesystem UUID (/proc/mounts + /dev/disk/by-uuid, fallback statvfs f_fsid)
  {
    bool got_rootfs = false;
    std::ifstream mounts("/proc/mounts");
    std::string line;
    std::string root_dev;
    while (std::getline(mounts, line)) {
      std::istringstream iss(line);
      std::string dev, target;
      if (iss >> dev >> target && target == "/") {
        root_dev = dev;
        break;
      }
    }
    if (!root_dev.empty()) {
      std::error_code ec;
      const auto root_canon = std::filesystem::canonical(root_dev, ec);
      if (!ec && std::filesystem::exists("/dev/disk/by-uuid", ec)) {
        for (const auto& entry : std::filesystem::directory_iterator("/dev/disk/by-uuid", ec)) {
          std::error_code lec;
          if (std::filesystem::canonical(entry.path(), lec) == root_canon && !lec) {
            add("rootfs", entry.path().filename().string());
            got_rootfs = true;
            break;
          }
        }
      }
    }
    if (!got_rootfs) {
      struct statvfs st{};
      if (statvfs("/", &st) == 0 && st.f_fsid != 0) {
        add("rootfs", std::to_string(static_cast<unsigned long long>(st.f_fsid)));
      }
    }
  }

  // 4. SSH host Ed25519 public key
  add("ssh", detail::read_small_text_file("/etc/ssh/ssh_host_ed25519_key.pub"));

  // 5. Primary non-loopback NIC MACs
  {
    std::error_code ec;
    if (std::filesystem::exists("/sys/class/net", ec)) {
      for (const auto& entry : std::filesystem::directory_iterator("/sys/class/net", ec)) {
        const std::string iface = entry.path().filename().string();
        if (iface == "lo" || iface.rfind("veth", 0) == 0 || iface.rfind("docker", 0) == 0 ||
            iface.rfind("br-", 0) == 0) {
          continue;
        }
        add("mac", detail::read_small_text_file(entry.path() / "address"));
      }
    }
  }
#endif

  return std::vector<std::string>(components.begin(), components.end());
}

// Persistent Ed25519 server identity keypair (server-identity.key, mode 0600 on POSIX).
class ServerIdentity {
 public:
  ServerIdentity() = default;

  ~ServerIdentity() {
    core::crypto::wipe_memory(secret_key_.data(), secret_key_.size());
  }

  ServerIdentity(const ServerIdentity&) = default;
  ServerIdentity& operator=(const ServerIdentity&) = default;

  static ServerIdentity from_seed(const core::crypto::Ed25519Seed& seed) {
    ServerIdentity id;
    core::crypto::ed25519_key_pair(id.secret_key_, id.public_key_, seed);
    id.public_key_b64_ =
        core::crypto::base64url_encode(id.public_key_.data(), id.public_key_.size());
    id.valid_ = true;
    return id;
  }

  static ServerIdentity generate() {
    core::crypto::Ed25519Seed seed{};
    detail::fill_secure_random(seed.data(), seed.size());
    ServerIdentity id = from_seed(seed);
    core::crypto::wipe_memory(seed.data(), seed.size());
    return id;
  }

  // Loads an existing 32-byte Ed25519 seed (as 64 hex chars or 32 raw bytes) from `path`, or
  // generates a fresh keypair and persists it with mode 0600 on POSIX.
  static ServerIdentity load_or_create(const std::filesystem::path& path) {
    std::error_code ec;
    if (std::filesystem::exists(path, ec) && !ec) {
      std::ifstream in(path, std::ios::binary);
      if (!in) {
        throw std::runtime_error("Cannot read server identity key: " + path.string());
      }
      std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      core::crypto::Ed25519Seed seed{};
      bool loaded = false;
      if (content.size() == 32) {
        std::memcpy(seed.data(), content.data(), 32);
        loaded = true;
      } else {
        const std::string trimmed = detail::trim_ascii(content);
        if (const auto bytes = core::crypto::hex_decode(trimmed); bytes && bytes->size() == 32) {
          std::memcpy(seed.data(), bytes->data(), 32);
          loaded = true;
        }
      }
      core::crypto::wipe_memory(content.data(), content.size());
      if (!loaded) {
        throw std::runtime_error("Malformed server identity key: " + path.string());
      }
      ServerIdentity id = from_seed(seed);
      core::crypto::wipe_memory(seed.data(), seed.size());
      return id;
    }

    if (path.has_parent_path()) {
      std::filesystem::create_directories(path.parent_path(), ec);
    }
    core::crypto::Ed25519Seed seed{};
    detail::fill_secure_random(seed.data(), seed.size());
    const std::string encoded = core::crypto::hex_encode(seed.data(), seed.size()) + "\n";

#ifdef _WIN32
    {
      std::ofstream out(path, std::ios::binary | std::ios::trunc);
      if (!out || !out.write(encoded.data(), static_cast<std::streamsize>(encoded.size()))) {
        core::crypto::wipe_memory(seed.data(), seed.size());
        throw std::runtime_error("Cannot write server identity key: " + path.string());
      }
    }
#else
    {
      const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
      if (fd < 0) {
        core::crypto::wipe_memory(seed.data(), seed.size());
        throw std::runtime_error("Cannot create server identity key: " + path.string());
      }
      (void)fchmod(fd, 0600);
      const ssize_t written = write(fd, encoded.data(), encoded.size());
      close(fd);
      if (written != static_cast<ssize_t>(encoded.size())) {
        core::crypto::wipe_memory(seed.data(), seed.size());
        throw std::runtime_error("Cannot write server identity key: " + path.string());
      }
    }
#endif
    ServerIdentity id = from_seed(seed);
    core::crypto::wipe_memory(seed.data(), seed.size());
    return id;
  }

  bool valid() const {
    return valid_;
  }
  const core::crypto::Ed25519PublicKey& public_key() const {
    return public_key_;
  }
  const core::crypto::Ed25519SecretKey& secret_key() const {
    return secret_key_;
  }
  const std::string& public_key_b64url() const {
    return public_key_b64_;
  }

  core::crypto::Ed25519Signature sign(const std::uint8_t* msg, std::size_t len) const {
    return core::crypto::ed25519_sign(secret_key_, msg, len);
  }
  core::crypto::Ed25519Signature sign(std::string_view msg) const {
    return sign(reinterpret_cast<const std::uint8_t*>(msg.data()), msg.size());
  }

 private:
  bool valid_ = false;
  core::crypto::Ed25519SecretKey secret_key_{};
  core::crypto::Ed25519PublicKey public_key_{};
  std::string public_key_b64_;
};

}  // namespace kcd2s::local::master
