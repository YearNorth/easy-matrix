// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Giordano Fiacchini
// EasyMatrix as a standalone application: the plugin's routing model and panel on the suite's
// shared engine, without OBS. The options after the window ones exist for automated tests.
#include "canvas-engine.hpp"
#include "main-window.hpp"
#include <core/AppLog.h>
#include <core/CpuMeter.h>
#include <outputs/NdiRuntime.h>
#include <QAbstractButton>
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <QSurfaceFormat>
#include <QTimer>
#include <cstdio>
#include <memory>

extern "C" {
#include <libavutil/log.h>
}

#if defined(EASY_MATRIX_STATIC_PERMISSION_PLUGINS)
// Qt Multimedia checks the camera permission through these before it starts a QCamera; Qt ships
// them only as static plugins on macOS (the request itself goes through AVFoundation).
#include <QtPlugin>
Q_IMPORT_PLUGIN(QDarwinCameraPermissionPlugin)
Q_IMPORT_PLUGIN(QDarwinMicrophonePermissionPlugin)
#endif

using namespace matrix;

namespace {
void printJson(const QJsonObject &o)
{
  std::fprintf(stdout, "%s\n", QJsonDocument(o).toJson(QJsonDocument::Compact).constData());
  std::fflush(stdout);
}
// "1" is the first output in the panel's order; otherwise an output id ("ndi:1", "window:2").
QString outputId(const MatrixController &controller, const QString &value)
{
  if (value == QStringLiteral("screen")) // The first connected screen.
    for (const auto *o : controller.outputs())
      if (o->screen && !isAddedOutput(o->assignment.displayId))
        return o->assignment.displayId;
  bool number = false;
  const int index = value.toInt(&number);
  const auto list = controller.outputs();
  if (number && index >= 1 && index <= int(list.size()))
    return list[size_t(index - 1)]->assignment.displayId;
  return value;
}
QString inputUuid(const QVector<app::InputSpec> &inputs, const QString &value)
{
  for (const auto &i : inputs)
    if (i.uuid == value || i.name == value)
      return i.uuid;
  return {};
}
} // namespace

