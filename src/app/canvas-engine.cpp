// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#include "canvas-engine.hpp"
#include "render-surface.hpp"
#include <core/Clock.h>
#include <core/Player.h>
#include <inputs/Capture.h>
#include <outputs/NdiOutput.h>
#include <outputs/NdiReceiver.h>
#include <outputs/NdiRuntime.h>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonObject>
#include <QPainter>
#include <QTimer>
#include <algorithm>
#include <vector>
#if defined(__APPLE__)
#include <IOKit/pwr_mgt/IOPMLib.h>
#elif defined(_WIN32)
#include <windows.h>
#endif

namespace matrix {
namespace app {
namespace {
// Drops a resource on the UI thread a moment after the rendering threads have let it go, so
// that no rendering thread has to wait for a decoder or a receiver to shut down.
template<typename T> void retireLater(std::shared_ptr<T> resource)
{
  if (!resource || !QCoreApplication::instance())
    return;
  QTimer::singleShot(250, QCoreApplication::instance(), [resource] {});
}

class ColorInput final : public InputSource {
public:
  ColorInput(const InputSpec &spec, const QSize &canvas) : InputSource(spec)
  {
    image_ = QImage(spec.size.isEmpty() ? canvas : spec.size, QImage::Format_ARGB32_Premultiplied);
    image_.fill(QColor::fromRgba(spec.color));
  }
  bool frame(int64_t, QImage &image) override
  {
    image = image_;
    return true;
  }
  void start() override {}
  void stop() override {}
  QString status() const override { return QStringLiteral("%1×%2").arg(image_.width()).arg(image_.height()); }
private:
  QImage image_;
};

class NdiInput final : public InputSource {
public:
  using InputSource::InputSource;
  ~NdiInput() override { NdiInput::stop(); }
  bool frame(int64_t, QImage &image) override
  {
    const auto receiver = std::atomic_load(&receiver_);
    QRect dst;
    return receiver && receiver->videoFrame(image, dst);
  }
  void start() override
  {
    if (std::atomic_load(&receiver_) || spec().source.isEmpty())
      return;
    // At its own size (1:1) and with no delay: there is no audio to line up with.
    auto receiver = std::make_shared<mpl::NdiReceiver>(spec().source, QSize(16, 16), mpl::ScaleMode::Native, QPoint(),
                                                       QMargins(), 0);
    receiver->start();
    std::atomic_store(&receiver_, std::move(receiver));
  }
  void stop() override { retireLater(std::atomic_exchange(&receiver_, std::shared_ptr<mpl::NdiReceiver>())); }
  QString status() const override
  {
    const auto receiver = std::atomic_load(&receiver_);
    if (spec().source.isEmpty())
      return QStringLiteral("nessuna sorgente scelta");
    if (!receiver)
      return QStringLiteral("spento");
    if (!receiver->isConnected())
      return QStringLiteral("in attesa di %1").arg(spec().source);
    const QSize size = receiver->sourceSize();
    return QStringLiteral("in ricezione %1×%2").arg(size.width()).arg(size.height());
  }
private:
  std::shared_ptr<mpl::NdiReceiver> receiver_;
};

class CaptureInput final : public InputSource {
public:
  using InputSource::InputSource;
  ~CaptureInput() override { CaptureInput::stop(); }
  bool frame(int64_t, QImage &image) override
  {
    const auto device = std::atomic_load(&device_);
    quint64 serial = 0;
    return device && device->latest(image, serial);
  }
  void start() override
  {
    if (std::atomic_load(&device_))
      return;
    // By id when this computer knows it, otherwise by name: ids differ between computers.
    QByteArray id;
    for (const auto &d : mpl::CaptureDevice::videoInputs())
      if (d.id == spec().device.toUtf8())
        id = d.id;
    if (id.isEmpty())
      for (const auto &d : mpl::CaptureDevice::videoInputs())
        if (d.name == spec().source)
          id = d.id;
    if (id.isEmpty()) {
      missing_ = true;
      return;
    }
    missing_ = false;
    std::atomic_store(&device_, mpl::acquireCapture(id, QByteArray()));
  }
  void stop() override { std::atomic_store(&device_, std::shared_ptr<mpl::CaptureDevice>()); }
  QString status() const override
  {
    if (missing_)
      return QStringLiteral("dispositivo «%1» non trovato").arg(spec().source);
    const auto device = std::atomic_load(&device_);
    return device ? device->status() : QStringLiteral("spento");
  }
private:
  std::shared_ptr<mpl::CaptureDevice> device_;
  bool missing_ = false;
};

class FileInput final : public InputSource {
public:
  using InputSource::InputSource;
  ~FileInput() override { FileInput::stop(); }
  bool frame(int64_t masterUs, QImage &image) override
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!player_)
      return false;
    // Outputs ask at slightly different times: never step back.
    masterUs = std::max(masterUs, lastUs_);
    lastUs_ = masterUs;
    QRect dst;
    float opacity = 1.0f;
    const bool ok = player_->videoAt(masterUs, image, dst, opacity);
    // Video only: read the audio anyway, so that the decoder's buffer does not grow.
    const int64_t sample = mpl::Clock::usToSamples(masterUs);
    if (audioSample_ < 0 || sample - audioSample_ > mpl::kSampleRate)
      audioSample_ = sample;
    const int frames = int(sample - audioSample_);
    if (frames > 0) {
      scratch_.assign(size_t(frames) * mpl::kChannels, 0.0f);
      player_->mixAudio(audioSample_, frames, scratch_.data());
      audioSample_ = sample;
    }
    return ok && !image.isNull();
  }
  void start() override
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (player_ || spec().source.isEmpty())
      return;
    mpl::CueParams params;
    params.path = spec().source;
    params.name = spec().name;
    params.scale = mpl::ScaleMode::Native; // At its own size: the output's mapping places it.
    params.loopCount = spec().loop ? 0 : 1;
    const QString suffix = QFileInfo(spec().source).suffix().toLower();
    params.isImage = QStringList{"png", "jpg", "jpeg", "bmp", "gif", "tif", "tiff", "webp"}.contains(suffix);
    auto player = std::make_shared<mpl::Player>(params);
    if (!player->prepare(QSize(16, 16), &error_))
      return;
    error_.clear();
    player->startAt(mpl::Clock::nowUs() + 40000);
    player_ = std::move(player);
    lastUs_ = 0;
    audioSample_ = -1;
  }
  void stop() override
  {
    std::shared_ptr<mpl::Player> old;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      old = std::move(player_);
    }
    if (old)
      old->stop();
    retireLater(std::move(old));
  }
  QString status() const override
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!error_.isEmpty())
      return error_;
    if (!player_)
      return QFileInfo::exists(spec().source) ? QStringLiteral("spento") : QStringLiteral("file non trovato");
    const QSize size = player_->info().videoSize;
    return size.isEmpty() ? QStringLiteral("in riproduzione") : QStringLiteral("in riproduzione %1×%2").arg(size.width()).arg(size.height());
  }
