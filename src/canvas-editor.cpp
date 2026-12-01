// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#include "canvas-editor.hpp"
#include "text.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace matrix {
namespace {
// The identification colours, in the same order as on the outputs.
const QColor accents[] = {QColor(0xF5, 0xC0, 0x3A), QColor(0x4C, 0xD4, 0x5B), QColor(0x4C, 0x90, 0xE0), QColor(0xE0, 0x52, 0x4C),
                          QColor(0xC8, 0x5B, 0xD4), QColor(0xE8, 0xE8, 0x3A), QColor(0x4C, 0xD4, 0xE0), QColor(0xF0, 0x6B, 0x9C)};
QColor accentFor(int number)
{
  return accents[std::max(0, number - 1) % int(sizeof(accents) / sizeof(accents[0]))];
}
constexpr int reachPixels = 10; // Snapping distance, in points on screen.
constexpr int positionLimit = 1 << 18;
} // namespace

CanvasView::CanvasView(QWidget *parent) : QWidget(parent)
{
  setObjectName("canvasView");
  setMinimumSize(260, 150);
  setFocusPolicy(Qt::StrongFocus);
  setToolTip(text("Canvas.View.Tip"));
}
void CanvasView::setCanvas(const Canvas *canvas, const QHash<QString, QString> &titles, const QHash<QString, int> &numbers,
                           const QString &selected, const QHash<QString, QSize> &sizes, bool locked)
{
  canvas_ = canvas ? *canvas : Canvas();
  sizes_ = sizes;
  locked_ = locked;
  titles_ = titles;
  numbers_ = numbers;
  selected_ = selected;
  if (!dragging_ && areaDrag_ == AreaDrag::None)
    update();
}
CanvasView::Frame CanvasView::frame() const
{
  Frame f;
  const QRect bounds = canvas_.bounds();
  if (bounds.isEmpty())
    return f;
  constexpr double pad = 14;
  const double scale = std::min((width() - 2 * pad) / bounds.width(), (height() - 2 * pad) / bounds.height());
  f.scale = std::max(scale, 1e-4);
  f.origin = QPointF(bounds.x() - (width() / f.scale - bounds.width()) / 2, bounds.y() - (height() / f.scale - bounds.height()) / 2);
  return f;
}
QRect CanvasView::memberRect(const QString &id) const
{
  for (const auto &m : canvas_.members)
    if (m.displayId == id)
      return m.rect;
  return {};
}
QPoint CanvasView::snapped(const QRect &moving, const QPoint &wanted, const QVector<QRect> &others, int reach)
{
  // Each edge of the moving rectangle against each edge of the others, on each axis.
  const auto snapAxis = [&](int start, int length, bool horizontal) {
    int best = reach + 1;
    int result = start;
    for (const auto &o : others) {
      const int edges[] = {horizontal ? o.x() : o.y(), horizontal ? o.x() + o.width() : o.y() + o.height()};
      for (int edge : edges)
        for (int offset : {0, length}) {
          const int distance = edge - (start + offset);
          if (std::abs(distance) < best) {
            best = std::abs(distance);
            result = start + distance;
          }
        }
    }
    return result;
  };
  return {snapAxis(wanted.x(), moving.width(), true), snapAxis(wanted.y(), moving.height(), false)};
}
void CanvasView::paintEvent(QPaintEvent *)
{
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  p.fillRect(rect(), QColor(0x1C, 0x1D, 0x23));
  const QRect bounds = canvas_.bounds();
  if (bounds.isEmpty()) {
    p.setPen(QColor(0xA0, 0xA3, 0xB4));
    p.drawText(rect().adjusted(10, 0, -10, 0), Qt::AlignCenter | Qt::TextWordWrap, text("Canvas.Empty"));
    return;
  }
  const Frame f = dragging_ || areaDrag_ != AreaDrag::None ? dragFrame_ : frame();
  const auto toWidget = [&](const QRect &r) {
    return QRectF((r.x() - f.origin.x()) * f.scale, (r.y() - f.origin.y()) * f.scale, r.width() * f.scale, r.height() * f.scale);
  };
  p.setPen(QPen(QColor(0x6D, 0x70, 0x80), 1, Qt::DashLine));
  p.setBrush(Qt::NoBrush);
  p.drawRect(toWidget(bounds).adjusted(-3, -3, 3, 3));
  for (const auto &m : canvas_.members) {
    const QRectF box = toWidget(m.rect);
    QColor colour = accentFor(numbers_.value(m.displayId));
    QColor fill = colour;
    fill.setAlpha(70);
    const bool chosen = m.displayId == selected_;
    p.setPen(QPen(chosen ? QColor(Qt::white) : colour, chosen ? 2.5 : 1.5));
    p.setBrush(fill);
    p.drawRect(box.adjusted(1, 1, -1, -1));
    // The active area: the rest of the output stays black.
    const QSize pixels = sizes_.value(m.displayId, m.rect.size());
    if (!m.area.isEmpty() && !pixels.isEmpty()) {
      const double sx = box.width() / pixels.width(), sy = box.height() / pixels.height();
      const QRectF used(box.x() + m.area.x() * sx, box.y() + m.area.y() * sy, m.area.width() * sx, m.area.height() * sy);
      QPainterPath outside;
      outside.addRect(box);
      QPainterPath inside;
      inside.addRect(used);
      p.fillPath(outside.subtracted(inside), QColor(0, 0, 0, 150));
      p.setPen(QPen(QColor(0xE9, 0xEA, 0xF0), 1.2, Qt::DashLine));
      p.setBrush(Qt::NoBrush);
      p.drawRect(used);
    }
    // Blending: where this output fades out, darker towards its edge.
    if (canvas_.blend) {
      const int index = int(&m - canvas_.members.constData());
      const QMargins zone = blendEdges(canvas_.members, index);
      const auto shade = [&](const QRectF &r, const QPointF &inner, const QPointF &outer) {
        if (r.isEmpty())
          return;
        QLinearGradient g(inner, outer);
        g.setColorAt(0, QColor(0, 0, 0, 0));
        g.setColorAt(1, QColor(0, 0, 0, 170));
        p.fillRect(r, g);
      };
      const double s = f.scale;
      shade(QRectF(box.left(), box.top(), zone.left() * s, box.height()), {box.left() + zone.left() * s, 0}, {box.left(), 0});
      shade(QRectF(box.right() - zone.right() * s, box.top(), zone.right() * s, box.height()), {box.right() - zone.right() * s, 0}, {box.right(), 0});
      shade(QRectF(box.left(), box.top(), box.width(), zone.top() * s), {0, box.top() + zone.top() * s}, {0, box.top()});
      shade(QRectF(box.left(), box.bottom() - zone.bottom() * s, box.width(), zone.bottom() * s), {0, box.bottom() - zone.bottom() * s}, {0, box.bottom()});
    }
    p.setPen(QColor(0xE9, 0xEA, 0xF0));
    QString label = QStringLiteral("%1\n%2 × %3").arg(titles_.value(m.displayId, m.displayId)).arg(m.rect.width()).arg(m.rect.height());
    if (!m.area.isEmpty())
      label += QStringLiteral("\n") + text("Canvas.AreaLabel").arg(m.area.width()).arg(m.area.height());
    p.drawText(box.adjusted(4, 2, -4, -2), Qt::AlignCenter | Qt::TextWordWrap, label);
  }
}
QRectF CanvasView::memberBox(const Frame &f, const QString &id) const
{
  const QRect r = memberRect(id);
  return {(r.x() - f.origin.x()) * f.scale, (r.y() - f.origin.y()) * f.scale, r.width() * f.scale, r.height() * f.scale};
}
QPoint CanvasView::outputPixel(const Frame &f, const QString &id, const QPointF &at) const
{
  const QRectF box = memberBox(f, id);
  const QSize pixels = sizes_.value(id, memberRect(id).size());
  if (box.isEmpty() || pixels.isEmpty())
    return {};
  const int x = int(std::lround((at.x() - box.x()) / box.width() * pixels.width()));
  const int y = int(std::lround((at.y() - box.y()) / box.height() * pixels.height()));
  return {std::clamp(x, 0, pixels.width()), std::clamp(y, 0, pixels.height())};
}
void CanvasView::mousePressEvent(QMouseEvent *event)
{
  setFocus();
  const Frame f = frame();
  const QPointF at(event->position().x() / f.scale + f.origin.x(), event->position().y() / f.scale + f.origin.y());
  QString hit;
  for (auto m = canvas_.members.crbegin(); m != canvas_.members.crend(); ++m)
    if (QRectF(m->rect).contains(at)) {
      hit = m->displayId;
      break;
    }
  if (hit.isEmpty())
    return;
  selected_ = hit;
  Q_EMIT selectedChanged(hit);
  // Cmd (Ctrl on Windows), or any drag on an output on its own: its active area.
  if (event->button() == Qt::LeftButton && (locked_ || (event->modifiers() & Qt::ControlModifier))) {
    QRect area;
    for (const auto &m : canvas_.members)
      if (m.displayId == hit)
        area = m.area;
    const QRectF box = memberBox(f, hit);
    const QSize pixels = sizes_.value(hit, memberRect(hit).size());
    const QPointF point = event->position();
    QRectF used;
    if (!area.isEmpty() && !pixels.isEmpty())
      used = QRectF(box.x() + area.x() * box.width() / pixels.width(), box.y() + area.y() * box.height() / pixels.height(),
                    area.width() * box.width() / pixels.width(), area.height() * box.height() / pixels.height());
    constexpr double corner = 12;
    if (!used.isEmpty() && point.x() > used.right() - corner && point.y() > used.bottom() - corner && used.adjusted(0, 0, 4, 4).contains(point))
      areaDrag_ = AreaDrag::Resize;
    else if (used.contains(point))
      areaDrag_ = AreaDrag::Move;
    else
      areaDrag_ = AreaDrag::New;
    dragFrame_ = f;
    areaStart_ = outputPixel(f, hit, point);
    areaAtStart_ = area;
    update();
    return;
  }
  dragging_ = event->button() == Qt::LeftButton && !locked_;
  dragFrame_ = f;
  dragStart_ = at;
  rectStart_ = memberRect(hit).topLeft();
  update();
}
void CanvasView::mouseMoveEvent(QMouseEvent *event)
{
  if (areaDrag_ != AreaDrag::None) {
    const QSize pixels = sizes_.value(selected_, memberRect(selected_).size());
    const QPoint now = outputPixel(dragFrame_, selected_, event->position());
    constexpr int smallest = 8;
    QRect area;
    switch (areaDrag_) {
    case AreaDrag::New:
      area = QRect(areaStart_, now).normalized();
      break;
    case AreaDrag::Move: {
      // Moved whole, kept inside the output.
      const QPoint delta = now - areaStart_;
      area = areaAtStart_.translated(delta);
      area.moveLeft(std::clamp(area.x(), 0, std::max(0, pixels.width() - area.width())));
      area.moveTop(std::clamp(area.y(), 0, std::max(0, pixels.height() - area.height())));
      break;
    }
    case AreaDrag::Resize:
      area = QRect(areaAtStart_.topLeft(), QPoint(now.x() - 1, now.y() - 1)).normalized();
      break;
    case AreaDrag::None:
      break;
    }
    if (area.width() < smallest || area.height() < smallest)
      return;
    area = area.intersected(QRect(QPoint(0, 0), pixels));
    for (auto &m : canvas_.members)
      if (m.displayId == selected_)
        m.area = area;
    Q_EMIT areaChanged(selected_, area);
    update();
    return;
  }
  if (!dragging_)
    return;
  const QPointF at(event->position().x() / dragFrame_.scale + dragFrame_.origin.x(),
                   event->position().y() / dragFrame_.scale + dragFrame_.origin.y());
  const QPoint wanted = rectStart_ + (at - dragStart_).toPoint();
  QVector<QRect> others;
  for (const auto &m : canvas_.members)
    if (m.displayId != selected_)
      others.append(m.rect);
  const QRect moving = memberRect(selected_);
  QPoint position = snapped(moving, wanted, others, int(std::lround(reachPixels / dragFrame_.scale)));
  position.setX(std::clamp(position.x(), -positionLimit, positionLimit));
  position.setY(std::clamp(position.y(), -positionLimit, positionLimit));
  if (position == moving.topLeft())
    return;
  for (auto &m : canvas_.members)
    if (m.displayId == selected_)
      m.rect.moveTopLeft(position);
  Q_EMIT moved(selected_, position);
  update();
}
void CanvasView::mouseReleaseEvent(QMouseEvent *)
{
  if (areaDrag_ != AreaDrag::None) {
    areaDrag_ = AreaDrag::None;
    Q_EMIT dropped();
    return;
  }
  if (!dragging_)
    return;
  dragging_ = false;
  update();
  Q_EMIT dropped();
}
void CanvasView::keyPressEvent(QKeyEvent *event)
{
  if (locked_) {
    QWidget::keyPressEvent(event);
    return;
  }
  const int step = event->modifiers() & Qt::ShiftModifier ? 10 : 1;
  QPoint delta;
  switch (event->key()) {
  case Qt::Key_Left: delta = {-step, 0}; break;
  case Qt::Key_Right: delta = {step, 0}; break;
  case Qt::Key_Up: delta = {0, -step}; break;
  case Qt::Key_Down: delta = {0, step}; break;
  default:
    QWidget::keyPressEvent(event);
    return;
  }
  const QRect moving = memberRect(selected_);
  if (moving.isEmpty())
    return;
  Q_EMIT moved(selected_, moving.topLeft() + delta);
  Q_EMIT dropped();
}

