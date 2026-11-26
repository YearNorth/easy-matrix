// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Giordano Fiacchini
// How the app's windows draw (render-surface.hpp): a widget filling the window, redrawn at
// every refresh of its screen, that paints the channel's input with QPainter as the output's
// mapping says. The window logic is projector.cpp, shared with the OBS plugin.
#include "canvas-engine.hpp"
#include "render-surface.hpp"
#include <core/Clock.h>
#include <QPainter>
#include <QScreen>
#include <QTimer>
#include <QWindow>
#include <QtDebug>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <thread>

namespace matrix {
void logSurface(bool warning, const QString &text)
{
  if (warning)
    qWarning().noquote() << "[EasyMatrix]" << text;
  else
    qInfo().noquote() << "[EasyMatrix]" << text;
}

// Plain raster painting, no OpenGL: a QOpenGLWidget here made Qt 6.11 crash in its repaint when
// output windows started and stopped (markNeedsFlush on a widget already gone).
//
// Each window composes on a thread of its own, once per refresh of its screen, into an image of
// the window's pixels; the UI thread only copies the finished image. Several screens then no
// longer share the UI thread's 16 ms. A refresh with nothing new (the same input frame, mapping
// and size) composes nothing and does not repaint: a still picture costs nothing. Nor does a
// window that is not on screen: the thread waits until its last picture has been copied.
class SurfaceView final : public QWidget {
public:
  SurfaceView(RenderSurface *surface, std::shared_ptr<RenderBus> bus, SurfaceStats *stats)
    : QWidget(surface), bus_(std::move(bus)), stats_(stats)
  {
    setAttribute(Qt::WA_TransparentForMouseEvents); // Keys and clicks belong to the window.
    setAttribute(Qt::WA_OpaquePaintEvent);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::NoFocus);
  }
  ~SurfaceView() override { stopThread(); }
  bool ready() const { return ready_; }
  void setDrawing(bool drawing)
  {
    drawing_ = drawing;
    if (!drawing) {
      stopThread();
      std::lock_guard<std::mutex> lock(frontMutex_);
      front_ = QImage();
    }
    update();
  }
  std::function<void(bool ok)> onReady;

protected:
  void showEvent(QShowEvent *event) override
  {
    QWidget::showEvent(event);
    updateTarget();
    pending_ = false; // Shown again: Qt repaints it, nothing is waiting any more.
    if (drawing_ && !worker_.joinable()) {
      stop_ = false;
      worker_ = std::thread([this] { run(); });
    }
  }
  void resizeEvent(QResizeEvent *event) override
  {
    QWidget::resizeEvent(event);
    updateTarget();
  }
  void paintEvent(QPaintEvent *) override
  {
    updateTarget(); // Catches a change of screen or scale.
    const int64_t start = mpl::Clock::nowUs();
    QImage picture;
    {
      std::lock_guard<std::mutex> lock(frontMutex_);
      picture = front_;
    }
    pending_ = false; // The thread may compose the next one.
    const qreal ratio = devicePixelRatioF();
    QPainter p(this);
    p.scale(1.0 / ratio, 1.0 / ratio);
    const QSize pixels = (size() * ratio).boundedTo(QSize(maxSurfacePixels, maxSurfacePixels));
    if (picture.isNull() || !drawing_)
      p.fillRect(QRect(QPoint(0, 0), pixels), Qt::black);
    else if (picture.size() == pixels)
      p.drawImage(QPoint(0, 0), picture); // A copy: composed at the window's own size.
    else
      p.drawImage(QRect(QPoint(0, 0), pixels), picture); // Only for the moment of a resize.
    p.end();
    if (!ready_) {
      ready_ = true;
      if (onReady)
        QTimer::singleShot(0, this, [this] { onReady(true); });
    }
    if (stats_) {
      stats_->paints++;
      stats_->blitUs += mpl::Clock::nowUs() - start;
    }
  }

private:
  void updateTarget()
  {
    const QSize pixels = (size() * devicePixelRatioF()).boundedTo(QSize(maxSurfacePixels, maxSurfacePixels));
    // Some displays and virtual screens report no refresh rate (0): take 60 Hz then.
    double refresh = screen() ? screen()->refreshRate() : 0.0;
    if (!(refresh >= 10.0 && refresh <= 480.0))
      refresh = 60.0;
    std::lock_guard<std::mutex> lock(targetMutex_);
    target_ = pixels;
    periodUs_ = int64_t(1000000.0 / refresh);
    if (stats_)
      stats_->refreshHz = int(refresh + 0.5);
  }
  void stopThread()
  {
    stop_ = true;
    if (worker_.joinable())
      worker_.join();
  }
  void run()
  {
    using clock = std::chrono::steady_clock;
    auto next = clock::now();
    // What the picture on screen was made of: recompose only when one of these changes.
    // The state is held, not just its address: a new state may reuse a freed one's address.
    std::shared_ptr<const ChannelState> lastState;
    qint64 lastFrame = -1;
    QSize lastSize;
    QImage back;
    while (!stop_) {
      QSize target;
      int64_t period;
      {
        std::lock_guard<std::mutex> lock(targetMutex_);
        target = target_;
        period = periodUs_;
      }
      next += std::chrono::microseconds(period);
      const auto now = clock::now();
      if (next < now - std::chrono::microseconds(period))
        next = now; // Fell behind: start again from here instead of catching up.
      std::this_thread::sleep_until(next);
      if (stop_ || target.isEmpty())
        continue;
      // The last picture is not on screen yet (window hidden, covered or in another Space, or the
      // UI thread busy): composing another would be lost work. Wait for the copy.
      if (pending_) {
        if (stats_)
          stats_->skipped++;
        continue;
      }
      const int64_t start = mpl::Clock::nowUs();
      const auto state = bus_ ? bus_->load() : nullptr;
      QImage frame;
      const bool have = state && state->input && state->input->frame(start, frame) && !frame.isNull();
      const qint64 key = have ? frame.cacheKey() : 0;
      if (state == lastState && key == lastFrame && target == lastSize) {
        if (stats_)
          stats_->skipped++;
        continue;
      }
      lastState = state;
      lastFrame = key;
      lastSize = target;
      if (back.size() != target)
        back = QImage(target, QImage::Format_ARGB32_Premultiplied);
      back.fill(Qt::black);
      if (have) {
        QPainter p(&back);
        paintImage(p, frame, state->mapping, target);
      }
      {
        std::lock_guard<std::mutex> lock(frontMutex_);
        std::swap(front_, back); // The UI thread may still hold the old one: it detaches if so.
      }
      pending_ = true;
      QMetaObject::invokeMethod(this, [this] { update(); }, Qt::QueuedConnection);
      if (stats_) {
        const int64_t end = mpl::Clock::nowUs();
        stats_->frames++;
        stats_->paintUs += end - start;
        if (!stats_->firstUs)
          stats_->firstUs = end;
        stats_->lastUs = end;
      }
    }
  }

