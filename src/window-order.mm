// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
// Built without ARC: what AppKit hands back is retained here and released in ~KeepAbove.
#include "window-order.hpp"
#include <QPointer>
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

struct KeepAbove::Native {
  id monitor = nil;
  NSMutableArray *observers = [[NSMutableArray alloc] init];
};
KeepAbove::KeepAbove(QWindow *window, QWindow *below) : native_(std::make_unique<Native>())
{
  // By value: a block run after either window is gone finds null pointers, not freed memory.
  const QPointer<QWindow> top(window), under(below);
  // After AppKit has handled the event or the change: macOS orders the clicked window in front
  // while the click is handled, so ordering before it would be undone.
  void (^reorder)(void) = ^{
    dispatch_async(dispatch_get_main_queue(), ^{ placeAbove(top, under); });
  };
  native_->monitor = [[NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskLeftMouseDown | NSEventMaskRightMouseDown |
                                                                      NSEventMaskOtherMouseDown
                                                             handler:^NSEvent *(NSEvent *event) {
                                                               if (under && event.window && event.window == nativeWindow(under))
                                                                 reorder();
                                                               return event;
                                                             }] retain];
  NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
  for (NSNotificationName name : {NSWindowDidBecomeKeyNotification, NSWindowDidBecomeMainNotification})
    [native_->observers addObject:[center addObserverForName:name object:nil queue:nil usingBlock:^(NSNotification *note) {
      if (under && note.object == nativeWindow(under))
        reorder();
    }]];
  [native_->observers addObject:[center addObserverForName:NSApplicationDidBecomeActiveNotification object:nil queue:nil
                                                usingBlock:^(NSNotification *) { reorder(); }]];
}
KeepAbove::~KeepAbove()
{
  if (native_->monitor) {
    [NSEvent removeMonitor:native_->monitor];
    [native_->monitor release];
  }
  for (id observer in native_->observers)
    [NSNotificationCenter.defaultCenter removeObserver:observer];
  [native_->observers release];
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
void clickInFront(QWindow *window)
{
  NSWindow *native = nativeWindow(window);
  if (!native)
    return;
  [native orderFront:nil]; // What the window server does with a real click.
  const NSPoint inside = NSMakePoint(native.contentView.bounds.size.width - 5, 5);
  for (NSEventType type : {NSEventTypeLeftMouseDown, NSEventTypeLeftMouseUp})
    [NSApp postEvent:[NSEvent mouseEventWithType:type location:inside modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime
                                    windowNumber:native.windowNumber context:nil eventNumber:0 clickCount:1 pressure:1]
             atStart:NO];
}
void activateApplication()
{
  [NSApp activateIgnoringOtherApps:YES];
}
} // namespace matrix::windoworder
