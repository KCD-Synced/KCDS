// How a joint swings that the game itself lets swing (a woman's breasts: a pendulum on a spring),
// and what comes of several wishes for it.
//
// Plain data, no game calls: any thread.
#pragma once

#include <algorithm>
#include <optional>
#include <vector>

namespace kcds::runtime::animation {

// In the game's own units. What is not given stays as the game has it.
struct Swing {
  // Degrees the joint goes at most.
  std::optional<float> angle;
  // How firmly it is pulled back, how soon it comes to rest and how heavily it hangs.
  std::optional<float> stiffness;
  std::optional<float> damping;
  std::optional<float> gravity;
};

// All of them, as the game's pendulum has them.
struct PendulumValues {
  float angle = 0.0f;
  float stiffness = 0.0f;
  float damping = 0.0f;
  float gravity = 0.0f;

  bool operator==(const PendulumValues&) const = default;
};

// A wish and how much of it shows, 0 to 1.
struct SwingShare {
  Swing swing;
  float share = 0.0f;
};

inline float shared_value(float own, const std::vector<SwingShare>& wishes,
                          std::optional<float> Swing::* value) {
  float shares = 0.0f;
  float sum = 0.0f;
  for (const SwingShare& wish : wishes) {
    if (wish.swing.*value && wish.share > 0.0f) {
      shares += wish.share;
      sum += wish.share * *(wish.swing.*value);
    }
  }
  // Wishes that make more than a whole meet in the middle.
  return (own * std::max(0.0f, 1.0f - shares) + sum) / std::max(1.0f, shares);
}

// `own`: how the joint swings by itself.
inline PendulumValues swung(const PendulumValues& own, const std::vector<SwingShare>& wishes) {
  return {shared_value(own.angle, wishes, &Swing::angle),
          shared_value(own.stiffness, wishes, &Swing::stiffness),
          shared_value(own.damping, wishes, &Swing::damping),
          shared_value(own.gravity, wishes, &Swing::gravity)};
}

}  // namespace kcds::runtime::animation
