// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#include "about.hpp"
#include "matrix-controller.hpp"
#include "matrix-dock.hpp"
#include "obs-remote.hpp"
#include "obs-suite-link.hpp"
#include "obs-video-engine.hpp"
#include "text.hpp"
#include <QJsonDocument>
#include <QPointer>
#include <obs-frontend-api.h>
#include <obs-module.h>

OBS_DECLARE_MODULE()
MODULE_EXPORT const char *obs_module_name(void) { return "EasyMatrix"; }
MODULE_EXPORT const char *obs_module_description(void) { return "EasyMatrix by YearNorth: independent video routing and output mapping for OBS."; }
MODULE_EXPORT const char *obs_module_author(void) { return matrix::about::brand; }

namespace {
constexpr const char *dockId = "easy-matrix.dock";
QPointer<matrix::MatrixController> controller;
QPointer<matrix::MatrixDock> dock;
bool registered = false;
// What was read from the collection, so that a configuration this version cannot read is
// written back instead of being replaced by an empty one.
matrix::CollectionStore store;
void saveLoad(obs_data_t *data, bool saving, void *)
{
  if (!controller)
    return;
  using matrix::CollectionStore;
  if (saving) {
    const auto texts = store.save(controller->configuration());
    obs_data_set_string(data, CollectionStore::key, texts.saved.constData());
    if (texts.preserved.isEmpty())
      obs_data_erase(data, CollectionStore::preservedKey);
    else
      obs_data_set_string(data, CollectionStore::preservedKey, texts.preserved.constData());
    return;
  }
  const auto config = store.load(QByteArray(obs_data_get_string(data, CollectionStore::key)),
                                 QByteArray(obs_data_get_string(data, CollectionStore::preservedKey)));
  if (store.status() == matrix::ConfigStatus::Unsupported)
    blog(LOG_WARNING, "[EasyMatrix] The collection was saved by a newer EasyMatrix: it is kept as it is until something changes");
  else if (store.status() == matrix::ConfigStatus::Malformed)
    blog(LOG_WARNING, "[EasyMatrix] The saved configuration is not readable: it is kept aside in %s", CollectionStore::preservedKey);
  controller->load(config);
  if (store.status() == matrix::ConfigStatus::Unsupported || store.status() == matrix::ConfigStatus::Malformed)
    Q_EMIT controller->message(matrix::text("Config.Unreadable"));
}
void event(obs_frontend_event type, void *)
{
  if (!controller)
    return;
  if (type != OBS_FRONTEND_EVENT_EXIT) {
    matrix::handleFrontendEvent(*controller, type);
    return;
  }
  // Remote requests first, while obs-websocket is still loaded: none may reach a controller going away.
  matrix::remote::shutdown(true);
  // All graphics callbacks and source references must die before libobs.
  controller->shutdown();
  obs_frontend_remove_save_callback(saveLoad, nullptr);
  obs_frontend_remove_event_callback(event, nullptr);
  registered = false;
}
} // namespace
bool obs_module_load(void)
{
  // The panel speaks the language chosen in OBS; a language EasyMatrix lacks falls back to English.
  matrix::setLanguage(QString::fromUtf8(obs_get_locale()));
  controller = new matrix::MatrixController(new matrix::ObsVideoEngine);
  // QuickOverlay's titles and TimeManager's timers in the presets, when those plugins are there.
  controller->setSuiteLink(new matrix::ObsSuiteLink);
  // Remote controls through obs-websocket: the vendor is registered in obs_module_post_load().
  matrix::remote::install(controller);
  // The show is saved with the OBS scene collection.
  QObject::connect(controller, &matrix::MatrixController::configurationEdited, [] { store.markChanged(); });
  QObject::connect(controller, &matrix::MatrixController::configurationChanged, [] { obs_frontend_save(); });
  QObject::connect(controller, &matrix::MatrixController::message, [](const QString &text) {
    blog(LOG_INFO, "[EasyMatrix] %s", qUtf8Printable(text));
  });
  char *mappingStore = obs_module_config_path("mappings.json");
  if (mappingStore) {
    controller->setMappingStore(QString::fromUtf8(mappingStore));
    bfree(mappingStore);
  }
  dock = new matrix::MatrixDock(controller);
  if (!obs_frontend_add_dock_by_id(dockId, "EasyMatrix", dock)) {
    delete dock;
    delete controller;
    blog(LOG_ERROR, "[EasyMatrix] Could not register dock");
    return false;
  }
  obs_frontend_add_save_callback(saveLoad, nullptr);
  obs_frontend_add_event_callback(event, nullptr);
  registered = true;
  blog(LOG_INFO, "[EasyMatrix] " EASY_MATRIX_VERSION " loaded, texts in %s", qUtf8Printable(matrix::language()));
  return true;
}
void obs_module_post_load(void)
{
  matrix::remote::registerVendor();
}
void obs_module_unload(void)
{
  matrix::remote::shutdown(false);
  if (registered) {
    obs_frontend_remove_save_callback(saveLoad, nullptr);
    obs_frontend_remove_event_callback(event, nullptr);
    obs_frontend_remove_dock(dockId);
    registered = false;
  }
  if (controller)
    controller->shutdown();
  delete dock;
  delete controller;
}
