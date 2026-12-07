// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#include "matrix-dock.hpp"
#include "about.hpp"
#include "canvas-editor.hpp"
#include "multiview-editor.hpp"
#include "wide-scene-editor.hpp"
#include "text.hpp"
#include <QDesktopServices>
#include <QUrl>
#include <QActionGroup>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QWidgetAction>
#include <QMessageBox>
#include <QScreen>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QTextLayout>
#include <QTextOption>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

namespace matrix {
namespace {
constexpr int Selected = Qt::UserRole + 1;
constexpr int Live = Qt::UserRole + 2;
constexpr int PresetName = Qt::UserRole + 3;
constexpr int Active = Qt::UserRole + 4;
constexpr int Pending = Qt::UserRole + 5;  // Crosspoint prepared for the next TAKE.
constexpr int Prepared = Qt::UserRole + 6; // Preset that the next TAKE puts on air.
constexpr int Kind = Qt::UserRole + 7;     // "Scena" or "Fonte", drawn in grey before the name.
constexpr int Unavailable = Qt::UserRole + 8; // A crosspoint that cannot be: a source on Program.
constexpr int ContentIcons = Qt::UserRole + 9;   // A preset's title, timer and cue icons, drawn after the name.
constexpr int ContentMissing = Qt::UserRole + 10; // One of them is not in its plugin (any more).
// The Program column's id among the outputs' display ids.
const QString programColumnId = QStringLiteral("obs:program");
// The panel's own look, from the approved draft: a dark blue-grey, with colour kept for state.
// It does not follow the OBS theme, so it stays the same on light themes too.
namespace look {
const QColor surface(0x2D, 0x2F, 0x37);
const QColor surfaceHigh(0x38, 0x3B, 0x45);
const QColor line(0x3F, 0x42, 0x4E);
const QColor text(0xE9, 0xEA, 0xF0);
const QColor muted(0xA0, 0xA3, 0xB4);
const QColor ring(0x6D, 0x70, 0x80);
const QColor accent(0x4C, 0x7F, 0xE0);
const QColor faint(0x6E, 0x71, 0x80);
} // namespace look
const QColor pendingColor(0xE8, 0x93, 0x0F);
const QColor tallyColor(0xE0, 0x39, 0x3A);
const char *panelStyle = R"(
#easyMatrix, QDialog, QMenu, QMessageBox { background: #23242b; color: #e9eaf0; }
#easyMatrix { font-size: 12px; }
QLabel { color: #e9eaf0; background: transparent; }
QPushButton, QToolButton { background: #2d2f37; color: #e9eaf0; border: 1px solid #3f424e; border-radius: 4px; padding: 3px 9px; min-height: 18px; }
QPushButton:hover, QToolButton:hover { background: #383b45; }
QPushButton:disabled, QToolButton:disabled { color: #6e7180; background: #292a31; border-color: #363842; }
QPushButton:checked, QToolButton:checked { background: #383b45; border-color: #4c7fe0; }
QPushButton:focus, QToolButton:focus { border-color: #3f424e; } /* OBS's themes mark the focused button: in the suite every button looks the same. */
QPushButton:checked:focus, QToolButton:checked:focus { border-color: #4c7fe0; }
QComboBox, QLineEdit, QSpinBox, QDoubleSpinBox { background: #2d2f37; color: #e9eaf0; border: 1px solid #3f424e; border-radius: 4px; padding: 3px 6px; min-height: 18px; selection-background-color: #4c7fe0; }
QComboBox:hover, QLineEdit:hover, QSpinBox:hover, QDoubleSpinBox:hover { border-color: #4b4f5d; }
QComboBox:focus, QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus { border-color: #4c7fe0; }
QComboBox::drop-down { border: 0; width: 18px; }
QComboBox QAbstractItemView { background: #2d2f37; color: #e9eaf0; border: 1px solid #3f424e; selection-background-color: #4c7fe0; outline: 0; }
QCheckBox { color: #e9eaf0; }
QMenu { border: 1px solid #3f424e; padding: 4px; }
QMenu::item { padding: 4px 18px 4px 10px; border-radius: 3px; }
QMenu::item:selected { background: #4c7fe0; color: white; }
QMenu::item:disabled { color: #6e7180; }
QMenu::separator { height: 1px; background: #3f424e; margin: 4px 6px; }
QToolTip { background: #1a1b21; color: #e9eaf0; border: 1px solid #3f424e; }
QTableWidget { background: #1c1d23; color: #e9eaf0; border: 1px solid #3f424e; border-radius: 4px; gridline-color: transparent; outline: 0; }
QTableWidget::item { padding: 0 8px; }
QTableWidget::item:selected { background: transparent; }
QHeaderView { background: #1c1d23; border: 0; }
QHeaderView::section { background: #23242b; color: #a0a3b4; border: 0; border-right: 1px solid #2d2f37; border-bottom: 1px solid #3f424e; padding: 4px 6px; font-weight: 600; } /* The suite's table heading, as the Scaletta's. */
#viewSwitch QToolButton { background: transparent; border-radius: 0; padding: 0; min-width: 30px; max-width: 30px; min-height: 24px; max-height: 24px; }
#viewSwitch QToolButton:hover { background: #2d2f37; }
#viewSwitch QToolButton:checked { background: #383b45; border-color: #3f424e; }
#viewSwitch #matrixView { border-top-left-radius: 5px; border-bottom-left-radius: 5px; }
#viewSwitch #presetView { border-top-right-radius: 5px; border-bottom-right-radius: 5px; border-left: 0; min-width: 31px; max-width: 31px; } /* Shares its left border: as wide as the other. */
QListWidget { background: transparent; border: 0; outline: 0; }
QScrollArea { background: transparent; border: 0; }
QScrollArea > QWidget > QWidget { background: transparent; }
QScrollBar:vertical { background: transparent; width: 8px; margin: 0; }
QScrollBar::handle:vertical { background: #3f424e; border-radius: 4px; min-height: 24px; }
QScrollBar:horizontal { background: transparent; height: 8px; margin: 0; }
QScrollBar::handle:horizontal { background: #3f424e; border-radius: 4px; min-width: 24px; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
#modeSwitch QToolButton { background: transparent; color: #a0a3b4; border-radius: 0; padding: 0; min-width: 30px; max-width: 30px; min-height: 24px; max-height: 24px; }
#modeSwitch QToolButton:hover { background: #2d2f37; }
#modeSwitch #directToggle { border-top-left-radius: 5px; border-bottom-left-radius: 5px; }
#modeSwitch #takeToggle { border-top-right-radius: 5px; border-bottom-right-radius: 5px; border-left: 0; min-width: 31px; max-width: 31px; }
#modeSwitch QToolButton:checked { background: #383b45; color: #e9eaf0; border-color: #3f424e; }
#modeSwitch #takeToggle:checked { background: #e8930f; color: #1b1305; border-color: #e8930f; font-weight: 600; }
#take { font-weight: 700; }
#take:enabled { background: #e0393a; border-color: #e0393a; color: white; }
#take:enabled:hover { background: #ef4a4b; }
#outputsToggle { background: transparent; border: 0; padding: 3px 4px; font-weight: 600; }
#outputsToggle:hover { background: #2d2f37; }
QPushButton[iconOnly="true"] { padding: 0; min-width: 24px; max-width: 24px; min-height: 24px; max-height: 24px; }
#outputRow { border-radius: 4px; }
#outputRow QPushButton { margin: 0; } /* OBS themes add margins to buttons: here they would cut them, in a row of fixed height. */
#outputRow:hover { background: rgba(255,255,255,0.03); }
#outputName { font-weight: 600; }
#outputRow[tally="off"] #outputName { color: #6e7180; }
#tally { border-radius: 1px; background: transparent; border: 1px solid #4a4d5a; margin: 1px 0; }
#tally[tally="live"] { background: #e0393a; border-color: #e0393a; }
#tally[tally="start"] { background: rgba(224,57,58,0.45); border-color: transparent; }
#tally[tally="warn"] { background: #e8930f; border-color: #e8930f; }
#tally[tally="error"] { background: #e0393a; border-color: #e0393a; }
#tally[tally="off"] { border-style: dotted; }
#versionLabel { color: #a0a3b4; font-size: 11px; font-family: Menlo, monospace; }
#notice { color: #a0a3b4; font-size: 11px; }
)";

class CrosspointDelegate final : public QStyledItemDelegate {
public:
  using QStyledItemDelegate::QStyledItemDelegate;
  void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
  {
    if (index.column() == 0) {
      // Grey type, then the name, as in the draft: "Scena  Palco largo".
      p->save();
      if (option.state & QStyle::State_MouseOver)
        p->fillRect(option.rect, QColor(255, 255, 255, 9));
      QRect room = option.rect.adjusted(8, 0, -6, 0);
      const QString kind = index.data(Kind).toString();
      if (!kind.isEmpty()) {
        QFont small = option.font;
        small.setPointSizeF(option.font.pointSizeF() * 0.85);
        p->setFont(small);
        p->setPen(look::muted);
        p->drawText(room, Qt::AlignLeft | Qt::AlignVCenter, kind);
        room.setLeft(room.left() + QFontMetrics(small).horizontalAdvance(kind) + 5);
      }
      p->setFont(option.font);
      p->setPen(look::text);
      p->drawText(room, Qt::AlignLeft | Qt::AlignVCenter,
                  option.fontMetrics.elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight, room.width()));
      p->restore();
      return;
    }
    if (index.data(Unavailable).toBool())
      return; // Only OBS scenes go on Program: nothing to click here.
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    const bool pending = index.data(Pending).toBool();
    // Prepared crosspoints look like selected ones, in orange: one visual language.
    const bool selected = index.data(Selected).toBool() || pending;
    const QColor accent = pending ? pendingColor : index.data(Live).toBool() ? tallyColor : look::accent;
    if (option.state & QStyle::State_MouseOver)
      p->fillRect(option.rect, QColor(255, 255, 255, 9));
    const QPointF center = QRectF(option.rect).center();
    p->setPen(QPen(selected ? accent : look::ring, selected ? 1.5 : 1.3));
    p->setBrush(selected ? accent : QColor(Qt::transparent));
    p->drawEllipse(center, 8.5, 8.5);
    if (selected) {
      QPen tick(Qt::white, 2.1);
      tick.setCapStyle(Qt::RoundCap);
      tick.setJoinStyle(Qt::RoundJoin);
      p->setPen(tick);
      const QPointF points[] = {center + QPointF(-3.6, 0.3), center + QPointF(-1.0, 2.9), center + QPointF(3.8, -2.4)};
      p->drawPolyline(points, 3);
    }
    if (option.state & QStyle::State_HasFocus) {
      p->setBrush(Qt::NoBrush);
      p->setPen(QPen(look::accent, 1));
      p->drawRect(option.rect.adjusted(1, 1, -2, -2));
    }
    p->restore();
  }
};
// Presets are drawn the same way in list and grid: what is on air has a red border, as in the
// whole suite.
class PresetDelegate final : public QStyledItemDelegate {
public:
  using QStyledItemDelegate::QStyledItemDelegate;
  void setTiles(bool tiles) { tiles_ = tiles; }
  QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
  {
    return tiles_ ? QSize(144, 56) : QSize(QStyledItemDelegate::sizeHint(option, index).width(), 36);
  }
  void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
  {
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    const bool active = index.data(Active).toBool();
    const bool prepared = !active && index.data(Prepared).toBool();
    const QRectF tile = QRectF(option.rect).adjusted(2, 2, -2, -2);
    const QColor fill = option.state & QStyle::State_MouseOver ? look::surfaceHigh : look::surface;
    const bool thick = active || prepared;
    p->setPen(QPen(active ? tallyColor : prepared ? pendingColor
                   : option.state & QStyle::State_Selected ? look::accent : look::line, thick ? 2 : 1));
    p->setBrush(fill);
    p->drawRoundedRect(thick ? tile.adjusted(0.5, 0.5, -0.5, -0.5) : tile, 5, 5);
    QFont font = option.font;
    font.setBold(active);
    p->setFont(font);
    p->setPen(look::text);
    const auto name = index.data(PresetName).toString();
    // A small icon for the title, the timer and the cue it brings: muted, orange when missing.
    const QPixmap icons = index.data(ContentIcons).value<QPixmap>();
    const QSizeF iconSize = icons.isNull() ? QSizeF() : icons.deviceIndependentSize();
    if (tiles_) {
      drawTwoLines(p, tile.adjusted(6, 4, -6, -4), name);
      if (!icons.isNull())
        p->drawPixmap(QPointF(tile.right() - 5 - iconSize.width(), tile.top() + 4), icons);
    } else {
      const QRectF room = tile.adjusted(10, 0, -10, 0);
      const int iconRoom = icons.isNull() ? 0 : int(iconSize.width()) + 8;
      if (!icons.isNull())
        p->drawPixmap(QPointF(room.right() - iconSize.width(), room.center().y() - iconSize.height() / 2), icons);
      p->drawText(room.adjusted(0, 0, -iconRoom, 0), Qt::AlignLeft | Qt::AlignVCenter,
                  p->fontMetrics().elidedText(name, Qt::ElideRight, int(room.width()) - iconRoom));
    }
    p->restore();
  }
private:
  // A long name wraps once, then ends in "…". The full name is in the tooltip.
  static void drawTwoLines(QPainter *p, const QRectF &room, const QString &name)
  {
    const auto metrics = p->fontMetrics();
    QTextLayout layout(name, p->font());
    QTextOption wrapping;
    wrapping.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(wrapping);
    layout.beginLayout();
    auto first = layout.createLine();
    first.setLineWidth(room.width());
    const int split = first.textLength();
    layout.endLayout();
    QString text = name;
    if (split < name.size()) {
      text = name.left(split).trimmed() + QChar('\n') +
        metrics.elidedText(name.mid(split).trimmed(), Qt::ElideRight, int(room.width()));
    }
    p->drawText(room, Qt::AlignCenter, text);
  }
  bool tiles_ = false;
};
// Re-reads the style sheet after a property the sheet selects on has changed.
void repolish(QWidget *widget)
{
  widget->style()->unpolish(widget);
  widget->style()->polish(widget);
}
void setStyleProperty(QWidget *widget, const char *name, const QString &value)
{
  if (widget->property(name).toString() == value)
    return;
  widget->setProperty(name, value);
  repolish(widget);
}
// Shortens its text to the room available: the full text stays in the tooltip.
class ElidedLabel final : public QLabel {
public:
  ElidedLabel()
  {
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    setTextFormat(Qt::PlainText);
  }
  void setFullText(const QString &text)
  {
    full_ = text;
    setToolTip(text);
    refresh();
  }
protected:
  void resizeEvent(QResizeEvent *event) override
  {
    QLabel::resizeEvent(event);
    refresh();
  }
private:
  void refresh()
  {
    const auto shown = fontMetrics().elidedText(full_, Qt::ElideRight, width());
    if (text() != shown)
      setText(shown);
  }
  QString full_;
};
// The plugin's own icons, all drawn on a 16 x 16 grid as 1.5 point lines. COLOR is filled in
// when rendered: they take the colour of the text or of a state, never the OBS theme's.
namespace icon {
#define LINE(body) "<g fill=\"none\" stroke=\"COLOR\" stroke-width=\"1.5\" stroke-linecap=\"round\" stroke-linejoin=\"round\">" body "</g>"
// The suite's play and eye, the same in every plugin: a rounded triangle, and the shape of OBS's
// visible.svg (an almond with an open centre and the pupil).
const char *play = R"(<path fill="COLOR" d="M4.5 2.6v10.8a.6.6 0 0 0 .92.5l8.3-5.4a.6.6 0 0 0 0-1L5.42 2.1a.6.6 0 0 0-.92.5z"/>)";
const char *stop = R"(<rect fill="COLOR" x="4" y="4" width="8" height="8" rx="1"/>)";
const char *gear = LINE(R"(<circle cx="8" cy="8" r="2.2"/><circle cx="8" cy="8" r="4.6"/><path d="M8 1.8v1.7M8 12.5v1.7M1.8 8h1.7M12.5 8h1.7M3.6 3.6l1.2 1.2M11.2 11.2l1.2 1.2M3.6 12.4l1.2-1.2M11.2 4.8l1.2-1.2"/>)");
const char *monitor = LINE(R"(<rect x="1.8" y="2.8" width="12.4" height="8.2" rx="1.2"/><path d="M6 13.8h4M8 11v2.8"/>)");
const char *monitorOff = LINE(R"(<rect x="1.8" y="2.8" width="12.4" height="8.2" rx="1.2"/><path d="M6 13.8h4M8 11v2.8M2.5 1.8l11 11"/>)");
const char *window = LINE(R"(<rect x="1.8" y="2.8" width="12.4" height="10.4" rx="1.2"/><path d="M1.8 5.6h12.4"/>)");
const char *warning = LINE(R"(<path d="M8 2.2l6.2 11H1.8z"/><path d="M8 6.5v3"/><circle cx="8" cy="11.4" r=".4"/>)");
const char *clock = LINE(R"(<circle cx="8" cy="8" r="6"/><path d="M8 4.6V8l2.4 1.6"/>)");
const char *plus = LINE(R"(<path d="M8 3v10M3 8h10"/>)");
const char *save = LINE(R"(<path d="M2.5 3.5a1 1 0 0 1 1-1h7.5l2.5 2.5v7.5a1 1 0 0 1-1 1h-9a1 1 0 0 1-1-1z"/><path d="M5 2.5v3h5v-3M5 13.5v-4h6v4"/>)");
const char *trash = LINE(R"(<path d="M2.5 4.2h11M6.2 4.2V2.6h3.6v1.6M3.8 4.2l.7 9.2h7l.7-9.2M6.6 6.8v4.2M9.4 6.8v4.2"/>)");
const char *filter = LINE(R"(<path d="M2 3h12l-4.6 5.4v4.4l-2.8 1.2V8.4z"/>)");
const char *eye =
  R"(<path fill="COLOR" fill-rule="evenodd" d="M8 2a8 8 0 0 0-7.74 6.01A8 8 0 0 0 8 14a8 8 0 0 0 7.74-6.01A8 8 0 0 0 8 2zm0 2a4 4 0 1 1 0 8 4 4 0 0 1 0-8z"/><circle fill="COLOR" cx="8" cy="8" r="2"/>)";
const char *info = LINE(R"(<circle cx="8" cy="8" r="6.2"/><path d="M8 7.2v4.2"/><circle cx="8" cy="4.9" r=".45"/>)");
const char *multiview = LINE(R"(<rect x="1.8" y="2.8" width="5.4" height="4.4" rx=".8"/><rect x="8.8" y="2.8" width="5.4" height="4.4" rx=".8"/><rect x="1.8" y="8.8" width="5.4" height="4.4" rx=".8"/><rect x="8.8" y="8.8" width="5.4" height="4.4" rx=".8"/>)");
const char *layers = LINE(R"(<path d="M8 2.2l6 3.1-6 3.1-6-3.1z"/><path d="M2 8.2l6 3.1 6-3.1M2 11l6 3.1 6-3.1"/>)");
const char *options = LINE(R"(<path d="M2.5 4.5h11M2.5 11.5h11"/><circle cx="5.5" cy="4.5" r="1.6"/><circle cx="10.5" cy="11.5" r="1.6"/>)");
const char *canvas = LINE(R"(<rect x="1.4" y="4" width="6.6" height="8" rx=".8"/><rect x="8" y="4" width="6.6" height="8" rx=".8"/>)");
// A preset's title: a lower third on a screen. Its timer: a stopwatch. Its cue: play, in a circle.
const char *title = R"(<g fill="none" stroke="COLOR" stroke-width="1.5" stroke-linejoin="round"><rect x="1.8" y="2.8" width="12.4" height="10.4" rx="1.2"/></g><rect fill="COLOR" x="3.6" y="8.6" width="7.4" height="2.6" rx=".6"/>)";
const char *timer = LINE(R"(<circle cx="8" cy="9.2" r="5"/><path d="M8 9.2V6.6M6.4 2.2h3.2M12 4.9l1.1-1.1"/>)");
const char *cue = LINE(R"(<circle cx="8" cy="8" r="6.2"/>)") R"(<path fill="COLOR" d="M6.4 5.2v5.6a.4.4 0 0 0 .62.34l4.3-2.8a.4.4 0 0 0 0-.68l-4.3-2.8a.4.4 0 0 0-.62.34z"/>)";
// Freeze: a snowflake, the picture held still.
const char *freeze = LINE(R"(<path d="M8 1.8v12.4M2.6 4.9l10.8 6.2M2.6 11.1l10.8-6.2M6.3 2.8L8 4.4l1.7-1.6M6.3 13.2L8 11.6l1.7 1.6"/>)");
const char *pattern = LINE(R"(<rect x="1.8" y="2.8" width="12.4" height="10.4" rx="1.2"/><path d="M5.9 2.8v10.4M10.1 2.8v10.4"/>)");
// Diretta: straight on air. Preview: stops at the bar, goes on with TAKE.
const char *direct = LINE(R"(<path d="M2 8h11M9.5 4.5L13 8l-3.5 3.5"/>)");
const char *preview = LINE(R"(<path d="M1.5 8h4.5M8 3.5v9M10 8h4.5M12 6l2 2-2 2"/>)");
// Undo: what is prepared goes back to what is on air.
const char *undo = LINE(R"(<path d="M4.2 6.2h6.1a3.2 3.2 0 0 1 0 6.4H7"/><path d="M6.6 3.8L4.2 6.2l2.4 2.4"/>)");
#undef LINE
} // namespace icon
// Rendered through Qt's SVG image plugin, which OBS ships. A null pixmap means it is missing.
// What the panel says and shows for each kind a preset can bring. Keys written out in full, so the
// locale test finds them.
struct KindLook {
  QString save, saveTip; // The save dialog's offer ("%1": the item's name) and its tooltip.
  QString menu;          // The preset menu's submenu.
  QString label;         // The tooltip's "Title: …".
  QString objectSuffix;  // presetTitle, presetMenuTitle…
  const char *mark;      // The preset list's small icon.
};
KindLook kindLook(SuiteContent kind)
{
  switch (kind) {
  case SuiteContent::Title:
    return {text("Presets.Save.Title"), text("Presets.Save.Title.Tip"), text("Presets.Menu.Title"), text("Presets.Content.Title"),
            QStringLiteral("Title"), icon::title};
  case SuiteContent::Timer:
    return {text("Presets.Save.Timer"), text("Presets.Save.Timer.Tip"), text("Presets.Menu.Timer"), text("Presets.Content.Timer"),
            QStringLiteral("Timer"), icon::timer};
  case SuiteContent::Cue:
    return {text("Presets.Save.Cue"), text("Presets.Save.Cue.Tip"), text("Presets.Menu.Cue"), text("Presets.Content.Cue"),
            QStringLiteral("Cue"), icon::cue};
  }
  return {};
}
QPixmap svgPixmap(const char *body, const QColor &color, int points = 16)
{
  const int side = points * 2; // Drawn at 2x; Qt scales it down on standard screens.
  const QByteArray svg = QByteArray("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 16 16\" width=\"") +
    QByteArray::number(side) + "\" height=\"" + QByteArray::number(side) + "\">" +
    QByteArray(body).replace("COLOR", color.name().toLatin1()) + "</svg>";
  QPixmap pixmap;
  if (!pixmap.loadFromData(svg, "SVG"))
    return {};
  pixmap.setDevicePixelRatio(2.0);
  return pixmap;
}
QIcon svgIcon(const char *body, const QColor &color)
{
  const auto pixmap = svgPixmap(body, color);
  return pixmap.isNull() ? QIcon() : QIcon(pixmap);
}
// Text colour, and a faint version for disabled buttons.
QIcon lineIcon(const char *body)
{
  QIcon result;
  const auto normal = svgPixmap(body, look::text);
  if (normal.isNull())
    return result;
  result.addPixmap(normal, QIcon::Normal);
  result.addPixmap(svgPixmap(body, look::faint), QIcon::Disabled);
  return result;
}
// Square 26 x 26 icon button, fixed in the style sheet too, so no theme can stretch it.
QPushButton *iconButton(const char *body, const QString &description = QString(), const QString &fallbackText = QString())
{
  auto *button = new QPushButton;
  button->setProperty("iconOnly", true);
  button->setIcon(lineIcon(body));
  if (button->icon().isNull()) // Without the SVG plugin: a letter rather than a blank button.
    button->setText(fallbackText);
  button->setToolTip(description);
  button->setAccessibleName(description);
  button->setIconSize(QSize(14, 14));
  button->setFixedSize(26, 26);
  return button;
}
QString patternName(TestPattern pattern)
{
  switch (pattern) {
  case TestPattern::Bars:
    return text("Pattern.Bars");
  case TestPattern::Grid:
    return text("Pattern.Grid");
  case TestPattern::Identify:
    return text("Pattern.Identify");
  case TestPattern::None:
    break;
  }
  return text("Pattern.None");
}
// What an output is doing, as the list row, the column heading and the tests read it.
struct OutputState {
  QString text;      // One word: "In onda", "Ferma", …
  QString tally;     // live, start, warn, error, stop, off: the colour of the row's strip.
  const char *flag;  // Icon after the source for problems, or nullptr.
  QString why;       // The sentence for the tooltip.
};
OutputState outputState(const MatrixController *controller, const Output &o)
{
  const bool available = o.screen || isAddedOutput(o.assignment.displayId);
  const bool missing = !o.assignment.sourceUuid.isEmpty() && !controller->sourceAvailable(o.assignment.sourceUuid);
  if (o.restartPending)
    return {text("State.Waiting"), QStringLiteral("warn"), icon::clock, text("State.Waiting.Why")};
  if (!available)
    return {text("State.Offline"), QStringLiteral("off"), nullptr, text("State.Offline.Why")};
  if (!o.error.isEmpty())
    return {text("State.Error"), QStringLiteral("error"), icon::warning, text("State.Error.Why").arg(o.error)};
  if (!o.projector && !o.streaming)
    return {text("State.Stopped"), QStringLiteral("stop"), nullptr, text("State.Stopped")};
  if (!o.rendering)
    return {text("State.Starting"), QStringLiteral("start"), nullptr, text("State.Starting.Why")};
  if (o.projector && !o.projector->isOnScreen())
    return {text("State.Hidden"), QStringLiteral("warn"), icon::warning, text("State.Hidden.Why")};
  // The audience sees the pattern: as visible in the panel as a warning.
  if (o.pattern != TestPattern::None)
    return {text("State.Test"), QStringLiteral("warn"), icon::pattern, text("State.Test.Why").arg(patternName(o.pattern))};
  // As visible as a pattern: the audience sees a picture that no longer moves.
  if (controller->isFrozen(o.assignment.displayId))
    return {text("State.Frozen"), QStringLiteral("warn"), icon::freeze,
            text("State.Frozen.Why").arg(o.assignment.black || o.assignment.sourceUuid.isEmpty() ? text("Route.Black") : o.assignment.sourceName)};
  if (o.assignment.black || o.assignment.sourceUuid.isEmpty())
    return {text("Route.Black"), QStringLiteral("live"), nullptr, text("State.Black.Why")};
  if (missing)
    return {text("State.Missing"), QStringLiteral("warn"), icon::warning,
            text("State.Missing.Why").arg(controller->engine()->features().host)};
  return {text("State.Live"), QStringLiteral("live"), nullptr, text("State.Live")};
}
QColor tallyColorFor(const QString &tally)
{
  // On air is red, as in the multiview and in the whole suite; an error says so with its sign.
  if (tally == QStringLiteral("live") || tally == QStringLiteral("start") || tally == QStringLiteral("error"))
    return tallyColor;
  if (tally == QStringLiteral("warn"))
    return pendingColor;
  return QColor(0x50, 0x53, 0x5F);
}
// "Source → next": the source in grey, the arrow and what TAKE puts on air in orange. Black is
// a small black square. Each part shortens with "…" when the row is narrow.
class RouteLabel final : public QWidget {
public:
  RouteLabel() { setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred); }
  void setRoute(const QString &current, bool currentBlack, bool missing, bool pending, const QString &next, bool nextBlack)
  {
    current_ = current;
    currentBlack_ = currentBlack;
    missing_ = missing;
    pending_ = pending;
    next_ = next;
    nextBlack_ = nextBlack;
    update();
  }
  QString text() const { return pending_ ? QStringLiteral("%1 → %2").arg(current_, next_) : current_; }
  QSize sizeHint() const override { return {80, fontMetrics().height()}; }
protected:
  void paintEvent(QPaintEvent *) override
  {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto metrics = fontMetrics();
    constexpr int square = 9;
    constexpr int arrow = 16;
    const auto partWidth = [&](const QString &text, bool black) {
      return metrics.horizontalAdvance(text) + (black ? square + 4 : 0);
    };
    int room = width();
    int currentRoom = room;
    int nextRoom = 0;
    if (pending_) {
      const int rest = std::max(0, room - arrow);
      const int wantCurrent = partWidth(current_, currentBlack_);
      const int wantNext = partWidth(next_, nextBlack_);
      // What comes next matters more: it keeps its whole name when it can.
      // Two points of slack: elision measures a little differently from horizontalAdvance.
      nextRoom = std::min(wantNext + 2, std::max(rest / 2, rest - wantCurrent - 2));
      // The arrow follows the source, it is not pushed to the far end.
      currentRoom = std::min(wantCurrent + 2, rest - nextRoom);
    }
    int x = 0;
    const int middle = height() / 2;
    const auto drawPart = [&](const QString &text, bool black, int width, const QColor &color, bool struck) {
      int left = x;
      if (black && width > square + 4) {
        p.setPen(QPen(QColor(0x5D, 0x60, 0x70), 1));
        p.setBrush(Qt::black);
        p.drawRoundedRect(QRectF(left + 0.5, middle - square / 2.0, square, square), 2, 2);
        left += square + 4;
      }
      const QRect box(left, 0, std::max(0, x + width - left), height());
      p.setPen(color);
      const auto shown = metrics.elidedText(text, Qt::ElideRight, box.width());
      p.drawText(box, Qt::AlignLeft | Qt::AlignVCenter, shown);
      if (struck) {
        p.setPen(QPen(pendingColor, 1));
        const int end = left + metrics.horizontalAdvance(shown);
        p.drawLine(QPointF(left, middle + 0.5), QPointF(end, middle + 0.5));
      }
      x += width;
    };
    drawPart(current_, currentBlack_, currentRoom, look::muted, missing_);
    if (!pending_)
      return;
    QPen pen(pendingColor, 1.5);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    p.setPen(pen);
    const qreal ax = x + 3;
    p.drawLine(QPointF(ax, middle), QPointF(ax + 9, middle));
    const QPointF head[] = {{ax + 6, middle - 3.0}, {ax + 9.5, qreal(middle)}, {ax + 6, middle + 3.0}};
    p.drawPolyline(head, 3);
    x += arrow;
    drawPart(next_, nextBlack_, nextRoom, QColor(0xF3, 0xB4, 0x52), false);
  }
private:
  QString current_;
  QString next_;
  bool currentBlack_ = false;
  bool nextBlack_ = false;
  bool missing_ = false;
  bool pending_ = false;
};
QLabel *themedLabel(const QString &text, const QString &themeClass)
{
  auto *label = new QLabel(text);
  label->setProperty("class", themeClass);
  return label;
}
// OBS has no icons for these: small solid SVGs in the same style. COLOR is filled in at run time,
// so they follow the active theme. All are drawn on a 16 x 16 grid.
const char *matrixIcon = R"(<g fill="COLOR"><circle cx="3" cy="3" r="1.6"/><circle cx="8" cy="3" r="1.6"/><circle cx="13" cy="3" r="1.6"/><circle cx="3" cy="8" r="1.6"/><circle cx="8" cy="8" r="1.6"/><circle cx="13" cy="8" r="1.6"/><circle cx="3" cy="13" r="1.6"/><circle cx="8" cy="13" r="1.6"/><circle cx="13" cy="13" r="1.6"/></g>)";
const char *presetIcon = R"(<path fill="COLOR" d="M3.5 1h9a.5.5 0 0 1 .5.5V15l-5-3.2L3 15V1.5a.5.5 0 0 1 .5-.5z"/>)";
const char *listIcon = R"(<g fill="COLOR"><rect x="2" y="2.5" width="12" height="2.4" rx=".6"/><rect x="2" y="6.8" width="12" height="2.4" rx=".6"/><rect x="2" y="11.1" width="12" height="2.4" rx=".6"/></g>)";
const char *gridIcon = R"(<g fill="COLOR"><rect x="2" y="2" width="5.2" height="5.2" rx=".7"/><rect x="8.8" y="2" width="5.2" height="5.2" rx=".7"/><rect x="2" y="8.8" width="5.2" height="5.2" rx=".7"/><rect x="8.8" y="8.8" width="5.2" height="5.2" rx=".7"/></g>)";
void clearLayout(QLayout *layout)
{
  while (auto *item = layout->takeAt(0)) {
    delete item->widget();
    delete item;
  }
}
// The tally dot of a column heading, in the colour of the output's state: red on air.
QIcon tallyIcon(const QColor &color)
{
  QPixmap pixmap(20, 20);
  pixmap.setDevicePixelRatio(2.0);
  pixmap.fill(Qt::transparent);
  QPainter p(&pixmap);
  p.setRenderHint(QPainter::Antialiasing);
  p.setPen(Qt::NoPen);
  p.setBrush(color);
  p.drawEllipse(QRectF(2, 2, 6, 6));
  return QIcon(pixmap);
}
// TAKE from the keyboard. Ctrl is ⌘ on the Mac: the tooltip shows it as each system writes it.
QKeySequence takeKeys() { return QKeySequence(Qt::CTRL | Qt::Key_Return); }
bool confirm(QWidget *parent, const QString &title, const QString &question, const QString &action)
{
  QMessageBox box(parent);
  box.setIcon(QMessageBox::Warning);
  box.setWindowTitle(title);
  box.setTextFormat(Qt::PlainText); // Names are data, never markup.
  box.setText(question);
  auto *accept = box.addButton(action, QMessageBox::AcceptRole);
  auto *cancel = box.addButton(text("Common.Cancel"), QMessageBox::RejectRole);
  box.setDefaultButton(cancel);
  box.exec();
  return box.clickedButton() == accept;
}
} // namespace

// The TAKE under way, red on the panel's track. Drawn here: macOS draws a QProgressBar natively,
// in the system's accent colour, whatever the style sheet says.
class TakeProgress : public QWidget {
public:
  using QWidget::QWidget;
  void setValue(float value)
  {
    if (value == value_)
      return;
    value_ = value;
    update();
  }
  float value() const { return value_; }

protected:
  void paintEvent(QPaintEvent *) override
  {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(look::surfaceHigh);
    p.drawRoundedRect(QRectF(rect()), 1, 1);
    p.setBrush(tallyColor);
    p.drawRoundedRect(QRectF(0, 0, width() * value_, height()), 1, 1);
  }

private:
  float value_ = 0.0f;
};

MatrixDock::MatrixDock(MatrixController *controller, QWidget *parent)
  : QWidget(parent), controller_(controller)
{
  setObjectName("easyMatrix");
  setAttribute(Qt::WA_StyledBackground);
  setStyleSheet(QString::fromUtf8(panelStyle));
  setMinimumSize(280, 220);
  // No style sheet here: colours, fonts and sizes all come from the active OBS theme.
  auto *root = new QVBoxLayout(this);
  root->setContentsMargins(8, 6, 8, 8); // The suite's panel margins, as QuickOverlay and TimeManager.
  root->setSpacing(6);

  // The two views of the panel: a pair of icon buttons, one lit, like Diretta and Preview beside
  // them. The names are in the tooltips and for screen readers; refreshIcons sets the icons.
  auto *modeRow = new QHBoxLayout;
  modeRow->setSpacing(6); // The suite's gap between controls: 6 px, 0 only inside a switch.
  auto *viewSwitch = new QWidget;
  viewSwitch->setObjectName("viewSwitch");
  auto *viewLayout = new QHBoxLayout(viewSwitch);
  viewLayout->setContentsMargins(0, 0, 0, 0);
  viewLayout->setSpacing(0);
  auto *views = new QButtonGroup(viewSwitch);
  views->setExclusive(true);
  matrixView_ = new QToolButton;
  matrixView_->setObjectName("matrixView");
  matrixView_->setToolTip(text("Tab.Matrix.Tip"));
  matrixView_->setAccessibleName(text("Tab.Matrix"));
  presetView_ = new QToolButton;
  presetView_->setObjectName("presetView");
  presetView_->setToolTip(text("Tab.Presets.Tip"));
  presetView_->setAccessibleName(text("Tab.Presets"));
  for (auto *button : {matrixView_, presetView_}) {
    button->setCheckable(true);
    button->setToolButtonStyle(Qt::ToolButtonIconOnly);
    button->setIconSize(QSize(14, 14));
    // 32 × 26 in the style sheet (it overrides sizes set here): as tall as Diretta and Preview.
    views->addButton(button);
    viewLayout->addWidget(button);
  }
  matrixView_->setChecked(true);
  modeRow->addWidget(viewSwitch);
  modeRow->addStretch();
  root->addLayout(modeRow);
  connect(matrixView_, &QToolButton::clicked, controller_, [this] { controller_->setViewMode(QStringLiteral("matrix")); });
  connect(presetView_, &QToolButton::clicked, controller_, [this] { controller_->setViewMode(QStringLiteral("preset")); });

  // Matrix page: the matrix gets the space, presets stay a drop-down.
  auto *matrixPane = new QWidget;
  auto *matrixLayout = new QVBoxLayout(matrixPane);
  matrixLayout->setContentsMargins(0, 0, 0, 0);
  matrixLayout->setSpacing(6);
  auto *presetRow = new QHBoxLayout;
  presetRow->setSpacing(6);
  presets_ = new QComboBox;
  presets_->setMinimumContentsLength(4);
  presets_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  presets_->setToolTip(text("Presets.Saved"));
  presetRow->addWidget(presets_, 1);
  recall_ = iconButton(icon::play, text("Presets.Recall"), QStringLiteral("▶"));
  auto *save = iconButton(icon::save, text("Presets.Save"), QStringLiteral("S"));
  save->setObjectName("savePreset");
  remove_ = iconButton(icon::trash, text("Presets.Delete"), QStringLiteral("×"));
  presetRow->addWidget(recall_);
  loadPreview_ = iconButton(icon::eye, text("Presets.LoadPreview.Tip"), QStringLiteral("P"));
  loadPreview_->setObjectName("loadPreview");
  loadPreview_->setAccessibleName(text("Presets.LoadPreview"));
  presetRow->addWidget(loadPreview_);
  presetRow->addWidget(save);
  presetRow->addWidget(remove_);
  matrixLayout->addLayout(presetRow);
  connect(recall_, &QPushButton::clicked, this, [this] {
    if (presets_->currentIndex() >= 0)
      controller_->recallPreset(presets_->currentText());
  });
  connect(save, &QPushButton::clicked, this, &MatrixDock::askPresetName);
  connect(loadPreview_, &QPushButton::clicked, this, &MatrixDock::loadPresetInPreview);
  connect(remove_, &QPushButton::clicked, this, &MatrixDock::requestDeleteSelectedPreset);
  auto *filters = new QHBoxLayout;
  filters->setSpacing(6);
  search_ = new QLineEdit;
  search_->setPlaceholderText(text("Search.Placeholder"));
  search_->setToolTip(text("Search.Tip"));
  search_->setClearButtonEnabled(true);
  filters->addWidget(search_, 1);
  auto *filterButton = iconButton(icon::filter, text("Filter.Tip"), QStringLiteral("F"));
  filterButton->setObjectName("filterButton");
  filterButton->setCheckable(true); // Lit while a filter hides some inputs.
  auto *filterMenu = new QMenu(filterButton);
  auto *filterGroup = new QActionGroup(filterMenu);
  const QStringList filterNames{text("Filter.All"), text("Filter.Scenes"), text("Filter.Sources")};
  for (int i = 0; i < filterNames.size(); ++i) {
    auto *action = filterMenu->addAction(filterNames[i]);
    action->setCheckable(true);
    action->setChecked(i == 0);
    filterGroup->addAction(action);
    connect(action, &QAction::triggered, this, [this, i, filterButton] {
      typeFilter_ = i;
      filterButton->setChecked(i != 0);
      rebuildMatrix();
    });
  }
  // Not setMenu(): the theme would paint its menu arrow on top of the icon in so small a button.
  connect(filterButton, &QPushButton::clicked, this, [this, filterButton, filterMenu] {
    filterMenu->exec(filterButton->mapToGlobal(QPoint(0, filterButton->height())));
    filterButton->setChecked(typeFilter_ != 0);
  });
  filters->addWidget(filterButton);
  matrixLayout->addLayout(filters);
  table_ = new QTableWidget;
  table_->setItemDelegate(new CrosspointDelegate(table_));
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table_->setSelectionMode(QAbstractItemView::SingleSelection);
  table_->setMouseTracking(true);
  table_->setShowGrid(false);
  table_->verticalHeader()->hide();
  table_->horizontalHeader()->setMinimumSectionSize(44);
  table_->horizontalHeader()->setStretchLastSection(false);
  table_->setMinimumHeight(70);
  table_->verticalHeader()->setDefaultSectionSize(30);
  table_->horizontalHeader()->setFixedHeight(28);
  matrixLayout->addWidget(table_, 1);
  connect(search_, &QLineEdit::textChanged, this, &MatrixDock::rebuildMatrix);
  connect(table_, &QTableWidget::cellClicked, this, &MatrixDock::activateCell);
  for (auto key : {Qt::Key_Space, Qt::Key_Return, Qt::Key_Enter}) {
    auto *shortcut = new QShortcut(QKeySequence(key), table_);
    shortcut->setContext(Qt::WidgetShortcut);
    connect(shortcut, &QShortcut::activated, this, [this] {
      activateCell(table_->currentRow(), table_->currentColumn());
    });
  }

  // Preset page: presets are the control surface. The matrix is hidden, not shrunk: a tiny
  // matrix invites wrong clicks during a show, and the list below still says what is on air.
  auto *presetPane = new QWidget;
  auto *presetLayout = new QVBoxLayout(presetPane);
  presetLayout->setContentsMargins(0, 0, 0, 0);
  presetLayout->setSpacing(6);
  layouts_ = new QButtonGroup(this);
  auto *presetTools = new QHBoxLayout;
  presetTools->setSpacing(6);
  const auto layoutButton = [this, presetTools](const QString &description, const QString &value) {
    auto *button = new QPushButton;
    button->setProperty("iconOnly", true);
    button->setCheckable(true);
    button->setFixedSize(26, 26);
    button->setIconSize(QSize(14, 14));
    button->setToolTip(description);
    button->setAccessibleName(description);
    button->setProperty("value", value);
    layouts_->addButton(button);
    presetTools->addWidget(button);
    return button;
  };
  listLayout_ = layoutButton(text("Presets.ListLayout"), QStringLiteral("list"));
  listLayout_->setObjectName("listLayout");
  gridLayout_ = layoutButton(text("Presets.GridLayout"), QStringLiteral("grid"));
  gridLayout_->setObjectName("gridLayout");
  presetTools->addStretch();
  auto *saveFromList = iconButton(icon::save, text("Presets.Save"), QStringLiteral("S"));
  saveFromList->setObjectName("savePresetFromList");
  removeFromList_ = iconButton(icon::trash, text("Presets.Delete"), QStringLiteral("×"));
  loadPreviewFromList_ = iconButton(icon::eye, loadPreview_->toolTip(), QStringLiteral("P"));
  loadPreviewFromList_->setObjectName("loadPreviewFromList");
  loadPreviewFromList_->setAccessibleName(loadPreview_->accessibleName());
  presetTools->addWidget(loadPreviewFromList_);
  presetTools->addWidget(saveFromList);
  presetTools->addWidget(removeFromList_);
  presetLayout->addLayout(presetTools);
  presetList_ = new QListWidget;
  presetList_->setItemDelegate(new PresetDelegate(presetList_));
  presetList_->setMouseTracking(true);
  presetList_->setResizeMode(QListView::Adjust);
  presetList_->setMovement(QListView::Static);
  presetList_->setToolTip(text("Presets.List.Tip"));
  presetList_->setContextMenuPolicy(Qt::CustomContextMenu);
  connect(presetList_, &QWidget::customContextMenuRequested, this, [this](const QPoint &at) {
    if (auto *item = presetList_->itemAt(at))
      showPresetMenu(item->data(PresetName).toString(), presetList_->viewport()->mapToGlobal(at));
  });
  presetLayout->addWidget(presetList_, 1);
  connect(layouts_, &QButtonGroup::buttonClicked, this, [this](QAbstractButton *button) {
    controller_->setPresetLayout(button->property("value").toString());
  });
  connect(saveFromList, &QPushButton::clicked, this, &MatrixDock::askPresetName);
  connect(loadPreviewFromList_, &QPushButton::clicked, this, &MatrixDock::loadPresetInPreview);
  connect(removeFromList_, &QPushButton::clicked, this, &MatrixDock::requestDeleteSelectedPreset);
  connect(presetList_, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
    const auto name = item->data(PresetName).toString();
    presets_->setCurrentText(name);
    controller_->recallPreset(name);
  });
  for (auto key : {Qt::Key_Return, Qt::Key_Enter}) {
    auto *shortcut = new QShortcut(QKeySequence(key), presetList_);
    shortcut->setContext(Qt::WidgetShortcut);
    connect(shortcut, &QShortcut::activated, this, [this] {
      if (auto *item = presetList_->currentItem()) {
        presets_->setCurrentText(item->data(PresetName).toString());
        controller_->recallPreset(item->data(PresetName).toString());
      }
    });
  }
  connect(presets_, &QComboBox::currentIndexChanged, this, [this](int index) {
    recall_->setEnabled(index >= 0);
    loadPreview_->setEnabled(index >= 0);
    loadPreviewFromList_->setEnabled(index >= 0);
    remove_->setEnabled(index >= 0);
    removeFromList_->setEnabled(index >= 0);
    const QSignalBlocker blocker(presetList_);
    presetList_->setCurrentRow(index);
  });

  pages_ = new QStackedWidget;
  pages_->addWidget(matrixPane);
  pages_->addWidget(presetPane);
  root->addWidget(pages_, 1);

  // Preview/TAKE. The switch sits beside the tabs; with Preview on, a bar above the outputs
  // holds the transition, Scarta (an ✕) and TAKE. The transition and TAKE say what they do in words.
  // Two positions, both named: the mode in use is always readable at a glance.
  auto *modeSwitch = new QWidget;
  modeSwitch->setObjectName("modeSwitch");
  auto *modeLayout = new QHBoxLayout(modeSwitch);
  modeLayout->setContentsMargins(0, 0, 0, 0);
  modeLayout->setSpacing(0);
  // Tool buttons: sized to their text, without the minimum width styles give push buttons.
  directToggle_ = new QToolButton;
  directToggle_->setText(text("Mode.Direct"));
  directToggle_->setObjectName("directToggle");
  directToggle_->setToolTip(text("Mode.Direct.Tip"));
  directToggle_->setAccessibleName(text("Mode.Direct"));
  takeToggle_ = new QToolButton;
  takeToggle_->setText(text("Mode.Preview"));
  takeToggle_->setObjectName("takeToggle");
  takeToggle_->setToolTip(text("Mode.Preview.Tip"));
  takeToggle_->setAccessibleName(text("Mode.Preview.Name"));
  // The only colour the plugin sets on a control: orange, as everywhere for what waits for TAKE.
  auto *modes = new QButtonGroup(modeSwitch);
  // Icons only, like Matrice and Preset beside them (refreshIcons sets them); 32 × 26 in the
  // style sheet. The names stay in the tooltips and for screen readers.
  for (auto *button : {directToggle_, takeToggle_}) {
    button->setCheckable(true);
    button->setToolButtonStyle(Qt::ToolButtonIconOnly);
    button->setIconSize(QSize(14, 14));
    modes->addButton(button);
    modeLayout->addWidget(button);
  }
  modes->setExclusive(true);
  modeRow->addWidget(modeSwitch);
  connect(directToggle_, &QToolButton::clicked, controller_, [this] { controller_->setTakeMode(false); });
  connect(takeToggle_, &QToolButton::clicked, controller_, [this] { controller_->setTakeMode(true); });

  // The suite's TAKE row, the last of the panel and only for putting on air: the transition,
  // which takes the room left, TAKE, and Scarta at the edge; the same space between them.
  takeBar_ = new QWidget;
  takeBar_->setObjectName("takeBar");
  // Always there, in Diretta too, so the panel keeps its height: TAKE and Scarta are then off.
  auto *takeColumn = new QVBoxLayout(takeBar_);
  takeColumn->setContentsMargins(0, 0, 0, 0);
  takeColumn->setSpacing(3);
  auto *takeRow = new QHBoxLayout;
  takeRow->setContentsMargins(0, 0, 0, 0);
  takeRow->setSpacing(6);
  takeColumn->addLayout(takeRow);
  takeProgress_ = new TakeProgress;
  takeProgress_->setObjectName("takeProgress");
  takeProgress_->setFixedHeight(3);
  // Its room is kept when hidden, so the panel does not jump at every TAKE.
  auto progressPolicy = takeProgress_->sizePolicy();
  progressPolicy.setRetainSizeWhenHidden(true);
  takeProgress_->setSizePolicy(progressPolicy);
  takeProgress_->hide();
  takeColumn->addWidget(takeProgress_);
  takeTimer_ = new QTimer(this);
  takeTimer_->setInterval(30);
  connect(takeTimer_, &QTimer::timeout, this, [this] {
    const float progress = controller_->takeProgress();
    takeProgress_->setVisible(progress >= 0.0f);
    takeProgress_->setValue(std::max(0.0f, progress));
    if (progress < 0.0f)
      takeTimer_->stop();
  });
  // Only the kind: the duration is OBS's, set in OBS. Follow Program first, then OBS's transitions.
  transitions_ = new QComboBox;
  transitions_->setObjectName("transitions");
  transitions_->setAccessibleName(text("Take.Transition.Name"));
  transitions_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
  transitions_->setMinimumContentsLength(3);
  connect(transitions_, &QComboBox::activated, this, [this](int index) {
    controller_->setTransition(transitions_->itemData(index).toString());
  });
  discard_ = iconButton(icon::undo, text("Take.Discard.Tip"), QStringLiteral("↺"));
  discard_->setObjectName("discard");
  discard_->setAccessibleName(text("Take.Discard"));
  take_ = new QPushButton(QStringLiteral("TAKE"));
  take_->setObjectName("take");
  take_->setMinimumSize(72, 26); // The suite's TAKE: never narrower, never the whole row.
  QFont takeFont = take_->font();
  takeFont.setBold(true);
  take_->setFont(takeFont);
  // Red while it has something to put on air, like the TAKE key of a switcher.
  takeRow->addWidget(transitions_, 1);
  takeRow->addWidget(take_);
  takeRow->addWidget(discard_);
  connect(take_, &QPushButton::clicked, this, &MatrixDock::doTake);
  connect(discard_, &QPushButton::clicked, controller_, &MatrixController::discardPending);
  auto *takeShortcut = new QShortcut(takeKeys(), this);
  takeShortcut->setContext(Qt::WidgetWithChildrenShortcut);
  connect(takeShortcut, &QShortcut::activated, this, &MatrixDock::doTake);

  // Outputs: a heading that opens the list, with the actions that concern all outputs.
  auto *outputsHeading = new QHBoxLayout;
  outputsHeading->setSpacing(6);
  outputsToggle_ = new QToolButton;
  outputsToggle_->setObjectName("outputsToggle");
  outputsToggle_->setAutoRaise(true);
  outputsToggle_->setCheckable(true);
  outputsToggle_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  outputsToggle_->setText(text("Outputs.Heading"));
  outputsHeading->addWidget(outputsToggle_);
  outputsHeading->addStretch();
  const auto features = controller_->engine()->features();
  auto *addWindow = iconButton(icon::plus, text("Outputs.AddWindow.Tip"), QStringLiteral("+"));
  auto *about = iconButton(icon::info, text("About.Button.Tip"), QStringLiteral("i"));
  about->setObjectName("about");
  connect(about, &QPushButton::clicked, this, &MatrixDock::showAbout);
  outputsHeading->addWidget(about);
  optionsButton_ = iconButton(icon::options, text("Options.Button.Tip"), QStringLiteral("O"));
  optionsButton_->setObjectName("options");
  optionsButton_->setAccessibleName(text("Options.Button"));
  connect(optionsButton_, &QPushButton::clicked, this, &MatrixDock::showOptionsMenu);
  outputsHeading->addWidget(optionsButton_);
  multiviewButton_ = iconButton(icon::multiview, text("Multiview.Button.Tip"), QStringLiteral("M"));
  multiviewButton_->setObjectName("multiview");
  multiviewButton_->setCheckable(true); // Lit while the multiviewer is open.
  multiviewButton_->setAccessibleName(QStringLiteral("Multiview"));
  connect(multiviewButton_, &QPushButton::clicked, this, &MatrixDock::showMultiviewMenu);
  multiviewButton_->setVisible(features.multiview);
  patternButton_ = iconButton(icon::pattern, text("Pattern.Button.Tip"), QStringLiteral("T"));
  patternButton_->setObjectName("testPatterns");
  patternButton_->setCheckable(true); // Lit while an output shows a test pattern.
  patternButton_->setAccessibleName(text("Pattern.Button"));
  patternButton_->setVisible(features.testPatterns);
  connect(patternButton_, &QPushButton::clicked, this, &MatrixDock::showPatternMenu);
  outputsHeading->addWidget(patternButton_);
  canvasButton_ = iconButton(icon::canvas, text("Canvas.Button.Tip"), QStringLiteral("C"));
  canvasButton_->setObjectName("canvases");
  canvasButton_->setCheckable(true); // Lit while there is a canvas.
  canvasButton_->setAccessibleName(text("Canvas.Button"));
  connect(canvasButton_, &QPushButton::clicked, this, &MatrixDock::showCanvasEditor);
  outputsHeading->addWidget(canvasButton_);
  wideButton_ = iconButton(icon::layers, text("Wide.Button.Tip"), QStringLiteral("S"));
  wideButton_->setObjectName("wideScenes");
  wideButton_->setCheckable(true); // Lit while there is a custom scene.
  wideButton_->setAccessibleName(text("Wide.Button"));
  wideButton_->setVisible(features.wideScenes);
  connect(wideButton_, &QPushButton::clicked, this, &MatrixDock::showWideSceneEditor);
  outputsHeading->addWidget(wideButton_);
  outputsHeading->addWidget(multiviewButton_);
  if (features.streams) {
    auto *addStream = new QPushButton(QStringLiteral("NDI"));
    addStream->setObjectName("addStream");
    addStream->setToolTip(text("Outputs.AddStream.Tip"));
    addStream->setAccessibleName(text("Outputs.AddStream"));
    addStream->setFixedHeight(26);
    connect(addStream, &QPushButton::clicked, controller_, &MatrixController::addStreamOutput);
    outputsHeading->addWidget(addStream);
  }
  outputsHeading->addWidget(addWindow);
  root->addLayout(outputsHeading);
  connect(outputsToggle_, &QToolButton::clicked, controller_, &MatrixController::setOutputsExpanded);
  connect(addWindow, &QPushButton::clicked, this, [this] {
    controller_->addWindowOutput();
  });
  outputsScroll_ = new QScrollArea;
  outputsScroll_->setWidgetResizable(true);
  outputsScroll_->setFrameShape(QFrame::NoFrame);
  outputsScroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  outputsScroll_->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
  auto *outputsHost = new QWidget;
  outputs_ = new QVBoxLayout(outputsHost);
  outputs_->setContentsMargins(0, 0, 0, 0);
  outputs_->setSpacing(2);
  outputsScroll_->setWidget(outputsHost);
  root->addWidget(outputsScroll_);

  // Messages only take room while there is something to say.
  notice_ = themedLabel(QString(), QStringLiteral("text-small text-muted"));
  notice_->setObjectName("notice");
  notice_->setWordWrap(true);
  notice_->setTextFormat(Qt::PlainText); // Names are data, never markup.
  notice_->hide();
  root->addWidget(notice_);
  noticeTimer_ = new QTimer(this);
  noticeTimer_->setSingleShot(true);
  noticeTimer_->setInterval(8000);
  connect(noticeTimer_, &QTimer::timeout, notice_, &QLabel::hide);
  connect(controller_, &MatrixController::message, this, [this](const QString &text) {
    notice_->setText(text);
    notice_->show();
    noticeTimer_->start();
  });

  const bool obsHost = features.host == QStringLiteral("OBS");
  QString version = obsHost ? QStringLiteral("v" EASY_MATRIX_VERSION " · OBS " EASY_MATRIX_TESTED_OBS)
                            : QStringLiteral("v" EASY_MATRIX_VERSION " · %1").arg(controller_->engine()->version());
  const QString running = obsHost ? controller_->engine()->version() : QStringLiteral(EASY_MATRIX_TESTED_OBS);
  if (!running.startsWith(QStringLiteral(EASY_MATRIX_TESTED_OBS)))
    version += text("Version.Running").arg(running);
  // The version line only shows when this OBS is not the one the plugin was tested on; otherwise
  // it is in the tooltip of Uscite.
  auto *versionLabel = themedLabel(version, QStringLiteral("text-small text-muted"));
  versionLabel->setObjectName("versionLabel");
  versionLabel->setToolTip(text("Version.Tip").arg(QStringLiteral(EASY_MATRIX_VERSION), QStringLiteral(EASY_MATRIX_TESTED_OBS)));
  versionLabel->setVisible(!running.startsWith(QStringLiteral(EASY_MATRIX_TESTED_OBS)));
  root->addWidget(versionLabel);
  versionText_ = version;
  runningObs_ = obsHost ? running : QString();
  root->addWidget(takeBar_); // Last: the panel ends with putting on air, as in the whole suite.

  connect(controller_, &MatrixController::topologyChanged, this, [this] {
    rebuildMatrix();
    rebuildOutputs();
    updateRoutes();
  });
  connect(controller_, &MatrixController::sourcesChanged, this, &MatrixDock::rebuildMatrix);
  connect(controller_, &MatrixController::routesChanged, this, &MatrixDock::updateRoutes);
  connect(controller_, &MatrixController::presetsChanged, this, &MatrixDock::updatePresets);
  connect(controller_, &MatrixController::viewChanged, this, &MatrixDock::applyView);
  rebuildMatrix();
  rebuildOutputs();
  updatePresets();
  updateRoutes();
  refreshIcons();
  applyView();
}
void MatrixDock::changeEvent(QEvent *event)
{
  QWidget::changeEvent(event);
  // A theme change must recolour the icons, which are rendered once.
  if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange ||
      event->type() == QEvent::ApplicationPaletteChange || event->type() == QEvent::ThemeChange)
    refreshIcons();
}
void MatrixDock::showEvent(QShowEvent *event)
{
  QWidget::showEvent(event);
  // The palette is only final once the widget is polished, long after the constructor.
  refreshIcons();
}
void MatrixDock::refreshIcons()
{
  if (!matrixView_)
    return;
  const QColor color = look::text; // The panel keeps its dark look on every OBS theme.
  matrixView_->setIcon(svgIcon(matrixIcon, color));
  // Grey when off, light when on; Preview's is dark on its orange, as its text was.
  const auto modeIcon = [](const char *body, const QColor &on) {
    QIcon result;
    result.addPixmap(svgPixmap(body, look::muted), QIcon::Normal, QIcon::Off);
    result.addPixmap(svgPixmap(body, on), QIcon::Normal, QIcon::On);
    return result;
  };
  directToggle_->setIcon(modeIcon(icon::direct, look::text));
  takeToggle_->setIcon(modeIcon(icon::preview, QColor(0x1B, 0x13, 0x05)));
  presetView_->setIcon(svgIcon(presetIcon, color));
  listLayout_->setIcon(svgIcon(listIcon, color));
  gridLayout_->setIcon(svgIcon(gridIcon, color));
  // Without the SVG plugin an icon-only button would be blank: fall back to words.
  const bool missing = listLayout_->icon().isNull();
  // Without the SVG plugin: a letter in each, at the same size.
  matrixView_->setToolButtonStyle(missing ? Qt::ToolButtonTextOnly : Qt::ToolButtonIconOnly);
  directToggle_->setToolButtonStyle(missing ? Qt::ToolButtonTextOnly : Qt::ToolButtonIconOnly);
  takeToggle_->setToolButtonStyle(missing ? Qt::ToolButtonTextOnly : Qt::ToolButtonIconOnly);
  presetView_->setToolButtonStyle(missing ? Qt::ToolButtonTextOnly : Qt::ToolButtonIconOnly);
  matrixView_->setText(text("Tab.Matrix").left(1));
  presetView_->setText(text("Tab.Presets").left(1));
  listLayout_->setText(missing ? QStringLiteral("E") : QString());
  gridLayout_->setText(missing ? QStringLiteral("G") : QString());

}
int MatrixDock::shownOutputs() const
{
  // A control-room screen has no row.
  int rows = 0;
  for (const auto *o : controller_->outputs())
    rows += controller_->isControlScreen(o->assignment.displayId) ? 0 : 1;
  return rows;
}
void MatrixDock::updateOutputsVisibility()
{
  const int rows = shownOutputs();
  // Nothing to list: the section takes no room at all; its heading says "none", and its tooltip
  // why and what to do.
  if (rows == 0) {
    outputsToggle_->setText(text("Outputs.Heading") + text("Outputs.None"));
    outputsToggle_->setChecked(false);
    outputsToggle_->setEnabled(false);
    outputsToggle_->setArrowType(Qt::NoArrow);
    outputsScroll_->setVisible(false);
    return;
  }
  outputsToggle_->setText(text("Outputs.Heading"));
  // Open or closed by the user, in both views: the same choice for Matrice and Preset.
  const bool open = controller_->outputsExpanded();
  outputsToggle_->setChecked(open);
  outputsToggle_->setEnabled(true);
  outputsToggle_->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
  outputsScroll_->setVisible(open);
  // One line per output, 30 points high. Up to four show without scrolling.
  const int rowHeight = 30 + outputs_->spacing();
  outputsScroll_->setFixedHeight(qMin(rows, 4) * rowHeight - outputs_->spacing());
}
void MatrixDock::applyView()
{
  const bool presetMode = controller_->viewMode() == QStringLiteral("preset");
  pages_->setCurrentIndex(presetMode ? 1 : 0);
  {
    matrixView_->setChecked(!presetMode);
    presetView_->setChecked(presetMode);
  }
  for (auto *button : layouts_->buttons())
    button->setChecked(button->property("value").toString() == controller_->presetLayout());
  static_cast<PresetDelegate *>(presetList_->itemDelegate())->setTiles(controller_->presetLayout() == QStringLiteral("grid"));
  if (controller_->presetLayout() == QStringLiteral("grid")) {
    presetList_->setViewMode(QListView::IconMode);
    presetList_->setGridSize(QSize(150, 64));
    presetList_->setSpacing(0);
    presetList_->setWordWrap(true);
  } else {
    presetList_->setViewMode(QListView::ListMode);
    presetList_->setGridSize(QSize());
    presetList_->setWordWrap(false);
    presetList_->setUniformItemSizes(true);
  }
  presetList_->setMovement(QListView::Static);
  updatePresets();
  updateOutputsVisibility();
  updateTake();
}
void MatrixDock::doTake()
{
  controller_->take();
  takeTimer_->start();
}
void MatrixDock::refreshTransitions()
{
  const QSignalBlocker blocker(transitions_);
  if (!controller_->engine()->features().transitions) {
    transitions_->clear();
    // This engine cuts: say so instead of offering transitions it does not have.
    transitions_->addItem(text("Take.Cut"), QString());
    transitions_->setToolTip(text("Take.Cut.Tip"));
    transitions_->setEnabled(false);
    return;
  }
  const QString own = controller_->transitionName();
  const QStringList names = controller_->availableTransitions();
  const QString current = controller_->engine()->currentTransitionName();
  const QString program = current.isEmpty() ? text("Take.Transition.Fade") : current;
  // Its own one, while OBS has it; otherwise Follow Program, as the controller does.
  const bool hasOwn = !own.isEmpty() && names.contains(own);
  // Rebuilt only when OBS's list changed: this runs often, and an open list must stay open.
  QStringList shown;
  for (int i = 1; i < transitions_->count(); ++i)
    shown.append(transitions_->itemText(i));
  if (shown != names || transitions_->count() == 0 || !transitions_->itemData(0).toString().isEmpty() ||
      transitions_->itemText(0) != text("Take.Transition.Follow")) {
    transitions_->clear();
    transitions_->addItem(text("Take.Transition.Follow"), QString());
    for (const auto &name : names)
      transitions_->addItem(name, name);
  }
  transitions_->setItemData(0, text("Take.Transition.Follow.Tip").arg(program), Qt::ToolTipRole);
  transitions_->setCurrentIndex(hasOwn ? transitions_->findData(own) : 0);
  transitions_->setToolTip(hasOwn ? text("Take.Transition.Own.Tip").arg(own) : text("Take.Transition.Follow.Tip").arg(program));
}
void MatrixDock::updateTake()
{
  const bool on = controller_->takeMode();
  takeToggle_->setChecked(on);
  directToggle_->setChecked(!on);
  refreshTransitions();
  const bool pending = controller_->hasPendingTake();
  int prepared = 0;
  for (const auto &o : controller_->outputs())
    prepared += o->pending && !controller_->isControlScreen(o->assignment.displayId) ? 1 : 0;
  prepared += controller_->programPending().isEmpty() ? 0 : 1;

  take_->setEnabled(on && pending);
  discard_->setEnabled(on && pending);
  // Always "TAKE", as in the whole suite: how many outputs it puts on air is in its tooltip.
  take_->setToolTip(pending ? text("Take.Tip").arg(prepared).arg(takeKeys().toString(QKeySequence::NativeText))
                            : text("Take.Nothing.Tip"));
  multiviewButton_->setChecked(controller_->multiviewOpen());
  patternButton_->setChecked(controller_->hasTestPatterns());
  canvasButton_->setChecked(!controller_->canvases().isEmpty());
  wideButton_->setChecked(!controller_->wideScenes().isEmpty());
}
QDialog *MatrixDock::createAboutDialog()
{
  return about::createDialog(this, {QStringLiteral("EasyMatrix"), QStringLiteral(EASY_MATRIX_VERSION),
    QStringLiteral(EASY_MATRIX_TESTED_OBS), runningObs_, QStringLiteral("https://github.com/YearNorth/easy-matrix"),
    styleSheet()});
}
void MatrixDock::showAbout()
{
  QDialog *dialog = createAboutDialog();
  dialog->exec();
  delete dialog;
}
void MatrixDock::showMultiviewMenu()
{
  QMenu menu(this);
  auto *window = menu.addAction(text("Multiview.Window"));
  window->setCheckable(true);
  window->setChecked(controller_->multiviewOpen() && controller_->multiviewScreen().isEmpty());
  connect(window, &QAction::triggered, controller_, [this] { controller_->openMultiview(); });
  bool screens = false;
  for (const auto &o : controller_->outputs()) {
    if (!o->screen || isAddedOutput(o->assignment.displayId))
      continue;
    if (!screens)
      menu.addSection(text("Multiview.FullScreen"));
    screens = true;
    const auto id = o->assignment.displayId;
    auto *action = menu.addAction(o->assignment.displayName);
    action->setCheckable(true);
    action->setChecked(controller_->multiviewOpen() && controller_->multiviewScreen() == id);
    action->setEnabled(!o->projector);
    if (o->projector)
      action->setToolTip(text("Multiview.ScreenBusy"));
    connect(action, &QAction::triggered, controller_, [this, id] { controller_->openMultiview(id); });
  }
  auto *onTop = menu.addAction(text("Multiview.OnTop"));
  onTop->setObjectName("multiviewOnTop");
  onTop->setCheckable(true);
  onTop->setChecked(controller_->multiviewOnTop());
  onTop->setToolTip(text("Multiview.OnTop.Tip"));
  connect(onTop, &QAction::toggled, controller_, &MatrixController::setMultiviewOnTop);
  // Light tiles: how often scenes and sources are drawn again, and how sharp.
  auto *rate = menu.addMenu(text("Multiview.TileRate"));
  rate->setObjectName("tileRate");
  rate->setToolTip(text("Multiview.TileRate.Tip"));
  rate->setToolTipsVisible(true);
  auto *rates = new QActionGroup(rate);
  const std::pair<unsigned, QString> rateChoices[] = {{1, text("Multiview.TileRate.Full")}, {2, text("Multiview.TileRate.Half")},
                                                     {3, text("Multiview.TileRate.Third")}, {4, text("Multiview.TileRate.Quarter")}};
  for (const auto &choice : rateChoices) {
    const unsigned divisor = choice.first;
    auto *action = rate->addAction(choice.second);
    action->setCheckable(true);
    action->setChecked(controller_->tileDivisor() == divisor);
    rates->addAction(action);
    connect(action, &QAction::triggered, controller_, [this, divisor] { controller_->setTileQuality(divisor, controller_->tileHeight()); });
  }
  auto *sharpness = menu.addMenu(text("Multiview.TileHeight"));
  sharpness->setObjectName("tileHeight");
  auto *heights = new QActionGroup(sharpness);
  for (unsigned height : {270u, 360u, 540u, 720u, 0u}) {
    auto *action = sharpness->addAction(height ? QStringLiteral("%1p").arg(height) : text("Multiview.TileHeight.Full"));
    action->setCheckable(true);
    action->setChecked(controller_->tileHeight() == height);
    heights->addAction(action);
    connect(action, &QAction::triggered, controller_, [this, height] { controller_->setTileQuality(controller_->tileDivisor(), height); });
  }
  // The layout: automatic, or one of the show's, and the editor.
  menu.addSection(text("View.Section"));
  const auto settings = controller_->multiviewSettings();
  auto *layouts = new QActionGroup(&menu);
  const auto offer = [&](const QString &name, const QString &id) {
    auto *action = menu.addAction(name);
    action->setCheckable(true);
    action->setChecked(settings.active == id);
    layouts->addAction(action);
    connect(action, &QAction::triggered, controller_, [this, id] {
      auto chosen = controller_->multiviewSettings();
      chosen.active = id;
      controller_->setMultiviewSettings(chosen, true);
    });
  };
  offer(text("View.Automatic"), QString());
  for (const auto &p : settings.presets)
    offer(p.name, p.id);
  auto *edit = menu.addAction(text("View.Edit"));
  edit->setObjectName("viewEdit");
  connect(edit, &QAction::triggered, this, &MatrixDock::showMultiviewEditor, Qt::QueuedConnection);
  menu.addSeparator();
  auto *close = menu.addAction(text("Multiview.Close"));
  close->setEnabled(controller_->multiviewOpen());
  connect(close, &QAction::triggered, controller_, &MatrixController::closeMultiview);
  menu.exec(multiviewButton_->mapToGlobal(QPoint(0, multiviewButton_->height())));
  multiviewButton_->setChecked(controller_->multiviewOpen());
}
void MatrixDock::showMultiviewEditor()
{
  MultiviewEditor editor(controller_, this);
  editor.exec();
}
void MatrixDock::showWideSceneEditor()
{
  WideSceneEditor editor(controller_, this);
  editor.exec();
  wideButton_->setChecked(!controller_->wideScenes().isEmpty());
}
void MatrixDock::showOptionsMenu()
{
  // One rule for every row: ticked, it is in the matrix; unticked, it is left out. A heading the
  // plugin draws, since a menu section's title does not show with every style.
  QMenu menu(this);
  menu.setToolTipsVisible(true);
  auto *heading = new QLabel(text("Options.InMatrix"));
  heading->setObjectName("optionsHeading");
  QFont bold = heading->font();
  bold.setBold(true);
  heading->setFont(bold);
  heading->setStyleSheet(QStringLiteral("color: #a0a3b4; background: transparent; padding: 4px 10px 2px 10px;"));
  heading->setToolTip(text("Options.InMatrix.Tip"));
  auto *headingAction = new QWidgetAction(&menu);
  headingAction->setDefaultWidget(heading);
  headingAction->setEnabled(false);
  menu.addAction(headingAction);
  if (controller_->programAvailable()) {
    auto *program = menu.addAction(text("Options.ProgramColumn"));
    program->setObjectName("programColumn");
    program->setCheckable(true);
    program->setChecked(controller_->programColumn());
    program->setToolTip(text("Options.ProgramColumn.Tip"));
    connect(program, &QAction::toggled, controller_, &MatrixController::setProgramColumn);
    menu.addSeparator();
  }
  // The screens, ticked while in the matrix. The control room's are unticked by hand: the screen
  // with OBS is pointed out, never chosen for the operator, since OBS's window can move.
  QScreen *obsScreen = window() ? window()->screen() : nullptr;
  for (const auto &o : controller_->outputs()) {
    const auto id = o->assignment.displayId;
    if (isAddedOutput(id))
      continue; // Windows and streams are not screens of the room.
    QString name = o->assignment.displayName;
    if (o->screen && o->screen == obsScreen)
      name += text("Options.ControlScreens.Obs");
    else if (!o->screen)
      name += QStringLiteral(" · offline");
    auto *action = menu.addAction(name);
    action->setObjectName(QStringLiteral("controlScreen:") + id);
    action->setCheckable(true);
    action->setChecked(!controller_->isControlScreen(id));
    action->setToolTip(text("Options.ControlScreens.Tip"));
    if (const auto *canvas = controller_->canvasOf(id); canvas && !controller_->isControlScreen(id)) {
      action->setEnabled(false); // On air as part of a canvas: take it out of the canvas first.
      action->setToolTip(text("Canvas.InOther").arg(canvas->name));
    }
    connect(action, &QAction::toggled, this, [this, id](bool inMatrix) {
      const auto *o = controller_->output(id);
      if (!inMatrix && o && o->projector &&
          !confirm(this, text("Options.ControlScreens"), text("Options.ControlScreens.Running").arg(o->assignment.displayName),
                   text("Options.ControlScreens.Stop")))
        return;
      controller_->setControlScreen(id, !inMatrix);
    });
  }
  menu.exec(optionsButton_->mapToGlobal(QPoint(0, optionsButton_->height())));
}
void MatrixDock::showCanvasEditor()
{
  CanvasEditor editor(controller_, this);
  editor.exec();
  canvasButton_->setChecked(!controller_->canvases().isEmpty());
}
void MatrixDock::showPatternMenu()
{
  QMenu menu(this);
  const auto outputs = controller_->outputs();
  const bool allIdentified = !outputs.empty() &&
    std::all_of(outputs.begin(), outputs.end(), [](const Output *o) { return o->pattern == TestPattern::Identify; });
  auto *identify = menu.addAction(text("Pattern.IdentifyAll"));
  identify->setObjectName("identifyAll");
  identify->setCheckable(true);
  identify->setChecked(allIdentified);
  identify->setEnabled(!outputs.empty());
  connect(identify, &QAction::triggered, controller_, [this, allIdentified] {
    controller_->setAllTestPatterns(allIdentified ? TestPattern::None : TestPattern::Identify);
  });
  if (!outputs.empty())
    menu.addSection(text("Pattern.PerOutput"));
  for (const auto *o : outputs) {
    const auto id = o->assignment.displayId;
    auto *sub = menu.addMenu(QStringLiteral("%1 · %2").arg(controller_->outputTitle(id), patternName(o->pattern)));
    sub->setObjectName(QStringLiteral("pattern:%1").arg(id));
    auto *group = new QActionGroup(sub);
    for (auto pattern : {TestPattern::None, TestPattern::Bars, TestPattern::Grid, TestPattern::Identify}) {
      auto *action = sub->addAction(patternName(pattern));
      action->setCheckable(true);
      action->setChecked(o->pattern == pattern);
      group->addAction(action);
      connect(action, &QAction::triggered, controller_, [this, id, pattern] { controller_->setTestPattern(id, pattern); });
    }
  }
  menu.addSeparator();
  auto *clear = menu.addAction(text("Pattern.ClearAll"));
  clear->setObjectName("clearPatterns");
  clear->setEnabled(controller_->hasTestPatterns());
  connect(clear, &QAction::triggered, controller_, [this] { controller_->setAllTestPatterns(TestPattern::None); });
  menu.exec(patternButton_->mapToGlobal(QPoint(0, patternButton_->height())));
  patternButton_->setChecked(controller_->hasTestPatterns());
}
void MatrixDock::loadPresetInPreview()
{
  if (presets_->currentIndex() < 0)
    return;
  // Preview on, then the preset is only prepared: edit it in the matrix and save it again,
  // without anything going on air unless TAKE is pressed.
  controller_->setTakeMode(true);
  controller_->recallPreset(presets_->currentText());
}
void MatrixDock::askPresetName()
{
  QDialog ask(this);
  ask.setWindowTitle(text("Presets.SaveTitle"));
  auto *layout = new QVBoxLayout(&ask);
  auto *form = new QFormLayout;
  auto *name = new QLineEdit(presets_->currentText());
  name->setObjectName("presetName");
  name->selectAll();
  form->addRow(text("Presets.Name"), name);
  layout->addLayout(form);
  // As the filters of a LivePremier memory: the title, the timer and the cue that are ready now in
  // QuickOverlay, TimeManager and CuePlayer, off at first, there only when the plugin is.
  struct Offer {
    SuiteContent kind;
    QCheckBox *box = nullptr;
    PresetContent content;
  };
  QVector<Offer> offers;
  for (auto kind : suiteContents) {
    const SuiteState state = controller_->suiteState(kind);
    // What is ready, else what is on air.
    const QString id = !state.ready.isEmpty() ? state.ready : state.onAir;
    const SuiteItem *item = state.present ? state.item(id) : nullptr;
    if (!item)
      continue;
    const KindLook kl = kindLook(kind);
    Offer offer{kind, new QCheckBox(kl.save.arg(item->name)), {item->id, item->name}};
    offer.box->setObjectName(QStringLiteral("preset") + kl.objectSuffix);
    offer.box->setToolTip(kl.saveTip);
    layout->addWidget(offer.box);
    offers.append(offer);
  }
  auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
  buttons->button(QDialogButtonBox::Ok)->setText(text("Common.Ok"));
  buttons->button(QDialogButtonBox::Cancel)->setText(text("Common.Cancel"));
  connect(buttons, &QDialogButtonBox::accepted, &ask, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, &ask, &QDialog::reject);
  connect(name, &QLineEdit::textChanged, buttons, [buttons](const QString &value) {
    buttons->button(QDialogButtonBox::Ok)->setEnabled(!value.trimmed().isEmpty());
  });
  buttons->button(QDialogButtonBox::Ok)->setEnabled(!name->text().trimmed().isEmpty());
  layout->addWidget(buttons);
  if (ask.exec() != QDialog::Accepted)
    return;
  PresetContents contents;
  for (const auto &offer : offers)
    if (offer.box->isChecked())
      contents[size_t(offer.kind)] = offer.content;
  const auto chosen = name->text().trimmed();
  if (!chosen.isEmpty())
    requestSavePreset(chosen, contents);
}
void MatrixDock::requestSavePreset(const QString &name, const PresetContents &contents)
{
  const auto &saved = controller_->presets();
  const bool exists = std::any_of(saved.begin(), saved.end(), [&](const Preset &p) { return p.name == name; });
  if (exists && !confirm(this, text("Presets.Overwrite.Title"),
      text("Presets.Overwrite.Text").arg(name),
      text("Presets.Overwrite")))
    return;
  controller_->savePreset(name, contents);
  presets_->setCurrentText(name);
}
void MatrixDock::showPresetMenu(const QString &name, const QPoint &globalPosition)
{
  const Preset *preset = nullptr;
  for (const auto &p : controller_->presets())
    if (p.name == name)
      preset = &p;
  if (!preset)
    return;
  QMenu menu(this);
  menu.setObjectName("presetMenu");
  menu.setToolTipsVisible(true);
  for (auto kind : suiteContents) {
    const PresetContent current = preset->content(kind);
    const SuiteState state = controller_->suiteState(kind);
    const KindLook kl = kindLook(kind);
    auto *sub = menu.addMenu(kl.menu);
    sub->setObjectName(QStringLiteral("presetMenu") + kl.objectSuffix);
    sub->setToolTipsVisible(true);
    // Without the plugin only "None" and what the preset names, so nothing is lost by a click.
    if (!state.present)
      sub->setToolTip(text("Presets.Content.Absent").arg(suitePluginName(kind)));
    auto *group = new QActionGroup(sub);
    const auto choose = [this, name, kind](const PresetContent &content) { controller_->setPresetContent(name, kind, content); };
    const auto add = [&](const QString &label, const PresetContent &content, bool enabled) {
      auto *action = sub->addAction(label);
      action->setCheckable(true);
      action->setChecked(current.id == content.id); // By id: a renamed title is the same title.
      action->setEnabled(enabled);
      group->addAction(action);
      connect(action, &QAction::triggered, this, [choose, content] { choose(content); });
      return action;
    };
    // Nothing ticked: nothing goes on air. Otherwise one title, or one timer.
    add(text("Presets.Content.None"), {}, true);
    sub->addSeparator();
    bool listed = false;
    for (const auto &item : state.items) {
      // A cue whose file is not there: listed, said, and its preset marked missing.
      add(item.missing ? text("Presets.Content.FileMissing").arg(item.name) : item.name, {item.id, item.name}, true);
      listed = listed || item.id == current.id;
    }
    // Ticked but gone: shown, checked, so it can be seen and replaced.
    if (current.isSet() && !listed)
      add(text("Presets.Content.MissingItem").arg(current.name), current, true);
    if (state.present && state.items.isEmpty())
      sub->addAction(text("Presets.Content.Empty"))->setEnabled(false);
  }
  menu.exec(globalPosition);
}
void MatrixDock::requestDeleteSelectedPreset()
{
  if (presets_->currentIndex() < 0)
    return;
  const auto name = presets_->currentText();
  if (confirm(this, text("Presets.Delete.Title"),
      text("Presets.Delete.Text").arg(name),
      text("Common.Delete")))
    controller_->deletePreset(name);
}
void MatrixDock::requestRemoveOutput(const QString &id)
{
  const auto *o = controller_->output(id);
  if (!o || !controller_->canRemoveOutput(id))
    return;
  const auto &saved = controller_->presets();
  const bool inPreset = std::any_of(saved.begin(), saved.end(), [&](const Preset &p) {
    return std::any_of(p.routes.begin(), p.routes.end(), [&](const Assignment &r) { return r.displayId == id; });
  });
  if (inPreset && !confirm(this, text("Output.Remove"),
      text("Output.Remove.Text").arg(o->assignment.displayName),
      text("Common.Remove")))
    return;
  // Deferred: removing the output rebuilds the cards, including the button that was clicked.
  QTimer::singleShot(0, controller_, [controller = controller_, id] { controller->removeOutput(id); });
}
void MatrixDock::requestOutputSettings(const QString &id)
{
  const auto *o = controller_->output(id);
  if (!o)
    return;
  const OutputMapping original = o->mapping;
  const QSize originalWindow = o->projector && isWindowOutput(id) ? o->projector->size() : QSize();
  const QSize target = controller_->outputPixelSize(id);
  const QSize canvas = controller_->canvasSize();

  QDialog dialog(this);
  dialog.setWindowTitle(text("Settings.Title").arg(controller_->outputTitle(id)));
  auto *layout = new QVBoxLayout(&dialog);
  layout->setContentsMargins(10, 10, 10, 10); // The suite's dialog: 10 px margins, 8 between blocks.
  layout->setSpacing(8);
  auto *labelEdit = new QLineEdit(original.label);
  labelEdit->setObjectName("outputLabel");
  labelEdit->setMaxLength(maxLabelLength);
  labelEdit->setPlaceholderText(controller_->outputTitle(id) == original.label ? QString() : controller_->outputTitle(id));
  labelEdit->setToolTip(text("Settings.Label.Tip"));
  auto *labelRow = new QFormLayout;
  labelRow->addRow(text("Settings.Label"), labelEdit);
  layout->addLayout(labelRow);
  const QString targetText = target.isEmpty() ? text("Settings.Inactive")
    : QStringLiteral("%1 × %2 px").arg(target.width()).arg(target.height());
  auto *info = themedLabel(text("Settings.Info")
    .arg(targetText, controller_->engine()->features().host).arg(canvas.width()).arg(canvas.height()), QStringLiteral("text-small text-muted"));
  layout->addWidget(info);
  // Scaling and active area are arranged with every screen, in the canvas editor.
  auto *arrangeButton = new QPushButton(text("Settings.Arrange"));
  arrangeButton->setObjectName("arrangeOutput");
  arrangeButton->setToolTip(text("Settings.Arrange.Tip"));
  layout->addWidget(arrangeButton);
  connect(arrangeButton, &QPushButton::clicked, &dialog, [this, id] {
    CanvasEditor editor(controller_, this, id);
    editor.exec();
  });
  const auto spin = [] {
    auto *box = new QSpinBox;
    box->setRange(0, 32768);
    return box;
  };
  // A source crop from an earlier version: kept while ticked. Cropping is now a custom scene's.
  QCheckBox *legacyCrop = nullptr;
  if (!original.crop.isEmpty()) {
    legacyCrop = new QCheckBox(text("Settings.LegacyCrop"));
    legacyCrop->setObjectName("legacyCrop");
    legacyCrop->setToolTip(text("Settings.LegacyCrop.Tip"));
    legacyCrop->setChecked(true);
    layout->addWidget(legacyCrop);
    auto *values = themedLabel(QStringLiteral("X %1 · Y %2 · %3 × %4 px").arg(original.crop.x()).arg(original.crop.y())
                                 .arg(original.crop.width()).arg(original.crop.height()), QStringLiteral("text-small text-muted"));
    layout->addWidget(values);
  }
  if (const auto *shared = controller_->canvasOf(id)) {
    auto *note = themedLabel(text("Settings.InCanvas").arg(shared->name), QStringLiteral("text-small text-muted"));
    note->setObjectName("inCanvas");
    note->setWordWrap(true);
    layout->insertWidget(layout->indexOf(info) + 1, note);
    if (legacyCrop)
      legacyCrop->setEnabled(false);
  }
  QCheckBox *autoRestart = nullptr;
  QSpinBox *windowWidth = nullptr;
  QSpinBox *windowHeight = nullptr;
  if (!isAddedOutput(id)) {
    autoRestart = new QCheckBox(text("Settings.AutoRestart"));
    autoRestart->setObjectName("autoRestart");
    autoRestart->setToolTip(text("Settings.AutoRestart.Tip"));
    autoRestart->setChecked(original.autoRestart);
    layout->addWidget(autoRestart);
  }
  if (isAddedOutput(id)) {
    windowWidth = spin();
    windowHeight = spin();
    windowWidth->setMaximum(maxSurfacePixels);
    windowHeight->setMaximum(maxSurfacePixels);
    windowWidth->setValue(original.windowSize.width());
    windowHeight->setValue(original.windowSize.height());
    auto *sizeRow = new QFormLayout;
    const bool stream = isStreamOutput(id);
    sizeRow->addRow(stream ? text("Settings.StreamWidth") : text("Settings.WindowWidth"), windowWidth);
    sizeRow->addRow(stream ? text("Settings.StreamHeight") : text("Settings.WindowHeight"), windowHeight);
    layout->addLayout(sizeRow);
  }
  // Every change goes on air at once, to line it up by eye. Cancel puts everything back.
  // What this dialog owns: the rest (scaling, active area) may change meanwhile in the canvas editor.
  const auto apply = [=] {
    OutputMapping next = controller_->output(id) ? controller_->output(id)->mapping : original;
    next.crop = legacyCrop && legacyCrop->isChecked() ? original.crop : QRect();
    next.autoRestart = autoRestart && autoRestart->isChecked();
    next.label = labelEdit->text();
    if (windowWidth && windowWidth->value() > 0 && windowHeight->value() > 0)
      next.windowSize = QSize(windowWidth->value(), windowHeight->value());
    controller_->setOutputMapping(id, next);
  };
  connect(labelEdit, &QLineEdit::textEdited, &dialog, apply);
  if (legacyCrop)
    connect(legacyCrop, &QCheckBox::toggled, &dialog, apply);
  if (autoRestart)
    connect(autoRestart, &QCheckBox::toggled, &dialog, apply);
  if (windowWidth) {
    connect(windowWidth, &QSpinBox::valueChanged, &dialog, apply);
    connect(windowHeight, &QSpinBox::valueChanged, &dialog, apply);
  }
  auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
  // Qt's own words follow Qt's translations, not the panel's: say them in the panel's language.
  buttons->button(QDialogButtonBox::Ok)->setText(text("Common.Ok"));
  buttons->button(QDialogButtonBox::Cancel)->setText(text("Common.Cancel"));
  connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
  // Removing is rare and cannot be undone: here, not as a button on every row.
  constexpr int removeResult = 2;
  if (controller_->canRemoveOutput(id)) {
    auto *removeButton = buttons->addButton(text("Output.Remove"), QDialogButtonBox::DestructiveRole);
    removeButton->setObjectName("removeOutput");
    removeButton->setToolTip(text("Output.Remove.Tip"));
    connect(removeButton, &QPushButton::clicked, &dialog, [&dialog] { dialog.done(removeResult); });
  }
  layout->addWidget(buttons);
  const int result = dialog.exec();
  if (result == removeResult) {
    controller_->setOutputMapping(id, original); // Unchanged if the removal is then cancelled.
    requestRemoveOutput(id);
    return;
  }
  if (result != QDialog::Accepted) {
    // Back to what this dialog found; what the canvas editor kept with OK stays.
    if (const auto *now = controller_->output(id)) {
      OutputMapping back = now->mapping;
      back.label = original.label;
      back.crop = original.crop;
      back.autoRestart = original.autoRestart;
      back.windowSize = original.windowSize;
      controller_->setOutputMapping(id, back);
    }
    // A free-size window has no stored size to go back to.
    const auto *current = controller_->output(id);
    if (current && current->projector && originalWindow.isValid())
      current->projector->resize(originalWindow);
  }
  updateRoutes();
}
void MatrixDock::activateCell(int row, int column)
{
  if (row < 0 || row >= rows_.size() || column <= 0 || column > columns_.size())
    return;
  if (columns_[column - 1] == programColumnId)
    controller_->routeProgram(rows_[row]); // Ignores anything that is not an OBS scene.
  else
    controller_->route(columns_[column - 1], rows_[row]);
}
void MatrixDock::rebuildMatrix()
{
  // Clearing the table loses the keyboard position: find the same crosspoint again afterwards.
  const int oldRow = table_->currentRow();
  const int oldColumn = table_->currentColumn();
  const QString keepRow = oldRow >= 0 && oldRow < rows_.size() ? rows_[oldRow] : QString();
  const QString keepColumn = oldColumn > 0 && oldColumn <= columns_.size() ? columns_[oldColumn - 1] : QString();
  rows_.clear();
  columns_.clear();
  QStringList labels;
  QStringList kinds;
  if (controller_->engine()->features().followProgram) {
    rows_.append(programRoute());
    labels.append(QStringLiteral("Follow Program"));
    kinds.append(QString());
  }
  for (const auto &i : controller_->inputs()) {
    if ((typeFilter_ == 1 && !i.scene) || (typeFilter_ == 2 && i.scene) ||
        !i.name.contains(search_->text(), Qt::CaseInsensitive))
      continue;
    rows_.append(i.uuid);
    labels.append(i.name);
    kinds.append(i.wide ? text("Input.Wide") : i.scene ? text("Input.Scene") : text("Input.Source"));
  }
  table_->clear();
  table_->setRowCount(rows_.size());
  table_->setColumnCount(int(controller_->outputs().size()) + 2);
  QStringList headers{text("Matrix.Inputs")};
  table_->setHorizontalHeaderItem(0, new QTableWidgetItem(headers[0]));
  int index = 0;
  if (controller_->programColumn()) {
    // OBS's Program first: it drives the stream, so it is set apart from the screens.
    columns_.append(programColumnId);
    ++index;
    headers.append(text("Matrix.ProgramColumn.Tip"));
    auto *heading = new QTableWidgetItem(QStringLiteral("PGM"));
    heading->setIcon(tallyIcon(tallyColor));
    heading->setData(Qt::UserRole, QStringLiteral("program"));
    heading->setToolTip(headers.back());
    QFont bold = heading->font();
    bold.setBold(true);
    heading->setFont(bold);
    table_->setHorizontalHeaderItem(index, heading);
  }
  for (const auto &o : controller_->outputs()) {
    if (controller_->isControlScreen(o->assignment.displayId))
      continue; // The control room's own screen: never an output, so no column.
    // A canvas is one column, its leader's: the other members follow it.
    const auto *canvas = controller_->canvasOf(o->assignment.displayId);
    if (canvas && controller_->canvasLeader(o->assignment.displayId) != o->assignment.displayId)
      continue;
    columns_.append(o->assignment.displayId);
    ++index;
    const bool available = o->screen || isAddedOutput(o->assignment.displayId);
    QString title = controller_->outputTitle(o->assignment.displayId);
    if (canvas) {
      QStringList members;
      for (const auto &m : canvas->members)
        if (controller_->output(m.displayId))
          members.append(controller_->outputTitle(m.displayId));
      title = canvas->name;
      headers.append(text("Matrix.Canvas.Tip").arg(canvas->name, members.join(QStringLiteral(", "))));
    } else {
      headers.append(QStringLiteral("%1 · %2%3").arg(title)
        .arg(o->assignment.displayName, available ? QString() : QStringLiteral(" · offline")));
    }
    // Short heading: the column stays narrow, the full name is in the tooltip.
    auto *heading = new QTableWidgetItem(title);
    heading->setIcon(tallyIcon(tallyColorFor(outputState(controller_, *o).tally)));
    heading->setData(Qt::UserRole, outputState(controller_, *o).tally);
    heading->setToolTip(headers.back());
    table_->setHorizontalHeaderItem(index, heading);
  }
  // Canvas members other than the leader have no column of their own.
  table_->setColumnCount(index + 1);
  table_->setColumnWidth(0, 130);
  // A label widens its column, up to a limit: beyond it the heading ends in "…".
  const auto metrics = table_->horizontalHeader()->fontMetrics();
  for (int c = 1; c < table_->columnCount(); ++c) {
    const auto *heading = table_->horizontalHeaderItem(c);
    // Text, tally dot and padding.
    const int wanted = metrics.horizontalAdvance(heading ? heading->text() : QString()) + 36;
    table_->setColumnWidth(c, std::clamp(wanted, 64, 124));
  }
  for (int row = 0; row < rows_.size(); ++row) {
    auto *label = new QTableWidgetItem(labels[row]);
    label->setData(Kind, kinds[row]);
    label->setToolTip(row == 0 ? text("Matrix.Program.Tip")
                               : QStringLiteral("%1 · %2").arg(kinds[row], labels[row]));
    table_->setItem(row, 0, label);
    for (int c = 1; c < table_->columnCount(); ++c) {
      auto *cell = new QTableWidgetItem;
      if (columns_.value(c - 1) == programColumnId && !controller_->isProgramScene(rows_[row])) {
        cell->setData(Unavailable, true);
        cell->setFlags(Qt::NoItemFlags);
        table_->setItem(row, c, cell);
        continue;
      }
      cell->setToolTip(QStringLiteral("%1 → %2").arg(labels[row], headers[c]));
      cell->setData(Qt::AccessibleTextRole, text("Matrix.Cell").arg(labels[row]).arg(c));
      table_->setItem(row, c, cell);
    }
  }
  const int newRow = rows_.indexOf(keepRow);
  const int newColumn = columns_.indexOf(keepColumn);
  if (!keepRow.isEmpty() && newRow >= 0)
    table_->setCurrentCell(newRow, keepColumn.isEmpty() || newColumn < 0 ? oldColumn : newColumn + 1);
  updateRoutes();
}
void MatrixDock::rebuildOutputs()
{
  clearLayout(outputs_);
  for (const auto &o : controller_->outputs()) {
    const auto id = o->assignment.displayId;
    if (controller_->isControlScreen(id))
      continue; // A control-room screen is not an output.
    // One line: tally strip, start/stop, screen or window, name, "source → next", warning, settings.
    auto *row = new QWidget;
    row->setObjectName("outputRow");
    row->setAttribute(Qt::WA_StyledBackground);
    row->setProperty("displayId", id);
    row->setFixedHeight(30);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 2, 0, 2);
    layout->setSpacing(6);
    auto *tally = new QFrame;
    tally->setObjectName("tally");
    tally->setFixedWidth(3);
    layout->addWidget(tally);
    auto *run = iconButton(icon::play, QString(), QStringLiteral("▶"));
    run->setObjectName("run");
    layout->addWidget(run);
    auto *kind = new QLabel;
    kind->setObjectName("outputKind");
    kind->setFixedSize(14, 14);
    layout->addWidget(kind);
    auto *name = new ElidedLabel;
    name->setObjectName("outputName");
    name->setFullText(controller_->outputTitle(id));
    QFont bold = name->font();
    bold.setBold(true);
    name->setFont(bold);
    name->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    name->setMinimumWidth(36);
    name->setMaximumWidth(std::min(96, name->fontMetrics().horizontalAdvance(controller_->outputTitle(id)) + 2));
    layout->addWidget(name);
    auto *route = new RouteLabel;
    route->setObjectName("route");
    layout->addWidget(route, 1);
    auto *flag = new QLabel;
    flag->setObjectName("outputFlag");
    flag->setFixedSize(14, 14);
    flag->hide();
    layout->addWidget(flag);
    if (controller_->engine()->features().freeze) {
      auto *freeze = iconButton(icon::freeze, QString(), QStringLiteral("F"));
      freeze->setObjectName("freeze");
      freeze->setCheckable(true); // Lit while frozen.
      layout->addWidget(freeze);
      connect(freeze, &QPushButton::clicked, this, [this, id](bool checked) {
        controller_->setFrozen(id, checked);
        updateRoutes(); // The button follows the controller, which may have refused.
      });
    }
    auto *settings = iconButton(icon::gear, text("Output.Settings.Tip").arg(controller_->outputTitle(id)), QStringLiteral("…"));
    settings->setObjectName("outputSettings");
    settings->setCheckable(true); // Lit while the output differs from the default mapping.
    layout->addWidget(settings);
    connect(settings, &QPushButton::clicked, this, [this, id] { requestOutputSettings(id); });
    connect(run, &QPushButton::clicked, this, [this, id] {
      const auto *o = controller_->output(id);
      if (o && (o->projector || o->streaming))
        controller_->stop(id);
      else
        controller_->start(id);
    });
    outputs_->addWidget(row);
  }
  outputs_->addStretch();
  updateOutputsVisibility();
}
void MatrixDock::updateRoutes()
{
  // A transition under way, from TAKE or from a click in Diretta: the bar under the TAKE follows it.
  if (controller_->takeProgress() >= 0.0f && !takeTimer_->isActive())
    takeTimer_->start();
  int connected = 0;
  int live = 0;
  int onAirCount = 0;
  for (int c = 0; c < columns_.size(); ++c) {
    if (columns_[c] == programColumnId) {
      const QString onAir = controller_->programScene();
      const QString next = controller_->programNext();
      for (int r = 0; r < rows_.size(); ++r)
        if (auto *cell = table_->item(r, c + 1)) {
          cell->setData(Selected, rows_[r] == onAir);
          cell->setData(Pending, !next.isEmpty() && rows_[r] == next);
          cell->setData(Live, true); // Program is always on air.
        }
      continue;
    }
    const auto *o = controller_->output(columns_[c]);
    if (!o)
      continue;
    const bool available = o->screen || isAddedOutput(o->assignment.displayId);
    connected += available ? 1 : 0;
    live += o->rendering ? 1 : 0;
    const bool onAir = o->rendering && ((o->projector && o->projector->isOnScreen()) || o->streaming) && !o->assignment.black &&
      controller_->sourceAvailable(o->assignment.sourceUuid);
    onAirCount += onAir ? 1 : 0;
    for (int r = 0; r < rows_.size(); ++r) {
      if (auto *cell = table_->item(r, c + 1)) {
        cell->setData(Selected, isSelected(o->assignment, rows_[r]));
        cell->setData(Pending, o->pending && isSelected(o->preview, rows_[r]));
        cell->setData(Live, onAir);
      }
    }
  }
  Q_UNUSED(onAirCount);
  for (int c = 0; c < columns_.size(); ++c)
    if (auto *heading = table_->horizontalHeaderItem(c + 1))
      if (const auto *o = controller_->output(columns_[c]))
        // Same colour as the row's strip: red on air, as the crosspoints.
        if (const auto tally = outputState(controller_, *o).tally; heading->data(Qt::UserRole).toString() != tally) {
          heading->setData(Qt::UserRole, tally);
          heading->setIcon(tallyIcon(tallyColorFor(tally)));
        }
  QString outputsTip = text("Outputs.Tip")
    .arg(controller_->inputs().size()).arg(connected).arg(live).arg(versionText_, QString::fromUtf8(about::author));
  // With no row, why: every screen is out of the matrix, or there is no output at all.
  if (shownOutputs() == 0)
    outputsTip += QStringLiteral("\n\n") + (controller_->outputs().empty() ? text("Outputs.Empty") : text("Outputs.AllExcluded"));
  outputsToggle_->setToolTip(outputsTip);
  for (int i = 0; i < outputs_->count(); ++i) {
    auto *row = outputs_->itemAt(i)->widget();
    if (!row || row->objectName() != QStringLiteral("outputRow"))
      continue;
    const auto *o = controller_->output(row->property("displayId").toString());
    if (!o)
      continue;
    const bool available = o->screen || isAddedOutput(o->assignment.displayId);
    const bool missing = !o->assignment.sourceUuid.isEmpty() && !controller_->sourceAvailable(o->assignment.sourceUuid);
    const auto state = outputState(controller_, *o);
    const QString title = controller_->outputTitle(o->assignment.displayId);
    // The state is the strip's colour, with its word in the tooltip and for the tests.
    row->setProperty("stateText", state.text);
    setStyleProperty(row, "tally", state.tally);
    setStyleProperty(row->findChild<QFrame *>("tally"), "tally", state.tally);
    const bool window = isWindowOutput(o->assignment.displayId);
    const bool stream = isStreamOutput(o->assignment.displayId);
    const char *kindIcon = !available ? icon::monitorOff : window || stream ? icon::window : icon::monitor;
    auto *kind = row->findChild<QLabel *>("outputKind");
    if (kind->property("icon").toString() != QString::fromLatin1(kindIcon)) {
      kind->setProperty("icon", QString::fromLatin1(kindIcon));
      kind->setPixmap(svgPixmap(kindIcon, available ? look::muted : look::faint, 14));
    }
    kind->setToolTip(QStringLiteral("%1: %2").arg(stream ? QStringLiteral("NDI") : window ? text("Output.Kind.Window") : text("Output.Kind.Screen"),
                                                  o->assignment.displayName));
    auto *flag = row->findChild<QLabel *>("outputFlag");
    flag->setVisible(state.flag != nullptr);
    if (state.flag) {
      const QString key = QString::fromLatin1(state.flag) + state.tally;
      if (flag->property("icon").toString() != key) {
        flag->setProperty("icon", key);
        flag->setPixmap(svgPixmap(state.flag, state.tally == QStringLiteral("error") ? tallyColor : pendingColor, 14));
      }
      flag->setToolTip(state.why);
    }
    const bool patterned = o->pattern != TestPattern::None;
    const bool black = !patterned && (o->assignment.black || o->assignment.sourceUuid.isEmpty());
    const QString current = patterned ? text("Route.Test").arg(patternName(o->pattern))
      : o->assignment.black ? text("Route.Black")
      : o->assignment.sourceUuid.isEmpty() ? text("Route.None") : o->assignment.sourceName;
    const bool nextBlack = o->pending && (o->preview.black || o->preview.sourceUuid.isEmpty());
    const QString next = !o->pending ? QString() : nextBlack ? text("Route.Black") : o->preview.sourceName;
    auto *route = static_cast<RouteLabel *>(row->findChild<QWidget *>("route"));
    route->setRoute(current, black, missing, o->pending, next, nextBlack);
    QString tip = text("Output.Row.Tip").arg(title, o->assignment.displayName, state.why, current);
    if (o->pending)
      tip += text("Output.Row.Next").arg(next);
    row->setToolTip(tip + QStringLiteral("."));
    route->setToolTip(row->toolTip());
    row->findChild<QLabel *>("outputName")->setToolTip(row->toolTip());
    auto *run = row->findChild<QPushButton *>("run");
    const bool running = !o->projector.isNull() || o->streaming;
    if (run->property("running").toBool() != running || run->icon().isNull()) {
      run->setProperty("running", running);
      run->setIcon(lineIcon(running ? icon::stop : icon::play));
    }
    const auto runText = running ? text("Output.Stop").arg(title) : text("Output.Start").arg(title);
    run->setToolTip(available ? runText : text("State.Offline.Why"));
    run->setAccessibleName(runText);
    run->setEnabled(available);
    row->findChild<QPushButton *>("outputSettings")->setChecked(!o->mapping.isDefault());
    if (auto *freeze = row->findChild<QPushButton *>("freeze")) {
      const QString id = o->assignment.displayId;
      const auto *canvas = controller_->canvasOf(id);
      const QString freezeTip = canvas ? text("Output.Freeze.Canvas.Tip").arg(canvas->name) : text("Output.Freeze.Tip").arg(title);
      freeze->setChecked(controller_->isFrozen(id));
      freeze->setEnabled(controller_->isFrozen(id) || controller_->canFreeze(id));
      freeze->setToolTip(freezeTip);
      freeze->setAccessibleName(freezeTip);
    }
  }
  table_->viewport()->update();
  updatePresetMarks();
  updateTake();
}
void MatrixDock::updatePresets()
{
  const auto current = presets_->currentText();
  const QSignalBlocker comboBlocker(presets_);
  const QSignalBlocker listBlocker(presetList_);
  presets_->clear();
  presetList_->clear();
  // Asked once for every preset: what QuickOverlay, TimeManager and CuePlayer have now.
  std::array<SuiteState, suiteContents.size()> states;
  for (auto kind : suiteContents)
    states[size_t(kind)] = controller_->suiteState(kind);
  for (const auto &p : controller_->presets()) {
    presets_->addItem(p.name);
    auto *item = new QListWidgetItem(p.name);
    item->setData(PresetName, p.name);
    // The title, timer and cue ticked for its TAKE: small icons; the names in the tooltip.
    const QStringList missing = controller_->missingContent(p.name);
    QStringList lines{p.name};
    QVector<QPixmap> marks;
    for (auto kind : suiteContents) {
      const PresetContent &c = p.content(kind);
      if (!c.isSet())
        continue;
      const bool gone = !states[size_t(kind)].usable(c.id);
      const KindLook kl = kindLook(kind);
      lines << QStringLiteral("%1: %2").arg(kl.label, c.name);
      marks << svgPixmap(kl.mark, gone ? pendingColor : look::muted, 13);
    }
    if (!marks.isEmpty()) {
      // Side by side, 4 points apart, at the screen's resolution.
      const qreal ratio = marks.first().devicePixelRatio();
      const QSizeF one = marks.first().deviceIndependentSize();
      QPixmap both(QSize(int((one.width() * marks.size() + 4 * (marks.size() - 1)) * ratio), int(one.height() * ratio)));
      both.setDevicePixelRatio(ratio);
      both.fill(Qt::transparent);
      QPainter painter(&both);
      for (int i = 0; i < marks.size(); ++i)
        painter.drawPixmap(QPointF(i * (one.width() + 4), 0), marks[i]);
      painter.end();
      item->setData(ContentIcons, both);
    }
    item->setData(ContentMissing, !missing.isEmpty());
    if (!missing.isEmpty())
      lines << text("Presets.Content.MissingTip").arg(missing.join(QStringLiteral(", ")));
    item->setToolTip(lines.join(QStringLiteral("\n")));
    presetList_->addItem(item);
  }
  const int index = presets_->findText(current);
  presets_->setCurrentIndex(index >= 0 ? index : presets_->count() > 0 ? 0 : -1);
  presetList_->setCurrentRow(presets_->currentIndex());
  presets_->setPlaceholderText(text("Presets.None"));
  const bool hasSelection = presets_->currentIndex() >= 0;
  recall_->setEnabled(hasSelection);
  loadPreview_->setEnabled(hasSelection);
  loadPreviewFromList_->setEnabled(hasSelection);
  remove_->setEnabled(hasSelection);
  removeFromList_->setEnabled(hasSelection);
  updatePresetMarks();
}
void MatrixDock::updatePresetMarks()
{
  for (int i = 0; i < presetList_->count(); ++i) {
    auto *item = presetList_->item(i);
    item->setData(Active, controller_->isPresetActive(item->data(PresetName).toString()));
    item->setData(Prepared, controller_->isPresetPrepared(item->data(PresetName).toString()));
  }
}
} // namespace matrix
