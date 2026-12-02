// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#pragma once
// The VideoEngine of the OBS plugin: inputs are OBS scenes and sources, windows draw through
// obs_display, transitions are OBS transitions. All of EasyMatrix's libobs calls outside the
// windows themselves are here.
#include "obs-render.hpp"
#include "monitor/clock-monitor.hpp"
#include "video-engine.hpp"
#include <QHash>
#include <QPointer>
#include <QWidget>
#include <QSet>
#include <QTimer>
#include <obs-frontend-api.h>
#include <mutex>
#include <util/platform.h>
#include <obs.h>
#include <vector>

namespace matrix {
class MatrixController;
// What the OBS engine keeps for one output.
struct ObsChannel final : VideoChannel {
  std::shared_ptr<RenderBus> bus = std::make_shared<RenderBus>();        // On air.
  std::shared_ptr<RenderBus> previewBus = std::make_shared<RenderBus>(); // Next, for the multiviewer.
  obs_source_t *transition = nullptr; // Private, owned. Only in Preview/TAKE mode.
  CanvasPlacement canvas;             // The output's place in a canvas, as last shown.
  // Through a transition the output is only shown; what is on air is kept active here instead:
  // during a TAKE the outgoing source, so the incoming one's videos start when it has ended.
  obs_source_t *activeHold = nullptr; // Owned reference, active.
  // During a TAKE the incoming source is active too, so its videos have a first frame to enter
  // with; they are held paused on it (cued) until the TAKE ends.
  obs_source_t *incomingHold = nullptr; // Owned reference, active.
  std::vector<obs_source_t *> cue;      // Owned: videos to resume when the TAKE ends.
  bool taking = false;
  ~ObsChannel() override;
};
class ObsVideoEngine final : public VideoEngine {
  Q_OBJECT
public:
  // useFrontend: the OBS frontend is there (scenes in its order, the user's transitions).
  // Without it, as in the test laboratory, only libobs is used.
  explicit ObsVideoEngine(bool useFrontend = true, QObject *parent = nullptr);
  ~ObsVideoEngine() override;

  QVector<Input> listInputs() override;
  void forgetInputs() override;
  std::unique_ptr<VideoChannel> createChannel() override;
  void show(VideoChannel &channel, const Assignment &route, bool live, const OutputMapping &mapping,
            bool viaTransition) override;
  void showPreview(VideoChannel &channel, const Assignment *route) override;
  void clear(VideoChannel &channel, bool live) override;
  void setTestPattern(VideoChannel &channel, TestPattern pattern, int number, const QString &info) override;
  bool freeze(VideoChannel &channel, const QString &key) override;
  void showFrozen(VideoChannel &channel, const QString &key, const Assignment &behind, bool live,
                  const OutputMapping &mapping) override;
  void releaseFreeze(const QString &key) override;
  void setWideScenes(const QVector<WideSceneSpec> &scenes) override;
  bool hasProgram() const override { return useFrontend_ || labProgram_; }
  QString currentTransitionName() const override;
  bool transitionCuts(const QString &name) const override;
  // The laboratory's stand-in for the transition chosen in OBS.
  void setLabCurrentTransition(const QString &name) { labTransition_ = name; }
  QString programScene() const override;
  bool studioMode() const override;
  QString studioPreviewScene() const override;
  void setProgramScene(const QString &uuid) override;
  void setStudioPreviewScene(const QString &uuid) override;
  void takeStudio() override;
  bool programBusy() const override;
  QSize sourceSize(const QString &uuid) const override;
  // Without the frontend, as in the laboratory: a Program to drive, kept here, with or without
  // Studio Mode. Changes come back as programChanged(), as from OBS.
  void setLabProgram(bool enabled, bool studio = false);
  void setLabProgramBusy(bool busy); // A Studio transition running: ending, programChanged().
  static QString publicScene(obs_source_t *scene); // Takes the reference; the uuid listed as an input.
  int hostTransitionDuration() const override { return useFrontend_ ? obs_frontend_get_transition_duration() : -1; }
  void setHostTransitionDuration(int ms) override
  {
    if (useFrontend_)
      obs_frontend_set_transition_duration(ms);
  }
  obs_source_t *wideScene(const QString &route) const { return wide_.value(route); } // Not a new reference.
  QStringList transitionNames() const override;
  bool attachTransition(VideoChannel &channel, const QString &name, const Assignment &onAir) override;
  bool hasTransition(const VideoChannel &channel) const override;
  void releaseTransition(VideoChannel &channel) override;
  bool startTransition(VideoChannel &channel, const Assignment &next, int durationMs) override;
  float transitionTime(const VideoChannel &channel) const override;
  bool settleTransition(VideoChannel &channel) override;
  Projector *createProjector(VideoChannel &channel, QScreen *screen, const QString &name) override;
  void retireWindow(Projector *window) override;
  Multiview *createMultiview(QScreen *screen, bool onTop) override;
  // Without the frontend, as in the laboratory: the window a multiviewer on top stays over.
  void setLabMainWindow(QWidget *window) { labMainWindow_ = window; }
  MultiviewPreview *createMultiviewPreview(QWidget *parent) override;
  void setMultiviewTiles(MultiviewTarget &view, const MultiviewPlan &plan) override;
  void clearMultiview(MultiviewTarget &view) override;
  QString multiviewSignals() const override;
  bool hasAudio(const QString &uuid) const override;
  QSize canvasSize() const override;
  QString version() const override;
  void setSleepInhibited(bool inhibited) override;
  void refreshTransitions() override;
  void shutdown() override;
  // Without the frontend, as in the laboratory: the transitions offered as the user's own.
  // References are taken here and kept until shutdown.
  void setUserTransitions(const QVector<obs_source_t *> &transitions);

