// A mesh prop that casts no shadow (Prop.spawn castShadows: false): the server sends its model with
// ";noshadow" after the mesh's path.
#pragma once

#include <string>

namespace kcds::runtime::props {

inline constexpr char kNoShadow[] = ";noshadow";

// Takes the mark off the model; true when the prop casts shadows (no mark).
inline bool take_shadow_mark(std::string& model) {
  const std::string mark = kNoShadow;
  if (model.size() < mark.size() || model.compare(model.size() - mark.size(), mark.size(), mark)) {
    return true;
  }
  model.erase(model.size() - mark.size());
  return false;
}

// The model as the server sends it again.
inline std::string with_shadow_mark(const std::string& model, bool cast_shadows) {
  return cast_shadows ? model : model + kNoShadow;
}

}  // namespace kcds::runtime::props
