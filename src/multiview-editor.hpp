// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Giordano Fiacchini
#pragma once
// The multiview editor, from the MultiMonitor plugin: layouts to choose, create, rename and
// delete; the chosen one in a live preview drawn as the multiviewer draws it, at its aspect,
// where cells are moved and resized with the mouse or the arrows; exact values beside it. The
// automatic layout is always there, first. Every change is on the multiviewer at once; Cancel
// puts the previous layouts back.
#include "matrix-controller.hpp"
#include <QDialog>
#include <QPointer>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QSpinBox;
namespace matrix {
class MultiviewPreview;
class MultiviewEditor final : public QDialog {
  Q_OBJECT
public:
  MultiviewEditor(MatrixController *controller, QWidget *parent = nullptr);
  ~MultiviewEditor() override;
  MultiviewPreview *preview() const { return preview_; }
  void accept() override;
  void reject() override;
private:
  ViewPreset *current(); // Null: the automatic layout.
  ViewLayout *layout();
  ViewCell *selectedCell();
  void apply();        // The working layouts on the multiviewer, not saved yet.
  void refresh();      // Every control from the working layouts.
  void refreshLater(); // After the signal being handled: refresh() rebuilds the lists.
  void refreshSelection();
  void updatePreview();
  void choose(int index);
  void newPreset(bool fromAutomatic, bool duplicate);
  void deletePreset();
  void toggle(QListWidgetItem *item);
  void setArea(int index, const QRect &area);
  void finish();
  QPointer<MatrixController> controller_;
  MultiviewSettings original_;
  MultiviewSettings working_;
  int selected_ = -1;
  bool updating_ = false;
  QComboBox *presets_;
  QLineEdit *name_;
  QPushButton *new_;
  QPushButton *delete_;
  QLabel *hint_;
  QListWidget *items_;
  MultiviewPreview *preview_ = nullptr;
  QLabel *selectedTitle_;
  QSpinBox *x_, *y_, *width_, *height_;
  QCheckBox *showName_, *showTally_, *showResolution_, *showAudio_, *showSignal_;
  QPushButton *remove_;
  QSpinBox *columns_, *rows_;
  QPushButton *arrange_, *clear_;
};
} // namespace matrix
