// The Asset/Animation Studio's level discovery, apart from the game: portable, so a test can drive
// it without WHGame.dll.
//
// The studio's level kcds_studio reaches the game in two steps, neither of which writes into the
// game's install folder (a Microsoft Store / Xbox Game Pass install is read-only):
//
//   marker  a pack of KCDS's own with an empty Levels/kcds_studio/level.pak, mounted before the
//           game's scan of its levels (maps/level_marker.hpp), so the scan lists the level; or,
//           when it was not mounted by then, listed by a later rescan of the level system
//           (maps/custom_maps.hpp request_listing);
//   level   the level's own bytes, handed to the game from memory (assets/memory_paks).
//
// The level is Ready when both are done. Ready is as far as the game can be asked: a mounted marker
// pack is not proof that the game's scan listed the level, so a world that never stands is caught
// by the load watch (LoadWatch) and ends with an error, never an endless loading screen. The
// states, with the reason of the last failure:
//
//   Uninitialized  neither is known yet (or the marker's late listing is still on its way);
//   MarkerMounted  the marker lists the level, the level's bytes are not provided yet;
//   Ready          both done; kept for the rest of the session (a repeated entry does nothing);
//   Failed         the last attempt failed; the next attempt starts again (Failed is not final).
//
// Not thread safe: the owner holds its own lock.
#pragma once

namespace kcds::runtime::studio {

enum class LevelState { Uninitialized, MarkerMounted, Ready, Failed };

enum class LevelError {
  None,
  // The marker was not mounted at startup; a later rescan was asked for and has not come yet.
  ListingPending,
  // The marker pack could not be written or mounted, and the late listing failed for good.
  MarkerNotMounted,
  // The game's hooks that serve a pak from memory are not in.
  MemoryPaksUnavailable,
  // Neither the sealed copy nor the player's own game files give the level.
  LevelUnavailable,
  // The bytes were built, but the memory pak registry did not accept them.
  LevelPakRejected,
};

inline const char* describe(LevelError error) {
  switch (error) {
    case LevelError::None:
      return "no error";
    case LevelError::ListingPending:
      return "the studio's level is still being listed by the game";
    case LevelError::MarkerNotMounted:
      return "the game could not be given the studio's level listing";
    case LevelError::MemoryPaksUnavailable:
      return "the game's in-memory pak support is not available";
    case LevelError::LevelUnavailable:
      return "the studio's level could not be made from the game's files";
    case LevelError::LevelPakRejected:
      return "the memory pak registry rejected the studio's level. Restart the game to clear "
             "mounted packs";
  }
  return "unknown error";
}

inline const char* describe(LevelState state) {
  switch (state) {
    case LevelState::Uninitialized:
      return "uninitialized";
    case LevelState::MarkerMounted:
      return "marker mounted";
    case LevelState::Ready:
      return "ready";
    case LevelState::Failed:
      return "failed";
  }
  return "unknown";
}

class Discovery {
 public:
  LevelState state() const {
    if (failed_) {
      return LevelState::Failed;
    }
    if (marker_ && level_) {
      return LevelState::Ready;
    }
    return marker_ ? LevelState::MarkerMounted : LevelState::Uninitialized;
  }

  // The reason of the last failure (or of the wait for the late listing); None when there is none.
  LevelError error() const {
    return error_;
  }

  bool ready() const {
    return state() == LevelState::Ready;
  }

  // At startup: the marker pack was mounted before the game's scan, or not.
  void marker_result(bool mounted) {
    if (mounted) {
      marker_ = true;
      if (error_ == LevelError::MarkerNotMounted || error_ == LevelError::ListingPending) {
        error_ = LevelError::None;
        failed_ = false;
      }
    } else if (!marker_) {
      failed_ = true;
      error_ = LevelError::MarkerNotMounted;
    }
  }

  // Makes the level Ready if it can be, in the order: the in-memory pak support (checked before
  // anything is made), the level's bytes, the marker's listing. `ops` offers:
  //   bool memory_paks_available();
  //   LevelError provision_level();  // None only after memory_paks accepts the level
  //   bool listed();            // the game lists the level (a late rescan came)
  //   bool listing_failed();    // the late listing failed for good
  //   void request_listing();   // asks for the marker to be mounted and the levels scanned again
  // With `ask_listing` false a missing marker is not asked for (the start is not past the point
  // where it is mounted). True when Ready; a false with LevelError::ListingPending is a wait, not a
  // failure.
  template <class Ops>
  bool provide(Ops& ops, bool ask_listing = true) {
    if (ready()) {
      return true;
    }
    failed_ = false;
    error_ = LevelError::None;
    if (!ops.memory_paks_available()) {
      return fail(LevelError::MemoryPaksUnavailable);
    }
    if (!level_) {
      const LevelError result = ops.provision_level();
      if (result != LevelError::None) {
        return fail(result);
      }
      level_ = true;
    }
    if (!marker_) {
      if (ops.listed()) {
        marker_ = true;
      } else if (ops.listing_failed()) {
        return fail(LevelError::MarkerNotMounted);
      } else {
        if (ask_listing && !asked_) {
          asked_ = true;
          ops.request_listing();
        }
        error_ = LevelError::ListingPending;
        return false;
      }
    }
    return true;
  }

 private:
  bool fail(LevelError error) {
    failed_ = true;
    error_ = error;
    return false;
  }

  bool marker_ = false;
  bool level_ = false;
  bool failed_ = false;
  bool asked_ = false;
  LevelError error_ = LevelError::None;
};

// The main menu's start of the studio: `apply` switches the game over to the tool (developer mode,
// the tool's variables), `check` asks whether the studio's level is Ready, and a failed check calls
// `rollback`, which gives back what apply changed, so the menu stays as it was. True when started.
template <class Apply, class Check, class Rollback>
bool start_with_rollback(Apply apply, Check check, Rollback rollback) {
  apply();
  if (check()) {
    return true;
  }
  rollback();
  return false;
}

// How long a world of the studio waits for its level (the late listing comes with the engine's next
// frames) before it gives up, and how often it asks again meanwhile.
class ReadyWait {
 public:
  enum class Step { Retry, Wait, Expired };

  ReadyWait(double limit_seconds, double retry_seconds)
      : limit_(limit_seconds), retry_(retry_seconds) {
  }

  Step step(double now) {
    if (!begun_) {
      begun_ = true;
      began_ = now;
      last_ = now;
      return Step::Retry;
    }
    if (now - began_ >= limit_) {
      return Step::Expired;
    }
    if (now - last_ >= retry_) {
      last_ = now;
      return Step::Retry;
    }
    return Step::Wait;
  }

  void reset() {
    begun_ = false;
  }

 private:
  double limit_;
  double retry_;
  bool begun_ = false;
  double began_ = 0;
  double last_ = 0;
};

// How long a studio world may take to stand once it was requested (the game loads its level)
// before the start is given up with an error: a level the game's scan missed never loads, and no
// other signal says so.
class LoadWatch {
 public:
  explicit LoadWatch(double limit_seconds) : limit_(limit_seconds) {
  }

  // True once, when the world has been requested for the limit and still does not stand. A world
  // that is not requested, or that stands, starts the count over.
  bool timed_out(bool requested, bool standing, double now) {
    if (!requested || standing) {
      since_ = -1.0;
      fired_ = false;
      return false;
    }
    if (since_ < 0.0) {
      since_ = now;
      return false;
    }
    if (fired_ || now - since_ < limit_) {
      return false;
    }
    fired_ = true;
    return true;
  }

 private:
  double limit_;
  double since_ = -1.0;
  bool fired_ = false;
};

}  // namespace kcds::runtime::studio
