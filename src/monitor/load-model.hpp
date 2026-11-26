// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
// From the MultiMonitor plugin.
// The load indicators' rules: from OBS's counters to a level per indicator. No OBS and no Qt:
// tested on its own (tests/load-tests.cpp). Counters (late, skipped, dropped frames) are judged
// on the last few seconds, not since OBS started, so a problem that has passed stops showing red.
#pragma once
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace matrix {

enum class Level { Unknown, Ok, Warning, Alarm };

struct OutputSample {
  std::string id; // What the panel calls it: streaming, recording, replay, virtualcam, or a name.
  uint64_t dropped = 0;
  uint64_t total = 0;
};

struct LoadSample {
  uint64_t timeNs = 0;
  double fps = 0, targetFps = 0;
  uint64_t frameTimeNs = 0, intervalNs = 0; // Average render time, and the frame interval.
  uint64_t lagged = 0, rendered = 0;       // Frames missed because rendering was late.
  uint64_t skipped = 0, encoded = 0;       // Frames skipped because encoding was late.
  double cpu = -1;                         // OBS's process, percent of the whole CPU; < 0: unknown.
  double gpu = -1;                         // Percent; < 0: unknown on this system.
  uint64_t memory = 0;                     // OBS's resident memory, bytes.
  std::vector<OutputSample> outputs;       // Active outputs only.
};

struct CounterReport {
  uint64_t count = 0, total = 0; // Since OBS started.
  double recentPercent = 0;      // Over the window.
  Level level = Level::Unknown;
};

struct OutputReport {
  std::string id;
  CounterReport dropped;
};

struct LoadReport {
  double fps = 0, targetFps = 0;
  Level fpsLevel = Level::Unknown;
  double renderMs = 0, intervalMs = 0;
  Level renderLevel = Level::Unknown;
  CounterReport lagged;  // Rendering.
  CounterReport skipped; // Encoding.
  double cpu = -1;
  Level cpuLevel = Level::Unknown;
  double gpu = -1;
  Level gpuLevel = Level::Unknown;
  uint64_t memory = 0;
  std::vector<OutputReport> outputs;
  Level overall = Level::Unknown; // The worst of them.
};

struct LoadThresholds {
  double fpsWarning = 0.98, fpsAlarm = 0.90;      // Share of the target frame rate.
  double renderWarning = 0.70, renderAlarm = 1.0; // Share of the frame interval.
  double cpuWarning = 70, cpuAlarm = 90;          // Percent.
  double gpuWarning = 80, gpuAlarm = 95;          // Percent.
  double counterAlarmPercent = 2.0;               // Any lost frame warns; this many alarm.
  uint64_t windowNs = 5'000'000'000;              // How far back counters are judged.
};

class LoadModel {
public:
  explicit LoadModel(LoadThresholds thresholds = {}) : thresholds_(thresholds) {}
  LoadReport add(const LoadSample &sample);

private:
  LoadThresholds thresholds_;
  std::deque<LoadSample> window_;
};

// The worse of two levels; Unknown counts as nothing.
Level worse(Level a, Level b);

} // namespace matrix
