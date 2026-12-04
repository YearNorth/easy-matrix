// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#include "render-surface.hpp"
#include "obs-render.hpp"
#include "monitor/source-capture.hpp"
#include "window-order.hpp"
#include <QGuiApplication>
#include <QShowEvent>
#include <QPlatformSurfaceEvent>
#include <QScreen>
#include <QTimer>
#include <QWindow>
#include <algorithm>
#include <cmath>
#include <graphics/vec2.h>
#include <graphics/vec4.h>
#include <vector>

namespace matrix {
RenderFrame::RenderFrame(obs_source_t *s, bool enabled, bool blank, bool followProgram, const OutputMapping &map, bool activate)
  : source(obs_source_get_ref(s)), live(enabled), black(blank), program(followProgram), active(activate && enabled && !blank),
    mapping(map)
{
  // Active also counts as shown: one or the other, never both.
  if (source && active)
    obs_source_inc_active(source);
  else if (source && live)
    obs_source_inc_showing(source);
}
RenderFrame::~RenderFrame()
{
  if (source && active)
    obs_source_dec_active(source);
  else if (source && live)
    obs_source_dec_showing(source);
  obs_source_release(source);
}
void RenderBus::set(obs_source_t *source, bool live, bool black, bool program, const OutputMapping &mapping, bool activate)
{
  const auto current = std::atomic_load(&frame);
  if (current && current->source == source && current->live == live && current->black == black &&
      current->program == program && current->mapping.sameAs(mapping) && current->active == (activate && live && !black))
    return;
  std::shared_ptr<const RenderFrame> next = std::make_shared<RenderFrame>(source, live, black, program, mapping, activate);
  std::atomic_store(&frame, std::move(next));
}
PatternFrame::PatternFrame(TestPattern k, obs_source_t *n, obs_source_t *i, uint32_t colour)
  : kind(k), number(obs_source_get_ref(n)), info(obs_source_get_ref(i)), accent(colour)
{
}
PatternFrame::~PatternFrame()
{
  obs_source_release(number);
  obs_source_release(info);
}
void RenderBus::setPattern(TestPattern kind, obs_source_t *number, obs_source_t *info, uint32_t accent)
{
  const auto current = std::atomic_load(&pattern);
  if (kind == TestPattern::None) {
    if (current)
      std::atomic_store(&pattern, std::shared_ptr<const PatternFrame>());
    return;
  }
  if (current && current->kind == kind && current->number == number && current->info == info && current->accent == accent)
    return;
  std::atomic_store(&pattern, std::shared_ptr<const PatternFrame>(std::make_shared<PatternFrame>(kind, number, info, accent)));
}

namespace {
struct ProgramSource {
  obs_source_t *source;
};
uint32_t programWidth(void *)
{
  obs_video_info info;
  return obs_get_video_info(&info) ? info.base_width : 0;
}
uint32_t programHeight(void *)
{
  obs_video_info info;
  return obs_get_video_info(&info) ? info.base_height : 0;
}
} // namespace
void registerProgramSource()
{
  static bool done = false;
  if (done)
    return;
  done = true;
  obs_source_info info{};
  info.id = programSourceId;
  info.type = OBS_SOURCE_TYPE_INPUT;
  // Hidden from the Add Source menu: only the plugin creates it, privately.
  info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW | OBS_SOURCE_SRGB | OBS_SOURCE_CAP_DISABLED;
  info.get_name = [](void *) { return "EasyMatrix Program"; };
  info.create = [](obs_data_t *, obs_source_t *source) -> void * { return new ProgramSource{source}; };
  info.destroy = [](void *data) { delete static_cast<ProgramSource *>(data); };
  info.get_width = programWidth;
  info.get_height = programHeight;
  // Never part of the main view, so this cannot draw itself into its own texture.
  info.video_render = [](void *, gs_effect_t *) { obs_render_main_texture(); };
  obs_register_source(&info);
}
namespace {
struct FreezeSource {
  obs_weak_source_t *from = nullptr; // Until the picture is taken: then let go.
  uint32_t width = 0, height = 0;
  gs_texrender_t *texrender = nullptr;
  gs_color_space space = GS_CS_SRGB;
  bool taken = false; // Graphics thread only.
};
// Graphics thread, at the first frame that draws it: one picture of what from shows now.
void takePicture(FreezeSource &f)
{
  f.taken = true;
  obs_source_t *from = f.from ? obs_weak_source_get_source(f.from) : nullptr;
  if (!from || obs_source_removed(from) || !f.width || !f.height) {
    obs_source_release(from);
    return;
  }
  const gs_color_space current = gs_get_color_space();
  f.space = obs_source_get_color_space(from, 1, &current);
  f.texrender = gs_texrender_create(gs_get_format_from_space(f.space), GS_ZS_NONE);
  if (f.texrender) {
    gs_viewport_push();
    gs_projection_push();
    gs_matrix_push();
    gs_matrix_identity();
    gs_blend_state_push();
    gs_reset_blend_state();
    if (gs_texrender_begin_with_color_space(f.texrender, f.width, f.height, f.space)) {
      vec4 clear;
      vec4_zero(&clear);
      gs_clear(GS_CLEAR_COLOR, &clear, 0.0f, 0);
      gs_ortho(0.0f, float(f.width), 0.0f, float(f.height), -100.0f, 100.0f);
      obs_source_video_render(from);
      gs_texrender_end(f.texrender);
    }
    gs_blend_state_pop();
    gs_matrix_pop();
    gs_projection_pop();
    gs_viewport_pop();
  }
  // Still referenced by its output, its transition or OBS: this is never the last reference.
  obs_source_release(from);
}
} // namespace
void registerFreezeSource()
{
  static bool done = false;
  if (done)
    return;
  done = true;
  obs_source_info info{};
  info.id = freezeSourceId;
  info.type = OBS_SOURCE_TYPE_INPUT;
  info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW | OBS_SOURCE_SRGB | OBS_SOURCE_CAP_DISABLED;
  info.get_name = [](void *) { return "EasyMatrix Freeze"; };
  info.create = [](obs_data_t *, obs_source_t *) -> void * { return new FreezeSource; };
  info.destroy = [](void *data) {
    auto *f = static_cast<FreezeSource *>(data);
    if (f->texrender) {
      obs_enter_graphics();
      gs_texrender_destroy(f->texrender);
      obs_leave_graphics();
    }
    obs_weak_source_release(f->from);
    delete f;
  };
  info.get_width = [](void *data) { return static_cast<FreezeSource *>(data)->width; };
  info.get_height = [](void *data) { return static_cast<FreezeSource *>(data)->height; };
  info.video_render = [](void *data, gs_effect_t *) {
    auto &f = *static_cast<FreezeSource *>(data);
    if (!f.taken)
      takePicture(f);
    if (gs_texture_t *texture = f.texrender ? gs_texrender_get_texture(f.texrender) : nullptr)
      drawCapturedTexture(texture, f.space, 0, 0, int(f.width), int(f.height));
  };
  obs_register_source(&info);
}
obs_source_t *createFreeze(obs_source_t *from, uint32_t width, uint32_t height)
{
  registerFreezeSource();
  obs_source_t *source = obs_source_create_private(freezeSourceId, "EasyMatrix freeze", nullptr);
  if (auto *f = source ? static_cast<FreezeSource *>(obs_obj_get_data(source)) : nullptr) {
    // Before anything draws it: it is shown only once returned.
    f->from = from ? obs_source_get_weak_source(from) : nullptr;
    f->width = width;
    f->height = height;
  }
  return source;
}
namespace {
// Edge blending: multiplies what is drawn by the fade of each zone, computed per pixel as
// blendWeight() in matrix-config.cpp does. Compiled from this text: no file to install.
const char *blendEffect = R"(
uniform float4x4 ViewProj;
uniform float2 size;
uniform float4 edges;
uniform float gamma;
struct VertData {
  float4 pos : POSITION;
  float2 uv : TEXCOORD0;
};
VertData VSDefault(VertData v)
{
  VertData o;
  o.pos = mul(float4(v.pos.xyz, 1.0), ViewProj);
  o.uv = v.uv;
  return o;
}
float fade(float distance, float width)
{
  if (width <= 0.0)
    return 1.0;
  float t = saturate(distance / width);
  float low = 0.5 * pow(2.0 * t, 2.0);
  float high = 1.0 - 0.5 * pow(2.0 - 2.0 * t, 2.0);
  return pow(lerp(low, high, step(0.5, t)), 1.0 / gamma);
}
float4 PSBlend(VertData v) : TARGET
{
  float2 p = v.uv * size;
  float w = fade(p.x, edges.x) * fade(size.x - p.x, edges.y) * fade(p.y, edges.z) * fade(size.y - p.y, edges.w);
  return float4(w, w, w, 1.0);
}
technique Draw
{
  pass
  {
    vertex_shader = VSDefault(v);
    pixel_shader = PSBlend(v);
  }
}
)";
gs_effect_t *blendShader()
{
  static gs_effect_t *effect = nullptr;
  static bool tried = false;
  if (!tried) {
    tried = true;
    char *errors = nullptr;
    effect = gs_effect_create(blendEffect, "easy-matrix-blend.effect", &errors);
    if (!effect)
      blog(LOG_WARNING, "[EasyMatrix] Edge blending unavailable: %s", errors ? errors : "unknown error");
    bfree(errors);
  }
  return effect;
}
// Over a canvas output's picture, in the output's pixels: its part of the canvas fills the
// active area (or the whole output), so the zones scale with it.
void drawBlend(const CanvasPlacement &canvas, int x, int y, int width, int height)
{
  if (canvas.blend.isNull() || canvas.rect.isEmpty())
    return;
  const QRect area = canvas.area.isEmpty() ? QRect(0, 0, width, height) : canvas.area.intersected(QRect(0, 0, width, height));
  gs_effect_t *effect = area.isEmpty() ? nullptr : blendShader();
  if (!effect)
    return;
  const float toX = float(area.width()) / float(canvas.rect.width());
  const float toY = float(area.height()) / float(canvas.rect.height());
  vec2 size;
  vec2_set(&size, float(area.width()), float(area.height()));
  vec4 edges;
  vec4_set(&edges, float(canvas.blend.left()) * toX, float(canvas.blend.right()) * toX, float(canvas.blend.top()) * toY,
           float(canvas.blend.bottom()) * toY);
  gs_effect_set_vec2(gs_effect_get_param_by_name(effect, "size"), &size);
  gs_effect_set_vec4(gs_effect_get_param_by_name(effect, "edges"), &edges);
  // A framebuffer that blends in linear light (sRGB, as on Metal) decodes the signal first: the
  // fade is then the light's, with only what the projector's gamma adds beyond sRGB's 2.2.
  const float gamma = float(canvas.blendGamma) / (gs_framebuffer_srgb_enabled() ? 2.2f : 1.0f);
  gs_effect_set_float(gs_effect_get_param_by_name(effect, "gamma"), gamma);
  gs_viewport_push();
  gs_projection_push();
  gs_matrix_push();
  gs_matrix_identity();
  gs_blend_state_push();
  gs_enable_blending(true);
  // Multiply: what is there times the fade; its alpha stays.
  gs_blend_function_separate(GS_BLEND_ZERO, GS_BLEND_SRCCOLOR, GS_BLEND_ZERO, GS_BLEND_ONE);
  gs_set_viewport(x + area.x(), y + area.y(), area.width(), area.height());
  gs_ortho(0.0f, float(area.width()), 0.0f, float(area.height()), -100.0f, 100.0f);
  while (gs_effect_loop(effect, "Draw"))
    gs_draw_sprite(nullptr, 0, uint32_t(area.width()), uint32_t(area.height()));
  gs_blend_state_pop();
  gs_matrix_pop();
  gs_projection_pop();
  gs_viewport_pop();
}
} // namespace
void drawFrame(const RenderFrame &frame, const OutputMapping &mapping, int x, int y, int width, int height)
{
  if (!frame.live || frame.black)
    return;
  if (!frame.program && (!frame.source || obs_source_removed(frame.source)))
    return;
  uint32_t sw = 0;
  uint32_t sh = 0;
  if (frame.program) {
    obs_video_info info;
    if (!obs_get_video_info(&info))
      return;
    sw = info.base_width;
    sh = info.base_height;
  } else {
    sw = obs_source_get_width(frame.source);
    sh = obs_source_get_height(frame.source);
    // A transition given a size draws in that frame, but libobs still reports the size of its
    // sources: use the frame, or a canvas output shows the wrong part of it.
    if (obs_source_get_type(frame.source) == OBS_SOURCE_TYPE_TRANSITION) {
      uint32_t tw = 0;
      uint32_t th = 0;
      obs_transition_get_size(frame.source, &tw, &th);
      if (tw && th) {
        sw = tw;
        sh = th;
      }
    }
  }
  if (!sw || !sh || width <= 0 || height <= 0)
    return;
  // In a shared canvas the output shows its own part of the picture; otherwise its mapping.
  const auto view = mapping.canvas.active() ? computeCanvasView(mapping.canvas, int(sw), int(sh), width, height)
                                            : computeView(mapping, int(sw), int(sh), width, height);
  if (!view.valid)
    return;
  gs_viewport_push();
  gs_projection_push();
  gs_matrix_push();
  gs_matrix_identity();
  gs_set_viewport(x + view.x, y + view.y, view.width, view.height);
  gs_ortho(float(view.left), float(view.right), float(view.top), float(view.bottom), -100.0f, 100.0f);
  if (frame.program)
    obs_render_main_texture(); // The same image OBS outputs, transitions included.
  else
    obs_source_video_render(frame.source);
  gs_matrix_pop();
  gs_projection_pop();
  gs_viewport_pop();
  if (mapping.canvas.active())
    drawBlend(mapping.canvas, x, y, width, height);
}