CanvasEditor::CanvasEditor(MatrixController *controller, QWidget *parent, const QString &focus)
  : QDialog(parent), controller_(controller), original_(controller->canvases()), working_(original_)
{
  setObjectName("canvasEditor");
  setWindowTitle(text("Canvas.Title"));
  for (const auto *o : controller_->outputs()) {
    patternsBefore_.insert(o->assignment.displayId, o->pattern);
    mappingsBefore_.insert(o->assignment.displayId, o->mapping);
  }
  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(10, 10, 10, 10); // The suite's dialog: 10 px margins, 8 between blocks.
  layout->setSpacing(8);
  // Which canvas, or which output on its own, and its name; its size on a short row below.
  auto *top = new QHBoxLayout;
  top->setSpacing(6);
  list_ = new QComboBox;
  list_->setObjectName("canvasList");
  list_->setMinimumContentsLength(14);
  auto *add = new QPushButton(text("Canvas.New"));
  add->setObjectName("canvasNew");
  delete_ = new QPushButton(text("Common.Delete"));
  delete_->setObjectName("canvasDelete");
  name_ = new QLineEdit;
  name_->setObjectName("canvasName");
  name_->setMaxLength(maxLabelLength);
  name_->setPlaceholderText(text("Canvas.Name"));
  top->addWidget(list_, 1);
  top->addWidget(name_, 1);
  top->addWidget(add);
  top->addWidget(delete_);
  layout->addLayout(top);
  size_ = new QLabel;
  size_->setObjectName("canvasSize");
  size_->setWordWrap(true);
  layout->addWidget(size_);
  // Three columns, as in the custom scene editor: the outputs, the canvas as large as it can be,
  // the selected output's settings.
  auto *body = new QHBoxLayout;
  body->setSpacing(8);
  outputs_ = new QListWidget;
  outputs_->setObjectName("canvasOutputs");
  outputs_->setToolTip(text("Canvas.Outputs.Tip"));
  outputs_->setFixedWidth(180);
  // Long screen names end in "…" (the whole name is the item's tooltip), never a sideways scroll.
  outputs_->setTextElideMode(Qt::ElideRight);
  outputs_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  view_ = new CanvasView;
  body->addWidget(outputs_);
  body->addWidget(view_, 1);
  auto *inspector = new QWidget;
  inspector->setObjectName("canvasInspector");
  inspector->setFixedWidth(250);
  auto *panel = new QVBoxLayout(inspector);
  panel->setContentsMargins(0, 0, 0, 0);
  panel->setSpacing(6);
  const auto heading = [](QWidget *label) {
    QFont bold = label->font();
    bold.setBold(true);
    label->setFont(bold);
    return label;
  };
  const auto spin = [](int minimum, int maximum, const char *name) {
    auto *box = new QSpinBox;
    box->setRange(minimum, maximum);
    box->setObjectName(name);
    box->setSuffix(QStringLiteral(" px"));
    return box;
  };
  // A two by two grid: X and Y, then width and height.
  const auto grid = [](QSpinBox *x, QSpinBox *y, QSpinBox *width, QSpinBox *height) {
    auto *place = new QGridLayout;
    place->setHorizontalSpacing(6);
    place->setVerticalSpacing(6);
    place->addWidget(new QLabel(QStringLiteral("X")), 0, 0);
    place->addWidget(x, 0, 1);
    place->addWidget(new QLabel(QStringLiteral("Y")), 0, 2);
    place->addWidget(y, 0, 3);
    place->addWidget(new QLabel(text("Settings.Width")), 1, 0);
    place->addWidget(width, 1, 1);
    place->addWidget(new QLabel(text("Settings.Height")), 1, 2);
    place->addWidget(height, 1, 3);
    place->setColumnStretch(1, 1);
    place->setColumnStretch(3, 1);
    return place;
  };
  selectedLabel_ = new QLabel;
  selectedLabel_->setObjectName("canvasSelected");
  selectedLabel_->setWordWrap(true);
  panel->addWidget(selectedLabel_);
  // Where the selected output is in the canvas.
  x_ = spin(-positionLimit, positionLimit, "canvasX");
  y_ = spin(-positionLimit, positionLimit, "canvasY");
  width_ = spin(1, maxSurfacePixels, "canvasWidth");
  height_ = spin(1, maxSurfacePixels, "canvasHeight");
  realSize_ = new QPushButton(text("Canvas.RealSize"));
  realSize_->setObjectName("canvasRealSize");
  realSize_->setToolTip(text("Canvas.RealSize.Tip"));
  panel->addSpacing(4);
  panel->addWidget(heading(new QLabel(text("Wide.Placement"))));
  panel->addLayout(grid(x_, y_, width_, height_));
  panel->addWidget(realSize_);
  // Its active area, in its own pixels.
  areaOn_ = new QCheckBox(text("Settings.Area"));
  areaOn_->setObjectName("canvasAreaOn");
  areaOn_->setToolTip(text("Canvas.Area.Tip"));
  areaX_ = spin(0, maxSurfacePixels - 1, "canvasAreaX");
  areaY_ = spin(0, maxSurfacePixels - 1, "canvasAreaY");
  areaWidth_ = spin(1, maxSurfacePixels, "canvasAreaWidth");
  areaHeight_ = spin(1, maxSurfacePixels, "canvasAreaHeight");
  panel->addSpacing(4);
  panel->addWidget(heading(areaOn_));
  panel->addLayout(grid(areaX_, areaY_, areaWidth_, areaHeight_));
  // The whole canvas: how the outputs are arranged and how the picture fills it.
  panel->addSpacing(4);
  panel->addWidget(heading(new QLabel(text("Canvas.Layout"))));
  auto *arrangement = new QHBoxLayout;
  arrangement->setSpacing(6);
  for (const auto &[label, columns, name] : {std::tuple{text("Canvas.Row"), 0, "canvasRow"}, std::tuple{text("Canvas.Column"), -1, "canvasColumn"},
                                             std::tuple{text("Canvas.Grid"), 1, "canvasGrid"}}) {
    auto *button = new QPushButton(label);
    button->setObjectName(name);
    const int c = columns;
    connect(button, &QPushButton::clicked, this, [this, c] { arrange(c); });
    arrangement->addWidget(button, 1);
    arrangeButtons_.append(button);
  }
  panel->addLayout(arrangement);
  // Projectors overlap: the buttons leave this much of each output over the previous one.
  auto *overlapRow = new QHBoxLayout;
  overlapRow->setSpacing(6);
  auto *overlapLabel = new QLabel(text("Canvas.Overlap"));
  overlapRow->addWidget(overlapLabel);
  overlap_ = spin(0, 4096, "canvasOverlap");
  overlap_->setToolTip(text("Canvas.Overlap.Tip"));
  overlapLabel->setToolTip(overlap_->toolTip());
  overlapRow->addWidget(overlap_, 1);
  panel->addLayout(overlapRow);
  // Edge blending, from the overlaps.
  blend_ = new QCheckBox(text("Canvas.Blend"));
  blend_->setObjectName("canvasBlend");
  blend_->setToolTip(text("Canvas.Blend.Tip"));
  blendGamma_ = new QDoubleSpinBox;
  blendGamma_->setObjectName("canvasBlendGamma");
  blendGamma_->setRange(minBlendGamma, maxBlendGamma);
  blendGamma_->setSingleStep(0.1);
  blendGamma_->setDecimals(1);
  blendGamma_->setToolTip(text("Canvas.BlendGamma.Tip"));
  auto *gammaRow = new QHBoxLayout;
  gammaRow->setSpacing(6);
  auto *gammaLabel = new QLabel(text("Canvas.BlendGamma"));
  gammaLabel->setToolTip(blendGamma_->toolTip());
  gammaRow->addWidget(gammaLabel);
  gammaRow->addWidget(blendGamma_, 1);
  panel->addSpacing(4);
  panel->addWidget(heading(blend_));
  panel->addLayout(gammaRow);
  fit_ = new QComboBox;
  fit_->setObjectName("canvasFit");
  panel->addSpacing(4);
  panel->addWidget(heading(new QLabel(text("Settings.Fit"))));
  panel->addWidget(fit_);
  panel->addStretch(1);
  body->addWidget(inspector);
  layout->addLayout(body, 1);
  // The identification beside the buttons, not on a line of its own.
  auto *bottom = new QHBoxLayout;
  bottom->setSpacing(6);
  identify_ = new QCheckBox(text("Canvas.Identify"));
  identify_->setObjectName("canvasIdentify");
  identify_->setChecked(controller_->engine()->features().testPatterns);
  identify_->setVisible(controller_->engine()->features().testPatterns);
  bottom->addWidget(identify_, 1);
  // The suite's editor buttons, as QuickOverlay's and TimeManager's: changes are live, Undo
  // changes puts back what there was, Close keeps them.
  auto *revert = new QPushButton(text("Editor.Revert"));
  revert->setObjectName("editorRevert");
  revert->setToolTip(text("Editor.Revert.Tip"));
  revert->setAutoDefault(false);
  auto *close = new QPushButton(text("Editor.Close"));
  close->setObjectName("editorClose");
  close->setAutoDefault(false);
  connect(revert, &QPushButton::clicked, this, &CanvasEditor::revert);
  connect(close, &QPushButton::clicked, this, &CanvasEditor::accept);
  // As wide as their words, at the right edge, whatever is beside them (the note on the left
  // may be hidden).
  for (auto *button : {revert, close})
    button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
  bottom->addStretch(0);
  bottom->addWidget(revert);
  bottom->addWidget(close);
  layout->addLayout(bottom);

  connect(list_, &QComboBox::currentIndexChanged, this, [this](int index) {
    if (updating_)
      return;
    index_ = index;
    selected_ = !single().isEmpty() ? single() : current() && !current()->members.isEmpty() ? current()->members.front().displayId : QString();
    identify();
    refresh();
  });
  connect(name_, &QLineEdit::textEdited, this, [this](const QString &name) {
    if (!current() || name.simplified().isEmpty())
      return; // A canvas always has a name: an empty field keeps the last one.
    current()->name = name.simplified();
    const QSignalBlocker blocker(list_);
    list_->setItemText(index_, current()->name);
    apply();
  });
  connect(add, &QPushButton::clicked, this, &CanvasEditor::newCanvas);
  connect(delete_, &QPushButton::clicked, this, &CanvasEditor::deleteCanvas);
  connect(outputs_, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
    if (!updating_)
      toggleMember(item->data(Qt::UserRole).toString(), item->checkState() == Qt::Checked);
  });
  connect(view_, &CanvasView::selectedChanged, this, [this](const QString &id) {
    selected_ = id;
    refreshSelection();
  });
  connect(view_, &CanvasView::moved, this, [this](const QString &id, const QPoint &position) {
    if (auto *c = current())
      for (auto &m : c->members)
        if (m.displayId == id)
          m.rect.moveTopLeft(position);
    refreshSelection();
  });
  connect(view_, &CanvasView::areaChanged, this, [this](const QString &id, const QRect &area) {
    // Drawn as it is dragged; on air when it is dropped, as a move.
    selected_ = id;
    if (auto *c = current())
      for (auto &m : c->members)
        if (m.displayId == id)
          m.area = area;
    draggedArea_ = area;
    refreshSelection();
  });
  connect(view_, &CanvasView::dropped, this, [this] {
    if (!single().isEmpty() && draggedArea_) {
      setSelectedArea(*draggedArea_);
    } else {
      apply();
      refresh();
    }
    draggedArea_.reset();
  });
  const auto edited = [this] {
    if (updating_ || !current())
      return;
    for (auto &m : current()->members)
      if (m.displayId == selected_)
        m.rect = QRect(x_->value(), y_->value(), width_->value(), height_->value());
    apply();
    refresh();
  };
  for (auto *box : {x_, y_, width_, height_})
    connect(box, &QSpinBox::editingFinished, this, edited);
  connect(realSize_, &QPushButton::clicked, this, [this] {
    if (!current())
      return;
    for (auto &m : current()->members)
      if (m.displayId == selected_)
        m.rect.setSize(outputSize(m.displayId));
    apply();
    refresh();
  });
  // The active area: ticked, the fields say where; unticked, the whole output.
  const auto areaEdited = [this] {
    if (updating_)
      return;
    setSelectedArea(areaOn_->isChecked() ? QRect(areaX_->value(), areaY_->value(), areaWidth_->value(), areaHeight_->value()) : QRect());
  };
  connect(areaOn_, &QCheckBox::toggled, this, areaEdited);
  for (auto *box : {areaX_, areaY_, areaWidth_, areaHeight_})
    connect(box, &QSpinBox::editingFinished, this, areaEdited);
  connect(fit_, &QComboBox::currentIndexChanged, this, [this] {
    if (updating_)
      return;
    const QString fit = fit_->currentData().toString();
    if (!single().isEmpty()) {
      auto mapping = controller_->output(single())->mapping;
      mapping.fit = fit;
      setSingleMapping(mapping);
    } else if (current()) {
      current()->fit = fit;
      apply();
    }
  });
  connect(identify_, &QCheckBox::toggled, this, &CanvasEditor::identify);
  const auto blendEdited = [this] {
    if (updating_ || !current())
      return;
    current()->blend = blend_->isChecked();
    current()->blendGamma = blendGamma_->value();
    apply();
    refresh(); // The view draws the zones from its own copy of the canvas.
  };
  connect(blend_, &QCheckBox::toggled, this, blendEdited);
  connect(blendGamma_, &QDoubleSpinBox::valueChanged, this, blendEdited);

  // First the canvas, or the output on its own, that was asked for.
  index_ = 0;
  for (int i = 0; i < working_.size(); ++i)
    if (working_[i].contains(focus))
      index_ = i;
  refresh(); // Builds the list of outputs on their own.
  if (const int at = int(singles_.indexOf(focus)); at >= 0)
    index_ = int(working_.size()) + at;
  selected_ = !single().isEmpty() ? single() : current() && current()->contains(focus) ? focus
            : current() && !current()->members.isEmpty() ? current()->members.front().displayId : QString();
  identify();
  refresh();
  resize(940, 560);
}
CanvasEditor::~CanvasEditor() = default;
Canvas *CanvasEditor::current()
{
  return index_ >= 0 && index_ < working_.size() ? &working_[index_] : nullptr;
}
QString CanvasEditor::single() const
{
  const int at = index_ - int(working_.size());
  return at >= 0 && at < singles_.size() ? singles_[at] : QString();
}
QSize CanvasEditor::outputSize(const QString &displayId) const
{
  const QSize pixels = controller_->outputPixelSize(displayId);
  return pixels.isEmpty() ? QSize(1920, 1080) : pixels.boundedTo(QSize(maxSurfacePixels, maxSurfacePixels));
}
QRect CanvasEditor::selectedArea() const
{
  if (draggedArea_)
    return *draggedArea_;
  if (!single().isEmpty())
    return controller_->output(single()) ? controller_->output(single())->mapping.area : QRect();
  if (index_ >= 0 && index_ < working_.size())
    for (const auto &m : working_[index_].members)
      if (m.displayId == selected_)
        return m.area;
  return {};
}
void CanvasEditor::setSelectedArea(const QRect &area)
{
  if (!single().isEmpty()) {
    auto mapping = controller_->output(single())->mapping;
    mapping.area = area;
    setSingleMapping(mapping);
    return;
  }
  if (auto *c = current())
    for (auto &m : c->members)
      if (m.displayId == selected_)
        m.area = area;
  apply();
  refresh();
}
void CanvasEditor::setSingleMapping(const OutputMapping &mapping)
{
  controller_->setOutputMapping(single(), mapping);
  refresh();
}
void CanvasEditor::apply()
{
  controller_->setCanvases(working_);
  identify(); // setCanvases rebuilt the outputs' state: the identification follows the members.
}
void CanvasEditor::refresh()
{
  updating_ = true;
  // Canvases first, then the outputs on their own: one place to arrange every screen.
  singles_.clear();
  for (const auto *o : controller_->outputs())
    if (!controller_->isControlScreen(o->assignment.displayId) &&
        std::none_of(working_.begin(), working_.end(), [&](const Canvas &c) { return c.contains(o->assignment.displayId); }))
      singles_.append(o->assignment.displayId);
  list_->clear();
  for (const auto &c : working_)
    list_->addItem(c.name);
  for (const auto &id : singles_)
    list_->addItem(text("Canvas.Single").arg(controller_->outputTitle(id)));
  index_ = std::clamp(index_, 0, std::max(0, list_->count() - 1));
  list_->setCurrentIndex(index_);
  list_->setEnabled(list_->count() > 0);
  auto *c = current();
  const QString alone = single();
  name_->setEnabled(c);
  name_->setText(c ? c->name : alone.isEmpty() ? QString() : controller_->outputTitle(alone));
  delete_->setEnabled(c);
  outputs_->clear();
  outputs_->setEnabled(c);
  QHash<QString, QString> titles;
  QHash<QString, int> numbers;
  QHash<QString, QSize> sizes;
  int number = 0;
  for (const auto *o : controller_->outputs()) {
    const auto id = o->assignment.displayId;
    const QString title = controller_->outputTitle(id);
    titles.insert(id, title);
    numbers.insert(id, ++number);
    sizes.insert(id, outputSize(id));
    if (controller_->isControlScreen(id) && !(c && c->contains(id)))
      continue; // The control room's screens are not offered.
    auto *item = new QListWidgetItem(QStringLiteral("%1 · %2").arg(title, o->assignment.displayName));
    item->setToolTip(item->text());
    item->setData(Qt::UserRole, id);
    item->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
    item->setCheckState(c && c->contains(id) ? Qt::Checked : Qt::Unchecked);
    for (const auto &other : working_)
      if (&other != c && other.contains(id)) {
        item->setFlags(Qt::ItemIsUserCheckable); // In another canvas: one canvas per output.
        item->setToolTip(text("Canvas.InOther").arg(other.name));
      }
    outputs_->addItem(item);
  }
  // How the picture fills the canvas; an output on its own can also show it 1:1.
  fit_->clear();
  fit_->addItem(text("Settings.Fit.Fit"), QStringLiteral("fit"));
  fit_->addItem(text("Settings.Fit.Fill"), QStringLiteral("fill"));
  fit_->addItem(text("Settings.Fit.Stretch"), QStringLiteral("stretch"));
  if (!alone.isEmpty())
    fit_->addItem(text("Settings.Fit.Native"), QStringLiteral("native"));
  const QString fit = c ? c->fit : !alone.isEmpty() && controller_->output(alone) ? controller_->output(alone)->mapping.fit : QStringLiteral("fit");
  fit_->setEnabled(c || !alone.isEmpty());
  fit_->setCurrentIndex(std::max(0, fit_->findData(fit)));
  for (auto *button : arrangeButtons_)
    button->setEnabled(c);
  overlap_->setEnabled(c);
  blend_->setEnabled(c);
  blend_->setChecked(c && c->blend);
  blendGamma_->setValue(c ? c->blendGamma : 2.2);
  blendGamma_->setEnabled(c && c->blend);
  if (!alone.isEmpty()) {
    // On its own: the output is its whole canvas, not moved, with its own active area.
    Canvas own;
    own.members = {{alone, QRect(QPoint(0, 0), outputSize(alone)), controller_->output(alone)->mapping.area}};
    selected_ = alone;
    view_->setCanvas(&own, titles, numbers, selected_, sizes, true);
    const QSize pixels = outputSize(alone);
    size_->setText(text("Canvas.SingleSize").arg(pixels.width()).arg(pixels.height()));
  } else {
    view_->setCanvas(c, titles, numbers, selected_, sizes);
    const QRect bounds = c ? c->bounds() : QRect();
    size_->setText(!c ? text("Canvas.None")
                   : bounds.isEmpty() ? text("Canvas.Empty")
                   : text("Canvas.Size").arg(bounds.width()).arg(bounds.height()).arg(c->members.size()));
  }
  updating_ = false;
  refreshSelection();
}
void CanvasEditor::refreshSelection()
{
  updating_ = true;
  QRect r;
  if (auto *c = current())
    for (const auto &m : c->members)
      if (m.displayId == selected_)
        r = m.rect;
  const bool alone = !single().isEmpty();
  for (auto *box : {x_, y_, width_, height_})
    box->setEnabled(!r.isEmpty());
  realSize_->setEnabled(!r.isEmpty());
  const bool chosen = !r.isEmpty() || alone;
  selectedLabel_->setText(chosen ? text("Canvas.Selected").arg(controller_->outputTitle(selected_)) : QString());
  if (!r.isEmpty()) {
    x_->setValue(r.x());
    y_->setValue(r.y());
    width_->setValue(r.width());
    height_->setValue(r.height());
  }
  // The active area, in the selected output's own pixels: the whole output until it is set.
  const QRect area = selectedArea();
  const QRect shown = area.isEmpty() ? QRect(QPoint(0, 0), chosen ? outputSize(selected_) : QSize(1920, 1080)) : area;
  areaOn_->setEnabled(chosen);
  areaOn_->setChecked(!area.isEmpty());
  for (auto *box : {areaX_, areaY_, areaWidth_, areaHeight_})
    box->setEnabled(chosen && !area.isEmpty());
  areaX_->setValue(shown.x());
  areaY_->setValue(shown.y());
  areaWidth_->setValue(shown.width());
  areaHeight_->setValue(shown.height());
  updating_ = false;
}
void CanvasEditor::newCanvas()
{
  Canvas c;
  int number = 1;
  const auto taken = [this](const QString &id) {
    return std::any_of(working_.begin(), working_.end(), [&](const Canvas &w) { return w.id == id; }) ||
      std::any_of(original_.begin(), original_.end(), [&](const Canvas &w) { return w.id == id; });
  };
  while (taken(QStringLiteral("canvas:%1").arg(number)))
    ++number;
  c.id = QStringLiteral("canvas:%1").arg(number);
  c.name = text("Canvas.DefaultName").arg(number);
  working_.append(c);
  index_ = int(working_.size()) - 1;
  selected_.clear();
  identify();
  refresh();
  name_->setFocus();
  name_->selectAll();
}
void CanvasEditor::deleteCanvas()
{
  if (!current())
    return;
  working_.removeAt(index_);
  index_ = std::max(0, std::min(index_, int(working_.size()) - 1));
  selected_ = current() && !current()->members.isEmpty() ? current()->members.front().displayId : QString();
  apply();
  refresh();
}
void CanvasEditor::toggleMember(const QString &displayId, bool member)
{
  auto *c = current();
  if (!c)
    return;
  if (member && !c->contains(displayId)) {
    // To the right of what is there, at the output's own size.
    const QRect bounds = c->bounds();
    const QPoint at = bounds.isEmpty() ? QPoint(0, 0) : QPoint(bounds.x() + bounds.width(), bounds.y());
    c->members.append({displayId, QRect(at, outputSize(displayId)), QRect()});
    selected_ = displayId;
  } else if (!member) {
    c->members.erase(std::remove_if(c->members.begin(), c->members.end(),
                                    [&](const CanvasMember &m) { return m.displayId == displayId; }), c->members.end());
    if (selected_ == displayId)
      selected_ = c->members.isEmpty() ? QString() : c->members.front().displayId;
  }
  apply();
  refresh();
}
void CanvasEditor::arrange(int columns)
{
  auto *c = current();
  if (!c || c->members.isEmpty())
    return;
  const int count = int(c->members.size());
  if (columns == 0)
    columns = count;
  else if (columns < 0)
    columns = 1;
  else
    columns = int(std::ceil(std::sqrt(double(count))));
  // Cells as large as the largest member: equal screens line up exactly.
  int cellWidth = 0;
  int cellHeight = 0;
  for (const auto &m : c->members) {
    cellWidth = std::max(cellWidth, m.rect.width());
    cellHeight = std::max(cellHeight, m.rect.height());
  }
  // Each over the previous one by the overlap, for projectors; never more than half of it.
  const auto step = [this](int length) { return std::max(1, length - std::min(overlap_->value(), length / 2)); };
  if (columns == count) { // One row: each next to the previous, whatever its width.
    int x = 0;
    for (auto &m : c->members) {
      m.rect.moveTopLeft({x, 0});
      x += step(m.rect.width());
    }
  } else if (columns == 1) {
    int y = 0;
    for (auto &m : c->members) {
      m.rect.moveTopLeft({0, y});
      y += step(m.rect.height());
    }
  } else {
    for (int i = 0; i < count; ++i)
      c->members[i].rect.moveTopLeft({(i % columns) * step(cellWidth), (i / columns) * step(cellHeight)});
  }
  apply();
  refresh();
}
void CanvasEditor::identify()
{
  if (!controller_->engine()->features().testPatterns)
    return;
  const auto *c = current();
  const QString alone = single();
  for (auto i = patternsBefore_.constBegin(); i != patternsBefore_.constEnd(); ++i) {
    const bool shown = identify_ && identify_->isChecked() && ((c && c->contains(i.key())) || i.key() == alone);
    controller_->setTestPattern(i.key(), shown ? TestPattern::Identify : i.value());
  }
}
void CanvasEditor::restorePatterns()
{
  for (auto i = patternsBefore_.constBegin(); i != patternsBefore_.constEnd(); ++i)
    controller_->setTestPattern(i.key(), i.value());
}
void CanvasEditor::accept()
{
  restorePatterns();
  controller_->setCanvases(working_);
  QDialog::accept();
}
void CanvasEditor::reject()
{
  accept(); // Esc and the close box keep what is on air, as Close.
}
void CanvasEditor::revert()
{
  working_ = original_;
  controller_->setCanvases(original_);
  // Outputs on their own: their fit and area as they were.
  for (auto i = mappingsBefore_.constBegin(); i != mappingsBefore_.constEnd(); ++i)
    if (const auto *o = controller_->output(i.key()); o && !o->mapping.sameAs(i.value()))
      controller_->setOutputMapping(i.key(), i.value());
  refresh();
  identify();
}
} // namespace matrix
