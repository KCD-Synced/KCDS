#pragma once
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>

// A lead rope a player holds (Player.setLeadRope): from a joint of the player's body to a joint
// of another body (a player, an NPC or a horse), drawn every frame by every client. The
// NetworkPlayer field `leadRope` carries it to every client, a player who joins later too, as
// text: "<target network id>|<the holder's joint>|<the target's joint>|<length in metres>"
// ("12|RightHand|Spine|2.50"), "" for none.
namespace kcd2s::integration {

struct LeadRope {
  std::uint32_t target = 0;
  std::string from = "RightHand";
  std::string to = "Spine";
  float length = 2.5f;
};

inline constexpr float kLeadRopeShortest = 0.5f;
inline constexpr float kLeadRopeLongest = 20.0f;
inline constexpr std::size_t kLeadRopeJointMax = 48;

// A joint's name: printable, no '|', at most kLeadRopeJointMax characters.
inline bool lead_rope_joint_fits(const std::string& joint) {
  if (joint.empty() || joint.size() > kLeadRopeJointMax) {
    return false;
  }
  for (const char c : joint) {
    if (c < 0x20 || c > 0x7e || c == '|') {
      return false;
    }
  }
  return true;
}

inline bool lead_rope_fits(const LeadRope& rope) {
  return rope.target != 0 && lead_rope_joint_fits(rope.from) && lead_rope_joint_fits(rope.to) &&
         rope.length >= kLeadRopeShortest && rope.length <= kLeadRopeLongest;
}

inline std::string lead_rope_field(const LeadRope& rope) {
  char length[32];
  std::snprintf(length, sizeof(length), "%.2f", double(rope.length));
  return std::to_string(rope.target) + "|" + rope.from + "|" + rope.to + "|" + length;
}

// The rope of a field's text; nullopt for "" and for anything that does not fit.
inline std::optional<LeadRope> lead_rope_of(const std::string& field) {
  const std::size_t first = field.find('|');
  const std::size_t second = first == std::string::npos ? first : field.find('|', first + 1);
  const std::size_t third = second == std::string::npos ? second : field.find('|', second + 1);
  if (third == std::string::npos || field.find('|', third + 1) != std::string::npos) {
    return std::nullopt;
  }
  LeadRope rope;
  const std::string target = field.substr(0, first);
  char* end = nullptr;
  const unsigned long long id = std::strtoull(target.c_str(), &end, 10);
  if (target.empty() || *end != '\0' || id == 0 || id > 0xffffffffull) {
    return std::nullopt;
  }
  rope.target = std::uint32_t(id);
  rope.from = field.substr(first + 1, second - first - 1);
  rope.to = field.substr(second + 1, third - second - 1);
  const std::string length = field.substr(third + 1);
  rope.length = std::strtof(length.c_str(), &end);
  if (length.empty() || *end != '\0' || !lead_rope_fits(rope)) {
    return std::nullopt;
  }
  return rope;
}

// A rope tying a horse or an NPC (an animal) to a point in the world (Horse.setTether,
// Npc.setTether): from a joint of its body to the point, drawn every frame by every client like a
// lead rope. The NetworkHorse and NetworkNpc field `tether` carries it as text: "<the body's
// joint>|<x>|<y>|<z>|<length in metres>" ("Jaw|512.40|-88.10|34.25|2.00"), the joint "" for the
// head (a horse's bit), the whole field "" for none.
struct Tether {
  std::string at;
  float x = 0;
  float y = 0;
  float z = 0;
  float length = 2.0f;
};

// The farthest a tether's point lies from the world's origin, metres.
inline constexpr float kTetherFarthest = 100000.0f;

inline bool tether_fits(const Tether& tether) {
  const auto coordinate = [](float v) {
    return std::isfinite(v) && std::fabs(v) <= kTetherFarthest;
  };
  return (tether.at.empty() || lead_rope_joint_fits(tether.at)) && coordinate(tether.x) &&
         coordinate(tether.y) && coordinate(tether.z) && tether.length >= kLeadRopeShortest &&
         tether.length <= kLeadRopeLongest;
}

inline std::string tether_field(const Tether& tether) {
  char text[128];
  std::snprintf(text, sizeof(text), "|%.2f|%.2f|%.2f|%.2f", double(tether.x), double(tether.y),
                double(tether.z), double(tether.length));
  return tether.at + text;
}

// The tether of a field's text; nullopt for "" and for anything that does not fit.
inline std::optional<Tether> tether_of(const std::string& field) {
  std::size_t bars[4];
  std::size_t from = 0;
  for (std::size_t& bar : bars) {
    bar = field.find('|', from);
    if (bar == std::string::npos) {
      return std::nullopt;
    }
    from = bar + 1;
  }
  if (field.find('|', from) != std::string::npos) {
    return std::nullopt;
  }
  Tether tether;
  tether.at = field.substr(0, bars[0]);
  float* values[4] = {&tether.x, &tether.y, &tether.z, &tether.length};
  for (int i = 0; i < 4; ++i) {
    const std::size_t end_at = i < 3 ? bars[i + 1] : field.size();
    const std::string number = field.substr(bars[i] + 1, end_at - bars[i] - 1);
    char* end = nullptr;
    *values[i] = std::strtof(number.c_str(), &end);
    if (number.empty() || *end != '\0') {
      return std::nullopt;
    }
  }
  if (!tether_fits(tether)) {
    return std::nullopt;
  }
  return tether;
}

}  // namespace kcd2s::integration
