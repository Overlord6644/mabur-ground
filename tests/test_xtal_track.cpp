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
  double way = -1.4;       // raw units per step
  double off = 0;          // offset at trim 51
  int per_period = 2000;   // packets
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
  Pair p; p.off = 3;
  p.run(500);
  CHECK(p.writes == 0);
}

TEST(both_ways_it_ends_near_zero_and_stops) {
  for (double off : {20.0, -20.0}) {
    Pair p; p.off = off;
    p.run(20);
    CHECK(std::fabs(p.offset()) <= 3);
    const int w = p.writes;
    p.run(300);
    CHECK(p.writes == w);
  }
}

TEST(it_follows_a_drift) {
  Pair p;
  double worst = 0;
  for (int i = 0; i < 300; ++i) {  // 20 units in ten minutes, a cold start
    p.off = 20.0 * i / 300;
    p.period();
    worst = std::max(worst, std::fabs(p.offset()));
  }
  CHECK(worst < 7);
  CHECK(p.writes < 25);
}

TEST(one_step_at_a_time_and_never_beyond_the_range) {
  Pair p; p.off = 100;
  int was = p.cap;
  for (int i = 0; i < 100; ++i) {
    p.period();
    CHECK(std::abs(p.cap - was) <= 1);
    was = p.cap;
  }
  CHECK(p.cap == 51 + XtalTrack::kRange);
}

TEST(a_radio_that_turns_the_other_way_is_put_back_and_left) {
  Pair p; p.off = 12; p.way = 1.4;
  p.run(50);
  CHECK(p.cap == 51);
  CHECK(p.t.state().gave_up);
  const int w = p.writes;
  p.run(100);
  CHECK(p.writes == w);
}

TEST(too_few_packets_change_nothing_and_silence_puts_it_back) {
  Pair p; p.off = 14;
  p.run(20);
  const int c = p.cap;
  CHECK(c != 51);
  p.per_period = XtalTrack::kMinPackets - 1;
  p.run(10);  // 20 s
  CHECK(p.cap == c);
  p.run(10);
  CHECK(p.cap == 51);
}

TEST(a_write_that_failed_is_tried_again) {
  XtalTrack t; t.start(51); t.step(1);
  uint64_t now = 1;
  for (int k = 0; k < 2; ++k) {
    for (int i = 0; i < 100; ++i) t.heard(20);
    CHECK(t.step(now += XtalTrack::kPeriodUs) == 52);  // no done()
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
