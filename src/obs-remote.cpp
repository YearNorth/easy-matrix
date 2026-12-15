// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#include "obs-remote.hpp"
#include "matrix-controller.hpp"
#include <obs-module.h>
// The only file that includes it: it defines a static proc handler of its own.
#include "obs-websocket-api.h"
#include <QByteArray>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QPointer>
#include <QThread>
#include <QTimer>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>

namespace matrix::remote {
namespace {
constexpr const char *kVendor = "EasyMatrix";
// The version of what the requests and the event carry: raised only when a request or a field
// changes meaning; new requests and fields keep it.
constexpr int kApi = 1;
// Longest wait for OBS's UI thread; then the answer is busy. Short enough for obs-websocket's
// pool to finish at OBS's exit, long enough for a TAKE while OBS loads a scene.
constexpr int kWaitMs = 2000;
// Events: at most one every so often, the last state of a burst of changes.
constexpr int kEventGapMs = 100;

QPointer<MatrixController> target;
obs_websocket_vendor vendor = nullptr;
std::atomic<bool> closing{false};
QPointer<QTimer> eventTimer;
QElapsedTimer lastEvent;
QByteArray lastEventState; // The same state is not sent twice.

// What a request answers: ok, the error code when not, and its own fields.
struct Reply {
  bool ok = true;
  const char *error = nullptr;
  QJsonObject data;
};
Reply fail(const char *error)
{
  Reply r;
  r.ok = false;
  r.error = error;
  return r;
}
// A request on its way to the UI thread. Shared, so a reply that comes after the wait has ended
// writes into memory still alive and nobody reads it.
struct Pending {
  std::mutex mutex;
  std::condition_variable done;
  bool finished = false;
  bool abandoned = false; // The wait ended first: the work must not run any more.
  Reply reply;
};
using Work = std::function<Reply(MatrixController *)>;
// Runs work on the controller's thread and waits for it: never longer than kWaitMs, and not at
// all once OBS is closing.
Reply onUiThread(Work work)
{
  if (closing)
    return fail("not-available");
  MatrixController *controller = target;
  if (!controller)
    return fail("not-available");
  if (QThread::currentThread() == controller->thread())
    return work(controller);
  auto pending = std::make_shared<Pending>();
  QPointer<MatrixController> guard = controller;
  const bool posted = QMetaObject::invokeMethod(
    controller,
    [pending, guard, work] {
      // The work runs holding the lock: the wait cannot end halfway through it.
      std::lock_guard<std::mutex> lock(pending->mutex);
      if (pending->abandoned)
        return; // Already answered busy or not-available: nothing may be done now.
      pending->reply = guard && !closing ? work(guard) : fail("not-available");
      pending->finished = true;
      pending->done.notify_all();
    },
    Qt::QueuedConnection);
  if (!posted)
    return fail("busy");
  std::unique_lock<std::mutex> lock(pending->mutex);
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(kWaitMs);
  // In short steps, so OBS closing ends the wait at once.
  while (!pending->finished && !closing && std::chrono::steady_clock::now() < deadline)
    pending->done.wait_for(lock, std::chrono::milliseconds(50));
  if (pending->finished)
    return pending->reply;
  // Under the lock, so the work has not started: it never will, as the answer says.
  pending->abandoned = true;
  return fail(closing ? "not-available" : "busy");
}

// ---- Reading a request's data (obs-websocket turns its JSON into obs_data) ----
bool has(obs_data_t *data, const char *name, obs_data_type type)
{
  obs_data_item_t *item = obs_data_item_byname(data, name);
  const bool found = item && obs_data_item_gettype(item) == type;
  obs_data_item_release(&item);
  return found;
}
QString stringOf(obs_data_t *data, const char *name)
{
  return QString::fromUtf8(obs_data_get_string(data, name));
}

// ---- Answering ----
void answer(obs_data_t *response, const Reply &reply)
{
  if (!reply.data.isEmpty()) {
    const QByteArray json = QJsonDocument(reply.data).toJson(QJsonDocument::Compact);
    obs_data_t *fields = obs_data_create_from_json(json.constData());
    if (fields) {
      obs_data_apply(response, fields);
      obs_data_release(fields);
    }
  }
  obs_data_set_bool(response, "ok", reply.ok);
  if (!reply.ok)
    obs_data_set_string(response, "error", reply.error);
}

// ---- The state ----
QJsonValue routeJson(const Assignment &route)
{
  // input: the matrix's row on air, empty when the output is black (from the panel or a preset).
  return QJsonObject{{"input", route.black ? QString() : route.sourceUuid}, {"black", route.black || route.sourceUuid.isEmpty()}};
}
// obs-websocket carries the answer and the event through obs_data, which has no null: a field
// with nothing in it is left out, never null.
void insertContent(QJsonObject &preset, const char *key, const PresetContent &content)
{
  if (content.isSet())
    preset.insert(QLatin1String(key), QJsonObject{{"id", content.id}, {"name", content.name}});
}
// The outputs the matrix shows (not the control room's screens), in the panel's order.
bool inMatrix(const MatrixController *c, const Output *o)
{
  return !c->isControlScreen(o->assignment.displayId);
}
QJsonObject stateOf(const MatrixController *c)
{
  QJsonArray outputs;
  for (const auto *o : c->outputs()) {
    if (!inMatrix(c, o))
      continue;
    const QString id = o->assignment.displayId;
    const auto *canvas = c->canvasOf(id);
    QJsonObject output{
      {"id", id},
      {"name", c->outputTitle(id)},
      {"running", o->rendering && (o->projector || o->streaming)},
      {"onAir", routeJson(o->assignment)},
      {"frozen", c->isFrozen(id)},
      {"canvas", canvas ? canvas->id : QString()},
    };
    if (o->pending) // Only when something is prepared for it.
      output.insert("next", routeJson(o->preview));
    outputs.append(output);
  }
  QJsonArray inputs;
  inputs.append(QJsonObject{{"id", programRoute()}, {"name", QStringLiteral("Follow Program")}, {"kind", "program"}});
  for (const auto &i : c->inputs())
    inputs.append(QJsonObject{{"id", i.uuid}, {"name", i.name}, {"kind", i.wide ? "wide" : i.scene ? "scene" : "source"}});
  QJsonArray presets;
  for (const auto &p : c->presets()) {
    QJsonObject preset{
      {"id", p.id},
      {"name", p.name},
      {"active", c->isPresetActive(p.name)},
      {"prepared", c->isPresetPrepared(p.name)},
    };
    for (auto kind : suiteContents)
      insertContent(preset, contentKey(kind), p.content(kind));
    presets.append(preset);
  }
  const bool column = c->programColumn();
  return QJsonObject{
    {"api", kApi},
    {"mode", c->takeMode() ? "preview" : "direct"},
    {"pendingTake", c->takeMode() && c->hasPendingTake()},
    {"transition", c->transitionName()},
    {"outputs", outputs},
    {"inputs", inputs},
    {"presets", presets},
    {"program", QJsonObject{{"column", column},
                            {"scene", column ? c->programScene() : QString()},
                            {"next", column ? c->programNext() : QString()}}},
  };
}
QByteArray stateText(const MatrixController *c)
{
  return QJsonDocument(stateOf(c)).toJson(QJsonDocument::Compact);
}
// A preset's name from its stable id; empty when there is none.
QString presetName(const MatrixController *c, const QString &id)
{
  const auto *p = c->model().presetById(id);
  return p ? p->name : QString();
}
// An output of the matrix by its id.
const Output *matrixOutput(const MatrixController *c, const QString &id)
{
  const auto *o = id.isEmpty() ? nullptr : c->output(id);
  return o && inMatrix(c, o) ? o : nullptr;
}

// ---- The requests ----
void getVersion(obs_data_t *, obs_data_t *response, void *)
{
  Reply r;
  r.data = QJsonObject{{"api", kApi}, {"version", QStringLiteral(EASY_MATRIX_VERSION)}};
  answer(response, r);
}
void getState(obs_data_t *, obs_data_t *response, void *)
{
  answer(response, onUiThread([](MatrixController *c) {
    Reply r;
    r.data = stateOf(c);
    return r;
  }));
}
void prepare(obs_data_t *request, obs_data_t *response, void *)
{
  // As the panel's "load in Preview": Preview on, the preset prepared, nothing on air.
  if (!has(request, "id", OBS_DATA_STRING) || stringOf(request, "id").isEmpty())
    return answer(response, fail("invalid-data"));
  const QString id = stringOf(request, "id");
  answer(response, onUiThread([id](MatrixController *c) {
    const QString name = presetName(c, id);
    if (name.isEmpty())
      return fail("unknown-id");
    c->setTakeMode(true);
    c->recallPreset(name);
    return Reply();
  }));
}
void take(obs_data_t *request, obs_data_t *response, void *)
{
  // Without an id: the panel's TAKE. With one: that preset on air, as its click in Diretta, or
  // prepared and taken in Preview.
  if (has(request, "id", OBS_DATA_STRING) && stringOf(request, "id").isEmpty())
    return answer(response, fail("invalid-data"));
  const QString id = has(request, "id", OBS_DATA_STRING) ? stringOf(request, "id") : QString();
  answer(response, onUiThread([id](MatrixController *c) {
    if (!id.isEmpty()) {
      const QString name = presetName(c, id);
      if (name.isEmpty())
        return fail("unknown-id");
      c->recallPreset(name);
      if (c->takeMode())
        c->take();
      return Reply();
    }
    if (!c->takeMode() || !c->hasPendingTake())
      return fail("not-available"); // Diretta, or nothing prepared.
    c->take();
    return Reply();
  }));
}
void discard(obs_data_t *, obs_data_t *response, void *)
{
  answer(response, onUiThread([](MatrixController *c) {
    c->discardPending(); // Nothing prepared: nothing to do.
    return Reply();
  }));
}
void recallPreset(obs_data_t *request, obs_data_t *response, void *)
{
  // The click on a preset: on air in Diretta, prepared in Preview.
  if (!has(request, "id", OBS_DATA_STRING) || stringOf(request, "id").isEmpty())
    return answer(response, fail("invalid-data"));
  const QString id = stringOf(request, "id");
  answer(response, onUiThread([id](MatrixController *c) {
    const QString name = presetName(c, id);
    if (name.isEmpty())
      return fail("unknown-id");
    c->recallPreset(name);
    return Reply();
  }));
}
void route(obs_data_t *request, obs_data_t *response, void *)
{
  // The click on a crosspoint of an input: "program" is Follow Program. Not the Black row.
  if (!has(request, "output", OBS_DATA_STRING) || !has(request, "input", OBS_DATA_STRING) ||
      stringOf(request, "output").isEmpty() || stringOf(request, "input").isEmpty())
    return answer(response, fail("invalid-data"));
  const QString output = stringOf(request, "output");
  const QString input = stringOf(request, "input");
  answer(response, onUiThread([output, input](MatrixController *c) {
    if (!matrixOutput(c, output) || !c->sourceAvailable(input))
      return fail("unknown-id");
    c->route(output, input);
    return Reply();
  }));
}
void routeProgram(obs_data_t *request, obs_data_t *response, void *)
{
  // The click in the PGM column: an OBS scene on Program, or prepared for the TAKE.
  if (!has(request, "scene", OBS_DATA_STRING) || stringOf(request, "scene").isEmpty())
    return answer(response, fail("invalid-data"));
  const QString scene = stringOf(request, "scene");
  answer(response, onUiThread([scene](MatrixController *c) {
    if (!c->programColumn())
      return fail("not-available"); // The PGM column is off.
    if (!c->isProgramScene(scene))
      return fail("unknown-id");
    c->routeProgram(scene);
    return Reply();
  }));
}
void setMode(obs_data_t *request, obs_data_t *response, void *)
{
  const QString mode = has(request, "mode", OBS_DATA_STRING) ? stringOf(request, "mode") : QString();
  if (mode != QStringLiteral("direct") && mode != QStringLiteral("preview"))
    return answer(response, fail("invalid-data"));
  answer(response, onUiThread([mode](MatrixController *c) {
    c->setTakeMode(mode == QStringLiteral("preview")); // Already so: nothing to do.
    return Reply();
  }));
}
void setFreeze(obs_data_t *request, obs_data_t *response, void *)
{
  if (!has(request, "output", OBS_DATA_STRING) || !has(request, "frozen", OBS_DATA_BOOLEAN) ||
      stringOf(request, "output").isEmpty())
    return answer(response, fail("invalid-data"));
  const QString output = stringOf(request, "output");
  const bool frozen = obs_data_get_bool(request, "frozen");
  answer(response, onUiThread([output, frozen](MatrixController *c) {
    if (!matrixOutput(c, output))
      return fail("unknown-id");
    if (frozen && !c->isFrozen(output) && !c->canFreeze(output))
      return fail("not-available"); // Not running: no picture to hold.
    c->setFrozen(output, frozen);
    return Reply();
  }));
}

struct Request {
  const char *name;
  obs_websocket_request_callback_function callback;
};
const Request requests[] = {
  {"GetVersion", getVersion}, {"GetState", getState}, {"Prepare", prepare}, {"Take", take},
  {"Discard", discard}, {"RecallPreset", recallPreset}, {"Route", route}, {"RouteProgram", routeProgram},
  {"SetMode", setMode}, {"SetFreeze", setFreeze},
};

// ---- The event ----
void sendEvent()
{
  if (closing || !vendor || !target)
    return;
  const QByteArray state = stateText(target);
  if (state == lastEventState)
    return;
  lastEventState = state;
  lastEvent.restart();
  obs_data_t *data = obs_data_create_from_json(state.constData());
  if (!data)
    return;
  obs_websocket_vendor_emit_event(vendor, "StateChanged", data);
  obs_data_release(data);
}
// A change: the event goes at once, or, after one sent less than kEventGapMs ago, with the
// state as it is at the end of the gap.
void scheduleEvent()
{
  if (closing || !vendor || !eventTimer || eventTimer->isActive())
    return;
  const qint64 since = lastEvent.isValid() ? lastEvent.elapsed() : kEventGapMs;
  eventTimer->start(int(std::max<qint64>(0, kEventGapMs - since)));
}
} // namespace

void install(MatrixController *controller)
{
  target = controller;
  closing = false;
  eventTimer = new QTimer(controller);
  eventTimer->setSingleShot(true);
  QObject::connect(eventTimer, &QTimer::timeout, controller, &sendEvent);
  // Routes, TAKE, freeze, mode, presets and their marks, outputs and inputs added or renamed.
  for (auto signal : {&MatrixController::routesChanged, &MatrixController::presetsChanged,
                      &MatrixController::topologyChanged, &MatrixController::sourcesChanged,
                      &MatrixController::viewChanged})
    QObject::connect(controller, signal, controller, &scheduleEvent);
}
void registerVendor()
{
  if (vendor || !target)
    return;
  const unsigned int api = obs_websocket_get_api_version();
  if (api == 0) {
    blog(LOG_INFO, "[EasyMatrix] obs-websocket not available: no remote commands");
    return;
  }
  vendor = obs_websocket_register_vendor(kVendor);
  if (!vendor) {
    blog(LOG_WARNING, "[EasyMatrix] obs-websocket did not register the vendor '%s'", kVendor);
    return;
  }
  int count = 0;
  for (const auto &r : requests)
    if (obs_websocket_vendor_register_request(vendor, r.name, r.callback, nullptr))
      ++count;
    else
      blog(LOG_WARNING, "[EasyMatrix] obs-websocket did not register the request '%s'", r.name);
  blog(LOG_INFO, "[EasyMatrix] remote commands on obs-websocket (API %u): vendor '%s', %d requests", api, kVendor, count);
}
void shutdown(bool unregister)
{
  closing = true;
  if (eventTimer)
    eventTimer->stop();
  if (vendor && unregister)
    for (const auto &r : requests)
      obs_websocket_vendor_unregister_request(vendor, r.name);
  // obs-websocket keeps the vendor itself (it has no call to remove it); nothing reaches it any more.
  if (unregister)
    vendor = nullptr;
  target = nullptr;
}
} // namespace matrix::remote
