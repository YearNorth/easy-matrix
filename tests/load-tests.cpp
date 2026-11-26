// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#include "monitor/load-model.hpp"

#include <cstdio>
#include <cstdlib>

using namespace matrix;

namespace {
int failures = 0;
void check(bool ok, const char *what)
{
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok)
    ++failures;
}
constexpr uint64_t second = 1'000'000'000;
LoadSample healthy(uint64_t t)
{
  LoadSample s;
  s.timeNs = t * second;
  s.fps = 60;
  s.targetFps = 60;
  s.frameTimeNs = 3'000'000;
  s.intervalNs = 16'666'667;
  s.rendered = 60 * t;
  s.encoded = 60 * t;
  s.cpu = 20;
  s.gpu = 30;
  return s;
}
} // namespace

int main()
{
  {
    LoadModel m;
    const auto r = m.add(healthy(10));
    check(r.fpsLevel == Level::Ok && r.renderLevel == Level::Ok && r.cpuLevel == Level::Ok &&
            r.gpuLevel == Level::Ok && r.overall == Level::Ok,
          "a healthy OBS is all green");
  }
  {
    LoadModel m;
    auto s = healthy(10);
    s.fps = 57; // 95%
    check(m.add(s).fpsLevel == Level::Warning, "fps at 95% of the target warns");
    s.fps = 50;
    check(m.add(s).fpsLevel == Level::Alarm, "fps at 83% of the target alarms");
  }
  {
    LoadModel m;
    auto s = healthy(10);
    s.frameTimeNs = 13'000'000; // 78% of the interval
    check(m.add(s).renderLevel == Level::Warning, "render time over 70% of the interval warns");
    s.frameTimeNs = 20'000'000;
    const auto r = m.add(s);
    check(r.renderLevel == Level::Alarm && r.overall == Level::Alarm, "render time over the interval alarms");
  }
  {
    LoadModel m;
    auto s = healthy(10);
    s.gpu = -1;
    s.cpu = 75;
    const auto r = m.add(s);
    check(r.gpuLevel == Level::Unknown && r.cpuLevel == Level::Warning && r.overall == Level::Warning,
          "unknown GPU is not a problem; CPU 75% warns");
  }
  {
    // Late frames: judged on the last 5 seconds only.
    LoadModel m;
    auto a = healthy(10);
    a.lagged = 40;
    m.add(a);
    auto b = healthy(12);
    b.lagged = 41; // 1 of 120 new frames: under 2%
    check(m.add(b).lagged.level == Level::Warning, "one new late frame warns");
    auto c = healthy(13);
    c.lagged = 51; // 11 of 180: over 2%
    check(m.add(c).lagged.level == Level::Alarm, "more than 2% late frames alarms");
    auto e = healthy(16);
    e.lagged = 51;
    m.add(e);
    auto d = healthy(20);
    d.lagged = 51; // Nothing new in the last 5 s.
    const auto r = m.add(d);
    check(r.lagged.level == Level::Ok && r.lagged.count == 51, "an old problem is green again, the total stays");
  }
  {
    LoadModel m;
    auto a = healthy(10);
    a.outputs = {{"streaming", 5, 1000}};
    m.add(a);
    auto b = healthy(11);
    b.outputs = {{"streaming", 5, 1060}, {"recording", 0, 30}};
    auto r = m.add(b);
    check(r.outputs.size() == 2 && r.outputs[0].dropped.level == Level::Ok &&
            r.outputs[1].dropped.level == Level::Ok,
          "outputs without new drops are green, a new output too");
    auto c = healthy(12);
    c.outputs = {{"streaming", 2, 10}, {"recording", 0, 90}}; // Restarted: counters went down.
    r = m.add(c);
    check(r.outputs[0].dropped.level == Level::Alarm && r.outputs[0].dropped.recentPercent == 20.0,
          "a restarted output is judged on what it counts now");
  }
  check(worse(Level::Unknown, Level::Ok) == Level::Ok && worse(Level::Alarm, Level::Warning) == Level::Alarm,
        "worse");
  return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
