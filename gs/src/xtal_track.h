#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <mutex>

namespace maburgs {

// Wyvern: keeps this card's crystal on the drone's. Heat moves both; at 20 and
// 40 MHz the radios bear it, at 10 and 5 MHz they go deaf.
//
// Not devourer's cfo_track: that one averages every network it hears (the home
// Wi-Fi too), and guesses which way to turn. Here only the drone's own packets
// count, and the way is the measured one (RTL8822E, 2026-12-27): one step up
// takes the offset down by 2.2 to 4 of its raw units.
//
// By as many steps as the offset asks for: on the bench the camera's heat moved it by
// 13 units in 12 s, and at 5 MHz only a few are borne.
//
// heard() on the receiving thread, step() on the sending one.
class XtalTrack {
 public:
  static constexpr uint64_t kPeriodUs = 500000;
  static constexpr int kMinPackets = 20;       // fewer say nothing
  static constexpr double kPerStep = 4.0;      // raw units: 2.2 were measured, up to 4 on a warm radio; no overshoot
  static constexpr double kStart = 2.5;        // smaller offsets are left ...
  static constexpr double kNoise = 20;         // ... and, over the root of the packets, what may be chance
  static constexpr int kMaxStep = 6;           // at once
  static constexpr int kRange = 45;            // steps from the start value
  static constexpr double kWorse = 6;          // this much worse after a change ...
  static constexpr int kMaxWorse = 3;          // ... so often in a row: it does not obey
  static constexpr uint64_t kPauseUs = 30000000;  // then the start value, and no change for so long
  static constexpr uint64_t kLostUs = 30000000;   // unheard this long: back to the start value

  // cap < 0: off.
  void start(int cap) {
    std::lock_guard<std::mutex> l(m_);
    base_ = cap_ = cap;
    sum_ = n_ = 0;
    next_ = heard_ = pause_ = 0;
    changed_ = false;
    worse_ = 0;
  }

  void heard(int raw) {
    std::lock_guard<std::mutex> l(m_);
    sum_ += raw;
    ++n_;
  }

  // The trim to set now, or -1. Tell done() once it is in the chip.
  int step(uint64_t now) {
    std::lock_guard<std::mutex> l(m_);
    if (base_ < 0) return -1;
    if (!next_) { next_ = now + kPeriodUs; heard_ = now; return -1; }
    if (now < next_) return -1;
    next_ = now + kPeriodUs;
    const bool enough = n_ >= kMinPackets;
    if (enough) { offset_ = double(sum_) / double(n_); heard_ = now; }
    packets_ = n_;
    sum_ = n_ = 0;
    if (!enough) {
      if (now - heard_ < kLostUs || cap_ == base_) return -1;
      changed_ = false;
      return base_;
    }
    const double mag = std::fabs(offset_);
    if (changed_) worse_ = mag > from_ + kWorse ? worse_ + 1 : 0;
    changed_ = false;
    if (worse_ >= kMaxWorse) {
      worse_ = 0;
      pause_ = now + kPauseUs;
      return cap_ == base_ ? -1 : base_;
    }
    if (now < pause_ || mag <= kStart + kNoise / std::sqrt(double(packets_))) return -1;
    const int by = std::min(kMaxStep, std::max(1, static_cast<int>(std::lround(mag / kPerStep))));
    const int want = std::clamp(cap_ + (offset_ > 0 ? by : -by), std::max(0, base_ - kRange), std::min(127, base_ + kRange));
    return want == cap_ ? -1 : want;
  }

  void done(int cap) {
    std::lock_guard<std::mutex> l(m_);
    changed_ = cap != base_ || pause_ == 0;
    from_ = std::fabs(offset_);
    cap_ = cap;
    sum_ = n_ = 0;  // what came before the change is not its result
  }

  struct State { int cap; double offset; long packets; bool gave_up; };
  State state() const {
    std::lock_guard<std::mutex> l(m_);
    return {cap_, offset_, packets_, next_ < pause_};
  }

 private:
  mutable std::mutex m_;
  int base_ = -1, cap_ = -1;
  long sum_ = 0, n_ = 0, packets_ = 0;
  uint64_t next_ = 0, heard_ = 0;
  uint64_t pause_ = 0;
  double offset_ = 0, from_ = 0;
  bool changed_ = false;  // the last period began with a new trim
  int worse_ = 0;
};

}  // namespace maburgs
