// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Giordano Fiacchini
#include "matrix-config.hpp"
#include <QCoreApplication>
#include <QJsonDocument>
#include <cmath>
#include <iostream>
#include <random>
#include <stdexcept>

int main(int argc, char **argv)
{
  QCoreApplication app(argc, argv);
  std::mt19937 random(0xEA510);
  using namespace matrix;
  try {
    for (int i = 0; i < 20000; ++i) {
      QByteArray bytes;
      if (i % 2) {
        const int length = int(random() % 256);
        for (int j = 0; j < length; ++j)
          bytes.append(char(random() % 256));
      } else {
        const QJsonArray rect{int(random()), int(random()), int(random()), int(random())};
        const QJsonObject entry{{"displayId", "window:1"}, {"area", rect}, {"crop", rect},
                               {"windowWidth", int(random())}, {"windowHeight", int(random())}};
        QJsonObject object{{"version", int(random() % 4)}, {"mappings", QJsonArray{entry}},
                           {"routes", i % 3 ? QJsonValue(QJsonArray{entry}) : QJsonValue("bad")}};
        bytes = QJsonDocument(object).toJson(QJsonDocument::Compact);
      }
      CollectionStore store;
      auto config = store.load(bytes, {});
      if (store.status() == ConfigStatus::Malformed || store.status() == ConfigStatus::Unsupported) {
        if (store.save(config).saved != bytes)
          throw std::runtime_error("Unreadable bytes were changed before any edit");
        store.markChanged();
        if (store.save(config).preserved != bytes)
          throw std::runtime_error("Unreadable bytes were lost after an edit");
      }
      const auto json = config.toJson();
      if (Configuration::fromJson(json).toJson() != json)
        throw std::runtime_error("Sanitized configuration did not round-trip");
      OutputMapping mapping;
      mapping.fit = QStringList{"fit", "fill", "stretch", "native"}[random() % 4];
      const int sw = int(random() % 16385), sh = int(random() % 16385);
      const int tw = int(random() % 16385), th = int(random() % 16385);
      mapping.area = QRect(int(random() % 20000), int(random() % 20000), int(random() % 20000), int(random() % 20000));
      mapping.crop = QRect(int(random() % 20000), int(random() % 20000), int(random() % 20000), int(random() % 20000));
      const auto view = computeView(mapping, sw, sh, tw, th);
      if (view.valid && (view.width <= 0 || view.height <= 0 || view.x < 0 || view.y < 0 ||
          view.x + view.width > tw || view.y + view.height > th ||
          !std::isfinite(view.left) || !std::isfinite(view.right) || view.left < 0 || view.right > sw ||
          !std::isfinite(view.top) || !std::isfinite(view.bottom) || view.top < 0 || view.bottom > sh))
        throw std::runtime_error("Mapped view escaped source or target bounds");
    }
    std::cout << "20000 deterministic malformed-data cases and 20000 mapping geometries passed\n";
    return 0;
  } catch (const std::exception &error) {
    std::cerr << "FAIL: " << error.what() << '\n';
    return 1;
  }
}
