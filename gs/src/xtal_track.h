#pragma once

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
// takes the offset down by about 1.4 of its raw units.
//
// heard() on the receiving thread, step() on the sending one.
class XtalTrack {
 public:
  static constexpr uint64_t kPeriodUs = 2000000;
  static constexpr int kMinPackets = 50;       // fewer say nothing
  static constexpr double kStart = 5, kStop = 2;  // raw units: starts beyond, stops within
  static constexpr int kRange = 16;            // steps from the start value; 20 MHz bears more
  static constexpr double kWorse = 6;          // this much worse than before: it does not obey
  static constexpr uint64_t kLostUs = 30000000;  // unheard this long: back to the start value

  // cap < 0: off.
  void start(int cap) {
    std::lock_guard<std::mutex> l(m_);
    base_ = cap_ = cap;
    sum_ = n_ = 0;
    next_ = heard_ = 0;
    moving_ = false;
    gave_up_ = false;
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
      moving_ = false;
      return base_;
    }
    if (gave_up_) return -1;
    const double mag = std::fabs(offset_);
    if (!moving_) {
      if (mag <= kStart) return -1;
      moving_ = true;
      from_ = mag;
    } else if (mag <= kStop) {
      moving_ = false;
      return -1;
    } else if (mag > from_ + kWorse) {
      gave_up_ = true;
      moving_ = false;
      return cap_ == base_ ? -1 : base_;
    }
    const int want = cap_ + (offset_ > 0 ? 1 : -1);
    if (want < 0 || want > 127 || std::abs(want - base_) > kRange) return -1;
    return want;
  }

  void done(int cap) {
    std::lock_guard<std::mutex> l(m_);
    cap_ = cap;
    sum_ = n_ = 0;  // what came before the change is not its result
  }

  struct State { int cap; double offset; long packets; bool gave_up; };
  State state() const {
    std::lock_guard<std::mutex> l(m_);
    return {cap_, offset_, packets_, gave_up_};
  }

 private:
  mutable std::mutex m_;
  int base_ = -1, cap_ = -1;
  long sum_ = 0, n_ = 0, packets_ = 0;
  uint64_t next_ = 0, heard_ = 0;
  double offset_ = 0, from_ = 0;
  bool moving_ = false, gave_up_ = false;
};

}  // namespace maburgs
