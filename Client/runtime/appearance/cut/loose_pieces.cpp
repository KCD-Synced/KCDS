#include "loose_pieces.hpp"

#include <algorithm>
#include <cmath>
#include <deque>
#include <optional>
#include <string>
#include <utility>

#include "../../core/log.hpp"
#include "../../physical_props/cloth.hpp"
#include "../../pose_animation/hand_grip.hpp"
#include "../../props/prop_entity.hpp"
#include "../../props/prop_physics.hpp"
#include "../game_skins.hpp"
#include "../skin_binding.hpp"
#include "cloth_rest.hpp"

namespace kcds::runtime::appearance::cut::loose_pieces {
namespace {

namespace integration = kcd2s::integration;
namespace binding = skin_binding;
namespace cloth = physical_props::cloth;
namespace entities = props::entity;
namespace physics = props::physics;

// How long a piece may take to come to rest; the game turns its physics off just after it is made.
constexpr double kFallSeconds = 10.0;
// When it is told where it lies though it still moves there.
constexpr double kLandSeconds = 3.0;
// How long after landing the damping takes to its full strength: the piece then sinks together
// softly. Left to itself it would tremble on, and where it lies on itself the two layers would show
// through each other in turn. So it is also put to sleep once it rests. The game's own limit, an
// energy, does not do: raised enough to stop the trembling, it also stops cloth that stands on its
// edge about to fold.
constexpr double kSettleSeconds = 0.4;
// How long it takes from where it is into the hand.
constexpr double kTakeSeconds = 0.4;
// How far a piece is damped while the hand is still, of the way to one that has landed: it hangs
// calmly. The damping brakes it against the world, so it would drag behind a hand that moves: the
// faster the hand, the less, down to none at kLooseSpeed (metres a second).
constexpr float kHeldShare = 0.1f;
constexpr float kLooseSpeed = 0.6f;
// Over how long the hand's speed is evened out, seconds.
constexpr double kSpeedSeconds = 0.25;
// What is not told yet; the oldest beyond so many is not told at all.
constexpr std::size_t kMostUntold = 64;
constexpr float kUpright[4] = {0.0f, 0.0f, 0.0f, 1.0f};

struct Hand {
  void* body = nullptr;
  bool left = false;
  Vector3 palm{};
};

// How a piece hangs from a hand: since when, where it was then and where it is now.
struct Hold {
  void* body = nullptr;
  bool left = false;
  double since = 0.0;
  Vector3 from{};
  Vector3 place{};
  // When it was last moved, and how fast the hand goes.
  double moved = 0.0;
  float speed = 0.0f;
  // It has come into the hand and lies against bodies from then on.
  bool arrived = false;
};

struct Piece {
  std::string name;
  // Its model's file.
  std::string path;
  std::uint32_t player = 0;
  std::uint32_t cut = 0;
  integration::PieceFate fate;
  double since = 0.0;
  double stays = 0.0;
  Vector3 origin{};
  // Every vertex in the model's space and the part it belongs to; no parts for a piece that is
  // not cloth.
  std::vector<float> vertices;
  std::vector<int> parts;
  // The vertices it hangs by. Cloth keeps hanging by those it was attached with, so they stay the
  // same from then on; it is let go of them after it was made and after each hand.
  std::vector<int> holds;
  bool released = false;
  ClothRest rest;
  // It is asleep.
  bool rests = false;
  std::array<float, 3> speed{};
  std::optional<Hold> hold;
  // Who holds it is not seen here, so neither is the piece.
  bool hidden = false;
  // The local player's own, so the server hears of it: once each time it falls or is taken.
  bool own = false;
  bool told = false;
  float area = 0.0f;
  // It is drawn in the colours of the clothes it was cut from.
  bool coloured = false;

  bool is_cloth() const {
    return !parts.empty();
  }
};

std::deque<Piece> pieces;
std::vector<Landed> landed;
unsigned made = 0;

void remove(const Piece& piece) {
  if (piece.hold) {
    pose_animation::hand_grip::forget(piece.hold->body);
  }
  entities::remove(piece.name);
  game_skins::release(piece.path);
}

// Beyond `most` the oldest goes, those in a hand last.
void trim(std::size_t most) {
  while (pieces.size() > most) {
    auto oldest =
        std::find_if(pieces.begin(), pieces.end(), [](const Piece& piece) { return !piece.hold; });
    oldest = oldest == pieces.end() ? pieces.begin() : oldest;
    remove(*oldest);
    pieces.erase(oldest);
  }
}

void hide(Piece& piece, void* entity, bool hidden) {
  if (piece.hidden != hidden) {
    piece.hidden = hidden;
    entities::hide(entity, hidden);
  }
}

// Where the piece is. For cloth the middle of its points: at a low frame rate the lowest of them
// can be a little under the ground. False when the game does not say.
bool place_of(const Piece& piece, void* entity, Vector3& place) {
  if (!piece.is_cloth()) {
    return physics::lies_at(physics::body_of(entity), place);
  }
  const physical_props::ClothPoints points = cloth::points_of(entity);
  if (points.empty()) {
    return false;
  }
  place = {};
  for (const physical_props::ClothPoint& point : points) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      place[axis] += point.place[axis] / float(points.size());
    }
  }
  return true;
}

