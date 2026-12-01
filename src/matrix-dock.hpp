// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#pragma once
#include "matrix-controller.hpp"
#include <QWidget>

class QButtonGroup;
class QComboBox;
class QDialog;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QTableWidget;
class QTimer;
class QToolButton;
class QVBoxLayout;

namespace matrix {
class TakeProgress;
class MatrixDock final : public QWidget {
  Q_OBJECT
public:
  explicit MatrixDock(MatrixController *controller, QWidget *parent = nullptr);
  // These ask for confirmation when something would be lost.
  void requestSavePreset(const QString &name, const PresetContent &title = {}, const PresetContent &timer = {});
  // A preset's title and timer, changed after saving: right click on it in the list.
  void showPresetMenu(const QString &name, const QPoint &globalPosition);
  void requestDeleteSelectedPreset();
  void requestRemoveOutput(const QString &displayId);
  void requestOutputSettings(const QString &displayId);
  void showCanvasEditor();
  void showWideSceneEditor();
  void showMultiviewEditor();
  // The Informazioni dialog: author, licence and the donation link. Not shown: see showAbout().
  QDialog *createAboutDialog();
protected:
  void changeEvent(QEvent *event) override;
  void showEvent(QShowEvent *event) override;
private:
  void refreshIcons();
  void rebuildMatrix();
  void rebuildOutputs();
  void updateRoutes();
  void updatePresets();
  void updatePresetMarks();
  void applyView();
  void updateOutputsVisibility();
  int shownOutputs() const; // Rows in the Outputs list: control-room screens have none.
  void updateTake();
  void refreshTransitions();
  void showMultiviewMenu();
  void showPatternMenu();
  void showOptionsMenu();
  void showAbout();
  void doTake();
  void askPresetName();
  void loadPresetInPreview();
  void activateCell(int row, int column);
  MatrixController *controller_;
  QStackedWidget *pages_;
  QToolButton *matrixView_ = nullptr;
  QToolButton *presetView_ = nullptr;
  QPushButton *listLayout_;
  QPushButton *gridLayout_;
  QButtonGroup *layouts_;
  QTableWidget *table_;
  QListWidget *presetList_;
  QLineEdit *search_;
  int typeFilter_ = 0; // 0 all inputs, 1 scenes only, 2 sources only.
  QComboBox *presets_;
  QPushButton *recall_;
  QPushButton *loadPreview_;
  QPushButton *loadPreviewFromList_;
  QPushButton *remove_;
  QPushButton *removeFromList_;
  QToolButton *takeToggle_;
  QToolButton *directToggle_;
  TakeProgress *takeProgress_;
  QTimer *takeTimer_;
  QComboBox *transitions_;
  QPushButton *take_;
  QPushButton *discard_;
  QWidget *takeBar_;
  QPushButton *multiviewButton_;
  QPushButton *patternButton_;
  QPushButton *canvasButton_;
  QPushButton *wideButton_;
  QPushButton *optionsButton_;
  QToolButton *outputsToggle_;
  QScrollArea *outputsScroll_;
  QLabel *notice_;
  QTimer *noticeTimer_;
  QVBoxLayout *outputs_;
  QVector<QString> rows_;
  QVector<QString> columns_;
  QString versionText_; // "v0.9.2 · OBS 33.0.1", in the tooltip of Uscite.
  QString runningObs_;  // The OBS in use, for Informazioni; empty outside OBS.
};
} // namespace matrix
