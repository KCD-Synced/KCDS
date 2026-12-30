#include "camera_setting.hpp"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <string>

namespace kcds::runtime::camera::setting {
namespace {

using view_steps::Limits;
using view_steps::Side;
using view_steps::Wheel;

constexpr std::size_t kMaxSettingBytes = 65536;

// The settings, once they were read from the file.
std::optional<Choices> current;

std::string folder() {
  const char* base = std::getenv("LOCALAPPDATA");
  if (!base || !*base) {
    return {};
  }
  return std::string(base) + "\\KCDS";
}

std::string path() {
  const std::string dir = folder();
  return dir.empty() ? std::string() : dir + "\\camera.json";
}

// A number of this file's own writing, or fallback when it is not there.
float number(const std::string& text, const char* name, float fallback) {
  const std::string key = std::string("\"") + name + "\": ";
  const auto at = text.find(key);
  return at == std::string::npos ? fallback : float(std::atof(text.c_str() + at + key.size()));
}

// The value of an enumeration that runs from 0 to last, or fallback for a number that is none.
template <class Kind>
Kind one_of(float value, Kind last, Kind fallback) {
  return std::isfinite(value) ? Kind(std::clamp(value, 0.0f, float(last))) : fallback;
}

Limits valid(float wheel, float farthest) {
  const float safe_farthest =
      std::isfinite(farthest)
          ? std::clamp(farthest, view_steps::kPlayerLeastFarthest, view_steps::kMostFarthest)
          : view_steps::kMostFarthest;
  return {one_of(wheel, Wheel::Full, Wheel::Full), safe_farthest};
}

Choices read() {
  const std::string file_path = path();
  if (file_path.empty()) {
    return {};
  }
  std::ifstream file(file_path, std::ios::binary);
  if (!file) {
    return {};
  }
  std::string text(kMaxSettingBytes, '\0');
  file.read(text.data(), static_cast<std::streamsize>(text.size()));
  text.resize(static_cast<std::size_t>(file.gcount()));
  Choices read;
  read.limits = valid(number(text, "wheel", float(read.limits.wheel)),
                      number(text, "maxDistance", read.limits.farthest));
  read.side = one_of(number(text, "shoulder", float(read.side)), Side::Middle, read.side);
  read.free_movement = number(text, "freeMovement", 0.0f) == 1.0f;
  return read;
}

}  // namespace

Choices choices() {
  if (!current) {
    current = read();
  }
  return *current;
}

void set(const Choices& choices) {
  current = choices;
  current->limits = valid(float(choices.limits.wheel), choices.limits.farthest);
  const std::string dir = folder();
  if (dir.empty()) {
    return;
  }
  CreateDirectoryA(dir.c_str(), nullptr);
  std::ofstream file(dir + "\\camera.json", std::ios::trunc);
  if (!file) {
    return;
  }
  file << "{\n  \"wheel\": " << int(current->limits.wheel)
       << ",\n  \"maxDistance\": " << current->limits.farthest
       << ",\n  \"shoulder\": " << int(current->side)
       << ",\n  \"freeMovement\": " << int(current->free_movement) << "\n}\n";
}

}  // namespace kcds::runtime::camera::setting
