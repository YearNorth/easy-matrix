// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#pragma once
// SuiteLink through OBS's global proc and signal handlers, as QuickOverlay's and TimeManager's
// docs/INTEGRATION.md describe them: quick_overlay_* and time_manager_*, interface version 1.
#include "suite-link.hpp"

struct calldata; // libobs's, as calldata_t.

namespace matrix {
class ObsSuiteLink final : public SuiteLink {
  Q_OBJECT
public:
  explicit ObsSuiteLink(QObject *parent = nullptr);
  ~ObsSuiteLink() override;
  SuiteState state(SuiteContent kind) override;
  bool prepare(SuiteContent kind, const QString &id) override;
  bool take(SuiteContent kind, const QString &id) override;

private:
  bool present(SuiteContent kind); // Also listens to its signal, once it exists.
  static void signalled(void *data, ::calldata *call);
  bool listening_[2] = {false, false};
};
} // namespace matrix