// Draws a piece as the clothes on `worn`. False while they have no colours of their own: a body
// that has just come is dressed before it is dyed.
bool colour_as(void* entity, const worn::Worn& worn) {
  entities::draw_with(entity, binding::drawn_material(worn.object, 0));
  return binding::dye_like(entity, worn.attachment);
}

void report(const Landed& piece) {
  if (landed.size() >= kMostUntold) {
    landed.erase(landed.begin());
  }
  landed.push_back(piece);
}

// Tells what has become of the piece and where, if it can be found.
void tell(Piece& piece, void* entity, PieceState state) {
  Landed now{state, piece.cut, {}, piece.area};
  if (piece.told || !place_of(piece, entity, now.position)) {
    return;
  }
  piece.told = true;
  if (piece.own) {
    report(now);
  }
}

// The hand that holds the piece, between the wrist and the fingers.
std::optional<Hand> hand_of(const Piece& piece,
                            const std::function<void*(std::uint32_t)>& body_of) {
  if (piece.fate.holder == 0) {
    return std::nullopt;
  }
  Hand hand{body_of(piece.fate.holder), piece.fate.left, {}};
  float wrist[3];
  float fingers[3];
  float turn[4];
  if (!hand.body ||
      !entities::joint_pose(hand.body, hand.left ? "LeftHand" : "RightHand", wrist, turn) ||
      !entities::joint_pose(hand.body, hand.left ? "LeftHandMiddle1" : "RightHandMiddle1", fingers,
                            turn)) {
    return std::nullopt;
  }
  for (std::size_t axis = 0; axis < 3; ++axis) {
    hand.palm[axis] = (wrist[axis] + fingers[axis]) * 0.5f;
  }
  return hand;
}

// The vertices to hang the piece by, those of it nearest to `place` in the model's space.
std::vector<int> spots_near(const Piece& piece, const Vector3& place) {
  const std::vector<int> one_part(piece.vertices.size() / 3, 0);
  return nearest_of_parts(piece.vertices, piece.is_cloth() ? piece.parts : one_part, place);
}

// The hand takes a piece just made by what is nearest to it, one from another hand as that held
// it and one from the ground from the middle of where it lies.
void take(Piece& piece, void* entity, const Hand& hand, double now) {
  Hold hold{hand.body, hand.left, now, hand.palm, hand.palm, now};
  if (piece.hold) {
    pose_animation::hand_grip::forget(piece.hold->body);
    hold.from = piece.hold->place;
  } else if (piece.since < now) {
    place_of(piece, entity, hold.from);
  } else {
    piece.holds = spots_near(piece, minus(hand.palm, piece.origin));
    if (!piece.holds.empty()) {
      const Vector3 spot = place_at(piece.vertices, std::size_t(piece.holds.front()));
      hold.from = moved(piece.origin, spot, 1.0f);
    } else {
      hold.from = piece.origin;
    }
  }
  piece.hold = hold;
  piece.told = false;
}

// Damps held cloth by how fast the hand goes that has just come to `place`.
void calm(Hold& hold, void* entity, const Vector3& place, double now) {
  const double passed = now - hold.moved;
  if (passed > 0.0) {
    const float way = length_of(minus(place, hold.place));
    hold.speed += (way / float(passed) - hold.speed) * float(std::min(passed / kSpeedSeconds, 1.0));
  }
  hold.moved = now;
  cloth::settle(entity, kHeldShare * std::max(1.0f - hold.speed / kLooseSpeed, 0.0f));
}

