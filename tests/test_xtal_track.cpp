// The crystal follower (gs/src/xtal_track.h) against a pair of radios whose
// offset drifts, as heat makes it.
#include "mtest.h"
#include "xtal_track.h"

#include <cmath>
#include <random>

using maburgs::XtalTrack;

namespace {
struct Pair {
  XtalTrack t;
  int cap = 51, writes = 0;
  double way = -2.2;       // raw units per step
  double off = 0;          // offset at trim 51
  int per_period = 200;   // packets
  double noise = 15;
  uint64_t now = 1;
  std::mt19937 rng{7};
  Pair() { t.start(51); t.step(now); }
  double offset() const { return off + way * (cap - 51); }
  void period() {
    std::normal_distribution<double> d(offset(), noise);
    for (int i = 0; i < per_period; ++i)
      t.heard(std::max(-128, std::min(127, int(std::lround(d(rng))))));
    now += XtalTrack::kPeriodUs;
    const int c = t.step(now);
    if (c >= 0) { cap = c; ++writes; t.done(c); }
  }
  void run(int n) { while (n--) period(); }
};
}  // namespace

TEST(aligned_radios_are_left_alone) {
  Pair p; p.off = 1;
  p.run(500);
  CHECK(p.writes <= 10);  // 250 s with few packets: chance, a step at most
  CHECK(std::fabs(p.offset()) <= 4);
}

TEST(both_ways_it_ends_near_zero_and_stops) {
  for (double off : {20.0, -20.0}) {
    Pair p; p.off = off;
    p.run(20);
    CHECK(std::fabs(p.offset()) <= 4);
    const int w = p.writes;
    p.run(300);
    CHECK(p.writes <= w + 60);  // the noise of the reading: a step now and then, never away
    CHECK(std::fabs(p.offset()) <= 5);
  }
}

TEST(it_follows_a_fast_drift) {  // the bench of 2026-12-27: 13 units in 12 s, and on
  Pair p;
  double worst = 0;
  for (int i = 0; i < 100; ++i) {
    p.off = 13.0 / 12 * 0.5 * i;
    p.period();
    worst = std::max(worst, std::fabs(p.offset()));
  }
  CHECK(worst < 8);
  CHECK(p.cap > 51 + 16);
}

TEST(far_off_it_is_there_within_six_seconds_and_never_beyond_the_range) {
  Pair p; p.off = 60;  // four units a step are assumed, 2.2 are true here
  p.run(12);
  CHECK(std::fabs(p.offset()) <= 4);
  Pair q; q.off = 127;
  q.run(100);
  CHECK(q.cap == 51 + XtalTrack::kRange);
}

TEST(a_radio_that_turns_the_other_way_is_put_back_and_tried_again_later) {
  Pair p; p.off = 12; p.way = 2.2;
  p.run(6);
  CHECK(p.cap == 51);
  CHECK(p.t.state().gave_up);
  const int w = p.writes;
  p.run(50);  // 25 s
  CHECK(p.writes == w);
  p.way = -2.2;
  p.run(20);
  CHECK(std::fabs(p.offset()) <= 4);
  CHECK(!p.t.state().gave_up);
}

TEST(too_few_packets_change_nothing_and_silence_puts_it_back) {
  Pair p; p.off = 14;
  p.run(20);
  const int c = p.cap;
  CHECK(c != 51);
  p.per_period = XtalTrack::kMinPackets - 1;
  p.run(50);  // 25 s
  CHECK(p.cap == c);
  p.run(12);
  CHECK(p.cap == 51);
}

TEST(a_write_that_failed_is_tried_again) {
  XtalTrack t; t.start(51); t.step(1);
  uint64_t now = 1;
  for (int k = 0; k < 2; ++k) {
    for (int i = 0; i < 100; ++i) t.heard(20);
    CHECK(t.step(now += XtalTrack::kPeriodUs) == 56);  // no done()
  }
}

TEST(off_it_never_asks) {
  XtalTrack t; t.start(-1);
  for (int i = 1; i < 50; ++i) {
    for (int k = 0; k < 100; ++k) t.heard(90);
    CHECK(t.step(uint64_t(i) * XtalTrack::kPeriodUs) == -1);
  }
}

MTEST_MAIN
