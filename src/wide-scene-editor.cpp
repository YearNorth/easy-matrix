// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#include "wide-scene-editor.hpp"
#include "canvas-editor.hpp"
#include "text.hpp"
#include <QComboBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <limits>

namespace matrix {
namespace {
const QColor layerColours[] = {QColor(0x4C, 0x7F, 0xE0), QColor(0x2F, 0xAE, 0x3C), QColor(0xE8, 0x93, 0x0F),
                               QColor(0xC8, 0x5B, 0xD4), QColor(0x3A, 0xC0, 0xC0), QColor(0xE0, 0x52, 0x4C)};
const QColor snapColour(0x2E, 0xD3, 0xE6);
constexpr int reachPixels = 10;
constexpr int positionLimit = 1 << 18;
constexpr int minimumSide = 8;
constexpr double handleSize = 10;
constexpr double edgeGrip = 6;
// Edges and centre of a rectangle on one axis.
void addLines(QVector<int> &lines, int start, int length)
{
  lines << start << start + length / 2 << start + length;
}
} // namespace

QSize LayerView::Item::content() const
{
  if (source.isEmpty())
    return {};
  const QSize size(source.width() - crop.left() - crop.right(), source.height() - crop.top() - crop.bottom());
  return size.isEmpty() ? QSize() : size;
}
int LayerView::snapShift(const QVector<int> &points, const QVector<int> &lines, int reach, int *line)
{
  int best = reach + 1;
  int shift = 0;
  for (int l : lines)
    for (int p : points)
      if (std::abs(l - p) < best) {
        best = std::abs(l - p);
        shift = l - p;
        if (line)
          *line = l;
      }
  if (best > reach && line)
    *line = std::numeric_limits<int>::min();
  return best > reach ? 0 : shift;
}
QRectF LayerView::placed(const QRect &rect, const QSize &content, const QString &fit)
{
  if (content.isEmpty() || fit == QStringLiteral("stretch"))
    return QRectF(rect);
  const double sx = double(rect.width()) / content.width();
  const double sy = double(rect.height()) / content.height();
  const double s = fit == QStringLiteral("fill") ? std::max(sx, sy) : std::min(sx, sy);
  const QSizeF size(content.width() * s, content.height() * s);
  return {rect.x() + (rect.width() - size.width()) / 2, rect.y() + (rect.height() - size.height()) / 2, size.width(), size.height()};
}
QSize LayerView::withAspect(const QSize &content, int width, int height, bool byWidth)
{
  if (content.isEmpty())
    return {width, height};
  if (byWidth)
    return {width, std::max(1, int(std::lround(double(width) * content.height() / content.width())))};
  return {std::max(1, int(std::lround(double(height) * content.width() / content.height()))), height};
}

LayerView::LayerView(QWidget *parent) : QWidget(parent)
{
  setObjectName("wideView");
  setMinimumSize(260, 150);
  setFocusPolicy(Qt::StrongFocus);
  setMouseTracking(true);
  setToolTip(text("Wide.View.Tip"));
}
void LayerView::setScene(const QSize &canvas, const QVector<Guide> &guides, const QVector<Item> &items, int selected)
{
  canvas_ = canvas;
  guides_ = guides;
  items_ = items;
  selected_ = selected;
  if (drag_ == Handle::None)
    update();
}
LayerView::Frame LayerView::frame() const
{
  Frame f;
  QRect bounds(QPoint(0, 0), canvas_);
  for (const auto &i : items_)
    bounds = bounds.united(i.rect);
  if (bounds.isEmpty())
    return f;
  constexpr double pad = 14;
  f.scale = std::max(1e-4, std::min((width() - 2 * pad) / bounds.width(), (height() - 2 * pad) / bounds.height()));
  f.origin = QPointF(bounds.x() - (width() / f.scale - bounds.width()) / 2, bounds.y() - (height() / f.scale - bounds.height()) / 2);
  return f;
}
QRectF LayerView::toWidget(const Frame &f, const QRect &r) const
{
  return toWidget(f, QRectF(r));
}
QRectF LayerView::toWidget(const Frame &f, const QRectF &r) const
{
  return {(r.x() - f.origin.x()) * f.scale, (r.y() - f.origin.y()) * f.scale, r.width() * f.scale, r.height() * f.scale};
}
LayerView::Handle LayerView::handleAt(const Frame &f, const QPointF &at) const
{
  if (selected_ < 0 || selected_ >= items_.size())
    return Handle::None;
  const QRectF box = toWidget(f, items_[selected_].rect);
  if (QRectF(box.right() - handleSize, box.bottom() - handleSize, handleSize, handleSize).contains(at))
    return Handle::Corner;
  if (!box.adjusted(-edgeGrip, -edgeGrip, edgeGrip, edgeGrip).contains(at))
    return Handle::None;
  const bool insideX = at.x() > box.left() + edgeGrip && at.x() < box.right() - edgeGrip;
  const bool insideY = at.y() > box.top() + edgeGrip && at.y() < box.bottom() - edgeGrip;
  if (insideY && std::abs(at.x() - box.left()) <= edgeGrip)
    return Handle::Left;
  if (insideY && std::abs(at.x() - box.right()) <= edgeGrip)
    return Handle::Right;
  if (insideX && std::abs(at.y() - box.top()) <= edgeGrip)
    return Handle::Top;
  if (insideX && std::abs(at.y() - box.bottom()) <= edgeGrip)
    return Handle::Bottom;
  return Handle::None;
}
QVector<QRect> LayerView::others() const
{
  QVector<QRect> result{QRect(QPoint(0, 0), canvas_)};
  for (const auto &g : guides_)
    result.append(g.rect);
  for (int i = 0; i < items_.size(); ++i)
    if (i != selected_)
      result.append(items_[i].rect);
  return result;
}
void LayerView::dragTo(const QPoint &delta, int reach, bool snap, bool keepAspect, bool crop)
{
  if (selected_ < 0 || selected_ >= items_.size())
    return;
  auto &item = items_[selected_];
  QVector<int> linesX, linesY, widths, heights;
  for (const auto &o : others()) {
    addLines(linesX, o.x(), o.width());
    addLines(linesY, o.y(), o.height());
    widths << o.width();
    heights << o.height();
  }
  if (!snap)
    reach = -1; // Nothing is within reach.
  linesX_.clear();
  linesY_.clear();
  const auto mark = [](QVector<int> &marks, int line) {
    if (line != std::numeric_limits<int>::min())
      marks << line;
  };
  QRect next = rectStart_;
  QMargins nextCrop = cropStart_;
  const QSize content = Item{QRect(), QString(), false, item.source, cropStart_, item.fit}.content();
  switch (drag_) {
  case Handle::Move: {
    next.moveTopLeft(rectStart_.topLeft() + delta);
    int line = 0;
    next.translate(snapShift({next.x(), next.x() + next.width() / 2, next.x() + next.width()}, linesX, reach, &line), 0);
    mark(linesX_, line);
    next.translate(0, snapShift({next.y(), next.y() + next.height() / 2, next.y() + next.height()}, linesY, reach, &line));
    mark(linesY_, line);
    next.moveTopLeft(QPoint(std::clamp(next.x(), -positionLimit, positionLimit), std::clamp(next.y(), -positionLimit, positionLimit)));
    break;
  }
  case Handle::Corner: {
    // The far corner onto edges and centres, or to the same width or height as another.
    const int rawW = std::max(minimumSide, rectStart_.width() + delta.x());
    const int rawH = std::max(minimumSide, rectStart_.height() + delta.y());
    QVector<int> sameX, sameY;
    for (int w : widths)
      sameX << rectStart_.x() + w;
    for (int h : heights)
      sameY << rectStart_.y() + h;
    int lineX = 0, lineY = 0;
    const int shiftX = snapShift({rectStart_.x() + rawW}, linesX + sameX, reach, &lineX);
    const int shiftY = snapShift({rectStart_.y() + rawH}, linesY + sameY, reach, &lineY);
    const bool snappedX = lineX != std::numeric_limits<int>::min();
    const bool snappedY = lineY != std::numeric_limits<int>::min();
    if (keepAspect && !content.isEmpty()) {
      // One side leads, the other follows the source: the one that snapped, else the larger pull.
      const bool byWidth = snappedX && (!snappedY || std::abs(shiftX) <= std::abs(shiftY))
        ? true
        : snappedY ? false : double(rawW) / content.width() >= double(rawH) / content.height();
      next.setSize(withAspect(content, rawW + shiftX, rawH + shiftY, byWidth));
      mark(byWidth ? linesX_ : linesY_, byWidth ? lineX : lineY);
    } else {
      next.setSize(QSize(rawW + shiftX, rawH + shiftY));
      mark(linesX_, lineX);
      mark(linesY_, lineY);
    }
    break;
  }
  case Handle::Left:
  case Handle::Right:
  case Handle::Top:
  case Handle::Bottom: {
    const bool horizontal = drag_ == Handle::Left || drag_ == Handle::Right;
    const bool far = drag_ == Handle::Right || drag_ == Handle::Bottom;
    const int start = horizontal ? rectStart_.x() : rectStart_.y();
    const int length = horizontal ? rectStart_.width() : rectStart_.height();
    int edge = (far ? start + length : start) + (horizontal ? delta.x() : delta.y());
    int line = 0;
    edge += snapShift({edge}, horizontal ? linesX : linesY, reach, &line);
    mark(horizontal ? linesX_ : linesY_, line);
    // The edge moves within the rectangle's other edge.
    edge = far ? std::max(edge, start + minimumSide) : std::min(edge, start + length - minimumSide);
    const int moved = far ? edge - (start + length) : edge - start; // Outwards is negative for near edges.
    if (crop && !item.source.isEmpty()) {
      // Cropping: the picture keeps its scale, the edge takes away (or gives back) source pixels.
      const QRectF shown = placed(rectStart_, content, item.fit);
      const double scale = horizontal ? shown.width() / std::max(1, content.width()) : shown.height() / std::max(1, content.height());
      const int sourceLength = horizontal ? item.source.width() : item.source.height();
      const int opposite = horizontal ? (far ? cropStart_.left() : cropStart_.right()) : (far ? cropStart_.top() : cropStart_.bottom());
      const int current = horizontal ? (far ? cropStart_.right() : cropStart_.left()) : (far ? cropStart_.bottom() : cropStart_.top());
      const int inwards = far ? -moved : moved;
      const int wanted = std::clamp(current + int(std::lround(inwards / std::max(scale, 1e-6))), 0, sourceLength - opposite - minimumSide);
      const int screenShift = int(std::lround((wanted - current) * scale)); // What the edge really moved.
      if (horizontal)
        (far ? nextCrop.setRight(wanted) : nextCrop.setLeft(wanted));
      else
        (far ? nextCrop.setBottom(wanted) : nextCrop.setTop(wanted));
      if (far)
        horizontal ? next.setWidth(rectStart_.width() - screenShift) : next.setHeight(rectStart_.height() - screenShift);
      else
        horizontal ? next.setLeft(rectStart_.left() + screenShift) : next.setTop(rectStart_.top() + screenShift);
    } else {
      if (far)
        horizontal ? next.setRight(edge - 1) : next.setBottom(edge - 1);
      else
        horizontal ? next.setLeft(edge) : next.setTop(edge);
      if (keepAspect && !content.isEmpty())
        next.setSize(withAspect(content, next.width(), next.height(), horizontal));
    }
    break;
  }
  case Handle::None:
    return;
  }
  next.setSize(QSize(std::clamp(next.width(), minimumSide, maxSurfacePixels), std::clamp(next.height(), minimumSide, maxSurfacePixels)));
  if (next == item.rect && nextCrop == item.crop)
    return;
  item.rect = next;
  item.crop = nextCrop;
  Q_EMIT changed(selected_, next, nextCrop);
  update();
}
void LayerView::dragBy(Handle handle, const QPoint &delta, Qt::KeyboardModifiers modifiers)
{
  if (selected_ < 0 || selected_ >= items_.size())
    return;
  drag_ = handle;
  rectStart_ = items_[selected_].rect;
  cropStart_ = items_[selected_].crop;
  cropping_ = modifiers & Qt::ControlModifier;
  dragTo(delta, reachPixels, !(modifiers & Qt::AltModifier), keepAspect_ != bool(modifiers & Qt::ShiftModifier), cropping_);
  drag_ = Handle::None;
  cropping_ = false;
  linesX_.clear();
  linesY_.clear();
  update();
  Q_EMIT dropped();
}
void LayerView::paintEvent(QPaintEvent *)
{
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  p.fillRect(rect(), QColor(0x1C, 0x1D, 0x23));
  if (canvas_.isEmpty())
    return;
  const Frame f = drag_ == Handle::None ? frame() : dragFrame_;
  const QRectF canvasBox = toWidget(f, QRect(QPoint(0, 0), canvas_));
  p.fillRect(canvasBox, QColor(0x0B, 0x0C, 0x10));
  QFont small = font();
  small.setPointSizeF(font().pointSizeF() * 0.85);
  p.setFont(small);
  // A name on a dark chip in a corner: readable over any layer, and the front one stays on top.
  const auto chip = [&](const QRectF &box, const QString &label, bool top, const QColor &textColour) {
    const QFontMetricsF metrics(small);
    const QString shown = metrics.elidedText(label, Qt::ElideRight, std::max(0.0, box.width() - 10));
    if (shown.isEmpty())
      return;
    const QSizeF size(metrics.horizontalAdvance(shown) + 8, metrics.height() + 2);
    const QRectF place(box.left() + 2, top ? box.top() + 2 : box.bottom() - size.height() - 2, size.width(), size.height());
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 170));
    p.drawRoundedRect(place, 3, 3);
    p.setPen(textColour);
    p.drawText(place, Qt::AlignCenter, shown);
  };
  for (int i = 0; i < items_.size(); ++i) {
    const auto &item = items_[i];
    const QRectF box = toWidget(f, item.rect);
    const QColor colour = item.missing ? QColor(0xE0, 0x39, 0x3A) : layerColours[i % int(sizeof(layerColours) / sizeof(layerColours[0]))];
    const bool chosen = i == selected_;
    const QSize content = item.content();
    // The picture where it really lands; what the rectangle leaves empty is only outlined.
    QColor fill = colour;
    fill.setAlpha(item.missing ? 25 : 70);
    p.save();
    p.setClipRect(box);
    p.fillRect(toWidget(f, placed(item.rect, content, item.fit)), fill);
    p.restore();
    if (chosen && cropping_ && !item.source.isEmpty() && !content.isEmpty()) {
      // While cropping: the whole source, faint, around what is kept.
      const QRectF shown = placed(item.rect, content, item.fit);
      const double sx = shown.width() / content.width(), sy = shown.height() / content.height();
      const QRectF whole(shown.x() - item.crop.left() * sx, shown.y() - item.crop.top() * sy, item.source.width() * sx, item.source.height() * sy);
      QColor ghost = colour;
      ghost.setAlpha(28);
      p.fillRect(toWidget(f, whole), ghost);
      p.setPen(QPen(QColor(0xE9, 0xEA, 0xF0, 120), 1, Qt::DotLine));
      p.setBrush(Qt::NoBrush);
      p.drawRect(toWidget(f, whole));
    }
    p.setPen(QPen(chosen ? QColor(Qt::white) : colour, chosen ? 2.5 : 1.5, item.missing ? Qt::DashLine : Qt::SolidLine));
    p.setBrush(Qt::NoBrush);
    p.drawRect(box.adjusted(1, 1, -1, -1));
    chip(box.adjusted(1, 1, -1, -1), item.label, true, chosen ? QColor(Qt::white) : QColor(0xE9, 0xEA, 0xF0));
  }
  // The outputs over the layers: where the screens are, whatever covers them.
  for (const auto &g : guides_) {
    const QRectF box = toWidget(f, g.rect);
    p.setPen(QPen(QColor(0xE9, 0xEA, 0xF0, 150), 1, Qt::DashLine));
    p.setBrush(Qt::NoBrush);
    p.drawRect(box);
    chip(box, g.label, false, QColor(0xA0, 0xA3, 0xB4));
  }
  // What the drag snapped to, across the whole view.
  p.setPen(QPen(snapColour, 1));
  for (int x : linesX_) {
    const double at = (x - f.origin.x()) * f.scale;
    p.drawLine(QPointF(at, 0), QPointF(at, height()));
  }
  for (int y : linesY_) {
    const double at = (y - f.origin.y()) * f.scale;
    p.drawLine(QPointF(0, at), QPointF(width(), at));
  }
  p.setFont(font());
  if (selected_ >= 0 && selected_ < items_.size()) {
    const QRectF box = toWidget(f, items_[selected_].rect);
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::white);
    p.drawRect(QRectF(box.right() - handleSize, box.bottom() - handleSize, handleSize, handleSize));
    // Grips in the middle of each edge: resize, or crop with Cmd/Ctrl.
    const QSizeF grip(8, 8);
    for (const QPointF &c : {QPointF(box.left(), box.center().y()), QPointF(box.right(), box.center().y()),
                             QPointF(box.center().x(), box.top()), QPointF(box.center().x(), box.bottom())})
      p.drawRect(QRectF(c - QPointF(grip.width() / 2, grip.height() / 2), grip));
  }
}
void LayerView::mousePressEvent(QMouseEvent *event)
{
  setFocus();
  const Frame f = frame();
  Handle handle = handleAt(f, event->position());
  if (handle == Handle::None) {
    const QPointF at(event->position().x() / f.scale + f.origin.x(), event->position().y() / f.scale + f.origin.y());
    int hit = -1;
    for (int i = int(items_.size()) - 1; i >= 0 && hit < 0; --i)
      if (QRectF(items_[i].rect).contains(at))
        hit = i;
    if (hit < 0)
      return;
    if (hit != selected_) {
      selected_ = hit;
      Q_EMIT selectedChanged(hit);
    }
    handle = Handle::Move;
  }
  if (event->button() != Qt::LeftButton)
    return;
  drag_ = handle;
  // Cmd on the Mac (Qt's Control), Ctrl elsewhere: as OBS crops with Alt, but Alt frees snapping here.
  cropping_ = handle != Handle::Move && handle != Handle::Corner && (event->modifiers() & Qt::ControlModifier);
  dragFrame_ = f;
  dragStart_ = QPointF(event->position().x() / f.scale + f.origin.x(), event->position().y() / f.scale + f.origin.y());
  rectStart_ = items_[selected_].rect;
  cropStart_ = items_[selected_].crop;
  update();
}
void LayerView::mouseMoveEvent(QMouseEvent *event)
{
  if (drag_ == Handle::None) {
    switch (handleAt(frame(), event->position())) {
    case Handle::Corner: setCursor(Qt::SizeFDiagCursor); break;
    case Handle::Left:
    case Handle::Right: setCursor(Qt::SizeHorCursor); break;
    case Handle::Top:
    case Handle::Bottom: setCursor(Qt::SizeVerCursor); break;
    default: setCursor(Qt::ArrowCursor); break;
    }
    return;
  }
  const QPointF at(event->position().x() / dragFrame_.scale + dragFrame_.origin.x(),
                   event->position().y() / dragFrame_.scale + dragFrame_.origin.y());
  const auto modifiers = event->modifiers();
  dragTo((at - dragStart_).toPoint(), int(std::lround(reachPixels / dragFrame_.scale)), !(modifiers & Qt::AltModifier),
         keepAspect_ != bool(modifiers & Qt::ShiftModifier), cropping_);
}
void LayerView::mouseReleaseEvent(QMouseEvent *)
{
  if (drag_ == Handle::None)
    return;
  drag_ = Handle::None;
  cropping_ = false;
  linesX_.clear();
  linesY_.clear();
  update();
  Q_EMIT dropped();
}
void LayerView::keyPressEvent(QKeyEvent *event)
{
  if (selected_ < 0 || selected_ >= items_.size()) {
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
  Q_EMIT changed(selected_, items_[selected_].rect.translated(delta), items_[selected_].crop);
  Q_EMIT dropped();
}

WideSceneEditor::WideSceneEditor(MatrixController *controller, QWidget *parent)
  : QDialog(parent), controller_(controller), original_(controller->wideScenes()), working_(original_)
{
  setObjectName("wideSceneEditor");
  setWindowTitle(text("Wide.Title"));
  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(10, 10, 10, 10); // The suite's dialog: 10 px margins, 8 between blocks.
  layout->setSpacing(8);
  // The scene: which one, its name, its canvas and size, and the scene buttons, on two short rows.
  auto *top = new QHBoxLayout;
  top->setSpacing(6);
  list_ = new QComboBox;
  list_->setObjectName("wideList");
  list_->setMinimumContentsLength(10);
  name_ = new QLineEdit;
  name_->setObjectName("wideName");
  name_->setMaxLength(maxLabelLength);
  name_->setPlaceholderText(text("Wide.Name"));
  auto *add = new QPushButton(text("Canvas.New"));
  add->setObjectName("wideNew");
  copy_ = new QPushButton(text("Wide.Duplicate"));
  copy_->setObjectName("wideDuplicate");
  delete_ = new QPushButton(text("Common.Delete"));
  delete_->setObjectName("wideDelete");
  top->addWidget(list_, 1);
  top->addWidget(name_, 1);
  top->addWidget(add);
  top->addWidget(copy_);
  top->addWidget(delete_);
  layout->addLayout(top);
  auto *canvasRow = new QHBoxLayout;
  canvasRow->setSpacing(6);
  canvas_ = new QComboBox;
  canvas_->setObjectName("wideCanvas");
  canvas_->setMinimumContentsLength(12);
  canvasRow->addWidget(new QLabel(text("Wide.Canvas")));
  canvasRow->addWidget(canvas_);
  size_ = new QLabel;
  size_->setObjectName("wideSize");
  canvasRow->addSpacing(8);
  canvasRow->addWidget(size_);
  canvasRow->addStretch(1);
  layout->addLayout(canvasRow);
  // Three columns: the layers, the scene as large as it can be, the selected layer's settings.
  auto *body = new QHBoxLayout;
  body->setSpacing(8);
  auto *side = new QVBoxLayout;
  side->setSpacing(6);
  layers_ = new QListWidget;
  layers_->setObjectName("wideLayers");
  layers_->setToolTip(text("Wide.Layers.Tip"));
  layers_->setFixedWidth(180);
  // Long names end in "…", never a sideways scroll.
  layers_->setTextElideMode(Qt::ElideRight);
  layers_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  side->addWidget(layers_, 1);
  add_ = new QPushButton(text("Wide.AddLayer"));
  add_->setObjectName("wideAdd");
  side->addWidget(add_);
  auto *layerButtons = new QHBoxLayout;
  layerButtons->setSpacing(6);
  remove_ = new QPushButton(QStringLiteral("−"));
  remove_->setObjectName("wideRemove");
  remove_->setToolTip(text("Wide.RemoveLayer"));
  up_ = new QPushButton(QStringLiteral("↑"));
  up_->setObjectName("wideUp");
  up_->setToolTip(text("Wide.Up"));
  down_ = new QPushButton(QStringLiteral("↓"));
  down_->setObjectName("wideDown");
  down_->setToolTip(text("Wide.Down"));
  for (auto *button : {remove_, up_, down_})
    layerButtons->addWidget(button, 1);
  side->addLayout(layerButtons);
  body->addLayout(side);
  view_ = new LayerView;
  body->addWidget(view_, 1);
  // The selected layer, in a narrow column: where it is, how it fills, what of the source.
  auto *inspector = new QWidget;
  inspector->setObjectName("wideInspector");
  inspector->setFixedWidth(250);
  auto *panel = new QVBoxLayout(inspector);
  panel->setContentsMargins(0, 0, 0, 0);
  panel->setSpacing(6);
  const auto heading = [](const QString &title) {
    auto *label = new QLabel(title);
    QFont bold = label->font();
    bold.setBold(true);
    label->setFont(bold);
    return label;
  };
  scale_ = new QLabel;
  scale_->setObjectName("wideScale");
  scale_->setWordWrap(true);
  panel->addWidget(scale_);
  panel->addSpacing(4);
  panel->addWidget(heading(text("Wide.Placement")));
  const auto spin = [](int minimum, int maximum, const char *name) {
    auto *box = new QSpinBox;
    box->setRange(minimum, maximum);
    box->setObjectName(name);
    box->setSuffix(QStringLiteral(" px"));
    return box;
  };
  x_ = spin(-positionLimit, positionLimit, "wideX");
  y_ = spin(-positionLimit, positionLimit, "wideY");
  width_ = spin(1, maxSurfacePixels, "wideWidth");
  height_ = spin(1, maxSurfacePixels, "wideHeight");
  auto *place = new QGridLayout;
  place->setHorizontalSpacing(6);
  place->setVerticalSpacing(6);
  place->addWidget(new QLabel(QStringLiteral("X")), 0, 0);
  place->addWidget(x_, 0, 1);
  place->addWidget(new QLabel(QStringLiteral("Y")), 0, 2);
  place->addWidget(y_, 0, 3);
  place->addWidget(new QLabel(text("Settings.Width")), 1, 0);
  place->addWidget(width_, 1, 1);
  place->addWidget(new QLabel(text("Settings.Height")), 1, 2);
  place->addWidget(height_, 1, 3);
  place->setColumnStretch(1, 1);
  place->setColumnStretch(3, 1);
  panel->addLayout(place);
  keepAspect_ = new QPushButton(text("Wide.KeepAspect"));
  keepAspect_->setObjectName("wideKeepAspect");
  keepAspect_->setCheckable(true);
  keepAspect_->setChecked(true);
  keepAspect_->setToolTip(text("Wide.KeepAspect.Tip"));
  nativeSize_ = new QPushButton(text("Wide.Native"));
  nativeSize_->setObjectName("wideNative");
  nativeSize_->setToolTip(text("Wide.Native.Tip"));
  auto *sizeButtons = new QHBoxLayout;
  sizeButtons->setSpacing(6);
  sizeButtons->addWidget(keepAspect_, 1);
  sizeButtons->addWidget(nativeSize_);
  panel->addLayout(sizeButtons);
  fitSource_ = new QPushButton(text("Wide.FitSource"));
  fitSource_->setObjectName("wideFitSource");
  fitSource_->setToolTip(text("Wide.FitSource.Tip"));
  panel->addWidget(fitSource_);
  fit_ = new QComboBox;
  fit_->setObjectName("wideFit");
  fit_->addItem(text("Settings.Fit.Fit"), QStringLiteral("fit"));
  fit_->addItem(text("Settings.Fit.Fill"), QStringLiteral("fill"));
  fit_->addItem(text("Settings.Fit.Stretch"), QStringLiteral("stretch"));
  occupy_ = new QComboBox;
  occupy_->setObjectName("wideOccupy");
  occupy_->setToolTip(text("Wide.Occupy.Tip"));
  align_ = new QPushButton(text("Wide.Align"));
  align_->setObjectName("wideAlign");
  align_->setToolTip(text("Wide.Align.Tip"));
  panel->addSpacing(4);
  panel->addWidget(heading(text("Settings.Fit")));
  panel->addWidget(fit_);
  panel->addSpacing(4);
  panel->addWidget(heading(text("Wide.Occupy")));
  auto *placeButtons = new QHBoxLayout;
  placeButtons->setSpacing(6);
  placeButtons->addWidget(occupy_, 1);
  placeButtons->addWidget(align_);
  panel->addLayout(placeButtons);
  // Crop, in the source's own pixels: the same numbers as OBS's. Left and right, top and bottom.
  const auto cropBox = [&](const char *name, const QString &tip) {
    auto *box = spin(0, maxSurfacePixels, name);
    box->setToolTip(tip);
    return box;
  };
  cropLeft_ = cropBox("wideCropLeft", text("Wide.Crop.Left"));
  cropTop_ = cropBox("wideCropTop", text("Wide.Crop.Top"));
  cropRight_ = cropBox("wideCropRight", text("Wide.Crop.Right"));
  cropBottom_ = cropBox("wideCropBottom", text("Wide.Crop.Bottom"));
  panel->addSpacing(4);
  auto *cropTitle = heading(text("Wide.Crop"));
  cropTitle->setToolTip(text("Wide.Crop.Tip"));
  panel->addWidget(cropTitle);
  auto *crop = new QGridLayout;
  crop->setHorizontalSpacing(6);
  crop->setVerticalSpacing(6);
  crop->addWidget(new QLabel(text("Wide.Crop.L")), 0, 0);
  crop->addWidget(cropLeft_, 0, 1);
  crop->addWidget(new QLabel(text("Wide.Crop.R")), 0, 2);
  crop->addWidget(cropRight_, 0, 3);
  crop->addWidget(new QLabel(text("Wide.Crop.T")), 1, 0);
  crop->addWidget(cropTop_, 1, 1);
  crop->addWidget(new QLabel(text("Wide.Crop.B")), 1, 2);
  crop->addWidget(cropBottom_, 1, 3);
  crop->setColumnStretch(1, 1);
  crop->setColumnStretch(3, 1);
  panel->addLayout(crop);
  panel->addStretch(1);
  body->addWidget(inspector);
  layout->addLayout(body, 1);
  // The on-air note beside the buttons, not on a line of its own.
  auto *bottom = new QHBoxLayout;
  bottom->setSpacing(6);
  onAir_ = new QLabel(text("Wide.OnAir"));
  onAir_->setObjectName("wideOnAir");
  onAir_->setStyleSheet(QStringLiteral("color: #e8930f;"));
  onAir_->setWordWrap(true);
  bottom->addWidget(onAir_, 1);
  // The suite's editor buttons, as QuickOverlay's and TimeManager's: changes are live, Undo
  // changes puts back what there was, Close keeps them.
  auto *revert = new QPushButton(text("Editor.Revert"));
  revert->setObjectName("editorRevert");
  revert->setToolTip(text("Editor.Revert.Tip"));
  revert->setAutoDefault(false);
  auto *close = new QPushButton(text("Editor.Close"));
  close->setObjectName("editorClose");
  close->setAutoDefault(false);
  connect(revert, &QPushButton::clicked, this, &WideSceneEditor::revert);
  connect(close, &QPushButton::clicked, this, &WideSceneEditor::accept);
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
    layer_ = current() && !current()->layers.isEmpty() ? int(current()->layers.size()) - 1 : -1;
    refresh();
  });
  connect(name_, &QLineEdit::textEdited, this, [this](const QString &name) {
    if (!current() || name.simplified().isEmpty())
      return; // A wide scene always has a name: an empty field keeps the last one.
    current()->name = name.simplified();
    const QSignalBlocker blocker(list_);
    list_->setItemText(index_, current()->name);
    apply();
  });
  connect(canvas_, &QComboBox::activated, this, [this] {
    if (updating_ || !current())
      return;
    current()->canvasId = canvas_->currentData().toString();
    current()->size = sizeOf(*current());
    apply();
    refresh();
  });
  connect(add, &QPushButton::clicked, this, [this] { newScene(false); });
  connect(copy_, &QPushButton::clicked, this, [this] { newScene(true); });
  connect(delete_, &QPushButton::clicked, this, &WideSceneEditor::deleteScene);
  connect(add_, &QPushButton::clicked, this, [this] {
    // Scenes, then sources: what the matrix offers, but never another wide scene.
    QMenu menu(this);
    for (const auto &input : controller_->inputs()) {
      if (input.wide)
        continue;
      auto *action = menu.addAction(QStringLiteral("%1 · %2").arg(input.scene ? text("Input.Scene") : text("Input.Source"), input.name));
      connect(action, &QAction::triggered, this, [this, input] { addLayer(input); });
    }
    menu.exec(add_->mapToGlobal(QPoint(0, add_->height())));
  });
  connect(remove_, &QPushButton::clicked, this, [this] {
    if (!current() || layer_ < 0)
      return;
    current()->layers.removeAt(layer_);
    layer_ = std::min(layer_, int(current()->layers.size()) - 1);
    apply();
    refresh();
  });
  connect(up_, &QPushButton::clicked, this, [this] { moveLayer(1); });
  connect(down_, &QPushButton::clicked, this, [this] { moveLayer(-1); });
  connect(layers_, &QListWidget::currentRowChanged, this, [this](int row) {
    if (updating_ || !current() || row < 0)
      return;
    layer_ = int(current()->layers.size()) - 1 - row; // The list shows the front first.
    refresh();
  });
  connect(view_, &LayerView::selectedChanged, this, [this](int index) {
    layer_ = index;
    refresh();
  });
  connect(view_, &LayerView::changed, this, [this](int index, const QRect &rect, const QMargins &crop) {
    if (!current() || index < 0 || index >= current()->layers.size())
      return;
    layer_ = index;
    current()->layers[index].rect = rect;
    current()->layers[index].crop = crop;
    refreshSelection();
  });
  connect(view_, &LayerView::dropped, this, [this] {
    apply();
    refresh();
  });
  const auto edited = [this](QSpinBox *box) {
    if (updating_ || !current() || layer_ < 0)
      return;
    QSize size(width_->value(), height_->value());
    // With the proportions kept, the other side follows the one typed.
    if (keepAspect_->isChecked() && (box == width_ || box == height_))
      size = LayerView::withAspect(contentOf(current()->layers[layer_]), size.width(), size.height(), box == width_);
    setLayerRect(QRect(QPoint(x_->value(), y_->value()), size));
  };
  for (auto *box : {x_, y_, width_, height_})
    connect(box, &QSpinBox::editingFinished, this, [edited, box] { edited(box); });
  for (auto *box : {cropLeft_, cropTop_, cropRight_, cropBottom_})
    connect(box, &QSpinBox::editingFinished, this, [this] {
      if (!updating_)
        setLayerCrop(QMargins(cropLeft_->value(), cropTop_->value(), cropRight_->value(), cropBottom_->value()));
    });
  connect(keepAspect_, &QPushButton::toggled, view_, &LayerView::setKeepAspect);
  connect(nativeSize_, &QPushButton::clicked, this, [this] {
    // One source pixel per canvas pixel, around the same centre.
    if (!current() || layer_ < 0)
      return;
    const auto &l = current()->layers[layer_];
    const QSize content = contentOf(l);
    if (content.isEmpty())
      return;
    QRect rect(QPoint(0, 0), content);
    rect.moveCenter(l.rect.center());
    setLayerRect(rect);
  });
  connect(fitSource_, &QPushButton::clicked, this, [this] {
    // The rectangle shrinks onto the picture: no bands, and nothing moves on screen.
    if (!current() || layer_ < 0)
      return;
    const auto &l = current()->layers[layer_];
    const QSize content = contentOf(l);
    if (content.isEmpty())
      return;
    setLayerRect(LayerView::placed(l.rect, content, QStringLiteral("fit")).toRect());
  });
  connect(align_, &QPushButton::clicked, this, &WideSceneEditor::showAlignMenu);
  connect(fit_, &QComboBox::currentIndexChanged, this, [this] {
    if (updating_ || !current() || layer_ < 0)
      return;
    current()->layers[layer_].fit = fit_->currentData().toString();
    apply();
  });
  connect(occupy_, &QComboBox::activated, this, [this](int index) {
    if (updating_ || index <= 0)
      return;
    setLayerRect(occupy_->itemData(index).toRect());
  });

  // A media that was not playing: its size arrives a moment later, and proportions follow it.
  connect(controller_->engine(), &VideoEngine::sourceSizesKnown, this, &WideSceneEditor::refresh);
  index_ = working_.isEmpty() ? -1 : 0;
  layer_ = current() && !current()->layers.isEmpty() ? int(current()->layers.size()) - 1 : -1;
  refresh();
  resize(940, 560);
}
WideScene *WideSceneEditor::current()
{
  return index_ >= 0 && index_ < working_.size() ? &working_[index_] : nullptr;
}
const Canvas *WideSceneEditor::canvasOf(const WideScene &scene) const
{
  for (const auto &c : controller_->canvases())
    if (c.id == scene.canvasId)
      return &c;
  return nullptr;
}
QSize WideSceneEditor::sizeOf(const WideScene &scene) const
{
  return controller_->wideSceneSize(scene);
}
void WideSceneEditor::apply()
{
  controller_->setWideScenes(working_);
}
void WideSceneEditor::refresh()
{
  updating_ = true;
  list_->clear();
  for (const auto &w : working_)
    list_->addItem(w.name);
  list_->setCurrentIndex(index_);
  list_->setEnabled(!working_.isEmpty());
  auto *w = current();
  name_->setEnabled(w);
  name_->setText(w ? w->name : QString());
  copy_->setEnabled(w);
  delete_->setEnabled(w);
  canvas_->clear();
  for (const auto &c : controller_->canvases())
    canvas_->addItem(c.name, c.id);
  canvas_->setEnabled(w && canvas_->count() > 0);
  if (w)
    canvas_->setCurrentIndex(canvas_->findData(w->canvasId));
  const QSize size = w ? sizeOf(*w) : QSize();
  size_->setText(!w ? text("Wide.None") : text("Wide.Size").arg(size.width()).arg(size.height()));
  // Layers, front first.
  layers_->clear();
  QVector<LayerView::Item> items;
  if (w) {
    for (const auto &l : w->layers) {
      const bool present = std::any_of(controller_->inputs().begin(), controller_->inputs().end(),
                                       [&](const Input &i) { return i.uuid == l.sourceUuid; });
      items.append({l.rect, l.sourceName, !present, present ? controller_->sourceSize(l.sourceUuid) : QSize(), l.crop, l.fit});
    }
    for (int i = int(w->layers.size()) - 1; i >= 0; --i) {
      auto *item = new QListWidgetItem(items[i].missing ? text("Wide.Missing").arg(w->layers[i].sourceName) : w->layers[i].sourceName);
      layers_->addItem(item);
    }
    if (layer_ >= 0)
      layers_->setCurrentRow(int(w->layers.size()) - 1 - layer_);
  }
  layers_->setEnabled(w);
  add_->setEnabled(w);
  // The canvas's outputs, as guides and as places to fill.
  QVector<LayerView::Guide> guides;
  occupy_->clear();
  occupy_->addItem(text("Wide.Occupy.Choose"));
  occupy_->addItem(text("Wide.Occupy.Canvas"), QRect(QPoint(0, 0), size));
  if (const auto *c = w ? canvasOf(*w) : nullptr) {
    const QRect bounds = c->bounds();
    for (const auto &m : c->members) {
      const QRect place = m.rect.translated(-bounds.topLeft());
      const QString title = controller_->outputTitle(m.displayId).isEmpty() ? m.displayId : controller_->outputTitle(m.displayId);
      guides.append({place, title});
      occupy_->addItem(text("Wide.Occupy.Output").arg(title), place);
    }
  }
  view_->setScene(size, guides, items, layer_);
  onAir_->setVisible(w && controller_->onAir(wideRoute(w->id)));
  updating_ = false;
  refreshSelection();
}
void WideSceneEditor::refreshSelection()
{
  updating_ = true;
  auto *w = current();
  const bool has = w && layer_ >= 0 && layer_ < w->layers.size();
  for (QWidget *control : std::initializer_list<QWidget *>{x_, y_, width_, height_, fit_, occupy_, remove_, align_})
    control->setEnabled(has);
  const QSize source = has ? controller_->sourceSize(w->layers[layer_].sourceUuid) : QSize();
  const QSize content = has ? contentOf(w->layers[layer_]) : QSize();
  for (QWidget *control : std::initializer_list<QWidget *>{cropLeft_, cropTop_, cropRight_, cropBottom_})
    control->setEnabled(has && !source.isEmpty());
  nativeSize_->setEnabled(!content.isEmpty());
  fitSource_->setEnabled(!content.isEmpty());
  if (!has) {
    scale_->clear();
  } else if (content.isEmpty()) {
    scale_->setText(text("Wide.Scale.Unknown"));
  } else {
    // How large the picture is drawn, against its own pixels: over 100% it is enlarged.
    const auto &l = w->layers[layer_];
    const QRectF shown = LayerView::placed(l.rect, content, l.fit);
    const int sx = int(std::lround(100.0 * shown.width() / content.width()));
    const int sy = int(std::lround(100.0 * shown.height() / content.height()));
    const QString scale = sx == sy ? QStringLiteral("%1%").arg(sx) : QStringLiteral("%1% × %2%").arg(sx).arg(sy);
    scale_->setText(content == source ? text("Wide.Scale").arg(source.width()).arg(source.height()).arg(scale)
                                      : text("Wide.Scale.Cropped").arg(source.width()).arg(source.height()).arg(content.width()).arg(content.height()).arg(scale));
    scale_->setStyleSheet(std::max(sx, sy) > 100 ? QStringLiteral("color: #e8930f;") : QString());
  }
  up_->setEnabled(has && layer_ < w->layers.size() - 1);
  down_->setEnabled(has && layer_ > 0);
  if (has) {
    const auto &l = w->layers[layer_];
    x_->setValue(l.rect.x());
    y_->setValue(l.rect.y());
    width_->setValue(l.rect.width());
    height_->setValue(l.rect.height());
    fit_->setCurrentIndex(std::max(0, fit_->findData(l.fit)));
    cropLeft_->setValue(l.crop.left());
    cropTop_->setValue(l.crop.top());
    cropRight_->setValue(l.crop.right());
    cropBottom_->setValue(l.crop.bottom());
  }
  occupy_->setCurrentIndex(0);
  updating_ = false;
}
void WideSceneEditor::newScene(bool copy)
{
  WideScene scene;
  if (copy && current())
    scene = *current();
  int number = 1;
  const auto taken = [this](const QString &id) {
    return std::any_of(working_.begin(), working_.end(), [&](const WideScene &w) { return w.id == id; }) ||
      std::any_of(original_.begin(), original_.end(), [&](const WideScene &w) { return w.id == id; });
  };
  while (taken(QStringLiteral("wide:%1").arg(number)))
    ++number;
  scene.id = QStringLiteral("wide:%1").arg(number);
  scene.name = copy && current() ? text("Wide.CopyName").arg(current()->name) : text("Wide.DefaultName").arg(number);
  if (!copy) {
    // On the canvas being edited, else the first one.
    const auto &canvases = controller_->canvases();
    scene.canvasId = canvases.isEmpty() ? QString() : canvases.front().id;
    scene.size = canvases.isEmpty() ? QSize(1920, 1080) : canvases.front().bounds().size();
  }
  working_.append(scene);
  index_ = int(working_.size()) - 1;
  layer_ = scene.layers.isEmpty() ? -1 : int(scene.layers.size()) - 1;
  apply();
  refresh();
  name_->setFocus();
  name_->selectAll();
}
void WideSceneEditor::deleteScene()
{
  if (!current())
    return;
  working_.removeAt(index_);
  index_ = std::min(index_, int(working_.size()) - 1);
  layer_ = current() && !current()->layers.isEmpty() ? int(current()->layers.size()) - 1 : -1;
  apply();
  refresh();
}
void WideSceneEditor::addLayer(const Input &input)
{
  auto *w = current();
  if (!w)
    return;
  // On top, at its own size in the middle of the canvas, or fitted into it when larger: what
  // the rectangle shows is then exactly the source. Without a known size, over the whole scene.
  const QRect whole(QPoint(0, 0), sizeOf(*w));
  QRect rect = whole;
  if (const QSize size = controller_->sourceSize(input.uuid); !size.isEmpty()) {
    rect = size.width() <= whole.width() && size.height() <= whole.height() ? QRect(QPoint(0, 0), size)
                                                                           : LayerView::placed(whole, size, QStringLiteral("fit")).toRect();
    rect.moveCenter(whole.center());
  }
  w->layers.append({input.uuid, input.name, rect, QStringLiteral("fit"), {}});
  layer_ = int(w->layers.size()) - 1;
  apply();
  refresh();
}
void WideSceneEditor::moveLayer(int step)
{
  auto *w = current();
  if (!w || layer_ < 0 || layer_ + step < 0 || layer_ + step >= w->layers.size())
    return;
  std::swap(w->layers[layer_], w->layers[layer_ + step]);
  layer_ += step;
  apply();
  refresh();
}
void WideSceneEditor::setLayerRect(const QRect &rect)
{
  auto *w = current();
  if (!w || layer_ < 0 || layer_ >= w->layers.size() || rect.isEmpty())
    return;
  w->layers[layer_].rect = rect;
  apply();
  refresh();
}
void WideSceneEditor::setLayerCrop(const QMargins &crop)
{
  auto *w = current();
  if (!w || layer_ < 0 || layer_ >= w->layers.size())
    return;
  auto &l = w->layers[layer_];
  const QSize source = controller_->sourceSize(l.sourceUuid);
  if (source.isEmpty())
    return;
  // Never everything: at least a few pixels of the source stay.
  QMargins c(std::max(0, crop.left()), std::max(0, crop.top()), std::max(0, crop.right()), std::max(0, crop.bottom()));
  c.setLeft(std::min(c.left(), source.width() - minimumSide));
  c.setRight(std::min(c.right(), source.width() - minimumSide - c.left()));
  c.setTop(std::min(c.top(), source.height() - minimumSide));
  c.setBottom(std::min(c.bottom(), source.height() - minimumSide - c.top()));
  // The picture keeps its scale: each edge of the rectangle moves with what is cut there.
  const QSize before = contentOf(l);
  const QMargins old = l.crop;
  l.crop = c;
  if (!before.isEmpty()) {
    const QRectF shown = LayerView::placed(l.rect, before, l.fit);
    const double sx = shown.width() / before.width(), sy = shown.height() / before.height();
    QRect r = l.rect;
    r.setLeft(r.left() + int(std::lround((c.left() - old.left()) * sx)));
    r.setTop(r.top() + int(std::lround((c.top() - old.top()) * sy)));
    r.setRight(r.right() - int(std::lround((c.right() - old.right()) * sx)));
    r.setBottom(r.bottom() - int(std::lround((c.bottom() - old.bottom()) * sy)));
    if (r.width() >= minimumSide && r.height() >= minimumSide)
      l.rect = r;
  }
  apply();
  refresh();
}
QSize WideSceneEditor::contentOf(const WideLayer &layer) const
{
  return LayerView::Item{QRect(), QString(), false, controller_->sourceSize(layer.sourceUuid), layer.crop, layer.fit}.content();
}
void WideSceneEditor::align(const QRect &target, int how)
{
  auto *w = current();
  if (!w || layer_ < 0 || layer_ >= w->layers.size())
    return;
  QRect r = w->layers[layer_].rect;
  switch (how) {
  case 0: r.moveLeft(target.left()); break;
  case 1: r.moveLeft(target.x() + (target.width() - r.width()) / 2); break;
  case 2: r.moveLeft(target.x() + target.width() - r.width()); break;
  case 3: r.moveTop(target.top()); break;
  case 4: r.moveTop(target.y() + (target.height() - r.height()) / 2); break;
  case 5: r.moveTop(target.y() + target.height() - r.height()); break;
  default:
    r.moveLeft(target.x() + (target.width() - r.width()) / 2);
    r.moveTop(target.y() + (target.height() - r.height()) / 2);
    break;
  }
  setLayerRect(r);
}
void WideSceneEditor::showAlignMenu()
{
  auto *w = current();
  if (!w || layer_ < 0)
    return;
  QMenu menu(this);
  const auto section = [&](const QString &title, const QRect &target) {
    QMenu *sub = menu.addMenu(title);
    const QString names[] = {text("Wide.Align.Left"), text("Wide.Align.CentreH"), text("Wide.Align.Right"), text("Wide.Align.Top"),
                             text("Wide.Align.CentreV"), text("Wide.Align.Bottom"), text("Wide.Align.Centre")};
    for (int how = 0; how < 7; ++how) {
      if (how == 3 || how == 6)
        sub->addSeparator();
      connect(sub->addAction(names[how]), &QAction::triggered, this, [this, target, how] { align(target, how); });
    }
  };
  section(text("Wide.Occupy.Canvas"), QRect(QPoint(0, 0), sizeOf(*w)));
  if (const auto *c = canvasOf(*w)) {
    const QRect bounds = c->bounds();
    for (const auto &m : c->members) {
      const QString title = controller_->outputTitle(m.displayId).isEmpty() ? m.displayId : controller_->outputTitle(m.displayId);
      section(text("Wide.Occupy.Output").arg(title), m.rect.translated(-bounds.topLeft()));
    }
  }
  menu.exec(align_->mapToGlobal(QPoint(0, align_->height())));
}
void WideSceneEditor::accept()
{
  controller_->setWideScenes(working_);
  QDialog::accept();
}
void WideSceneEditor::reject()
{
  accept(); // Esc and the close box keep what is on air, as Close.
}
void WideSceneEditor::revert()
{
  working_ = original_;
  controller_->setWideScenes(original_);
  refresh();
}
} // namespace matrix