void carry(Piece& piece, void* entity, const Hand& hand, double now) {
  if (!piece.hold || piece.hold->body != hand.body || piece.hold->left != hand.left) {
    take(piece, entity, hand, now);
  }
  pose_animation::hand_grip::hold(hand.body, true, hand.left);
  const auto way = float(std::min((now - piece.hold->since) / kTakeSeconds, 1.0));
  Vector3 place = moved(piece.hold->from, minus(hand.palm, piece.hold->from), way);
  if (piece.is_cloth()) {
    calm(*piece.hold, entity, place, now);
  }
  piece.hold->place = place;
  if (piece.is_cloth()) {
    cloth::hold(entity, piece.holds, place);
  } else {
    if (!piece.holds.empty()) {
      place = minus(place, place_at(piece.vertices, std::size_t(piece.holds.front())));
    }
    entities::place_in_world(entity, place.data(), kUpright);
    physics::set_velocity(physics::body_of(entity), {}, {});
  }
  if (way >= 1.0f) {
    // Cloth that came from far off has caught up by now.
    hide(piece, entity, false);
  }
  if (way >= 1.0f && !piece.hold->arrived) {
    piece.hold->arrived = true;
    if (piece.is_cloth()) {
      cloth::meet_characters(entity, true);
    }
  }
  if (way >= 1.0f) {
    tell(piece, entity, PieceState::Held);
  }
  // It lies its whole time from when it is let go.
  piece.since = now;
}

// It is seen again when its holder is, or falls from where it was when the server lets go of it.
void wait_for_holder(Piece& piece, void* entity, double now) {
  if (piece.hold) {
    pose_animation::hand_grip::forget(piece.hold->body);
    piece.hold->body = nullptr;
  }
  hide(piece, entity, true);
  piece.since = now;
}

// Its time on the ground begins.
void rest(Piece& piece, void* entity, double now) {
  piece.rests = true;
  piece.since = now;
  tell(piece, entity, PieceState::Lies);
}

// Whether it has lain long enough. One that never comes to rest goes as well, some seconds later.
bool is_over(const Piece& piece, double now) {
  const double lies = now - piece.since - (piece.rests ? 0.0 : kFallSeconds);
  return piece.fate.holder == 0 && lies >= piece.stays;
}

// Damps the piece from its landing on and puts it to sleep when it rests.
void settle(Piece& piece, void* entity, double now) {
  if (piece.rest.due(now)) {
    piece.rest.look(cloth::points_of(entity), now);
  }
  if (const auto landed = piece.rest.landed_at()) {
    cloth::settle(entity, float(std::min((now - *landed) / kSettleSeconds, 1.0)));
  }
  // Cloth that lies but trembles on is stopped.
  if (piece.rest.rests() || (piece.rest.landed_at() && now - piece.since >= kFallSeconds)) {
    physics::set_awake(physics::body_of(entity), false);
    rest(piece, entity, now);
  }
}

// Falls, or lies. The physics is kept on until it has come to rest.
void fall(Piece& piece, void* entity, double now) {
  hide(piece, entity, false);
  if (piece.hold) {
    pose_animation::hand_grip::forget(piece.hold->body);
    piece.hold.reset();
    piece.speed = {};
    piece.told = false;
    piece.released = false;
    piece.rests = false;
    piece.rest = {};
    if (piece.is_cloth()) {
      cloth::meet_characters(entity, false);
      cloth::settle(entity, 0.0f);
    }
  }
  if (piece.rests) {
    return;
  }
  if (piece.is_cloth() && now - piece.since >= kLandSeconds && piece.rest.landed_at()) {
    tell(piece, entity, PieceState::Lies);
  }
  cloth::keep_moving(entity);
  if (!piece.is_cloth()) {
    // The physics puts it to sleep where it comes to rest.
    void* body = physics::body_of(entity);
    if (!piece.released) {
      piece.released = physics::set_awake(body, true);
    } else if (now - piece.since >= kLandSeconds && !physics::awake(body)) {
      rest(piece, entity, now);
    }
    return;
  }
  if (!piece.released) {
    piece.released = cloth::let_go(entity, piece.holds);
    if (piece.released && piece.speed != std::array<float, 3>{}) {
      physics::set_velocity(physics::body_of(entity), piece.speed, {});
    }
    return;
  }
  settle(piece, entity, now);
}

}  // namespace

