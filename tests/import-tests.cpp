// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Giordano Fiacchini
// The standalone app's show file and the import of an OBS scene collection: no engine, no OBS.
// tests/data/obs mirrors the OBS settings folder. Additional collections are opt-in through
// EASY_MATRIX_TEST_COLLECTION and are never written.
#include "obs-import.hpp"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <algorithm>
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
const InputSpec *input(const Show &show, const QString &uuid)
{
  const auto it = std::find_if(show.inputs.begin(), show.inputs.end(), [&](const InputSpec &i) { return i.uuid == uuid; });
  return it == show.inputs.end() ? nullptr : &*it;
}
const Assignment *route(const QVector<Assignment> &routes, const QString &id)
{
  const auto it = std::find_if(routes.begin(), routes.end(), [&](const Assignment &r) { return r.displayId == id; });
  return it == routes.end() ? nullptr : &*it;
}
QByteArray digest(const QString &path)
{
  QFile file(path);
  return file.open(QIODevice::ReadOnly) ? QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256) : QByteArray();
}
} // namespace

int main(int argc, char **argv)
{
  QCoreApplication app(argc, argv);
  try {
    const QString data = QStringLiteral(EASY_MATRIX_TEST_DATA "/obs");
    const QString collection = data + QStringLiteral("/basic/scenes/Prova.json");
    const QByteArray before = digest(collection);
    ObsImport import;
    QString error;
    require(importObsCollection(collection, import, &error), "The test collection imports");
    require(digest(collection) == before, "The import does not change the collection");
    require(import.collectionName == QStringLiteral("Prova") && import.show.canvas == QSize(1280, 720),
            "The name and the canvas come from the collection");

    // Inputs: same UUIDs, the kinds this app has.
    require(import.show.inputs.size() == 8, "Eight sources become inputs");
    const auto *red = input(import.show, "color-red");
    require(red && red->kind == InputKind::Color && red->color == 0xFFFF0000u && red->size == QSize(640, 360),
            "An OBS color (ABGR) becomes ARGB, with its own size");
    const auto *white = input(import.show, "color-white");
    require(white && white->color == 0xFFFFFFFFu && white->size == QSize(1280, 720),
            "A first-version color defaults to white, at the canvas size");
    require(input(import.show, "color-grey") && input(import.show, "color-grey")->color == 0xFFD1D1D1u,
            "A later color defaults to light grey");
    const auto *cam = input(import.show, "ndi-cam");
    require(cam && cam->kind == InputKind::Ndi && cam->source == QStringLiteral("HOST (Cam)") && cam->name == QStringLiteral("Cam"),
            "An NDI source keeps its network name");
    const auto *mac = input(import.show, "cap-mac");
    require(mac && mac->kind == InputKind::Capture && mac->source == QStringLiteral("Cam Link") && mac->device == QStringLiteral("uid-1"),
            "A macOS capture keeps device name and id");
    require(input(import.show, "cap-win") && input(import.show, "cap-win")->source == QStringLiteral("Cam Link 4K"),
            "A DirectShow capture keeps the name before the system path");
    require(input(import.show, "cap-dl") && input(import.show, "cap-dl")->kind == InputKind::Capture &&
              input(import.show, "cap-dl")->source == QStringLiteral("DeckLink Mini Recorder"),
            "A DeckLink input becomes a capture");
    const auto *clip = input(import.show, "file-clip");
    require(clip && clip->kind == InputKind::File && clip->source == QStringLiteral("/media/clip.mp4") && clip->loop,
            "A media source becomes a file, looping as in OBS");
    require(!input(import.show, "file-net") && !input(import.show, "image-logo") && !input(import.show, "audio-mic") &&
              !input(import.show, "ndi-empty") && !input(import.show, "scene-main"),
            "Network streams, other kinds, empty NDI sources and scenes are not inputs");

    // Routes: imported inputs stay; scenes, sources left behind and unknown ones go black.
    const auto &routes = import.show.matrix.routes;
    require(import.routeCount == 7 && import.blackened == 3, "Seven routes read, three now black");
    require(route(routes, "window:1")->sourceUuid.isEmpty() && !route(routes, "window:1")->black, "A route to a scene is black");
    require(route(routes, "window:2")->sourceUuid == QStringLiteral("ndi-cam") && route(routes, "window:2")->black,
            "A route to an imported input stays, with its black switch");
    require(route(routes, "window:3")->sourceUuid.isEmpty() && route(routes, "window:4")->sourceUuid.isEmpty(),
            "Routes to sources not imported, or gone, are black");
    require(import.programUses.size() == 2 && route(routes, "screen-a")->sourceUuid == programRoute(),
            "Follow Program waits for a choice");
    require(import.show.matrix.transition.isEmpty() && import.show.matrix.takeMode, "The transition goes, Preview/TAKE stays");

    // What was left behind is all in the report.
    const QString joined = import.skipped.join(QLatin1Char('\n'));
    for (const char *expected : {"NDI vuoto", "Stream", "Logo", "Mic", "Main", "Gruppo", "Fade", "Vecchia", "Finestra 1"})
      require(joined.contains(QLatin1String(expected)), "Everything not imported is reported");

    // Mappings: the plugin's file, unchanged.
    QFile mappings(data + QStringLiteral("/plugin_config/easy-matrix/mappings.json"));
    require(mappings.open(QIODevice::ReadOnly) && import.mappings == mappings.readAll() && import.mappingCount == 1,
            "mappings.json is copied as it is");

    // Follow Program: a chosen input, or black.
    ObsImport chosen = import;
    resolveProgram(chosen, "ndi-cam");
    require(route(chosen.show.matrix.routes, "screen-a")->sourceUuid == QStringLiteral("ndi-cam") &&
              route(chosen.show.matrix.presets[0].routes, "screen-a")->sourceName == QStringLiteral("Cam") &&
              chosen.programChoice == QStringLiteral("Cam"),
            "Follow Program routes show the chosen input, presets included");
    ObsImport dark = import;
    resolveProgram(dark, QString());
    require(route(dark.show.matrix.routes, "screen-a")->sourceUuid.isEmpty() && dark.programChoice == QStringLiteral("nero"),
            "Without a choice Follow Program is black");
    require(importReport(dark).contains(QStringLiteral("Follow Program in 2 route su 7: ora a nero")),
            "The report says what Follow Program became");

    // The show file keeps everything, and the matrix exactly as Configuration saves it.
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("prova.emshow"));
    require(saveShow(path, chosen.show, &error), "The show saves");
    Show loaded;
    require(loadShow(path, loaded, &error), "The show loads");
    require(QJsonDocument(loaded.matrix.toJson()).toJson() == QJsonDocument(chosen.show.matrix.toJson()).toJson(),
            "The matrix round-trips through Configuration::toJson unchanged");
    require(loaded.inputs.size() == chosen.show.inputs.size() && loaded.canvas == chosen.show.canvas, "Inputs and canvas round-trip");
    for (int i = 0; i < loaded.inputs.size(); ++i)
      require(loaded.inputs[i].toJson() == chosen.show.inputs[i].toJson(), "Every input round-trips");
    Show other;
    require(!Show::fromJson(QJsonObject{{"app", "Altro"}}, other), "A file of another app is refused");
    require(!importObsCollection(data + QStringLiteral("/plugin_config/easy-matrix/mappings.json"), import, &error),
            "A file without the plugin's configuration is refused");
    {
      // A collection saved by a newer plugin: refused with a reason, not imported empty.
      QFile original(collection);
      require(original.open(QIODevice::ReadOnly), "Test collection readable");
      auto newer = QJsonDocument::fromJson(original.readAll()).object();
      auto modules = newer.value("modules").toObject();
      modules.insert("easy-matrix", QStringLiteral(R"({"version":2,"routes":[]})"));
      newer.insert("modules", modules);
      const QString newerPath = dir.filePath(QStringLiteral("Nuova.json"));
      QFile out(newerPath);
      require(out.open(QIODevice::WriteOnly) && out.write(QJsonDocument(newer).toJson()) > 0, "Newer collection written");
      out.close();
      ObsImport refused;
      require(!importObsCollection(newerPath, refused, &error) && error.contains(QStringLiteral("più recente")),
              "A configuration from a newer version is refused with a reason");
    }

    // Optional real data, without assumptions about this user's changing source counts.
    const QString real = qEnvironmentVariable("EASY_MATRIX_TEST_COLLECTION");
    if (!real.isEmpty()) {
      const QByteArray realBefore = digest(real);
      ObsImport r;
      require(importObsCollection(real, r, &error), "The real collection imports");
      require(digest(real) == realBefore, "The real collection is not changed");
      // OBS rewrites the collection while the user works: count again from the raw file.
      QFile raw(real);
      require(raw.open(QIODevice::ReadOnly), "The real collection can be read");
      const auto module = QJsonDocument::fromJson(QJsonDocument::fromJson(raw.readAll()).object()
        .value("modules").toObject().value("easy-matrix").toString().toUtf8()).object();
      int total = 0, program = 0;
      const auto tally = [&](const QJsonArray &list) {
        for (const auto &entry : list) {
          ++total;
          program += entry.toObject().value("sourceUuid").toString() == QStringLiteral("program") ? 1 : 0;
        }
      };
      tally(module.value("routes").toArray());
      for (const auto &preset : module.value("presets").toArray())
        tally(preset.toObject().value("routes").toArray());
      require(r.programUses.size() == program && r.routeCount == total,
              "Real collection: every Follow Program route is found");
      std::cout << "Real collection: " << program << " Follow Program routes of " << total << "\n";
      std::cout << "Real collection checked (" << qPrintable(real) << ")\n";
    }
    std::cout << checks << " import checks passed\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "FAIL: " << e.what() << '\n';
    return 1;
  }
}
