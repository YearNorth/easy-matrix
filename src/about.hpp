// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Giordano Fiacchini
#pragma once
// Who made EasyMatrix, and where to support it: shown in the panel's Informazioni dialog and
// reported to OBS as the module's author.
namespace matrix::about {
inline constexpr const char *author = "Giordano Fiacchini";
inline constexpr const char *copyright = "© 2026 YearNorth · Giordano Fiacchini";
// EasyMatrix is a YearNorth product: the Y→N↑ mark and the website appear in the Informazioni dialog.
inline constexpr const char *brand = "YearNorth";
inline constexpr const char *website = "https://yearnorth.com";
// The Y→N↑ mark: Manrope SemiBold converted to outlines (YearNorth identity), always in one
// colour. COLOR, WIDTH and HEIGHT are filled in when it is drawn.
inline constexpr double markAspect = 3.6720;
inline constexpr const char *markSvg =
  "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"WIDTH\" height=\"HEIGHT\" viewBox=\"-6.0 -7.1 415.3 113.1\">"
  "<path fill=\"COLOR\" d=\""
  "M33.8 100.0V58.6L0.0 0.0H16.9L41.1 42.0L65.4 0.0H82.3L48.5 58.6V100.0Z M101.8 62.0V50.3H182.7L162.7 30.3L169.7"
  " 23.1L202.9 56.2L169.7 89.3L162.7 82.1L182.8 62.0Z M232.0 100.0V0.0H246.8L296.0 74.3V0.0H310.7V100.0H296.0L246"
  ".8 25.6V100.0Z M364.4 100.0V18.9L344.3 39.0L337.1 32.0L370.2 -1.1L403.3 32.0L396.1 39.0L376.1 19.0V100.0Z"
  "\"/></svg>";
inline constexpr const char *license = "GNU GPL 2.0 o successiva";
// Opened in the browser by the Buy Me a Coffee button. Nothing about the payment goes through the plugin.
inline constexpr const char *donateUrl = "https://buymeacoffee.com/yearnorth";
} // namespace matrix::about
