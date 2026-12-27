// Wyvern: 10 and 5 MHz. The ground's half (gs/src/narrow_ctl.h) together with the
// camera's (mabur drone/src/narrow_link.h), over an air that loses packets.
#include <cmath>
#include <cstdio>
#include <deque>
#include <functional>
#include <random>

#include "mtest.h"
#include "narrow_ctl.h"
#include "narrow_link.h"
using maburgs::NarrowCfg;
using maburgs::NarrowCtl;
using mabur::NarrowLink;

namespace {
struct Out {
  int apart = 0;       // ms with the two at different widths
  int longest = 0;     // the longest silence of the video, ms
  int silent = 0;      // ms with a silence over 250
  int bad = 0;         // ms, in steps of 100, with fewer than 7 packets of 10 received: no picture
  int blind = 0;       // video packets sent to a deaf receiver
  int at_end = -1;     // the width both are at, -1: different ones
  long switches = 0, failures = 0, lost = 0, found = 0;
};

// signal(t): dBm. Half the packets pass at -103 on the wide channel, 3 dB lower at 10, 6 at 5.
Out fly(std::function<double(double)> signal, bool on, int ms, unsigned seed, bool five = true, int gone_from = 1 << 30) {
  std::mt19937 g(seed);
  std::uniform_real_distribution<double> U(0, 1);
  NarrowCfg c;
  c.enable = on;
  c.ten_dbm = -96;  // for the radio of this test
  c.five_dbm = -102;
  if (!five) c.five_dbm = -200;
  NarrowCtl gnd(c);
  NarrowLink cam;
  Out o;
  struct Msg { int at; int kind; uint8_t want, width, seeks; };  // kind 0 video, 1 telem, 2 RCF
  std::deque<Msg> down, up;
  uint8_t cam_w = 0, gnd_w = 0, telem = 0;
  int cam_deaf = 0, gnd_deaf = 0, next_rcf = 0, next_telem = 0, last_video = 0;
  bool hold = false;
  double heard = -1e18, health = NAN;
  int got = 0, sent = 0;
  auto passes = [&](double s, uint8_t w) {
    const double gain = w == 10 ? 3 : w == 5 ? 6 : 0;
    return U(g) >= 1 / (1 + std::exp((s + gain + 103) / 0.8));
  };
  for (int t = 0; t < ms; ++t) {
    const double s = signal(t);
    const bool same = cam_w == gnd_w && t >= gnd_deaf && t >= cam_deaf;
    // camera
    while (!up.empty() && up.front().at <= t) {
      const auto m = up.front();
      up.pop_front();
      if (t < cam_deaf || m.width != cam_w || !passes(s, m.width)) continue;
      if (m.kind == 3) { if (t < gone_from) down.push_back({t + 1, 1, cam.at(), cam_w, 0}); continue; }  // DISC
      cam.rcf(m.want, m.width, (m.seeks & 1) != 0, (m.seeks & 2) != 0, t);
    }
    const bool alive = t < gone_from;
    auto word = [&] { if (alive) down.push_back({t + 1, 1, cam.at(), cam_w, 0}); };
    if (t >= cam_deaf) {
      const auto d = cam.next(t);
      if (d == NarrowLink::Do::Go) {
        hold = true;
        word(); word(); word();
        cam_w = cam.at(); cam_deaf = t + 8; cam.tuned(t + 8);
      } else if (d == NarrowLink::Do::Tune) {
        cam_w = cam.at(); cam_deaf = t + 6; cam.tuned(t + 6); hold = false;
      } else if (d == NarrowLink::Do::Resume) {
        hold = false;
        word();
      }
      if (t >= next_telem) { next_telem = t + 1000; word(); }
      if (t % 4 == 0 && !hold && alive) { down.push_back({t + 1, 0, 0, cam_w, 0}); ++sent; if (cam_w != gnd_w) ++o.blind; }
    }
    // ground
    while (!down.empty() && down.front().at <= t) {
      const auto m = down.front();
      down.pop_front();
      if (t < gnd_deaf || m.width != gnd_w || !passes(s, m.width)) continue;
      heard = t;
      health = s;
      if (m.kind == 1) telem = m.want;
      else { o.longest = std::max(o.longest, t - last_video); last_video = t; ++got; }
    }
    if (t >= gnd_deaf) {
      NarrowCtl::In in;
      in.now = t;
      in.may = t - heard < 1300 && t > 500;  // the session outlives a silence of 1 s
      in.lost = !in.may;
      in.rssi_dbm = health;
      in.slow = true;
      in.camera = telem;
      in.heard_ms = heard;
      if (auto to = gnd.step(in)) {
        gnd_deaf = t + (*to ? 12 : 33);
        gnd_w = *to;
        gnd.tuned(gnd_deaf);
        next_rcf = gnd_deaf;
      }
      if (t >= next_rcf && t >= gnd_deaf) {
        next_rcf = t + (!in.may ? 20 : gnd.busy() ? 10 : 50);

        const uint8_t seeks = in.may && gnd.enabled() ? (gnd.five() ? 3 : 1) : 0;
        if (in.may) up.push_back({t + 2, 2, gnd.order(), gnd_w, seeks});
        else up.push_back({t + 2, 3, 0, gnd_w, 0});
      }
    }
    if (!same) ++o.apart;
    if (t % 100 == 99) { if (sent < 8 || got * 10 < sent * 7) o.bad += 100; got = sent = 0; }
    if (t - last_video > 250) ++o.silent;
  }
  o.longest = std::max(o.longest, ms - last_video);
  o.at_end = cam_w == gnd_w ? cam_w : -1;
  o.switches = gnd.switches(); o.failures = gnd.failures(); o.lost = gnd.lost(); o.found = gnd.found();
  return o;
}
double strong(double) { return -80; }
}  // namespace

