#include "game_skins.hpp"

#include <chrono>
#include <cstddef>
#include <optional>
#include <utility>

#include "../core/log.hpp"
#include "../native_ui/native_ui.hpp"
#include "mounted_packs.hpp"

namespace kcds::runtime::appearance::game_skins {
namespace {

using Bytes = std::vector<std::uint8_t>;

// ICryPak by byte offset in its vtable: FOpen, FReadRaw, FGetSize, FClose.
constexpr std::size_t kPakOpen = 288;
constexpr std::size_t kPakRead = 304;
constexpr std::size_t kPakSize = 368;
constexpr std::size_t kPakClose = 440;

// A try to close a pack that is still read waits for its readers, so there are few.
constexpr int kMostTries = 3;

using Clock = std::chrono::steady_clock;

void* pak = nullptr;
MountedPacks packs;

template <class Fn>
Fn pak_slot(std::size_t offset) {
  return reinterpret_cast<Fn>((*reinterpret_cast<void***>(pak))[offset / sizeof(void*)]);
}

}  // namespace

void set_pak(void* game_pak) {
  pak = game_pak;
}

Bytes read(const std::string& path, std::size_t most) {
  using Open = void*(__fastcall*)(void* pak, const char* path, const char* mode, unsigned flags);
  using Read = std::size_t(__fastcall*)(void* pak, void* out, std::size_t size, std::size_t count,
                                        void* file);
  using Size = std::size_t(__fastcall*)(void* pak, void* file);
  using Close = int(__fastcall*)(void* pak, void* file);
  void* file = pak ? pak_slot<Open>(kPakOpen)(pak, path.c_str(), "rb", 0) : nullptr;
  if (!file) {
    return {};
  }
  const std::size_t size = pak_slot<Size>(kPakSize)(pak, file);
  Bytes bytes;
  if (size > 0 && size <= most) {
    bytes.resize(size);
    if (pak_slot<Read>(kPakRead)(pak, bytes.data(), 1, size, file) != size) {
      bytes.clear();
    }
  }
  pak_slot<Close>(kPakClose)(pak, file);
  return bytes;
}

bool room() {
  return packs.room();
}

std::string mount(const std::string& file, const Bytes& bytes) {
  std::string pack;
  if (!native_ui::mount_files("_kcds/" + file, "objects/", {{file, bytes}}, &pack)) {
    return {};
  }
  const std::string path = "objects/" + file;
  packs.add(path, std::move(pack), bytes.size());
  return path;
}

void release(const std::string& path) {
  packs.release(path, Clock::now());
}

void free_released() {
  std::optional<MountedPacks::Released> next = packs.next(Clock::now());
  if (!next || native_ui::unmount_files(next->pack)) {
    return;
  }
  if (++next->tries == kMostTries) {
    game_client::log("SKINS the game kept the pack %s", next->pack.c_str());
    return;
  }
  packs.put_back(std::move(*next), Clock::now());
}

}  // namespace kcds::runtime::appearance::game_skins
