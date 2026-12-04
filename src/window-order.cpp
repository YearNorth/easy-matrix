// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
// Not macOS: the system keeps the order (see window-order.hpp).
#include "window-order.hpp"

namespace matrix::windoworder {
struct KeepAbove::Native {};
void placeAbove(QWindow *, QWindow *) {}
KeepAbove::KeepAbove(QWindow *, QWindow *) {}
KeepAbove::~KeepAbove() = default;
void KeepAbove::update() {}
int frontToBack(QWindow *) { return -1; }
void clickInFront(QWindow *, bool) {}
bool isChildOf(QWindow *, QWindow *) { return false; }
void activateApplication() {}
} // namespace matrix::windoworder
