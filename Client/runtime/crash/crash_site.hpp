// The place of a crash as one stable string, "module+0xoffset": the module's lower-cased file name
// and the offset of the faulting instruction from the module's base. The same code gives the same
// string on every run (ASLR moves the base, not the offset), so a report can be searched for and
// grouped by it. Portable and allocation-light so it can be tested away from Windows.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace kcds::runtime::crash {

// "name.dll+0x5edc82" for an address inside a module; the bare "0x7ffc...." when the module is not
// known (empty path) or the address lies below its base. `module_path` may be a full Windows or
// POSIX path or just a file name.
inline std::string crash_site(std::string_view module_path, std::uint64_t address,
                              std::uint64_t module_base) {
  static constexpr char kDigits[] = "0123456789abcdef";
  const auto hex = [](std::uint64_t value) {
    std::string digits;
    do {
      digits.insert(digits.begin(), kDigits[value & 0xf]);
      value >>= 4;
    } while (value != 0);
    return "0x" + digits;
  };

  const std::size_t slash = module_path.find_last_of("\\/");
  const std::string_view file =
      slash == std::string_view::npos ? module_path : module_path.substr(slash + 1);
  if (file.empty() || address < module_base) {
    return hex(address);
  }
  std::string name(file);
  for (char& letter : name) {
    if (letter >= 'A' && letter <= 'Z') {
      letter = static_cast<char>(letter - 'A' + 'a');
    }
  }
  return name + "+" + hex(address - module_base);
}

}  // namespace kcds::runtime::crash
