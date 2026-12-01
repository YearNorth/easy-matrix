// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
// From the MultiMonitor plugin.
#include "monitor/source-capture.hpp"

#include <graphics/vec4.h>

#include <algorithm>

namespace matrix {

CaptureSize captureSize(unsigned width, unsigned height, unsigned maxHeight)
{
  if (!width || !height)
    return {};
  if (!maxHeight || height <= maxHeight)
    return {width, height};
  const double scale = double(maxHeight) / double(height);
  return {std::max(1u, unsigned(double(width) * scale + 0.5)), maxHeight};
}
bool captureDue(unsigned long long frame, unsigned long long last, unsigned divisor, bool has)
{
  if (!has)
    return true;
  if (frame == last)
    return false; // Another window has drawn it in this frame already.
  return frame < last || frame - last >= std::max(1u, divisor);
}

void drawCapturedTexture(gs_texture_t *texture, gs_color_space space, int x, int y, int width, int height)
{
  // As render_item_texture: the technique for the source's colour space in the current one.
  const gs_color_space current = gs_get_color_space();
  const char *technique = "Draw";
  float multiplier = 1.0f;
  switch (space) {
  case GS_CS_SRGB:
  case GS_CS_SRGB_16F:
    if (current == GS_CS_709_SCRGB) {
      technique = "DrawMultiply";
      multiplier = obs_get_video_sdr_white_level() / 80.0f;
    }
    break;
  case GS_CS_709_EXTENDED:
    if (current == GS_CS_SRGB || current == GS_CS_SRGB_16F)
      technique = "DrawTonemap";
    else if (current == GS_CS_709_SCRGB) {
      technique = "DrawMultiply";
      multiplier = obs_get_video_sdr_white_level() / 80.0f;
    }
    break;
  case GS_CS_709_SCRGB:
    if (current == GS_CS_SRGB || current == GS_CS_SRGB_16F) {
      technique = "DrawMultiplyTonemap";
      multiplier = 80.0f / obs_get_video_sdr_white_level();
    } else if (current == GS_CS_709_EXTENDED) {
      technique = "DrawMultiply";
      multiplier = 80.0f / obs_get_video_sdr_white_level();
    }
    break;
  }
  gs_effect_t *effect = obs_get_base_effect(OBS_EFFECT_DEFAULT);
  if (gs_eparam_t *param = gs_effect_get_param_by_name(effect, "multiplier"))
    gs_effect_set_float(param, multiplier);
  gs_blend_state_push();
  // The texture holds premultiplied colour, as a scene item's in normal blending.
  gs_blend_function_separate(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA, GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
  gs_matrix_push();
  gs_matrix_translate3f(float(x), float(y), 0.0f);
  while (gs_effect_loop(effect, technique))
    obs_source_draw(texture, 0, 0, uint32_t(width), uint32_t(height), false);
  gs_matrix_pop();
  gs_blend_state_pop();
}

SourceCapture::SourceCapture(obs_source_t *source) : source_(obs_source_get_ref(source)) {}

void SourceCapture::release()
{
  if (texrender_) {
    obs_enter_graphics();
    gs_texrender_destroy(texrender_);
    obs_leave_graphics();
    texrender_ = nullptr;
  }
  obs_source_release(source_);
  source_ = nullptr;
  has_ = false;
}
SourceCapture::~SourceCapture()
{
  if (texrender_) {
    // Any thread: libobs lets the graphics thread enter its own context again.
    obs_enter_graphics();
    gs_texrender_destroy(texrender_);
    obs_leave_graphics();
  }
  obs_source_release(source_);
}

void SourceCapture::capture(unsigned maxHeight)
{
  const uint32_t width = obs_source_get_width(source_);
  const uint32_t height = obs_source_get_height(source_);
  const CaptureSize size = captureSize(width, height, maxHeight);
  if (!size.width || !size.height) {
    has_ = false;
    return;
  }
  const gs_color_space current = gs_get_color_space();
  const gs_color_space space = obs_source_get_color_space(source_, 1, &current);
  const gs_color_format format = gs_get_format_from_space(space);
  if (texrender_ && gs_texrender_get_format(texrender_) != format) {
    gs_texrender_destroy(texrender_);
    texrender_ = nullptr;
  }
  if (!texrender_)
    texrender_ = gs_texrender_create(format, GS_ZS_NONE);
  if (!texrender_)
    return;
  gs_texrender_reset(texrender_);
  gs_viewport_push();
  gs_projection_push();
  gs_matrix_push();
  gs_matrix_identity();
  gs_blend_state_push();
  gs_reset_blend_state();
  if (gs_texrender_begin_with_color_space(texrender_, size.width, size.height, space)) {
    vec4 clear;
    vec4_zero(&clear);
    gs_clear(GS_CLEAR_COLOR, &clear, 0.0f, 0);
    // The whole source, scaled down by the projection.
    gs_ortho(0.0f, float(width), 0.0f, float(height), -100.0f, 100.0f);
    obs_source_video_render(source_);
    gs_texrender_end(texrender_);
    sourceWidth_ = width;
    sourceHeight_ = height;
    space_ = space;
    has_ = true;
  }
  gs_blend_state_pop();
  gs_matrix_pop();
  gs_projection_pop();
  gs_viewport_pop();
}

bool SourceCapture::draw(unsigned divisor, unsigned maxHeight, int x, int y, int width, int height)
{
  if (!source_ || obs_source_removed(source_) || width <= 0 || height <= 0)
    return false;
  const uint64_t interval = obs_get_frame_interval_ns();
  const unsigned long long frame = interval ? obs_get_video_frame_time() / interval : 0;
  // A new size limit, or a source that changed size, is captured again at once.
  const bool resized = maxHeight != lastMaxHeight_ || obs_source_get_width(source_) != sourceWidth_ ||
           obs_source_get_height(source_) != sourceHeight_;
  if (resized || captureDue(frame, lastFrame_, divisor, has_)) {
    capture(maxHeight);
    lastFrame_ = frame;
    lastMaxHeight_ = maxHeight;
  }
  gs_texture_t *texture = has_ && texrender_ ? gs_texrender_get_texture(texrender_) : nullptr;
  if (!texture)
    return false;

  drawCapturedTexture(texture, space_, x, y, width, height);
  return true;
}

} // namespace matrix
