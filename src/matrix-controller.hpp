// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#pragma once
// Runs the matrix: the routing rules of RoutingModel, applied to screens, windows and a
// VideoEngine. No engine type appears here: the OBS plugin passes an ObsVideoEngine.
#include "render-surface.hpp"
#include "routing-model.hpp"
#include "suite-link.hpp"
#include "video-engine.hpp"
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QScreen>
#include <QTimer>
#include <memory>
#include <optional>
#include <vector>

namespace matrix {
// One output: its route (RouteState), and what makes it visible.
struct Output : RouteState {
  OutputMapping mapping;
  QPointer<QScreen> screen;
  QPointer<Projector> projector;
  std::unique_ptr<VideoChannel> video;
  bool rendering = false;
  bool restartPending = false; // Lost its screen while running, and is set to reopen.
  quint64 restartGeneration = 0;
  QString error;
  bool taking = false;         // A TAKE is running on its transition.
  bool streaming = false;      // A network output the engine is sending (isStreamOutput).
  TestPattern pattern = TestPattern::None; // Never saved.
};
class MatrixController final : public QObject {
  Q_OBJECT
public:
  // Takes ownership of the engine.
  explicit MatrixController(VideoEngine *engine, QObject *parent = nullptr);
  ~MatrixController() override;
  VideoEngine *engine() const { return engine_.get(); }
  const RoutingModel &model() const { return model_; }
  const QVector<Input> &inputs() const { return model_.inputs(); }
  std::vector<Output *> outputs() const; // In the panel's order.
  const QVector<Preset> &presets() const { return model_.presets(); }
  Output *output(const QString &id) const;
  // "LED centrale" when the user named it, otherwise "Out N" by its place in the list.
  QString outputTitle(const QString &id) const;
  void discardPending(); // Preview/TAKE: forget what was prepared.
  bool sourceAvailable(const QString &uuid) const { return model_.inputAvailable(uuid); }
  void refreshSources();
  void refreshScreens();
  void route(const QString &displayId, const QString &uuid);
  void toggleBlack(const QString &displayId);
  void start(const QString &displayId);
  void stop(const QString &displayId);
  void startExternal();
  void stopAll();
  void addWindowOutput();
  // A network output (NDI), when the engine has them. It starts at once.
  void addStreamOutput();
  // Only floating or offline outputs: a connected screen always has its output.
  bool canRemoveOutput(const QString &displayId) const;
  void removeOutput(const QString &displayId);
  bool hasExternalScreens() const;
  // Shared canvases: several outputs showing one picture. Stored with the mappings. The members
  // of a canvas always show what its first present member shows: one column in the matrix.
  const QVector<Canvas> &canvases() const { return canvases_; }
  const Canvas *canvasOf(const QString &displayId) const;
  QString canvasLeader(const QString &displayId) const; // The output itself when in no canvas.
  void setCanvases(const QVector<Canvas> &canvases);
  QString newCanvasId() const;
  // The Program column: OBS's Program as one more destination, for presets and one TAKE.
  // Shown only when turned on (it drives the stream) and when the engine has a Program.
  bool programAvailable() const { return engine_->hasProgram(); }
  bool programColumn() const { return programColumn_ && engine_->hasProgram(); }
  void setProgramColumn(bool shown); // Stored with the mappings.
  QString programScene() const { return engine_->programScene(); }
  const QString &programPending() const { return programPending_; } // Preview/TAKE only.
  // What goes on Program next: prepared, or sent and waiting for OBS's running Studio transition.
  const QString &programNext() const { return programPending_.isEmpty() ? programQueued_ : programPending_; }
  QSize sourceSize(const QString &uuid) const { return engine_->sourceSize(uuid); }
  bool isProgramScene(const QString &uuid) const; // An input that can go on Program: an OBS scene.
  // Direct: on Program at once. Preview/TAKE: prepared for the next TAKE, and put in OBS's
  // own preview in Studio Mode.
  void routeProgram(const QString &uuid);
  // Wide scenes: layers of OBS scenes and sources, as large as a canvas. Saved with the show.
  // They are inputs like the others, routed by wideRoute(id).
  const QVector<WideScene> &wideScenes() const { return wideScenes_; }
  void setWideScenes(const QVector<WideScene> &scenes);
  QSize wideSceneSize(const WideScene &scene) const; // Its canvas's size, or the last one seen.
  bool onAir(const QString &uuid) const;              // Some running output shows this input.
  // Test patterns, to line up screens (engine()->features().testPatterns). Never saved.
  void setTestPattern(const QString &displayId, TestPattern pattern);
  void setAllTestPatterns(TestPattern pattern);
  bool hasTestPatterns() const;
  // Freeze (engine()->features().freeze): the output keeps showing its last picture, a canvas
  // all of it at once. Behind it routes, presets and TAKEs go on; the release shows what is on
  // air, through the TAKE's transition. Only while the output runs; never saved.
  bool isFrozen(const QString &displayId) const { return frozen_.contains(freezeKey(displayId)); }
  bool canFreeze(const QString &displayId) const;
  void setFrozen(const QString &displayId, bool frozen);
  bool hasRunningProjectors() const; // Windows, and network outputs that are sending.
  bool hasPendingRestart() const;
  // True when the current routes are what this preset would recall.
  bool isPresetActive(const QString &name) const { return model_.isPresetActive(name); }
  const QString &viewMode() const { return model_.viewMode(); }
  const QString &presetLayout() const { return model_.presetLayout(); }
  bool outputsExpanded() const { return model_.outputsExpanded(); }
  void setOutputsExpanded(bool expanded);
  void setViewMode(const QString &mode);
  void setOutputMapping(const QString &displayId, const OutputMapping &mapping);
  // Mappings describe the installation, so they live in this file and not with the show.
  void setMappingStore(const QString &path);
  void saveMappings();
  bool isSleepInhibited() const { return sleepActive_; }
  QSize outputPixelSize(const QString &displayId) const; // Empty when not known.
  QSize canvasSize() const { return engine_->canvasSize(); }
  void setPresetLayout(const QString &layout);
  // Preview/TAKE. In direct mode a click goes on air at once, as before.
  bool takeMode() const { return model_.takeMode(); }
  void setTakeMode(bool enabled);
  bool hasPendingTake() const { return model_.hasPending() || !programPending_.isEmpty() || hasPendingContent(); }
  float takeProgress() const; // 0 to 1 while a TAKE runs, otherwise -1.
  void take();
  const QString &transitionName() const { return model_.transitionName(); }
  // One duration for every TAKE: OBS's, when there is an OBS; the show's own otherwise.
  int transitionDuration() const;
  // The TAKE's transition, its kind only: empty is Follow Program, the transition chosen in OBS.
  // The duration is OBS's; without OBS (the laboratory) durationMs sets the show's own, -1 keeps it.
  void setTransition(const QString &name, int durationMs = -1);
  // What a TAKE uses now: the chosen transition while OBS has it, otherwise Program's.
  QString effectiveTransition() const;
  // OBS's chosen transition changed, or its list did: the outputs' copies follow when needed.
  void hostTransitionChanged();
  QStringList availableTransitions() const { return engine_->transitionNames(); }
  // The host's transitions were added, removed or renamed.
  void refreshTransitions();
  // True when the next TAKE would put this preset on air.
  bool isPresetPrepared(const QString &name) const { return model_.isPresetPrepared(name); }
  // Multiviewer: one at a time, in a window (empty id) or full screen on an output's screen.
  bool multiviewOpen() const { return !multiview_.isNull(); }
  // The multiviewer's layouts, saved with the show. The editor applies them live (persist
  // false) and saves on OK (persist true).
  const MultiviewSettings &multiviewSettings() const { return views_; }
  void setMultiviewSettings(const MultiviewSettings &settings, bool persist);
  // What can go in a cell, in groups, as the editor lists it.
  struct ViewItem {
    enum Group { Matrix, Obs, Indicators, CustomScenes, Scenes, Sources };
    ViewContent content = ViewContent::Source;
    QString id;
    QString name;
    Group group = Sources;
    QString key() const
    {
      ViewCell cell;
      cell.content = content;
      cell.id = id;
      return cell.key();
    }
  };
  QVector<ViewItem> multiviewItems() const;
  // The automatic layout as a grid: every picture with its preview, and OBS's when there is a Program.
  ViewLayout automaticView() const;
  // What a layout shows now, for the window or the editor's preview (null: automatic).
  MultiviewPlan multiviewPlan(const ViewLayout *layout) const;
  float multiviewAspect() const; // Of the open multiviewer, else of the OBS canvas.
  // Whether a cell's VU meter has something to measure: OBS's Program, an output (whatever it
  // shows), a source with audio.
  bool canMeter(const ViewCell &cell) const;
  // The screens of the control room (OBS, the multiview): no output there, so out of the
  // matrix, the outputs list, the automatic multiview and the editors' lists. Still offered for
  // a full-screen multiview. This computer's choice, kept with the mappings; routes and presets
  // keep what they had for them.
  bool isControlScreen(const QString &displayId) const { return controlScreens_.contains(displayId); }
  const QStringList &controlScreens() const { return controlScreens_; }
  void setControlScreen(const QString &displayId, bool control); // Stops an output running there.
  // Above every other window, OBS included. This computer's choice, kept with the mappings.
  bool multiviewOnTop() const { return multiviewOnTop_; }
  void setMultiviewOnTop(bool onTop);
  // Light tiles: scenes and sources refresh every divisor OBS frames (1: every frame), at most
  // maxHeight high (0: full). Outputs and OBS's Program are drawn as they are. Kept with the mappings.
  unsigned tileDivisor() const { return tileDivisor_; }
  unsigned tileHeight() const { return tileHeight_; }
  void setTileQuality(unsigned divisor, unsigned maxHeight);
  // While the editor is open the next pictures are held, as for an open multiviewer.
  void setMultiviewEditing(bool editing);
  QString multiviewScreen() const { return multiviewScreenId_; }
  void openMultiview(const QString &displayId = QString());
  void closeMultiview();
  // title and timer: the QuickOverlay title and TimeManager timer ticked to go on air with the TAKE.
  void savePreset(const QString &name, const PresetContents &contents = {});
  void recallPreset(const QString &name);
  // The suite's other plugins (plan, 5.6): a preset's title and timer. Without a link, as in the
  // standalone app, presets carry none. Takes ownership.
  void setSuiteLink(SuiteLink *link);
  SuiteLink *suiteLink() const { return suite_; }
  SuiteState suiteState(SuiteContent kind) const; // Not present without the plugin.
  void setPresetContent(const QString &name, SuiteContent kind, const PresetContent &content);
  // What a preset names that its plugin does not have (any more), as "Luca Verdi (QuickOverlay)".
  QStringList missingContent(const QString &name) const;
  // In Preview: what the next TAKE does with the title and the timer, from the last recall.
  const PresetContent *pendingContent(SuiteContent kind) const;
  void deletePreset(const QString &name);
  Configuration configuration() const;
  void load(const Configuration &config);
  // The show is going away: its window outputs, presets and inputs go with it.
  void clearCollection();
  void shutdown();
Q_SIGNALS:
  void multiviewSignalsChanged(); // A watched source lost or found its picture.
  void topologyChanged();
  void sourcesChanged();
  void routesChanged();
  void presetsChanged();
  void viewChanged();
  void message(const QString &text);
  // Something saved with the show changed, a moment ago: time to save it.
  void configurationChanged();
  // Immediate notification: preservation must not depend on the deferred save timer.
  void configurationEdited();
private:
  static Output &out(RouteState &state) { return static_cast<Output &>(state); }
  void sync(Output &output);
  void syncPreview(Output &output);
  void syncPattern(Output &output, int number);
  OutputMapping drawnMapping(const Output &output) const; // The mapping, with its canvas part.
  void alignCanvases();
  void pushWideScenes();
  void programChanged();
  void sendProgram(const QString &uuid);
  void releaseQueuedProgram();
  void updatePatterns();
  void changed();
  void scheduleRefresh();
  void updateSleepInhibition();
  void restartWhenSettled(const QString &displayId);
  void startStream(const QString &displayId);
  void screenGeometryChanged();
  void applyStoredMapping(Output &output);
  void finishTransitions();
  void releaseAllTransitions();
  void rebuildTransitions();
  void transitionTo(Output &output, const Assignment *from);
  void updateMultiview();
  std::unique_ptr<VideoEngine> engine_;
  RoutingModel model_;
  QTimer sourceRefresh_;
  QTimer saveTimer_;
  QTimer mappingTimer_;
  QTimer transitionTimer_;
  QTimer patternTimer_; // A window's size can change at any time: the patterns say the current one.
  QHash<QString, OutputMapping> mappings_;
  QVector<Canvas> canvases_;
  QSet<QString> frozen_; // freezeKey()s: an output's id, or its canvas's.
  QString freezeKey(const QString &displayId) const;
  void dropFreeze(const QString &key); // At once, without a transition.
  void dropAllFreezes();
  QVector<WideScene> wideScenes_;
  bool programColumn_ = false;
  QString programPending_;
  SuiteLink *suite_ = nullptr;
  // Prepared by a preset's recall in Preview, for the next TAKE: only what the preset named,
  // never what the operator prepared by hand in the plugin's own panel.
  // What the last recall in Preview prepared, by kind (suiteContents' order), for the TAKE.
  std::array<std::optional<PresetContent>, suiteContents.size()> pending_;
  std::optional<PresetContent> &pending(SuiteContent kind) { return pending_[size_t(kind)]; }
  bool hasPendingContent() const;
  void recallContent(const Preset &preset);
  bool takeContent(); // True if there was something.
  void dropPendingContent();
  QString programQueued_; // Sent during a Studio transition: sent when it ends.
  QTimer programQueueTimer_;
  QString mappingStore_;
  bool mappingStoreBlocked_ = false; // The file could not be read nor copied: never overwrite it.
  QHash<QScreen *, QPair<QString, int>> boundSlots_;
  bool sleepActive_ = false;
  QPointer<Multiview> multiview_;
  QString multiviewScreenId_;
  MultiviewSettings views_;
  bool multiviewEditing_ = false;
  bool multiviewOnTop_ = false;
  QStringList controlScreens_;
  unsigned tileDivisor_ = 2;
  unsigned tileHeight_ = 540;
  QTimer signalTimer_;   // Signals change without an event: checked twice a second.
  QString signals_;
  QPointer<QScreen> multiviewScreenPtr_;
  bool shuttingDown_ = false;
  QString attachedTransition_;      // The kind the outputs' copies were made from.
  bool transitionRebuildPending_ = false; // A follow change waits for the TAKE under way.
  quint64 restartGeneration_ = 0;
};
} // namespace matrix
