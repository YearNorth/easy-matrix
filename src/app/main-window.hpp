// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Giordano Fiacchini
#pragma once
// The standalone app's window: the matrix panel of the plugin in the middle, the show's inputs
// beside it, and the show file (open, save, import from an OBS scene collection).
#include "canvas-engine.hpp"
#include "matrix-controller.hpp"
#include "obs-import.hpp"
#include <QMainWindow>

class QListWidget;
class QTimer;
namespace matrix::app {
class MainWindow final : public QMainWindow {
  Q_OBJECT
public:
  MainWindow(CanvasVideoEngine *engine, MatrixController *controller, QString mappingStore);

  Show currentShow() const;
  void applyShow(const Show &show, const QString &path);
  bool openShow(const QString &path, QString *error = nullptr);
  bool saveShowAs(const QString &path, QString *error = nullptr);
  // Without a choice for Follow Program, asks for one (interactive) or uses programUuid.
  // Returns the report, or an empty string on failure (with error set).
  QString importCollection(const QString &collectionPath, bool interactive, const QString &programUuid = QString(),
                           QString *error = nullptr);
  const QString &showPath() const { return showPath_; }
  void setInputs(const QVector<InputSpec> &inputs); // Replaces the show's inputs, as an edit.

protected:
  void closeEvent(QCloseEvent *event) override;

private:
  void buildMenus();
  QWidget *buildInputsPanel();
  void refreshInputs();
  void updateStatuses();
  void showChanged();
  void updateTitle();
  bool confirmDiscard();
  void addNdi();
  void addCapture();
  void addFile();
  void addColor();
  void editSelected();
  void removeSelected();
  void askImport();
  QString selectedUuid() const;
  CanvasVideoEngine *engine_;
  MatrixController *controller_;
  QString mappingStore_;
  QString showPath_;
  QString importedName_; // Title for a show imported and not saved yet.
  QSize canvas_{1920, 1080};
  QListWidget *inputsList_ = nullptr;
  QTimer *statusTimer_ = nullptr;
  bool modified_ = false;
};
} // namespace matrix::app
