// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#pragma once
// Window order on macOS, where Qt has no call for it: one window just above another, as the
// multiviewer over OBS's main window. Elsewhere these do nothing: on Windows the system keeps an
// owned window above its owner by itself (QWindow::setTransientParent).
class QWindow;

namespace matrix::windoworder {
// Puts window just above below, without activating it; nothing if either is not shown.
void placeAbove(QWindow *window, QWindow *below);
// Front to back position among the application's windows, 0 in front; -1 when unknown (not
// shown, or not macOS). For the laboratory.
int frontToBack(QWindow *window);
} // namespace matrix::windoworder
