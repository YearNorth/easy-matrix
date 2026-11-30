// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#include "about.hpp"
#include "text.hpp"

#include <QDesktopServices>
#include <QDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

namespace matrix::about {

namespace {
// The Y→N↑ mark: Manrope SemiBold converted to outlines (YearNorth identity), always in one
// colour. COLOR, WIDTH and HEIGHT are filled in when it is drawn.
constexpr double markAspect = 3.6720;
constexpr const char *markSvg =
  "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"WIDTH\" height=\"HEIGHT\" viewBox=\"-6.0 -7.1 415.3 113.1\">"
  "<path fill=\"COLOR\" d=\""
  "M33.8 100.0V58.6L0.0 0.0H16.9L41.1 42.0L65.4 0.0H82.3L48.5 58.6V100.0Z M101.8 62.0V50.3H182.7L162.7 30.3L169.7"
  " 23.1L202.9 56.2L169.7 89.3L162.7 82.1L182.8 62.0Z M232.0 100.0V0.0H246.8L296.0 74.3V0.0H310.7V100.0H296.0L246"
  ".8 25.6V100.0Z M364.4 100.0V18.9L344.3 39.0L337.1 32.0L370.2 -1.1L403.3 32.0L396.1 39.0L376.1 19.0V100.0Z"
  "\"/></svg>";
constexpr const char *textColor = "#e9eaf0";

// The dialog's own rules, after the panel's: the same in every plugin.
constexpr const char *dialogStyle = R"(
#aboutDialog { background: #23242b; color: #e9eaf0; }
#aboutDialog QLabel { color: #e9eaf0; background: transparent; }
#aboutDialog QLabel a { color: #e9eaf0; }
#aboutTitle { font-size: 15px; font-weight: 700; }
#aboutAuthor, #aboutBrand { font-weight: 600; }
#aboutNotice { color: #a0a3b4; font-size: 11px; }
#aboutDialog #donate { background: #4c7fe0; border-color: #4c7fe0; color: white; font-weight: 600; padding: 4px 12px; }
#aboutDialog #donate:hover { background: #5d8dea; }
)";

QString link(const QString &url, const QString &label)
{
  return QStringLiteral("<a href=\"%1\" style=\"color:%2\">%3</a>").arg(url, QString::fromLatin1(textColor), label);
}

QLabel *paragraph(const QString &content)
{
  auto *label = new QLabel(content);
  label->setWordWrap(true);
  label->setTextFormat(Qt::RichText);
  label->setOpenExternalLinks(true);
  return label;
}

QPushButton *urlButton(const QString &label, const QString &url, const QString &tip, QWidget *parent)
{
  auto *button = new QPushButton(label);
  button->setProperty("url", url);
  button->setToolTip(tip);
  QObject::connect(button, &QPushButton::clicked, parent, [url] { QDesktopServices::openUrl(QUrl(url)); });
  return button;
}
} // namespace

QDialog *createDialog(QWidget *parent, const Product &product)
{
  auto *dialog = new QDialog(parent);
  dialog->setObjectName("aboutDialog");
  dialog->setWindowTitle(text("About.Title").arg(product.name));
  dialog->setStyleSheet(product.styleSheet + QString::fromLatin1(dialogStyle));
  auto *layout = new QVBoxLayout(dialog);
  layout->setContentsMargins(16, 14, 16, 12);
  layout->setSpacing(6);

  auto *title = new QLabel(QStringLiteral("%1 %2").arg(product.name, product.version));
  title->setObjectName("aboutTitle");
  layout->addWidget(title);

  // <Product> by YearNorth: the mark drawn small, in the text colour, then the name and the site.
  auto *brandRow = new QHBoxLayout;
  brandRow->setSpacing(8);
  constexpr int markHeight = 12;
  const int markWidth = qRound(markHeight * markAspect);
  const QByteArray svg = QByteArray(markSvg)
               .replace("COLOR", textColor)
               .replace("WIDTH", QByteArray::number(markWidth * 2))
               .replace("HEIGHT", QByteArray::number(markHeight * 2));
  QPixmap markPixmap;
  if (markPixmap.loadFromData(svg, "SVG")) { // Without Qt's SVG plugin only the words remain.
    markPixmap.setDevicePixelRatio(2.0);
    auto *mark = new QLabel;
    mark->setObjectName("aboutMark");
    mark->setPixmap(markPixmap);
    mark->setAccessibleName(QStringLiteral("Y→N↑"));
    brandRow->addWidget(mark);
  }
  auto *brandLabel = new QLabel(QStringLiteral("by ") +
              link(QString::fromUtf8(website), QString::fromUtf8(brand)));
  brandLabel->setObjectName("aboutBrand");
  brandLabel->setTextFormat(Qt::RichText);
  brandLabel->setOpenExternalLinks(true);
  brandLabel->setToolTip(QString::fromUtf8(website));
  brandRow->addWidget(brandLabel);
  brandRow->addStretch();
  layout->addLayout(brandRow);

  auto *authorLabel = new QLabel(text("About.Author").arg(QString::fromUtf8(author)));
  authorLabel->setObjectName("aboutAuthor");
  layout->addWidget(authorLabel);

  auto *what = new QLabel(text("About.What"));
  what->setWordWrap(true);
  layout->addWidget(what);

  QString version = text("About.Version").arg(product.version, product.testedObs);
  if (!product.runningObs.isEmpty() && !product.runningObs.startsWith(product.testedObs))
    version += text("About.Running").arg(product.runningObs);
  auto *notice = new QLabel(text("About.Legal").arg(QString::fromUtf8(copyright)) + QChar('\n') + version);
  notice->setObjectName("aboutNotice");
  notice->setTextInteractionFlags(Qt::TextSelectableByMouse);
  layout->addWidget(notice);
  layout->addSpacing(6);

  const QString sourceLabel = QString(product.sourceUrl).remove(QStringLiteral("https://"));
  layout->addWidget(paragraph(text("About.Distribution").arg(product.name, link(product.sourceUrl, sourceLabel))));
  layout->addWidget(paragraph(text("About.Support")));
  layout->addSpacing(4);

  auto *buttons = new QHBoxLayout;
  buttons->setSpacing(6);
  auto *donate = urlButton(text("About.Donate"), QString::fromUtf8(donateUrl),
         text("About.Donate.Tip").arg(QString::fromUtf8(donateUrl)), dialog);
  donate->setObjectName("donate");
  const QString pageUrl = text("About.Page.Url");
  auto *page = urlButton(text("About.Page"), pageUrl, text("About.Page.Tip").arg(pageUrl), dialog);
  page->setObjectName("productPage");
  auto *close = new QPushButton(text("About.Close"));
  close->setObjectName("aboutClose");
  close->setDefault(true);
  QObject::connect(close, &QPushButton::clicked, dialog, &QDialog::accept);
  buttons->addWidget(donate);
  buttons->addWidget(page);
  buttons->addStretch();
  buttons->addWidget(close);
  layout->addLayout(buttons);

  dialog->setMinimumWidth(360);
  return dialog;
}

} // namespace matrix::about
