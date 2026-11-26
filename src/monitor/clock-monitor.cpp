// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
// From the MultiMonitor plugin.
#include "monitor/clock-monitor.hpp"

#include <obs.h>

#include <QFont>
#include <QFontMetricsF>
#include <QLocale>
#include <QPainter>

#include <algorithm>

namespace matrix {

namespace {
// The date in OBS's interface language, not the system's.
QLocale obsLocale()
{
  const char *name = obs_get_locale();
  return name && *name ? QLocale(QString::fromUtf8(name).replace('-', '_')) : QLocale();
}
} // namespace

ClockMonitor::ClockMonitor()
{
  timer_.setSingleShot(true);
  timer_.setTimerType(Qt::PreciseTimer);
  connect(&timer_, &QTimer::timeout, this, &ClockMonitor::tick);
}

ClockMonitor::~ClockMonitor()
{
  shutdown();
}

std::shared_ptr<PanelTexture> ClockMonitor::panel()
{
  if (shutDown_)
    return nullptr;
  if (!panel_) {
    panel_ = std::make_shared<PanelTexture>();
    tick(); // Something to show at once.
  }
  return panel_;
}

void ClockMonitor::tick()
{
  if (shutDown_ || !panel_)
    return;
  const QDateTime now = QDateTime::currentDateTime();
  panel_->upload(draw(now));
  // The next change of second, a few milliseconds late so the second has surely turned: a
  // fixed one second interval would drift and skip a second now and then.
  const int ms = now.time().msec();
  timer_.start(1000 - ms + 5);
}

QImage ClockMonitor::draw(const QDateTime &now) const
{
  const double width = PanelTexture::width;
  const double height = PanelTexture::height;
  QImage image(PanelTexture::width, PanelTexture::height, QImage::Format_ARGB32_Premultiplied);
  image.fill(QColor(0x14, 0x14, 0x14));
  QPainter p(&image);
  p.setRenderHint(QPainter::Antialiasing);
  p.setRenderHint(QPainter::TextAntialiasing);

  // The time. Each digit in a slot as wide as the widest digit: the colons stay still while
  // the seconds run, whatever the font.
  const QString time = now.time().toString(QStringLiteral("HH:mm:ss"));
  QFont big;
  big.setBold(true);
  big.setPixelSize(100);
  QFontMetricsF m(big);
  double digit = 0;
  for (char c = '0'; c <= '9'; ++c)
    digit = std::max(digit, m.horizontalAdvance(QChar(c)));
  const double colon = m.horizontalAdvance(QChar(':'));
  const double naturalWidth = 6 * digit + 2 * colon;
  // 88% of the panel's width, the digits no taller than 45% of its height.
  const double size = std::min(100.0 * width * 0.88 / naturalWidth, 100.0 * height * 0.45 / m.capHeight());
  big.setPixelSize(std::max(12, int(size)));
  m = QFontMetricsF(big);
  digit = 0;
  for (char c = '0'; c <= '9'; ++c)
    digit = std::max(digit, m.horizontalAdvance(QChar(c)));
  const double colonWidth = m.horizontalAdvance(QChar(':'));
  const double total = 6 * digit + 2 * colonWidth;
  const double timeHeight = m.capHeight();

  QFont small;
  small.setPixelSize(std::max(12, int(height * 0.085)));
  const QFontMetricsF sm(small);
  const double gap = height * 0.08;
  const double blockHeight = timeHeight + gap + sm.capHeight();
  const double baseline = (height - blockHeight) / 2 + timeHeight;

  p.setFont(big);
  p.setPen(QColor(0xE9, 0xEA, 0xF0));
  double x = (width - total) / 2;
  for (const QChar c : time) {
    const double slot = c == ':' ? colonWidth : digit;
    const double advance = m.horizontalAdvance(c);
    p.drawText(QPointF(x + (slot - advance) / 2, baseline), QString(c));
    x += slot;
  }

  // The date, small, below.
  QString date = obsLocale().toString(now.date(), QStringLiteral("dddd d MMMM yyyy"));
  if (!date.isEmpty())
    date[0] = date[0].toUpper();
  p.setFont(small);
  p.setPen(QColor(0xA0, 0xA3, 0xB4));
  p.drawText(QRectF(0, baseline + gap, width, sm.height()), Qt::AlignHCenter | Qt::AlignTop, date);
  return image;
}

void ClockMonitor::shutdown()
{
  if (shutDown_)
    return;
  shutDown_ = true;
  timer_.stop();
  panel_.reset(); // The multiview's snapshots are gone by now: this was the last reference.
}

} // namespace matrix
