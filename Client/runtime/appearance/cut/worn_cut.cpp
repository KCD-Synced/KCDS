#include "worn_cut.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <future>
#include <memory>
#include <optional>
#include <thread>
#include <unordered_map>
#include <utility>

#include "../../core/log.hpp"
#include "../../loader_link/payload_link.hpp"
#include "../../props/pose_math.hpp"
#include "../../props/prop_entity.hpp"
#include "../background_jobs.hpp"
#include "../game_skins.hpp"
#include "../shape/shaped_skin.hpp"
#include "../shape/worn_shape.hpp"
#include "../skin_binding.hpp"
#include "cut_blades.hpp"
#include "cut_quality.hpp"
#include "fallen_piece.hpp"
#include "kcd2s/integration/model_cuts.hpp"
#include "loose_pieces.hpp"
#include "prepared_cut.hpp"
#include "worn_skin.hpp"

namespace kcds::runtime::appearance::cut {
namespace {

namespace integration = kcd2s::integration;
namespace binding = skin_binding;
namespace entities = props::entity;

using Bytes = std::vector<std::uint8_t>;
using Prepared = std::shared_ptr<PreparedCut>;
using Fallen = std::shared_ptr<const FallenPiece>;
using Bared = std::shared_ptr<const Bytes>;

// Somebody who comes to a crowd in cut clothes waits for all of them, so a processor with threads
// to spare cuts for a few players at once.
std::size_t most_cutting() {
  return std::clamp<std::size_t>(std::thread::hardware_concurrency() / 4, 1, 4);
}

BackgroundJobs<Prepared> cutting{"model cut", most_cutting()};
BackgroundJobs<Fallen> falling{"fallen piece"};
BackgroundJobs<Bared> baring{"bared cloth"};

// How often a body is looked at again for a new dressing.
constexpr double kCheckSeconds = 1.0;
// How often what is remembered of bodies that are gone is let go; longer than kCheckSeconds.
constexpr double kForgetSeconds = 5.0;
// How long simulated cloth hangs in its new skin before the blades start.
constexpr double kClothRestSeconds = 0.8;
// How often a piece that was taken off is looked for.
constexpr double kLookSeconds = 0.1;
// IDefaultSkeleton slot of a joint's place at rest in the body's space.
constexpr int kJointAtRest = 8;
constexpr const char* kFolder = "kcds_cuts/";

// A skin of ours in the game's file system.
struct Mounted {
  std::string path;
  std::shared_ptr<void> skin;
};

struct Cut {
  integration::ModelCut order;
  CutLine line;
  // Seen from its start here, so it opens over its time.
  bool live = false;
  Blades blades;
  std::shared_future<Prepared> work;
  std::shared_future<Fallen> fall;
  // The most shapes it was to open with, and whether the piece it takes off was to be made.
  int steps = 0;
  bool with_piece = false;
  Prepared prepared;
  // How far of the line the shapes show it open; below 0 for a skin just put on.
  float shown = -1.0f;
  Mounted opening;
  // For the newest cut that is done, the skin with all cuts up to it.
  Mounted settled;
  // The body wears the opening skin.
  bool started = false;
  // Its piece lies in the world already.
  bool dropped = false;
  bool done = false;
  bool refused = false;
  // A script leads it and the body can blend too few shapes for it now, which can last.
  bool crowded = false;
  // Kept when the rest of what was prepared goes, for the hands that wait at the line's end.
  std::shared_ptr<const BladePath> path;
  // What it bares, from when it is worked out.
  std::shared_ptr<const Uncovered> uncovered;

  // A script leads the blades and they wait on the way.
  bool led() const {
    return order.reach >= 0.0f;
  }
  bool opens() const {
    return live || led();
  }
};

// A worn piece and its cuts, in their order.
struct Piece {
  std::string model;
  // The skin it wore before, which it gets back, and its file with the cuts done so far.
  std::string original;
  Bytes file;
  // When a piece that is not worn is looked for again.
  double look_at = 0.0;
  // The same file with what the cuts in other pieces bare of it, and the numbers of those cuts;
  // null when they bare nothing.
  Bared bared;
  std::vector<std::uint32_t> bared_by;
  std::shared_future<Bared> bare_work;
  // The clothes without a cut that were over it then.
  std::string covered_by;
  // The layers that reshape the body that wears it, the body's skins the file was reshaped over,
  // and whether it was.
  std::vector<shape::Layer> layers;
  std::vector<shape::BodySkin> under;
  bool shaped = false;
  worn::Worn worn;
  std::vector<Cut> cuts;
  // Its own skin, loaded for the way back.
  Mounted own;
  // The game did not take the skin it should wear; tried again at the next look at the body.
  bool stuck = false;
  // The shapes of the skin it wears now.
  std::size_t shapes = 0;
  // Its cuts have to be made anew, and are: it keeps what it wears until they are.
  bool outdated = false;
  bool remade = false;
};

// The fields as they are kept from one frame to the next.
struct FieldTexts {
  std::string cuts;
  std::string steps;

