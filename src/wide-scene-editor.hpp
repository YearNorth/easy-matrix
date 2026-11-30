// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#pragma once
// The wide scene editor: layers of OBS scenes and sources placed on a canvas, with the canvas's
// outputs as guides. Every change goes on air at once, as in the canvas editor; Cancel puts the
// wide scenes back.
#include "matrix-controller.hpp"
#include <QDialog>
#include <QWidget>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
namespace matrix {
// The scene drawn small: outputs as dashed guides, layers as rectangles to move and resize.
// A layer's rectangle keeps its source's proportions unless told otherwise, and shows where the
// picture really lands inside it. Edges and centres snap to the canvas, the outputs and the other
// layers; Alt (Option) leaves them free.
class LayerView final : public QWidget {
  Q_OBJECT
public:
  struct Guide {
    QRect rect;
    QString label;
  };
  struct Item {
    QRect rect;
    QString label;
    bool missing = false; // Its source is gone from OBS.
    QSize source;         // The source's own size, empty when unknown.
    QMargins crop;        // In source pixels.
    QString fit = QStringLiteral("fit");
    QSize content() const; // The source less its crop: what is fitted in the rectangle.
  };
  // Snapping on one axis: the shift within reach that brings one of the moving points onto one
  // of the lines, and the line it lands on. No line within reach: 0, and no line.
  static int snapShift(const QVector<int> &points, const QVector<int> &lines, int reach, int *line = nullptr);
  // Where a picture of this size lands in the rectangle, with this fit.
  static QRectF placed(const QRect &rect, const QSize &content, const QString &fit);
  // The rectangle with this width or height, the other following the proportions of content.
  static QSize withAspect(const QSize &content, int width, int height, bool byWidth);
  explicit LayerView(QWidget *parent = nullptr);
  void setScene(const QSize &canvas, const QVector<Guide> &guides, const QVector<Item> &items, int selected);
  void setKeepAspect(bool keep) { keepAspect_ = keep; }
  int selected() const { return selected_; }
  QSize sizeHint() const override { return {440, 220}; }
  // The same as a drag with the mouse, in canvas pixels: for the tests and for the keys.
  enum class Handle { None, Move, Corner, Left, Top, Right, Bottom };
  void dragBy(Handle handle, const QPoint &delta, Qt::KeyboardModifiers modifiers = {});
Q_SIGNALS:
  void selectedChanged(int index);
  void changed(int index, const QRect &rect, const QMargins &crop); // While dragging.
  void dropped();
protected:
  void paintEvent(QPaintEvent *) override;
  void mousePressEvent(QMouseEvent *) override;
  void mouseMoveEvent(QMouseEvent *) override;
  void mouseReleaseEvent(QMouseEvent *) override;
  void keyPressEvent(QKeyEvent *) override;
private:
  struct Frame {
    double scale = 1;
    QPointF origin;
  };
  Frame frame() const;
  QRectF toWidget(const Frame &f, const QRect &r) const;
  QRectF toWidget(const Frame &f, const QRectF &r) const;
  Handle handleAt(const Frame &f, const QPointF &at) const; // On the selected layer.
  QVector<QRect> others() const; // What a moving layer snaps to.
  void dragTo(const QPoint &delta, int reach, bool snap, bool keepAspect, bool crop);
  QSize canvas_;
  QVector<Guide> guides_;
  QVector<Item> items_;
  int selected_ = -1;
  bool keepAspect_ = true;
  Handle drag_ = Handle::None;
  bool cropping_ = false;
  Frame dragFrame_;
  QPointF dragStart_;
  QRect rectStart_;
  QMargins cropStart_;
  QVector<int> linesX_, linesY_; // Where the drag snapped: drawn while dragging.
};
class WideSceneEditor final : public QDialog {
  Q_OBJECT
public:
  WideSceneEditor(MatrixController *controller, QWidget *parent = nullptr);
  LayerView *view() const { return view_; }
  // The suite's editor: every change is on air at once. Close (and Esc, and the window's close
  // box) keeps it; revert() puts back what there was when the editor opened, and stays open.
  void revert();
  void accept() override;
  void reject() override;
private:
  WideScene *current();
  const Canvas *canvasOf(const WideScene &scene) const;
  QSize sizeOf(const WideScene &scene) const;
  void apply();
  void refresh();
  void refreshSelection();
  void newScene(bool copy);
  void deleteScene();
  void addLayer(const Input &input);
  void moveLayer(int step); // +1: up, towards the front.
  void setLayerRect(const QRect &rect);
  void setLayerCrop(const QMargins &crop);
  QSize contentOf(const WideLayer &layer) const; // Source less crop; empty when unknown.
  void align(const QRect &target, int how);       // Edges and centres: see the menu.
  void showAlignMenu();
  MatrixController *controller_;
  QVector<WideScene> original_;
  QVector<WideScene> working_;
  int index_ = -1;
  int layer_ = -1; // Selected layer, bottom first as stored.
  bool updating_ = false;
  QComboBox *list_;
  QLineEdit *name_;
  QComboBox *canvas_;
  QPushButton *copy_;
  QPushButton *delete_;
  QListWidget *layers_;
  QPushButton *add_;
  QPushButton *remove_;
  QPushButton *up_;
  QPushButton *down_;
  LayerView *view_;
  QSpinBox *x_, *y_, *width_, *height_;
  QComboBox *fit_;
  QComboBox *occupy_;
  QPushButton *keepAspect_;
  QSpinBox *cropLeft_, *cropTop_, *cropRight_, *cropBottom_;
  QPushButton *nativeSize_;
  QPushButton *fitSource_;
  QPushButton *align_;
  QLabel *scale_;
  QLabel *size_;
  QLabel *onAir_;
};
} // namespace matrix
