// Preview entities taken out of the world a few frames after they were hidden (ghosts.hpp).
//
// The render thread compiles the views of the frame before the one the engine thread is in, and
// a mesh it could not compile is kept in the views' lists frame after frame; when it fails often,
// the renderer asks the mesh's render node for its name. An entity removed while a view still holds
// its mesh leaves that render node freed under the render thread, and the game crashes there. A
// hidden entity is in no new view, so it is removed once the views made before it was hidden are
// done.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace kcds::runtime::props::retired {

// The frames a hidden entity stands before it is removed: the render thread is one or two frames
// behind the engine thread, the rest is margin.
inline constexpr std::uint64_t kRetireFrames = 8;

class Queue {
 public:
  // The entity of that name was hidden on that frame.
  void add(std::string name, std::uint64_t frame) {
    waiting_.push_back({std::move(name), frame + kRetireFrames});
  }

  // The names whose time came by that frame, in the order they were hidden; they leave the queue.
  std::vector<std::string> take_due(std::uint64_t frame) {
    std::vector<std::string> due;
    std::size_t kept = 0;
    for (std::size_t i = 0; i < waiting_.size(); ++i) {
      if (waiting_[i].due <= frame) {
        due.push_back(std::move(waiting_[i].name));
      } else {
        if (kept != i) {
          waiting_[kept] = std::move(waiting_[i]);
        }
        ++kept;
      }
    }
    waiting_.resize(kept);
    return due;
  }

  std::size_t size() const {
    return waiting_.size();
  }

 private:
  struct Waiting {
    std::string name;
    std::uint64_t due = 0;
  };
  std::vector<Waiting> waiting_;
};

}  // namespace kcds::runtime::props::retired