  bool isSleepInhibited() const { return sleepActive_; }
  static ObsChannel &channel(VideoChannel &c) { return static_cast<ObsChannel &>(c); }
  static const ObsChannel &channel(const VideoChannel &c) { return static_cast<const ObsChannel &>(c); }

private:
  obs_source_t *sourceFor(const Assignment &route); // New reference, or null for black.
  obs_source_t *sourceByUuid(const QString &uuid);   // New reference, whatever the black state.
  void syncLayers(obs_source_t *scene, const QVector<WideLayer> &layers);
  void releaseWideScenes();
  static void holdActive(ObsChannel &channel, obs_source_t *source); // Borrowed; null lets go.
  // TAKEs end on the graphics thread, at the start of a frame: see tickTransitions().
  static void tickTransitions(void *data, float seconds);
  void forgetEnding(obs_source_t *transition);
  std::mutex endingMutex_;
  std::vector<obs_source_t *> ending_; // Owned: transitions with a TAKE running.
  std::vector<obs_source_t *> ended_;  // Owned: ended on the graphics thread, not yet settled.
  std::vector<obs_source_t *> cueing_; // Owned: videos to pause as soon as they play.
  void releaseCue(ObsChannel &channel, bool resume);
  QHash<QString, obs_source_t *> wide_; // By route: private scenes, owned.
  QHash<QString, obs_source_t *> frozen_; // By key: frozen pictures, owned.
  obs_source_t *label(const QString &text, int size = 48); // New reference to a cached text source.
  bool known(const QString &uuid) const;
  void watchScene(obs_source_t *scene);
  void notifyInputs();
  static void sourceEvent(void *data, calldata_t *);
  // The user's transitions, as new references (release them).
  QVector<obs_source_t *> userTransitions() const;
  // Each output's transition is a private copy of the user's. These keep the copies in step
  // with it: settings changed in OBS apply at once, and a rename keeps the choice.
  void watchTransitions();
  void mirrorTransition(const QString &uuid);
  void forgetTransitions();
  static void transitionUpdateEvent(void *data, calldata_t *);
  static void transitionRenameEvent(void *data, calldata_t *);
  struct TransitionWatch {
    obs_weak_source_t *origin = nullptr;
    QVector<obs_weak_source_t *> copies;
  };
  QHash<QString, TransitionWatch> transitionWatches_; // By the user's transition's uuid.
  QVector<obs_source_t *> userTransitions_;          // Without the frontend only.
  bool useFrontend_;
  bool shuttingDown_ = false;
  QSet<QString> known_; // The inputs last listed: anything else counts as gone.
  QHash<QString, obs_weak_source_t *> watchedScenes_;
  QHash<QString, obs_source_t *> labels_;
  obs_source_t *programSource_ = nullptr;
  // The multiviewer's Program tile: OBS's own output, and the scene beside it.
  std::shared_ptr<RenderBus> obsProgramBus_;
  QHash<QString, std::weak_ptr<RenderBus>> sourceBuses_; // The multiviewers' source tiles, shared.
  std::shared_ptr<RenderBus> sourceBus(const QString &uuid); // Null for a missing source.
  // Sizes of media sources that are not playing: see probeSize().
  void probeSize(obs_source_t *source, const QString &uuid);
  void checkProbes();
  void releaseProbes();
  struct Probe {
    obs_source_t *source = nullptr; // Private, muted, owned.
    uint64_t started = 0;
  };
  QHash<QString, Probe> probes_;
  QSet<QString> probed_;
  mutable QHash<QString, QSize> knownSizes_;
  QTimer probeTimer_;
  // Light tiles, from the MultiMonitor plugin: one shared capture per source.
  std::shared_ptr<SourceCapture> captureFor(const QString &uuid);
  QHash<QString, std::weak_ptr<SourceCapture>> captures_;
  // The multiviewers' indicators, from the MultiMonitor plugin.
  Signal signalOf(const QString &uuid) const;
  static QString signalText(Signal signal);
  std::shared_ptr<AudioMeter> meterFor(const QString &uuid); // Null without audio.
  QHash<QString, std::weak_ptr<AudioMeter>> meters_;
  std::unique_ptr<StatsMonitor> stats_; // Created when a multiviewer first shows them.
  std::unique_ptr<ClockMonitor> clock_;
  QHash<const MultiviewTarget *, QStringList> watched_; // What each multiviewer watches the signal of.
  QHash<const MultiviewTarget *, QStringList> tallied_; // The sources whose tally each multiviewer shows.
  QStringList prepared_; // What the next TAKE puts on air (MultiviewPlan::prepared).
  // A source tile's tally: 'R' on air, 'G' in OBS's Studio preview, '-' neither.
  // Green for a source in any of these: OBS's Studio preview and what the next TAKE puts on air.
  std::vector<obs_source_t *> nextOnAir() const; // New references.
  QChar tallyOf(const QString &uuid, const std::vector<obs_source_t *> &next) const;
  obs_source_t *studioPreviewSource() const; // New reference; null outside Studio Mode.
  QVector<QPointer<Projector>> retired_;
  os_inhibit_t *sleepInhibit_ = nullptr;
  bool sleepActive_ = false;
  bool labProgram_ = false;
  QPointer<QWidget> labMainWindow_;
  QString labTransition_;
  bool labStudio_ = false;
  QString labProgramScene_;
  QString labPreviewScene_;
  bool labBusy_ = false;
};
// The OBS frontend's collection events, applied to the controller.
void handleFrontendEvent(MatrixController &controller, obs_frontend_event type);
} // namespace matrix
