// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#pragma once
// What MatrixController needs from a video engine, with no engine type in sight. The OBS
// plugin implements it with libobs (ObsVideoEngine); the standalone app implements it on the
// suite's shared engine (CanvasVideoEngine). Everything runs on the UI thread unless said otherwise.
#include "routing-model.hpp"
#include "text.hpp"
#include <QObject>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVector>
#include <memory>

class QScreen;
namespace matrix {
class Projector;
class Multiview;
class MultiviewPreview;
class MultiviewTarget;
// The engine's side of one output: what it draws, what it will draw after a TAKE, and its
// transition. Created by the engine, owned by the output.
class VideoChannel {
public:
  virtual ~VideoChannel() = default;
};
// One tile in the multiviewer: an output, a whole canvas, OBS's Program, or any source.
struct MultiviewTile {
  enum class Kind { Output, Canvas, Program, Source, Stats, Clock };
  Kind kind = Kind::Output;
  const VideoChannel *channel = nullptr; // An output, or a canvas's leader. Null: missing, or not an output.
  QString sourceUuid;       // Source: what it shows.
  QRect area;               // In a layout's grid units. Empty: the automatic layout places it.
  bool previewOnly = false; // In a grid: the next picture alone (an output's, a canvas's, OBS's preview).
  bool showTally = true;
  bool showResolution = false;
  QSize resolution;         // Shown with showResolution. Empty: the source's own size.
  // The VU meter and the signal LED: of this source (programRoute(): OBS's Program mix).
  QString watched;
  bool showAudio = false;
  bool showSignal = false;
  bool withPreview = false; // Preview/TAKE: the next picture beside the one on air.
  bool onAir = false;
  bool pending = false;
  QString programLabel;
  QString previewLabel;
  // A canvas: its whole picture, as its fit puts the source on it, with each member's part.
  struct Member {
    const VideoChannel *channel = nullptr; // Its own test pattern is drawn in its part.
    QRect rect;                            // In canvas pixels, the canvas at 0, 0.
    QString label;
  };
  QSize canvasSize;
  QString canvasFit;
  QVector<Member> members;
  // Program: the scene beside it in Studio Mode, or the one prepared for the next TAKE.
  QString previewScene;
};
// What the multiviewer shows: a grid of columns x rows (0: laid out automatically), and in the
// editor the grid and the selected tile over it.
struct MultiviewPlan {
  int columns = 0, rows = 0;
  // Light tiles: scenes and sources every tileDivisor OBS frames, at most tileHeight high (0: full).
  unsigned tileDivisor = 1;
  unsigned tileHeight = 0;
  QVector<MultiviewTile> tiles;
  // Preview/TAKE: what the next TAKE puts on air (the routes prepared on running outputs, the scene
  // prepared for OBS's Program). Source tiles are green for these too, as for OBS's preview.
  QStringList prepared;
  bool editing = false;
  int selected = -1;
};
// What an engine offers beyond routing to windows. The defaults are the OBS plugin's.
struct EngineFeatures {
  bool followProgram = true; // A "Follow Program" input, always available.
  bool multiview = true;
  bool transitions = true;   // Otherwise a TAKE is a cut.
  bool streams = false;      // Outputs the engine sends on the network (NDI), ids "ndi:N".
  bool testPatterns = true;  // Test patterns and identification on the outputs.
  bool wideScenes = true;    // Scenes as large as a canvas, made of layers.
  bool freeze = true;        // An output's picture held still.
  QString host = QStringLiteral("OBS"); // Where inputs live, as messages name it.
};
// A wide scene as the engine builds it: route is its wideRoute(), size its canvas's.
struct WideSceneSpec {
  QString route;
  QString name;
  QSize size;
  QVector<WideLayer> layers; // Bottom first. Layers whose source is gone are left out.
};
class VideoEngine : public QObject {
  Q_OBJECT
public:
  using QObject::QObject;
  ~VideoEngine() override = default;

  virtual EngineFeatures features() const { return {}; }

  // Inputs: scenes first in the engine's order, then sources sorted by name.
  virtual QVector<Input> listInputs() = 0;
  virtual void forgetInputs() = 0; // Stops watching them, as when a collection goes away.

