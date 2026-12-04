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
// macOS: keeps window just above below for as long as it lives. On below's screen, as a window
// (not covering the screen), window is below's child: macOS orders the two together, so nothing
// ever shows below in front of it, but window also moves and minimizes with below. On another
// screen or covering its screen it is free, and put back over below after every click on below,
// when below becomes key or main and when the application becomes active (AppKit's own signals:
// Qt says nothing for a click on below while it is already key); that leaves below in front for
// about one frame. Ordering after the click alone flickered (measured with real clicks).
class KeepAbove {
public:
  KeepAbove(QWindow *window, QWindow *below);
  ~KeepAbove();
  // Tied or free again now, as the windows are: once window is shown.
  void update();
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
// middle: in the middle of the content; otherwise in a corner, by the edge.
void clickInFront(QWindow *window, bool middle = false);
// For the laboratory: whether window is a child of parent (macOS): tied, it moves with it.
bool isChildOf(QWindow *window, QWindow *parent);
// For the laboratory: the application made active, as when the operator works in OBS.
void activateApplication();
} // namespace matrix::windoworder
