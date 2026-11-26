// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
// From the MultiMonitor plugin.
// The time of day panel: this computer's local time, large, with the date below. Drawn with
// QPainter into a PanelTexture on every change of second, on the Qt thread, and only once a
// multiview shows it.
#pragma once
#include "monitor/stats-monitor.hpp"

#include <QDateTime>
#include <QImage>
#include <QObject>
#include <QTimer>

#include <memory>

namespace matrix {

class ClockMonitor : public QObject {
  Q_OBJECT

public:
  ClockMonitor();
  ~ClockMonitor() override;
  // The panel, created and kept up to date from the first time it is asked for.
  std::shared_ptr<PanelTexture> panel();
  void shutdown(); // Before libobs goes: the texture.

private:
  void tick();
  QImage draw(const QDateTime &now) const;

  QTimer timer_;
  std::shared_ptr<PanelTexture> panel_;
  bool shutDown_ = false;
};

} // namespace matrix
