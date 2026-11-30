// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Giordano Fiacchini
#include "obs-import.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QSet>

namespace matrix::app {
namespace {
struct Converted {
  bool ok = false;
  InputSpec spec;
  QString why; // When not ok.
};
bool isOneOf(const QString &id, std::initializer_list<const char *> ids)
{
  for (const char *candidate : ids)
    if (id == QLatin1String(candidate))
      return true;
  return false;
}
// OBS kinds this app can rebuild, and how. Everything else is reported.
Converted convert(const QJsonObject &source, const QSize &canvas)
{
  Converted result;
  const QString id = source.value("id").toString();
  const QString versioned = source.value("versioned_id").toString();
  const QJsonObject settings = source.value("settings").toObject();
  InputSpec &spec = result.spec;
  spec.uuid = source.value("uuid").toString();
  spec.name = source.value("name").toString().simplified();
  if (id == QLatin1String("ndi_source")) {
    spec.kind = InputKind::Ndi;
    spec.source = settings.value("ndi_source_name").toString();
    if (spec.source.isEmpty())
      result.why = QStringLiteral("nessuna sorgente NDI scelta");
  } else if (isOneOf(id, {"av_capture_input", "av_capture_input_v2", "macos-avcapture", "macos-avcapture-fast"})) {
    spec.kind = InputKind::Capture;
    spec.source = settings.value("device_name").toString();
    spec.device = settings.value("device").toString();
  } else if (id == QLatin1String("dshow_input")) {
    spec.kind = InputKind::Capture;
    // "Cam Link 4K:\\?\usb#…": the name, then the system path.
    const QString device = settings.value("video_device_id").toString();
    spec.source = device.section(QLatin1Char(':'), 0, 0);
  } else if (id == QLatin1String("decklink-input")) {
    spec.kind = InputKind::Capture;
    spec.source = settings.value("device_name").toString();
  } else if (id == QLatin1String("ffmpeg_source")) {
    spec.kind = InputKind::File;
    if (!settings.value("is_local_file").toBool(true)) {
      result.why = QStringLiteral("flusso di rete (%1), non un file").arg(settings.value("input").toString());
      return result;
    }
    spec.source = settings.value("local_file").toString();
    spec.loop = settings.value("looping").toBool(false); // The OBS default.
    if (spec.source.isEmpty())
      result.why = QStringLiteral("nessun file scelto");
  } else if (id == QLatin1String("color_source")) {
    spec.kind = InputKind::Color;
    // Version 1 defaulted to white, later ones to light grey.
    const quint32 fallback = versioned == QLatin1String("color_source") ? 0xFFFFFFFFu : 0xFFD1D1D1u;
    spec.color = obsColorToArgb(quint32(settings.value("color").toInteger(fallback)));
    const QSize size(settings.value("width").toInt(), settings.value("height").toInt());
    spec.size = size.width() > 0 && size.height() > 0 ? size : canvas;
  } else {
    result.why = QStringLiteral("tipo «%1» non supportato").arg(id);
    return result;
  }
  if (spec.uuid.isEmpty() || spec.uuid == programRoute())
    result.why = QStringLiteral("senza UUID");
  else if (spec.name.isEmpty())
    spec.name = kindTitle(spec.kind);
  result.ok = result.why.isEmpty();
  return result;
}
QString describe(const InputSpec &spec)
{
  switch (spec.kind) {
  case InputKind::Ndi:
  case InputKind::Capture:
  case InputKind::File:
    return QStringLiteral("%1 · %2 (%3)").arg(kindTitle(spec.kind), spec.name,
                                              spec.source.isEmpty() ? QStringLiteral("da scegliere") : spec.source);
  case InputKind::Color:
    return QStringLiteral("%1 · %2 (#%3, %4×%5)").arg(kindTitle(spec.kind), spec.name)
      .arg(spec.color & 0xFFFFFF, 6, 16, QLatin1Char('0')).arg(spec.size.width()).arg(spec.size.height());
  }
  return spec.name;
}
} // namespace

quint32 obsColorToArgb(quint32 abgr)
{
  const quint32 a = abgr >> 24;
  const quint32 b = (abgr >> 16) & 0xFF;
  const quint32 g = (abgr >> 8) & 0xFF;
  const quint32 r = abgr & 0xFF;
  return (a << 24) | (r << 16) | (g << 8) | b;
}

bool importObsCollection(const QString &path, ObsImport &result, QString *error)
{
  const auto fail = [error](const QString &why) {
    if (error)
      *error = why;
    return false;
  };
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return fail(QStringLiteral("Impossibile leggere %1: %2").arg(path, file.errorString()));
  QJsonParseError parse;
  const auto doc = QJsonDocument::fromJson(file.readAll(), &parse);
  if (!doc.isObject())
    return fail(QStringLiteral("Non è una collezione di scene di OBS: %1").arg(parse.errorString()));
  const QJsonObject collection = doc.object();
  const QJsonValue module = collection.value("modules").toObject().value(QLatin1String(CollectionStore::key));
  // The plugin saves its configuration as a JSON string.
  Configuration matrixConfig;
  switch (readConfiguration(module.toString().toUtf8(), matrixConfig)) {
  case ConfigStatus::Loaded:
    break;
  case ConfigStatus::Missing:
    return fail(QStringLiteral("La collezione non contiene una configurazione di EasyMatrix."));
  case ConfigStatus::Unsupported:
    return fail(QStringLiteral("La configurazione di EasyMatrix nella collezione viene da una versione più recente: "
                               "aggiorna l'app prima di importarla."));
  case ConfigStatus::Malformed:
    return fail(QStringLiteral("La configurazione di EasyMatrix nella collezione non è leggibile."));
  }

  ObsImport out;
  out.collectionName = collection.value("name").toString(QFileInfo(path).completeBaseName());
  const auto resolution = collection.value("resolution").toObject();
  const QSize canvas(resolution.value("x").toInt(), resolution.value("y").toInt());
  if (canvas.width() > 0 && canvas.height() > 0 && canvas.width() <= 16384 && canvas.height() <= 16384)
    out.show.canvas = canvas;
  out.show.matrix = matrixConfig;

  // Inputs, with their OBS UUIDs. Scenes are not inputs here.
  QHash<QString, QString> scenes;     // uuid → name
  QStringList sceneLines;             // In the collection's order.
  QHash<QString, QString> leftBehind; // uuid → why, for sources not imported
  QSet<QString> importedIds;
  for (const auto &entry : collection.value("sources").toArray()) {
    const auto source = entry.toObject();
    const QString id = source.value("id").toString();
    const QString uuid = source.value("uuid").toString();
    const QString name = source.value("name").toString();
    if (id == QLatin1String("scene") || id == QLatin1String("group")) {
      scenes.insert(uuid, name);
      sceneLines.append(id == QLatin1String("scene") ? QStringLiteral("Scena «%1»: le scene non si importano.").arg(name)
                                                     : QStringLiteral("Gruppo «%1»: i gruppi non si importano.").arg(name));
      continue;
    }
    const auto converted = convert(source, out.show.canvas);
    if (!converted.ok || importedIds.contains(converted.spec.uuid)) {
      const QString why = converted.ok ? QStringLiteral("UUID ripetuto") : converted.why;
      leftBehind.insert(uuid, why);
      out.skipped.append(QStringLiteral("Fonte «%1»: %2.").arg(name, why));
      continue;
    }
    importedIds.insert(converted.spec.uuid);
    out.show.inputs.append(converted.spec);
    out.imported.append(describe(converted.spec));
  }
  out.skipped.append(sceneLines);

  // Routes: imported inputs stay, Follow Program waits for a choice, the rest goes black.
  QMap<QString, QStringList> blackPlaces; // reason → places
  const auto visit = [&](Assignment &route, const QString &place) {
    ++out.routeCount;
    if (route.sourceUuid.isEmpty())
      return;
    if (route.sourceUuid == programRoute()) {
      out.programUses.append(place);
      return;
    }
    if (importedIds.contains(route.sourceUuid))
      return;
    QString reason;
    if (scenes.contains(route.sourceUuid))
      reason = QStringLiteral("scena «%1»").arg(scenes.value(route.sourceUuid));
    else if (leftBehind.contains(route.sourceUuid))
      reason = QStringLiteral("fonte non importata «%1»").arg(route.sourceName);
    else
      reason = QStringLiteral("«%1», non più nella collezione").arg(route.sourceName);
    blackPlaces[reason].append(place);
    ++out.blackened;
    route.sourceUuid.clear();
    route.sourceName.clear();
  };
  for (auto &route : out.show.matrix.routes)
    visit(route, QStringLiteral("uscita «%1»").arg(route.displayName));
  for (auto &preset : out.show.matrix.presets)
    for (auto &route : preset.routes)
      visit(route, QStringLiteral("preset «%1» · %2").arg(preset.name, route.displayName));
  for (auto it = blackPlaces.cbegin(); it != blackPlaces.cend(); ++it)
    out.skipped.append(QStringLiteral("Route verso %1, ora a nero: %2.").arg(it.key(), it.value().join(QStringLiteral(", "))));

  if (!out.show.matrix.transition.isEmpty()) {
    out.skipped.append(QStringLiteral("Transizione «%1» (%2 ms): per ora TAKE è un taglio secco.")
                         .arg(out.show.matrix.transition).arg(out.show.matrix.transitionDuration));
    out.show.matrix.transition.clear();
  }

  // The plugin's mappings: plugin_config/easy-matrix/mappings.json next to basic/.
  QDir config = QFileInfo(path).absoluteDir(); // basic/scenes
  if (config.cdUp() && config.cdUp())
    out.mappingsPath = config.filePath(QStringLiteral("plugin_config/easy-matrix/mappings.json"));
  QFile mappings(out.mappingsPath);
  if (!out.mappingsPath.isEmpty() && mappings.open(QIODevice::ReadOnly)) {
    const QByteArray bytes = mappings.readAll();
    const auto mapped = QJsonDocument::fromJson(bytes);
    if (mapped.isObject()) {
      out.mappings = bytes;
      out.mappingCount = int(mappingsFromJson(mapped.object().value("mappings")).size());
    } else {
      out.skipped.append(QStringLiteral("mappings.json non valido: mappature non copiate."));
    }
  }
  result = out;
  return true;
}

void resolveProgram(ObsImport &import, const QString &uuid)
{
  const InputSpec *chosen = nullptr;
  for (const auto &i : import.show.inputs)
    if (i.uuid == uuid)
      chosen = &i;
  import.programChoice = chosen ? chosen->name : QStringLiteral("nero");
  const auto apply = [chosen](Assignment &route) {
    if (route.sourceUuid != programRoute())
      return;
    route.sourceUuid = chosen ? chosen->uuid : QString();
    route.sourceName = chosen ? chosen->name : QString();
  };
  for (auto &route : import.show.matrix.routes)
    apply(route);
  for (auto &preset : import.show.matrix.presets)
    for (auto &route : preset.routes)
      apply(route);
}

QString importReport(const ObsImport &import)
{
  QStringList lines;
  lines.append(QStringLiteral("Collezione «%1»: %2 ingressi importati, %3 route e voci di preset, %4 preset.")
                 .arg(import.collectionName).arg(import.show.inputs.size()).arg(import.routeCount)
                 .arg(import.show.matrix.presets.size()));
  for (const auto &line : import.imported)
    lines.append(QStringLiteral("  + %1").arg(line));
  if (!import.programUses.isEmpty())
    lines.append(QStringLiteral("Follow Program in %1 route su %2: ora %3 (%4).")
                   .arg(import.programUses.size()).arg(import.routeCount)
                   .arg(import.programChoice.isEmpty() ? QStringLiteral("da scegliere")
                        : import.programChoice == QStringLiteral("nero") ? QStringLiteral("a nero")
                        : QStringLiteral("mostrano «%1»").arg(import.programChoice),
                        import.programUses.join(QStringLiteral(", "))));
  if (import.mappings.isEmpty())
    lines.append(QStringLiteral("Mappature: nessun mappings.json in %1.").arg(import.mappingsPath));
  else
    lines.append(QStringLiteral("Mappature: %1 copiate da %2.").arg(import.mappingCount).arg(import.mappingsPath));
  if (import.skipped.isEmpty()) {
    lines.append(QStringLiteral("Non importato: niente."));
  } else {
    lines.append(QStringLiteral("Non importato:"));
    for (const auto &line : import.skipped)
      lines.append(QStringLiteral("  - %1").arg(line));
  }
  return lines.join(QLatin1Char('\n'));
}
} // namespace matrix::app
