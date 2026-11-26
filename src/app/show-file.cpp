// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Giordano Fiacchini
#include "show-file.hpp"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>

namespace matrix::app {
namespace {
constexpr int formatVersion = 1;
constexpr int maxSide = 16384;
QSize readSize(const QJsonValue &value)
{
  const auto o = value.toObject();
  const QSize size(o.value("width").toInt(), o.value("height").toInt());
  return size.width() > 0 && size.height() > 0 && size.width() <= maxSide && size.height() <= maxSide ? size : QSize();
}
QJsonObject writeSize(const QSize &size)
{
  return QJsonObject{{"width", size.width()}, {"height", size.height()}};
}
} // namespace

QString kindName(InputKind kind)
{
  switch (kind) {
  case InputKind::Ndi:
    return QStringLiteral("ndi");
  case InputKind::Capture:
    return QStringLiteral("capture");
  case InputKind::File:
    return QStringLiteral("file");
  case InputKind::Color:
    return QStringLiteral("color");
  }
  return {};
}
QString kindTitle(InputKind kind)
{
  switch (kind) {
  case InputKind::Ndi:
    return QStringLiteral("NDI");
  case InputKind::Capture:
    return QStringLiteral("Acquisizione");
  case InputKind::File:
    return QStringLiteral("File");
  case InputKind::Color:
    return QStringLiteral("Colore");
  }
  return {};
}
bool kindFromName(const QString &name, InputKind &kind)
{
  for (const auto k : {InputKind::Ndi, InputKind::Capture, InputKind::File, InputKind::Color})
    if (kindName(k) == name) {
      kind = k;
      return true;
    }
  return false;
}

QJsonObject InputSpec::toJson() const
{
  QJsonObject o{{"uuid", uuid}, {"name", name}, {"kind", kindName(kind)}};
  switch (kind) {
  case InputKind::Ndi:
    o.insert("source", source);
    break;
  case InputKind::Capture:
    o.insert("source", source);
    o.insert("device", device);
    break;
  case InputKind::File:
    o.insert("path", source);
    o.insert("loop", loop);
    break;
  case InputKind::Color:
    o.insert("color", QStringLiteral("#%1").arg(color, 8, 16, QLatin1Char('0')));
    if (!size.isEmpty())
      o.insert("size", writeSize(size));
    break;
  }
  return o;
}
bool InputSpec::fromJson(const QJsonObject &o, InputSpec &spec)
{
  InputSpec next;
  next.uuid = o.value("uuid").toString();
  next.name = o.value("name").toString().simplified();
  if (next.uuid.isEmpty() || next.uuid == programRoute() || next.name.isEmpty() ||
      !kindFromName(o.value("kind").toString(), next.kind))
    return false;
  switch (next.kind) {
  case InputKind::Ndi:
    next.source = o.value("source").toString();
    break;
  case InputKind::Capture:
    next.source = o.value("source").toString();
    next.device = o.value("device").toString();
    break;
  case InputKind::File:
    next.source = o.value("path").toString();
    next.loop = o.value("loop").toBool(true);
    break;
  case InputKind::Color: {
    bool ok = false;
    const quint32 value = o.value("color").toString().mid(1).toUInt(&ok, 16);
    next.color = ok ? value : 0xFF000000;
    next.size = readSize(o.value("size"));
    break;
  }
  }
  spec = next;
  return true;
}

QJsonObject Show::toJson() const
{
  QJsonArray list;
  for (const auto &i : inputs)
    list.append(i.toJson());
  return QJsonObject{{"app", "EasyMatrix"}, {"format", formatVersion}, {"canvas", writeSize(canvas)},
                     {"inputs", list}, {"matrix", matrix.toJson()}};
}
bool Show::fromJson(const QJsonObject &o, Show &show, QString *error)
{
  // Fino alla 1.0.0 il nome era scritto «Easy Matrix»: quegli show restano leggibili.
  const QString app = o.value("app").toString();
  if (app != QStringLiteral("EasyMatrix") && app != QStringLiteral("Easy Matrix")) {
    if (error)
      *error = QStringLiteral("Non è uno show di EasyMatrix.");
    return false;
  }
  if (o.value("format").toInt() > formatVersion) {
    if (error)
      *error = QStringLiteral("Lo show viene da una versione più recente di EasyMatrix.");
    return false;
  }
  Show next;
  const QSize canvas = readSize(o.value("canvas"));
  if (!canvas.isEmpty())
    next.canvas = canvas;
  QSet<QString> seen;
  for (const auto &entry : o.value("inputs").toArray()) {
    InputSpec spec;
    if (InputSpec::fromJson(entry.toObject(), spec) && !seen.contains(spec.uuid)) {
      seen.insert(spec.uuid);
      next.inputs.append(spec);
    }
  }
  next.matrix = Configuration::fromJson(o.value("matrix").toObject());
  show = next;
  return true;
}

bool saveShow(const QString &path, const Show &show, QString *error)
{
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(show.toJson()).toJson()) < 0 || !file.commit()) {
    if (error)
      *error = file.errorString();
    return false;
  }
  return true;
}
bool loadShow(const QString &path, Show &show, QString *error)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    if (error)
      *error = file.errorString();
    return false;
  }
  QJsonParseError parse;
  const auto doc = QJsonDocument::fromJson(file.readAll(), &parse);
  if (!doc.isObject()) {
    if (error)
      *error = QStringLiteral("File non valido: %1").arg(parse.errorString());
    return false;
  }
  return Show::fromJson(doc.object(), show, error);
}
} // namespace matrix::app
