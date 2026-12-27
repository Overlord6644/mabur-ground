#pragma once
// Wyvern: the ground's half of the 10 and 5 MHz switch; mabur's
// drone/src/narrow_link.h is the camera's and says how the two meet.
//
// By the signal, the ground asks for a width; the camera's word that it leaves
// makes this radio follow. When nothing at all is heard, as behind an obstacle, it
// goes to the narrowest channel, as the camera does, and waits there for as long as
// the session is held. When that is gone too, it goes from
// one to the other, four times as fast as the camera, until they hear each other.
//
// Pure: the caller tunes the radio when step() says so and tells tuned().
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace maburgs {

struct NarrowCfg {
  bool enable = false;
  double ten_dbm = -86.0;    // best antenna, smoothed: below it 10 MHz ...
  double five_dbm = -92.0;   // ... and below this 5; -200: never 5
  double back_db = 4.0;      // back this much above
  int hold_ms = 1500;        // but not sooner
};

class NarrowCtl {
 public:
  static constexpr double kAskMs = 400;     // no word from the camera: the order is taken back
  static constexpr double kTryMs = 150;     // nothing heard after an announced change (the camera: 120)
  static constexpr double kSilentMs = 300;  // nothing heard at all: search
  static constexpr double kSoonMs = 300;    // back so soon instead of hold_ms ...
  static constexpr double kClearDb = 8.0;   // ... when the signal is this much above what it takes
  static constexpr double kTurnMs = 500;     // without a session: so long at each width (the camera: 2000)
  static constexpr double kStayMs = 1200;    // but where something was heard, for a session to start
  static constexpr double kRoamMs = 120000;  // for so long at most
  static constexpr double kBackoffMs = 2000, kBackoffMaxMs = 60000;

  explicit NarrowCtl(NarrowCfg cfg) : cfg_(cfg) {}

  struct In {
    double now = 0;
    bool may = false;      // a session, a camera that can, no hop, no calibration
    double rssi_dbm = NAN;
    bool lost = false;     // no session, or a new one whose camera did not say yet what it can
    bool slow = false;     // the ladder is down where a narrow channel carries its rung
    uint8_t camera = 0;    // its last Telem: the width it is at or going to, 0 = wide
    double heard_ms = -1e18;  // its last packet, by the clock of `now`
  };

  // The width to tune this radio to (0 = wide), or nothing.
  std::optional<uint8_t> step(const In& in) {
    if (!std::isnan(in.rssi_dbm) && in.now - ema_ms_ >= 50) {
      const bool old = std::isnan(ema_) || in.now - ema_ms_ > 1000;
      ema_ = old ? in.rssi_dbm : 0.7 * ema_ + 0.3 * in.rssi_dbm;
      ema_ms_ = in.now;
    }
    const double age = in.now - since_;
    const bool heard = in.heard_ms > since_;
    if (enabled() && in.may) had_ = in.now;
    if (enabled() && in.lost && in.now - had_ < kRoamMs) {
      asked_ = tried_ = searching_ = false;
      roaming_ = true;
      order_ = at_;
      steady_ = in.now;
      if (age < kTurnMs || (heard && in.now - in.heard_ms < kStayMs)) return std::nullopt;
      return move(at_ ? 0 : five() ? 5 : 10, in.now);
    }
    if (roaming_) {
      roaming_ = false;
      if (!in.may && at_ != 0) return move(0, in.now);
    }
    if (!in.may && !searching_ && !asked_ && !tried_ && at_ == 0) return std::nullopt;
    if (tried_) {  // the camera said it leaves, this radio followed
      if (heard) { tried_ = false; fails_ = 0; ++switches_; steady_ = in.now; return std::nullopt; }
      if (age < kTryMs) return std::nullopt;
      tried_ = false;
      failed(in.now);
      return move(from_, in.now);
    }
    if (searching_) {
      if (heard) { searching_ = false; ++found_; order_ = at_; steady_ = in.now; return std::nullopt; }
      if (in.may) return std::nullopt;
      searching_ = false;
      order_ = 0;
      if (at_ == 0) return std::nullopt;
      return move(0, in.now);
    }
    if (enabled() && in.may && in.heard_ms > -1e17 && in.now - std::max(in.heard_ms, steady_) >= kSilentMs) {
      return search(in.now);
    }
    if (asked_) {
      if (in.camera == order_) {
        asked_ = false;
        tried_ = true;
        from_ = at_;
        return move(order_, in.now);
      }
      if (age >= kAskMs) {
        failed(in.now);
        // Too weak for the order itself to get through: the ground goes first, the
        // camera follows when it hears nothing more. Asking again took 6 s (2026-12-27).
        if (enabled() && in.may && rank(order_) > rank(at_)) return search(in.now);
        asked_ = false;
        order_ = at_;
      }
      return std::nullopt;
    }
    const uint8_t want = wanted(in);
    if (want != at_ && in.now >= blocked_until_) {
      order_ = want;
      asked_ = true;
      since_ = in.now;
    }
    return std::nullopt;
  }

  // The radio is tuned, at `now`: only what is heard from here on counts.
  void tuned(double now) { since_ = now; }

  bool enabled() const { return force_ ? *force_ != 0 : cfg_.enable; }
  bool five() const { return force_ ? *force_ == 5 : cfg_.five_dbm > -200.0; }
  uint8_t order() const { return searching_ ? at_ : order_; }  // what the RCFs ask for
  uint8_t at() const { return at_; }
  bool busy() const { return asked_ || tried_ || searching_; }  // RCFs go out faster
  bool searching() const { return searching_ || roaming_; }
  double level_dbm() const { return ema_; }
  long switches() const { return switches_; }
  long failures() const { return failures_; }
  long lost() const { return lost_; }
  long found() const { return found_; }
  // For the bench: 0, 10 or 5 whatever the signal; nullopt: by the signal again.
  void force(std::optional<uint8_t> w) { force_ = w; blocked_until_ = -1e18; fails_ = 0; }

 private:
  uint8_t wanted(const In& in) const {
    if (!in.may) return 0;
    if (force_) return *force_;
    if (!cfg_.enable) return 0;
    if (in.now - ema_ms_ >= 500) return at_;  // no signal known: as it is
    auto need = [&](double margin) -> uint8_t {
      return ema_ < cfg_.five_dbm + margin ? 5 : ema_ < cfg_.ten_dbm + margin ? 10 : 0;
    };
    uint8_t w = need(0);
    if (rank(w) > rank(at_)) return at_ == 0 && !in.slow ? 0 : w;
    const bool clear = need(cfg_.back_db + kClearDb) == 0;
    if (in.now - steady_ < (clear ? std::min<double>(kSoonMs, cfg_.hold_ms) : cfg_.hold_ms)) return at_;
    w = need(cfg_.back_db);
    return rank(w) < rank(at_) ? w : at_;
  }
  static int rank(uint8_t w) { return w == 0 ? 0 : w == 10 ? 1 : 2; }
  std::optional<uint8_t> search(double now) {
    searching_ = true;
    asked_ = false;
    ++lost_;
    order_ = five() ? 5 : 10;
    since_ = now;
    if (order_ == at_) return std::nullopt;
    return move(order_, now);
  }
  uint8_t move(uint8_t to, double now) { at_ = to; since_ = now; if (!searching_ && !tried_) order_ = to; return to; }
  void failed(double now) {
    ++failures_;
    steady_ = now;
    blocked_until_ = now + std::min(kBackoffMaxMs, kBackoffMs * (1 << std::min(fails_, 5)));
    ++fails_;
  }

  NarrowCfg cfg_;
  std::optional<uint8_t> force_;
  uint8_t at_ = 0, order_ = 0, from_ = 0;
  bool asked_ = false, tried_ = false, searching_ = false;
  bool roaming_ = false;
  double had_ = -1e18;  // the last session with a camera that can
  double ema_ = NAN, ema_ms_ = -1e18, since_ = -1e18, steady_ = -1e18, blocked_until_ = -1e18;
  int fails_ = 0;
  long switches_ = 0, failures_ = 0, lost_ = 0, found_ = 0;
};

}  // namespace maburgs
