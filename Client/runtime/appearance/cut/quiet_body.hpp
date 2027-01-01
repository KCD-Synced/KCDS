#pragma once

#include <optional>
#include <utility>
#include <vector>

namespace kcds::runtime::appearance::cut {

// Tells when skins may be made ready beside the pieces of a body: once the game has not dressed it
// for some frames.
class QuietBody {
 public:
  // Every frame in which a skin is asked for or lies ready beside a piece: whether one was asked
  // for since the frame before, whether the game binds or takes off pieces, and the items the body
  // wears. Other clothes only show in the pieces some frames later. True when the body is being
  // dressed.
  bool frame(bool asked, bool binding, std::vector<void*> clothes) {
    const bool changed = clothes_ && *clothes_ != clothes;
    clothes_ = std::move(clothes);
    const bool dressed = binding || changed;
    frames_ = asked && !dressed ? frames_ + 1 : 0;
    return dressed;
  }

  bool quiet() const {
    return frames_ >= kFrames;
  }

 private:
  static constexpr int kFrames = 5;
  int frames_ = 0;
  std::optional<std::vector<void*>> clothes_;
};

}  // namespace kcds::runtime::appearance::cut
