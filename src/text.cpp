// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Giordano Fiacchini
#include "text.hpp"
#include <QDir>
#include <QFile>
#include <QStringList>

namespace matrix {
namespace {
const QString fallback = QStringLiteral("en-US");
struct Texts {
  QString language;
  QHash<QString, QString> chosen;
  QHash<QString, QString> base;
  bool loaded = false;
};
Texts &texts()
{
  static Texts t;
  return t;
}
// OBS's escapes inside the quotes: \n, \t, \" and \\.
QString unescape(const QString &value)
{
  QString result;
  result.reserve(value.size());
  for (int i = 0; i < value.size(); ++i) {
    const QChar c = value[i];
    if (c != QLatin1Char('\\') || i + 1 == value.size()) {
      result += c;
      continue;
    }
    const QChar next = value[++i];
    result += next == QLatin1Char('n') ? QChar('\n') : next == QLatin1Char('t') ? QChar('\t') : next;
  }
  return result;
}
void ensureLoaded()
{
  auto &t = texts();
  if (!t.loaded)
    setLanguage(fallback);
}
} // namespace
QHash<QString, QString> loadTexts(const QString &language)
{
  QHash<QString, QString> result;
  QFile file(QStringLiteral(":/easy-matrix/locale/%1.ini").arg(language));
  if (!file.open(QIODevice::ReadOnly))
    return result;
  const QString content = QString::fromUtf8(file.readAll());
  for (QString line : content.split(QLatin1Char('\n'))) {
    line = line.trimmed();
    if (line.isEmpty() || line.startsWith(QLatin1Char(';')) || line.startsWith(QLatin1Char('#')))
      continue;
    const int equals = line.indexOf(QLatin1Char('='));
    if (equals <= 0)
      continue;
    const QString key = line.left(equals).trimmed();
    QString value = line.mid(equals + 1).trimmed();
    if (value.size() >= 2 && value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"')))
      value = value.mid(1, value.size() - 2);
    result.insert(key, unescape(value));
  }
  return result;
}
QStringList availableLanguages()
{
  QStringList names;
  for (const auto &entry : QDir(QStringLiteral(":/easy-matrix/locale")).entryList({QStringLiteral("*.ini")}))
    names.append(entry.chopped(4));
  return names;
}
void setLanguage(const QString &language)
{
  auto &t = texts();
  t.loaded = true;
  t.base = loadTexts(fallback);
  QString chosen = availableLanguages().contains(language) ? language : QString();
  if (chosen.isEmpty()) {
    // Same language, another country: pt-PT for pt-BR is better than English.
    const QString prefix = language.section(QLatin1Char('-'), 0, 0) + QLatin1Char('-');
    for (const auto &name : availableLanguages())
      if (name.startsWith(prefix, Qt::CaseInsensitive)) {
        chosen = name;
        break;
      }
  }
  if (chosen.isEmpty())
    chosen = fallback;
  t.language = chosen;
  t.chosen = chosen == fallback ? QHash<QString, QString>() : loadTexts(chosen);
}
QString language()
{
  ensureLoaded();
  return texts().language;
}
QString text(const char *key)
{
  ensureLoaded();
  const auto &t = texts();
  const QString k = QString::fromLatin1(key);
  if (const auto found = t.chosen.constFind(k); found != t.chosen.constEnd())
    return found.value();
  if (const auto found = t.base.constFind(k); found != t.base.constEnd())
    return found.value();
  return k;
}
} // namespace matrix
