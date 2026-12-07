// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#pragma once
// The other plugins of the suite, as EasyMatrix's presets use them (plan, 5.6): QuickOverlay's
// titles, TimeManager's timers and CuePlayer's cues, by stable id. A preset's recall prepares the ticked ones, the
// TAKE puts them on air with the outputs. No OBS here: ObsSuiteLink calls the plugins through OBS.
#include "matrix-config.hpp"
#include <QObject>

namespace matrix {
class SuiteLink : public QObject {
  Q_OBJECT
public:
  using QObject::QObject;
  ~SuiteLink() override = default;
  // Not present: the plugin is not loaded, or speaks an interface too old.
  virtual SuiteState state(SuiteContent kind) = 0;
  virtual bool prepare(SuiteContent kind, const QString &id) = 0; // Ready for TAKE; on air unchanged.
  virtual bool take(SuiteContent kind, const QString &id) = 0;    // On air, with the plugin's transition.
Q_SIGNALS:
  void changed(); // A plugin's state changed: its items, what is ready or on air.
};
} // namespace matrix
