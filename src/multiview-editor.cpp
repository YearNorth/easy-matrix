// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#include "multiview-editor.hpp"
#include "render-surface.hpp"
#include "text.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>

namespace matrix {
namespace {
constexpr int KeyRole = Qt::UserRole;
constexpr int ContentRole = Qt::UserRole + 1;
constexpr int IdRole = Qt::UserRole + 2;
constexpr int NameRole = Qt::UserRole + 3;
// What a new cell takes: a canvas is wide, the rest one unit.
QSize cellSize(const ViewLayout &layout, const ViewCell &cell)
{
  const bool wide = cell.id.startsWith(QStringLiteral("canvas:")) || isWideRoute(cell.id);
  return wide && layout.columns >= 2 ? QSize(2, 1) : QSize(1, 1);
}
QString itemName(const MatrixController::ViewItem &item)
{
  switch (item.content) {
  case ViewContent::Output: return text("View.OnAir").arg(item.name);
  case ViewContent::OutputPreview: return text("View.Next").arg(item.name);
  default: return item.name;
  }
}
} // namespace

MultiviewEditor::MultiviewEditor(MatrixController *controller, QWidget *parent)
  : QDialog(parent), controller_(controller), original_(controller->multiviewSettings()), working_(original_)
{
  setObjectName("multiviewEditor");
  setWindowTitle(text("View.Title"));
  controller->setMultiviewEditing(true); // The next pictures are held, as for an open multiviewer.
  auto *root = new QVBoxLayout(this);
  root->setContentsMargins(10, 10, 10, 10); // The suite's dialog: 10 px margins, 8 between blocks.
  root->setSpacing(8);
  auto *top = new QHBoxLayout;
  top->setSpacing(6);
  presets_ = new QComboBox;
  presets_->setObjectName("viewPresets");
  presets_->setMinimumContentsLength(14);
  name_ = new QLineEdit;
  name_->setObjectName("viewName");
  name_->setMaxLength(maxLabelLength);
  name_->setPlaceholderText(text("View.Name"));
  new_ = new QPushButton(text("Canvas.New"));
  new_->setObjectName("viewNew");
  auto *templates = new QMenu(new_);
  connect(templates->addAction(text("View.Template.Empty")), &QAction::triggered, this, [this] { newPreset(false, false); });
  connect(templates->addAction(text("View.Template.Automatic")), &QAction::triggered, this, [this] { newPreset(true, false); });
  templates->addSeparator();
  auto *duplicate = templates->addAction(text("Wide.Duplicate"));
  duplicate->setObjectName("viewDuplicate");
  connect(duplicate, &QAction::triggered, this, [this] { newPreset(false, true); });
  new_->setMenu(templates);
  delete_ = new QPushButton(text("Common.Delete"));
  delete_->setObjectName("viewDelete");
  top->addWidget(presets_, 1);
  top->addWidget(name_, 1);
  top->addWidget(new_);
  top->addWidget(delete_);
  root->addLayout(top);
  hint_ = new QLabel;
  hint_->setObjectName("viewHint");
  hint_->setWordWrap(true);
  root->addWidget(hint_);

  // What can be shown, and the multiviewer itself.
  auto *body = new QHBoxLayout;
  body->setSpacing(8);
  items_ = new QListWidget;
  items_->setObjectName("viewItems");
  items_->setToolTip(text("View.Items.Tip"));
  items_->setMaximumWidth(240);
  body->addWidget(items_);
  preview_ = controller->engine()->createMultiviewPreview(this);
  if (preview_) {
    preview_->setToolTip(text("View.Grid.Tip"));
    body->addWidget(preview_, 1);
  }
  root->addLayout(body, 1);

  // The selected cell: where, and what it shows.
  auto *cellRow = new QGridLayout;
  selectedTitle_ = new QLabel;
  const auto spin = [](const char *name) {
    auto *box = new QSpinBox;
    box->setRange(1, ViewLayout::maxSide);
    box->setObjectName(name);
    return box;
  };
  x_ = spin("viewColumn");
  y_ = spin("viewRow");
  width_ = spin("viewWidth");
  height_ = spin("viewHeight");
  showName_ = new QCheckBox(text("View.ShowName"));
  showName_->setObjectName("viewShowName");
  showTally_ = new QCheckBox(text("View.ShowTally"));
  showTally_->setObjectName("viewShowTally");
  showResolution_ = new QCheckBox(text("View.ShowResolution"));
  showResolution_->setObjectName("viewShowResolution");
  showAudio_ = new QCheckBox(text("View.ShowAudio"));
  showAudio_->setObjectName("viewShowAudio");
  showSignal_ = new QCheckBox(text("View.ShowSignal"));
  showSignal_->setObjectName("viewShowSignal");
  showSignal_->setToolTip(text("View.ShowSignal.Tip"));
  remove_ = new QPushButton(text("View.Remove"));
  remove_->setObjectName("viewRemove");
  cellRow->addWidget(selectedTitle_, 0, 0, 1, 8);
  cellRow->addWidget(remove_, 0, 8, Qt::AlignRight);
  cellRow->addWidget(new QLabel(text("View.Column")), 1, 0);
  cellRow->addWidget(x_, 1, 1);
  cellRow->addWidget(new QLabel(text("View.Row")), 1, 2);
  cellRow->addWidget(y_, 1, 3);
  cellRow->addWidget(new QLabel(text("Settings.Width")), 1, 4);
  cellRow->addWidget(width_, 1, 5);
  cellRow->addWidget(new QLabel(text("Settings.Height")), 1, 6);
  cellRow->addWidget(height_, 1, 7);
  root->addLayout(cellRow);
  auto *show = new QHBoxLayout;
  show->addWidget(new QLabel(text("View.Show")));
  show->addWidget(showName_);
  show->addWidget(showTally_);
  show->addWidget(showResolution_);
  show->addWidget(showAudio_);
  show->addWidget(showSignal_);
  show->addStretch(1);
  root->addLayout(show);
  // The whole grid.
  auto *gridRow = new QHBoxLayout;
  columns_ = spin("viewColumns");
  rows_ = spin("viewRows");
  gridRow->addWidget(new QLabel(text("View.Columns")));
  gridRow->addWidget(columns_);
  gridRow->addWidget(new QLabel(text("View.Rows")));
  gridRow->addWidget(rows_);
  gridRow->addStretch(1);
  arrange_ = new QPushButton(text("View.Arrange"));
  arrange_->setObjectName("viewArrange");
  arrange_->setToolTip(text("View.Arrange.Tip"));
  clear_ = new QPushButton(text("View.Clear"));
  clear_->setObjectName("viewClear");
  gridRow->addWidget(arrange_);
  gridRow->addWidget(clear_);
  root->addLayout(gridRow);
  auto *buttons = new QHBoxLayout;
  buttons->setSpacing(6);
  buttons->addStretch(1);
  // The suite's editor buttons, as QuickOverlay's and TimeManager's: changes are live, Undo
  // changes puts back what there was, Close keeps them.
  auto *revert = new QPushButton(text("Editor.Revert"));
  revert->setObjectName("editorRevert");
  revert->setToolTip(text("Editor.Revert.Tip"));
  revert->setAutoDefault(false);
  auto *close = new QPushButton(text("Editor.Close"));
  close->setObjectName("editorClose");
  close->setAutoDefault(false);
  connect(revert, &QPushButton::clicked, this, &MultiviewEditor::revert);
  connect(close, &QPushButton::clicked, this, &MultiviewEditor::accept);
  // As wide as their words, at the right edge, whatever is beside them (the note on the left
  // may be hidden).
  for (auto *button : {revert, close})
    button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
  buttons->addStretch(0);
  buttons->addWidget(revert);
  buttons->addWidget(close);
  root->addLayout(buttons);

  connect(presets_, &QComboBox::currentIndexChanged, this, [this](int index) {
    if (!updating_)
      choose(index);
  });
  connect(name_, &QLineEdit::textEdited, this, [this](const QString &name) {
    auto *p = current();
    if (!p || name.simplified().isEmpty())
      return; // A layout always has a name: an empty field keeps the last one.
    p->name = name.simplified();
    const QSignalBlocker blocker(presets_);
    presets_->setItemText(presets_->currentIndex(), p->name);
    apply();
  });
  connect(delete_, &QPushButton::clicked, this, &MultiviewEditor::deletePreset);
  connect(items_, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
    if (!updating_)
      toggle(item);
  });
  connect(items_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *item) {
    if (updating_ || !item || !layout())
      return;
    const int index = layout()->indexOf(item->data(KeyRole).toString());
    if (index >= 0 && index != selected_) {
      selected_ = index;
      refreshSelection();
      updatePreview();
    }
  });
  if (preview_) {
    connect(preview_, &MultiviewPreview::selectedChanged, this, [this](int index) {
      selected_ = index;
      refreshSelection();
      updatePreview();
    });
    connect(preview_, &MultiviewPreview::areaChanged, this, &MultiviewEditor::setArea);
  }
  const auto edited = [this] {
    if (updating_ || !selectedCell())
      return;
    const QRect wanted(x_->value() - 1, y_->value() - 1, width_->value(), height_->value());
    if (layout()->isFree(wanted, selected_))
      setArea(selected_, wanted);
    else
      refreshSelection(); // Not there: back to where it is.
  };
  for (auto *box : {x_, y_, width_, height_})
    connect(box, &QSpinBox::valueChanged, this, edited);
  const auto flags = [this] {
    auto *c = selectedCell();
    if (updating_ || !c)
      return;
    c->showName = showName_->isChecked();
    c->showTally = showTally_->isChecked();
    c->showResolution = showResolution_->isChecked();
    c->showAudio = showAudio_->isChecked();
    c->showSignal = showSignal_->isChecked();
    apply();
  };
  for (auto *box : {showName_, showTally_, showResolution_, showAudio_, showSignal_})
    connect(box, &QCheckBox::toggled, this, flags);
  connect(remove_, &QPushButton::clicked, this, [this] {
    if (!selectedCell())
      return;
    layout()->cells.removeAt(selected_);
    selected_ = std::min(selected_, int(layout()->cells.size()) - 1);
    apply();
    refresh();
  });
  const auto resized = [this] {
    if (updating_ || !layout())
      return;
    layout()->columns = columns_->value();
    layout()->rows = rows_->value();
    apply();
    refresh();
  };
  connect(columns_, &QSpinBox::valueChanged, this, resized);
  connect(rows_, &QSpinBox::valueChanged, this, resized);
  connect(arrange_, &QPushButton::clicked, this, [this] {
    if (!layout())
      return;
    *layout() = arrangedView(*layout());
    selected_ = std::min(selected_, int(layout()->cells.size()) - 1);
    apply();
    refresh();
  });
  connect(clear_, &QPushButton::clicked, this, [this] {
    if (!layout())
      return;
    layout()->cells.clear();
    selected_ = -1;
    apply();
    refresh();
  });
  // What the preview shows changes with the routes, the outputs and OBS: drawn again.
  connect(controller, &MatrixController::routesChanged, this, &MultiviewEditor::updatePreview);
  connect(controller, &MatrixController::viewChanged, this, &MultiviewEditor::updatePreview);
  connect(controller, &MatrixController::topologyChanged, this, &MultiviewEditor::refreshLater);
  connect(controller, &MatrixController::sourcesChanged, this, &MultiviewEditor::refreshLater);
  connect(controller, &MatrixController::multiviewSignalsChanged, this, &MultiviewEditor::updatePreview);

  selected_ = layout() && !layout()->cells.isEmpty() ? 0 : -1;
  refresh();
  resize(960, 700);
}
MultiviewEditor::~MultiviewEditor()
{
  finish();
}
ViewPreset *MultiviewEditor::current()
{
  const int index = working_.indexOf(working_.active);
  return index >= 0 ? &working_.presets[index] : nullptr;
}
ViewLayout *MultiviewEditor::layout()
{
  auto *p = current();
  return p ? &p->layout : nullptr;
}
ViewCell *MultiviewEditor::selectedCell()
{
  auto *l = layout();
  return l && selected_ >= 0 && selected_ < l->cells.size() ? &l->cells[selected_] : nullptr;
}
void MultiviewEditor::apply()
{
  if (controller_)
    controller_->setMultiviewSettings(working_, false);
  updatePreview();
}
void MultiviewEditor::updatePreview()
{
  if (!controller_ || !preview_)
    return;
  const auto *l = layout();
  MultiviewPlan plan = controller_->multiviewPlan(l);
  plan.editing = true;
  plan.selected = selectedCell() ? selected_ : -1;
  controller_->engine()->setMultiviewTiles(*preview_, plan);
  preview_->setGrid(l ? *l : ViewLayout{0, 0, {}}, plan.selected, controller_->multiviewAspect());
}
void MultiviewEditor::choose(int index)
{
  // The first entry is the automatic layout.
  working_.active = index <= 0 || index > working_.presets.size() ? QString() : working_.presets[index - 1].id;
  selected_ = layout() && !layout()->cells.isEmpty() ? 0 : -1;
  apply(); // The multiviewer switches to it at once.
  refresh();
}
void MultiviewEditor::newPreset(bool fromAutomatic, bool duplicate)
{
  if (!controller_)
    return;
  ViewPreset p;
  p.id = working_.newId();
  if (duplicate && current()) {
    p.layout = current()->layout;
    p.name = text("Wide.CopyName").arg(current()->name);
  } else if (duplicate || fromAutomatic) {
    // The automatic layout, made editable.
    p.layout = controller_->automaticView();
    p.name = text("View.Template.Automatic");
  } else {
    p.name = text("View.DefaultName").arg(working_.presets.size() + 1);
  }
  working_.presets.append(p);
  working_.active = p.id;
  selected_ = p.layout.cells.isEmpty() ? -1 : 0;
  apply();
  refresh();
  name_->setFocus();
  name_->selectAll();
}
void MultiviewEditor::deletePreset()
{
  const int index = working_.indexOf(working_.active);
  if (index < 0)
    return; // The automatic layout cannot go.
  working_.presets.removeAt(index);
  working_.active = index < working_.presets.size() ? working_.presets[index].id
                  : working_.presets.isEmpty()      ? QString()
                                                    : working_.presets.back().id;
  selected_ = layout() && !layout()->cells.isEmpty() ? 0 : -1;
  apply();
  refresh();
}
void MultiviewEditor::toggle(QListWidgetItem *item)
{
  auto *l = layout();
  if (!l)
    return;
  const QString key = item->data(KeyRole).toString();
  if (item->checkState() == Qt::Checked) {
    if (l->indexOf(key) >= 0)
      return;
    ViewCell cell;
    cell.content = ViewContent(item->data(ContentRole).toInt());
    cell.id = item->data(IdRole).toString();
    cell.name = item->data(NameRole).toString();
    QSize size = cellSize(*l, cell);
    QRect at = l->firstFree(size);
    if (at.isNull())
      at = l->firstFree(size = QSize(1, 1));
    // No room: one more row, if the grid can still grow.
    if (at.isNull() && l->rows < ViewLayout::maxSide) {
      ++l->rows;
      at = l->firstFree(size);
    }
    if (!at.isNull()) {
      cell.area = at;
      cell.showAudio = cell.content == ViewContent::ObsProgram || (cell.content == ViewContent::Source && controller_->canMeter(cell));
      cell.showSignal = cell.content == ViewContent::Source;
      cell.showName = cell.content != ViewContent::Clock; // The clock says what it is.
      l->cells.append(cell);
      selected_ = int(l->cells.size()) - 1;
    }
  } else {
    const int index = l->indexOf(key);
    if (index < 0)
      return;
    l->cells.removeAt(index);
    if (selected_ >= l->cells.size())
      selected_ = int(l->cells.size()) - 1;
  }
  apply();
  refreshLater(); // Called from the list's own signal: refresh() rebuilds the list.
}
void MultiviewEditor::setArea(int index, const QRect &area)
{
  auto *l = layout();
  if (!l || index < 0 || index >= l->cells.size())
    return;
  l->cells[index].area = area;
  selected_ = index;
  apply();
  // Not refresh(): this runs on every step of a drag, and the lists do not change.
  refreshSelection();
}
void MultiviewEditor::refreshLater()
{
  QMetaObject::invokeMethod(this, &MultiviewEditor::refresh, Qt::QueuedConnection);
}
void MultiviewEditor::refresh()
{
  if (!controller_)
    return;
  updating_ = true;
  presets_->clear();
  presets_->addItem(text("View.Automatic"), QString());
  for (const auto &p : working_.presets)
    presets_->addItem(p.name, p.id);
  presets_->setCurrentIndex(working_.indexOf(working_.active) + 1);
  auto *p = current();
  name_->setText(p ? p->name : text("View.Automatic"));
  name_->setEnabled(p != nullptr);
  delete_->setEnabled(p != nullptr);
  hint_->setText(p ? text("View.Hint") : text("View.Automatic.Hint"));
  // The list: what can go in a cell, ticked when it is in one.
  items_->clear();
  int group = -1;
  const QString groups[] = {text("View.Group.Matrix"), text("View.Group.Obs"), text("View.Group.Indicators"), text("Wide.Title"),
                            text("View.Group.Scenes"), text("View.Group.Sources")};
  for (const auto &item : controller_->multiviewItems()) {
    if (int(item.group) != group) {
      group = int(item.group);
      auto *heading = new QListWidgetItem(groups[group]);
      heading->setFlags(Qt::NoItemFlags);
      QFont bold = heading->font();
      bold.setBold(true);
      heading->setFont(bold);
      items_->addItem(heading);
    }
    const QString key = item.key();
    auto *entry = new QListWidgetItem(itemName(item));
    entry->setData(KeyRole, key);
    entry->setData(ContentRole, int(item.content));
    entry->setData(IdRole, item.id);
    entry->setData(NameRole, item.name);
    entry->setFlags(p ? Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable : Qt::ItemIsEnabled);
    if (p)
      entry->setCheckState(p->layout.indexOf(key) >= 0 ? Qt::Checked : Qt::Unchecked);
    items_->addItem(entry);
  }
  const QSize extent = p ? p->layout.extent() : QSize(1, 1);
  columns_->setMinimum(extent.width());
  rows_->setMinimum(extent.height());
  columns_->setValue(p ? p->layout.columns : 4);
  rows_->setValue(p ? p->layout.rows : 3);
  for (QWidget *w : std::initializer_list<QWidget *>{columns_, rows_})
    w->setEnabled(p != nullptr);
  arrange_->setEnabled(p && !p->layout.cells.isEmpty());
  clear_->setEnabled(p && !p->layout.cells.isEmpty());
  updating_ = false;
  refreshSelection();
  updatePreview();
}
void MultiviewEditor::refreshSelection()
{
  updating_ = true;
  const auto *c = selectedCell();
  for (QWidget *w : std::initializer_list<QWidget *>{x_, y_, width_, height_, showName_, showTally_, showResolution_, remove_})
    w->setEnabled(c != nullptr);
  // A meter where there is audio to measure, a signal where a source can lose it; the panels
  // have neither, nor a tally or a resolution of their own.
  const bool panel = c && (c->content == ViewContent::Stats || c->content == ViewContent::Clock);
  const bool meter = c && controller_->canMeter(*c);
  showTally_->setEnabled(c && !panel);
  showResolution_->setEnabled(c && !panel);
  showAudio_->setEnabled(meter);
  showAudio_->setToolTip(meter ? text("View.ShowAudio.Tip") : text("View.ShowAudio.None"));
  showSignal_->setEnabled(c && (c->content == ViewContent::Source || c->content == ViewContent::Output));
  if (c) {
    QString title = c->name;
    for (const auto &item : controller_->multiviewItems())
      if (item.key() == c->key())
        title = itemName(item);
    selectedTitle_->setText(text("View.Selected").arg(title));
    x_->setMaximum(layout()->columns);
    y_->setMaximum(layout()->rows);
    width_->setMaximum(layout()->columns);
    height_->setMaximum(layout()->rows);
    x_->setValue(c->area.x() + 1);
    y_->setValue(c->area.y() + 1);
    width_->setValue(c->area.width());
    height_->setValue(c->area.height());
    showName_->setChecked(c->showName);
    showTally_->setChecked(c->showTally);
    showResolution_->setChecked(c->showResolution);
    showAudio_->setChecked(c->showAudio && meter);
    showSignal_->setChecked(c->showSignal);
    // The list follows the selection.
    for (int i = 0; i < items_->count(); ++i)
      if (items_->item(i)->data(KeyRole).toString() == c->key()) {
        items_->setCurrentRow(i);
        break;
      }
  } else {
    selectedTitle_->setText(layout() ? text("View.NoSelection") : QString());
  }
  updating_ = false;
}
void MultiviewEditor::finish()
{
  if (preview_) {
    preview_->suspendDisplay(); // Stops drawing before the dialog goes.
    if (controller_)
      controller_->engine()->clearMultiview(*preview_);
  }
  if (controller_)
    controller_->setMultiviewEditing(false);
}
void MultiviewEditor::accept()
{
  if (controller_) {
    // Back to the original first: the save comes only if something did change.
    controller_->setMultiviewSettings(original_, false);
    controller_->setMultiviewSettings(working_, true);
  }
  finish();
  QDialog::accept();
}
void MultiviewEditor::reject()
{
  accept(); // Esc and the close box keep the layouts, as Close.
}
void MultiviewEditor::revert()
{
  working_ = original_;
  if (controller_)
    controller_->setMultiviewSettings(original_, false);
  refresh();
}
} // namespace matrix
