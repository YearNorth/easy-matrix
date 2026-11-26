// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
// From the MultiMonitor plugin.
#include "monitor/load-model.hpp"

#include <algorithm>

namespace matrix {

Level worse(Level a, Level b)
{
  return int(a) > int(b) ? a : b;
}

namespace {
Level above(double value, double warning, double alarm)
{
  if (value < 0)
    return Level::Unknown;
  return value >= alarm ? Level::Alarm : value >= warning ? Level::Warning : Level::Ok;
}

// A counter now and at the start of the window. A counter that went down was reset (an output
// restarted): what it counts now is all recent.
CounterReport counter(uint64_t count, uint64_t total, uint64_t oldCount, uint64_t oldTotal, double alarmPercent)
{
  CounterReport r;
  r.count = count;
  r.total = total;
  const bool reset = count < oldCount || total < oldTotal;
  const uint64_t newCount = reset ? count : count - oldCount;
  const uint64_t newTotal = reset ? total : total - oldTotal;
  if (newTotal == 0 && newCount == 0) {
    r.level = total ? Level::Ok : Level::Unknown;
    return r;
  }
  r.recentPercent = newTotal ? 100.0 * double(newCount) / double(newTotal) : 100.0;
  r.level = newCount == 0 ? Level::Ok : r.recentPercent >= alarmPercent ? Level::Alarm : Level::Warning;
  return r;
}
} // namespace

LoadReport LoadModel::add(const LoadSample &sample)
{
  window_.push_back(sample);
  while (window_.size() > 1 && sample.timeNs - window_.front().timeNs > thresholds_.windowNs)
    window_.pop_front();
  const LoadSample &old = window_.front();
  const auto &t = thresholds_;

  LoadReport r;
  r.fps = sample.fps;
  r.targetFps = sample.targetFps;
  if (sample.targetFps > 0 && sample.fps > 0) {
    const double share = sample.fps / sample.targetFps;
    r.fpsLevel = share >= t.fpsWarning ? Level::Ok : share >= t.fpsAlarm ? Level::Warning : Level::Alarm;
  }
  r.renderMs = double(sample.frameTimeNs) / 1e6;
  r.intervalMs = double(sample.intervalNs) / 1e6;
  if (sample.intervalNs)
    r.renderLevel = above(double(sample.frameTimeNs) / double(sample.intervalNs), t.renderWarning,
              t.renderAlarm);
  r.lagged = counter(sample.lagged, sample.rendered, old.lagged, old.rendered, t.counterAlarmPercent);
  r.skipped = counter(sample.skipped, sample.encoded, old.skipped, old.encoded, t.counterAlarmPercent);
  r.cpu = sample.cpu;
  r.cpuLevel = above(sample.cpu, t.cpuWarning, t.cpuAlarm);
  r.gpu = sample.gpu;
  r.gpuLevel = above(sample.gpu, t.gpuWarning, t.gpuAlarm);
  r.memory = sample.memory;
  for (const auto &output : sample.outputs) {
    uint64_t oldDropped = 0;
    uint64_t oldTotal = 0;
    // Not there at the start of the window: everything it counts is recent.
    for (const auto &before : old.outputs)
      if (before.id == output.id) {
        oldDropped = before.dropped;
        oldTotal = before.total;
      }
    r.outputs.push_back(
      {output.id, counter(output.dropped, output.total, oldDropped, oldTotal, t.counterAlarmPercent)});
  }
  r.overall = Level::Unknown;
  for (Level l : {r.fpsLevel, r.renderLevel, r.lagged.level, r.skipped.level, r.cpuLevel, r.gpuLevel})
    r.overall = worse(r.overall, l);
  for (const auto &o : r.outputs)
    r.overall = worse(r.overall, o.dropped.level);
  return r;
}

} // namespace matrix
