#include "hardware_id.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <Windows.h>
#include <iphlpapi.h>
#include <winioctl.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "sha256.hpp"

namespace kcds::runtime::identity {
namespace {

std::string trim_ascii(const std::string& text) {
  std::size_t first = 0;
  while (first < text.size() && std::isspace(static_cast<unsigned char>(text[first]))) {
    ++first;
  }
  std::size_t last = text.size();
  while (last > first && std::isspace(static_cast<unsigned char>(text[last - 1]))) {
    --last;
  }
  return text.substr(first, last - first);
}

std::string lower_ascii(const std::string& text) {
  std::string out;
  out.reserve(text.size());
  for (char c : text) {
    out.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
  }
  return out;
}

std::string bytes_to_hex(const std::uint8_t* data, std::size_t len) {
  static const char kHex[] = "0123456789abcdef";
  std::string hex;
  hex.reserve(len * 2);
  for (std::size_t i = 0; i < len; ++i) {
    hex.push_back(kHex[data[i] >> 4]);
    hex.push_back(kHex[data[i] & 15]);
  }
  return hex;
}

bool degenerate_value(const std::string& raw) {
  const std::string lower = lower_ascii(trim_ascii(raw));
  if (lower.empty()) {
    return true;
  }
  if (lower == "none" || lower == "default string" || lower == "to be filled by o.e.m." ||
      lower == "system serial number" || lower == "not specified" || lower == "n/a" ||
      lower == "unknown" || lower == "0" || lower == "00:00:00:00:00:00") {
    return true;
  }
  bool zeros = true;
  bool ones = true;
  for (char c : lower) {
    if (c == '-' || c == ':' || c == ' ') {
      continue;
    }
    if (c != '0') {
      zeros = false;
    }
    if (c != 'f') {
      ones = false;
    }
  }
  return zeros || ones;
}

// HKLM\SOFTWARE\Microsoft\Cryptography\MachineGuid: made when Windows is installed.
std::string machine_guid() {
  char value[128] = {};
  DWORD size = sizeof(value);
  const LSTATUS read =
      RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography", "MachineGuid",
                   RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, value, &size);
  return read == ERROR_SUCCESS ? trim_ascii(value) : std::string();
}

struct SmbiosIds {
  std::string system_uuid;
  std::string board_serial;
};

// SMBIOS Type 1 (System UUID, 16 bytes at offset 8) and Type 2 (Baseboard Serial Number).
SmbiosIds read_smbios_ids() {
  SmbiosIds out;
  constexpr DWORD kRawSmbios = 'RSMB';
  const UINT size = GetSystemFirmwareTable(kRawSmbios, 0, nullptr, 0);
  if (size < 8) {
    return out;
  }
  std::vector<std::uint8_t> table(size);
  if (GetSystemFirmwareTable(kRawSmbios, 0, table.data(), size) != size) {
    return out;
  }
  std::size_t at = 8;
  while (at + 4 <= table.size()) {
    const std::uint8_t type = table[at];
    const std::uint8_t length = table[at + 1];
    if (length < 4 || at + length > table.size()) {
      break;
    }
    if (type == 1 && length >= 24 && out.system_uuid.empty()) {
      const std::string hex = bytes_to_hex(&table[at + 8], 16);
      if (!degenerate_value(hex)) {
        out.system_uuid = hex;
      }
    }
    if (type == 2 && length >= 8 && out.board_serial.empty()) {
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
            const std::string candidate = trim_ascii(
                std::string(reinterpret_cast<const char*>(&table[start]), str_pos - start));
            if (!degenerate_value(candidate)) {
              out.board_serial = candidate;
            }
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
  return out;
}

// Boot/system disk serial via IOCTL_STORAGE_QUERY_PROPERTY (does not require admin rights).
std::string boot_disk_serial() {
  HANDLE drive = CreateFileA("\\\\.\\PhysicalDrive0", 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             nullptr, OPEN_EXISTING, 0, nullptr);
  if (drive != INVALID_HANDLE_VALUE) {
    STORAGE_PROPERTY_QUERY query{};
    query.PropertyId = StorageDeviceProperty;
    query.QueryType = PropertyStandardQuery;
    std::vector<std::uint8_t> buf(1024, 0);
    DWORD returned = 0;
    std::string serial;
    if (DeviceIoControl(drive, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), buf.data(),
                        static_cast<DWORD>(buf.size()), &returned, nullptr) &&
        returned >= sizeof(STORAGE_DEVICE_DESCRIPTOR)) {
      const auto* desc = reinterpret_cast<const STORAGE_DEVICE_DESCRIPTOR*>(buf.data());
      if (desc->SerialNumberOffset > 0 && desc->SerialNumberOffset < returned) {
        const char* raw = reinterpret_cast<const char*>(buf.data() + desc->SerialNumberOffset);
        const std::size_t max_len = returned - desc->SerialNumberOffset;
        const std::size_t len = strnlen(raw, max_len);
        serial = trim_ascii(std::string(raw, len));
      }
    }
    CloseHandle(drive);
    if (!degenerate_value(serial)) {
      return serial;
    }
  }
  // Fallback: system volume serial number.
  DWORD volume_serial = 0;
  if (GetVolumeInformationA("C:\\", nullptr, 0, &volume_serial, nullptr, nullptr, nullptr, 0) &&
      volume_serial != 0) {
    return std::to_string(volume_serial);
  }
  return {};
}

// Non-loopback physical NIC MAC addresses via dynamically loaded iphlpapi.dll.
std::vector<std::string> adapter_macs() {
  std::vector<std::string> macs;
  using GetAdaptersAddressesFn = ULONG(WINAPI*)(ULONG, ULONG, PVOID, PIP_ADAPTER_ADDRESSES, PULONG);
  HMODULE mod = LoadLibraryA("iphlpapi.dll");
  if (!mod) {
    return macs;
  }
  auto fn = reinterpret_cast<GetAdaptersAddressesFn>(GetProcAddress(mod, "GetAdaptersAddresses"));
  if (fn) {
    ULONG buf_len = 16384;
    std::vector<std::uint8_t> buf(buf_len);
    const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG res = fn(AF_UNSPEC, flags, nullptr, reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()),
                   &buf_len);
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
        const std::string hex = bytes_to_hex(a->PhysicalAddress, a->PhysicalAddressLength);
        if (!degenerate_value(hex)) {
          macs.push_back(hex);
        }
      }
    }
  }
  FreeLibrary(mod);
  return macs;
}

