// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Giordano Fiacchini
// The standalone app's engine (CanvasVideoEngine) with the shared panel controller, without
// windows: what outputs draw, mappings, inputs that run only while shown, Preview/TAKE as a
// cut, and NDI out and back in when the NDI runtime is installed.
#include "canvas-engine.hpp"
#include "matrix-controller.hpp"
#include <outputs/NdiReceiver.h>
#include <outputs/NdiRuntime.h>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHostInfo>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>
#include <QTimer>
#include <functional>
#include <iostream>
#include <stdexcept>

static int checks = 0;
static void require(bool condition, const char *message)
{
  ++checks;
  if (!condition)
    throw std::runtime_error(message);
}
namespace {
using namespace matrix;
using namespace matrix::app;
void wait(int ms)
{
  QEventLoop loop;
  QTimer::singleShot(ms, &loop, &QEventLoop::quit);
  loop.exec();
}
bool waitFor(const std::function<bool()> &condition, int ms)
{
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < ms) {
    if (condition())
      return true;
    wait(50);
  }
  return condition();
}
bool near(QRgb a, QRgb b)
{
  return std::abs(qRed(a) - qRed(b)) < 12 && std::abs(qGreen(a) - qGreen(b)) < 12 && std::abs(qBlue(a) - qBlue(b)) < 12;
}
InputSpec color(const QString &uuid, const QString &name, quint32 argb, const QSize &size = QSize(640, 360))
{
  InputSpec s;
  s.uuid = uuid;
  s.name = name;
  s.kind = InputKind::Color;
  s.color = argb;
  s.size = size;
  return s;
}
Assignment to(const QString &uuid)
{
  Assignment a;
  a.displayId = QStringLiteral("test");
  a.sourceUuid = uuid;
  return a;
}
} // namespace

