// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
// From the MultiMonitor plugin.
#include "monitor/stats-monitor.hpp"
#include "text.hpp"

#include <obs-frontend-api.h>
#include <util/platform.h>

#include <QFont>
#include <QPainter>

#include <algorithm>

namespace matrix {

namespace {
QColor levelColour(Level level)
{
  switch (level) {
  case Level::Ok:
    return QColor(0x2F, 0xAE, 0x3C);
  case Level::Warning:
    return QColor(0xE8, 0x93, 0x0F);
  case Level::Alarm:
    return QColor(0xE0, 0x39, 0x3A);
  case Level::Unknown:
    break;
  }
  return QColor(0x6E, 0x71, 0x80);
}

QString percent(double value, int decimals = 1)
{
  return QStringLiteral("%1%").arg(value, 0, 'f', decimals);
}

QString counterText(const CounterReport &c)
{
  const double share = c.total ? 100.0 * double(c.count) / double(c.total) : 0.0;
  return QStringLiteral("%1 (%2)").arg(c.count).arg(percent(share));
}

QString bytes(uint64_t value)
{
  const double mb = double(value) / (1024.0 * 1024.0);
  return mb >= 1024.0 ? QStringLiteral("%1 GB").arg(mb / 1024.0, 0, 'f', 1)
          : QStringLiteral("%1 MB").arg(mb, 0, 'f', 0);
}

// The outputs OBS's interface knows, by what they are rather than by their internal names.
QString outputTitle(const std::string &id)
{
  if (id == "streaming")
    return text("Stats.Streaming");
  if (id == "recording")
    return text("Stats.Recording");
  if (id == "replay")
    return text("Stats.Replay");
  if (id == "virtualcam")
    return text("Stats.VirtualCam");
  return QString::fromStdString(id);
}

std::string outputId(obs_output_t *output)
{
  struct Known {
    obs_output_t *(*get)();
    const char *id;
  };
  static const Known known[] = {{obs_frontend_get_streaming_output, "streaming"},
              {obs_frontend_get_recording_output, "recording"},
              {obs_frontend_get_replay_buffer_output, "replay"},
              {obs_frontend_get_virtualcam_output, "virtualcam"}};
  for (const auto &k : known) {
    obs_output_t *candidate = k.get();
    const bool same = candidate == output;
    obs_output_release(candidate);
    if (same)
      return k.id;
  }
  const char *name = obs_output_get_name(output);
  return name ? name : "output";
}
} // namespace

PanelTexture::PanelTexture()
{
  obs_enter_graphics();
  texture_ = gs_texture_create(width, height, GS_BGRA, 1, nullptr, GS_DYNAMIC);
  obs_leave_graphics();
}

PanelTexture::~PanelTexture()
{
  obs_enter_graphics();
  gs_texture_destroy(texture_);
  obs_leave_graphics();
}

void PanelTexture::upload(const QImage &image)
{
  if (!texture_ || image.width() != width || image.height() != height)
    return;
  // Inside the graphics context: the renderer never sees a texture half written.
  obs_enter_graphics();
  gs_texture_set_image(texture_, image.constBits(), uint32_t(image.bytesPerLine()), false);
  obs_leave_graphics();
}

StatsMonitor::StatsMonitor()
{
  timer_.setInterval(1000);
  connect(&timer_, &QTimer::timeout, this, &StatsMonitor::sample);
}

StatsMonitor::~StatsMonitor()
{
  shutdown();
}

std::shared_ptr<PanelTexture> StatsMonitor::panel()
{
  if (shutDown_)
    return nullptr;
  if (!panel_) {
    panel_ = std::make_shared<PanelTexture>();
    cpu_ = os_cpu_usage_info_start();
    sample(); // Something to show at once.
    timer_.start();
  }
  return panel_;
}

void StatsMonitor::sample()
{
  if (shutDown_)
    return;
  LoadSample s;
  s.timeNs = os_gettime_ns();
  s.fps = obs_get_active_fps();
  obs_video_info video{};
  if (obs_get_video_info(&video) && video.fps_den)
    s.targetFps = double(video.fps_num) / double(video.fps_den);
  s.frameTimeNs = obs_get_average_frame_time_ns();
  s.intervalNs = obs_get_frame_interval_ns();
  s.lagged = obs_get_lagged_frames();
  s.rendered = obs_get_total_frames();
  if (video_t *output = obs_get_video()) {
    s.skipped = video_output_get_skipped_frames(output);
    s.encoded = video_output_get_total_frames(output);
  }
  s.cpu = cpu_ ? os_cpu_usage_info_query(cpu_) : -1;
  s.gpu = gpu_.sample();
  s.memory = os_get_proc_resident_size();
  obs_enum_outputs(
    [](void *data, obs_output_t *output) {
      if (obs_output_active(output) && (obs_output_get_flags(output) & OBS_OUTPUT_VIDEO))
        static_cast<LoadSample *>(data)->outputs.push_back(
          {outputId(output), uint64_t(std::max(0, obs_output_get_frames_dropped(output))),
           uint64_t(std::max(0, obs_output_get_total_frames(output)))});
      return true;
    },
    &s);
  report_ = model_.add(s);
  if (panel_)
    panel_->upload(draw());
  Q_EMIT updated();
}

QImage StatsMonitor::draw() const
{
  QImage image(PanelTexture::width, PanelTexture::height, QImage::Format_ARGB32_Premultiplied);
  image.fill(QColor(0x14, 0x14, 0x14));
  QPainter p(&image);
  p.setRenderHint(QPainter::Antialiasing);
  p.setRenderHint(QPainter::TextAntialiasing);
  const auto &r = report_;

  struct Row {
    QString name;
    QString value;
    Level level;
  };
  QVector<Row> rows;
  rows.append({text("Stats.Fps"),
         QStringLiteral("%1 / %2").arg(r.fps, 0, 'f', 2).arg(r.targetFps, 0, 'f', r.targetFps == int(r.targetFps) ? 0 : 2),
         r.fpsLevel});
  rows.append({text("Stats.Render"),
         QStringLiteral("%1 ms / %2 ms").arg(r.renderMs, 0, 'f', 1).arg(r.intervalMs, 0, 'f', 1),
         r.renderLevel});
  rows.append({text("Stats.Lagged"), counterText(r.lagged), r.lagged.level});
  rows.append({text("Stats.Skipped"), counterText(r.skipped), r.skipped.level});
  rows.append({text("Stats.Cpu"), r.cpu >= 0 ? percent(r.cpu) : text("Stats.Unknown"), r.cpuLevel});
  rows.append({text("Stats.Gpu"), r.gpu >= 0 ? percent(r.gpu, 0) : text("Stats.Unknown"), r.gpuLevel});
  rows.append({text("Stats.Memory"), bytes(r.memory), Level::Unknown});
  for (const auto &o : r.outputs)
    rows.append({text("Stats.Dropped").arg(outputTitle(o.id)), counterText(o.dropped), o.dropped.level});

  // Warning or alarm overall: a border in that colour, seen from across the room.
  if (r.overall == Level::Warning || r.overall == Level::Alarm) {
    p.setPen(QPen(levelColour(r.overall), 12));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(6, 6, PanelTexture::width - 12, PanelTexture::height - 12));
  }
  const double margin = 34;
  const double rowHeight = (PanelTexture::height - 2 * margin) / std::max(7, int(rows.size()));
  QFont font;
  font.setPixelSize(std::max(12, int(rowHeight * 0.5)));
  p.setFont(font);
  QFont bold = font;
  bold.setBold(true);
  const double dot = rowHeight * 0.32;
  for (int i = 0; i < rows.size(); ++i) {
    const double y = margin + rowHeight * i;
    const QRectF line(margin, y, PanelTexture::width - 2 * margin, rowHeight);
    p.setPen(Qt::NoPen);
    p.setBrush(levelColour(rows[i].level));
    if (rows[i].level != Level::Unknown || i < 6)
      p.drawEllipse(QPointF(line.left() + dot / 2, line.center().y()), dot / 2, dot / 2);
    p.setPen(QColor(0xA0, 0xA3, 0xB4));
    p.setFont(font);
    p.drawText(line.adjusted(dot * 2, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, rows[i].name);
    p.setPen(rows[i].level == Level::Warning || rows[i].level == Level::Alarm ? levelColour(rows[i].level)
                         : QColor(0xE9, 0xEA, 0xF0));
    p.setFont(bold);
    p.drawText(line, Qt::AlignRight | Qt::AlignVCenter, rows[i].value);
  }
  return image;
}

void StatsMonitor::shutdown()
{
  if (shutDown_)
    return;
  shutDown_ = true;
  timer_.stop();
  panel_.reset(); // The multiview's snapshots are gone by now: this was the last reference.
  if (cpu_) {
    os_cpu_usage_info_destroy(cpu_);
    cpu_ = nullptr;
  }
}

} // namespace matrix
