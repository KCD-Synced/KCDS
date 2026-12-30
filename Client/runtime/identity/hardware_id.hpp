// The player's hardware fingerprint for the server and KCDS Master: a combined SHA-256 device id
// plus salted per-component SHA-256 hashes (mguid:, smbios:, board:, disk:, mac:, optional tpm:).
// One-way: neither Master nor servers ever receive raw hardware serials or MAC addresses.
#pragma once

#include <string>
#include <vector>

namespace kcds::runtime::identity {

struct HardwareFingerprint {
  std::string device;
  std::vector<std::string> components;
};

// Salted SHA-256 hash of a single hardware component ("<prefix>:<64 hex>"), or "" for empty /
// degenerate placeholder values.
std::string hash_hardware_component(const std::string& prefix, const std::string& raw_value);

// Deterministic pure builder used by both runtime collection and portable unit tests.
HardwareFingerprint build_hardware_fingerprint(const std::string& machine_guid,
                                               const std::string& smbios_uuid,
                                               const std::string& board_serial,
                                               const std::string& disk_serial,
                                               const std::vector<std::string>& macs,
                                               const std::string& tpm_ek = {});

// Computed once on this machine.
const HardwareFingerprint& hardware_fingerprint();

// 64 lowercase hex characters, or "" when no hardware identifier could be read. Computed once.
std::string hardware_id();

// Sorted, deduplicated salted SHA-256 hardware component tokens ("mguid:...", "smbios:...", ...).
std::vector<std::string> hardware_components();

}  // namespace kcds::runtime::identity
