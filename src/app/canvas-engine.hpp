// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Giordano Fiacchini
#pragma once
// The standalone app's VideoEngine, on the suite's shared engine: inputs from NDI, capture
// devices, files and colors, composed on the CPU with QPainter, on screens and on NDI. One
// clock for everything (mpl::Clock). Video only. Preview/TAKE is a cut: no transitions yet.
#include "show-file.hpp"
#include "video-engine.hpp"
#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QPointer>
#include <atomic>
#include <memory>
#include <mutex>

class QPainter;
namespace mpl {
class NdiOutput;
}
namespace matrix {
namespace app {
// A live input. Frames are at the input's own size, premultiplied ARGB32. frame() may be called
// from any rendering thread; start() and stop() only from the UI thread.
class InputSource {
public:
  explicit InputSource(InputSpec spec) : spec_(std::move(spec)) {}
  virtual ~InputSource() = default;
  const InputSpec &spec() const { return spec_; }
  virtual bool frame(int64_t masterUs, QImage &image) = 0;
  virtual void start() = 0;
  virtual void stop() = 0;
  virtual QString status() const = 0; // For the inputs list: "in ricezione 1920×1080"…
  int users = 0;                       // UI thread only: outputs showing it live.
  bool running = false;
private:
  InputSpec spec_;
};
std::unique_ptr<InputSource> createInput(const InputSpec &spec, const QSize &canvas);
} // namespace app

// What one output draws: an immutable snapshot, swapped atomically.
struct ChannelState {
  std::shared_ptr<app::InputSource> input; // Null: black.
  std::shared_ptr<void> activation;        // Keeps the input running while drawn live.
  OutputMapping mapping;
};
// What a surface draws, for this engine (see render-surface.hpp).
struct RenderBus {
  std::shared_ptr<const ChannelState> state;
  std::shared_ptr<const ChannelState> load() const { return std::atomic_load(&state); }
  void store(std::shared_ptr<const ChannelState> next) { std::atomic_store(&state, std::move(next)); }
};
struct MultiviewLayout {}; // No multiviewer in this engine yet.
// Draws an input's frame on a target of that many pixels, as the mapping says.
void paintImage(QPainter &painter, const QImage &image, const OutputMapping &mapping, const QSize &target);
// The same, reading the frame of the state's input at that time. Nothing for black.
void paintState(QPainter &painter, const ChannelState *state, const QSize &target, int64_t masterUs);

// Frame statistics of a screen output, for performance measurements.
struct SurfaceStats {
  std::atomic<int64_t> frames{0};  // Pictures composed (on the window's own thread).
  std::atomic<int64_t> skipped{0}; // Refreshes with nothing new to compose.
  std::atomic<int64_t> paints{0};  // Copies to the window (on the UI thread).
  std::atomic<int64_t> paintUs{0}; // Total time spent composing.
  std::atomic<int64_t> blitUs{0};  // Total time spent copying on the UI thread.
  std::atomic<int64_t> firstUs{0};
  std::atomic<int64_t> lastUs{0};
  std::atomic<int> refreshHz{0};   // Of the screen the window is on.
};

class CanvasVideoEngine final : public VideoEngine {
  Q_OBJECT
public:
  explicit CanvasVideoEngine(QObject *parent = nullptr);
  ~CanvasVideoEngine() override;
  // The engine of this program, for the windows' statistics. One at a time.
  static CanvasVideoEngine *current();

  // The show's inputs. Replacing them keeps running those with the same uuid and settings.
  void setInputs(const QVector<app::InputSpec> &inputs);
  QVector<app::InputSpec> inputSpecs() const;
  void setCanvas(const QSize &size);
  void setStreamRate(int fpsNum, int fpsDen);
  QString inputStatus(const QString &uuid) const;
  bool inputRunning(const QString &uuid) const;
  // What a channel shows now, drawn at that size: for previews and tests.
  QImage snapshot(const VideoChannel &channel, const QSize &size) const;
  // Statistics of every running output, as JSON lines for --print-stats.
  QJsonArray outputStats() const;
  SurfaceStats &statsFor(const RenderBus *bus);

  EngineFeatures features() const override;
  QVector<Input> listInputs() override;
  void forgetInputs() override;
  std::unique_ptr<VideoChannel> createChannel() override;
  void show(VideoChannel &channel, const Assignment &route, bool live, const OutputMapping &mapping,
            bool viaTransition) override;
  void showPreview(VideoChannel &, const Assignment *) override {}
  void clear(VideoChannel &channel, bool live = false) override;
  QStringList transitionNames() const override { return {}; }
  bool attachTransition(VideoChannel &, const QString &, const Assignment &) override { return false; }
  bool hasTransition(const VideoChannel &) const override { return false; }
  void releaseTransition(VideoChannel &) override {}
  bool startTransition(VideoChannel &, const Assignment &, int) override { return false; }
  float transitionTime(const VideoChannel &) const override { return -1.0f; }
  bool settleTransition(VideoChannel &) override { return true; }
  Projector *createProjector(VideoChannel &channel, QScreen *screen, const QString &name) override;
  void retireWindow(Projector *window) override;
  Multiview *createMultiview(QScreen *, bool) override { return nullptr; }
  void setMultiviewTiles(MultiviewTarget &, const MultiviewPlan &) override {}
  void clearMultiview(MultiviewTarget &) override {}
  bool startStream(VideoChannel &channel, const QString &name, const QSize &size, QString *error) override;
  void stopStream(VideoChannel &channel) override;
  QSize canvasSize() const override { return canvas_; }
  QString version() const override;
  void setSleepInhibited(bool inhibited) override;
  void shutdown() override;

private:
  std::shared_ptr<void> activate(const std::shared_ptr<app::InputSource> &input);
  void release(const QString &uuid, app::InputSource *input);
  QHash<QString, std::shared_ptr<app::InputSource>> inputs_;
  QVector<app::InputSpec> order_;
  QSize canvas_{1920, 1080};
  int fpsNum_ = 50;
  int fpsDen_ = 1;
  int nextStreamId_ = 100;
  bool shuttingDown_ = false;
  QHash<const RenderBus *, std::shared_ptr<SurfaceStats>> stats_;
  struct Stream {
    std::shared_ptr<mpl::NdiOutput> output;
    QString name;
  };
  QHash<const RenderBus *, Stream> streams_;
  uint32_t sleepAssertion_ = 0;
};
} // namespace matrix