  virtual std::unique_ptr<VideoChannel> createChannel() = 0;
  // What an output shows. live: a window is drawing it, so the input must run. With
  // viaTransition and a transition attached, the route goes through it (Preview/TAKE).
  virtual void show(VideoChannel &channel, const Assignment &route, bool live, const OutputMapping &mapping,
                    bool viaTransition) = 0;
  // The next picture for the multiviewer; null shows nothing and holds no input.
  virtual void showPreview(VideoChannel &channel, const Assignment *route) = 0;
  // Draws nothing and lets every input go. live as in show().
  virtual void clear(VideoChannel &channel, bool live = false) = 0;
  // A test pattern on the output (features().testPatterns). number is its place in the list,
  // info the line under it: title, screen and size.
  virtual void setTestPattern(VideoChannel &, TestPattern, int /*number*/, const QString & /*info*/) {}
  // The host's own transition duration, OBS's, which every TAKE then uses: -1 without one, as in
  // the laboratory and the app, where the show keeps its own.
  virtual int hostTransitionDuration() const { return -1; }
  virtual void setHostTransitionDuration(int) {}
  // The host's Program, OBS's main output, when the engine has one: its scenes are the inputs
  // that are scenes of the host's own. Changes made in the host come back as programChanged().
  virtual bool hasProgram() const { return false; }
  virtual QString programScene() const { return {}; }       // On air, as an input uuid.
  virtual bool studioMode() const { return false; }           // OBS's Studio Mode is on.
  virtual QString studioPreviewScene() const { return {}; }  // In Studio Mode.
  virtual void setProgramScene(const QString &) {}           // On air, with the host's transition.
  virtual void setStudioPreviewScene(const QString &) {}
  virtual void takeStudio() {}                                // Studio Mode: preview to Program.
  // Studio Mode refuses a new transition while one is running: a change has to wait for its end.
  virtual bool programBusy() const { return false; }
  // An input's own size in pixels, empty when unknown (a video not loaded yet).
  virtual QSize sourceSize(const QString &) const { return {}; }
  // The wide scenes (features().wideScenes): built, updated in place, or let go when absent.
  virtual void setWideScenes(const QVector<WideSceneSpec> &) {}

  // Freeze (features().freeze): the picture the channel shows now, held still under that key (an
  // output's id, or its canvas's), and shown by frozenRoute(key). False if it cannot be held.
  virtual bool freeze(VideoChannel &, const QString & /*key*/) { return false; }
  // Shows that picture instead of the route, drawn directly; behind, the route stays on air
  // (active, its videos playing) for when the picture goes.
  virtual void showFrozen(VideoChannel &, const QString & /*key*/, const Assignment & /*behind*/, bool /*live*/,
                          const OutputMapping &) {}
  // The engine lets the picture go; a transition still leaving it keeps it until its end.
  virtual void releaseFreeze(const QString &) {}
  // Transitions. Names are the ones offered to the user.
  virtual QStringList transitionNames() const = 0;
  // The host's Program transition, the one chosen in OBS: what Follow Program uses. Empty without one.
  virtual QString currentTransitionName() const { return {}; }
  // True when that transition is a cut: Diretta then shows the new route without one.
  virtual bool transitionCuts(const QString &) const { return false; }
  // Attaches a transition of that kind, starting on the route on air. False if none exists.
  virtual bool attachTransition(VideoChannel &channel, const QString &name, const Assignment &onAir) = 0;
  virtual bool hasTransition(const VideoChannel &channel) const = 0;
  virtual void releaseTransition(VideoChannel &channel) = 0;
  virtual bool startTransition(VideoChannel &channel, const Assignment &next, int durationMs) = 0;
  virtual float transitionTime(const VideoChannel &channel) const = 0; // 0 to 1; -1 without one.
  // Called while a TAKE runs: ends the transition once it has reached the end. True when ended.
  virtual bool settleTransition(VideoChannel &channel) = 0;
  // The host's list of transitions may have changed: watch the new ones.
  virtual void refreshTransitions() {}

  // Windows. A projector fills a screen, or floats without one.
  virtual Projector *createProjector(VideoChannel &channel, QScreen *screen, const QString &name) = 0;
  // Deletes a window that has stopped, once the engine no longer uses it.
  virtual void retireWindow(Projector *window) = 0;
  // onTop: over the host's main window (OBS's), under the host's dialogs and other applications.
  virtual Multiview *createMultiview(QScreen *screen, bool onTop) = 0;
  // The editor's live preview of a layout, drawn as the multiviewer draws; null without one.
  virtual MultiviewPreview *createMultiviewPreview(QWidget *) { return nullptr; }
  virtual void setMultiviewTiles(MultiviewTarget &view, const MultiviewPlan &plan) = 0;
  virtual void clearMultiview(MultiviewTarget &view) = 0;
  // The signals of what the multiviewers watch and the tallies of their sources, one letter each:
  // a change means drawing again.
  virtual QString multiviewSignals() const { return {}; }
  // Whether a VU meter has something to measure: OBS's Program, or a source with audio.
  virtual bool hasAudio(const QString &) const { return false; }

  // Network outputs (features().streams). A stream sends what the channel shows, at that size;
  // name is the source name on the network. False, with a reason, if it cannot start.
  virtual bool startStream(VideoChannel &, const QString & /*name*/, const QSize & /*size*/, QString *error)
  {
    if (error)
      *error = text("Streams.Unavailable");
    return false;
  }
  virtual void stopStream(VideoChannel &) {}

  // The engine's picture size, and its version as shown to the user.
  virtual QSize canvasSize() const = 0;
  virtual QString version() const = 0;
  // Keeps the computer awake while outputs run.
  virtual void setSleepInhibited(bool inhibited) = 0;
  // Lets everything go: after this the engine itself may shut down.
  virtual void shutdown() = 0;
Q_SIGNALS:
  // Inputs were added, removed or renamed. May come in bursts.
  void inputsChanged();
  // The host's Program or Studio preview changed, or Studio Mode was turned on or off.
  void programChanged();
  // A source's size, unknown until now (a media that was not playing), is known.
  void sourceSizesKnown();
  // One of the host's transitions was renamed: the same transition, under a new name.
  void transitionRenamed(const QString &from, const QString &to);
};
} // namespace matrix
