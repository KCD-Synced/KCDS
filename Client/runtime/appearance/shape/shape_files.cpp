#include "shape_files.hpp"

#include <cstdint>
#include <exception>
#include <future>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../core/log.hpp"
#include "../background_jobs.hpp"
#include "../game_skins.hpp"

namespace kcds::runtime::appearance::shape::files {
namespace {

// Files read at the same time.
constexpr std::size_t kMostReading = 2;

struct Read {
  std::shared_ptr<const ShapeFile> file;
  std::string error;
};

struct Known {
  std::shared_future<Read> work;
  std::shared_ptr<const ShapeFile> file;
  // Somebody asked for it since free_idle.
  bool used = true;
};

std::unordered_map<std::string, Known> known;
BackgroundJobs<Read> reading{"shape file", kMostReading};

Read parsed(const std::vector<std::uint8_t>& bytes) {
  auto file = std::make_shared<ShapeFile>();
  Read read;
  try {
    if (parse_shape_file(bytes, *file, read.error)) {
      read.file = std::move(file);
    }
  } catch (const std::exception& problem) {
    read.error = problem.what();
  }
  return read;
}

}  // namespace

bool ready(const std::string& path) {
  auto found = known.find(path);
  if (found == known.end()) {
    if (reading.busy()) {
      return false;
    }
    std::vector<std::uint8_t> bytes = game_skins::read(path, kMostFileBytes);
    if (bytes.empty()) {
      game_client::log("SHAPE %s could not be used: it is not streamed or too long", path.c_str());
      known.try_emplace(path);
      return true;
    }
    auto work = reading.start([bytes = std::move(bytes)] { return parsed(bytes); });
    if (work.valid()) {
      known[path].work = std::move(work);
    }
    return false;
  }
  Known& one = found->second;
  one.used = true;
  if (!one.work.valid()) {
    return true;
  }
  if (!is_done(one.work)) {
    return false;
  }
  const Read read = one.work.get();
  one.work = {};
  one.file = read.file;
  if (!one.file) {
    game_client::log("SHAPE %s could not be used: %s", path.c_str(), read.error.c_str());
  }
  return true;
}

std::shared_ptr<const ShapeFile> at(const std::string& path) {
  const auto found = known.find(path);
  return found == known.end() ? nullptr : found->second.file;
}

void free_idle() {
  reading.free_done();
  std::erase_if(known, [](auto& entry) {
    Known& one = entry.second;
    const bool is_read = one.work.valid() && !is_done(one.work);
    const bool in_use = is_read || one.file.use_count() > 1;
    return !std::exchange(one.used, false) && !in_use;
  });
}

void reset() {
  known.clear();
}

}  // namespace kcds::runtime::appearance::shape::files
