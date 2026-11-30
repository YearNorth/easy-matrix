// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Giordano Fiacchini
#include "main-window.hpp"
#include "matrix-dock.hpp"
#include <inputs/Capture.h>
#include <outputs/NdiReceiver.h>
#include <QAction>
#include <QCloseEvent>
#include <QColorDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QToolButton>
#include <QUuid>
#include <QVBoxLayout>

namespace matrix::app {
namespace {
constexpr int uuidRole = Qt::UserRole + 1;
QString newUuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString showFilter() { return QStringLiteral("Show di EasyMatrix (*.%1)").arg(QLatin1String(showSuffix)); }
// "MACBOOK.LOCAL (Camera 1)" → "Camera 1": the part users recognise.
QString ndiShortName(const QString &source)
{
  const qsizetype open = source.indexOf(QLatin1Char('('));
  return open >= 0 && source.endsWith(QLatin1Char(')')) ? source.mid(open + 1).chopped(1) : source;
}
} // namespace

MainWindow::MainWindow(CanvasVideoEngine *engine, MatrixController *controller, QString mappingStore)
  : engine_(engine), controller_(controller), mappingStore_(std::move(mappingStore))
{
  setWindowTitle(QStringLiteral("EasyMatrix"));
  auto *dock = new MatrixDock(controller_);
  dock->setObjectName("matrixPanel");
  setCentralWidget(dock);
  auto *inputsDock = new QDockWidget(QStringLiteral("Ingressi"), this);
  inputsDock->setObjectName("inputsDock");
  inputsDock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
  inputsDock->setWidget(buildInputsPanel());
  addDockWidget(Qt::LeftDockWidgetArea, inputsDock);
  buildMenus();
  connect(controller_, &MatrixController::configurationChanged, this, &MainWindow::showChanged);
  statusTimer_ = new QTimer(this);
  statusTimer_->setInterval(1000);
  connect(statusTimer_, &QTimer::timeout, this, &MainWindow::updateStatuses);
  statusTimer_->start();
  resize(1100, 640);
  updateTitle();
}

QWidget *MainWindow::buildInputsPanel()
{
  auto *panel = new QWidget;
  auto *layout = new QVBoxLayout(panel);
  layout->setContentsMargins(6, 6, 6, 6);
  inputsList_ = new QListWidget;
  inputsList_->setObjectName("inputsList");
  inputsList_->setMinimumWidth(240);
  layout->addWidget(inputsList_, 1);
  auto *buttons = new QHBoxLayout;
  auto *add = new QToolButton;
  add->setText(QStringLiteral("Aggiungi"));
  add->setPopupMode(QToolButton::InstantPopup);
  auto *menu = new QMenu(add);
  menu->addAction(QStringLiteral("Sorgente NDI…"), this, &MainWindow::addNdi);
  menu->addAction(QStringLiteral("Acquisizione video…"), this, &MainWindow::addCapture);
  menu->addAction(QStringLiteral("File video o immagine…"), this, &MainWindow::addFile);
  menu->addAction(QStringLiteral("Colore…"), this, &MainWindow::addColor);
  add->setMenu(menu);
  auto *edit = new QPushButton(QStringLiteral("Modifica…"));
  auto *remove = new QPushButton(QStringLiteral("Rimuovi"));
  connect(edit, &QPushButton::clicked, this, &MainWindow::editSelected);
  connect(remove, &QPushButton::clicked, this, &MainWindow::removeSelected);
  connect(inputsList_, &QListWidget::itemDoubleClicked, this, &MainWindow::editSelected);
  buttons->addWidget(add);
  buttons->addWidget(edit);
  buttons->addWidget(remove);
  layout->addLayout(buttons);
  return panel;
}

void MainWindow::buildMenus()
{
  auto *file = menuBar()->addMenu(QStringLiteral("File"));
  file->addAction(QStringLiteral("Nuovo show"), QKeySequence::New, this, [this] {
    if (confirmDiscard())
      applyShow(Show(), QString());
  });
  file->addAction(QStringLiteral("Apri…"), QKeySequence::Open, this, [this] {
    if (!confirmDiscard())
      return;
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Apri show"), QFileInfo(showPath_).path(), showFilter());
    QString error;
    if (!path.isEmpty() && !openShow(path, &error))
      QMessageBox::warning(this, QStringLiteral("Apri show"), error);
  });
  file->addAction(QStringLiteral("Salva"), QKeySequence::Save, this, [this] {
    QString path = showPath_;
    if (path.isEmpty())
      path = QFileDialog::getSaveFileName(this, QStringLiteral("Salva show"), QDir::home().filePath(importedName_.isEmpty()
        ? QStringLiteral("Show.%1").arg(QLatin1String(showSuffix)) : QStringLiteral("%1.%2").arg(importedName_, QLatin1String(showSuffix))), showFilter());
    QString error;
    if (!path.isEmpty() && !saveShowAs(path, &error))
      QMessageBox::warning(this, QStringLiteral("Salva show"), error);
  });
  file->addAction(QStringLiteral("Salva con nome…"), QKeySequence::SaveAs, this, [this] {
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Salva show"), showPath_, showFilter());
    QString error;
    if (!path.isEmpty() && !saveShowAs(path, &error))
      QMessageBox::warning(this, QStringLiteral("Salva show"), error);
  });
  file->addSeparator();
  file->addAction(QStringLiteral("Importa da OBS…"), this, &MainWindow::askImport);
  auto *outputs = menuBar()->addMenu(QStringLiteral("Uscite"));
  outputs->addAction(QStringLiteral("Aggiungi uscita NDI"), controller_, &MatrixController::addStreamOutput);
  outputs->addAction(QStringLiteral("Aggiungi finestra"), controller_, &MatrixController::addWindowOutput);
  outputs->addSeparator();
  outputs->addAction(QStringLiteral("Avvia gli schermi esterni"), controller_, &MatrixController::startExternal);
  outputs->addAction(QStringLiteral("Ferma tutte le uscite"), controller_, &MatrixController::stopAll);
}

Show MainWindow::currentShow() const
{
  Show show;
  show.inputs = engine_->inputSpecs();
  show.matrix = controller_->configuration();
  show.canvas = canvas_;
  return show;
}

void MainWindow::applyShow(const Show &show, const QString &path)
{
  canvas_ = show.canvas;
  engine_->setCanvas(show.canvas);
  engine_->setInputs(show.inputs);
  controller_->load(show.matrix);
  showPath_ = path;
  modified_ = false;
  refreshInputs();
  updateTitle();
  if (!path.isEmpty())
    QSettings().setValue(QStringLiteral("lastShow"), path);
}

bool MainWindow::openShow(const QString &path, QString *error)
{
  Show show;
  if (!loadShow(path, show, error))
    return false;
  importedName_.clear();
  applyShow(show, path);
  return true;
}

bool MainWindow::saveShowAs(const QString &path, QString *error)
{
  QString target = path;
  if (QFileInfo(target).suffix().isEmpty())
    target += QStringLiteral(".%1").arg(QLatin1String(showSuffix));
  if (!saveShow(target, currentShow(), error))
    return false;
  showPath_ = target;
  importedName_.clear();
  modified_ = false;
  QSettings().setValue(QStringLiteral("lastShow"), target);
  updateTitle();
  return true;
}

void MainWindow::showChanged()
{
  // Like the plugin, which saves the collection: every change is kept at once.
  if (!showPath_.isEmpty()) {
    QString error;
    if (saveShow(showPath_, currentShow(), &error))
      return;
    qWarning().noquote() << "[EasyMatrix] Could not save the show:" << error;
  }
  modified_ = true;
  updateTitle();
}

void MainWindow::updateTitle()
{
  const QString name = !showPath_.isEmpty() ? QFileInfo(showPath_).completeBaseName()
    : !importedName_.isEmpty() ? QStringLiteral("%1 (importato)").arg(importedName_) : QStringLiteral("Senza titolo");
  setWindowTitle(QStringLiteral("%1[*] — EasyMatrix").arg(name));
  setWindowModified(modified_);
}

bool MainWindow::confirmDiscard()
{
  if (!modified_)
    return true;
  const auto answer = QMessageBox::question(this, QStringLiteral("EasyMatrix"),
    QStringLiteral("Lo show non è salvato. Vuoi salvarlo prima?"),
    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
  if (answer == QMessageBox::Cancel)
    return false;
  if (answer == QMessageBox::Discard)
    return true;
  const QString path = showPath_.isEmpty()
    ? QFileDialog::getSaveFileName(this, QStringLiteral("Salva show"), QDir::homePath(), showFilter()) : showPath_;
  QString error;
  if (path.isEmpty())
    return false;
  if (!saveShowAs(path, &error)) {
    QMessageBox::warning(this, QStringLiteral("Salva show"), error);
    return false;
  }
  return true;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
  if (!confirmDiscard()) {
    event->ignore();
    return;
  }
  event->accept();
}

void MainWindow::setInputs(const QVector<InputSpec> &inputs)
{
  engine_->setInputs(inputs);
  refreshInputs();
  showChanged();
}

void MainWindow::refreshInputs()
{
  const QString keep = selectedUuid();
  inputsList_->clear();
  for (const auto &spec : engine_->inputSpecs()) {
    auto *item = new QListWidgetItem;
    item->setData(uuidRole, spec.uuid);
    inputsList_->addItem(item);
    if (spec.uuid == keep)
      inputsList_->setCurrentItem(item);
  }
  updateStatuses();
}

void MainWindow::updateStatuses()
{
  const auto specs = engine_->inputSpecs();
  for (int i = 0; i < inputsList_->count() && i < specs.size(); ++i) {
    auto *item = inputsList_->item(i);
    const auto &spec = specs[i];
    const QString status = engine_->inputStatus(spec.uuid);
    item->setText(QStringLiteral("%1 · %2\n%3").arg(kindTitle(spec.kind), spec.name, status));
    QString tip = spec.kind == InputKind::Color ? QStringLiteral("#%1").arg(spec.color & 0xFFFFFF, 6, 16, QLatin1Char('0')) : spec.source;
    item->setToolTip(QStringLiteral("%1\nUUID %2").arg(tip, spec.uuid));
  }
}

QString MainWindow::selectedUuid() const
{
  const auto *item = inputsList_ ? inputsList_->currentItem() : nullptr;
  return item ? item->data(uuidRole).toString() : QString();
}

void MainWindow::addNdi()
{
  // The finder starts with the first request: give it a moment to see the network.
  mpl::NdiFinder::instance().sources();
  QStringList sources = mpl::NdiFinder::instance().sources();
  bool ok = false;
  const QString source = QInputDialog::getItem(this, QStringLiteral("Sorgente NDI"),
    sources.isEmpty() ? QStringLiteral("Nessuna sorgente ancora vista in rete: scrivi il nome completo, es. «PC (Camera 1)».")
                      : QStringLiteral("Sorgente NDI:"), sources, 0, true, &ok);
  if (!ok || source.trimmed().isEmpty())
    return;
  auto inputs = engine_->inputSpecs();
  InputSpec spec;
  spec.uuid = newUuid();
  spec.kind = InputKind::Ndi;
  spec.source = source.trimmed();
  spec.name = ndiShortName(spec.source);
  inputs.append(spec);
  setInputs(inputs);
}

void MainWindow::addCapture()
{
  const auto devices = mpl::CaptureDevice::videoInputs();
  QStringList names;
  for (const auto &d : devices)
    names.append(d.name);
  if (names.isEmpty()) {
    QMessageBox::information(this, QStringLiteral("Acquisizione video"), QStringLiteral("Nessun dispositivo di acquisizione trovato."));
    return;
  }
  bool ok = false;
  const QString name = QInputDialog::getItem(this, QStringLiteral("Acquisizione video"), QStringLiteral("Dispositivo:"), names, 0, false, &ok);
  if (!ok)
    return;
  auto inputs = engine_->inputSpecs();
  InputSpec spec;
  spec.uuid = newUuid();
  spec.kind = InputKind::Capture;
  spec.source = name;
  spec.device = QString::fromUtf8(devices.at(names.indexOf(name)).id);
  spec.name = name;
  inputs.append(spec);
  setInputs(inputs);
}

void MainWindow::addFile()
{
  const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("File video o immagine"), QDir::homePath(),
    QStringLiteral("Video e immagini (*.mp4 *.mov *.m4v *.mkv *.avi *.mxf *.webm *.png *.jpg *.jpeg *.bmp *.gif *.tif *.tiff);;Tutti i file (*)"));
  if (path.isEmpty())
    return;
  auto inputs = engine_->inputSpecs();
  InputSpec spec;
  spec.uuid = newUuid();
  spec.kind = InputKind::File;
  spec.source = path;
  spec.name = QFileInfo(path).completeBaseName();
  spec.loop = true;
  inputs.append(spec);
  setInputs(inputs);
}

void MainWindow::addColor()
{
  const QColor color = QColorDialog::getColor(Qt::black, this, QStringLiteral("Colore"));
  if (!color.isValid())
    return;
  auto inputs = engine_->inputSpecs();
  InputSpec spec;
  spec.uuid = newUuid();
  spec.kind = InputKind::Color;
  spec.color = color.rgba();
  spec.name = QStringLiteral("Colore %1").arg(color.name().toUpper());
  inputs.append(spec);
  setInputs(inputs);
}

void MainWindow::editSelected()
{
  const QString uuid = selectedUuid();
  auto inputs = engine_->inputSpecs();
  auto it = std::find_if(inputs.begin(), inputs.end(), [&](const InputSpec &s) { return s.uuid == uuid; });
  if (it == inputs.end())
    return;
  bool ok = false;
  const QString name = QInputDialog::getText(this, QStringLiteral("Modifica ingresso"), QStringLiteral("Nome:"), QLineEdit::Normal, it->name, &ok).simplified();
  if (!ok || name.isEmpty())
    return;
  it->name = name;
  if (it->kind == InputKind::Ndi) {
    QStringList sources = mpl::NdiFinder::instance().sources();
    if (!sources.contains(it->source))
      sources.prepend(it->source);
    const QString source = QInputDialog::getItem(this, QStringLiteral("Modifica ingresso"), QStringLiteral("Sorgente NDI:"), sources,
                                                 int(sources.indexOf(it->source)), true, &ok);
    if (ok && !source.trimmed().isEmpty())
      it->source = source.trimmed();
  } else if (it->kind == InputKind::Capture) {
    const auto devices = mpl::CaptureDevice::videoInputs();
    QStringList names;
    for (const auto &d : devices)
      names.append(d.name);
    if (!names.isEmpty()) {
      const QString device = QInputDialog::getItem(this, QStringLiteral("Modifica ingresso"), QStringLiteral("Dispositivo:"), names,
                                                   qMax(0, int(names.indexOf(it->source))), false, &ok);
      if (ok) {
        it->source = device;
        it->device = QString::fromUtf8(devices.at(names.indexOf(device)).id);
      }
    }
  } else if (it->kind == InputKind::File) {
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("File video o immagine"), it->source);
    if (!path.isEmpty())
      it->source = path;
  } else if (it->kind == InputKind::Color) {
    const QColor color = QColorDialog::getColor(QColor::fromRgba(it->color), this, QStringLiteral("Colore"));
    if (color.isValid())
      it->color = color.rgba();
  }
  setInputs(inputs);
}

