// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#pragma once
// Window order on macOS, where Qt has no call for it: one window just above another, as the
// multiviewer over OBS's main window. Elsewhere these do nothing: on Windows the system keeps an
// owned window above its owner by itself (QWindow::setTransientParent).
#include <memory>
class QWindow;

namespace matrix::windoworder {
// Puts window just above below, without activating it; nothing if either is not shown.
void placeAbove(QWindow *window, QWindow *below);
// macOS: keeps window just above below for as long as it lives. It reacts in AppKit itself, not
// through Qt's focus signal, which comes later and not at all for a click on below while it is
// already the key window (macOS still brings it in front): after every click on below, when
// below becomes key or main, and when the application becomes active. Measured with real clicks,
// below stays in front for about one frame, as long as macOS takes to tell the application.
class KeepAbove {
public:
  KeepAbove(QWindow *window, QWindow *below);
  ~KeepAbove();
  KeepAbove(const KeepAbove &) = delete;
  KeepAbove &operator=(const KeepAbove &) = delete;

private:
  struct Native;
  std::unique_ptr<Native> native_;
};
// For the laboratory. Front to back position among the application's windows, 0 in front; -1
// when unknown (not shown, or not macOS).
int frontToBack(QWindow *window);
// For the laboratory: window brought in front and clicked, as with a real click. A posted click
// reaches the application, but only the window server brings a window in front for a real one.
void clickInFront(QWindow *window);
// For the laboratory: the application made active, as when the operator works in OBS.
void activateApplication();
} // namespace matrix::windoworder
