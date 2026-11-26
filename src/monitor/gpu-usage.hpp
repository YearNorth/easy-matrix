// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
// From the MultiMonitor plugin.
// GPU utilisation of the whole system, which OBS does not report. macOS: the "Device Utilization %"
// statistic of the IOAccelerator in the I/O Registry (not a documented API: an update can take
// it away, and then the panel says the GPU is unknown). Windows: the "GPU Engine" performance
// counters that Task Manager uses, 3D engines, all processes.
#pragma once
#include <memory>

namespace matrix {

class GpuUsage {
public:
  GpuUsage();
  ~GpuUsage();
  GpuUsage(const GpuUsage &) = delete;
  GpuUsage &operator=(const GpuUsage &) = delete;
  double sample(); // Percent, 0 to 100; < 0 when this system does not tell.

private:
  struct Platform;
  std::unique_ptr<Platform> platform_;
};

} // namespace matrix