private:
  mutable std::mutex mutex_;
  std::shared_ptr<mpl::Player> player_;
  int64_t lastUs_ = 0;
  int64_t audioSample_ = -1;
  std::vector<float> scratch_;
  QString error_;
};
} // namespace

std::unique_ptr<InputSource> createInput(const InputSpec &spec, const QSize &canvas)
{
  switch (spec.kind) {
  case InputKind::Ndi:
    return std::make_unique<NdiInput>(spec);
  case InputKind::Capture:
    return std::make_unique<CaptureInput>(spec);
  case InputKind::File:
    return std::make_unique<FileInput>(spec);
  case InputKind::Color:
    return std::make_unique<ColorInput>(spec, canvas);
  }
  return nullptr;
}
} // namespace app

void paintImage(QPainter &p, const QImage &image, const OutputMapping &mapping, const QSize &target)
{
  if (image.isNull() || target.isEmpty())
    return;
  const auto view = computeView(mapping, image.width(), image.height(), target.width(), target.height());
  if (!view.valid)
    return;
  const QRectF source(view.left, view.top, view.right - view.left, view.bottom - view.top);
  const QRectF destination(view.x, view.y, view.width, view.height);
  // Same size and whole pixels: a copy, no filtering.
  const bool copy = source.size() == destination.size() && source.topLeft().toPoint() == source.topLeft();
  p.setRenderHint(QPainter::SmoothPixmapTransform, !copy);
  p.drawImage(destination, image, source);
}

