// Cuts in the clothes a player wears (Player.cutModel): the server keeps them in the
// NetworkPlayer field "modelCuts", which every game reads for that player's body and cuts the
// piece worn there (Client/runtime/appearance/cut/worn_cut.hpp). A game that already shows the
// body when a cut is added opens it over its duration; one that meets the body later shows it done.
// A script can also lead the blades stretch by stretch (Player.continueCut): the entry then says
// how far they go now, and changes under the same id. What changes that often is kept apart, in the
// field "modelCutSteps", so that the lines are not sent again with every stretch.
//
// The field: "" for none, else one entry per cut in the order they were made, ';' between them:
//   <id>|<model>|<closed>|<duration>|<depth>|<origin>|<right>|<up>|<points>[|<look>[|<fate>]]
// <id> counts the player's cuts from 1; <model> the file name of the worn piece's model
// ("coat01_torso.skin"); <closed> 1 when the line returns to its first point, else what falls
// where it goes from edge to edge: 0 right of it, 2 left of it, 3 the smaller part; <duration> in
// milliseconds, empty for a cut that waits on its way; <depth> in millimetres; <origin>
// x,y,z in millimetres in the model's own space; <right> and <up> x,y,z in ten-thousandths, the
// axes of the plane the line is drawn on, right times up pointing out of the cloth; <points> x,y
// pairs in tenths of a millimetre along those axes, ' ' between them; <look> what the script tuned,
// <key>=<value in ten-thousandths> with ',' between them (kCutLooks), left out when it tuned
// nothing; <fate> what becomes of the piece cut off when it does not just fall: "gone", or
// <player>,<hand> for the player who holds it, <hand> 1 for the left; <look> may be empty then.
//
// The steps: one entry per cut that waits, in the same order, ';' between them:
//   <id>,<duration>,<reach>
// <reach> in tenths of a millimetre from the line's start: how far the blades go in that time.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "kcd2s/integration/field_text.hpp"

namespace kcd2s::integration {

// The most a game takes; the server allows less until a script asks for more (model_cuts.cjs). The
// field has room beyond its 32000: what is there can always be ended or given into a hand.
inline constexpr std::size_t kMaxModelCutsField = 40960;
inline constexpr std::size_t kMaxModelCutSteps = 8000;
inline constexpr std::size_t kMaxModelCuts = 256;
inline constexpr std::size_t kMaxCutPoints = 512;
inline constexpr std::size_t kMaxCutModel = 96;
inline constexpr std::int64_t kMaxCutDurationMs = 60000;
inline constexpr std::int64_t kMaxCutDepthMm = 600;
// How far a cut may lie from the model's origin and reach along its plane (metres).
inline constexpr float kMaxCutReach = 3.0f;
// The longest way along a line (metres).
inline constexpr std::int64_t kMaxCutWay = 1000;

// How a cut opens and how its piece falls, in metres, kilograms and seconds.
struct CutLook {
  // How far each side draws back at the widest place, and the share of the line's length it may be.
  float gape = 0.022f;
  float gape_share = 0.075f;
  // How far the edges lift off the body, and how far a piece that is cut off leans out.
  float lift = 0.006f;
  float lean = 0.02f;
  // The distance from the line at which the opening has died down to a third.
  float softness = 0.05f;
  // The length of line over which the cloth behind the blades opens.
  float lag = 0.05f;
  // The piece cut off: its weight, how fast it leaves the body and how long it lies.
  float weight = 0.15f;
  float speed = 0.25f;
  float stays = 120.0f;
};

struct CutLookKey {
  std::string_view name;
  float CutLook::* value;
  float low;
  float high;
};

// The keys of <look>, as Backend/scripting/runtimes/js/appearance/model_cuts.cjs writes them.
inline constexpr std::array<CutLookKey, 9> kCutLooks{{
    {"gape", &CutLook::gape, 0.0f, 0.2f},
    {"share", &CutLook::gape_share, 0.0f, 0.5f},
    {"lift", &CutLook::lift, 0.0f, 0.05f},
    {"lean", &CutLook::lean, 0.0f, 0.2f},
    {"soft", &CutLook::softness, 0.005f, 0.3f},
    {"lag", &CutLook::lag, 0.005f, 1.0f},
    {"weight", &CutLook::weight, 0.01f, 20.0f},
    {"speed", &CutLook::speed, 0.0f, 3.0f},
    {"stays", &CutLook::stays, 1.0f, 600.0f},
}};

// What an open line from edge to edge takes off, seen in the direction it is drawn.
enum class CutFalls : std::uint8_t { Right, Left, Smaller };

// What becomes of a piece cut off: it falls, hangs from the hand of the player `holder`, or is
// gone.
struct PieceFate {
  bool gone = false;
  std::uint32_t holder = 0;
  bool left = false;

