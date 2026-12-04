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

// Whether window covers its whole screen: a fullscreen projector, which must not move with OBS's.
static bool coversScreen(NSWindow *window)
{
  return window.screen && NSEqualRects(window.frame, window.screen.frame);
}

// macOS keeps a child window above its parent as it orders the parent, in the same step: no frame
// with OBS's window over the multiview, whatever brings OBS's in front (a click, a dialog closed,
// the application made active). A child also moves and minimizes with its parent, so the
// multiview is a child only where that is wanted: a window on OBS's screen, not covering it.
static void tie(NSWindow *child, NSWindow *parent)
{
  if (!child || !parent)
    return;
  const bool wanted = child.visible && parent.visible && !parent.miniaturized && child.screen &&
                      child.screen == parent.screen && !coversScreen(child);
  if (wanted && child.parentWindow != parent) {
    if (child.parentWindow)
      [child.parentWindow removeChildWindow:child];
    [parent addChildWindow:child ordered:NSWindowAbove];
  } else if (!wanted && child.parentWindow == parent) {
    [parent removeChildWindow:child];
  }
}

struct KeepAbove::Native {
  id monitor = nil;
  NSMutableArray *observers = [[NSMutableArray alloc] init];
  QPointer<QWindow> top, under;
};
KeepAbove::KeepAbove(QWindow *window, QWindow *below) : native_(std::make_unique<Native>())
{
  // By value: a block run after either window is gone finds null pointers, not freed memory.
  const QPointer<QWindow> top(window), under(below);
  native_->top = window;
  native_->under = below;
  // After AppKit has handled the event or the change: macOS orders the clicked window in front
  // while the click is handled, so ordering before it would be undone. Untied (another screen,
  // fullscreen), the multiview is put back over OBS's window this way, a frame later.
  void (^reorder)(void) = ^{
    dispatch_async(dispatch_get_main_queue(), ^{
      tie(nativeWindow(top), nativeWindow(under));
      placeAbove(top, under);
    });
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
  // Tied or not: decided again when either window changes screen, size or visibility.
  for (NSNotificationName name : {NSWindowDidChangeScreenNotification, NSWindowDidResizeNotification,
                                  NSWindowDidMiniaturizeNotification, NSWindowDidDeminiaturizeNotification,
                                  NSWindowDidChangeOcclusionStateNotification, NSWindowDidEndLiveResizeNotification})
    [native_->observers addObject:[center addObserverForName:name object:nil queue:nil usingBlock:^(NSNotification *note) {
      NSWindow *child = nativeWindow(top), *parent = nativeWindow(under);
      if (child && parent && (note.object == child || note.object == parent))
        tie(child, parent);
    }]];
}
void KeepAbove::update()
{
  tie(nativeWindow(native_->top), nativeWindow(native_->under));
}
KeepAbove::~KeepAbove()
{
  // Never left tied to OBS's window.
  NSWindow *child = nativeWindow(native_->top), *parent = nativeWindow(native_->under);
  if (child && parent && child.parentWindow == parent)
    [parent removeChildWindow:child];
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
void clickInFront(QWindow *window, bool middle)
{
  NSWindow *native = nativeWindow(window);
  if (!native)
    return;
  [native orderFront:nil]; // What the window server does with a real click.
  const NSRect content = native.contentLayoutRect;
  const NSPoint inside = middle ? NSMakePoint(NSMidX(content), NSMidY(content)) : NSMakePoint(native.contentView.bounds.size.width - 5, 5);
  for (NSEventType type : {NSEventTypeLeftMouseDown, NSEventTypeLeftMouseUp})
    [NSApp postEvent:[NSEvent mouseEventWithType:type location:inside modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime
                                    windowNumber:native.windowNumber context:nil eventNumber:0 clickCount:1 pressure:1]
             atStart:NO];
}
bool isChildOf(QWindow *window, QWindow *parent)
{
  NSWindow *child = nativeWindow(window), *under = nativeWindow(parent);
  return child && under && child.parentWindow == under;
}
void activateApplication()
{
  [NSApp activateIgnoringOtherApps:YES];
}
} // namespace matrix::windoworder
