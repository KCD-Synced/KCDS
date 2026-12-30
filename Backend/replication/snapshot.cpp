#include "kcd2s/replication/snapshot.hpp"

#include <algorithm>
#include <bit>
#include <cassert>
#include <chrono>
#include <span>
#include <string>
#include <type_traits>

#include "kcd2s/core/bits.hpp"
#include "kcd2s/core/seq.hpp"
#include "kcd2s/replication/field_codec.hpp"

namespace kcd2s::replication {

using core::BitReader;
using core::BitWriter;

namespace {

void encode_construct(BitWriter& w, const World& world, const SchemaRegistry& schema,
                      core::EntityId e) {
  const EntitySlot* s = world.slot(e);
  const TypeDef* td = schema.get(s->type);
  w.write_varuint(e);
  w.write_bits(s->type, 32);
  w.write_bits(s->stateEpoch, 8);
  for (const FieldDef& fd : td->fields) {
    const FieldValue* v = world.read(e, fd.id);
    encode_field(w, fd, v ? *v : FieldValue{});
  }
}

// The bits a field index (or a count up to `field_count`) takes in a compact mask.
int compact_index_bits(std::size_t field_count) {
  int bits = 1;
  while ((std::size_t{1} << bits) <= field_count) {
    ++bits;
  }
  return bits;
}

// Stack-backed field bitmask for common entity schemas (up to 128 fields), with a heap fallback
// for larger schemas.
struct FieldMask {
  static constexpr std::size_t kStackBits = 128;
  static constexpr std::size_t kStackWords = kStackBits / 64;

  std::size_t size = 0;
  std::array<std::uint64_t, kStackWords> words{};
  std::vector<std::uint64_t> heap;

  explicit FieldMask(std::size_t field_count) : size(field_count) {
    if (field_count > kStackBits) {
      heap.assign((field_count + 63) / 64, 0);
    }
  }

  void set(std::size_t idx) {
    if (size <= kStackBits) {
      words[idx >> 6] |= (std::uint64_t{1} << (idx & 63));
    } else {
      heap[idx >> 6] |= (std::uint64_t{1} << (idx & 63));
    }
  }

  bool test(std::size_t idx) const {
    const std::uint64_t word = (size <= kStackBits) ? words[idx >> 6] : heap[idx >> 6];
    return (word & (std::uint64_t{1} << (idx & 63))) != 0;
  }

