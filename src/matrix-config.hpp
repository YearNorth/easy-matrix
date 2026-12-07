// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#pragma once
#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QMargins>
#include <QRect>
#include <QSize>
#include <QString>
#include <QVector>
#include <array>

namespace matrix {
struct Assignment {
  QString displayId;
  QString displayName;
  QString sourceUuid;
  QString sourceName;
  bool black = false;
};
// A title of QuickOverlay, a timer of TimeManager or a cue of CuePlayer that goes on air with the
// preset's TAKE (plan, 5.6). Ticked or not: nothing ticked, nothing goes on air. It points to the item by its
// stable id, never copies it.
struct PresetContent {
  QString id;   // The item's stable id in its plugin; empty: not ticked.
  QString name; // Its name when ticked, to say what is missing.
  bool isSet() const { return !id.isEmpty(); }
  bool operator==(const PresetContent &o) const { return id == o.id && name == o.name; }
};
// The suite's other plugins as the presets see them: QuickOverlay's titles, TimeManager's timers,
// CuePlayer's cues. Every kind is handled the same way: loop over suiteContents, never assume two.
enum class SuiteContent { Title, Timer, Cue };
inline constexpr std::array<SuiteContent, 3> suiteContents{SuiteContent::Title, SuiteContent::Timer, SuiteContent::Cue};
// The plugin that has that kind: QuickOverlay, TimeManager, CuePlayer.
QString suitePluginName(SuiteContent kind);
// The key a preset saves it under: "title", "timer", "cue".
const char *contentKey(SuiteContent kind);
// One per kind, in suiteContents' order: what a preset is saved with.
using PresetContents = std::array<PresetContent, 3>;
struct SuiteItem {
  QString id;   // Stable: it stays when the item is renamed or moved.
  QString name; // What the plugin's panel shows.
  bool missing = false; // There, but it cannot go on air: a cue whose file is not there.
};
struct SuiteState {
  bool present = false; // The plugin is loaded and speaks the interface (version 1 or later).
  QVector<SuiteItem> items;
  QString ready, onAir; // Item ids; empty: none.
  const SuiteItem *item(const QString &id) const;
  // The item can go on air: the plugin is there, the item too, and nothing it needs is missing.
  bool usable(const QString &id) const;
};
// The plugin's state, from the JSON its *_state call returns (docs/INTEGRATION.md of each plugin).
SuiteState suiteStateFromJson(SuiteContent kind, const QByteArray &json);
struct Preset {
  QString name;
  QVector<Assignment> routes;
  // The OBS Program scene saved with the preset (sourceUuid, sourceName), from the Program
  // column. Empty sourceUuid: the preset leaves Program alone.
  Assignment program;
  PresetContent title; // QuickOverlay.
  PresetContent timer; // TimeManager.
  PresetContent cue;   // CuePlayer.
  PresetContent &content(SuiteContent kind);
  const PresetContent &content(SuiteContent kind) const;
  // Stable, for remote controls (docs/INTEGRATION.md): the same through a save over it and every
  // load. Made from the name (presetIdFor), so presets saved before 2.3.0, which have none, get the
  // same one at every load until it is saved.
  QString id;
};
// A preset's id from its name: a name-based UUID (version 5), always the same for the same name.
QString presetIdFor(const QString &name);
// The largest texture side the GPU backends accept. Beyond it Metal aborts the process.
constexpr int maxSurfacePixels = 16384;
// Where an output sits in a shared canvas, as the controller works it out for drawing. The
// source fills the canvas as fit says, and the output shows its own part of it.
struct CanvasPlacement {
  QSize canvas;                        // The whole canvas. Empty: the output is in no canvas.
  QRect rect;                          // This output, inside the canvas.
  QString fit = QStringLiteral("fit"); // "fit", "fill" or "stretch": the source on the whole canvas.
  QRect area;                          // Where on the output its part goes, in output pixels. Empty: all of it.
  // Edge blending: how far in from each edge of rect the picture fades out, in canvas pixels,
  // where a neighbour overlaps it. Null: no blending.
  QMargins blend;
  double blendGamma = 2.2;
  bool active() const { return !canvas.isEmpty() && !rect.isEmpty(); }
  bool operator==(const CanvasPlacement &o) const
  {
    return canvas == o.canvas && rect == o.rect && fit == o.fit && area == o.area && blend == o.blend && blendGamma == o.blendGamma;
  }
};
// How one output places its image, for LED walls and video processors. It belongs to the
// installation, not to the show, so presets do not change it. All values are in pixels.
struct OutputMapping {
  QString displayId;
  QString fit = QStringLiteral("fit"); // "fit", "fill", "stretch" or "native" (1:1, from the top left).
  QRect area;       // Active area inside the output. Empty means the whole output.
  QRect crop;       // Part of the source to show. Empty means all of it.
  QSize windowSize; // Floating window outputs only. Empty means free size.
  bool autoRestart = false; // Reopen the projector when its screen comes back. Physical screens only.
  QString label;            // The user's name for the output, such as "LED centrale". Empty: "Out N".
  CanvasPlacement canvas;   // Set by the controller from the canvases, never stored here. It replaces fit, area and crop.
  bool isDefault() const { return fit == QStringLiteral("fit") && area.isEmpty() && crop.isEmpty() && windowSize.isEmpty() && !autoRestart && label.isEmpty(); }
  bool sameAs(const OutputMapping &o) const { return fit == o.fit && area == o.area && crop == o.crop && windowSize == o.windowSize && autoRestart == o.autoRestart && label == o.label && canvas == o.canvas; }
};
// Several outputs showing one picture between them: a LED wall driven by two outputs, projectors
// side by side. It belongs to the installation, as mappings do. The canvas is the rectangle
// around its members; each member shows the part of the picture under its own rectangle.
struct CanvasMember {
  QString displayId;
  QRect rect; // In canvas pixels. Usually the output's own size, where the user placed it.
  // The active area: the part of the output's pixels that shows the canvas, as a LED processor
  // that takes 1920 × 1080 and drives panels on part of it. Empty: the whole output.
  QRect area;
};
struct Canvas {
  QString id;                          // "canvas:N", stable when renamed.
  QString name;
  QString fit = QStringLiteral("fit"); // "fit", "fill" or "stretch".
  QVector<CanvasMember> members;       // The first one leads: the others follow its route.
  // Edge blending, for projectors: where outputs overlap, each fades out across the overlap,
  // so that the two together are as bright as one. gamma: the projectors' own, 1 to 3.
  bool blend = false;
  double blendGamma = 2.2;
  QRect bounds() const;
  CanvasPlacement placement(const QString &displayId) const; // Inactive if not a member.
  bool contains(const QString &displayId) const;
};
// A scene as large as a canvas, wider than the OBS canvas if need be: layers of existing OBS
// scenes and sources, each in its own rectangle. It belongs to the show, as routes do.
struct WideLayer {
  QString sourceUuid;
  QString sourceName;                  // As last seen: says what is missing if the source goes.
  QRect rect;                          // In the canvas, its top left corner at 0, 0.
  QString fit = QStringLiteral("fit"); // "fit", "fill" or "stretch", inside the rectangle.
  QMargins crop;                       // In the source's own pixels, as OBS's Crop, before fitting.
};
struct WideScene {
  QString id;       // "wide:N", stable when renamed.
  QString name;
  QString canvasId; // Its size is that canvas's.
  QSize size;       // The canvas size last seen: kept if the canvas goes.
  QVector<WideLayer> layers; // Bottom first.
};
// Routes name a wide scene by this, where they name an OBS source by its UUID.
QString wideRoute(const QString &wideSceneId);
bool isWideRoute(const QString &uuid);
QJsonArray wideScenesToJson(const QVector<WideScene> &scenes);
QVector<WideScene> wideScenesFromJson(const QJsonValue &value);
QJsonArray canvasesToJson(const QVector<Canvas> &canvases);
// Only valid canvases: a name, members with a size, and no output in two canvases.
QVector<Canvas> canvasesFromJson(const QJsonValue &value);
// What an output shows instead of, or over, its picture while a screen is being lined up.
// Never saved: a show always starts without them.
enum class TestPattern {
  None,
  Bars,     // Colour bars and a grey scale, over the whole output.
  Grid,     // A white grid, edges, centre and circle, over the whole output.
  Identify, // The output's number, name and size, over the picture on air.
};
struct MappedView {
  bool valid = false;
  int x = 0, y = 0, width = 0, height = 0;        // Viewport on the output.
  double left = 0, top = 0, right = 0, bottom = 0; // Part of the source shown there.
};
QJsonArray mappingsToJson(const QVector<OutputMapping> &mappings);
QVector<OutputMapping> mappingsFromJson(const QJsonValue &value);
MappedView computeView(const OutputMapping &mapping, int sourceWidth, int sourceHeight, int targetWidth, int targetHeight);
// An output's part of a canvas: what of the source it shows, and where on the output. Parts of
// neighbouring members meet exactly, with no gap and no overlap.
// The blending zones of members[index]: on each side, how far a neighbour overlaps it, in canvas
// pixels. A neighbour counts on a side when it overlaps that edge and covers at least half of
// it the other way: in a grid the corner neighbours add nothing, the ones beside it do.
QMargins blendEdges(const QVector<CanvasMember> &members, int index);
constexpr double minBlendGamma = 1.0;
constexpr double maxBlendGamma = 3.0;
// The share of light a projector gives across a blending zone, 0 at its outer edge, 1 inside:
// two of them, crossing, add up to one in light. The signal is that, corrected by gamma.
double blendWeight(double t, double gamma);
MappedView computeCanvasView(const CanvasPlacement &placement, int sourceWidth, int sourceHeight, int targetWidth, int targetHeight);
// The multiviewer's layouts, from the MultiMonitor plugin: presets of cells on a grid. Without
// an active preset the multiviewer lays itself out (outputs, canvases, OBS's Program).
enum class ViewContent {
  Output,        // An output's or a canvas's picture on air. id: the display id, or the canvas id.
  OutputPreview, // What it shows at the next TAKE. id as Output.
  ObsProgram,    // OBS's Program, as OBS outputs it.
  ObsPreview,    // OBS's Studio preview, or the scene prepared in the PGM column.
  Source,        // Any OBS scene or source, watched only. id: its UUID.
  Stats,         // The load indicators: frame rate, rendering, lost frames, CPU, GPU, outputs.
  Clock,         // The time of day on this computer, with the date.
};
struct ViewCell {
  ViewContent content = ViewContent::Source;
  QString id;   // See ViewContent.
  QString name; // Last known name, shown when it is missing.
  QRect area;   // In grid units.
  bool showName = true;
  bool showTally = true;
  bool showResolution = false;
  bool showAudio = false;  // VU meter: of OBS's Program, of what an output shows, of a source.
  bool showSignal = false; // Signal LED, and a notice when the picture is gone.
  QString key() const; // One cell per key.
  bool operator==(const ViewCell &o) const;
};
struct ViewLayout {
  static constexpr int maxSide = 12;
  int columns = 4;
  int rows = 3;
  QVector<ViewCell> cells;
  // Inside the grid and over no other cell (ignore: the index of the cell being moved).
  bool isFree(const QRect &area, int ignore = -1) const;
  QRect firstFree(const QSize &size) const; // Row by row; null when there is none.
  int indexOf(const QString &key) const;
  QSize extent() const; // The smallest grid that still holds every cell.
  bool operator==(const ViewLayout &o) const;
};
struct ViewPreset {
  QString id; // "view:N", stable when renamed.
  QString name;
  ViewLayout layout;
  bool operator==(const ViewPreset &o) const { return id == o.id && name == o.name && layout == o.layout; }
};
struct MultiviewSettings {
  QVector<ViewPreset> presets;
  QString active; // The preset on the multiviewer; empty: the automatic layout.
  const ViewPreset *activePreset() const; // Null: automatic.
  int indexOf(const QString &id) const;
  QString newId() const;
  bool isEmpty() const { return presets.isEmpty() && active.isEmpty(); }
  bool operator==(const MultiviewSettings &o) const { return presets == o.presets && active == o.active; }
};
QJsonObject multiviewToJson(const MultiviewSettings &settings);
// Invalid cells (outside the grid, overlapping, repeated) are left out.
MultiviewSettings multiviewFromJson(const QJsonValue &value);
// The same cells, rearranged: OBS's Program and Preview first and larger, canvases wide, the
// others in order. The grid keeps its columns and grows in rows as needed (up to maxSide).
ViewLayout arrangedView(const ViewLayout &layout);

struct Configuration {
  QVector<Assignment> routes;
  QVector<Preset> presets;
  QVector<OutputMapping> mappings; // Read only, from older versions: mappings now live outside the collection.
  QString viewMode = QStringLiteral("matrix");       // "matrix" or "preset"
  QString presetLayout = QStringLiteral("list");     // "list" or "grid"
  bool outputsExpanded = false;
  // Preview/TAKE: clicks prepare the next routes, TAKE puts them on air with one transition.
  bool takeMode = false;
  QString transition;          // Name of an OBS transition. Empty means a fade.
  int transitionDuration = 500; // Milliseconds.
  QVector<WideScene> wideScenes;
  MultiviewSettings multiview;
  QJsonObject toJson() const;
  // Only version 1; anything else gives the defaults. readConfiguration() says which it was.
  static Configuration fromJson(const QJsonObject &object);
};
enum class ConfigStatus {
  Missing,     // Nothing saved: a new collection.
  Loaded,
  Unsupported, // Saved by a newer version.
  Malformed,   // Not JSON, or not a configuration.
};
ConfigStatus readConfiguration(const QByteArray &json, Configuration &config);
// What the plugin writes back into a scene collection. A configuration this version cannot read
// is never lost: it goes back unchanged until the user changes something, and from then on it
// is kept aside under preservedKey, beside the new configuration.
class CollectionStore {
public:
  static constexpr const char *key = "easy-matrix";
  static constexpr const char *preservedKey = "easy-matrix-preserved";
  // The texts found in the collection; returns what the controller loads.
  Configuration load(const QByteArray &saved, const QByteArray &preserved);
  void markChanged() { changed_ = true; } // The user changed the matrix since load().
  ConfigStatus status() const { return status_; }
  struct Texts {
    QByteArray saved;
    QByteArray preserved; // Empty: no preserved key.
  };
  Texts save(const Configuration &current) const;

private:
  ConfigStatus status_ = ConfigStatus::Missing;
  QByteArray original_;
  QByteArray preserved_;
  bool changed_ = false;
};
// Floating window outputs have no physical display behind them.
constexpr int maxLabelLength = 40;
inline bool isWindowOutput(const QString &displayId) { return displayId.startsWith(QStringLiteral("window:")); }
// Network outputs (NDI) of the standalone app: sent by the engine, with no window at all.
inline bool isStreamOutput(const QString &displayId) { return displayId.startsWith(QStringLiteral("ndi:")); }
// Outputs the user adds, as opposed to physical screens.
inline bool isAddedOutput(const QString &displayId) { return isWindowOutput(displayId) || isStreamOutput(displayId); }
// Route value meaning "show whatever OBS has on Program", transitions included.
inline QString programRoute() { return QStringLiteral("program"); }
// Route value for an output's or a canvas's frozen picture (key: the output's id, or the
// canvas's). Never saved: only what an output shows while frozen.
inline QString frozenRoute(const QString &key) { return QStringLiteral("easy-matrix-frozen:") + key; }
inline bool isFrozenRoute(const QString &route) { return route.startsWith(QStringLiteral("easy-matrix-frozen:")); }
// A click on an already selected crosspoint keeps the route selected.
void selectSource(Assignment &route, const QString &uuid, const QString &name);
bool isSelected(const Assignment &route, const QString &uuid);
// What an output shows: black and "nothing assigned" are the same picture.
bool sameRoute(const Assignment &a, const Assignment &b);
constexpr int minTransitionMs = 0;
constexpr int maxTransitionMs = 20000;

struct ScreenIdentity {
  QString identity; // Manufacturer, model and serial (or name), as reported by the system.
  int x = 0;
  int y = 0;
  int boundSlot = -1; // The number this screen already has, while it stays connected.
};
struct ScreenPlace {
  QString id;
  int position = 0; // 0-based slot among screens with the same identity.
  int total = 1;
};
// Identical screens cannot be told apart, so a connected screen keeps the slot it has:
// unplugging or moving a twin changes nothing for the others. New screens take the lowest
// free slot, left to right then top to bottom. Slot 0 is the plain identity hash, so adding
// a twin does not change the id of the first.
QVector<ScreenPlace> assignScreens(const QVector<ScreenIdentity> &screens);
} // namespace matrix
