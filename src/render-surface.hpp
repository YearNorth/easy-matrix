// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#pragma once
#include "matrix-config.hpp"
#include <QPointer>
#include <QWidget>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

// Opaque here: windows and the controller never touch an engine. Each engine defines what a
// surface draws (RenderBus, MultiviewLayout) and how (the RenderSurface and Multiview members
// in obs-surface.cpp for OBS, app/canvas-surface.cpp for the app). The window logic of
// Projector is shared, in projector.cpp.
struct obs_display;
namespace matrix {
namespace windoworder {
class KeepAbove;
}
struct RenderBus;
struct MultiviewLayout;
class SurfaceView;
// Window messages for the engine's log.
void logSurface(bool warning, const QString &text);
class RenderSurface : public QWidget {
  Q_OBJECT
public:
  explicit RenderSurface(std::shared_ptr<RenderBus> bus, QWidget *parent = nullptr,
                         Qt::WindowFlags flags = {});
  ~RenderSurface() override;
  void destroyDisplay();
  void shutdownDisplay();
  void suspendDisplay(); // Stops drawing at once; the display itself stays until shutdownDisplay().
  bool hasDisplay() const;
Q_SIGNALS:
  void displayFailed();
  void displayReady();
protected:
  QPaintEngine *paintEngine() const override;
  void paintEvent(QPaintEvent *) override;
  void resizeEvent(QResizeEvent *) override;
  void showEvent(QShowEvent *) override;
  void hideEvent(QHideEvent *) override;
  bool event(QEvent *) override;
  bool eventFilter(QObject *, QEvent *) override;
  void attachWindow();
  // Runs on the graphics thread. Subclasses that override it must destroy the display in
  // their own destructor, before their members go.
  virtual void render(uint32_t width, uint32_t height);
private:
  void ensureDisplay();
  void resizeDisplay();
  static void draw(void *data, uint32_t width, uint32_t height);
  std::shared_ptr<RenderBus> bus_;
  struct obs_display *display_ = nullptr; // OBS engine.
  SurfaceView *view_ = nullptr;           // App engine: the widget that draws.
  QPointer<QWindow> attached_;
  bool failed_ = false;
  bool stopped_ = false;
};

class Projector : public RenderSurface {
  Q_OBJECT
public:
  // With a screen: frameless and fullscreen there. Without: a normal floating window.
  Projector(std::shared_ptr<RenderBus> bus, QScreen *screen, const QString &name);
  void setPixelSize(const QSize &pixels); // Exact client size in device pixels.
  void matchScreen(QScreen *screen);      // Follows a change of resolution or position.
  // Fullscreen on the screen given to the constructor, checked once shown: Windows can leave a
  // new fullscreen window on the screen where its native window was first created.
  void showFullScreenOn();
  bool onTargetScreen() const;            // True without a target screen.
  bool isOnScreen() const;                // False while minimised or hidden.
  // Ends the output without closing the native window. See closeEvent().
  void retire();
Q_SIGNALS:
  void closed();
  void onScreenChanged();
protected:
  void closeEvent(QCloseEvent *) override;
  void keyPressEvent(QKeyEvent *) override;
private:
  void place();
  void verifyPlacement();
  bool retired_ = false;
  QPointer<QScreen> target_;
  int corrections_ = 0;
};

// What the engine gives a multiviewer to draw: the window, and the editor's preview.
class MultiviewTarget {
public:
  virtual ~MultiviewTarget() = default;
  void setTiles(std::shared_ptr<const MultiviewLayout> tiles) { std::atomic_store(&tiles_, std::move(tiles)); }
  std::shared_ptr<const MultiviewLayout> tiles() const { return std::atomic_load(&tiles_); }
private:
  std::shared_ptr<const MultiviewLayout> tiles_;
};
// All the tiles are drawn into one surface: never a native view per tile.
class Multiview final : public Projector, public MultiviewTarget {
  Q_OBJECT
public:
  // above: a window to stay over, OBS's main window; null: an ordinary window. Never above
  // every window: OBS's dialogs, and other applications, go over it as over OBS itself.
  Multiview(QScreen *screen, QWidget *above = nullptr);
  ~Multiview() override;
protected:
  void render(uint32_t width, uint32_t height) override;
  void showEvent(QShowEvent *) override;
private:
  void stayAbove();
  QPointer<QWidget> above_;
  std::unique_ptr<windoworder::KeepAbove> keeper_; // macOS: over OBS's main window.
};
// The multiview editor's preview, from the MultiMonitor plugin: the layout at the multiviewer's
// own aspect, with real pictures, its grid and the selected cell. Cells are selected, moved and
// resized with the mouse, or with the arrows (Shift: resize).
class MultiviewPreview final : public RenderSurface, public MultiviewTarget {
  Q_OBJECT
public:
  explicit MultiviewPreview(QWidget *parent = nullptr);
  ~MultiviewPreview() override;
  // layout: where the cells are, for the mouse. aspect: the multiviewer's width / height.
  void setGrid(const ViewLayout &layout, int selected, float aspect);
  QSize sizeHint() const override { return {560, 315}; }
Q_SIGNALS:
  void selectedChanged(int index);
  void areaChanged(int index, const QRect &area); // Moved or resized, always to a free place.
protected:
  void render(uint32_t width, uint32_t height) override;
  void mousePressEvent(QMouseEvent *) override;
  void mouseMoveEvent(QMouseEvent *) override;
  void mouseReleaseEvent(QMouseEvent *) override;
  void keyPressEvent(QKeyEvent *) override;
private:
  QRectF area() const; // Where the multiviewer is, in widget points.
  QRectF cellRect(const QRect &cell) const;
  QPoint unitAt(const QPointF &position) const;
  void tryArea(const QRect &cell);
  std::atomic<float> aspect_{16.0f / 9.0f};
  ViewLayout layout_;
  int selected_ = -1;
  enum class Drag { None, Move, Resize } drag_ = Drag::None;
  QPoint dragUnit_;
  QRect dragArea_;
};
} // namespace matrix