void paintState(QPainter &p, const ChannelState *state, const QSize &target, int64_t masterUs)
{
  if (!state || !state->input || target.isEmpty())
    return;
  QImage image;
  if (state->input->frame(masterUs, image))
    paintImage(p, image, state->mapping, target);
}

namespace {
class CanvasChannel final : public VideoChannel {
public:
  std::shared_ptr<RenderBus> bus = std::make_shared<RenderBus>();
};
CanvasChannel &channelOf(VideoChannel &channel) { return static_cast<CanvasChannel &>(channel); }
bool sameSpec(const app::InputSpec &a, const app::InputSpec &b)
{
  return a.kind == b.kind && a.source == b.source && a.device == b.device && a.color == b.color && a.size == b.size &&
    a.loop == b.loop;
}
} // namespace

namespace {
CanvasVideoEngine *currentEngine = nullptr;
}
CanvasVideoEngine *CanvasVideoEngine::current() { return currentEngine; }
CanvasVideoEngine::CanvasVideoEngine(QObject *parent) : VideoEngine(parent) { currentEngine = this; }
CanvasVideoEngine::~CanvasVideoEngine()
{
  if (currentEngine == this)
    currentEngine = nullptr;
  shutdown();
  for (auto &input : inputs_)
    input->stop();
}
EngineFeatures CanvasVideoEngine::features() const
{
  EngineFeatures f;
  f.followProgram = false;
  f.multiview = false;
  f.transitions = false;
  f.streams = true;
  f.testPatterns = false;
  f.wideScenes = false;
  f.freeze = false;
  f.host = QStringLiteral("EasyMatrix");
  return f;
}
void CanvasVideoEngine::setInputs(const QVector<app::InputSpec> &inputs)
{
  QHash<QString, std::shared_ptr<app::InputSource>> next;
  for (const auto &spec : inputs) {
    const auto old = inputs_.value(spec.uuid);
    // A rename keeps the running input: only its settings matter.
    if (old && sameSpec(old->spec(), spec)) {
      next.insert(spec.uuid, old);
      continue;
    }
    std::shared_ptr<app::InputSource> created = app::createInput(spec, canvas_);
    // An output already showing the old one keeps it until the controller routes it again.
    if (old && old->running) {
      old->stop();
      old->running = false;
    }
    next.insert(spec.uuid, std::move(created));
  }
  for (auto it = inputs_.cbegin(); it != inputs_.cend(); ++it)
    if (!next.contains(it.key()) && it.value()->running) {
      it.value()->stop();
      it.value()->running = false;
    }
  inputs_ = next;
  order_ = inputs;
  Q_EMIT inputsChanged();
}
QVector<app::InputSpec> CanvasVideoEngine::inputSpecs() const { return order_; }
void CanvasVideoEngine::setCanvas(const QSize &size)
{
  if (size.isEmpty() || size == canvas_)
    return;
  canvas_ = size;
  // Color inputs without a size of their own follow the canvas.
  inputs_.clear();
  setInputs(order_);
}
void CanvasVideoEngine::setStreamRate(int fpsNum, int fpsDen)
{
  if (fpsNum > 0 && fpsDen > 0) {
    fpsNum_ = fpsNum;
    fpsDen_ = fpsDen;
  }
}
QString CanvasVideoEngine::inputStatus(const QString &uuid) const
{
  const auto input = inputs_.value(uuid);
  return input ? input->status() : QString();
}
bool CanvasVideoEngine::inputRunning(const QString &uuid) const
{
  const auto input = inputs_.value(uuid);
  return input && input->running;
}
QImage CanvasVideoEngine::snapshot(const VideoChannel &channel, const QSize &size) const
{
  QImage image(size, QImage::Format_ARGB32_Premultiplied);
  image.fill(Qt::black);
  QPainter p(&image);
  const auto state = static_cast<const CanvasChannel &>(channel).bus->load();
  paintState(p, state.get(), size, mpl::Clock::nowUs());
  return image;
}
QVector<Input> CanvasVideoEngine::listInputs()
{
  QVector<Input> list;
  for (const auto &spec : order_)
    list.append({spec.uuid, spec.name, false});
  std::stable_sort(list.begin(), list.end(), [](const Input &a, const Input &b) {
    return QString::localeAwareCompare(a.name, b.name) < 0;
  });
  return list;
}
void CanvasVideoEngine::forgetInputs()
{
  for (auto &input : inputs_)
    if (input->running) {
      input->stop();
      input->running = false;
    }
  inputs_.clear();
  order_.clear();
}
std::unique_ptr<VideoChannel> CanvasVideoEngine::createChannel() { return std::make_unique<CanvasChannel>(); }
std::shared_ptr<void> CanvasVideoEngine::activate(const std::shared_ptr<app::InputSource> &input)
{
  ++input->users;
  if (!input->running) {
    input->start();
    input->running = true;
  }
  // The last state holding it may be dropped on a rendering thread: hand the release back here.
  QPointer<CanvasVideoEngine> self(this);
  const QString uuid = input->spec().uuid;
  app::InputSource *raw = input.get();
  return std::shared_ptr<void>(nullptr, [self, uuid, raw](void *) {
    if (!QCoreApplication::instance())
      return;
    QMetaObject::invokeMethod(QCoreApplication::instance(), [self, uuid, raw] {
      if (self)
        self->release(uuid, raw);
    }, Qt::QueuedConnection);
  });
}
void CanvasVideoEngine::release(const QString &uuid, app::InputSource *input)
{
  const auto current = inputs_.value(uuid);
  if (!current || current.get() != input || --current->users > 0)
    return;
  // A moment later: a cut from one input to another and back keeps a receiver connected.
  QTimer::singleShot(1500, this, [this, uuid, input] {
    const auto again = inputs_.value(uuid);
    if (again && again.get() == input && again->users <= 0 && again->running) {
      again->stop();
      again->running = false;
    }
  });
}
void CanvasVideoEngine::show(VideoChannel &channel, const Assignment &route, bool live, const OutputMapping &mapping, bool)
{
  auto next = std::make_shared<ChannelState>();
  next->mapping = mapping;
  if (!shuttingDown_ && live && !route.black && !route.sourceUuid.isEmpty())
    if (const auto input = inputs_.value(route.sourceUuid)) {
      next->input = input;
      next->activation = activate(input);
    }
  channelOf(channel).bus->store(std::move(next));
}
void CanvasVideoEngine::clear(VideoChannel &channel, bool)
{
  channelOf(channel).bus->store(nullptr);
}
Projector *CanvasVideoEngine::createProjector(VideoChannel &channel, QScreen *screen, const QString &name)
{
  return new Projector(channelOf(channel).bus, screen, name);
}
void CanvasVideoEngine::retireWindow(Projector *window)
{
  if (!window)
    return;
  // retire() has already stopped drawing and hidden the window. Destroying its OpenGL widget at
  // once crashed Qt: a repaint already queued for the window still flushed the deleted widget.
  // As in the plugin, the window and its surface go a moment later, all together.
  if (shuttingDown_) {
    window->shutdownDisplay();
    window->deleteLater();
    return;
  }
  QPointer<Projector> guard(window);
  QTimer::singleShot(200, this, [guard] {
    if (guard)
      guard->deleteLater(); // Its child surface goes with it.
  });
}
SurfaceStats &CanvasVideoEngine::statsFor(const RenderBus *bus)
{
  auto &slot = stats_[bus];
  if (!slot)
    slot = std::make_shared<SurfaceStats>();
  return *slot;
}
bool CanvasVideoEngine::startStream(VideoChannel &channel, const QString &name, const QSize &size, QString *error)
{
  auto &c = channelOf(channel);
  stopStream(channel);
  if (!mpl::NdiRuntime::ensure(error))
    return false;
  mpl::OutputConfig config;
  config.name = name;
  config.canvas = size.isEmpty() ? canvas_ : size;
  config.fpsNum = fpsNum_;
  config.fpsDen = fpsDen_;
  config.background = Qt::black;
  auto output = std::make_shared<mpl::NdiOutput>(nextStreamId_++, config);
  // The key reads the input's frame once per tick; the compositor draws that same frame. Both run
  // on the output's own thread, one after the other, so the cache needs no lock. An unchanged
  // key lets the output send its last frame again instead of composing it (Output::sameAsLastFrame).
  struct Tick {
    int64_t us = -1;
    std::shared_ptr<const ChannelState> state;
    QImage frame;
    bool have = false;
  };
  auto tick = std::make_shared<Tick>();
  const auto read = [bus = c.bus, tick](int64_t masterUs) {
    tick->us = masterUs;
    tick->state = bus->load();
    tick->have = tick->state && tick->state->input && tick->state->input->frame(masterUs, tick->frame) &&
                 !tick->frame.isNull();
  };
  output->setCompositor(
    [tick, read](QPainter &p, int64_t masterUs, QSize canvas) {
      if (tick->us != masterUs)
        read(masterUs);
      if (tick->have)
        paintImage(p, tick->frame, tick->state->mapping, canvas);
    },
    [tick, read](int64_t masterUs) -> quint64 {
      read(masterUs);
      const auto state = quint64(quintptr(tick->state.get()));
      const auto frame = tick->have ? quint64(tick->frame.cacheKey()) : 0;
      return state ^ (frame * 0x9E3779B97F4A7C15ull);
    });
  if (!output->start(error))
    return false;
  streams_.insert(c.bus.get(), {output, name});
  return true;
}
void CanvasVideoEngine::stopStream(VideoChannel &channel)
{
  const auto *bus = channelOf(channel).bus.get();
  const auto stream = streams_.take(bus);
  if (stream.output)
    stream.output->stop();
}
QJsonArray CanvasVideoEngine::outputStats() const
{
  QJsonArray list;
  for (auto it = streams_.cbegin(); it != streams_.cend(); ++it) {
    const auto s = it.value().output->stats();
    list.append(QJsonObject{{"kind", "ndi"}, {"name", it.value().name}, {"fps", s.measuredFps},
                            {"frames", qint64(s.ticks)}, {"late", qint64(s.lateTicks)}, {"dropped", qint64(s.droppedTicks)}, {"reused", qint64(s.reusedTicks)},
                            {"composeMsAvg", s.renderMsAvg}, {"composeMsMax", s.renderMsMax}, {"receivers", s.connections}});
  }
  for (auto it = stats_.cbegin(); it != stats_.cend(); ++it)
    if (it.value()->frames > 0)
    {
      const auto &st = *it.value();
      // Since the first picture, to now: a still input composes once and then nothing.
      const double seconds = double(std::max<int64_t>(1, mpl::Clock::nowUs() - st.firstUs)) / 1e6;
      list.append(QJsonObject{{"kind", "screen"}, {"composed", qint64(st.frames)}, {"skipped", qint64(st.skipped)},
                              {"composedFps", double(st.frames) / seconds}, {"paints", qint64(st.paints)},
                              {"paintFps", double(st.paints) / seconds}, {"refreshHz", st.refreshHz.load()},
                              {"composeMsAvg", double(st.paintUs) / 1000.0 / double(std::max<int64_t>(1, st.frames))},
                              {"blitMsAvg", double(st.blitUs) / 1000.0 / double(std::max<int64_t>(1, st.paints))}});
    }
  return list;
}
QString CanvasVideoEngine::version() const
{
  const QString ndi = mpl::NdiRuntime::version();
  return ndi.isEmpty() ? QStringLiteral("motore comune") : QStringLiteral("motore comune · %1").arg(ndi);
}
void CanvasVideoEngine::setSleepInhibited(bool inhibited)
{
#if defined(__APPLE__)
  if (inhibited && !sleepAssertion_) {
    IOPMAssertionID id = 0;
    if (IOPMAssertionCreateWithName(kIOPMAssertPreventUserIdleDisplaySleep, kIOPMAssertionLevelOn,
                                    CFSTR("EasyMatrix: uscite in onda"), &id) == kIOReturnSuccess)
      sleepAssertion_ = id;
  } else if (!inhibited && sleepAssertion_) {
    IOPMAssertionRelease(sleepAssertion_);
    sleepAssertion_ = 0;
  }
#elif defined(_WIN32)
  SetThreadExecutionState(inhibited ? ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED : ES_CONTINUOUS);
#else
  Q_UNUSED(inhibited);
#endif
}
void CanvasVideoEngine::shutdown()
{
  if (shuttingDown_)
    return;
  shuttingDown_ = true;
  for (auto &stream : streams_)
    stream.output->stop();
  streams_.clear();
  setSleepInhibited(false);
}
} // namespace matrix
