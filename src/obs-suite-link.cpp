// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#include "obs-suite-link.hpp"
#include <QMetaObject>
#include <obs.h>

namespace matrix {
namespace {
const char *prefix(SuiteContent kind)
{
  switch (kind) {
  case SuiteContent::Title:
    return "quick_overlay";
  case SuiteContent::Timer:
    return "time_manager";
  case SuiteContent::Cue:
    return "cue_player";
  }
  return "";
}
QByteArray name(SuiteContent kind, const char *call) { return QByteArray(prefix(kind)) + '_' + call; }
} // namespace

ObsSuiteLink::ObsSuiteLink(QObject *parent) : SuiteLink(parent)
{
  for (auto kind : suiteContents)
    present(kind);
}
ObsSuiteLink::~ObsSuiteLink()
{
  for (auto kind : suiteContents)
    if (listening_[size_t(kind)])
      signal_handler_disconnect(obs_get_signal_handler(), name(kind, "changed").constData(), signalled, this);
}
void ObsSuiteLink::signalled(void *data, calldata_t *)
{
  // From the plugin's own thread: the panel hears of it on its own.
  auto *self = static_cast<ObsSuiteLink *>(data);
  QMetaObject::invokeMethod(self, [self] { Q_EMIT self->changed(); }, Qt::QueuedConnection);
}
bool ObsSuiteLink::present(SuiteContent kind)
{
  calldata_t call = {};
  const bool answered = proc_handler_call(obs_get_proc_handler(), name(kind, "api").constData(), &call);
  const bool speaks = answered && calldata_int(&call, "version") >= 1;
  calldata_free(&call);
  // A plugin loaded after EasyMatrix declares its signal later: listen once it is there.
  if (speaks && !listening_[size_t(kind)]) {
    signal_handler_connect(obs_get_signal_handler(), name(kind, "changed").constData(), signalled, this);
    listening_[size_t(kind)] = true;
  }
  return speaks;
}
SuiteState ObsSuiteLink::state(SuiteContent kind)
{
  if (!present(kind))
    return {};
  calldata_t call = {};
  QByteArray json;
  if (proc_handler_call(obs_get_proc_handler(), name(kind, "state").constData(), &call))
    json = QByteArray(calldata_string(&call, "json"));
  calldata_free(&call);
  return suiteStateFromJson(kind, json);
}
bool ObsSuiteLink::prepare(SuiteContent kind, const QString &id)
{
  if (!present(kind))
    return false;
  calldata_t call = {};
  calldata_set_string(&call, "id", id.toUtf8().constData());
  const bool ok = proc_handler_call(obs_get_proc_handler(), name(kind, "prepare").constData(), &call) && calldata_bool(&call, "ok");
  calldata_free(&call);
  return ok;
}
bool ObsSuiteLink::take(SuiteContent kind, const QString &id)
{
  if (!present(kind) || id.isEmpty()) // Never the plugin's own TAKE: only what the preset names.
    return false;
  calldata_t call = {};
  calldata_set_string(&call, "id", id.toUtf8().constData());
  const bool ok = proc_handler_call(obs_get_proc_handler(), name(kind, "take").constData(), &call) && calldata_bool(&call, "ok");
  calldata_free(&call);
  return ok;
}
} // namespace matrix
