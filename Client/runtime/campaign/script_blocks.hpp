// Whether one of the game's script modules is among the server's blocked scripts.
#pragma once

#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace kcds::runtime::campaign {

// The game names its modules after their place under its quest folder, behind this.
inline constexpr std::string_view kGameScripts = "brambora::Barbora::";

inline bool same_letters(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

// The blocked path a module comes under (the module itself or one it is inside), or nullptr.
// Paths compare without case, the game's own prefix left out.
inline const std::string* blocked_by(std::string_view module,
                                     const std::vector<std::string>& blocked) {
  if (module.substr(0, kGameScripts.size()) == kGameScripts) {
    module.remove_prefix(kGameScripts.size());
  }
  for (const std::string& path : blocked) {
    if (module.size() < path.size()) {
      continue;
    }
    const bool whole = module.size() == path.size();
    const bool inside = !whole && module.substr(path.size(), 2) == "::";
    if ((whole || inside) && same_letters(module.substr(0, path.size()), path)) {
      return &path;
    }
  }
  return nullptr;
}

}  // namespace kcds::runtime::campaign
