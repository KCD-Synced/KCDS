// Where on a cut's line the blades are: a script leads them stretch by stretch, or lets them do the
// whole line at once (Player.cutModel, Player.continueCut).
//
// Plain math, no game calls: any thread.
#pragma once

#include <algorithm>
#include <cmath>

namespace kcds::runtime::appearance::cut {

class Blades {
 public:
  // Metres from the start of the line. Beyond its end while the last cloth behind them opens.
  double at(double now) const {
    if (since_ < 0.0) {
      return from_;
    }
    const double time = std::max(now - since_, 0.0);
    const double way = time * speed_;
    if (whole_) {
      return time < arrives_ ? from_ + way : to_ + (time - arrives_) * beyond_;
    }
    return to_ < from_ ? std::max(from_ - way, to_) : std::min(from_ + way, to_);
  }

  // Halts them, `metres` from the start.
  void rest(double metres) {
    from_ = metres;
    since_ = -1.0;
  }

  // From where they are at `now` they go to `to` in `duration` seconds and wait there. Going back
  // they close the cut again.
  void go(double now, double to, double duration) {
    rest(at(now));
    whole_ = false;
    to_ = to;
    move(now, std::fabs(to_ - from_), duration);
  }

  // From where they are at `now` they do the rest of the line in `duration` seconds, the same on
  // every game. `tail`: how far beyond its end they go, at the same pace but in kMostAfter seconds
  // at most, until the last cloth is open.
  void go_through(double now, double length, double tail, double duration) {
    rest(at(now));
    if (length - from_ < kThere) {
      rest(std::max(length, from_));
    }
    whole_ = true;
    to_ = std::max(length, from_);
    move(now, to_ - from_, duration);
    arrives_ = to_ > from_ ? duration : 0.0;
    beyond_ = std::max(speed_, tail / std::max(std::min(duration, kMostAfter), 0.001));
  }

 private:
  static constexpr double kMostAfter = 1.0;
  // Blades a script sent to the end can stand this far before it: the way there is rounded.
  static constexpr double kThere = 0.001;

  void move(double now, double way, double duration) {
    since_ = now;
    speed_ = way / std::max(duration, 0.001);
  }

  double from_ = 0.0;
  double to_ = 0.0;
  double since_ = -1.0;
  double speed_ = 0.0;
  // For the whole line: the seconds to its end, and the pace beyond it.
  double arrives_ = 0.0;
  double beyond_ = 0.0;
  bool whole_ = false;
};

}  // namespace kcds::runtime::appearance::cut
