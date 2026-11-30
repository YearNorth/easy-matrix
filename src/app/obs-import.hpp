// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Giordano Fiacchini
#pragma once
// Builds a show from an OBS scene collection (basic/scenes/<name>.json) that used the Easy
// Matrix plugin: its matrix (modules["easy-matrix"]), its inputs with the same UUIDs, so that
// routes and presets stay valid, and the plugin's mappings.json. Reads only: OBS files are
// never changed. QtCore only, tested on its own.
#include "show-file.hpp"
#include <QByteArray>
#include <QStringList>

namespace matrix::app {
struct ObsImport {
  Show show;
  QString collectionName;
  QByteArray mappings;      // The plugin's mappings.json, unchanged. Empty: there was none.
  QString mappingsPath;     // Where it was looked for.
  int mappingCount = 0;
  QStringList imported;     // One line per input: "NDI · NDI Source (MACBOOK (Out 1))".
  QStringList skipped;      // Everything left behind, with the reason.
  QStringList programUses;  // Where Follow Program was used: "uscita «BenQ»", "preset «PPT» · BenQ".
  QString programChoice;    // What those routes show now, once resolved: an input's name, or "nero".
  int routeCount = 0;       // Routes and preset entries together.
  int blackened = 0;        // Routes to scenes or to inputs not imported, now black.
};
// False, with a reason, if the file cannot be read or did not use the plugin.
bool importObsCollection(const QString &collectionPath, ObsImport &result, QString *error = nullptr);
// Follow Program has nothing to follow here: those routes show this input, or black when the
// uuid is empty or unknown.
void resolveProgram(ObsImport &import, const QString &uuid);
// What was imported and what was not, for the user. Call after resolveProgram().
QString importReport(const ObsImport &import);
// OBS stores colors as 0xAABBGGRR.
quint32 obsColorToArgb(quint32 abgr);
} // namespace matrix::app
