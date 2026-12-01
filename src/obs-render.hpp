// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#pragma once
// How the OBS engine feeds its windows: what a surface draws, and the multiviewer's tiles.
// Only obs-surface.cpp and the OBS adapter use these.
#include "matrix-config.hpp"
#include "monitor/audio-meter.hpp"
#include "monitor/source-capture.hpp"
#include "monitor/stats-monitor.hpp"
#include <QRectF>
#include <atomic>
#include <memory>
#include <obs.h>
#include <vector>

namespace matrix {
// A private source showing what OBS has on Program, so that a transition can use it.
constexpr const char *programSourceId = "easy_matrix_program";
void registerProgramSource();
// A private source holding still one picture of another: Freeze. It renders from (a source, a
// transition, the Program source) once, at its first frame, into a texture of width x height,
// then draws only that texture. Null from, or a picture that cannot be rendered: black.
constexpr const char *freezeSourceId = "easy_matrix_freeze";
void registerFreezeSource();
obs_source_t *createFreeze(obs_source_t *from, uint32_t width, uint32_t height); // New reference.
// Immutable snapshots keep OBS sources alive for the entire render callback.
// Replacement never holds a UI mutex while invoking libobs.
struct RenderFrame {
  obs_source_t *source = nullptr;
  bool live = false;
  bool black = false;
  bool program = false; // Render the OBS Program output instead of a source.
  // Live and not black: the source is active, as on Program, not only shown. A video set to
  // restart when it becomes active plays, and the source counts as on air for OBS.
  bool active = false;
  OutputMapping mapping;
  RenderFrame(obs_source_t *source, bool live, bool black, bool program, const OutputMapping &mapping, bool activate);
  ~RenderFrame();
  RenderFrame(const RenderFrame &) = delete;
  RenderFrame &operator=(const RenderFrame &) = delete;
};
// A test pattern, with the text sources it shows. Immutable, as RenderFrame.
struct PatternFrame {
  TestPattern kind = TestPattern::None;
  obs_source_t *number = nullptr; // Text sources, owned.
  obs_source_t *info = nullptr;
  uint32_t accent = 0;            // The output's own colour, 0xAABBGGRR.
  PatternFrame(TestPattern kind, obs_source_t *number, obs_source_t *info, uint32_t accent);
  ~PatternFrame();
  PatternFrame(const PatternFrame &) = delete;
  PatternFrame &operator=(const PatternFrame &) = delete;
};
struct RenderBus {
  std::shared_ptr<const RenderFrame> frame;
  std::shared_ptr<const PatternFrame> pattern; // Null without a test pattern.
  // activate: on air, so the source becomes active (see RenderFrame::active) rather than shown.
  void set(obs_source_t *source, bool live, bool black, bool program = false, const OutputMapping &mapping = {},
           bool activate = false);
  // References are taken here. None, or null sources, take the pattern away.
  void setPattern(TestPattern kind, obs_source_t *number, obs_source_t *info, uint32_t accent);
};
// Draws a frame into the given part of the current target, placed as its mapping says.
void drawFrame(const RenderFrame &frame, const OutputMapping &mapping, int x, int y, int width, int height);
// What a bus shows: its frame, then its test pattern. placement null: the output itself, placed
// by its own mapping. Otherwise a copy, as in the multiviewer, placed by that mapping.
void drawBus(const RenderBus &bus, const OutputMapping *placement, int x, int y, int width, int height);
// A test pattern alone, into the given part of the current target.
void drawPattern(const PatternFrame &pattern, const QRect &area, float x, float y, float width, float height);

// Whether a tile has a picture, from the MultiMonitor plugin. A frozen picture (frames that no
// longer change) needs an analysis of the picture itself, not done yet.
enum class Signal {
  Ok,
  NoSignal, // The source shows nothing: an async source (capture, NDI, media) without frames.
  Error,    // A media source in error.
  Stopped,  // A media source ended or stopped.
  Missing,  // The source is gone.
};
// One tile in the multiviewer: what is on air and, with Preview/TAKE, what comes next.
struct MultiviewCell {
  std::shared_ptr<RenderBus> program;
  std::shared_ptr<RenderBus> preview; // Null in direct mode.
  obs_source_t *programLabel = nullptr;
  obs_source_t *previewLabel = nullptr;
  bool onAir = false;
  bool pending = false;
  bool obsProgram = false; // OBS's own Program: red, as the stream.
  // In a grid: where (grid units), the next picture alone, and the tally shown or not.
  int x = 0, y = 0, w = 1, h = 1;
  bool previewOnly = false;
  bool showTally = true;
  bool previewTally = false; // A source in OBS's Studio preview: green.
  std::shared_ptr<AudioMeter> meter;   // VU meter; null: none.
  bool signalShown = false;            // The signal LED, and the notice below.
  Signal signal = Signal::Ok;
  obs_source_t *notice = nullptr;      // Owned text source, over the picture when the signal is not Ok.
  std::shared_ptr<PanelTexture> panel; // The load indicators or the clock instead of a picture.
  // Light tile: the source drawn from its shared capture, every divisor OBS frames, at most
  // maxHeight high (0: full). Null: drawn directly.
  std::shared_ptr<SourceCapture> capture;
  unsigned divisor = 1;
  unsigned maxHeight = 0;
  float aspect = 0;        // Of the picture; 0: the OBS canvas's.
  // A canvas: the picture placed on the whole canvas, and its members' parts.
  bool canvas = false;
  OutputMapping placement;
  struct Member {
    std::shared_ptr<RenderBus> bus; // For its test pattern.
    float x = 0, y = 0, width = 1, height = 1; // Share of the tile, 0 to 1.
    obs_source_t *label = nullptr;
  };
  std::vector<Member> members;
};
// Where each tile goes: rows of equal height, filled in order, as large as the window allows.
// Each entry is a picture's aspect and whether it has a preview beside it. Returns, for each, the
// top left of its first picture and the picture's size; the second picture is one slot to the right.
struct MultiviewPlace {
  float x = 0, y = 0, width = 0, height = 0, labelHeight = 0, slot = 0; // slot: from one picture to the next.
};
// A grid cell in pixels, and where its picture of that aspect goes in it, with room for the
// label under it when label is true. From the MultiMonitor plugin.
MultiviewPlace gridPlace(float width, float height, int columns, int rows, int x, int y, int w, int h, float aspect, bool label);
// The largest rectangle of that aspect centred in width x height.
QRectF fitAspect(float width, float height, float aspect);
std::vector<MultiviewPlace> layoutMultiview(const std::vector<std::pair<float, bool>> &tiles, float width, float height);
struct MultiviewLayout {
  int columns = 0, rows = 0; // A grid; 0: laid out automatically.
  bool editing = false;      // The editor: the grid and the selected cell drawn over the tiles.
  int selected = -1;
  std::vector<MultiviewCell> cells;
  MultiviewLayout() = default;
  MultiviewLayout(const MultiviewLayout &) = delete;
  MultiviewLayout &operator=(const MultiviewLayout &) = delete;
  ~MultiviewLayout();
};
// The whole multiviewer into the current target, in the given part of it.
void drawMultiview(const MultiviewLayout &layout, float x, float y, float width, float height);
} // namespace matrix
