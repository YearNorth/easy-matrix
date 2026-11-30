// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Giordano Fiacchini
#pragma once
// The words the user reads, by key. They live in data/locale/<language>.ini, in the format of
// OBS's own locale files, and are built into the program: nothing to install beside it.
// en-US is complete and is the fallback for every other language.
#include <QHash>
#include <QString>

namespace matrix {
// "it-IT", as OBS names languages. A language without its own file falls back to another
// one of the same language ("it"), then to en-US. Call it before building any window.
void setLanguage(const QString &language);
QString language(); // The file in use, such as "it-IT" or "en-US".
// The text for a key in the current language. A key missing everywhere comes back as itself.
QString text(const char *key);
// All the texts of one locale file, by key. Empty if there is no file for that language.
QHash<QString, QString> loadTexts(const QString &language);
QStringList availableLanguages();
} // namespace matrix
