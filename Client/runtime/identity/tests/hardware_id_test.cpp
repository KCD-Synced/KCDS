// Deterministic salted multi-component Windows hardware fingerprinting tests.
#include "../hardware_id.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "kcd2s/testkit.hpp"

using namespace kcds::runtime::identity;

namespace {

bool is_hex64(const std::string& s) {
  return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == std::string::npos;
}

}  // namespace

KCD2S_TEST(hardware_id, salted_component_hashing_is_deterministic_and_filters_placeholders) {
  const std::string a = hash_hardware_component("disk", "  S4EMNX0N123456  ");
  const std::string b = hash_hardware_component("disk", "s4emnx0n123456");
  KCD2S_CHECK(!a.empty());
  KCD2S_CHECK_EQ(a, b);
  KCD2S_CHECK(a.rfind("disk:", 0) == 0);
  KCD2S_CHECK(is_hex64(a.substr(5)));
  // Raw serial must never leak into the hashed component token.
  KCD2S_CHECK(a.find("s4emnx0n123456") == std::string::npos);

  // Different prefixes hash with distinct domain salt.
  const std::string other_prefix = hash_hardware_component("board", "s4emnx0n123456");
  KCD2S_CHECK(other_prefix.substr(6) != a.substr(5));

  // Degenerate / placeholder OEM values are ignored.
  for (const char* bad : {"", "   ", "None", "To be filled by O.E.M.", "Default string",
                          "00000000-0000-0000-0000-000000000000",
                          "ffffffffffffffffffffffffffffffff", "00:00:00:00:00:00"}) {
    KCD2S_CHECK(hash_hardware_component("smbios", bad).empty());
  }
}

KCD2S_TEST(hardware_id, build_fingerprint_produces_sorted_components_and_device_hash) {
  const auto fp = build_hardware_fingerprint(
      "11111111-2222-3333-4444-555555555555", "aabbccddeeff00112233445566778899", "MB-SERIAL-99",
      "NVME-001122", {"aa11bb22cc33", "AA11BB22CC33", "dd44ee55ff66"}, "TPM-EK-HASH");
  KCD2S_CHECK(is_hex64(fp.device));
  // 1 mguid + 1 smbios + 1 board + 1 disk + 2 deduplicated macs + 1 tpm = 7
  KCD2S_CHECK_EQ(fp.components.size(), std::size_t{7});
  KCD2S_CHECK(std::is_sorted(fp.components.begin(), fp.components.end()));

  // Fallback device hash works even when MachineGuid and SMBIOS are missing.
  const auto fallback =
      build_hardware_fingerprint("", "", "MB-ONLY", "DISK-ONLY", {"112233445566"});
  KCD2S_CHECK(is_hex64(fallback.device));
  KCD2S_CHECK_EQ(fallback.components.size(), std::size_t{3});
}

KCD2S_TEST(hardware_id, live_machine_fingerprint_returns_valid_hashes) {
  const auto& fp = hardware_fingerprint();
  KCD2S_CHECK_EQ(fp.device, hardware_id());
  KCD2S_CHECK(fp.components == hardware_components());
  // On any real Windows workstation/CI runner, at least MachineGuid or disk/MAC is present.
  KCD2S_CHECK(is_hex64(fp.device));
  KCD2S_CHECK(!fp.components.empty());
  for (const std::string& comp : fp.components) {
    const auto colon = comp.find(':');
    KCD2S_CHECK(colon != std::string::npos);
    if (colon != std::string::npos) {
      KCD2S_CHECK(is_hex64(comp.substr(colon + 1)));
    }
  }
}
