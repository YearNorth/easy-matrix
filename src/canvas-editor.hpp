// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#pragma once
// The canvas editor: where the screens are. Which outputs make a canvas, where each sits in it
// and which part of each output's pixels shows it (its active area); an output on its own is
// arranged here too, as a canvas of one. What goes on the screens, cropped and layered, is a
// custom scene. Every change goes on air at once, to line the screens up by eye; Cancel puts
// everything back.
#include "matrix-controller.hpp"
#include <QDialog>
#include <QHash>
#include <QWidget>
#include <optional>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QDoubleSpinBox;
namespace matrix {
// The canvas drawn small: members as coloured rectangles, moved with the mouse or the arrows.
class CanvasView final : public QWidget {
  Q_OBJECT
public:
  explicit CanvasView(QWidget *parent = nullptr);
  // titles and numbers by display id: numbers give the same colours as the identification.
  // sizes: each output's pixels, to draw its active area. locked: an output on its own, not moved.
  void setCanvas(const Canvas *canvas, const QHash<QString, QString> &titles, const QHash<QString, int> &numbers,
                 const QString &selected, const QHash<QString, QSize> &sizes = {}, bool locked = false);
  QString selected() const { return selected_; }
  QSize sizeHint() const override { return {420, 220}; }
  // Where the snapping puts a rectangle moved to wanted, among the others. Canvas pixels.
  static QPoint snapped(const QRect &moving, const QPoint &wanted, const QVector<QRect> &others, int reach);
Q_SIGNALS:
  void selectedChanged(const QString &displayId);
  void moved(const QString &displayId, const QPoint &position); // While dragging.
  void areaChanged(const QString &displayId, const QRect &area); // Active area, while dragging.
  void dropped();                                               // Drag or keys finished.
protected:
  void paintEvent(QPaintEvent *) override;
  void mousePressEvent(QMouseEvent *) override;
  void mouseMoveEvent(QMouseEvent *) override;
  void mouseReleaseEvent(QMouseEvent *) override;
  void keyPressEvent(QKeyEvent *) override;
private:
  struct Frame {
    double scale = 1;
    QPointF origin; // Canvas point drawn at the widget's top left.
  };
  Frame frame() const;
  QRect memberRect(const QString &id) const;
  Canvas canvas_;
  QHash<QString, QSize> sizes_;
  bool locked_ = false;
  QHash<QString, QString> titles_;
  QHash<QString, int> numbers_;
  QString selected_;
  bool dragging_ = false;
  // The active area, in the output's pixels: drawn anew, moved, or resized from its corner.
  enum class AreaDrag { None, New, Move, Resize } areaDrag_ = AreaDrag::None;
  QPoint areaStart_; // Output pixels where the drag began.
  QRect areaAtStart_;
  QRectF memberBox(const Frame &f, const QString &id) const;
  QPoint outputPixel(const Frame &f, const QString &id, const QPointF &at) const;
  Frame dragFrame_; // Frozen while dragging: the canvas grows under the mouse otherwise.
  QPointF dragStart_;
  QPoint rectStart_;
};
class CanvasEditor final : public QDialog {
  Q_OBJECT
public:
  // focus: an output to show first, in its canvas or on its own.
  CanvasEditor(MatrixController *controller, QWidget *parent = nullptr, const QString &focus = QString());
  ~CanvasEditor() override;
  CanvasView *view() const { return view_; }
  // The suite's editor: every change is on air at once. Close (and Esc, and the window's close
  // box) keeps it; revert() puts back what there was when the editor opened, and stays open.
  void revert();
  void accept() override;
  void reject() override;
private:
  Canvas *current();          // Null for an output on its own.
  QString single() const;     // The output shown on its own, if that is what is chosen.
  QRect selectedArea() const; // The active area of what is selected; empty: the whole output.
  void setSelectedArea(const QRect &area);
  void setSingleMapping(const OutputMapping &mapping);
  void apply();          // The working canvases on air.
  void refresh();        // Every control from the working canvases.
  void refreshSelection();
  void newCanvas();
  void deleteCanvas();
  void toggleMember(const QString &displayId, bool member);
  void arrange(int columns); // 0: one row; -1: one column; otherwise a grid.
  void identify();           // Identification on the current canvas's outputs, if asked.
  void restorePatterns();
  QSize outputSize(const QString &displayId) const;
  MatrixController *controller_;
  QVector<Canvas> original_;
  QVector<Canvas> working_;
  QHash<QString, OutputMapping> mappingsBefore_; // For Cancel: outputs on their own change their own mapping.
  QStringList singles_;                          // Outputs in no canvas, after the canvases in the list.
  std::optional<QRect> draggedArea_;             // While the active area is being dragged.
  int index_ = -1;
  QString selected_;
  QHash<QString, TestPattern> patternsBefore_;
  bool updating_ = false;
  QComboBox *list_;
  QLineEdit *name_;
  QPushButton *delete_;
  QListWidget *outputs_;
  CanvasView *view_;
  QComboBox *fit_;
  QLabel *selectedLabel_;
  QSpinBox *x_, *y_, *width_, *height_;
  QPushButton *realSize_;
  QCheckBox *areaOn_;
  QSpinBox *areaX_, *areaY_, *areaWidth_, *areaHeight_;
  QVector<QPushButton *> arrangeButtons_;
  QSpinBox *overlap_;          // How far each output overlaps the previous one when arranged.
  QCheckBox *blend_;
  QDoubleSpinBox *blendGamma_;
  QLabel *size_;
  QCheckBox *identify_;
};
} // namespace matrix
