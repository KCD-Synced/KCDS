#pragma once

namespace kcds::runtime::level {

// What an edit the server sends again (changed or as it was) does next.
enum class Resent {
  LookFor,       // not on its object yet: looked for as a new edit is
  ApplyNow,      // an entity's: put on it in the next frame (apply checks it still stands)
  RecheckFirst,  // a brush's: its copies are looked for again first, then it is put on them
};

// `known`: the edit was held already; `on_object`: it found its object; `entity`: it edits an
// entity, not a brush. A brush's copies are render nodes the level frees as it streams their place
// out: an edit sent again after a long move (every edit, as a player switches characters) put
// itself on copies freed since they were last looked for, and the game crashed in the first one.
// They are looked for again first, in the frame's share for rechecks (hundreds come at once).
inline Resent resent(bool known, bool on_object, bool entity) {
  if (!known || !on_object) {
    return Resent::LookFor;
  }
  return entity ? Resent::ApplyNow : Resent::RecheckFirst;
}

}  // namespace kcds::runtime::level
