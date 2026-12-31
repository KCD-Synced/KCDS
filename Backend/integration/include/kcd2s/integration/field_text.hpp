// Reading the text of the NetworkPlayer fields that hold a list of entries.
#pragma once

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <system_error>
#include <vector>

namespace kcd2s::integration::field_text {

// The parts between the separators, empty ones too: always at least one.
inline std::vector<std::string_view> split(std::string_view text, char separator) {
  std::vector<std::string_view> parts;
  std::size_t start = 0;
  for (std::size_t at = 0; at <= text.size(); ++at) {
    if (at == text.size() || text[at] == separator) {
      parts.push_back(text.substr(start, at - start));
      start = at + 1;
    }
  }
  return parts;
}

// False unless all of the text is one whole number from `low` to `high`.
inline bool read_number(std::string_view text, std::int64_t low, std::int64_t high,
                        std::int64_t& value) {
  const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
  return result.ec == std::errc() && result.ptr == text.data() + text.size() && value >= low &&
         value <= high;
}

}  // namespace kcd2s::integration::field_text