TEST(strong_signal_never_leaves_the_wide_channel) {
  const Out o = fly(strong, true, 20000, 1);
  CHECK(o.apart == 0 && o.switches == 0 && o.lost == 0 && o.at_end == 0);
}

TEST(off_it_does_nothing_even_when_lost) {
  const Out o = fly([](double t) { return t > 5000 && t < 8000 ? -130 : -80; }, false, 12000, 1);
  CHECK(o.switches == 0 && o.lost == 0 && o.at_end == 0);
}

TEST(a_fading_signal_goes_to_ten_then_five_then_comes_back) {
  const Out a = fly([](double t) { return std::max(-99.0, -80 - t / 500); }, true, 20000, 2);
  CHECK(a.at_end == 10);
  CHECK(a.switches == 1);
  CHECK(a.longest < 120);
  CHECK(a.blind == 0);
  const Out b = fly([](double t) { return std::max(-105.0, -80 - t / 500); }, true, 20000, 2);
  CHECK(b.at_end == 5);
  const Out c = fly([](double t) { return t < 10000 ? -80 - t / 500 : -100 + (t - 10000) / 400; }, true, 25000, 2);
  CHECK(c.at_end == 0);
  CHECK(c.longest < 150);
}

TEST(without_five_it_stays_at_ten) {
  const Out o = fly([](double t) { return std::max(-104.0, -80 - t / 500); }, true, 20000, 2, false);
  CHECK(o.at_end == 10);
}

// An obstacle: the signal is gone within 100 ms, for 4 s.
TEST(behind_an_obstacle_they_find_each_other) {
  for (int level : {-101, -103, -104, -105, -106, -107, -108, -109}) {
    int longest = 0, off_bad = 0, on_bad = 0, apart = 0;
    for (unsigned seed = 1; seed <= 100; ++seed) {
      auto wall = [level](double t) { return t < 5000 || t > 9000 ? -80.0 : std::max(double(level), -80 - (t - 5000) / 4); };
      const Out on = fly(wall, true, 14000, seed), off = fly(wall, false, 14000, seed);
      longest = std::max(longest, on.longest);
      on_bad += on.bad;
      off_bad += off.bad;
      apart += on.at_end != 0;
    }
    std::printf("  obstacle to %d dBm for 4 s: no picture for %d ms, %d without; longest silence %d ms\n", level,
                on_bad / 100, off_bad / 100, longest);
    CHECK(apart == 0);
    if (level <= -104 && level >= -107) CHECK(on_bad * 2 < off_bad);
    CHECK(on_bad < off_bad + 100 * 300);
  }
}