  bool operator==(const Fields& fields) const {
    return cuts == fields.cuts && steps == fields.steps;
  }
};

struct Body {
  std::uint32_t player = 0;
  void* entity = nullptr;
  FieldTexts fields;
  // The last ones that could not be read, if any: empty fields take all cuts away.
  std::optional<FieldTexts> unread;
  // The number of the layers (shape::LayersOn) its pieces were last looked at for.
  unsigned layered = 0;
  std::vector<Piece> pieces;
  // The newest cut it was ever given.
  std::uint32_t newest = 0;
  double checked_at = -1.0;
};

std::unordered_map<std::uint32_t, Body> bodies;
unsigned mounted_count = 0;
std::uint32_t uncovered_count = 0;
// A skin was loaded or a piece dropped in this frame, on any body.
bool turn_taken = false;
// When the bodies that are gone were last forgotten.
double forgot_at = 0.0;

// Loading a skin and dropping a piece each cost some milliseconds, so all bodies together do one of
// them a frame, and none while there is no room for one more file. True when it may be done now.
bool take_turn() {
  return game_skins::room() && !std::exchange(turn_taken, true);
}

CutLine line_of(const integration::ModelCut& order) {
  CutLine line;
  line.origin = order.origin;
  line.right = order.right;
  line.up = order.up;
  line.normal = cross(order.right, order.up);
  line.points = order.points;
  line.closed = order.closed;
  line.falls = order.falls == integration::CutFalls::Left      ? Falls::Left
               : order.falls == integration::CutFalls::Smaller ? Falls::Smaller
                                                               : Falls::Right;
  line.depth = order.depth;
  return line;
}

OpeningSettings opening_of(const integration::CutLook& look) {
  OpeningSettings settings;
  settings.gape = look.gape;
  settings.gape_share = look.gape_share;
  settings.lift = look.lift;
  settings.lean = look.lean;
  settings.softness = look.softness;
  settings.lag = look.lag;
  return settings;
}

// A file of ours below objects/kcds_cuts/.
std::string mount(const Bytes& bytes, const char* ending) {
  return game_skins::mount(std::string(kFolder) + "cut_" + std::to_string(++mounted_count) + ending,
                           bytes);
}

bool load(const Bytes& bytes, Mounted& mounted) {
  mounted.path = mount(bytes, ".skin");
  mounted.skin = mounted.path.empty() ? nullptr : binding::hold_skin(mounted.path);
  game_skins::release(mounted.path);
  return mounted.skin != nullptr;
}

refit::Matrix34 matrix_of(const float position[3], const float q[4]) {
  refit::Matrix34 matrix;
  pose_math::to_matrix(position, q, 1.0f, matrix.data());
  return matrix;
}

// a times the inverse of b, whose rotation has no scale.
refit::Matrix34 times_inverse(const refit::Matrix34& a, const refit::Matrix34& b) {
  refit::Matrix34 result{};
  for (std::size_t row = 0; row < 3; ++row) {
    float shift = a[row * 4 + 3];
    for (std::size_t column = 0; column < 3; ++column) {
      float sum = 0.0f;
      for (std::size_t k = 0; k < 3; ++k) {
        sum += a[row * 4 + k] * b[column * 4 + k];
      }
      result[row * 4 + column] = sum;
      shift -= sum * b[column * 4 + 3];
    }
    result[row * 4 + 3] = shift;
  }
  return result;
}

// The way of the skin's joint `index` from its place at rest to its place in the world now. A
// joint the body does not know goes with its parent, one without a parent with the body.
refit::Matrix34 joint_move(void* entity, const std::vector<refit::Joint>& joints,
                           std::size_t index) {
  float place[3];
  float turn[4];
  // A parent stands before its children.
  for (int joint = int(index); joint >= 0 && joint <= int(index);) {
    const refit::Joint& known = joints[std::size_t(joint)];
    float rest_place[3];
    float rest_turn[4];
    if (entities::joint_pose(entity, known.name.c_str(), place, turn) &&
        entities::default_joint(entity, known.name.c_str(), kJointAtRest, rest_place, rest_turn)) {
      return times_inverse(matrix_of(place, turn), matrix_of(rest_place, rest_turn));
    }
    if (known.parent >= joint) {
      break;
    }
    joint = known.parent;
  }
  entities::world_pose(entity, place, turn);
  return matrix_of(place, turn);
}

std::vector<refit::Matrix34> joint_moves(void* entity, const std::vector<refit::Joint>& joints) {
  std::vector<refit::Matrix34> moves;
  moves.reserve(joints.size());
  for (std::size_t joint = 0; joint < joints.size(); ++joint) {
    moves.push_back(joint_move(entity, joints, joint));
  }
  return moves;
}

// The piece cut off leaves along the line's normal as the body's middle turns it.
void drop_piece(const Body& body, bool own, const Piece& piece, const Cut& cut,
                const FallenPiece& fallen, double now) {
  float place[3];
  float turn[4];
  entities::world_pose(body.entity, place, turn);
  std::array<float, 3> speed{};
  pose_math::rotate(turn, cut.line.normal.data(), speed.data());
  for (float& axis : speed) {
    axis *= cut.order.look.speed;
  }
  loose_pieces::drop({body.player, own, cut.order, piece.worn, speed}, fallen, now);
}

// Whether the piece wears a skin of ours. Only one it was given can be found on its attachment.
bool wears_ours(const Piece& piece) {
  return piece.worn.path.rfind(std::string("objects/") + kFolder, 0) == 0;
}

bool is_skin_of(const Piece& piece, const std::string& path) {
  return !path.empty() && std::any_of(piece.cuts.begin(), piece.cuts.end(), [&](const Cut& cut) {
    return path == cut.opening.path || path == cut.settled.path;
  });
}

// The attachment wearing the piece's model (or a skin of ours in its place) as the body is now.
bool find_piece(void* entity, Piece& piece) {
  void* manager = binding::attachment_manager(entity);
  if (!manager) {
    return false;
  }
  for (const worn::Worn& worn : worn::skins(manager)) {
    const bool ours = worn.attachment == piece.worn.attachment && worn.path == piece.worn.path &&
                      !piece.worn.path.empty();
    if (ours || is_skin_of(piece, worn.path) || worn::is_model(worn.path, piece.model)) {
      piece.worn = worn;
      return true;
    }
  }
  return false;
}

void refuse(Cut& cut, const Piece& piece, const char* why) {
  cut.refused = true;
  cut.prepared.reset();
  cut.opening.skin.reset();
  game_client::log("CUT %u in %s: %s", cut.order.id, piece.model.c_str(), why);
}

// How many cuts are being opened on all bodies, without those a script leads.
std::size_t opening_count() {
  std::size_t active = 0;
  for (const auto& entry : bodies) {
    for (const Piece& piece : entry.second.pieces) {
      for (const Cut& cut : piece.cuts) {
        if (cut.live && !cut.led() && !cut.done && !cut.refused &&
            (cut.work.valid() || cut.prepared)) {
          ++active;
        }
      }
    }
  }
  return active;
}

// With fewer shapes than this a cut jumps open.
constexpr int kLeastSteps = 4;

// The shapes a piece has now, or is to have once it wears the skin of the cut that is made ready.
int shapes_of(const Piece& piece) {
  int shapes = int(piece.shapes);
  for (const Cut& cut : piece.cuts) {
    const bool made_ready =
        cut.work.valid() || (cut.prepared && piece.worn.path != cut.opening.path);
    if (made_ready && cut.opens() && !cut.refused) {
      shapes = std::max(shapes, cut.steps);
    }
  }
  return shapes;
}

// The shapes one more opening cut can have, which takes the place of what `piece` wears; 0 when the
// body can blend too few.
int steps_for(const Body& body, const Piece& piece, const Limits& preset) {
  int room = int(worn::kMostShapes);
  for (const Piece& other : body.pieces) {
    room -= &other == &piece ? 0 : shapes_of(other);
  }
  // No more than half of what is left, so that a cut in another garment can open too.
  return room < kLeastSteps ? 0 : std::min(std::max(room / 2, kLeastSteps), preset.steps);
}

// Whether a cut on this body is shown opening, or done at once.
bool may_open(void* local, const Body& body, const Limits& preset) {
  void* entity = body.entity;
  if (!local) {
    return false;
  }
  if (entity == local) {
    return true;
  }
  float here[3], there[3], turn[4];
  entities::world_pose(local, here, turn);
  entities::world_pose(entity, there, turn);
  float squared = 0.0f;
  for (int axis = 0; axis < 3; ++axis) {
    const float delta = here[axis] - there[axis];
    squared += delta * delta;
  }
  return preset.can_open(squared, opening_count());
}

// Loads the skins an opening cut needs, before the blades start; the one it ends
// in only when the blades go all the way. True when all are loaded.
bool loaded(Piece& piece, Cut& cut) {
  if (!cut.opens() || (cut.opening.skin && (cut.led() || cut.settled.skin))) {
    return true;
  }
  if (!take_turn()) {
    return false;
  }
  Mounted& next = !cut.opening.skin ? cut.opening : cut.settled;
  if (!load(&next == &cut.opening ? cut.prepared->opening_file : cut.prepared->settled_file,
            next)) {
    refuse(cut, piece, "the game did not load the cut skin");
  }
  return false;
}

// Whether the piece of a cut that is simply done here hangs from somebody's hand and is still to be
// made: a player who comes later sees it there too.
bool hangs_unseen(const Body& body, const Cut& cut) {
  return !cut.opens() && !cut.dropped && cut.order.fate.holder != 0 && cut.order.duration > 0.0f &&
         !loose_pieces::has(body.player, cut.order.id);
}

// The cutting on its own thread; false while it runs or its skins are not loaded.
bool prepared(const Body& body, void* local, Piece& piece, Cut& cut) {
  if ((cut.prepared || cut.work.valid()) && !cut.with_piece && hangs_unseen(body, cut)) {
    // Somebody took the piece up since: it is made as well.
    cut.work = {};
    cut.prepared.reset();
  }
  if (cut.prepared) {
    return loaded(piece, cut);
  }
  if (!cut.work.valid()) {
    if (cutting.busy()) {
      return false;
    }
    const Limits preset = limits(quality());
    const int steps = steps_for(body, piece, preset);
    cut.crowded = cut.led() && steps == 0;
    if (cut.crowded) {
      // It may wait long for room: meanwhile the piece wears what the cuts before it came to.
      piece.remade = false;
      return false;
    }
    cut.live = cut.led() || (cut.live && steps > 0 && may_open(local, body, preset));
    OpeningSettings opening = opening_of(cut.order.look);
    opening.steps = steps > 0 ? steps : preset.steps;
    cut.steps = opening.steps;
    cut.with_piece = cut.live || hangs_unseen(body, cut);
    if (!piece.shaped) {
      auto under = shape::body_under(worn::skins(piece.worn.manager), piece.layers);
      if (!under) {
        return false;
      }
      piece.under = std::move(*under);
    }
    cut.work = cutting.start([file = piece.file, line = cut.line, opening,
                              with_piece = cut.with_piece, is_shaped = piece.shaped,
                              layers = piece.layers, path = piece.original, under = piece.under] {
      // The cut piece is still reshaped with the body (shape/worn_shape.hpp).
      Bytes shaped = is_shaped ? Bytes() : shape::shaped_skin(file, layers, path, {}, under).bytes;
      auto made = std::make_shared<PreparedCut>(
          prepare_cut(shaped.empty() ? file : shaped, line, opening, with_piece));
      made->shaped_file = std::move(shaped);
      return made;
    });
    if (!cut.work.valid()) {
      refuse(cut, piece, "the cut could not be started");
    }
    return false;
  }
  if (!is_done(cut.work)) {
    return false;
  }
  cut.prepared = cut.work.get();
  cut.work = {};
  cut.opening = {};
  cut.settled = {};
  cut.uncovered.reset();
  if (cut.prepared) {
    // The next line drawn on the piece finds it reshaped already.
    piece.shaped = true;
    if (!cut.prepared->shaped_file.empty()) {
      piece.file = std::move(cut.prepared->shaped_file);
    }
  }
  if (!cut.prepared || cut.prepared->settled_file.empty() ||
      (cut.live && cut.prepared->opening_file.empty())) {
    refuse(cut, piece, "the line cuts no cloth of it");
    return false;
  }
  cut.path = cut.prepared->path;
  Uncovered uncovered = std::move(cut.prepared->uncovered);
  uncovered.model = piece.model;
  uncovered.id = ++uncovered_count;
  uncovered.hangs = cut.led();
  cut.uncovered = std::make_shared<const Uncovered>(std::move(uncovered));
  return false;
}

void forget_bared(Piece& piece) {
  piece.bared.reset();
  piece.bared_by.clear();
  piece.covered_by.clear();
  piece.bare_work = {};
}

// The cut is part of the piece's file now, which the next one is made in; its mesh is no longer
// needed.
void take_result(Piece& piece, Cut& cut) {
  piece.file = std::move(cut.prepared->settled_file);
  forget_bared(piece);
  cut.done = true;
  cut.started = false;
  cut.prepared.reset();
  // From here on only the skin with all cuts is put on.
  for (Cut& one : piece.cuts) {
    one.opening.skin.reset();
    if (&one != &cut) {
      one.settled.skin.reset();
    }
  }
}

// Makes the piece the cut takes off, on another thread and from the pose of this moment; called
// until the cut is `dropped`.
void make_piece(const Body& body, bool own, const Piece& piece, Cut& cut, double now) {
  if (!cut.fall.valid() && !cut.prepared->joints.empty()) {
    if (falling.busy()) {
      return;
    }
    // A body that comes with the piece in its hand is on its way to its shape.
    auto weights =
        cut.opens() ? shape::shown_weights(body.player) : shape::coming_weights(body.player);
    cut.fall =
        falling.start([data = cut.prepared, moves = joint_moves(body.entity, cut.prepared->joints),
                       weights = std::move(weights)] {
          const std::vector<float> shown = shaped_by(data->opening_file, data->opened, weights);
          return std::make_shared<const FallenPiece>(fallen_piece(
              data->opening_file, data->mesh, shown, moves, "objects/kcds_cuts/piece"));
        });
  }
  Fallen fallen;
  if (cut.fall.valid()) {
    if (!is_done(cut.fall) || !take_turn()) {
      return;
    }
    fallen = cut.fall.get();
    cut.fall = {};
  }
  cut.dropped = true;
  if (fallen) {
    drop_piece(body, own, piece, cut, *fallen, now);
  } else {
    game_client::log("CUT %s: the piece cut off could not be made", piece.model.c_str());
  }
}

// Ends an open cut. Until its piece is ready the cut stays as it is. The game draws the piece a
// frame after it is made, so only then does the body lose it.
void finish(const Body& body, bool own, Piece& piece, Cut& cut, double now) {
  if (!worn::ready(piece.worn, cut.settled.skin.get())) {
    return;
  }
  if (cut.prepared->piece_falls && !cut.dropped) {
    make_piece(body, own, piece, cut, now);
    return;
  }
  if (!worn::swap(piece.worn, cut.settled.skin.get(), cut.settled.path)) {
    refuse(cut, piece, "the game did not put on the cut skin");
    return;
  }
  piece.shapes = 0;
  take_result(piece, cut);
}

// Leads the blades from where they are at `now` as the order says.
void lead(Cut& cut, double now) {
  if (cut.led()) {
    cut.blades.go(now, cut.order.reach, cut.order.duration);
  } else {
    cut.blades.go_through(now, cut.prepared->opening.length, tail_of(cut.prepared->opening),
                          cut.order.duration);
  }
}

void open(const Body& body, bool own, Piece& piece, Cut& cut, double now) {
  if (!cut.started || piece.worn.path != cut.opening.path) {
    if (!worn::ready(piece.worn, cut.opening.skin.get())) {
      return;
    }
    if (!worn::swap(piece.worn, cut.opening.skin.get(), cut.opening.path)) {
      refuse(cut, piece, "the game did not put on the skin that opens");
      return;
    }
    const std::vector<std::string>& shapes = cut.prepared->shapes;
    piece.shapes = shapes.size() - std::size_t(std::count(shapes.begin(), shapes.end(), ""));
    piece.remade = false;
    cut.started = true;
    cut.live = true;
    cut.shown = -1.0f;
    lead(cut, worn::simulated(piece.worn) ? now + kClothRestSeconds : now);
    game_client::log("CUT %u in %s: %zu vertices, %zu steps over %.1f s", cut.order.id,
                     piece.model.c_str(), cut.prepared->mesh.sources.size(),
                     cut.prepared->shapes.size(), cut.order.duration);
  }
  const auto progress = float(cut.blades.at(now) / cut.prepared->opening.length);
  if (cut.led() && progress == cut.shown) {
    return;
  }
  cut.shown = progress;
  const std::vector<float> weights = opening_weights(cut.prepared->opening, progress);
  for (std::size_t step = 0; step < weights.size(); ++step) {
    if (!cut.prepared->shapes[step].empty()) {
      worn::set_weight(piece.worn, cut.prepared->shapes[step], weights[step]);
    }
  }
  if (cut.led()) {
    return;
  }
  // The skin it ends in is readied while it opens.
  worn::ready(piece.worn, cut.settled.skin.get());
  if (settled(weights)) {
    finish(body, own, piece, cut, now);
  }
}

// The newest cut that is done gives the skin the piece wears.
Cut* last_done(Piece& piece) {
  const auto last =
      std::find_if(piece.cuts.rbegin(), piece.cuts.rend(), [](const Cut& cut) { return cut.done; });
  return last == piece.cuts.rend() ? nullptr : &*last;
}

// Loads the one skin that holds all cuts done so far. False in the frame that does.
bool done_loaded(Piece& piece) {
  Cut* last = last_done(piece);
  if (!last || last->settled.skin) {
    return true;
  }
  if (take_turn() && !load(piece.bared ? *piece.bared : piece.file, last->settled)) {
    last->done = false;
    refuse(*last, piece, "the game did not load the cut skin");
  }
  return false;
}

// The cut is not seen being made here: it is done, or as far as the blades were sent.
void skip_opening(Cut& cut) {
  cut.fall = {};
  cut.started = false;
  cut.dropped = false;
  cut.live = false;
  cut.blades.rest(std::max(cut.order.reach, 0.0f));
}

// A cut under way is simply done the next time the piece is worn.
void stop_opening(Piece& piece) {
  for (Cut& cut : piece.cuts) {
    if (cut.work.valid() || cut.prepared || cut.started) {
      skip_opening(cut);
    }
  }
}

// The path of the skin the piece should wear: as it opens, with the cuts done so far, or its own.
std::string wanted_path(Piece& piece) {
  const bool opens = std::any_of(piece.cuts.begin(), piece.cuts.end(),
                                 [](const Cut& cut) { return cut.started && !cut.refused; });
  const Cut* last = last_done(piece);
  if (opens || piece.remade || (last && !last->settled.skin)) {
    return piece.worn.path;
  }
  if (last) {
    return last->settled.path;
  }
  return wears_ours(piece) && !piece.original.empty() ? piece.original : piece.worn.path;
}

bool out_of_date(Piece& piece) {
  return piece.worn.attachment && !piece.stuck && wanted_path(piece) != piece.worn.path;
}

// Whether the piece as it is worn cannot be seen with another shape of the body yet: its cuts are
// made for other layers, or its skin is on the way.
bool awaits_skin(Piece& piece) {
  if (!piece.worn.attachment || piece.stuck || piece.cuts.empty()) {
    return false;
  }
  const bool opens = std::any_of(piece.cuts.begin(), piece.cuts.end(),
                                 [](const Cut& cut) { return cut.started && !cut.refused; });
  // The skin a cut opens in is made for what the piece wears now, and two skins cannot be readied
  // for one attachment at a time. So also while the cut still waits for a thread: another skin put
  // on meanwhile would end its opening.
  const auto next = std::find_if(piece.cuts.begin(), piece.cuts.end(),
                                 [](const Cut& cut) { return !cut.done && !cut.refused; });
  const bool about_to_open = next != piece.cuts.end() && next->opens() && !next->crowded &&
                             piece.worn.path != next->opening.path;
  const Cut* last = last_done(piece);
  return piece.outdated || piece.remade || about_to_open || out_of_date(piece) ||
         (last && !last->settled.skin && !opens);
}

// Gives the piece the skin it should wear, once that can be drawn at once.
void put_back(Piece& piece) {
  const Cut* last = last_done(piece);
  if (!last && (!piece.own.skin || piece.own.path != piece.original)) {
    piece.own = {piece.original, binding::hold_skin(piece.original)};
  }
  const Mounted& next = last ? last->settled : piece.own;
  if (next.skin && !worn::ready(piece.worn, next.skin.get())) {
    return;
  }
  if (!next.skin || !worn::swap(piece.worn, next.skin.get(), next.path)) {
    piece.stuck = true;
    game_client::log("CUT %s: its skin could not be put back", piece.model.c_str());
    return;
  }
  piece.shapes = 0;
  if (!last) {
    // The next cut starts from what the piece wears then.
    piece.original.clear();
    piece.file.clear();
  }
}

// Reads the piece's own skin, which the cuts are made in from the first one on; none is done yet.
void begin_again(Piece& piece, const std::vector<shape::Layer>& layers) {
  piece.outdated = false;
  piece.file = game_skins::read(piece.original);
  forget_bared(piece);
  piece.layers = layers;
  piece.under.clear();
  piece.shaped = false;
  if (piece.file.empty()) {
    game_client::log("CUT %s: %s could not be read", piece.model.c_str(), piece.original.c_str());
  }
  for (Cut& cut : piece.cuts) {
    // One that is about to open still does.
    if (cut.done || cut.started || !cut.live) {
      skip_opening(cut);
    }
    // What was made of another file does not fit this one.
    cut.done = false;
    cut.refused = false;
    cut.work = {};
    cut.prepared.reset();
    if (!piece.remade) {
      cut.uncovered.reset();
    }
  }
}

// The piece as the game put it on is what its cuts are made in.
void take_original(Piece& piece, const std::vector<shape::Layer>& layers) {
  piece.shapes = 0;
  // The shapes the skin has are of the layers it was made for, which may not be today's.
  piece.original = shape::original_of(piece.worn.path);
  piece.remade = false;
  begin_again(piece, layers);
}

// Makes all cuts of a piece anew, as a player who comes now does, while it goes on wearing what it
// wears. Not while the blades are seen going along one of them.
void remake(Piece& piece, const std::vector<shape::Layer>& layers, double now) {
  const bool moves = std::any_of(piece.cuts.begin(), piece.cuts.end(), [&](const Cut& cut) {
    const bool waits = cut.led() && cut.blades.at(now) == double(cut.order.reach);
    return cut.live && cut.started && !cut.done && !cut.refused && !waits;
  });
  if (!moves && !piece.original.empty()) {
    piece.remade = wears_ours(piece);
    begin_again(piece, layers);
  }
}

bool shows(const Piece& piece, const Cut& cut) {
  return piece.worn.attachment && cut.uncovered && !cut.refused &&
         (cut.started || cut.done || piece.remade);
}

std::vector<std::shared_ptr<const Uncovered>> uncovered_on(const Body& body) {
  std::vector<std::shared_ptr<const Uncovered>> all;
  for (const Piece& piece : body.pieces) {
    for (const Cut& cut : piece.cuts) {
      if (shows(piece, cut)) {
        all.push_back(cut.uncovered);
      }
    }
  }
  return all;
}

// A piece whose cuts are done is bared by the cuts in other pieces as the skins without cuts are
// (shape/worn_shape.hpp). `check`: the clothes over it can be others than last time.
void bare(const Body& body, Piece& piece, const std::vector<shape::Layer>& layers, bool check) {
  std::vector<std::uint32_t> cuts;
  for (const Piece& other : body.pieces) {
    for (const Cut& cut : other.cuts) {
      if (&other != &piece && shows(other, cut)) {
        cuts.push_back(cut.uncovered->id);
      }
    }
  }
  const bool same_cuts = cuts == piece.bared_by;
  if ((same_cuts && (!check || cuts.empty())) || !last_done(piece) || baring.busy()) {
    return;
  }
  const std::optional<WornOver> worn =
      shape::worn_over(worn::skins(piece.worn.manager), layers, uncovered_on(body));
  if (!worn) {
    return;
  }
  WornOver over = *worn;
  std::erase_if(over.cuts, [&](const auto& cut) { return cut->model == piece.model; });
  std::string clothes;
  for (const auto& cloth : over.clothes) {
    clothes += cloth->path + ">" + cloth->fit + "|";
  }
  if (same_cuts && clothes == piece.covered_by) {
    return;
  }
  piece.bare_work = baring.start([file = piece.file, over = std::move(over)] {
    const Bytes bytes = bared_skin(file, over);
    return bytes.empty() ? Bared() : std::make_shared<const Bytes>(bytes);
  });
  piece.bared_by = std::move(cuts);
  piece.covered_by = std::move(clothes);
}

void take_bared(Piece& piece) {
  if (!piece.bare_work.valid() || !is_done(piece.bare_work)) {
    return;
  }
  const Bared bared = piece.bare_work.get();
  piece.bare_work = {};
  Cut* last = last_done(piece);
  if (last && (bared || piece.bared)) {
    piece.bared = bared;
    last->settled = {};
  }
}

void colour_pieces(const Body& body, const Piece& piece) {
  if (!piece.worn.attachment || !loose_pieces::wants_colours(body.player) ||
      !worn::still_worn(binding::attachment_manager(body.entity), piece.worn)) {
    return;
  }
  for (const Cut& cut : piece.cuts) {
    loose_pieces::colour(body.player, cut.order.id, piece.worn);
  }
}

void work_on(const Body& body, void* local, Piece& piece, const std::vector<shape::Layer>& layers,
             bool check, double now) {
  void* entity = body.entity;
  const bool active = std::any_of(piece.cuts.begin(), piece.cuts.end(), [](const Cut& cut) {
    return cut.work.valid() || (cut.prepared && !cut.refused);
  });
  piece.stuck = piece.stuck && !check;
  if (piece.outdated && piece.worn.attachment) {
    remake(piece, layers, now);
  }
  if (!piece.worn.attachment && !check && now < piece.look_at) {
    return;
  }
  // A body that was given another character has none of the attachments known here.
  const bool moved = piece.worn.manager != binding::attachment_manager(entity);
  if (check || moved || !piece.worn.attachment || out_of_date(piece) ||
      (piece.original.empty() && !piece.cuts.empty()) ||
      (active && !worn::still_worn(binding::attachment_manager(entity), piece.worn))) {
    const worn::Worn before = piece.worn;
    if (!find_piece(entity, piece)) {
      // Not worn now; the cuts wait for it.
      stop_opening(piece);
      piece.worn = {};
      piece.remade = false;
      piece.look_at = now + kLookSeconds;
      piece.shapes = 0;
      if (piece.cuts.empty()) {
        piece.original.clear();
      }
      return;
    }
    if (!piece.cuts.empty() && !wears_ours(piece) &&
        shape::original_of(piece.worn.path) != piece.original) {
      take_original(piece, layers);
    } else if (piece.worn.object != before.object || piece.worn.attachment != before.attachment ||
               piece.worn.path != before.path) {
      stop_opening(piece);
      piece.shapes = 0;
    }
    if (out_of_date(piece)) {
      put_back(piece);
      return;
    }
  }
  for (Cut& cut : piece.cuts) {
    if (cut.done || cut.refused) {
      continue;
    }
    if (piece.file.empty()) {
      refuse(cut, piece, "its file is missing");
      continue;
    }
    // Cuts nobody sees being made follow each other, and only what they come to is loaded.
    if (cut.opens() && !done_loaded(piece)) {
      return;
    }
    if (prepared(body, local, piece, cut)) {
      if (cut.prepared->piece_falls && hangs_unseen(body, cut)) {
        make_piece(body, entity == local, piece, cut, now);
      } else if (!cut.opens()) {
        take_result(piece, cut);
      } else if (cut.fall.valid() || cut.dropped) {
        finish(body, entity == local, piece, cut, now);
      } else {
        open(body, entity == local, piece, cut, now);
      }
    }
    // One after another: a cut is made in what the one before left.
    return;
  }
  piece.remade = false;
  if (!piece.bare_work.valid()) {
    bare(body, piece, layers, check);
  }
  take_bared(piece);
  done_loaded(piece);
}

// Takes the piece's cuts away. Its own skin follows as soon as the piece is worn, so a try that
// fails is made again.
void mend(Piece& piece) {
  stop_opening(piece);
  piece.cuts.clear();
  piece.shapes = 0;
  piece.outdated = false;
  piece.remade = false;
  if (!wears_ours(piece)) {
    piece.original.clear();
    piece.file.clear();
  }
}

// A script leads the cut on: further along its line, or along another way from where it was.
void go_on(Cut& cut, const integration::ModelCut& order, double now) {
  cut.order.fate = order.fate;
  const bool same_line = cut.order.points == order.points && cut.order.closed == order.closed &&
                         cut.order.falls == order.falls;
  const bool same =
      same_line && cut.order.reach == order.reach && cut.order.duration == order.duration;
  if (same || cut.done) {
    return;
  }
  const bool waited = cut.led();
  cut.order = order;
  cut.line = line_of(order);
  // One a script leads is on its way however fast it takes a step, and one that waited is seen
  // going on also by those who came since.
  cut.live = (cut.live || waited) && (cut.led() || order.duration > 0.0f);
  if (!same_line) {
    // The blades wait until the skin with the new line is put on.
    cut.blades.rest(cut.blades.at(now));
    cut.refused = false;
    cut.work = {};
    cut.fall = {};
    cut.dropped = false;
    cut.prepared.reset();
  } else if (cut.started && cut.prepared) {
    lead(cut, now);
  }
}

// The body's pieces as the field has them now. Cuts known already go on; `live`: new ones open
// before the player's eyes.
void take_field(Body& body, const std::vector<integration::ModelCut>& orders, bool live,
                double now) {
  loose_pieces::follow(body.player, orders);
  const auto is_gone = [&](const Cut& cut) {
    return std::none_of(orders.begin(), orders.end(), [&](const integration::ModelCut& order) {
      return order.id == cut.order.id;
    });
  };
  for (Piece& piece : body.pieces) {
    const auto gone = std::count_if(piece.cuts.begin(), piece.cuts.end(), is_gone);
    const bool was_done = std::any_of(piece.cuts.begin(), piece.cuts.end(),
                                      [&](const Cut& cut) { return cut.done && is_gone(cut); });
    if (was_done || (gone != 0 && gone == std::ptrdiff_t(piece.cuts.size()))) {
      mend(piece);
    } else {
      // One that ended before it cut anything is not in the piece's file: the others stay as they
      // are.
      std::erase_if(piece.cuts, is_gone);
    }
  }
  for (const integration::ModelCut& order : orders) {
    auto piece = std::find_if(body.pieces.begin(), body.pieces.end(),
                              [&](const Piece& one) { return one.model == order.model; });
    if (piece == body.pieces.end()) {
      Piece added;
      added.model = order.model;
      body.pieces.push_back(std::move(added));
      piece = body.pieces.end() - 1;
    }
    const auto known = std::find_if(piece->cuts.begin(), piece->cuts.end(),
                                    [&](const Cut& cut) { return cut.order.id == order.id; });
    if (known != piece->cuts.end()) {
      // Taken up again, while the piece never fell here or is gone: a player who comes now sees it.
      const bool taken = order.fate.holder != 0 && order.fate != known->order.fate;
      if (taken && known->done && !loose_pieces::has(body.player, order.id)) {
        piece->outdated = true;
      }
      go_on(*known, order, now);
      continue;
    }
    Cut cut;
    cut.order = order;
    cut.line = line_of(order);
    cut.live = live && order.duration > 0.0f && order.id > body.newest;
    if (!cut.live) {
      skip_opening(cut);
    }
    body.newest = std::max(body.newest, order.id);
    piece->cuts.push_back(std::move(cut));
  }
}

// Whether a piece whose cuts were made for other layers can stay with those of now: it has their
// shapes, and the body it was made to cover is where they place it.
bool suits(const Piece& piece, const std::vector<shape::Layer>& layers) {
  if (!shape::has_shapes(piece.layers, layers, piece.original)) {
    return false;
  }
  return std::all_of(piece.under.begin(), piece.under.end(), [&](const shape::BodySkin& one) {
    const shape::Layer* fits = shape::fitting_layer(layers, one.path);
    return one.fit == (fits ? fits->file : nullptr);
  });
}

}  // namespace

void show(std::uint32_t player, void* entity, void* actor, void* local, const Fields& fields,
          double now) {
  if (!binding::installed()) {
    return;
  }
  // Every body is known from the first frame it is seen, so a cut made later is seen opening.
  const auto [found, first] = bodies.try_emplace(player);
  Body& body = found->second;
  const bool changed_body = first || body.entity != entity;
  if (changed_body) {
    // Another body wears the originals again, or cuts this game never saw made.
    body = Body{};
    body.player = player;
    body.entity = entity;
  }
  if (!entity) {
    return;
  }
  worn::heed_dressing(binding::attachment_manager(entity), actor);
  if (!(body.fields == fields) && !(body.unread && *body.unread == fields)) {
    std::vector<integration::ModelCut> orders;
    if (!integration::parse_model_cuts(fields.cuts, fields.steps, orders)) {
      body.unread = {std::string(fields.cuts), std::string(fields.steps)};
      return;
    }
    body.fields = {std::string(fields.cuts), std::string(fields.steps)};
    take_field(body, orders, !changed_body, now);
    body.checked_at = -1.0;
  }
  // The first cut waits for the files of the layers the body came with.
  const std::optional<shape::LayersOn> on = shape::layers_on(player, entity);
  if (!on) {
    return;
  }
  if (body.layered != on->number) {
    body.layered = on->number;
    for (Piece& piece : body.pieces) {
      const bool untouched =
          !piece.shaped && std::none_of(piece.cuts.begin(), piece.cuts.end(),
                                        [](const Cut& cut) { return cut.work.valid(); });
      if (untouched) {
        piece.layers = on->layers;
      }
      piece.outdated = piece.outdated || (!piece.original.empty() && !piece.cuts.empty() &&
                                          !suits(piece, on->layers));
    }
  }
  const bool check = now - body.checked_at >= kCheckSeconds;
  if (check) {
    body.checked_at = now;
    worn::drop_unasked(binding::attachment_manager(entity));
  }
  if (body.pieces.empty()) {
    return;
  }
  for (Piece& piece : body.pieces) {
    work_on(body, local, piece, on->layers, check, now);
    colour_pieces(body, piece);
  }
  std::erase_if(body.pieces,
                [](const Piece& piece) { return piece.cuts.empty() && piece.original.empty(); });
}

shape::Cuts shown_cuts(std::uint32_t player) {
  shape::Cuts all;
  const auto body = bodies.find(player);
  if (body == bodies.end()) {
    return all;
  }
  all.layered = body->second.layered;
  for (Piece& piece : body->second.pieces) {
    all.shapes += piece.shapes;
    all.ready = all.ready && !awaits_skin(piece);
    for (Cut& cut : piece.cuts) {
      if (!shows(piece, cut)) {
        continue;
      }
      if (cut.uncovered->hangs && !cut.led()) {
        // The script led it to its end.
        Uncovered fallen = *cut.uncovered;
        fallen.id = ++uncovered_count;
        fallen.hangs = false;
        cut.uncovered = std::make_shared<const Uncovered>(std::move(fallen));
      }
      all.uncovered.push_back(cut.uncovered);
    }
  }
  return all;
}

std::string original_of(std::uint32_t player, const std::string& path) {
  if (const auto body = bodies.find(player); body != bodies.end()) {
    for (const Piece& piece : body->second.pieces) {
      if (piece.worn.path == path && !piece.original.empty()) {
        return piece.original;
      }
    }
  }
  return path;
}

std::vector<std::pair<std::string, float>> shown_weights(std::uint32_t player) {
  std::vector<std::pair<std::string, float>> all;
  const auto body = bodies.find(player);
  if (body == bodies.end()) {
    return all;
  }
  for (const Piece& piece : body->second.pieces) {
    for (const Cut& cut : piece.cuts) {
      if (!cut.started || !cut.prepared || cut.shown < 0.0f ||
          piece.worn.path != cut.opening.path) {
        continue;
      }
      const std::vector<float> weights = opening_weights(cut.prepared->opening, cut.shown);
      for (std::size_t step = 0; step < weights.size(); ++step) {
        if (!cut.prepared->shapes[step].empty()) {
          all.emplace_back(cut.prepared->shapes[step], weights[step]);
        }
      }
    }
  }
  return all;
}

std::optional<BladeFrame> blades_of(std::uint32_t player, std::uint32_t cut, double now) {
  const auto body = bodies.find(player);
  if (body == bodies.end() || !body->second.entity) {
    return std::nullopt;
  }
  for (const Piece& piece : body->second.pieces) {
    for (const Cut& one : piece.cuts) {
      if (one.order.id != cut) {
        continue;
      }
      if (!one.path || one.path->points.empty() || (!one.started && !one.done)) {
        return std::nullopt;
      }
      const auto metres = one.done ? one.path->length : float(one.blades.at(now));
      return blade_frame(*one.path, metres, [&](std::size_t joint) {
        return joint_move(body->second.entity, one.path->joints, joint);
      });
    }
  }
  return std::nullopt;
}

void keep_only(const std::vector<std::uint32_t>& shown, double now) {
  turn_taken = false;
  cutting.free_done();
  falling.free_done();
  baring.free_done();
  std::erase_if(bodies, [&](const auto& body) {
    const bool gone = !std::binary_search(shown.begin(), shown.end(), body.first);
    if (gone) {
      loose_pieces::follow(body.first, {});
    }
    return gone;
  });
  if (now - forgot_at >= kForgetSeconds) {
    forgot_at = now;
    worn::forget_gone();
  }
  loose_pieces::tick(
      [](std::uint32_t player) {
        const auto body = bodies.find(player);
        return body == bodies.end() ? nullptr : body->second.entity;
      },
      limits(quality()).pieces, now);
}

void reset() {
  bodies.clear();
  loose_pieces::reset();
  worn::forget();
  forgot_at = 0.0;
}

}  // namespace kcds::runtime::appearance::cut
