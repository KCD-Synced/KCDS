#include "camera_setting.hpp"

#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>

namespace kcds::runtime::camera::setting {
namespace {

using view_steps::Limits;
using view_steps::Wheel;

// The settings, once they were read from the file.
std::optional<Limits> current;

std::string folder() {
  const char* base = std::getenv("LOCALAPPDATA");
  return std::string(base ? base : ".") + "\\KCDS";
}

std::string path() {
  return folder() + "\\camera.json";
}

// A number of this file's own writing, or fallback when it is not there.
float number(const std::string& text, const char* name, float fallback) {
  const std::string key = std::string("\"") + name + "\": ";
  const auto at = text.find(key);
  return at == std::string::npos ? fallback : float(std::atof(text.c_str() + at + key.size()));
}

Limits valid(int wheel, float farthest) {
  return {Wheel(std::clamp(wheel, int(Wheel::Off), int(Wheel::Full))),
          std::clamp(farthest, view_steps::kPlayerLeastFarthest, view_steps::kMostFarthest)};
}

Limits read() {
  std::ifstream file(path());
  std::stringstream text;
  text << file.rdbuf();
  return valid(int(number(text.str(), "wheel", float(Wheel::Full))),
               number(text.str(), "maxDistance", view_steps::kMostFarthest));
}

}  // namespace

Limits limits() {
  if (!current) {
    current = read();
  }
  return *current;
}

void set_limits(const Limits& limits) {
  current = valid(int(limits.wheel), limits.farthest);
  CreateDirectoryA(folder().c_str(), nullptr);
  std::ofstream file(path(), std::ios::trunc);
  file << "{\n  \"wheel\": " << int(current->wheel) << ",\n  \"maxDistance\": " << current->farthest
       << "\n}\n";
}

}  // namespace kcds::runtime::camera::setting