int main(int argc, char **argv)
{
  bool headless = false;
  for (int i = 1; i < argc; ++i)
    if (qstrcmp(argv[i], "--headless") == 0)
      headless = true;
  if (headless)
    qputenv("QT_QPA_PLATFORM", "offscreen");
#ifdef EASY_MATRIX_DEV_QT_PLUGINS
  if (qEnvironmentVariableIsEmpty("QT_PLUGIN_PATH") && QDir(QStringLiteral(EASY_MATRIX_DEV_QT_PLUGINS)).exists())
    QCoreApplication::addLibraryPath(QStringLiteral(EASY_MATRIX_DEV_QT_PLUGINS));
#endif
  // Output windows redraw at every refresh of their screen.
  QSurfaceFormat format = QSurfaceFormat::defaultFormat();
  format.setSwapInterval(1);
  QSurfaceFormat::setDefaultFormat(format);

  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("EasyMatrix"));
  QApplication::setOrganizationName(QStringLiteral("EasyMatrix"));
  QApplication::setApplicationVersion(QStringLiteral(EASY_MATRIX_VERSION));
  av_log_set_level(AV_LOG_ERROR);
  mpl::AppLog::install(headless ? QStringLiteral("easy-matrix-headless") : QStringLiteral("easy-matrix"), QStringLiteral("EasyMatrix"));

  QCommandLineParser cli;
  cli.setApplicationDescription(QStringLiteral("EasyMatrix — matrice video autonoma"));
  cli.addHelpOption();
  cli.addVersionOption();
  QCommandLineOption oShow("show", "Apre questo show.", "file");
  QCommandLineOption oImport("import", "Importa una collezione di scene di OBS (basic/scenes/<nome>.json).", "json");
  QCommandLineOption oProgram("program", "Con --import: l'ingresso (nome o UUID) per le route Follow Program; vuoto = nero.", "input");
  QCommandLineOption oSave("save", "Salva lo show in questo file.", "file");
  QCommandLineOption oMappings("mappings", "File delle mappature (di solito nella cartella dati dell'app).", "file");
  QCommandLineOption oHeadless("headless", "Senza interfaccia (solo uscite NDI).");
  QCommandLineOption oNdiOut("ndi-out", "Test: aggiunge N uscite NDI e le avvia.", "n");
  QCommandLineOption oWindowOut("window-out", "Test: aggiunge N finestre di 1920×1080 pixel e le avvia.", "n");
  QCommandLineOption oRoute("route", "Test: uscita=ingresso (uscita: numero o id; ingresso: nome o UUID). Ripetibile.", "out=in");
  QCommandLineOption oStart("start", "Test: avvia queste uscite (numeri o id, separati da virgole).", "list");
  QCommandLineOption oTake("take-mode", "Test: Preview/TAKE acceso.");
  QCommandLineOption oTakeNow("take", "Test: TAKE dopo le route (con Preview/TAKE acceso).");
  QCommandLineOption oClick("click", "Test: preme il pulsante con questo objectName (ripetibile, uno ogni 1,5 s).", "name");
  QCommandLineOption oStress("stress-windows", "Test: ridimensiona e sposta le finestre di uscita N volte, ogni 40 ms.", "n");
  QCommandLineOption oToggle("toggle-windows", "Test: ferma o riavvia le finestre di uscita, N passi alternati ogni 400 ms.", "n");
  QCommandLineOption oToggleScreens("toggle-screens", "Test: accende e spegne le uscite a schermo intero, N passi ogni 1,5 s.", "n");
  QCommandLineOption oAfter("after", "Test: esegue le azioni di test N secondi dopo l'apertura della finestra.", "s");
  QCommandLineOption oSeconds("seconds", "Test: esce dopo N secondi, con le statistiche finali.", "s");
  QCommandLineOption oStats("print-stats", "Test: statistiche JSON ogni secondo (CPU, fps, fotogrammi persi).");
  QCommandLineOption oFps("ndi-fps", "Frame rate delle uscite NDI: 25, 30, 50, 60, 29.97, 59.94.", "fps", "50");
  cli.addOptions({oShow, oImport, oProgram, oSave, oMappings, oHeadless, oNdiOut, oWindowOut, oRoute, oStart, oTake, oTakeNow, oClick, oStress, oToggle, oToggleScreens, oAfter, oSeconds, oStats, oFps});
  cli.process(app);

  const QString mappingStore = cli.isSet(oMappings) ? cli.value(oMappings)
    : QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("mappings.json"));
  auto *engine = new CanvasVideoEngine;
  const QString fps = cli.value(oFps);
  if (fps == QStringLiteral("29.97"))
    engine->setStreamRate(30000, 1001);
  else if (fps == QStringLiteral("59.94"))
    engine->setStreamRate(60000, 1001);
  else
    engine->setStreamRate(qBound(1, fps.toInt(), 240), 1);
  auto controller = std::make_unique<MatrixController>(engine); // Owns the engine.
  controller->setMappingStore(mappingStore);
  auto window = std::make_unique<app::MainWindow>(engine, controller.get(), mappingStore);
  QObject::connect(controller.get(), &MatrixController::message, [](const QString &text) {
    mpl::AppLog::info(text);
  });

  QString error;
  if (cli.isSet(oImport)) {
    const QString program = cli.value(oProgram);
    // The choice for Follow Program needs the imported inputs: a dry run finds the uuid.
    app::ObsImport preview;
    QString programUuid;
    if (!program.isEmpty() && app::importObsCollection(cli.value(oImport), preview, &error))
      programUuid = inputUuid(preview.show.inputs, program);
    const QString report = window->importCollection(cli.value(oImport), !headless && !cli.isSet(oSeconds) && !cli.isSet(oSave) && program.isEmpty(),
                                                    programUuid, &error);
    if (report.isEmpty()) {
      std::fprintf(stderr, "%s\n", qPrintable(error));
      return 2;
    }
    std::fprintf(stdout, "%s\n", qPrintable(report));
    std::fflush(stdout);
  } else if (cli.isSet(oShow)) {
    if (!window->openShow(cli.value(oShow), &error)) {
      std::fprintf(stderr, "%s\n", qPrintable(error));
      return 2;
    }
  } else if (!cli.isSet(oSeconds)) {
    const QString last = QSettings().value(QStringLiteral("lastShow")).toString();
    if (!last.isEmpty() && QFileInfo::exists(last))
      window->openShow(last);
  }
  if (cli.isSet(oSave)) {
    if (!window->saveShowAs(cli.value(oSave), &error)) {
      std::fprintf(stderr, "%s\n", qPrintable(error));
      return 2;
    }
    if (!cli.isSet(oSeconds))
      return 0;
  }

  // The test actions, at once or a moment after the window shows, as a user would click.
  const auto actions = [&] {
    if (cli.isSet(oTake))
      controller->setTakeMode(true);
    for (int i = 0; i < cli.value(oNdiOut).toInt(); ++i)
      controller->addStreamOutput();
    for (int i = 0; i < cli.value(oWindowOut).toInt(); ++i) {
      controller->addWindowOutput();
      const auto list = controller->outputs();
      OutputMapping mapping = list.back()->mapping;
      mapping.windowSize = QSize(1920, 1080);
      controller->setOutputMapping(list.back()->assignment.displayId, mapping);
    }
    for (const QString &route : cli.values(oRoute)) {
      const QString out = outputId(*controller, route.section(QLatin1Char('='), 0, 0));
      const QString uuid = inputUuid(engine->inputSpecs(), route.section(QLatin1Char('='), 1));
      controller->route(out, uuid);
    }
    if (cli.isSet(oTakeNow))
      controller->take();
    for (const QString &item : cli.value(oStart).split(QLatin1Char(','), Qt::SkipEmptyParts))
      controller->start(outputId(*controller, item.trimmed()));
    // Output windows resized and moved over and over, as when dragged with the mouse.
    const int stress = cli.value(oStress).toInt();
    if (stress > 0) {
      auto *timer = new QTimer(&app);
      auto count = std::make_shared<int>(0);
      QObject::connect(timer, &QTimer::timeout, &app, [&controller, timer, count, stress] {
        if (++*count > stress) {
          timer->stop();
          return;
        }
        for (auto *o : controller->outputs())
          if (o->projector && isWindowOutput(o->assignment.displayId)) {
            const int step = *count % 20;
            o->projector->resize(400 + step * 30, 240 + step * 17);
            o->projector->move(100 + step * 10, 100 + step * 5);
          }
      });
      timer->start(40);
    }
    // Output windows stopped and started again, as with their button or the close box.
    const int toggles = cli.value(oToggle).toInt();
    if (toggles > 0) {
      auto *timer = new QTimer(&app);
      auto count = std::make_shared<int>(0);
      QObject::connect(timer, &QTimer::timeout, &app, [&controller, timer, count, toggles] {
        if (++*count > toggles) {
          timer->stop();
          return;
        }
        for (auto *o : controller->outputs())
          if (isWindowOutput(o->assignment.displayId)) {
            if (o->projector)
              controller->stop(o->assignment.displayId);
            else
              controller->start(o->assignment.displayId);
          }
      });
      timer->start(400);
    }
    // Fullscreen outputs on the connected screens, switched on and off.
    const int screenToggles = cli.value(oToggleScreens).toInt();
    if (screenToggles > 0) {
      auto *timer = new QTimer(&app);
      auto count = std::make_shared<int>(0);
      QObject::connect(timer, &QTimer::timeout, &app, [&controller, timer, count, screenToggles] {
        if (++*count > screenToggles) {
          timer->stop();
          return;
        }
        for (auto *o : controller->outputs())
          if (o->screen && !isAddedOutput(o->assignment.displayId)) {
            if (o->projector)
              controller->stop(o->assignment.displayId);
            else
              controller->start(o->assignment.displayId);
          }
      });
      timer->start(1500);
    }
    // Buttons of the window, by object name, pressed as with the mouse; one every 1.5 s.
    int delay = 0;
    for (const QString &name : cli.values(oClick)) {
      QTimer::singleShot(delay, window.get(), [&window, name] {
        const auto buttons = window->findChildren<QAbstractButton *>(name);
        std::fprintf(stderr, "click %s: %d\n", qPrintable(name), int(buttons.size()));
        if (!buttons.isEmpty())
          buttons.last()->click();
      });
      delay += 1500;
    }
  };
  const double after = cli.value(oAfter).toDouble();
  if (after <= 0)
    actions();
  else
    QTimer::singleShot(int(after * 1000), &app, actions);

  if (!headless)
    window->show();

  mpl::CpuMeter cpu;
  const auto stats = [&](bool final) {
    QJsonObject o{{"cpuPercent", cpu.sample()}, {"cores", mpl::CpuMeter::cores()}, {"outputs", engine->outputStats()}};
    QJsonObject inputs;
    for (const auto &spec : engine->inputSpecs())
      inputs.insert(spec.name, engine->inputStatus(spec.uuid));
    o.insert("inputs", inputs);
    if (final)
      o.insert("final", true);
    printJson(o);
  };
  QTimer statsTimer;
  if (cli.isSet(oStats)) {
    QObject::connect(&statsTimer, &QTimer::timeout, [&] { stats(false); });
    statsTimer.start(1000);
  }
  if (cli.isSet(oSeconds)) {
    QTimer::singleShot(int(cli.value(oSeconds).toDouble() * 1000), &app, [&] {
      stats(true);
      QCoreApplication::exit(0); // Not quit(): no window may ask to save.
    });
  }
  const int result = app.exec();
  window.reset();
  controller.reset();
  mpl::NdiRuntime::shutdown();
  return result;
}
