// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#include "routing-model.hpp"
#include <algorithm>

namespace matrix {
RoutingModel::RoutingModel(Factory make) : factory_(std::move(make)) {}
std::unique_ptr<RouteState> RoutingModel::make() const
{
  return factory_ ? factory_() : std::make_unique<RouteState>();
}
RouteState *RoutingModel::find(const QString &displayId) const
{
  for (const auto &o : outputs_)
    if (o->assignment.displayId == displayId)
      return o.get();
  return nullptr;
}
RouteState &RoutingModel::add(const QString &displayId, const QString &displayName)
{
  auto next = make();
  next->assignment.displayId = displayId;
  next->assignment.displayName = displayName;
  outputs_.push_back(std::move(next));
  return *outputs_.back();
}
void RoutingModel::remove(const QString &displayId)
{
  outputs_.erase(std::remove_if(outputs_.begin(), outputs_.end(),
    [&](const std::unique_ptr<RouteState> &o) { return o->assignment.displayId == displayId; }), outputs_.end());
  for (auto &preset : presets_)
    preset.routes.erase(std::remove_if(preset.routes.begin(), preset.routes.end(),
      [&](const Assignment &route) { return route.displayId == displayId; }), preset.routes.end());
}
void RoutingModel::setInputs(const QVector<Input> &inputs)
{
  inputs_ = inputs;
  for (auto &o : outputs_)
    for (const auto &i : inputs_)
      if (i.uuid == o->assignment.sourceUuid)
        o->assignment.sourceName = i.name;
}
bool RoutingModel::inputAvailable(const QString &uuid) const
{
  return uuid == programRoute() ||
    std::any_of(inputs_.begin(), inputs_.end(), [&](const Input &i) { return i.uuid == uuid; });
}
void RoutingModel::setPending(RouteState &o, const Assignment &next)
{
  Assignment prepared = next;
  prepared.displayId = o.assignment.displayId;
  prepared.displayName = o.assignment.displayName;
  o.pending = !sameRoute(prepared, o.assignment);
  o.preview = o.pending ? prepared : Assignment();
}
RoutingModel::RouteResult RoutingModel::route(const QString &displayId, const QString &uuid)
{
  auto *o = find(displayId);
  if (!o)
    return RouteResult::Ignored;
  Assignment next = takeMode_ ? RoutingModel::next(*o) : o->assignment;
  if (uuid.isEmpty()) {
    selectSource(next, QString(), QString());
  } else if (uuid == programRoute()) {
    selectSource(next, uuid, QStringLiteral("Follow Program"));
  } else {
    const auto i = std::find_if(inputs_.begin(), inputs_.end(), [&](const Input &i) { return i.uuid == uuid; });
    if (i == inputs_.end())
      return RouteResult::Ignored;
    selectSource(next, i->uuid, i->name);
  }
  if (takeMode_) {
    setPending(*o, next);
    return RouteResult::Prepared;
  }
  o->assignment = next;
  return RouteResult::OnAir;
}
bool RoutingModel::toggleBlack(const QString &displayId)
{
  auto *o = find(displayId);
  if (!o)
    return false;
  o->assignment.black = !o->assignment.black;
  return true;
}
bool RoutingModel::setTakeMode(bool enabled)
{
  if (enabled == takeMode_)
    return false;
  takeMode_ = enabled;
  for (auto &o : outputs_) {
    o->pending = false;
    o->preview = Assignment();
  }
  return true;
}
bool RoutingModel::hasPending() const
{
  return std::any_of(outputs_.begin(), outputs_.end(), [](const std::unique_ptr<RouteState> &o) { return o->pending; });
}
QStringList RoutingModel::take()
{
  QStringList moved;
  if (!takeMode_)
    return moved;
  for (auto &o : outputs_) {
    if (!o->pending)
      continue;
    const Assignment next = o->preview;
    o->pending = false;
    o->preview = Assignment();
    o->assignment.sourceUuid = next.sourceUuid;
    o->assignment.sourceName = next.sourceName;
    o->assignment.black = next.black;
    moved.append(o->assignment.displayId);
  }
  return moved;
}
bool RoutingModel::discard()
{
  bool any = false;
  for (auto &o : outputs_) {
    any = any || o->pending;
    o->pending = false;
    o->preview = Assignment();
  }
  return any;
}
RoutingModel::TransitionChange RoutingModel::setTransition(const QString &name, int durationMs)
{
  const int duration = std::clamp(durationMs, minTransitionMs, maxTransitionMs);
  if (name == transitionName_ && duration == transitionDuration_)
    return TransitionChange::None;
  const bool sameKind = name == transitionName_;
  transitionName_ = name;
  transitionDuration_ = duration;
  return sameKind ? TransitionChange::Duration : TransitionChange::Kind;
}
static const Assignment *presetRoute(const Preset &preset, const QString &id)
{
  const auto r = std::find_if(preset.routes.begin(), preset.routes.end(),
    [&](const Assignment &route) { return route.displayId == id; });
  return r == preset.routes.end() ? nullptr : &*r;
}
bool RoutingModel::savePreset(const QString &name)
{
  const auto trimmed = name.trimmed();
  if (trimmed.isEmpty())
    return false;
  Preset next{trimmed, {}, {}, {}, {}, {}};
  for (const auto &o : outputs_)
    next.routes.append(RoutingModel::next(*o));
  const auto p = std::find_if(presets_.begin(), presets_.end(), [&](const Preset &p) { return p.name == trimmed; });
  // Saved over: the same preset, the same id.
  next.id = p == presets_.end() || p->id.isEmpty() ? presetIdFor(trimmed) : p->id;
  if (p == presets_.end())
    presets_.append(next);
  else
    *p = next;
  return true;
}
QStringList RoutingModel::recallPreset(const QString &name, bool *found)
{
  QStringList created;
  const auto p = std::find_if(presets_.begin(), presets_.end(), [&](const Preset &p) { return p.name == name; });
  if (found)
    *found = p != presets_.end();
  if (p == presets_.end())
    return created;
  const Preset preset = *p;
  for (const auto &assignment : preset.routes) {
    if (find(assignment.displayId))
      continue;
    auto &o = add(assignment.displayId, assignment.displayName);
    o.assignment.black = true;
    created.append(assignment.displayId);
  }
  // A preset is a complete routing snapshot. Unlisted outputs go black.
  for (auto &o : outputs_) {
    Assignment next;
    next.displayId = o->assignment.displayId;
    next.displayName = o->assignment.displayName;
    next.black = true;
    if (const auto *route = presetRoute(preset, next.displayId)) {
      next.sourceUuid = route->sourceUuid;
      next.sourceName = route->sourceName;
      next.black = route->black;
      // Names may have changed since the preset was saved; the UUID is what counts.
      for (const auto &i : inputs_)
        if (i.uuid == route->sourceUuid)
          next.sourceName = i.name;
    }
    if (takeMode_)
      setPending(*o, next);
    else
      o->assignment = next;
  }
  return created;
}
bool RoutingModel::setPresetProgram(const QString &name, const Assignment &program)
{
  const auto p = std::find_if(presets_.begin(), presets_.end(), [&](const Preset &p) { return p.name == name; });
  if (p == presets_.end())
    return false;
  p->program = program;
  return true;
}
bool RoutingModel::setPresetContent(const QString &name, const PresetContent &title, const PresetContent &timer)
{
  const auto p = std::find_if(presets_.begin(), presets_.end(), [&](const Preset &p) { return p.name == name; });
  if (p == presets_.end())
    return false;
  p->title = title;
  p->timer = timer;
  return true;
}
const Preset *RoutingModel::presetById(const QString &id) const
{
  if (id.isEmpty())
    return nullptr;
  const auto p = std::find_if(presets_.begin(), presets_.end(), [&](const Preset &p) { return p.id == id; });
  return p == presets_.end() ? nullptr : &*p;
}
const Preset *RoutingModel::preset(const QString &name) const
{
  const auto p = std::find_if(presets_.begin(), presets_.end(), [&](const Preset &p) { return p.name == name; });
  return p == presets_.end() ? nullptr : &*p;
}
bool RoutingModel::deletePreset(const QString &name)
{
  const auto before = presets_.size();
  presets_.erase(std::remove_if(presets_.begin(), presets_.end(), [&](const Preset &p) { return p.name == name; }), presets_.end());
  return presets_.size() != before;
}
bool RoutingModel::isPresetActive(const QString &name) const
{
  const auto preset = std::find_if(presets_.begin(), presets_.end(), [&](const Preset &p) { return p.name == name; });
  if (preset == presets_.end())
    return false;
  const auto effective = [](const Assignment &route) { return route.black ? QString() : route.sourceUuid; };
  return std::all_of(outputs_.begin(), outputs_.end(), [&](const std::unique_ptr<RouteState> &o) {
    const auto *route = presetRoute(*preset, o->assignment.displayId);
    return effective(o->assignment) == (route ? effective(*route) : QString());
  });
}
bool RoutingModel::isPresetPrepared(const QString &name) const
{
  if (!takeMode_ || !hasPending())
    return false;
  const auto preset = std::find_if(presets_.begin(), presets_.end(), [&](const Preset &p) { return p.name == name; });
  if (preset == presets_.end())
    return false;
  return std::all_of(outputs_.begin(), outputs_.end(), [&](const std::unique_ptr<RouteState> &o) {
    const auto *route = presetRoute(*preset, o->assignment.displayId);
    Assignment black;
    black.black = true;
    return sameRoute(RoutingModel::next(*o), route ? *route : black);
  });
}
bool RoutingModel::setViewMode(const QString &mode)
{
  if (mode == viewMode_)
    return false;
  viewMode_ = mode;
  return true;
}
bool RoutingModel::setPresetLayout(const QString &layout)
{
  if (layout == presetLayout_)
    return false;
  presetLayout_ = layout;
  return true;
}
bool RoutingModel::setOutputsExpanded(bool expanded)
{
  if (expanded == outputsExpanded_)
    return false;
  outputsExpanded_ = expanded;
  return true;
}
Configuration RoutingModel::configuration() const
{
  Configuration config;
  for (const auto &o : outputs_)
    config.routes.append(o->assignment);
  config.presets = presets_;
  config.viewMode = viewMode_;
  config.presetLayout = presetLayout_;
  config.outputsExpanded = outputsExpanded_;
  config.takeMode = takeMode_;
  config.transition = transitionName_;
  config.transitionDuration = transitionDuration_;
  return config;
}
void RoutingModel::load(const Configuration &config)
{
  outputs_.clear();
  takeMode_ = config.takeMode;
  transitionName_ = config.transition;
  transitionDuration_ = config.transitionDuration;
  for (const auto &assignment : config.routes) {
    auto &o = add(assignment.displayId, assignment.displayName);
    o.assignment = assignment;
  }
  presets_ = config.presets;
  for (auto &p : presets_) // A configuration not read from JSON (the laboratory, a test).
    if (p.id.isEmpty())
      p.id = presetIdFor(p.name);
  viewMode_ = config.viewMode;
  presetLayout_ = config.presetLayout;
  outputsExpanded_ = config.outputsExpanded;
}
void RoutingModel::clearCollection()
{
  outputs_.erase(std::remove_if(outputs_.begin(), outputs_.end(),
    [](const std::unique_ptr<RouteState> &o) { return isAddedOutput(o->assignment.displayId); }), outputs_.end());
  for (auto &o : outputs_) {
    o->pending = false;
    o->preview = Assignment();
    o->assignment.sourceUuid.clear();
    o->assignment.sourceName.clear();
    o->assignment.black = true;
  }
  inputs_.clear();
  presets_.clear();
}
} // namespace matrix
