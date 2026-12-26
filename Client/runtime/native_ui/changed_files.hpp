// Which of a resource's streamed or replacing files still have to be mounted. The game keeps every
// pack open until it ends, also when the player leaves for the main menu and joins again, so the
// files a resource sends may be read already (nothing changed), may be there in an older version
// (the server's files changed meanwhile), or another resource's file may stand at their path.
//
// Only the files the game does not read as sent go into a new pack: a pack opened later comes
// before the older ones. A rejoin without changes mounts nothing.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace kcds::runtime::native_ui {

using FileBytes = std::vector<std::uint8_t>;
// A pack's entries: the path below its folder, and the bytes.
using PackEntries = std::vector<std::pair<std::string, FileBytes>>;

// The files to mount, by top folder ("objects/"), of files by game path ("objects/a/b.cgf").
// reads(path, bytes): whether the game reads exactly these bytes at the path now.
inline std::map<std::string, PackEntries> files_to_mount(
    const std::map<std::string, FileBytes>& files,
    const std::function<bool(const std::string&, const FileBytes&)>& reads) {
  std::map<std::string, PackEntries> folders;
  for (const auto& [path, bytes] : files) {
    const std::size_t top = path.find('/');
    if (top == std::string::npos || top == 0 || reads(path, bytes)) {
      continue;
    }
    folders[path.substr(0, top + 1)].emplace_back(path.substr(top + 1), bytes);
  }
  return folders;
}

}  // namespace kcds::runtime::native_ui
