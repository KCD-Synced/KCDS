#pragma once

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace kcds::runtime::assets::memory_paks {

// CryPak identifies an archive by name. A new mount needs a new name even when an older
// archive already owns exactly the bytes it will read.
class MemoryPakRegistry {
 public:
  using Bytes = std::vector<std::uint8_t>;

  struct Limits {
    std::size_t bytes = 512u * 1024 * 1024;
    std::size_t blocks = 16384;
    std::size_t generations = 65536;
  };

  struct Stats {
    std::size_t bytes;
    std::size_t blocks;
    std::size_t generations;
  };

  // IMemoryBlock's layout. Only CryPak changes the reference count. The registry owns the
  // block and its immutable bytes, so the count starts high enough to prevent engine deletion.
  struct Block {
    static constexpr std::int32_t kInitialReferences = 0x3FFFFFFF;
    void* const* vtable;
    volatile std::int32_t references = kInitialReferences;
    std::uint32_t padding = 0;
    const std::uint8_t* data;
    std::int32_t size;

    bool copy(void* destination, std::size_t offset, std::size_t count) const {
      const auto length = static_cast<std::size_t>(size);
      if (offset > length || count > length - offset || (count && !destination)) {
        return false;
      }
      if (count) {
        std::memcpy(destination, data + offset, count);
      }
      return true;
    }
  };

  explicit MemoryPakRegistry(Limits limits, void* const* vtable = nullptr)
      : limits_(limits), vtable_(vtable) {
  }

  static bool valid_size(std::size_t size) {
    return size > 0 && size <= INT32_MAX;
  }

  Stats stats() const {
    std::lock_guard lock(mutex_);
    return {bytes_, blocks_.size(), names_.size()};
  }

  // Compare addresses only. The game's cache may contain an unrelated pointer.
  bool owns(const void* pointer) const {
    std::lock_guard lock(mutex_);
    return blocks_.contains(pointer);
  }

  std::string provide_virtual(const std::string& key, Bytes&& bytes) {
    return publish(key, std::move(bytes), true);
  }

  bool provide(const std::string& path_end, Bytes&& bytes) {
    return !publish(path_end, std::move(bytes), false).empty();
  }

  bool discard_virtual(const std::string& name) {
    std::lock_guard lock(mutex_);
    const auto found = names_.find(normalize(name));
    if (found == names_.end() || !found->second.is_virtual || found->second.mounted ||
        found->second.opening) {
      return false;
    }
    Backing& backing = *found->second.backing;
    names_.erase(found);
    --backing.names;
    reclaim_unused(backing);
    return true;
  }

  // Closes a mounted virtual pack: `close` has the game close its archive. The game also says yes
  // for a pack it does not find, so only a reference it gives back counts. The bytes are freed with
  // the last one. False when the game kept the pack.
  template <typename Close>
  bool close_virtual(const std::string& name, Close&& close) {
    std::unique_lock lock(mutex_);
    const std::string wanted = normalize(name);
    const auto found = names_.find(wanted);
    if (closed_ || found == names_.end() || !found->second.is_virtual || !found->second.mounted ||
        found->second.opening) {
      return false;
    }
    const std::uint64_t generation = found->second.number;
    const std::int32_t held = found->second.backing->block.references;
    lock.unlock();
    const bool gone = close();
    lock.lock();
    const auto current = names_.find(wanted);
    if (!gone || current == names_.end() || current->second.number != generation) {
      return false;
    }
    Backing& backing = *current->second.backing;
    if (backing.block.references >= held) {
      return false;
    }
    names_.erase(current);
    --backing.names;
    backing.closed = !backing.names;
    reclaim_closed();
    return true;
  }

  // A missing name falls through to the game's public open. Keep a separate reference while
  // inside CryPak, which may call owns() or open another pack on this thread.
  template <typename Open>
  std::optional<char> open(const std::string& path, Open&& inner) {
    const std::string wanted = normalize(path);
    std::unique_lock lock(mutex_);
    const auto found = find_name(wanted);
    if (closed_ || found == names_.end()) {
      return std::nullopt;
    }
    const std::string name = found->first;
    const auto generation = found->second.number;
    Backing& backing = *found->second.backing;
    ++found->second.opening;
    ++backing.opening;
    ++opening_;
    lock.unlock();
    const char opened = inner(&backing.block);
    lock.lock();
    --opening_;
    --backing.opening;
    // A failed call normally returns every reference. If the count is still different after
    // all concurrent opens finish, the engine may have kept the block despite the failure.
    if (!backing.live &&
        (opened || (!backing.opening && backing.block.references != Block::kInitialReferences))) {
      backing.live = true;
      has_live_blocks_ = true;
    }
    // A Studio path can be replaced during the open. A virtual name lasts until its last
    // failed attempt, or until close_virtual once any attempt succeeds.
    const auto current = names_.find(name);
    if (current != names_.end() && current->second.number == generation) {
      Mount& mount = current->second;
      --mount.opening;
      mount.mounted = mount.mounted || opened != 0;
      if (mount.is_virtual && !mount.mounted && !mount.opening) {
        names_.erase(current);
        --backing.names;
      }
    }
    reclaim_unused(backing);
    return opened;
  }

  // A swap request can still be refused by the loader. Leave the registry open until it
  // actually asks the payload to stop.
  bool can_unload() {
    std::lock_guard lock(mutex_);
    reclaim_closed();
    return !opening_ && !has_live_blocks_;
  }

  // Close the handoff window under the same lock as open(). A live archive can call the
  // payload's vtable even after the loader pauses its hooks.
  bool prepare_unload() {
    std::lock_guard lock(mutex_);
    reclaim_closed();
    if (opening_ || has_live_blocks_) {
      return false;
    }
    closed_ = true;
    return true;
  }

 private:
  struct Backing {
    const Bytes bytes;
    Block block{};
    std::uint64_t hash;
    std::size_t names = 0;
    std::size_t opening = 0;
    bool live = false;
    // The game closed its last pack, though it can still hold references.
    bool closed = false;

    Backing(Bytes&& data, std::uint64_t digest, void* const* vtable)
        : bytes(std::move(data)), hash(digest) {
      block.vtable = vtable;
      block.data = bytes.data();
      block.size = static_cast<std::int32_t>(bytes.size());
    }
  };

  struct Mount {
    Backing* backing;
    std::uint64_t number;
    bool is_virtual;
    std::size_t opening = 0;
    bool mounted = false;
  };

  static std::string normalize(std::string path) {
    for (char& c : path) {
      c = c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return path;
  }

  using Names = std::unordered_map<std::string, Mount>;
  Names::iterator find_name(const std::string& path) {
    const auto start = path.find(kPrefix);
    if (start != std::string::npos) {
      const auto found = start == 0 ? names_.find(path) : names_.find(path.substr(start));
      if (found != names_.end()) {
        return found;
      }
    }
    // Only Studio registers path ends. Look up their lengths independently of the number
    // of virtual packs, preserving newest-first precedence for overlapping suffixes.
    auto latest = names_.end();
    for (const auto length : suffix_lengths_) {
      if (length > path.size()) {
        break;
      }
      const auto found = names_.find(path.substr(path.size() - length));
      if (found != names_.end() &&
          (latest == names_.end() || latest->second.number < found->second.number)) {
        latest = found;
      }
    }
    return latest;
  }

  std::string publish(const std::string& key, Bytes&& bytes, bool is_virtual) {
    if (!valid_size(bytes.size()) || bytes.size() > limits_.bytes || key.empty() ||
        key.size() > 2048 || key.find('\0') != std::string::npos) {
      return {};
    }
    // FNV-1a only selects candidates. Equality always checks every byte.
    std::uint64_t hash = 14695981039346656037ull;
    for (const auto byte : bytes) {
      hash ^= byte;
      hash *= 1099511628211ull;
    }
    std::lock_guard lock(mutex_);
    if (closed_ || next_ == UINT64_MAX) {
      return {};
    }
    reclaim_closed();
    std::string name = is_virtual ? kPrefix + std::to_string(next_) + "\\" + key + ".pak" : key;
    std::replace(name.begin(), name.end(), '/', '\\');
    const std::string normalized = normalize(name);
    const auto previous = names_.find(normalized);
    if ((previous == names_.end() && names_.size() >= limits_.generations) ||
        (previous != names_.end() && (is_virtual || previous->second.is_virtual))) {
      return {};
    }
    Backing* backing = nullptr;
    const auto [first, last] = contents_.equal_range(hash);
    for (auto it = first; it != last; ++it) {
      if (it->second.bytes == bytes) {
        backing = &it->second;
        break;
      }
    }
    if (!backing) {
      if (blocks_.size() >= limits_.blocks || bytes.size() > limits_.bytes - bytes_) {
        return {};
      }
      // Zip builders can leave considerable spare capacity. Retain only the admitted bytes.
      if (bytes.capacity() != bytes.size()) {
        bytes = Bytes(bytes.begin(), bytes.end());
      }
      const auto entry = contents_.emplace(std::piecewise_construct, std::forward_as_tuple(hash),
                                           std::forward_as_tuple(std::move(bytes), hash, vtable_));
      backing = &entry->second;
      blocks_.insert(&backing->block);
      bytes_ += backing->bytes.size();
    }
    Backing* old = previous == names_.end() ? nullptr : previous->second.backing;
    if (!is_virtual) {
      suffix_lengths_.insert(normalized.size());
    }
    backing->closed = false;
    names_.insert_or_assign(normalized, Mount{backing, next_++, is_virtual});
    ++backing->names;
    if (old) {
      --old->names;
      reclaim_unused(*old);
    }
    return name;
  }

  // Frees what the game has given back since its pack was closed.
  void reclaim_closed() {
    has_live_blocks_ = false;
    for (auto it = contents_.begin(); it != contents_.end();) {
      Backing& backing = it->second;
      const bool returned = backing.closed && !backing.names && !backing.opening &&
                            backing.block.references == Block::kInitialReferences;
      has_live_blocks_ = has_live_blocks_ || (backing.live && !returned);
      if (returned) {
        bytes_ -= backing.bytes.size();
        blocks_.erase(&backing.block);
        it = contents_.erase(it);
      } else {
        ++it;
      }
    }
  }

  void reclaim_unused(Backing& backing) {
    if (backing.names || backing.opening || backing.live) {
      return;
    }
    const auto [first, last] = contents_.equal_range(backing.hash);
    for (auto it = first; it != last; ++it) {
      if (&it->second == &backing) {
        bytes_ -= backing.bytes.size();
        blocks_.erase(&backing.block);
        contents_.erase(it);
        return;
      }
    }
  }

  static constexpr const char* kPrefix = "kcds-memory\\";
  const Limits limits_;
  void* const* vtable_;
  mutable std::mutex mutex_;
  // Rehashing a node-based map leaves every IMemoryBlock at its original address.
  std::unordered_multimap<std::uint64_t, Backing> contents_;
  std::unordered_set<const void*> blocks_;
  Names names_;
  std::set<std::size_t> suffix_lengths_;
  std::uint64_t next_ = 1;
  std::size_t bytes_ = 0;
  std::size_t opening_ = 0;
  bool has_live_blocks_ = false;
  bool closed_ = false;
};

}  // namespace kcds::runtime::assets::memory_paks
