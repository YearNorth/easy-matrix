// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Giordano Fiacchini
#pragma once
// The standalone app's show file: its inputs, its canvas and the matrix. The matrix part is
// Configuration::toJson(), exactly what the OBS plugin saves in a scene collection. Mappings
// are not here: they belong to the installation, in mappings.json, as in the plugin.
#include "matrix-config.hpp"
#include <QJsonObject>
#include <QSize>
#include <QString>
#include <QVector>

namespace matrix::app {
enum class InputKind { Ndi, Capture, File, Color };
QString kindName(InputKind kind);       // "ndi", "capture", "file", "color": the saved value.
QString kindTitle(InputKind kind);      // As the user reads it: "NDI", "Acquisizione"…
bool kindFromName(const QString &name, InputKind &kind);

// One input. The uuid is what routes and presets refer to: an import keeps the OBS one.
struct InputSpec {
  QString uuid;
  QString name;
  InputKind kind = InputKind::Color;
  QString source;              // NDI: source name. Capture: device name. File: path.
  QString device;              // Capture: the system's device id, when known.
  quint32 color = 0xFF000000;  // Color: ARGB.
  QSize size;                  // Color: picture size. Empty: the canvas.
  bool loop = true;            // File: restart at the end.
  QJsonObject toJson() const;
  static bool fromJson(const QJsonObject &object, InputSpec &spec);
};

struct Show {
  QVector<InputSpec> inputs;
  Configuration matrix;
  QSize canvas{1920, 1080}; // Size of color inputs, and of network outputs by default.
  QJsonObject toJson() const;
  static bool fromJson(const QJsonObject &object, Show &show, QString *error = nullptr);
};

constexpr const char *showSuffix = "emshow";
bool saveShow(const QString &path, const Show &show, QString *error = nullptr);
bool loadShow(const QString &path, Show &show, QString *error = nullptr);
} // namespace matrix::app