RenderSurface::RenderSurface(std::shared_ptr<RenderBus> bus, QWidget *parent, Qt::WindowFlags flags)
  : QWidget(parent, flags), bus_(std::move(bus))
{
  setAttribute(Qt::WA_DontCreateNativeAncestors);
  setAttribute(Qt::WA_NativeWindow);
  setAttribute(Qt::WA_PaintOnScreen);
  setAttribute(Qt::WA_NoSystemBackground);
  setAttribute(Qt::WA_OpaquePaintEvent);
  setAutoFillBackground(false);
  setMinimumSize(64, 36);
  // No winId() here: a widget without a parent yet would get its own top-level window,
  // which stays detached from the panel. Qt creates the native window at first show.
}
void RenderSurface::attachWindow()
{
  auto *handle = windowHandle();
  if (!handle || handle == attached_)
    return;
  attached_ = handle;
  handle->installEventFilter(this);
  connect(handle, &QWindow::screenChanged, this, [this] {
    resizeDisplay();
    if (display_)
      obs_display_update_color_space(display_);
  });
  connect(handle, &QWindow::visibleChanged, this, [this](bool visible) {
    if (display_)
      obs_display_set_enabled(display_, visible);
    if (visible)
      QTimer::singleShot(0, this, [this] { ensureDisplay(); });
  });
}
RenderSurface::~RenderSurface() { destroyDisplay(); }
bool RenderSurface::hasDisplay() const { return display_ != nullptr; }
void logSurface(bool warning, const QString &text)
{
  blog(warning ? LOG_WARNING : LOG_INFO, "[EasyMatrix] %s", text.toUtf8().constData());
}
void RenderSurface::shutdownDisplay()
{
  stopped_ = true;
  destroyDisplay();
}
void RenderSurface::suspendDisplay()
{
  stopped_ = true;
  if (!display_)
    return;
  obs_display_remove_draw_callback(display_, draw, this);
  obs_display_set_enabled(display_, false);
}
void RenderSurface::destroyDisplay()
{
  if (!display_)
    return;
  obs_display_remove_draw_callback(display_, draw, this);
  obs_display_destroy(display_);
  display_ = nullptr;
}
void RenderSurface::ensureDisplay()
{
  if (display_ || failed_ || stopped_ || !isVisible())
    return;
  attachWindow();
  if (!windowHandle() || !windowHandle()->isExposed())
    return;
  const auto pixels = (size() * devicePixelRatioF()).boundedTo(QSize(maxSurfacePixels, maxSurfacePixels));
  if (pixels.isEmpty())
    return;
  gs_init_data info{};
  info.cx = uint32_t(pixels.width());
  info.cy = uint32_t(pixels.height());
  info.format = GS_BGRA;
  info.zsformat = GS_ZS_NONE;
#ifdef _WIN32
  info.window.hwnd = reinterpret_cast<void *>(winId());
#elif defined(__APPLE__)
  info.window.view = reinterpret_cast<id>(winId());
#endif
  display_ = obs_display_create(&info, 0xFF000000);
  if (!display_) {
    failed_ = true;
    Q_EMIT displayFailed();
    return;
  }
  obs_display_add_draw_callback(display_, draw, this);
  Q_EMIT displayReady();
}
void RenderSurface::resizeDisplay()
{
  if (!display_)
    return;
  // Backing stores beyond the GPU limit abort the process on Metal, whatever the window size.
  const auto pixels = (size() * devicePixelRatioF()).boundedTo(QSize(maxSurfacePixels, maxSurfacePixels));
  obs_display_resize(display_, uint32_t(std::max(1, pixels.width())),
                     uint32_t(std::max(1, pixels.height())));
}
QPaintEngine *RenderSurface::paintEngine() const { return nullptr; }
void RenderSurface::paintEvent(QPaintEvent *) { ensureDisplay(); }
void RenderSurface::resizeEvent(QResizeEvent *event)
{
  QWidget::resizeEvent(event);
  ensureDisplay();
  resizeDisplay();
}
void RenderSurface::showEvent(QShowEvent *event)
{
  QWidget::showEvent(event);
  attachWindow();
  if (display_)
    obs_display_set_enabled(display_, true);
  QTimer::singleShot(0, this, [this] { ensureDisplay(); });
}
void RenderSurface::hideEvent(QHideEvent *event)
{
  if (display_)
    obs_display_set_enabled(display_, false);
  QWidget::hideEvent(event);
}
bool RenderSurface::event(QEvent *event)
{
  if (event->type() == QEvent::PlatformSurface &&
      static_cast<QPlatformSurfaceEvent *>(event)->surfaceEventType() ==
        QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed)
    destroyDisplay();
  if (event->type() == QEvent::DevicePixelRatioChange)
    resizeDisplay();
  if (event->type() == QEvent::WinIdChange)
    attachWindow();
  return QWidget::event(event);
}
bool RenderSurface::eventFilter(QObject *watched, QEvent *event)
{
  if (watched == windowHandle()) {
    if (event->type() == QEvent::PlatformSurface &&
        static_cast<QPlatformSurfaceEvent *>(event)->surfaceEventType() ==
          QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed)
      destroyDisplay();
    else if (event->type() == QEvent::Expose)
      QTimer::singleShot(0, this, [this] { ensureDisplay(); });
  }
  return QWidget::eventFilter(watched, event);
}
void RenderSurface::draw(void *data, uint32_t width, uint32_t height)
{
  static_cast<RenderSurface *>(data)->render(width, height);
}
void RenderSurface::render(uint32_t width, uint32_t height)
{
  drawBus(*bus_, nullptr, 0, 0, int(width), int(height));
}

