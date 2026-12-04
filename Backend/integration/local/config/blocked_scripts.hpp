// server.json blockedScripts: the game's own scripts kept from starting in the players' games.
#pragma once

#include <string>
#include <vector>

#include "kcd2s/integration/world_config.hpp"

namespace kcd2s::local::config {

// The paths of a comma-separated list ("kutnohorsko::tarasMura, kutnohorsko/eventPlaces"), each
// written with :: or / between its folders and with or without the game's own
// "brambora::Barbora::" in front. False with a problem for a path that is not a script module's
// or for too many; an empty list is none.
inline bool blocked_scripts(const std::string& list, std::vector<std::string>& paths,
                            std::string& problem) {
  constexpr char kGamePrefix[] = "brambora::Barbora::";
  paths.clear();
  std::size_t start = 0;
  while (start <= list.size()) {
    std::size_t end = list.find(',', start);
    if (end == std::string::npos) {
      end = list.size();
    }
    std::string path;
    for (std::size_t i = start; i < end; ++i) {
      const char c = list[i];
      if (c == ' ' || c == '\t') {
        continue;
      }
      if (c == '/' || c == '\\') {
        path += "::";
      } else {
        path += c;
      }
    }
    if (path.rfind(kGamePrefix, 0) == 0) {
      path.erase(0, sizeof(kGamePrefix) - 1);
    }
    if (!path.empty()) {
      if (!integration::script_path(path)) {
        problem = "blockedScripts: \"" + path +
                  "\" is not a path of the game's scripts (letters, digits, _ and :: or /, up to " +
                  std::to_string(integration::kLongestScriptPath) + " characters)";
        return false;
      }
      paths.push_back(path);
    }
    start = end + 1;
  }
  if (paths.size() > integration::kMostBlockedScripts) {
    problem =
        "blockedScripts: at most " + std::to_string(integration::kMostBlockedScripts) + " paths";
    return false;
  }
  return true;
}

}  // namespace kcd2s::local::config