  std::shared_ptr<RenderBus> bus_;
  SurfaceStats *stats_;
  std::thread worker_;
  std::atomic<bool> stop_{false};
  std::atomic<bool> drawing_{true};
  std::atomic<bool> pending_{false}; // A composed picture waits for the UI thread.
  bool ready_ = false;
  std::mutex targetMutex_;
  QSize target_;
  int64_t periodUs_ = 16667;
  std::mutex frontMutex_;
  QImage front_;
};

namespace {
SurfaceStats *statsOf(const std::shared_ptr<RenderBus> &bus)
{
  // The engine keeps statistics per channel.
  auto *engine = CanvasVideoEngine::current();
  return engine && bus ? &engine->statsFor(bus.get()) : nullptr;
}
} // namespace

RenderSurface::RenderSurface(std::shared_ptr<RenderBus> bus, QWidget *parent, Qt::WindowFlags flags)
  : QWidget(parent, flags), bus_(std::move(bus))
{
  setAttribute(Qt::WA_OpaquePaintEvent);
  setAutoFillBackground(false);
  setMinimumSize(64, 36);
}
RenderSurface::~RenderSurface() { destroyDisplay(); }
bool RenderSurface::hasDisplay() const { return view_ && view_->ready(); }
void RenderSurface::attachWindow()
{
  auto *handle = windowHandle();
  if (!handle || handle == attached_)
    return;
  attached_ = handle;
  handle->installEventFilter(this);
}
void RenderSurface::shutdownDisplay()
{
  stopped_ = true;
  destroyDisplay();
}
void RenderSurface::suspendDisplay()
{
  stopped_ = true;
  if (view_)
    view_->setDrawing(false);
}
void RenderSurface::destroyDisplay()
{
  if (!view_)
    return;
  delete view_;
  view_ = nullptr;
}
void RenderSurface::ensureDisplay()
{
  if (view_ || failed_ || stopped_ || !isVisible())
    return;
  attachWindow();
  view_ = new SurfaceView(this, bus_, statsOf(bus_));
  view_->onReady = [this](bool ok) {
    if (ok) {
      Q_EMIT displayReady();
      return;
    }
    failed_ = true;
    Q_EMIT displayFailed();
  };
  view_->setGeometry(rect());
  view_->show();
}
void RenderSurface::resizeDisplay()
{
  if (view_)
    view_->setGeometry(rect());
}
QPaintEngine *RenderSurface::paintEngine() const { return QWidget::paintEngine(); }
void RenderSurface::paintEvent(QPaintEvent *)
{
  QPainter(this).fillRect(rect(), Qt::black);
  ensureDisplay();
}
void RenderSurface::resizeEvent(QResizeEvent *event)
{
  QWidget::resizeEvent(event);
  resizeDisplay();
}
void RenderSurface::showEvent(QShowEvent *event)
{
  QWidget::showEvent(event);
  attachWindow();
  QTimer::singleShot(0, this, [this] { ensureDisplay(); });
}
void RenderSurface::hideEvent(QHideEvent *event) { QWidget::hideEvent(event); }
bool RenderSurface::event(QEvent *event)
{
  if (event->type() == QEvent::WinIdChange)
    attachWindow();
  return QWidget::event(event);
}
bool RenderSurface::eventFilter(QObject *watched, QEvent *event)
{
  if (watched == windowHandle() && event->type() == QEvent::Expose)
    QTimer::singleShot(0, this, [this] { ensureDisplay(); });
  return QWidget::eventFilter(watched, event);
}
void RenderSurface::draw(void *, uint32_t, uint32_t) {}
void RenderSurface::render(uint32_t, uint32_t) {}

// Not offered by this engine yet (features().multiview is false): defined so that the shared
// window classes link.
Multiview::Multiview(QScreen *screen, bool onTop) : Projector(std::make_shared<RenderBus>(), screen, QStringLiteral("Multiview"), onTop) {}
Multiview::~Multiview() { shutdownDisplay(); }
MultiviewPreview::MultiviewPreview(QWidget *parent) : RenderSurface(std::make_shared<RenderBus>(), parent) {}
MultiviewPreview::~MultiviewPreview() { shutdownDisplay(); }
void MultiviewPreview::render(uint32_t, uint32_t) {}
void Multiview::render(uint32_t, uint32_t) {}
} // namespace matrix