// As in the house on 2026-12-27: something still passes on the wide channel, too
// little for the order and for a picture.
TEST(an_order_that_does_not_get_through_does_not_keep_them_wide) {
  int worst = 0;
  long total = 0;
  for (unsigned seed = 1; seed <= 100; ++seed) {
    const Out o = fly([](double t) { return t < 5000 ? -80.0 : -105.0; }, true, 15000, seed);
    CHECK(o.at_end == 5);
    worst = std::max(worst, o.bad);
    total += o.bad;
  }
  std::printf("  10 s at -105 dBm: no picture for %ld ms, at worst %d\n", total / 100, worst);
  CHECK(worst < 2500);
}

// The drone turned round (2026-12-27): nothing at all for a while, the session gone,
// then a signal that only the narrow channel carries. They had stayed apart 35 s.
TEST(too_far_for_the_wide_channel_a_lost_session_starts_again_on_the_narrow_one) {
  for (int gone : {1500, 3000, 8000, 20000}) {
    int worst = 0;
    long total = 0;
    for (unsigned seed = 1; seed <= 100; ++seed) {
      const Out o = fly([gone](double t) { return t < 5000 ? -80.0 : t < 5000 + gone ? -140.0 : -106.0; }, true,
                        5000 + gone + 12000, seed);
      CHECK(o.at_end == 5);
      worst = std::max(worst, o.longest - gone);
      total += o.longest - gone;
    }
    std::printf("  nothing for %d ms, then -106 dBm: back after %ld ms, at worst %d\n", gone, total / 100, worst);
    CHECK(worst < 4500);
  }
}

TEST(short_and_total_blackouts_end_together) {
  for (int len : {100, 300, 600, 1000, 2000, 5000})
    for (unsigned seed = 1; seed <= 60; ++seed) {
      const Out o = fly([len](double t) { return t > 4000 && t < 4000 + len ? -140.0 : -80.0; }, true, 14000, seed);
      CHECK(o.at_end == 0);
      CHECK(o.longest < len + 900);
    }
}

TEST(a_camera_that_went_silent_leaves_the_ground_on_the_wide_channel) {
  const Out o = fly([](double) { return -98.0; }, true, 140000, 3, true, 6000);
  CHECK(o.at_end == 0);
}

// Any signal at all, for a long time: never stuck apart.
TEST(noise_never_leaves_them_apart) {
  for (unsigned seed = 1; seed <= 40; ++seed) {
    std::mt19937 g(seed);
    std::normal_distribution<double> N(0, 1);
    double x = 0;
    std::vector<double> tr(40000);
    for (auto& v : tr) { x = x * 0.995 + N(g) * 0.6; v = -99 + x; }
    const Out o = fly([&](double t) { return t < 34000 ? tr[static_cast<size_t>(t)] : -80.0; }, true, 40000, seed);
    CHECK(o.at_end == 0);
  }
}

TEST(the_bench_can_force_a_width) {
  NarrowCtl c{NarrowCfg{}};
  NarrowCtl::In in;
  in.may = true;
  in.rssi_dbm = -60;
  in.now = 1000;
  in.heard_ms = 1000;
  CHECK(!c.step(in));
  CHECK(c.order() == 0 && !c.enabled());
  c.force(5);
  CHECK(!c.step(in));
  CHECK(c.order() == 5 && c.busy());
  in.camera = 5;
  in.now = 1010;
  CHECK(c.step(in) == 5);
}
MTEST_MAIN
