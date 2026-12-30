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
using view_steps::Wheel;

constexpr std::size_t kMaxSettingBytes = 65536;

// The settings, once they were read from the file.
std::optional<Limits> current;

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

Limits valid(float wheel, float farthest) {
  const int safe_wheel = std::isfinite(wheel)
                             ? int(std::clamp(wheel, float(Wheel::Off), float(Wheel::Full)))
                             : int(Wheel::Full);
  const float safe_farthest =
      std::isfinite(farthest)
          ? std::clamp(farthest, view_steps::kPlayerLeastFarthest, view_steps::kMostFarthest)
          : view_steps::kMostFarthest;
  return {Wheel(safe_wheel), safe_farthest};
}

Limits read() {
  const std::string file_path = path();
  if (file_path.empty()) {
    return valid(float(Wheel::Full), view_steps::kMostFarthest);
  }
  std::ifstream file(file_path, std::ios::binary);
  if (!file) {
    return valid(float(Wheel::Full), view_steps::kMostFarthest);
  }
  std::string text(kMaxSettingBytes, '\0');
  file.read(text.data(), static_cast<std::streamsize>(text.size()));
  text.resize(static_cast<std::size_t>(file.gcount()));
  return valid(number(text, "wheel", float(Wheel::Full)),
               number(text, "maxDistance", view_steps::kMostFarthest));
}

}  // namespace

Limits limits() {
  if (!current) {
    current = read();
  }
  return *current;
}

void set_limits(const Limits& limits) {
  current = valid(float(limits.wheel), limits.farthest);
  const std::string dir = folder();
  if (dir.empty()) {
    return;
  }
  CreateDirectoryA(dir.c_str(), nullptr);
  std::ofstream file(dir + "\\camera.json", std::ios::trunc);
  if (!file) {
    return;
  }
  file << "{\n  \"wheel\": " << int(current->wheel) << ",\n  \"maxDistance\": " << current->farthest
       << "\n}\n";
}

}  // namespace kcds::runtime::camera::setting