  std::size_t popcount() const {
    std::size_t count = 0;
    if (size <= kStackBits) {
      const std::size_t used = (size + 63) / 64;
      for (std::size_t w = 0; w < used; ++w) {
        count += static_cast<std::size_t>(std::popcount(words[w]));
      }
    } else {
      for (std::uint64_t word : heap) {
        count += static_cast<std::size_t>(std::popcount(word));
      }
    }
    return count;
  }
};

// The changed-field mask of an UPDATE in `form` (MaskForm).
void write_mask(BitWriter& w, const FieldMask& mask, MaskForm form) {
  if (form == MaskForm::Compact) {
    const std::size_t count = mask.popcount();
    const int index_bits = compact_index_bits(mask.size);
    const bool list = std::size_t(index_bits) * (count + 1) < mask.size;
    w.write_bool(list);
    if (list) {
      w.write_bits(count, index_bits);
      for (std::size_t f = 0; f < mask.size; ++f) {
        if (mask.test(f)) {
          w.write_bits(f, index_bits);
        }
      }
      return;
    }
  }
  for (std::size_t f = 0; f < mask.size; ++f) {
    w.write_bool(mask.test(f));
  }
}

// Reads a mask written by write_mask; false when it names a field the type does not have.
bool read_mask(BitReader& r, FieldMask& mask, MaskForm form) {
  if (form == MaskForm::Compact && r.read_bool()) {
    const int index_bits = compact_index_bits(mask.size);
    const std::size_t count = r.read_bits(index_bits);
    for (std::size_t i = 0; i < count; ++i) {
      const std::size_t f = r.read_bits(index_bits);
      if (f >= mask.size) {
        return false;
      }
      mask.set(f);
    }
    return !r.overrun();
  }
  for (std::size_t f = 0; f < mask.size; ++f) {
    if (r.read_bool()) {
      mask.set(f);
    }
  }
  return !r.overrun();
}

void encode_update(BitWriter& w, const World& world, const SchemaRegistry& schema, core::EntityId e,
                   std::span<const core::FieldId> changed, MaskForm form = MaskForm::Bits) {
  const EntitySlot* s = world.slot(e);
  const TypeDef* td = schema.get(s->type);
  w.write_varuint(e);
  w.write_bits(s->stateEpoch, 8);
  FieldMask mask(td->field_count());
  for (core::FieldId f : changed)
    mask.set(f);
  write_mask(w, mask, form);
  for (std::size_t f = 0; f < td->field_count(); ++f) {
    if (!mask.test(f))
      continue;
    const FieldValue* v = world.read(e, static_cast<core::FieldId>(f));
    encode_field(w, td->fields[f], v ? *v : FieldValue{});
  }
}

float priority_of(const BuildOptions* opts, core::EntityId e) {
  if (!opts)
    return 0.0f;
  if (opts->priority_of)
    return opts->priority_of(e);
  if (!opts->priority)
    return 0.0f;
  auto it = opts->priority->find(e);
  return it == opts->priority->end() ? 0.0f : it->second;
}

bool is_mandatory(const BuildOptions* opts, core::EntityId e) {
  return opts && opts->mandatory && opts->mandatory->count(e) != 0;
}

std::size_t varuint_bytes(std::uint64_t v) {
  std::size_t bytes = 1;
  while (v >= 0x80u) {
    v >>= 7;
    ++bytes;
  }
  return bytes;
}

// The CONSTRUCT encoding of `e`: the tick's shared one when there is a cache, otherwise (or while
// another build is encoding it) a copy stored in the next slot provided by `next_encoding`.
template <typename NextEncoding>
const BitWriter* construct_encoding_of(const World& world, const SchemaRegistry& schema,
                                       core::EntityId e, const BuildOptions* opts,
                                       NextEncoding& next_encoding) {
  if (opts && opts->constructs) {
    if (const BitWriter* shared = opts->constructs->encoding(world, e))
      return shared;
  }
  BitWriter& out = next_encoding();
  encode_construct(out, world, schema, e);
  return &out;
}

}  // namespace

void ConstructCache::reset(std::size_t rows) {
  if (rows > capacity_) {
    entries_ = std::make_unique<Entry[]>(rows);
    capacity_ = rows;
  } else {
    for (std::size_t i = 0; i < rows; ++i)
      entries_[i].state.store(kEmpty, std::memory_order_relaxed);
  }
  rows_ = rows;
  encoded_.store(0, std::memory_order_relaxed);
  reused_.store(0, std::memory_order_relaxed);
}

const BitWriter* ConstructCache::encoding(const World& world, core::EntityId e) {
  const std::uint32_t row = world.row_index(e);
  if (row == EntityLookup::kNotFound || row >= rows_)
    return nullptr;
  Entry& entry = entries_[row];
  if (entry.state.load(std::memory_order_acquire) == kReady) {
    reused_.fetch_add(1, std::memory_order_relaxed);
    return &entry.bits;
  }
  std::uint8_t expected = kEmpty;
  if (!entry.state.compare_exchange_strong(expected, kEncoding, std::memory_order_acquire)) {
    if (expected == kReady) {
      reused_.fetch_add(1, std::memory_order_relaxed);
      return &entry.bits;
    }
    return nullptr;  // another build is encoding it right now
  }
  entry.bits.clear();
  encode_construct(entry.bits, world, world.schema(), e);
  encoded_.fetch_add(1, std::memory_order_relaxed);
  entry.state.store(kReady, std::memory_order_release);
  return &entry.bits;
}

void UpdateCache::reset(const World& world, std::initializer_list<MaskForm> forms) {
  bits_ = false;
  compact_ = false;
  for (const MaskForm form : forms) {
    (form == MaskForm::Compact ? compact_ : bits_) = true;
  }
  const std::size_t rows = world.row_count();
  const bool same_world = (world_ == &world && world_id_ == world.world_id());
  if (rows > capacity_) {
    entries_ = std::make_unique<Row[]>(rows);
    capacity_ = rows;
    retained_bytes_.store(0, std::memory_order_relaxed);
  } else {
    for (std::size_t row = 0; row < rows; ++row) {
      for (auto& entry : entries_[row].entries) {
        entry.key.store(kEmpty, std::memory_order_relaxed);
      }
    }
  }
  // Skip rebuilding BaselineIntervals when the same live entity sits in the row and neither its
  // fields nor its state epoch changed since its intervals were last built.
  std::vector<core::Tick> changes;
  for (std::size_t row = 0; row < rows; ++row) {
    const core::EntityId entity = world.row_entity(row);
    Row& cached = entries_[row];
    if (entity == core::kInvalidEntity) {
      cached.entity = core::kInvalidEntity;
      cached.change_seq = 0;
      continue;
    }
    const std::uint64_t seq = world.row_change_seq(row);
    if (same_world && cached.entity == entity && cached.change_seq == seq) {
      continue;
    }
    const std::span<const core::Tick> field_changes = world.row_field_change_ticks(row);
    changes.clear();
    changes.reserve(field_changes.size() + 1);
    changes.insert(changes.end(), field_changes.begin(), field_changes.end());
    changes.push_back(world.row_epoch_change_tick(row));
    cached.intervals.reset(changes);
    cached.entity = entity;
    cached.change_seq = seq;
  }
  rows_ = rows;
  world_ = &world;
  world_id_ = world.world_id();
  tick_ = world.tick();
}

const UpdateCache::Delta* UpdateCache::delta(const World& world, core::EntityId entity,
                                             core::Tick baseline, bool* reused,
                                             Fallback* fallback) {
  if (reused) {
    *reused = false;
  }
  if (fallback) {
    *fallback = Fallback::None;
  }
  if (world_ != &world || tick_ != world.tick()) {
    if (fallback) {
      *fallback = Fallback::Phase;
    }
    return nullptr;
  }
  const std::uint32_t row = world.row_index(entity);
  if (row == EntityLookup::kNotFound || row >= rows_) {
    if (fallback) {
      *fallback = Fallback::Phase;
    }
    return nullptr;
  }
  const std::uint64_t baseline_key = std::uint64_t{entries_[row].intervals.key(baseline)} << 2;
  for (auto& entry : entries_[row].entries) {
    auto key = entry.key.load(std::memory_order_acquire);
    if (key == kEmpty) {
      if (entry.key.compare_exchange_strong(key, baseline_key | kEncoding,
                                            std::memory_order_acq_rel)) {
        const auto changed = world.changed_since(entity, baseline);
        entry.value.changed =
            !changed.empty() || core::seq_greater(world.epoch_change_tick(entity), baseline);
        const std::size_t old_capacity =
            entry.value.bits.bytes().capacity() + entry.value.compact.bytes().capacity();
        entry.value.bits.clear();
        entry.value.compact.clear();
        if (entry.value.changed && bits_) {
          encode_update(entry.value.bits, world, world.schema(), entity, changed);
        }
        if (entry.value.changed && compact_) {
          encode_update(entry.value.compact, world, world.schema(), entity, changed,
                        MaskForm::Compact);
        }
        const std::size_t new_capacity =
            entry.value.bits.bytes().capacity() + entry.value.compact.bytes().capacity();
        const std::size_t growth = new_capacity - old_capacity;
        const auto before = retained_bytes_.fetch_add(growth, std::memory_order_relaxed);
        if (new_capacity > byte_limit_ || before > byte_limit_ - growth) {
          entry.value.bits = BitWriter{};
          entry.value.compact = BitWriter{};
          retained_bytes_.fetch_sub(new_capacity, std::memory_order_relaxed);
          entry.key.store(baseline_key | kUncached, std::memory_order_release);
          if (fallback) {
            *fallback = Fallback::Memory;
          }
          return nullptr;
        }
        entry.key.store(baseline_key | kReady, std::memory_order_release);
        return &entry.value;
      }
    }
    if ((key & ~std::uint64_t{3}) == baseline_key) {
      if ((key & 3) == kReady) {
        if (reused) {
          *reused = true;
        }
        return &entry.value;
      }
      if (fallback) {
        *fallback = (key & 3) == kUncached ? Fallback::Memory : Fallback::Busy;
      }
      return nullptr;
    }
  }
  if (fallback) {
    *fallback = Fallback::Variants;
  }
  return nullptr;
}

namespace {

// The lists one snapshot build works through (build_snapshot_impl), kept per thread.
struct BuildCand {
  bool is_construct;
  std::size_t idx;
  float score;
  std::size_t bytes;
  const BitWriter* encoding;
};

struct FieldRange {
  std::size_t offset = 0;
  std::size_t count = 0;
};

struct BuildScratch {
  std::vector<core::EntityId> enter;
  std::vector<core::EntityId> stay;
  std::vector<core::EntityId> leave;
  std::vector<core::EntityId> updated;
  std::vector<core::FieldId> updated_field_ids;
  std::vector<FieldRange> updated_field_ranges;
  std::vector<const BitWriter*> update_encoding;
  std::vector<std::size_t> include_construct;
  std::vector<std::size_t> include_update;
  std::vector<const BitWriter*> construct_encoding;
  std::vector<BitWriter> encodings;
  std::vector<BuildCand> mandatory;
  std::vector<BuildCand> cands;
  std::vector<core::EntityId> deferred;
  BitWriter writer;
};

template <typename AOI>
std::vector<std::uint8_t> build_snapshot_impl(const World& world, core::Tick snapTick,
                                              const AOI& aoi_set, const SnapshotView& client,
                                              SnapshotStats* stats, const BuildOptions* opts,
                                              std::vector<core::EntityId>* out_constructed,
                                              std::vector<core::EntityId>* out_updated,
                                              std::unordered_set<core::EntityId>* new_scope) {
  SnapshotTimings* timings = opts ? opts->timings : nullptr;
  std::chrono::steady_clock::time_point phase_started{};
  if (timings) {
    *timings = {};
    phase_started = std::chrono::steady_clock::now();
  }
  const auto finish_phase = [&](SnapshotPhase phase) {
    if (timings) {
      const auto now = std::chrono::steady_clock::now();
      timings->seconds[static_cast<std::size_t>(phase)] +=
          std::chrono::duration<double>(now - phase_started).count();
      phase_started = now;
    }
  };
  if (stats) {
    stats->update_cache_hits = 0;
    stats->update_cache_misses = 0;
    stats->update_cache_fallbacks = 0;
    stats->update_cache_busy_fallbacks = 0;
    stats->update_cache_variant_fallbacks = 0;
    stats->update_cache_memory_fallbacks = 0;
    stats->update_cache_phase_fallbacks = 0;
  }
  const SchemaRegistry& schema = world.schema();

  // The build's lists live in this thread's scratch, emptied here and kept with their room: a
  // server builds a snapshot for every client every tick, and growing them anew each time was a
  // good part of its allocations. Nothing in them outlives this call.
  thread_local BuildScratch scratch;
  auto& enter = scratch.enter;
  auto& stay = scratch.stay;
  auto& leave = scratch.leave;
  enter.clear();
  stay.clear();
  leave.clear();
  for (core::EntityId e : aoi_set) {
    if (client.inScope.count(e)) {
      stay.push_back(e);
    } else if (!(opts && opts->construct_in_flight && opts->construct_in_flight(e))) {
      enter.push_back(e);
    }
  }
  for (core::EntityId e : client.inScope)
    if (!aoi_set.contains(e))
      leave.push_back(e);

  // A stamped view already supplies canonical order. Public unordered input wrappers retain
  // their deduplication semantics and canonicalize here, independently of hash insertion order.
  if constexpr (!std::is_same_v<AOI, SnapshotAOI>) {
    std::sort(enter.begin(), enter.end());
    std::sort(stay.begin(), stay.end());
  }
  std::sort(leave.begin(), leave.end());
  finish_phase(SnapshotPhase::Scope);

  // Updates: entities in scope with changed fields or a newer forced-state epoch since the
  // client's baseline. An epoch-only change is an UPDATE with an empty field mask.
  auto& updated = scratch.updated;
  auto& updated_field_ids = scratch.updated_field_ids;
  auto& updated_field_ranges = scratch.updated_field_ranges;
  auto& update_encoding = scratch.update_encoding;
  updated.clear();
  updated_field_ids.clear();
  updated_field_ranges.clear();
  update_encoding.clear();
  for (core::EntityId e : stay) {
    const core::Tick* baseline = client.entityBaselines.find(e);
    const core::Tick baseline_tick = baseline ? *baseline : client.ackedBaseline;
    if (opts && opts->update_due && !opts->update_due(e)) {
      // Held unless something changed that may not wait.
      const bool urgent = core::seq_greater(world.epoch_change_tick(e), baseline_tick) ||
                          (opts->urgent_change_tick &&
                           core::seq_greater(opts->urgent_change_tick(e), baseline_tick));
      if (!urgent) {
        if (stats) {
          ++stats->updates_held;
        }
        continue;
      }
    }
    // The shared cache serves a client only when this phase encodes its mask form.
    if (opts && opts->updates && opts->updates->encodes(opts->mask_form)) {
      bool reused = false;
      UpdateCache::Fallback fallback;
      const auto* cached = opts->updates->delta(world, e, baseline_tick, &reused, &fallback);
      if (stats) {
        if (cached) {
          if (reused) {
            ++stats->update_cache_hits;
          } else {
            ++stats->update_cache_misses;
          }
        } else {
          ++stats->update_cache_fallbacks;
          switch (fallback) {
            case UpdateCache::Fallback::Busy:
              ++stats->update_cache_busy_fallbacks;
              break;
            case UpdateCache::Fallback::Variants:
              ++stats->update_cache_variant_fallbacks;
              break;
            case UpdateCache::Fallback::Memory:
              ++stats->update_cache_memory_fallbacks;
              break;
            case UpdateCache::Fallback::Phase:
              ++stats->update_cache_phase_fallbacks;
              break;
            case UpdateCache::Fallback::None:
              break;
          }
        }
      }
      if (cached) {
        if (cached->changed) {
          updated.push_back(e);
          updated_field_ranges.push_back(FieldRange{0, 0});
          const bool compact = opts->mask_form == MaskForm::Compact;
          update_encoding.push_back(compact ? &cached->compact : &cached->bits);
        }
        continue;
      }
    }
    const std::size_t field_offset = updated_field_ids.size();
    world.changed_since_into(e, baseline_tick, updated_field_ids);
    const std::size_t field_count = updated_field_ids.size() - field_offset;
    const bool epoch_changed = core::seq_greater(world.epoch_change_tick(e), baseline_tick);
    if (field_count == 0 && !epoch_changed)
      continue;
    updated.push_back(e);
    updated_field_ranges.push_back(FieldRange{field_offset, field_count});
    update_encoding.push_back(nullptr);
  }
  finish_phase(SnapshotPhase::Delta);

  const std::uint32_t budget = opts ? opts->byte_budget : 0;

  // Decide inclusion. Without a budget, include everything. With one, order constructs+updates by
  // priority (desc) and greedily include until the running size would exceed the budget.
  auto& include_construct = scratch.include_construct;  // indices into `enter`
  auto& include_update = scratch.include_update;        // indices into `updated`
  include_construct.clear();
  include_update.clear();
  auto& construct_encoding = scratch.construct_encoding;
  construct_encoding.assign(enter.size(), nullptr);

  if (budget == 0) {
    for (std::size_t i = 0; i < enter.size(); ++i)
      include_construct.push_back(i);
    for (std::size_t i = 0; i < updated.size(); ++i)
      include_update.push_back(i);
  } else {
    // Every pending entry is encoded once to learn its size (a CONSTRUCT possibly by another
    // client's build: see ConstructCache); included entries are spliced into the snapshot from
    // these encodings instead of being encoded a second time. Reserving upfront keeps every
    // recorded pointer valid while reusing existing BitWriter capacities across builds.
    const std::size_t max_encodings = enter.size() + updated.size();
    if (scratch.encodings.capacity() < max_encodings) {
      scratch.encodings.reserve(max_encodings);
    }
    std::size_t used_encodings = 0;
    auto next_encoding = [&]() -> BitWriter& {
      if (used_encodings == scratch.encodings.size()) {
        scratch.encodings.emplace_back();
      } else {
        scratch.encodings[used_encodings].clear();
      }
      return scratch.encodings[used_encodings++];
    };
    auto& mandatory = scratch.mandatory;
    auto& cands = scratch.cands;
    mandatory.clear();
    cands.clear();
    if (cands.capacity() < max_encodings) {
      cands.reserve(max_encodings);
    }
    for (std::size_t i = 0; i < enter.size(); ++i) {
      const BitWriter* encoding =
          construct_encoding_of(world, schema, enter[i], opts, next_encoding);
      const BuildCand cand{true, i, 0.0f, encoding->byte_size(), encoding};
      if (is_mandatory(opts, enter[i])) {
        mandatory.push_back(cand);
        continue;
      }
      cands.push_back(cand);
      cands.back().score = priority_of(opts, enter[i]);
    }
    for (std::size_t i = 0; i < updated.size(); ++i) {
      const BitWriter* encoding = update_encoding[i];
      if (!encoding) {
        BitWriter& out = next_encoding();
        const FieldRange range = updated_field_ranges[i];
        encode_update(
            out, world, schema, updated[i],
            std::span<const core::FieldId>(updated_field_ids.data() + range.offset, range.count),
            opts->mask_form);
        encoding = &out;
      }
      const BuildCand cand{false, i, 0.0f, encoding->byte_size(), encoding};
      if (is_mandatory(opts, updated[i])) {
        mandatory.push_back(cand);
        continue;
      }
      cands.push_back(cand);
      cands.back().score = priority_of(opts, updated[i]);
    }
    finish_phase(SnapshotPhase::Candidates);
    auto entity_of = [&](const BuildCand& c) {
      return c.is_construct ? enter[c.idx] : updated[c.idx];
    };
    std::sort(cands.begin(), cands.end(), [&](const BuildCand& a, const BuildCand& b) {
      if (a.score != b.score) {
        return a.score > b.score;
      }
      if (a.is_construct != b.is_construct) {
        return a.is_construct;
      }
      return entity_of(a) < entity_of(b);
    });
    finish_phase(SnapshotPhase::Order);

    auto include = [&](const BuildCand& c) {
      if (c.is_construct) {
        include_construct.push_back(c.idx);
        construct_encoding[c.idx] = c.encoding;
      } else {
        include_update.push_back(c.idx);
        update_encoding[c.idx] = c.encoding;
      }
    };

    // Header and count overhead estimate, then everything that is always sent.
    std::size_t running = 16;
    for (core::EntityId e : leave)
      running += varuint_bytes(e);
    for (const BuildCand& c : mandatory) {
      running += c.bytes;
      include(c);
    }
    // Once the caller authorizes overdraw, a large high-priority entry must not
    // keep losing to smaller updates that fit every tick. Send it alone among
    // optional entries, rather than adding it after already filling the budget.
    const bool overdrawn =
        !cands.empty() && opts->allow_overdraw && running + cands.front().bytes > budget;
    if (overdrawn) {
      include(cands.front());
    }
    auto& deferred = scratch.deferred;
    deferred.clear();
    for (std::size_t i = 0; i < cands.size(); ++i) {
      const BuildCand& c = cands[i];
      if (overdrawn) {
        if (i != 0) {
          deferred.push_back(entity_of(c));
        }
        continue;
      }
      if (running + c.bytes > budget) {
        deferred.push_back(entity_of(c));
        continue;  // skip (lower prio keeps being skipped too)
      }
      running += c.bytes;
      include(c);
    }
    if (stats) {
      stats->deferred_constructs = enter.size() - include_construct.size();
      stats->deferred_updates = updated.size() - include_update.size();
      stats->overdraw = overdrawn;
      stats->deferred.assign(deferred.begin(), deferred.end());
    }
  }
  finish_phase(SnapshotPhase::Selection);

  BitWriter& w = scratch.writer;
  w.clear();
  w.write_bits(snapTick, 32);
  w.write_bits(client.ackedBaseline, 32);

  w.write_varuint(include_construct.size());
  for (std::size_t i : include_construct) {
    const BitWriter* encoding = construct_encoding[i];
    if (!encoding && opts && opts->constructs)
      encoding = opts->constructs->encoding(world, enter[i]);
    if (!encoding || !w.append(*encoding))
      encode_construct(w, world, schema, enter[i]);
    if (out_constructed)
      out_constructed->push_back(enter[i]);  // only entities actually sent
  }

  w.write_varuint(include_update.size());
  // Every recorded encoding is already in this client's mask form.
  const MaskForm mask_form = opts ? opts->mask_form : MaskForm::Bits;
  for (std::size_t i : include_update) {
    if (!update_encoding[i] || !w.append(*update_encoding[i])) {
      const FieldRange range = updated_field_ranges[i];
      encode_update(
          w, world, schema, updated[i],
          std::span<const core::FieldId>(updated_field_ids.data() + range.offset, range.count),
          mask_form);
    }
    if (out_updated)
      out_updated->push_back(updated[i]);
  }

  w.write_varuint(leave.size());
  for (core::EntityId e : leave)
    w.write_varuint(e);

  // New scope = entities still in view and constructed: everything that stayed, plus the constructs
  // we actually emitted this tick (budget-deferred constructs are intentionally left out).
  if (new_scope) {
    for (core::EntityId e : stay) {
      new_scope->insert(e);
    }
    for (std::size_t i : include_construct) {
      new_scope->insert(enter[i]);
    }
  }

  if (stats) {
    stats->bytes = w.byte_size();
    stats->constructs = include_construct.size();
    stats->updates = include_update.size();
    stats->destructs = leave.size();
  }
  // The caller can time the whole function separately to expose the remaining return-buffer
  // copy and destruction of local scratch. Do not change those production paths to time them.
  finish_phase(SnapshotPhase::Serialization);
  return w.bytes();
}

}  // namespace

std::vector<std::uint8_t> build_snapshot_view(const World& world, core::Tick snapTick,
                                              const std::unordered_set<core::EntityId>& aoi,
                                              const SnapshotView& client, SnapshotStats* stats,
                                              const BuildOptions* opts,
                                              std::vector<core::EntityId>* out_constructed,
                                              std::vector<core::EntityId>* out_updated) {
  return build_snapshot_impl(world, snapTick, aoi, client, stats, opts, out_constructed,
                             out_updated, nullptr);
}

std::vector<std::uint8_t> build_snapshot_view(const World& world, core::Tick snapTick,
                                              const SnapshotAOI& aoi, const SnapshotView& client,
                                              SnapshotStats* stats, const BuildOptions* opts,
                                              std::vector<core::EntityId>* out_constructed,
                                              std::vector<core::EntityId>* out_updated) {
  assert(aoi.membership.belongs_to(world));
  assert(std::is_sorted(aoi.entities.begin(), aoi.entities.end()));
  assert(std::adjacent_find(aoi.entities.begin(), aoi.entities.end()) == aoi.entities.end());
  return build_snapshot_impl(world, snapTick, aoi, client, stats, opts, out_constructed,
                             out_updated, nullptr);
}

std::vector<std::uint8_t> build_snapshot(const World& world, core::Tick snapTick,
                                         const std::vector<core::EntityId>& aoi, ClientRepl& client,
                                         SnapshotStats* stats, const BuildOptions* opts,
                                         std::vector<core::EntityId>* out_constructed,
                                         std::vector<core::EntityId>* out_updated) {
  const std::unordered_set<core::EntityId> aoi_set(aoi.begin(), aoi.end());
  const SnapshotView view{client.ackedBaseline, client.entityBaselines, client.inScope};
  std::unordered_set<core::EntityId> new_scope;
  auto payload = build_snapshot_impl(world, snapTick, aoi_set, view, stats, opts, out_constructed,
                                     out_updated, &new_scope);
  client.inScope = std::move(new_scope);
  return payload;
}

bool Mirror::apply(const std::uint8_t* data, std::size_t len, MaskForm form) {
  BitReader r(data, len);
  const core::Tick snapTick = static_cast<core::Tick>(r.read_bits(32));
  const core::Tick baselineTick = static_cast<core::Tick>(r.read_bits(32));
  if (r.overrun())
    return false;
  // Snapshots are carried on an unordered channel. After a newer DESTRUCT was applied, a late
  // CONSTRUCT must not resurrect its body and consume a slot the server has already released.
  // Keep the latest acknowledgement on duplicates too; compare across the 32-bit tick wrap.
  if (has_applied_ && !core::seq_greater(snapTick, last_applied_)) {
    return true;
  }

  const std::uint64_t nConstruct = r.read_varuint();
  for (std::uint64_t i = 0; i < nConstruct; ++i) {
    const core::EntityId e = static_cast<core::EntityId>(r.read_varuint());
    const core::TypeId type = static_cast<core::TypeId>(r.read_bits(32));
    const std::uint8_t epoch = static_cast<std::uint8_t>(r.read_bits(8));
    if (r.overrun())
      return false;
    const TypeDef* td = schema_.get(type);
    if (!td)
      return false;
    Entity ent;
    ent.type = type;
    ent.epoch = epoch;
    ent.fields.resize(td->field_count());
    for (const FieldDef& fd : td->fields)
      ent.fields[fd.id] = decode_field(r, fd);
    if (r.overrun())
      return false;
    ent.revision = ++next_revision_;
    entities_[e] = std::move(ent);
  }

  const std::uint64_t nUpdate = r.read_varuint();
  for (std::uint64_t i = 0; i < nUpdate; ++i) {
    const core::EntityId e = static_cast<core::EntityId>(r.read_varuint());
    const std::uint8_t epoch = static_cast<std::uint8_t>(r.read_bits(8));
    if (r.overrun())
      return false;
    auto it = entities_.find(e);
    if (it == entities_.end())
      return false;  // update before construct: malformed for this client
    Entity& ent = it->second;
    const TypeDef* td = schema_.get(ent.type);
    if (!td)
      return false;
    ent.epoch = epoch;
    FieldMask mask(td->field_count());
    if (!read_mask(r, mask, form))
      return false;
    for (std::size_t f = 0; f < td->field_count(); ++f) {
      if (!mask.test(f))
        continue;
      ent.fields[f] = decode_field(r, td->fields[f]);
      ent.revision = ++next_revision_;
    }
    if (r.overrun())
      return false;
  }

  const std::uint64_t nDestruct = r.read_varuint();
  for (std::uint64_t i = 0; i < nDestruct; ++i) {
    const core::EntityId e = static_cast<core::EntityId>(r.read_varuint());
    entities_.erase(e);
  }
  if (r.overrun())
    return false;

  last_applied_ = snapTick;
  last_baseline_ = baselineTick;
  has_applied_ = true;
  return true;
}

}  // namespace kcd2s::replication
