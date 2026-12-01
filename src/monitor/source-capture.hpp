// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
// From the MultiMonitor plugin.
// Light tiles: a scene or source drawn once into a smaller texture every few OBS frames, and that
// texture drawn by every cell, window and preview that shows it. This is also where the later
// analysis (black, freeze) will read the picture: one capture per source for everything.
//
// Rendered and drawn as libobs renders a scene item into its own texture (render_item and
// render_item_texture in obs-scene.c): same colour spaces and formats, so a light tile looks like
// the source drawn directly.
#pragma once
#include <obs.h>

#include <cstdint>

namespace matrix {

// The capture of a width x height source, at most maxHeight high (0: no limit), same aspect,
// never larger than the source, never empty for a non-empty source.
struct CaptureSize {
  unsigned width = 0, height = 0;
};
CaptureSize captureSize(unsigned width, unsigned height, unsigned maxHeight);
// Whether a capture is due on OBS frame number frame: never twice in one frame, and once every
// divisor frames (1: every frame). last is the frame it was last made on; has: one exists.
bool captureDue(unsigned long long frame, unsigned long long last, unsigned divisor, bool has);

// Graphics thread: draws a captured texture, of that colour space, in width x height at x, y,
// with the technique the current colour space needs, as OBS draws a scene item's texture.
void drawCapturedTexture(gs_texture_t *texture, gs_color_space space, int x, int y, int width, int height);

class SourceCapture {
public:
  explicit SourceCapture(obs_source_t *source); // Takes its own reference.
  ~SourceCapture();
  // Before libobs goes, whoever still holds the capture: its texture and its source.
  void release();
  SourceCapture(const SourceCapture &) = delete;
  SourceCapture &operator=(const SourceCapture &) = delete;

  // Graphics thread, inside a draw callback. Brings the texture up to date if due (every
  // divisor OBS frames, at most maxHeight high, 0: no limit) and draws it in width x height at
  // x, y. False when there is nothing to draw (the source has no picture).
  bool draw(unsigned divisor, unsigned maxHeight, int x, int y, int width, int height);

private:
  void capture(unsigned maxHeight);

  obs_source_t *source_ = nullptr;
  gs_texrender_t *texrender_ = nullptr;
  unsigned long long lastFrame_ = 0;
  unsigned lastMaxHeight_ = 0;
  uint32_t sourceWidth_ = 0, sourceHeight_ = 0;
  gs_color_space space_ = GS_CS_SRGB;
  bool has_ = false;
};

} // namespace matrix
