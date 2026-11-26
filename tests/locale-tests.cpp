// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Giordano Fiacchini
// The locale files against each other and against the sources: every language has every key,
// with the same %1, %2…, and every key the sources ask for exists.
#include "text.hpp"
#include <QCoreApplication>
#include <QDirIterator>
#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <iostream>
#include <stdexcept>

static int checks = 0;
static void require(bool condition, const std::string &message)
{
  ++checks;
  if (!condition)
    throw std::runtime_error(message);
}
static QSet<QString> placeholders(const QString &value)
{
  QSet<QString> found;
  const QRegularExpression marker(QStringLiteral("%[1-9]"));
  for (auto m = marker.globalMatch(value); m.hasNext();)
    found.insert(m.next().captured());
  return found;
}
int main(int argc, char **argv)
{
  QCoreApplication app(argc, argv);
  using namespace matrix;
  try {
    const auto languages = availableLanguages();
    require(languages.contains(QStringLiteral("en-US")) && languages.contains(QStringLiteral("it-IT")),
            "en-US and it-IT are built in");
    const auto base = loadTexts(QStringLiteral("en-US"));
    require(base.size() > 100, "en-US has the panel's texts");
    for (const auto &language : languages) {
      const auto other = loadTexts(language);
      for (auto i = base.begin(); i != base.end(); ++i) {
        const std::string where = language.toStdString() + " " + i.key().toStdString();
        require(other.contains(i.key()), where + ": missing");
        require(!other.value(i.key()).trimmed().isEmpty(), where + ": empty");
        require(placeholders(other.value(i.key())) == placeholders(i.value()), where + ": different %N");
      }
      for (auto i = other.begin(); i != other.end(); ++i)
        require(base.contains(i.key()), language.toStdString() + " " + i.key().toStdString() + ": not in en-US");
    }
    // Every key asked for in the sources exists, and every key is asked for somewhere.
    QSet<QString> used;
    const QRegularExpression call(QStringLiteral("\\btext\\(\"([A-Za-z0-9.]+)\"\\)"));
    for (QDirIterator it(QStringLiteral(EASY_MATRIX_SOURCE_DIR "/src"), {QStringLiteral("*.cpp"), QStringLiteral("*.hpp")},
                         QDir::Files, QDirIterator::Subdirectories); it.hasNext();) {
      QFile file(it.next());
      require(file.open(QIODevice::ReadOnly), "source readable");
      const QString source = QString::fromUtf8(file.readAll());
      for (auto m = call.globalMatch(source); m.hasNext();) {
        const QString key = m.next().captured(1);
        used.insert(key);
        require(base.contains(key), key.toStdString() + ": used in " + it.fileName().toStdString() + " but not in en-US");
      }
    }
    for (auto i = base.begin(); i != base.end(); ++i)
      require(used.contains(i.key()), i.key().toStdString() + ": in en-US but never used");
    // Choosing a language.
    setLanguage(QStringLiteral("it-IT"));
    require(language() == QStringLiteral("it-IT") && text("Take.Discard") == QStringLiteral("Scarta"), "Italian");
    require(text("Outputs.Tip").contains(QChar('\n')), "\\n in a value is a new line");
    setLanguage(QStringLiteral("it-CH"));
    require(language() == QStringLiteral("it-IT"), "Another Italian falls back to it-IT");
    setLanguage(QStringLiteral("de-DE"));
    require(language() == QStringLiteral("en-US") && text("Take.Discard") == QStringLiteral("Discard"),
            "A language without its file is English");
    require(text("No.Such.Key") == QStringLiteral("No.Such.Key"), "A missing key comes back as itself");
    require(text("Presets.Overwrite.Text").contains(QStringLiteral("“%1”")), "Quotes survive the file format");
  } catch (const std::exception &e) {
    std::cerr << "FAIL after " << checks << " checks: " << e.what() << std::endl;
    return 1;
  }
  std::cout << "Locale tests passed: " << checks << " checks" << std::endl;
  return 0;
}