MultiviewLayout::~MultiviewLayout()
{
  for (auto &cell : cells) {
    obs_source_release(cell.programLabel);
    obs_source_release(cell.previewLabel);
    for (auto &m : cell.members)
      obs_source_release(m.label);
    obs_source_release(cell.notice);
  }
}
Multiview::Multiview(QScreen *screen, QWidget *above)
  : Projector(std::make_shared<RenderBus>(), screen, QStringLiteral("Multiview")), above_(above)
{
  setWindowTitle(QStringLiteral("EasyMatrix — Multiview"));
  if (!screen)
    resize(960, 540);
  if (!above_ || !above_->windowHandle())
    return;
  // Windows: an owned window. The system keeps it over its owner, OBS's main window, and under
  // the windows OBS opens afterwards (its dialogs); Qt sets the owner every time it is shown.
  windowHandle()->setTransientParent(above_->windowHandle());
  // macOS has no owned windows: on OBS's screen a child of OBS's main window (it moves with it),
  // elsewhere put back over it whenever that window comes in front (window-order.hpp).
  keeper_ = std::make_unique<windoworder::KeepAbove>(windowHandle(), above_->windowHandle());
}
void Multiview::showEvent(QShowEvent *event)
{
  Projector::showEvent(event);
  QTimer::singleShot(0, this, &Multiview::stayAbove); // Once the native window is shown.
}
void Multiview::stayAbove()
{
  if (!above_)
    return;
  windoworder::placeAbove(windowHandle(), above_->windowHandle());
  if (keeper_)
    keeper_->update();
}
MultiviewPreview::MultiviewPreview(QWidget *parent) : RenderSurface(std::make_shared<RenderBus>(), parent)
{
  setObjectName("multiviewPreview");
  setMinimumSize(320, 180);
  setFocusPolicy(Qt::StrongFocus);
}
Multiview::~Multiview()
{
  // The draw callback calls render(), which uses this class: stop it while it still exists.
  shutdownDisplay();
}
namespace {
void fillRect(float x, float y, float width, float height, uint32_t abgr)
{
  if (width <= 0 || height <= 0)
    return;
  gs_effect_t *solid = obs_get_base_effect(OBS_EFFECT_SOLID);
  gs_eparam_t *color = gs_effect_get_param_by_name(solid, "color");
  vec4 value;
  vec4_from_rgba(&value, abgr);
  gs_effect_set_vec4(color, &value);
  gs_matrix_push();
  gs_matrix_translate3f(x, y, 0.0f);
  while (gs_effect_loop(solid, "Solid"))
    gs_draw_sprite(nullptr, 0, uint32_t(width), uint32_t(height));
  gs_matrix_pop();
}
void frameRect(float x, float y, float width, float height, float line, uint32_t abgr)
{
  fillRect(x, y, width, line, abgr);
  fillRect(x, y + height - line, width, line, abgr);
  fillRect(x, y, line, height, abgr);
  fillRect(x + width - line, y, line, height, abgr);
}
void drawLabel(obs_source_t *label, float x, float y, float width, float height)
{
  if (!label)
    return;
  const float lw = float(obs_source_get_width(label));
  const float lh = float(obs_source_get_height(label));
  if (lw <= 0 || lh <= 0)
    return;
  const float scale = std::min(height / lh, width / lw);
  gs_matrix_push();
  gs_matrix_translate3f(x + (width - lw * scale) / 2.0f, y + (height - lh * scale) / 2.0f, 0.0f);
  gs_matrix_scale3f(scale, scale, 1.0f);
  obs_source_video_render(label);
  gs_matrix_pop();
}
// Lines from point to point, one pixel wide, through the immediate-mode vertex buffer.
void drawLines(const std::vector<vec2> &points, gs_draw_mode mode, uint32_t abgr)
{
  if (points.size() < 2)
    return;
  gs_effect_t *solid = obs_get_base_effect(OBS_EFFECT_SOLID);
  vec4 value;
  vec4_from_rgba(&value, abgr);
  gs_effect_set_vec4(gs_effect_get_param_by_name(solid, "color"), &value);
  while (gs_effect_loop(solid, "Solid")) {
    gs_render_start(true);
    for (const auto &p : points)
      gs_vertex2f(p.x, p.y);
    gs_render_stop(mode);
  }
}
vec2 point(float x, float y)
{
  vec2 p;
  vec2_set(&p, x, y);
  return p;
}
// The number, large, and the line under it, on a dark plate in the middle.
void drawIdentity(const PatternFrame &pattern, float x, float y, float width, float height, float share)
{
  const float plateWidth = width * share;
  const float plateHeight = height * share * 0.8f;
  const float px = x + (width - plateWidth) / 2.0f;
  const float py = y + (height - plateHeight) / 2.0f;
  fillRect(std::round(px), std::round(py), std::round(plateWidth), std::round(plateHeight), 0xD0000000);
  frameRect(std::round(px), std::round(py), std::round(plateWidth), std::round(plateHeight),
            std::max(2.0f, std::round(plateHeight / 60.0f)), pattern.accent);
  const float margin = plateHeight * 0.06f;
  drawLabel(pattern.number, px + margin, py + margin, plateWidth - 2 * margin, plateHeight * 0.66f - margin);
  drawLabel(pattern.info, px + margin, py + plateHeight * 0.70f, plateWidth - 2 * margin, plateHeight * 0.22f);
}
void drawBars(float x, float y, float width, float height)
{
  // 75% colour bars over two thirds, then a grey scale in eleven steps from black to white.
  static const uint32_t bars[] = {0xFFBFBFBF, 0xFF00BFBF, 0xFFBFBF00, 0xFF00BF00, 0xFFBF00BF, 0xFF0000BF, 0xFFBF0000};
  const float barsHeight = std::round(height * 2.0f / 3.0f);
  for (int i = 0; i < 7; ++i) {
    const float left = std::round(x + width * float(i) / 7.0f);
    const float right = std::round(x + width * float(i + 1) / 7.0f);
    fillRect(left, y, right - left, barsHeight, bars[i]);
  }
  for (int i = 0; i < 11; ++i) {
    const uint32_t grey = uint32_t(std::lround(255.0 * i / 10.0));
    const float left = std::round(x + width * float(i) / 11.0f);
    const float right = std::round(x + width * float(i + 1) / 11.0f);
    fillRect(left, y + barsHeight, right - left, height - barsHeight, 0xFF000000 | grey << 16 | grey << 8 | grey);
  }
}
void drawGrid(const QRect &area, uint32_t accent, float x, float y, float width, float height)
{
  constexpr uint32_t white = 0xFFFFFFFF;
  fillRect(x, y, width, height, 0xFF000000);
  // Square cells from the centre outwards, so that the centre lines are always there.
  const float line = std::max(1.0f, std::round(std::min(width, height) / 1080.0f));
  const float cell = std::max(8.0f, std::round(height / 10.0f));
  const float cx = std::round(x + width / 2.0f);
  const float cy = std::round(y + height / 2.0f);
  for (float k = cell; cx - k > x || cx + k < x + width; k += cell) {
    fillRect(cx - k, y, line, height, 0xFF808080);
    fillRect(cx + k, y, line, height, 0xFF808080);
  }
  for (float k = cell; cy - k > y || cy + k < y + height; k += cell) {
    fillRect(x, cy - k, width, line, 0xFF808080);
    fillRect(x, cy + k, width, line, 0xFF808080);
  }
  // Diagonals and a circle: keystone and aspect ratio show at a glance.
  drawLines({point(x, y), point(x + width, y + height), point(x + width, y), point(x, y + height)}, GS_LINES, 0xFF808080);
  std::vector<vec2> circle;
  const float radius = std::min(width, height) * 0.45f;
  for (int i = 0; i <= 128; ++i) {
    const float a = float(i) * 6.2831853f / 128.0f;
    circle.push_back(point(cx + radius * std::cos(a), cy + radius * std::sin(a)));
  }
  drawLines(circle, GS_LINESTRIP, white);
  // The centre lines in the output's colour, and the very first and last pixels in white.
  fillRect(cx - line, y, 2 * line, height, accent);
  fillRect(x, cy - line, width, 2 * line, accent);
  frameRect(x, y, width, height, line, white);
  if (!area.isEmpty())
    frameRect(x + float(area.x()), y + float(area.y()), float(area.width()), float(area.height()), 2 * line, 0xFF0B8BE0);
}
// The multiviewer's indicators, from the MultiMonitor plugin. Audio meter scale as the OBS
// mixer: green up to -20 dBFS, yellow up to -9, red above.
constexpr float meterFloorDb = -60.0f;
constexpr float meterYellowDb = -20.0f;
constexpr float meterRedDb = -9.0f;
float meterFraction(float db)
{
  if (!(db > meterFloorDb)) // NaN and -inf (silence) too.
    return 0.0f;
  return std::min(1.0f, (db - meterFloorDb) / -meterFloorDb);
}
// The bars of a meter with 1 or 2 channels, along the right edge of the picture.
std::vector<QRectF> meterBars(const QRectF &image, int channels)
{
  std::vector<QRectF> bars;
  channels = std::clamp(channels, 1, 2);
  const float width = std::clamp(float(image.width()) * 0.018f, 4.0f, 14.0f);
  const float gap = std::max(2.0f, width / 3.0f);
  const float margin = std::max(3.0f, float(image.height()) * 0.03f);
  const float height = float(image.height()) - 2 * margin;
  if (height < 8 || image.width() < 4 * (width + gap))
    return bars;
  float x = float(image.right()) - margin - float(channels) * width - float(channels - 1) * gap;
  for (int c = 0; c < channels; ++c) {
    bars.emplace_back(x, image.y() + margin, width, height);
    x += width + gap;
  }
  return bars;
}
// The signal LED, in the top left corner of the picture.
QRectF signalLed(const QRectF &image)
{
  const float side = std::clamp(float(image.height()) * 0.045f, 6.0f, 18.0f);
  const float margin = std::max(3.0f, float(image.height()) * 0.03f);
  if (image.width() < 3 * side || image.height() < 3 * side)
    return {};
  return {image.x() + margin, image.y() + margin, side, side};
}
void fillRectF(const QRectF &r, uint32_t abgr)
{
  fillRect(float(r.x()), float(r.y()), float(r.width()), float(r.height()), abgr);
}
// One bar: green, yellow and red parts up to the level, and the held peak as a line.
void drawBar(const QRectF &bar, float level, float hold)
{
  constexpr uint32_t meterBack = 0xB0000000, meterGreen = 0xFF3CAE2F, meterYellow = 0xFF0FB8E8;
  constexpr uint32_t meterRed = 0xFF3A39E0, meterHold = 0xFFE0E0E0;
  const float x = float(bar.x()), w = float(bar.width()), h = float(bar.height());
  fillRect(x, float(bar.y()), w, h, meterBack);
  const float filled = h * meterFraction(level);
  const float bottom = float(bar.y()) + h;
  const float yellowAt = h * meterFraction(meterYellowDb);
  const float redAt = h * meterFraction(meterRedDb);
  fillRect(x, bottom - std::min(filled, yellowAt), w, std::min(filled, yellowAt), meterGreen);
  if (filled > yellowAt)
    fillRect(x, bottom - std::min(filled, redAt), w, std::min(filled, redAt) - yellowAt, meterYellow);
  if (filled > redAt)
    fillRect(x, bottom - filled, w, filled - redAt, meterRed);
  const float held = h * meterFraction(hold);
  if (held > 0) {
    const uint32_t colour = hold > meterRedDb ? meterRed : hold > meterYellowDb ? meterYellow : meterHold;
    fillRect(x, bottom - held, w, std::max(1.0f, h / 120.0f), colour);
  }
}
void drawMeter(const AudioMeter &meter, const QRectF &image)
{
  const auto levels = meter.levels();
  // Without audio arriving the two bars stay, empty: the meter is there, the source is silent.
  const auto bars = meterBars(image, levels.channels ? levels.channels : 2);
  for (size_t c = 0; c < bars.size(); ++c) {
    const bool live = int(c) < levels.channels;
    drawBar(bars[c], live ? levels.level[c] : meterFloorDb, live ? levels.hold[c] : meterFloorDb);
  }
}
void drawSignal(const MultiviewCell &cell, const QRectF &image)
{
  if (cell.signal != Signal::Ok) {
    // The picture is gone or stale: dimmed, with what is wrong in the middle.
    fillRectF(image, 0xC0000000);
    if (cell.notice) {
      const float plateHeight = std::clamp(float(image.height()) * 0.16f, 14.0f, 64.0f);
      const float plateWidth = std::min(float(image.width()) * 0.8f, plateHeight * 7.0f);
      const float px = float(image.x()) + (float(image.width()) - plateWidth) / 2.0f;
      const float py = float(image.y()) + (float(image.height()) - plateHeight) / 2.0f;
      fillRect(px, py, plateWidth, plateHeight, 0xE03A39E0);
      const float pad = plateHeight * 0.18f;
      drawLabel(cell.notice, px + pad, py + pad, plateWidth - 2 * pad, plateHeight - 2 * pad);
    }
  }
  const QRectF led = signalLed(image);
  if (led.width() > 0)
    fillRectF(led, cell.signal == Signal::Ok ? 0xFF3CAE2F : 0xFF3A39E0);
}
// A panel texture (load indicators, clock), whole and centred. Its values are exact colours: no
// sRGB conversion on the way out, as for the test patterns.
void drawPanel(const PanelTexture &panel, float x, float y, float width, float height)
{
  gs_texture_t *texture = panel.texture();
  if (!texture)
    return;
  const float scale = std::min(width / float(PanelTexture::width), height / float(PanelTexture::height));
  const float w = float(PanelTexture::width) * scale;
  const float h = float(PanelTexture::height) * scale;
  const bool srgb = gs_framebuffer_srgb_enabled();
  gs_enable_framebuffer_srgb(false);
  gs_effect_t *effect = obs_get_base_effect(OBS_EFFECT_DEFAULT);
  gs_effect_set_texture(gs_effect_get_param_by_name(effect, "image"), texture);
  gs_matrix_push();
  gs_matrix_translate3f(x + (width - w) / 2.0f, y + (height - h) / 2.0f, 0.0f);
  while (gs_effect_loop(effect, "Draw"))
    gs_draw_sprite(texture, 0, uint32_t(w), uint32_t(h));
  gs_matrix_pop();
  gs_enable_framebuffer_srgb(srgb);
}
// Colours in libobs order, 0xAABBGGRR.
constexpr uint32_t tileBackground = 0xFF141414;
constexpr uint32_t idleBorder = 0xFF505050;
constexpr uint32_t programBorder = 0xFF2A2AD8; // Red.
constexpr uint32_t previewBorder = 0xFF31A225; // Green, as text-success.
constexpr uint32_t pendingBorder = 0xFF0B8BE0; // Orange: something is waiting for TAKE.
} // namespace
std::vector<MultiviewPlace> layoutMultiview(const std::vector<std::pair<float, bool>> &tiles, float width, float height)
{
  constexpr float gap = 4.0f;
  const auto labelFor = [](float h) { return std::clamp(h * 0.1f, 12.0f, 30.0f); };
  // Rows of pictures this high, filled in order: how many rows, and whether every row fits.
  const auto rowsFor = [&](float h, std::vector<int> *breaks) {
    float used = 0;
    int rows = tiles.empty() ? 0 : 1;
    for (size_t i = 0; i < tiles.size(); ++i) {
      const float w = (h * tiles[i].first + 2 * gap) * (tiles[i].second ? 2.0f : 1.0f);
      if (w > width)
        return -1; // Too high for this tile even alone.
      if (used > 0 && used + w > width) {
        ++rows;
        used = 0;
        if (breaks)
          breaks->push_back(int(i));
      }
      used += w;
    }
    return rows;
  };
  const auto fits = [&](float h) {
    const int rows = rowsFor(h, nullptr);
    return rows >= 0 && float(rows) * (h + labelFor(h) + 2 * gap) <= height;
  };
  std::vector<MultiviewPlace> places(tiles.size());
  if (tiles.empty() || width < 16 || height < 16)
    return places;
  float low = 0, high = height;
  for (int i = 0; i < 40; ++i) {
    const float mid = (low + high) / 2;
    (fits(mid) ? low : high) = mid;
  }
  const float h = std::floor(low);
  if (h < 8)
    return places;
  std::vector<int> breaks;
  const int rows = rowsFor(h, &breaks);
  breaks.push_back(int(tiles.size()));
  const float label = labelFor(h);
  const float rowHeight = h + label + 2 * gap;
  float y = std::round((height - rowHeight * float(rows)) / 2.0f);
  size_t first = 0;
  for (int end : breaks) {
    // Each row centred on its own.
    float rowWidth = 0;
    for (size_t i = first; i < size_t(end); ++i)
      rowWidth += (h * tiles[i].first + 2 * gap) * (tiles[i].second ? 2.0f : 1.0f);
    float x = std::round((width - rowWidth) / 2.0f);
    for (size_t i = first; i < size_t(end); ++i) {
      const float w = std::floor(h * tiles[i].first);
      places[i] = {x + gap, y + gap, w, h, label, w + 2 * gap};
      x += (h * tiles[i].first + 2 * gap) * (tiles[i].second ? 2.0f : 1.0f);
    }
    y += rowHeight;
    first = size_t(end);
  }
  return places;
}
MultiviewPlace gridPlace(float width, float height, int columns, int rows, int x, int y, int w, int h, float aspect, bool label)
{
  constexpr float gap = 4.0f;
  MultiviewPlace place;
  if (columns <= 0 || rows <= 0 || aspect <= 0)
    return place;
  const float unitWidth = width / float(columns), unitHeight = height / float(rows);
  const QRectF cell(unitWidth * float(x), unitHeight * float(y), unitWidth * float(w), unitHeight * float(h));
  const float labelHeight = label ? std::clamp(float(cell.height()) * 0.1f, 12.0f, 30.0f) : 0.0f;
  const float roomWidth = float(cell.width()) - 2 * gap;
  const float roomHeight = float(cell.height()) - 2 * gap - labelHeight;
  if (roomWidth < 8 || roomHeight < 8)
    return place;
  const float pictureWidth = std::min(roomWidth, roomHeight * aspect);
  const float pictureHeight = pictureWidth / aspect;
  place.x = std::round(float(cell.x()) + (float(cell.width()) - pictureWidth) / 2.0f);
  place.y = std::round(float(cell.y()) + gap + (roomHeight - pictureHeight) / 2.0f);
  place.width = std::floor(pictureWidth);
  place.height = std::floor(pictureHeight);
  place.labelHeight = labelHeight;
  place.slot = place.width;
  return place;
}
QRectF fitAspect(float width, float height, float aspect)
{
  if (width <= 0 || height <= 0 || aspect <= 0)
    return {};
  float w = width, h = width / aspect;
  if (h > height) {
    h = height;
    w = height * aspect;
  }
  return {(width - w) / 2.0f, (height - h) / 2.0f, w, h};
}
void Multiview::render(uint32_t width, uint32_t height)
{
  if (const auto shown = tiles())
    drawMultiview(*shown, 0, 0, float(width), float(height));
}
MultiviewPreview::~MultiviewPreview()
{
  // The draw callback calls render(), which uses this class: stop it while it still exists.
  shutdownDisplay();
}
void MultiviewPreview::render(uint32_t width, uint32_t height)
{
  const auto shown = tiles();
  if (!shown)
    return;
  const QRectF place = fitAspect(float(width), float(height), aspect_);
  // The multiviewer's own background, so that its edges show in the dialog.
  fillRect(float(place.x()), float(place.y()), float(place.width()), float(place.height()), 0xFF0A0A0A);
  drawMultiview(*shown, float(place.x()), float(place.y()), float(place.width()), float(place.height()));
}
void drawMultiview(const MultiviewLayout &tiles, float left, float top, float width, float height)
{
  const auto *layout = &tiles;
  if (width < 1 || height < 1)
    return;
  const bool grid = layout->columns > 0 && layout->rows > 0;
  constexpr uint32_t gridLine = 0xFF4E423F; // The panel's line colour, #3f424e.
  if (grid && layout->editing) {
    // The grid under the cells, one pixel wide.
    for (int c = 0; c <= layout->columns; ++c)
      fillRect(std::min(left + width - 1, left + width * float(c) / float(layout->columns)), top, 1, height, gridLine);
    for (int r = 0; r <= layout->rows; ++r)
      fillRect(left, std::min(top + height - 1, top + height * float(r) / float(layout->rows)), width, 1, gridLine);
  }
  if (layout->cells.empty())
    return;
  obs_video_info video{};
  const float obsAspect = obs_get_video_info(&video) && video.base_height
    ? float(video.base_width) / float(video.base_height) : 16.0f / 9.0f;
  std::vector<MultiviewPlace> places;
  if (grid) {
    for (const auto &cell : layout->cells)
      places.push_back(gridPlace(width, height, layout->columns, layout->rows, cell.x, cell.y, cell.w, cell.h,
                                 cell.aspect > 0 ? cell.aspect : obsAspect, cell.programLabel != nullptr));
  } else {
    std::vector<std::pair<float, bool>> shapes;
    for (const auto &cell : layout->cells)
      shapes.emplace_back(cell.aspect > 0 ? cell.aspect : obsAspect, cell.preview != nullptr);
    places = layoutMultiview(shapes, width, height);
  }
  const OutputMapping whole; // The full picture, whatever the output's own mapping.
  for (size_t i = 0; i < layout->cells.size(); ++i) {
    const auto &cell = layout->cells[i];
    const auto &place = places[i];
    if (place.width < 8 || place.height < 8)
      continue;
    const bool pairs = !grid && cell.preview != nullptr;
    for (int t = 0; t < (pairs ? 2 : 1); ++t) {
      // The preview first, on the left, as in a vision mixer's multiviewer. In a grid a cell
      // shows one picture: the preview alone when it is a preview cell.
      const bool preview = pairs ? t == 0 : cell.previewOnly;
      const auto &bus = pairs && preview ? cell.preview : cell.program;
      const float x = left + place.x + place.slot * float(t);
      const float y = top + place.y;
      const float w = place.width;
      const float h = place.height;
      fillRect(x, y, w, h, tileBackground);
      if (cell.panel) {
        drawPanel(*cell.panel, x, y, w, h);
      } else if (cell.capture && !(pairs && preview)) {
        cell.capture->draw(cell.divisor, cell.maxHeight, int(x), int(y), int(w), int(h));
      } else if (bus && cell.canvas) {
        // The whole canvas picture once, then each member's part: its divider, name and pattern.
        if (const auto frame = std::atomic_load(&bus->frame))
          drawFrame(*frame, cell.placement, int(x), int(y), int(w), int(h));
        for (const auto &m : cell.members) {
          const float mx = std::round(x + m.x * w), my = std::round(y + m.y * h);
          const float mw = std::round(m.width * w), mh = std::round(m.height * h);
          if (!preview && m.bus)
            if (const auto pattern = std::atomic_load(&m.bus->pattern))
              drawPattern(*pattern, QRect(), mx, my, mw, mh);
          frameRect(mx, my, mw, mh, 1.0f, 0x90E0E0E0);
          const float labelHeight = std::clamp(mh * 0.09f, 10.0f, 22.0f);
          // Above the tile's own border, which is drawn last.
          const float inset = 5.0f;
          fillRect(mx + inset, my + mh - labelHeight - inset, std::min(mw - 2 * inset, labelHeight * 8), labelHeight, 0xB0000000);
          drawLabel(m.label, mx + inset + 2, my + mh - labelHeight - inset + 1, std::min(mw - 2 * inset - 4, labelHeight * 8 - 4), labelHeight - 2);
        }
      } else if (bus) {
        drawBus(*bus, &whole, int(x), int(y), int(w), int(h));
      }
      if (!preview && (cell.signalShown || cell.meter)) {
        gs_blend_state_push();
        gs_enable_blending(true);
        gs_blend_function(GS_BLEND_SRCALPHA, GS_BLEND_INVSRCALPHA);
        if (cell.signalShown)
          drawSignal(cell, QRectF(x, y, w, h));
        if (cell.meter)
          drawMeter(*cell.meter, QRectF(x, y, w, h));
        gs_blend_state_pop();
      }
      uint32_t border = idleBorder;
      if (!cell.showTally)
        border = idleBorder;
      else if (preview)
        border = cell.pending ? pendingBorder : previewBorder;
      else if (cell.previewTally && !cell.onAir)
        border = previewBorder;
      else if (cell.onAir || cell.obsProgram)
        border = programBorder;
      frameRect(x, y, w, h, border != idleBorder ? 3.0f : 1.0f, border);
      if (place.labelHeight > 4)
        drawLabel(pairs && preview ? cell.previewLabel : cell.programLabel, x, y + h + 2, w, place.labelHeight - 4);
    }
  }
  if (grid && layout->editing && layout->selected >= 0 && layout->selected < int(layout->cells.size())) {
    const auto &cell = layout->cells[size_t(layout->selected)];
    const float unitWidth = width / float(layout->columns), unitHeight = height / float(layout->rows);
    const float cx = left + unitWidth * float(cell.x), cy = top + unitHeight * float(cell.y);
    const float cw = unitWidth * float(cell.w), ch = unitHeight * float(cell.h);
    frameRect(cx + 1, cy + 1, cw - 2, ch - 2, 2.0f, 0xFFFFFFFF);
    fillRect(cx + cw - 11, cy + ch - 11, 10, 10, 0xFFFFFFFF);
  }
}
void drawPattern(const PatternFrame &pattern, const QRect &area, float x, float y, float width, float height)
{
  if (width <= 0 || height <= 0 || pattern.kind == TestPattern::None)
    return;
  // Pattern values are exact code values (75% bars are 191): no sRGB conversion on the way out,
  // which some backends, as Metal, apply by default.
  const bool srgb = gs_framebuffer_srgb_enabled();
  gs_enable_framebuffer_srgb(false);
  gs_blend_state_push();
  gs_enable_blending(true);
  gs_blend_function(GS_BLEND_SRCALPHA, GS_BLEND_INVSRCALPHA);
  switch (pattern.kind) {
  case TestPattern::Bars:
    drawBars(x, y, width, height);
    drawIdentity(pattern, x, y, width, height, 0.3f);
    break;
  case TestPattern::Grid:
    drawGrid(area, pattern.accent, x, y, width, height);
    drawIdentity(pattern, x, y, width, height, 0.25f);
    break;
  case TestPattern::Identify:
    // Over the picture: a border in the output's colour shows where the screen ends.
    frameRect(x, y, width, height, std::max(4.0f, std::round(std::min(width, height) / 90.0f)), pattern.accent);
    drawIdentity(pattern, x, y, width, height, 0.5f);
    break;
  case TestPattern::None:
    break;
  }
  gs_blend_state_pop();
  gs_enable_framebuffer_srgb(srgb);
}
void drawBus(const RenderBus &bus, const OutputMapping *placement, int x, int y, int width, int height)
{
  const auto frame = std::atomic_load(&bus.frame);
  const auto pattern = std::atomic_load(&bus.pattern);
  // Bars and grid cover the whole output: the picture under them is not drawn at all.
  const bool covered = pattern && pattern->kind != TestPattern::Identify;
  if (frame && !covered)
    drawFrame(*frame, placement ? *placement : frame->mapping, x, y, width, height);
  // The active area is in the output's pixels: a multiviewer tile is a scaled copy.
  if (pattern)
    drawPattern(*pattern, frame && !placement ? (frame->mapping.canvas.active() ? frame->mapping.canvas.area : frame->mapping.area) : QRect(),
                float(x), float(y), float(width), float(height));
}
} // namespace matrix