  friend bool operator==(const PieceFate&, const PieceFate&) = default;
};

struct ModelCut {
  std::uint32_t id = 0;
  std::string model;
  bool closed = false;
  CutFalls falls = CutFalls::Right;
  float duration = 0.0f;
  // How far along the line the blades go for now (metres); below 0 they do all of it.
  float reach = -1.0f;
  float depth = 0.0f;
  std::array<float, 3> origin{};
  std::array<float, 3> right{-1, 0, 0};
  std::array<float, 3> up{0, 0, 1};
  std::vector<std::array<float, 2>> points;
  CutLook look;
  PieceFate fate;
};

namespace detail {

template <std::size_t N>
bool cut_numbers(std::string_view text, double scale, float limit, std::array<float, N>& out) {
  const auto parts = field_text::split(text, ',');
  if (parts.size() != N) {
    return false;
  }
  const auto most = std::int64_t(double(limit) * scale);
  for (std::size_t index = 0; index < N; ++index) {
    std::int64_t value = 0;
    if (!field_text::read_number(parts[index], -most, most, value)) {
      return false;
    }
    out[index] = float(double(value) / scale);
  }
  return true;
}

// A plain file name of a skin: no folders, nothing that could name another file.
inline bool cut_model(std::string_view model) {
  constexpr std::string_view kEnding = ".skin";
  if (model.size() <= kEnding.size() || model.size() > kMaxCutModel ||
      model.substr(model.size() - kEnding.size()) != kEnding) {
    return false;
  }
  for (const char c : model.substr(0, model.size() - kEnding.size())) {
    const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    const bool digit = c >= '0' && c <= '9';
    if (!letter && !digit && c != '_' && c != '-') {
      return false;
    }
  }
  return true;
}

inline float cut_dot(const std::array<float, 3>& a, const std::array<float, 3>& b) {
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

inline bool cut_axes(const std::array<float, 3>& right, const std::array<float, 3>& up) {
  return std::fabs(cut_dot(right, right) - 1.0f) < 0.01f &&
         std::fabs(cut_dot(up, up) - 1.0f) < 0.01f && std::fabs(cut_dot(right, up)) < 0.01f;
}

inline bool parse_cut_look(std::string_view text, CutLook& look) {
  for (const std::string_view part : field_text::split(text, ',')) {
    const std::size_t equals = part.find('=');
    if (equals == std::string_view::npos) {
      return false;
    }
    const auto key = std::find_if(kCutLooks.begin(), kCutLooks.end(), [&](const CutLookKey& one) {
      return one.name == part.substr(0, equals);
    });
    std::int64_t value = 0;
    if (key == kCutLooks.end() ||
        !field_text::read_number(part.substr(equals + 1), std::llround(key->low * 10000.0),
                                 std::llround(key->high * 10000.0), value)) {
      return false;
    }
    look.*key->value = float(double(value) / 10000.0);
  }
  return true;
}

inline bool parse_piece_fate(std::string_view text, PieceFate& fate) {
  if (text == "gone") {
    fate.gone = true;
    return true;
  }
  const auto parts = field_text::split(text, ',');
  std::int64_t holder = 0;
  std::int64_t left = 0;
  if (parts.size() != 2 || !field_text::read_number(parts[0], 1, 0xFFFFFFFF, holder) ||
      !field_text::read_number(parts[1], 0, 1, left)) {
    return false;
  }
  fate.holder = std::uint32_t(holder);
  fate.left = left == 1;
  return true;
}

// Takes the first of the entries left in `steps`.
inline bool parse_cut_step(std::string_view& steps, ModelCut& cut) {
  const std::size_t end = std::min(steps.find(';'), steps.size());
  const auto parts = field_text::split(steps.substr(0, end), ',');
  std::int64_t id = 0;
  std::int64_t duration = 0;
  std::int64_t reach = 0;
  const bool another_follows = end < steps.size();
  if (parts.size() != 3 || (another_follows && end + 1 == steps.size()) ||
      !field_text::read_number(parts[0], cut.id, cut.id, id) ||
      !field_text::read_number(parts[1], 0, kMaxCutDurationMs, duration) ||
      !field_text::read_number(parts[2], 0, kMaxCutWay * 10000, reach)) {
    return false;
  }
  cut.duration = float(duration) / 1000.0f;
  cut.reach = float(double(reach) / 10000.0);
  steps.remove_prefix(std::min(end + 1, steps.size()));
  return true;
}

inline bool parse_cut(std::string_view text, std::string_view& steps, ModelCut& cut) {
  const auto parts = field_text::split(text, '|');
  std::int64_t id = 0;
  std::int64_t closed = 0;
  std::int64_t duration = 0;
  std::int64_t depth = 0;
  if (parts.size() < 9 || parts.size() > 11 ||
      !field_text::read_number(parts[0], 1, 0x7FFFFFFF, id) || !cut_model(parts[1]) ||
      !field_text::read_number(parts[2], 0, 3, closed) ||
      (!parts[3].empty() && !field_text::read_number(parts[3], 0, kMaxCutDurationMs, duration)) ||
      !field_text::read_number(parts[4], 1, kMaxCutDepthMm, depth) ||
      !cut_numbers(parts[5], 1000.0, kMaxCutReach, cut.origin) ||
      !cut_numbers(parts[6], 10000.0, 1.0f, cut.right) ||
      !cut_numbers(parts[7], 10000.0, 1.0f, cut.up) || !cut_axes(cut.right, cut.up)) {
    return false;
  }
  const bool has_fate = parts.size() == 11;
  const bool has_look = parts.size() >= 10 && !(has_fate && parts[9].empty());
  if ((has_look && !parse_cut_look(parts[9], cut.look)) ||
      (has_fate && !parse_piece_fate(parts[10], cut.fate))) {
    return false;
  }
  cut.id = std::uint32_t(id);
  cut.duration = float(duration) / 1000.0f;
  if (parts[3].empty() && !parse_cut_step(steps, cut)) {
    return false;
  }
  cut.model = std::string(parts[1]);
  cut.closed = closed == 1;
  cut.falls = closed == 2 ? CutFalls::Left : closed == 3 ? CutFalls::Smaller : CutFalls::Right;
  cut.depth = float(depth) / 1000.0f;
  const auto points = field_text::split(parts[8], ' ');
  if (points.size() < (cut.closed ? 3u : 2u) || points.size() > kMaxCutPoints) {
    return false;
  }
  for (const std::string_view point : points) {
    std::array<float, 2> place{};
    if (!cut_numbers(point, 10000.0, kMaxCutReach, place)) {
      return false;
    }
    cut.points.push_back(place);
  }
  // A line all in one place cuts nothing; only one that waits can still be led on from there.
  return cut.reach >= 0.0f ||
         std::any_of(cut.points.begin(), cut.points.end(),
                     [&](const auto& point) { return point != cut.points[0]; });
}

}  // namespace detail

// False for fields no server writes.
inline bool parse_model_cuts(std::string_view field, std::string_view steps,
                             std::vector<ModelCut>& cuts) {
  cuts.clear();
  if (field.empty()) {
    return steps.empty();
  }
  if (field.size() > kMaxModelCutsField || steps.size() > kMaxModelCutSteps) {
    return false;
  }
  const auto entries = field_text::split(field, ';');
  if (entries.size() > kMaxModelCuts) {
    return false;
  }
  for (const std::string_view entry : entries) {
    ModelCut cut;
    if (!detail::parse_cut(entry, steps, cut) || (!cuts.empty() && cut.id <= cuts.back().id)) {
      cuts.clear();
      return false;
    }
    cuts.push_back(std::move(cut));
  }
  if (!steps.empty()) {
    cuts.clear();
    return false;
  }
  return true;
}

}  // namespace kcd2s::integration
