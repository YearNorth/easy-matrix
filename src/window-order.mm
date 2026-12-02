// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#include "window-order.hpp"
#include <QWindow>
#import <AppKit/AppKit.h>

namespace matrix::windoworder {
namespace {
NSWindow *nativeWindow(QWindow *window)
{
  if (!window || !window->handle())
    return nil;
  NSView *view = reinterpret_cast<NSView *>(window->winId());
  return view.window;
}
} // namespace

void placeAbove(QWindow *window, QWindow *below)
{
  NSWindow *top = nativeWindow(window);
  NSWindow *under = nativeWindow(below);
  if (!top || !under || !top.visible || !under.visible)
    return;
  // Ordering only: neither window becomes key, and nothing above them moves.
  [top orderWindow:NSWindowAbove relativeTo:under.windowNumber];
}
int frontToBack(QWindow *window)
{
  NSWindow *native = nativeWindow(window);
  if (!native || !native.visible)
    return -1;
  // The app's visible windows front to back, panels (Qt's dialogs) included: orderedWindows leaves them out.
  NSArray<NSNumber *> *numbers = [NSWindow windowNumbersWithOptions:NSWindowNumberListAllSpaces];
  const NSUInteger index = [numbers indexOfObject:@(native.windowNumber)];
  return index == NSNotFound ? -1 : int(index);
}
} // namespace matrix::windoworder