int main(int argc, char **argv)
{
  qputenv("QT_QPA_PLATFORM", "offscreen");
#ifdef EASY_MATRIX_DEV_QT_PLUGINS
  if (qEnvironmentVariableIsEmpty("QT_PLUGIN_PATH"))
    QCoreApplication::addLibraryPath(QStringLiteral(EASY_MATRIX_DEV_QT_PLUGINS));
#endif
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("EasyMatrix Test"));
  try {
    const QRgb red = qRgb(255, 0, 0), blue = qRgb(0, 0, 255), green = qRgb(0, 255, 0), black = qRgb(0, 0, 0);
    auto *engine = new CanvasVideoEngine;
    QTemporaryDir dir;
    // A picture with a green left half and a blue right half, for crops.
    QImage halves(400, 200, QImage::Format_RGB32);
    {
      QPainter p(&halves);
      p.fillRect(0, 0, 200, 200, Qt::green);
      p.fillRect(200, 0, 200, 200, Qt::blue);
    }
    const QString picture = dir.filePath(QStringLiteral("halves.png"));
    require(halves.save(picture), "Test picture written");
    InputSpec file;
    file.uuid = QStringLiteral("file");
    file.name = QStringLiteral("Metà");
    file.kind = InputKind::File;
    file.source = picture;
    engine->setInputs({color("red", "Rosso", 0xFFFF0000), color("blue", "Blu", 0xFF0000FF), file});
    require(engine->listInputs().size() == 3 && engine->listInputs().first().name == QStringLiteral("Blu"),
            "Inputs are listed by name");

    // Drawing and mappings.
    auto channel = engine->createChannel();
    const QSize hd(1920, 1080);
    engine->show(*channel, to("red"), false, OutputMapping(), false);
    require(engine->snapshot(*channel, hd).pixel(960, 540) == black && !engine->inputRunning("red"),
            "Not live: nothing drawn, input not started");
    engine->show(*channel, to("red"), true, OutputMapping(), false);
    QImage shot = engine->snapshot(*channel, hd);
    require(near(shot.pixel(10, 10), red) && near(shot.pixel(1910, 1070), red) && engine->inputRunning("red"),
            "Live: the input fills a same-aspect output, and runs");
    OutputMapping left;
    left.area = QRect(0, 0, 960, 1080);
    left.fit = QStringLiteral("stretch");
    engine->show(*channel, to("red"), true, left, false);
    shot = engine->snapshot(*channel, hd);
    require(near(shot.pixel(100, 540), red) && shot.pixel(1500, 540) == black, "The active area limits the picture");
    Assignment dark = to("red");
    dark.black = true;
    engine->show(*channel, dark, true, OutputMapping(), false);
    require(engine->snapshot(*channel, hd).pixel(960, 540) == black, "Black draws nothing");

    engine->show(*channel, to("file"), true, OutputMapping(), false);
    require(waitFor([&] { return near(engine->snapshot(*channel, QSize(400, 200)).pixel(50, 100), green); }, 3000),
            "A picture file is drawn");
    shot = engine->snapshot(*channel, QSize(400, 200));
    require(near(shot.pixel(350, 100), blue), "At its own size, both halves");
    OutputMapping crop;
    crop.crop = QRect(0, 0, 200, 200);
    crop.fit = QStringLiteral("stretch");
    engine->show(*channel, to("file"), true, crop, false);
    shot = engine->snapshot(*channel, QSize(400, 200));
    require(near(shot.pixel(50, 100), green) && near(shot.pixel(350, 100), green), "A crop shows only that part of the source");

    // Inputs stop a moment after the last output lets them go.
    engine->clear(*channel);
    require(waitFor([&] { return !engine->inputRunning("file") && !engine->inputRunning("red"); }, 4000),
            "Inputs stop once nothing shows them");
    channel.reset();

    // The shared controller on this engine: network outputs and Preview/TAKE as a cut.
    MatrixController controller(engine); // Owns the engine from here.
    // Network names of their own, so that a running copy of the app cannot clash with the test.
    const QString tag = QStringLiteral("EM test %1").arg(QCoreApplication::applicationPid());
    const QString store = dir.filePath(QStringLiteral("mappings.json"));
    {
      OutputMapping first, second;
      first.displayId = QStringLiteral("ndi:1");
      first.label = tag + QStringLiteral(" A");
      second.displayId = QStringLiteral("ndi:2");
      second.label = tag + QStringLiteral(" B");
      QFile file(store);
      require(file.open(QIODevice::WriteOnly) &&
                file.write(QJsonDocument(QJsonObject{{"version", 1}, {"mappings", mappingsToJson({first, second})}}).toJson()) > 0,
              "Test mappings written");
    }
    // A mappings file that cannot be read is kept as it is, beside the one the app writes.
    {
      const QString broken = dir.filePath(QStringLiteral("broken.json"));
      const QByteArray damaged = "{\"version\":1,\"mappings\":[{\"displayId\":";
      QFile file(broken);
      require(file.open(QIODevice::WriteOnly) && file.write(damaged) == damaged.size(), "Damaged mappings written");
      file.close();
      controller.setMappingStore(broken);
      QFile kept(broken + QStringLiteral(".non-letto"));
      require(kept.open(QIODevice::ReadOnly) && kept.readAll() == damaged, "Unreadable mappings are copied aside");
      kept.close();
      controller.saveMappings();
      require(kept.open(QIODevice::ReadOnly) && kept.readAll() == damaged, "The copy survives the next save");
      const QString newer = dir.filePath(QStringLiteral("newer.json"));
      QFile future(newer);
      require(future.open(QIODevice::WriteOnly) && future.write("{\"version\":2,\"mappings\":[]}") > 0, "Newer mappings written");
      future.close();
      controller.setMappingStore(newer);
      require(QFile::exists(newer + QStringLiteral(".non-letto")), "Mappings from a newer version are copied aside too");
    }
    controller.setMappingStore(store);
    controller.refreshSources();
    require(!engine->features().followProgram && !engine->features().transitions && engine->features().streams,
            "This engine has streams, no Follow Program and no transitions");
    // A window output, drawn by its own thread: a still input composes once, and a change of
    // mapping while it shows must compose again (the cache compares the state, not its address).
    {
      controller.addWindowOutput();
      const QString id = QStringLiteral("window:1");
      Output *window = controller.output(id);
      require(window && window->projector, "A window output opens");
      require(waitFor([&] { return window->rendering; }, 5000), "The window is ready to draw");
      controller.route(id, QStringLiteral("red"));
      const auto shown = [&](const QPoint &at) {
        const QImage picture = window->projector->grab().toImage();
        const QPoint scaled(at.x() * picture.width() / 1000, at.y() * picture.height() / 1000);
        return picture.pixel(scaled);
      };
      require(waitFor([&] { return near(shown(QPoint(250, 500)), red) && near(shown(QPoint(750, 500)), red); }, 3000),
              "The window shows the still input");
      OutputMapping half;
      half.area = QRect(0, 0, 320, 360);
      half.fit = QStringLiteral("stretch");
      controller.setOutputMapping(id, half);
      require(waitFor([&] { return near(shown(QPoint(250, 500)), red) && shown(QPoint(750, 500)) == black; }, 3000),
              "A new mapping on a still input is composed again");
      controller.route(id, QStringLiteral("blue"));
      require(waitFor([&] { return near(shown(QPoint(250, 500)), blue); }, 3000), "A new route is composed again");
      controller.stop(id);
      require(!controller.output(id)->projector, "The window stops");
      controller.removeOutput(id);
    }

    const bool ndi = mpl::NdiRuntime::ensure();
    if (!ndi) {
      std::cout << "NDI runtime missing: network checks skipped\n";
    } else {
      controller.addStreamOutput();
      Output *out = controller.output(QStringLiteral("ndi:1"));
      require(out && out->streaming && out->rendering && controller.hasRunningProjectors(), "An NDI output starts at once");
      controller.route(QStringLiteral("ndi:1"), QStringLiteral("red"));
      require(near(engine->snapshot(*out->video, hd).pixel(960, 540), red), "Routed: the NDI output shows the input");
      controller.setTakeMode(true);
      controller.route(QStringLiteral("ndi:1"), QStringLiteral("blue"));
      require(out->pending && near(engine->snapshot(*out->video, hd).pixel(960, 540), red), "Prepared: still the old picture");
      controller.take();
      require(!out->pending && near(engine->snapshot(*out->video, hd).pixel(960, 540), blue) && controller.takeProgress() < 0,
              "TAKE cuts to the new picture at once, with no transition");
      controller.setTakeMode(false);

      // Out on the network and back in, as an NDI input of this same engine.
      const QString name = tag + QStringLiteral(" A");
      QString full;
      require(waitFor([&] {
        for (const auto &s : mpl::NdiFinder::instance().sources())
          if (s.endsWith(QStringLiteral("(%1)").arg(name)))
            full = s;
        return !full.isEmpty();
      }, 15000), "The NDI output is visible on the network");
      InputSpec back;
      back.uuid = QStringLiteral("ndi-back");
      back.name = QStringLiteral("Ritorno");
      back.kind = InputKind::Ndi;
      back.source = full;
      engine->setInputs({color("red", "Rosso", 0xFFFF0000), color("blue", "Blu", 0xFF0000FF), back});
      controller.refreshSources();
      controller.addStreamOutput();
      controller.route(QStringLiteral("ndi:2"), QStringLiteral("ndi-back"));
      Output *second = controller.output(QStringLiteral("ndi:2"));
      require(second && second->streaming, "A second NDI output starts");
      require(waitFor([&] { return near(engine->snapshot(*second->video, hd).pixel(960, 540), blue); }, 10000),
              "An NDI input receives the first output: blue, through the network");
      controller.route(QStringLiteral("ndi:1"), QStringLiteral("red"));
      require(waitFor([&] { return near(engine->snapshot(*second->video, hd).pixel(960, 540), red); }, 5000),
              "A change on the first output arrives through NDI");
      const auto stats = engine->outputStats();
      require(stats.size() >= 2, "Both NDI outputs report statistics");
      controller.stop(QStringLiteral("ndi:1"));
      require(!controller.output(QStringLiteral("ndi:1"))->streaming, "Stop ends the NDI output");
      controller.removeOutput(QStringLiteral("ndi:2"));
      require(!controller.output(QStringLiteral("ndi:2")), "A network output can be removed");
    }
    controller.shutdown();
    if (ndi)
      mpl::NdiRuntime::shutdown();
    std::cout << checks << " engine checks passed\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "FAIL: " << e.what() << '\n';
    return 1;
  }
}