void MainWindow::removeSelected()
{
  const QString uuid = selectedUuid();
  auto inputs = engine_->inputSpecs();
  const auto it = std::find_if(inputs.begin(), inputs.end(), [&](const InputSpec &s) { return s.uuid == uuid; });
  if (it == inputs.end())
    return;
  const auto config = controller_->configuration();
  int uses = 0;
  for (const auto &r : config.routes)
    uses += r.sourceUuid == uuid ? 1 : 0;
  for (const auto &p : config.presets)
    for (const auto &r : p.routes)
      uses += r.sourceUuid == uuid ? 1 : 0;
  if (uses > 0 && QMessageBox::question(this, QStringLiteral("Rimuovi ingresso"),
        QStringLiteral("«%1» è usato da %2 route o preset, che mostreranno nero. Vuoi rimuoverlo?").arg(it->name).arg(uses))
        != QMessageBox::Yes)
    return;
  inputs.erase(it);
  setInputs(inputs);
}

QString MainWindow::importCollection(const QString &collectionPath, bool interactive, const QString &programUuid, QString *error)
{
  ObsImport import;
  if (!importObsCollection(collectionPath, import, error))
    return {};
  QString chosen = programUuid;
  if (!import.programUses.isEmpty() && interactive) {
    QStringList names{QStringLiteral("Nero")};
    for (const auto &i : import.show.inputs)
      names.append(i.name);
    bool ok = false;
    const QString name = QInputDialog::getItem(this, QStringLiteral("Follow Program"),
      QStringLiteral("In OBS %1 route su %2 seguivano il Program, che qui non c'è.\nQuale ingresso devono mostrare?")
        .arg(import.programUses.size()).arg(import.routeCount), names, 0, false, &ok);
    chosen.clear();
    if (ok)
      for (const auto &i : import.show.inputs)
        if (i.name == name)
          chosen = i.uuid;
  }
  resolveProgram(import, chosen);
  // The plugin's mappings describe this installation: they replace the app's, kept as a backup.
  if (!import.mappings.isEmpty() && !mappingStore_.isEmpty()) {
    QDir().mkpath(QFileInfo(mappingStore_).path());
    if (QFileInfo::exists(mappingStore_)) {
      const QString backup = mappingStore_ + QStringLiteral(".bak");
      QFile::remove(backup);
      QFile::copy(mappingStore_, backup);
    }
    QSaveFile file(mappingStore_);
    if (file.open(QIODevice::WriteOnly) && file.write(import.mappings) == import.mappings.size() && file.commit())
      controller_->setMappingStore(mappingStore_);
    else
      import.skipped.append(QStringLiteral("Mappature non copiate in %1: %2.").arg(mappingStore_, file.errorString()));
  }
  applyShow(import.show, QString());
  importedName_ = import.collectionName;
  modified_ = true;
  updateTitle();
  const QString report = importReport(import);
  if (interactive) {
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Importazione da OBS"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *text = new QPlainTextEdit(report);
    text->setReadOnly(true);
    text->setMinimumSize(640, 360);
    layout->addWidget(text);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    layout->addWidget(buttons);
    dialog.exec();
  }
  return report;
}

void MainWindow::askImport()
{
  if (!confirmDiscard())
    return;
#if defined(_WIN32)
  const QString config = qEnvironmentVariable("APPDATA"); // %APPDATA%\obs-studio
#else
  const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation); // ~/Library/Application Support
#endif
  const QString scenes = QDir(config).filePath(QStringLiteral("obs-studio/basic/scenes"));
  const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Collezione di scene di OBS"), scenes,
                                                    QStringLiteral("Collezioni di OBS (*.json)"));
  if (path.isEmpty())
    return;
  QString error;
  if (importCollection(path, true, QString(), &error).isEmpty())
    QMessageBox::warning(this, QStringLiteral("Importazione da OBS"), error);
}
} // namespace matrix::app