void drop(const Source& source, const FallenPiece& fallen, double now) {
  const integration::ModelCut& cut = source.cut;
  if (cut.fate.gone) {
    if (source.own) {
      report({PieceState::Gone, cut.id, fallen.origin, fallen.area});
    }
    return;
  }
  const std::string number = std::to_string(++made);
  const std::string path =
      fallen.model.empty() ? std::string()
                           : game_skins::mount("kcds_cuts/piece_" + number + ".cgf", fallen.model);
  if (path.empty()) {
    game_client::log("CUT %s: the piece cut off could not be made", cut.model.c_str());
    return;
  }
  const std::string name = "kcds_cut_piece_" + number;
  void* entity = entities::spawn_solid_mesh(name, fallen.origin.data(), path);
  if (!entity) {
    game_client::log("CUT %s: the game did not load the piece cut off", cut.model.c_str());
    game_skins::release(path);
    return;
  }
  if (!entities::load_mesh_now(entity)) {
    game_client::log("CUT %s: the piece cut off is drawn some frames late", cut.model.c_str());
  }
  const bool coloured = colour_as(entity, source.worn);
  if (!coloured) {
    game_client::log("CUT %s: the piece cut off waits for the colours of the clothes",
                     cut.model.c_str());
  }
  const float weight = cut.look.weight;
  const bool soft = !fallen.cloth_indices.empty() &&
                    cloth::drape(entity, fallen.cloth, fallen.cloth_indices, weight);
  if (!soft && (!cloth::give_collision(entity, fallen.positions, fallen.indices) ||
                !entities::physicalize(entity, entities::Physics::Rigid, weight))) {
    // It would hang in the air.
    game_client::log("CUT %s: the piece cut off has no body", cut.model.c_str());
    entities::remove(name);
    game_skins::release(path);
    return;
  }
  physics::pass_characters(physics::body_of(entity));
  Piece piece;
  piece.name = name;
  piece.path = path;
  piece.player = source.player;
  piece.cut = cut.id;
  piece.fate = cut.fate;
  piece.since = now;
  piece.stays = double(cut.look.stays);
  piece.origin = fallen.origin;
  piece.vertices = soft ? fallen.cloth : fallen.positions;
  if (soft) {
    piece.parts = fallen.cloth_parts;
  } else {
    physics::set_velocity(physics::body_of(entity), source.speed, {});
  }
  piece.holds = spots_near(piece, {});
  piece.speed = source.speed;
  piece.own = source.own;
  piece.area = fallen.area;
  piece.coloured = coloured;
  pieces.push_back(std::move(piece));
}

void follow(std::uint32_t player, const std::vector<integration::ModelCut>& cuts) {
  for (Piece& piece : pieces) {
    if (piece.player != player) {
      continue;
    }
    const auto cut = std::find_if(cuts.begin(), cuts.end(), [&](const integration::ModelCut& one) {
      return one.id == piece.cut;
    });
    const integration::PieceFate fate = cut == cuts.end() ? integration::PieceFate{} : cut->fate;
    if (fate != piece.fate && !fate.gone) {
      piece.told = false;
    }
    piece.fate = fate;
  }
}

void tick(const std::function<void*(std::uint32_t)>& body_of, std::size_t most, double now) {
  std::erase_if(pieces, [&](Piece& piece) {
    void* entity = entities::find(piece.name);
    if (!entity) {
      // The game took it away.
      remove(piece);
      return true;
    }
    const std::optional<Hand> hand = hand_of(piece, body_of);
    if (piece.fate.gone || is_over(piece, now)) {
      if (piece.fate.gone || piece.rests) {
        tell(piece, entity, piece.fate.gone ? PieceState::Gone : PieceState::Lies);
      }
      remove(piece);
      return true;
    }
    if (hand) {
      carry(piece, entity, *hand, now);
    } else if (piece.fate.holder != 0) {
      wait_for_holder(piece, entity, now);
    } else {
      fall(piece, entity, now);
    }
    return false;
  });
  trim(most);
}

bool wants_colours(std::uint32_t player) {
  return std::any_of(pieces.begin(), pieces.end(),
                     [&](const Piece& piece) { return piece.player == player && !piece.coloured; });
}

void colour(std::uint32_t player, std::uint32_t cut, const worn::Worn& worn) {
  for (Piece& piece : pieces) {
    if (piece.player != player || piece.cut != cut || piece.coloured) {
      continue;
    }
    void* entity = entities::find(piece.name);
    piece.coloured = entity && colour_as(entity, worn);
  }
}

bool has(std::uint32_t player, std::uint32_t cut) {
  return std::any_of(pieces.begin(), pieces.end(), [&](const Piece& piece) {
    return piece.player == player && piece.cut == cut;
  });
}

void tell_landed(const std::function<bool(const Landed&)>& send) {
  std::erase_if(landed, send);
}

void reset() {
  for (const Piece& piece : pieces) {
    if (piece.hold) {
      pose_animation::hand_grip::forget(piece.hold->body);
    }
    game_skins::release(piece.path);
  }
  pieces.clear();
  landed.clear();
}

}  // namespace kcds::runtime::appearance::cut::loose_pieces
