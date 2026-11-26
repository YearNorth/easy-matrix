// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Giordano Fiacchini
// The window side of every output, whatever engine draws into it: placement on a screen,
// fullscreen checks, and a close that only retires the window. Shared by the OBS plugin and the
// standalone app; drawing is the engine's (see render-surface.hpp).
#include "render-surface.hpp"
#include <QCloseEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QScreen>
#include <QTimer>
#include <QWindow>
#include <algorithm>
#include <cmath>

namespace matrix {
Projector::Projector(std::shared_ptr<RenderBus> bus, QScreen *screen, const QString &name, bool onTop)
  : RenderSurface(std::move(bus), nullptr,
                  (screen ? Qt::Window | Qt::FramelessWindowHint
                          // Without the fullscreen button: macOS would otherwise open a new window
                          // already fullscreen whenever the app is in a fullscreen Space.
                          : Qt::Window | Qt::CustomizeWindowHint | Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
                              Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint) |
                    (onTop ? Qt::WindowStaysOnTopHint : Qt::WindowFlags()))
{
  setAttribute(Qt::WA_QuitOnClose, false);
  setWindowTitle(QStringLiteral("EasyMatrix — %1").arg(name));
  if (screen) {
    // Before the native window exists, so that it is created on that screen and with its scale.
    // Moved there afterwards, Windows kept it on the primary screen, where it went fullscreen.
    target_ = screen;
    setScreen(screen);
    setGeometry(screen->geometry());
  }
  winId();
  attachWindow();
  windowHandle()->setProperty("isOBSProjectorWindow", true);
  connect(windowHandle(), &QWindow::visibilityChanged, this, &Projector::onScreenChanged);
  if (screen) {
    windowHandle()->setScreen(screen);
    setGeometry(screen->geometry());
    setCursor(Qt::BlankCursor);
  } else {
    resize(640, 360);
  }
}
void Projector::setPixelSize(const QSize &pixels)
{
  const double ratio = devicePixelRatioF();
  resize(qRound(pixels.width() / ratio), qRound(pixels.height() / ratio));
}
void Projector::matchScreen(QScreen *screen)
{
  target_ = screen;
  // Never compare with the screen geometry: fullscreen on a Mac with a notch is rightly shorter.
  place();
}
void Projector::place()
{
  if (!target_)
    return;
  if (windowHandle()->screen() != target_)
    windowHandle()->setScreen(target_);
  if (!isFullScreen())
    setGeometry(target_->geometry());
  showFullScreen();
}
void Projector::showFullScreenOn()
{
  if (!target_) {
    show();
    return;
  }
  corrections_ = 0;
  place();
  // Once shown and again a little later, when Windows has finished placing the window.
  QTimer::singleShot(0, this, &Projector::verifyPlacement);
  QTimer::singleShot(300, this, &Projector::verifyPlacement);
}
bool Projector::onTargetScreen() const
{
  if (!target_)
    return true;
  // The centre, not the whole rectangle: a fullscreen window can be shorter than its screen.
  return windowHandle() && windowHandle()->screen() == target_ && target_->geometry().contains(geometry().center());
}
void Projector::verifyPlacement()
{
  if (retired_ || !target_ || !isVisible())
    return;
  const QRect wanted = target_->geometry();
  if (onTargetScreen()) {
    if (corrections_ >= 0) {
      logSurface(false, QStringLiteral("%1: fullscreen on %2 at %3,%4 %5x%6").arg(windowTitle(), target_->name())
        .arg(wanted.x()).arg(wanted.y()).arg(wanted.width()).arg(wanted.height()));
      corrections_ = -1; // Reported: later checks stay quiet.
    }
    return;
  }
  const QRect actual = geometry();
  const auto *landed = windowHandle() ? windowHandle()->screen() : nullptr;
  if (corrections_ >= 2 || corrections_ < 0) {
    logSurface(true, QStringLiteral("%1: wanted %2 at %3,%4, still on %5 at %6,%7").arg(windowTitle(), target_->name())
      .arg(wanted.x()).arg(wanted.y()).arg(landed ? landed->name() : QStringLiteral("?")).arg(actual.x()).arg(actual.y()));
    return;
  }
  logSurface(false, QStringLiteral("%1: opened on %2 at %3,%4 instead of %5, moving it").arg(windowTitle(),
    landed ? landed->name() : QStringLiteral("?")).arg(actual.x()).arg(actual.y()).arg(target_->name()));
  ++corrections_;
  // Out of fullscreen first: Windows keeps a fullscreen window where it is.
  showNormal();
  windowHandle()->setScreen(target_);
  setGeometry(wanted);
  showFullScreen();
  QTimer::singleShot(300, this, &Projector::verifyPlacement);
}
bool Projector::isOnScreen() const
{
  const auto visibility = windowHandle() ? windowHandle()->visibility() : QWindow::Hidden;
  return isVisible() && !isMinimized() && visibility != QWindow::Minimized && visibility != QWindow::Hidden;
}
void Projector::retire()
{
  if (retired_)
    return;
  retired_ = true;
  // Not destroyed here: an update libobs-opengl has queued would recreate a texture for it and
  // leak it. Nothing is drawn from now on, and the controller destroys it once the queue is empty.
  suspendDisplay();
  hide();
  Q_EMIT closed();
}
void Projector::closeEvent(QCloseEvent *event)
{
  // Accepting a close destroys the native window at once, and libobs-opengl may have queued
  // an update that still reaches its view: that crashes. So the close button only retires the
  // projector, and the controller deletes the window after that queue has drained. A close
  // not coming from the window system is OBS quitting: refusing it would block the quit.
  const bool quitting = !event->spontaneous();
  retire();
  if (quitting)
    event->accept();
  else
    event->ignore();
}
void Projector::keyPressEvent(QKeyEvent *event)
{
  if (event->key() == Qt::Key_Escape) {
    retire();
    return;
  }
  RenderSurface::keyPressEvent(event);
}


void MultiviewPreview::setGrid(const ViewLayout &layout, int selected, float aspect)
{
  layout_ = layout;
  selected_ = selected;
  aspect_ = aspect > 0 ? aspect : 16.0f / 9.0f;
}
QRectF MultiviewPreview::area() const
{
  const float aspect = aspect_;
  float w = float(width()), h = w / aspect;
  if (h > float(height())) {
    h = float(height());
    w = h * aspect;
  }
  return {(width() - w) / 2.0, (height() - h) / 2.0, w, h};
}
QRectF MultiviewPreview::cellRect(const QRect &cell) const
{
  const QRectF a = area();
  const double unitWidth = a.width() / layout_.columns, unitHeight = a.height() / layout_.rows;
  return {a.x() + unitWidth * cell.x(), a.y() + unitHeight * cell.y(), unitWidth * cell.width(), unitHeight * cell.height()};
}
QPoint MultiviewPreview::unitAt(const QPointF &position) const
{
  const QRectF a = area();
  return {int(std::floor((position.x() - a.x()) / (a.width() / layout_.columns))),
          int(std::floor((position.y() - a.y()) / (a.height() / layout_.rows)))};
}
void MultiviewPreview::mousePressEvent(QMouseEvent *event)
{
  setFocus();
  const QPointF at = event->position();
  int hit = -1;
  for (int i = int(layout_.cells.size()) - 1; i >= 0 && hit < 0; --i)
    if (cellRect(layout_.cells[i].area).contains(at))
      hit = i;
  if (hit != selected_) {
    selected_ = hit;
    Q_EMIT selectedChanged(hit);
  }
  if (hit < 0 || event->button() != Qt::LeftButton)
    return;
  const QRectF r = cellRect(layout_.cells[hit].area);
  // The handle is 10 pixels in the bottom right corner; a little more room for the mouse.
  const double grab = 14.0 / devicePixelRatioF() + 4.0;
  drag_ = at.x() > r.right() - grab && at.y() > r.bottom() - grab ? Drag::Resize : Drag::Move;
  dragUnit_ = unitAt(at);
  dragArea_ = layout_.cells[hit].area;
}
void MultiviewPreview::mouseMoveEvent(QMouseEvent *event)
{
  if (drag_ == Drag::None || selected_ < 0)
    return;
  const QPoint delta = unitAt(event->position()) - dragUnit_;
  QRect wanted = dragArea_;
  if (drag_ == Drag::Move)
    wanted.translate(delta);
  else
    wanted.setSize(QSize(std::max(1, dragArea_.width() + delta.x()), std::max(1, dragArea_.height() + delta.y())));
  tryArea(wanted);
}
void MultiviewPreview::mouseReleaseEvent(QMouseEvent *)
{
  drag_ = Drag::None;
}
void MultiviewPreview::keyPressEvent(QKeyEvent *event)
{
  if (selected_ < 0 || selected_ >= layout_.cells.size()) {
    RenderSurface::keyPressEvent(event);
    return;
  }
  QPoint delta;
  switch (event->key()) {
  case Qt::Key_Left: delta = {-1, 0}; break;
  case Qt::Key_Right: delta = {1, 0}; break;
  case Qt::Key_Up: delta = {0, -1}; break;
  case Qt::Key_Down: delta = {0, 1}; break;
  default:
    RenderSurface::keyPressEvent(event);
    return;
  }
  QRect wanted = layout_.cells[selected_].area;
  if (event->modifiers() & Qt::ShiftModifier)
    wanted.setSize(QSize(std::max(1, wanted.width() + delta.x()), std::max(1, wanted.height() + delta.y())));
  else
    wanted.translate(delta);
  tryArea(wanted);
}
void MultiviewPreview::tryArea(const QRect &cell)
{
  if (selected_ < 0 || selected_ >= layout_.cells.size() || cell == layout_.cells[selected_].area || !layout_.isFree(cell, selected_))
    return; // Never over another cell or outside the grid.
  layout_.cells[selected_].area = cell;
  Q_EMIT areaChanged(selected_, cell);
}
} // namespace matrix