// Optional TPM EK public material if present in Windows TPM WMI registry (no admin required).
std::string optional_tpm_ek() {
  HKEY key = nullptr;
  if (RegOpenKeyExA(HKEY_LOCAL_MACHINE,
                    "SYSTEM\\CurrentControlSet\\Services\\TPM\\WMI\\Endorsement\\EKCertStore\\"
                    "Certificates",
                    0, KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) {
    return {};
  }
  char subkey[256] = {};
  DWORD len = sizeof(subkey);
  std::string result;
  if (RegEnumKeyExA(key, 0, subkey, &len, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS &&
      len > 0) {
    result.assign(subkey, len);
  }
  RegCloseKey(key);
  return degenerate_value(result) ? std::string() : result;
}

}  // namespace

std::string hash_hardware_component(const std::string& prefix, const std::string& raw_value) {
  if (prefix.empty() || degenerate_value(raw_value)) {
    return {};
  }
  const std::string normalized = lower_ascii(trim_ascii(raw_value));
  const std::string digest = sha256_hex("kcds-hwid-v2:" + prefix + ":" + normalized);
  return digest.empty() ? std::string() : prefix + ":" + digest;
}

HardwareFingerprint build_hardware_fingerprint(const std::string& mguid,
                                               const std::string& smbios_uuid,
                                               const std::string& board_serial,
                                               const std::string& disk_serial,
                                               const std::vector<std::string>& macs,
                                               const std::string& tpm_ek) {
  HardwareFingerprint fp;
  std::set<std::string> unique;
  auto add = [&](const std::string& prefix, const std::string& value) {
    const std::string token = hash_hardware_component(prefix, value);
    if (!token.empty()) {
      unique.insert(token);
    }
  };
  add("mguid", mguid);
  add("smbios", smbios_uuid);
  add("board", board_serial);
  add("disk", disk_serial);
  for (const std::string& mac : macs) {
    add("mac", mac);
  }
  add("tpm", tpm_ek);
  fp.components.assign(unique.begin(), unique.end());

  // Preserve legacy device hash formula when mguid/smbios are present for seamless ban continuity.
  if (!mguid.empty() || !smbios_uuid.empty()) {
    fp.device = sha256_hex("kcds-hardware-id:" + mguid + "|" + smbios_uuid);
  } else if (!fp.components.empty()) {
    std::string joined = "kcds-hardware-id-v2:";
    for (std::size_t i = 0; i < fp.components.size(); ++i) {
      if (i > 0) {
        joined.push_back('|');
      }
      joined += fp.components[i];
    }
    fp.device = sha256_hex(joined);
  }
  return fp;
}

const HardwareFingerprint& hardware_fingerprint() {
  static std::once_flag computed;
  static HardwareFingerprint cached;
  std::call_once(computed, [] {
    const std::string guid = machine_guid();
    const SmbiosIds smbios = read_smbios_ids();
    const std::string disk = boot_disk_serial();
    const std::vector<std::string> macs = adapter_macs();
    const std::string tpm = optional_tpm_ek();
    cached =
        build_hardware_fingerprint(guid, smbios.system_uuid, smbios.board_serial, disk, macs, tpm);
  });
  return cached;
}

std::string hardware_id() {
  return hardware_fingerprint().device;
}

std::vector<std::string> hardware_components() {
  return hardware_fingerprint().components;
}

}  // namespace kcds::runtime::identity
