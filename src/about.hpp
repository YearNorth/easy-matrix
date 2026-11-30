// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
// The Informazioni dialog, the same in every YearNorth plugin (EasyMatrix, QuickOverlay,
// TimeManager): this file and about.cpp are copied between them, only the namespace changes.
// What differs between the plugins comes in Product and in the About.* strings of the locale.
#pragma once
#include <QString>

class QDialog;
class QWidget;

namespace matrix::about {

inline constexpr const char *author = "Giordano Fiacchini"; // Only in «Sviluppato da».
inline constexpr const char *brand = "YearNorth";
inline constexpr const char *copyright = "© 2026 YearNorth";
inline constexpr const char *website = "https://yearnorth.com";
// Opened in the browser by the Buy Me a Coffee button. Nothing about the payment goes through the plugin.
inline constexpr const char *donateUrl = "https://buymeacoffee.com/yearnorth";

struct Product {
  QString name;       // EasyMatrix
  QString version;    // Of the plugin.
  QString testedObs;  // The OBS it was tested on.
  QString runningObs; // The OBS it runs in: shown only when it is not the tested one.
  QString sourceUrl;  // https://github.com/YearNorth/…
  QString styleSheet; // The panel's: the dialog adds its own rules.
};

// Read from the locale: About.Title, About.Author, About.What, About.Legal, About.Version,
// About.Running, About.Distribution, About.Support, About.Donate, About.Donate.Tip, About.Page,
// About.Page.Tip, About.Page.Url, About.Close.
QDialog *createDialog(QWidget *parent, const Product &product);

} // namespace matrix::about
