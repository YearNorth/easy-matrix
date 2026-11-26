// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
// From the MultiMonitor plugin.
// Samples OBS's load once a second and draws the "system status" panel. The panel is drawn with
// QPainter into an image and uploaded to one OBS texture, updated in place: no text source per
// number. Runs on the Qt thread, and only once a multiview shows the panel.
#pragma once
#include "monitor/gpu-usage.hpp"
#include "monitor/load-model.hpp"

#include <obs.h>

#include <QImage>
#include <QObject>
#include <QTimer>

#include <memory>

struct os_cpu_usage_info;

namespace matrix {

// A panel drawn by the plugin (load indicators, clock), 16:9. Created, updated and destroyed inside the OBS graphics context; drawn by
// the multiview renderer, which runs inside it too.
class PanelTexture {
public:
  static constexpr int width = 960;
  static constexpr int height = 540;
  PanelTexture();
  ~PanelTexture();
  PanelTexture(const PanelTexture &) = delete;
  PanelTexture &operator=(const PanelTexture &) = delete;
  gs_texture_t *texture() const { return texture_; } // Graphics thread.
  void upload(const QImage &image);                  // Qt thread.

private:
  gs_texture_t *texture_ = nullptr;
};

class StatsMonitor : public QObject {
  Q_OBJECT

public:
  StatsMonitor();
  ~StatsMonitor() override;
  // The panel, created and kept up to date from the first time it is asked for.
  std::shared_ptr<PanelTexture> panel();
  const LoadReport &report() const { return report_; }
  void shutdown(); // Before libobs goes: the texture.

Q_SIGNALS:
  void updated();

private:
  void sample();
  QImage draw() const;

  QTimer timer_;
  LoadModel model_;
  LoadReport report_;
  struct os_cpu_usage_info *cpu_ = nullptr;
  GpuUsage gpu_;
  std::shared_ptr<PanelTexture> panel_;
  bool shutDown_ = false;
};

} // namespace matrix
