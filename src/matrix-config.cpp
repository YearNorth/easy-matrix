// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#include "matrix-config.hpp"
#include <QCryptographicHash>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRectF>
#include <QSet>
#include <QUuid>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <utility>

namespace matrix {
static QJsonArray writeRoutes(const QVector<Assignment> &routes)
{
  QJsonArray result;
  for (const auto &r : routes)
    result.append(QJsonObject{{"displayId", r.displayId}, {"displayName", r.displayName},
      {"sourceUuid", r.sourceUuid}, {"sourceName", r.sourceName}, {"black", r.black}});
  return result;
}
static QVector<Assignment> readRoutes(const QJsonValue &value)
{
  QVector<Assignment> routes;
  QSet<QString> ids;
  for (const auto &entry : value.toArray()) {
    const auto o = entry.toObject();
    const auto id = o.value("displayId").toString();
    if (id.isEmpty() || ids.contains(id))
      continue;
    ids.insert(id);
    routes.append({id, o.value("displayName").toString(), o.value("sourceUuid").toString(),
      o.value("sourceName").toString(), o.value("black").toBool()});
  }
  return routes;
}
static QJsonArray writeRect(const QRect &r)
{
  return QJsonArray{r.x(), r.y(), r.width(), r.height()};
}
static QRect readRect(const QJsonValue &value)
{
  const auto a = value.toArray();
  if (a.size() != 4)
    return {};
  // Bounds first: a corrupt file must not overflow QRect's own arithmetic.
  constexpr int limit = 1 << 20;
  for (const auto &v : a)
    if (v.toInt(-1) < 0 || v.toInt() > limit)
      return {};
  const QRect r(a[0].toInt(), a[1].toInt(), a[2].toInt(), a[3].toInt());
  return r.width() <= 0 || r.height() <= 0 ? QRect() : r;
}
QJsonArray mappingsToJson(const QVector<OutputMapping> &mappings)
{
  QJsonArray mapped;
  for (const auto &m : mappings)
    mapped.append(QJsonObject{{"displayId", m.displayId}, {"fit", m.fit}, {"area", writeRect(m.area)}, {"crop", writeRect(m.crop)},
      {"windowWidth", m.windowSize.width()}, {"windowHeight", m.windowSize.height()}, {"autoRestart", m.autoRestart},
      {"label", m.label}});
  return mapped;
}
QVector<OutputMapping> mappingsFromJson(const QJsonValue &value)
{
  QVector<OutputMapping> result;
  QSet<QString> seen;
  for (const auto &entry : value.toArray()) {
    const auto o = entry.toObject();
    OutputMapping m;
    m.displayId = o.value("displayId").toString();
    if (m.displayId.isEmpty() || seen.contains(m.displayId))
      continue;
    seen.insert(m.displayId);
    const auto fit = o.value("fit").toString();
    if (fit == QStringLiteral("fill") || fit == QStringLiteral("stretch") || fit == QStringLiteral("native"))
      m.fit = fit;
    m.area = readRect(o.value("area"));
    m.crop = readRect(o.value("crop"));
    const QSize size(o.value("windowWidth").toInt(), o.value("windowHeight").toInt());
    if (size.width() > 0 && size.height() > 0 && size.width() <= maxSurfacePixels && size.height() <= maxSurfacePixels)
      m.windowSize = size;
    m.autoRestart = o.value("autoRestart").toBool();
    m.label = o.value("label").toString().simplified().left(maxLabelLength);
    result.append(m);
  }
  return result;
}
QString suitePluginName(SuiteContent kind)
{
  switch (kind) {
  case SuiteContent::Title:
    return QStringLiteral("QuickOverlay");
  case SuiteContent::Timer:
    return QStringLiteral("TimeManager");
  case SuiteContent::Cue:
    return QStringLiteral("CuePlayer");
  }
  return {};
}
const char *contentKey(SuiteContent kind)
{
  switch (kind) {
  case SuiteContent::Title:
    return "title";
  case SuiteContent::Timer:
    return "timer";
  case SuiteContent::Cue:
    return "cue";
  }
  return "";
}
PresetContent &Preset::content(SuiteContent kind)
{
  return kind == SuiteContent::Title ? title : kind == SuiteContent::Timer ? timer : cue;
}
const PresetContent &Preset::content(SuiteContent kind) const
{
  return kind == SuiteContent::Title ? title : kind == SuiteContent::Timer ? timer : cue;
}
bool SuiteState::usable(const QString &id) const
{
  const SuiteItem *i = item(id);
  return present && i && !i->missing;
}
const SuiteItem *SuiteState::item(const QString &id) const
{
  for (const auto &i : items)
    if (i.id == id)
      return &i;
  return nullptr;
}
SuiteState suiteStateFromJson(SuiteContent kind, const QByteArray &json)
{
  SuiteState state;
  const QJsonObject o = QJsonDocument::fromJson(json).object();
  if (o.value("api").toInt() < 1)
    return state;
  state.present = true;
  if (kind == SuiteContent::Cue) {
    // CuePlayer: one Player for now, in a list (players[0]); its cues with a number and a name,
    // and missing when the file is not there: such a cue cannot go on air.
    const QJsonArray players = o.value("players").toArray();
    const QJsonObject player = players.isEmpty() ? QJsonObject() : players.at(0).toObject(); // None: no cues.
    for (const auto &entry : player.value("cues").toArray()) {
      const QJsonObject e = entry.toObject();
      const QString id = e.value("id").toString();
      if (id.isEmpty())
        continue;
      const QString number = e.value("number").toString().simplified(), name = e.value("name").toString().simplified();
      const QString shown = number.isEmpty() ? name : name.isEmpty() ? number : number + QLatin1Char(' ') + name;
      state.items.append({id, shown.left(256), e.value("missing").toBool()});
    }
    state.ready = player.value("ready").toString();
    state.onAir = player.value("onAir").toString();
    return state;
  }
  // QuickOverlay: items with a title; TimeManager: timers with a name.
  const bool titles = kind == SuiteContent::Title;
  for (const auto &entry : o.value(titles ? "items" : "timers").toArray()) {
    const QJsonObject e = entry.toObject();
    const QString id = e.value("id").toString();
    if (!id.isEmpty())
      state.items.append({id, e.value(titles ? "title" : "name").toString().simplified().left(256)});
  }
  state.ready = o.value("ready").toString();
  state.onAir = o.value("onAir").toString();
  return state;
}
namespace {
// Only when ticked: presets saved before stay as they were.
void writeContent(QJsonObject &preset, const char *key, const PresetContent &content)
{
  if (content.isSet())
    preset.insert(QLatin1String(key), QJsonObject{{"id", content.id}, {"name", content.name}});
}
PresetContent readContent(const QJsonValue &value)
{
  // The first build had "action": "show" with the id, or "clear" (take off), which is now simply
  // nothing ticked.
  PresetContent content;
  const auto o = value.toObject();
  if (o.value("action").toString() == QStringLiteral("clear") || o.value("id").toString().isEmpty())
    return content;
  content.id = o.value("id").toString().left(256);
  content.name = o.value("name").toString().left(256);
  return content;
}
} // namespace
QString presetIdFor(const QString &name)
{
  // EasyMatrix's own namespace for preset ids: fixed, never to change.
  static const QUuid space(QStringLiteral("6f2b8c4e-3d1a-4f7b-9c2e-8a5d1e0b7f43"));
  return QUuid::createUuidV5(space, name).toString(QUuid::WithoutBraces);
}
QJsonObject Configuration::toJson() const
{
  QJsonArray saved;
  for (const auto &p : presets)
  {
    QJsonObject preset{{"id", p.id.isEmpty() ? presetIdFor(p.name) : p.id}, {"name", p.name}, {"routes", writeRoutes(p.routes)}};
    // Only when set: presets without a Program scene save as before.
    if (!p.program.sourceUuid.isEmpty())
      preset.insert("program", QJsonObject{{"sourceUuid", p.program.sourceUuid}, {"sourceName", p.program.sourceName}});
    for (auto kind : suiteContents)
      writeContent(preset, contentKey(kind), p.content(kind));
    saved.append(preset);
  }
  QJsonObject result{{"version", 1}, {"routes", writeRoutes(routes)}, {"presets", saved},
          {"viewMode", viewMode}, {"presetLayout", presetLayout}, {"outputsExpanded", outputsExpanded},
          {"takeMode", takeMode}, {"transition", transition}, {"transitionDuration", transitionDuration}};
  // Only when there are some: a show without wide scenes saves exactly as before.
  if (!wideScenes.isEmpty())
    result.insert("wideScenes", wideScenesToJson(wideScenes));
  if (!multiview.isEmpty()) // Only once there are layouts: shows saved before stay as they were.
    result.insert("multiview", multiviewToJson(multiview));
  return result;
}
Configuration Configuration::fromJson(const QJsonObject &object)
{
  Configuration result;
  if (object.value("version").toInt() != 1)
    return result;
  result.routes = readRoutes(object.value("routes"));
  QSet<QString> names, ids;
  for (const auto &entry : object.value("presets").toArray()) {
    const auto o = entry.toObject();
    const auto name = o.value("name").toString().trimmed();
    if (name.isEmpty() || names.contains(name))
      continue;
    names.insert(name);
    Preset preset;
    preset.name = name;
    preset.routes = readRoutes(o.value("routes"));
    const auto program = o.value("program").toObject();
    preset.program.sourceUuid = program.value("sourceUuid").toString();
    preset.program.sourceName = program.value("sourceName").toString().left(256);
    for (auto kind : suiteContents)
      preset.content(kind) = readContent(o.value(contentKey(kind)));
    // Saved before 2.3.0, damaged or twice: the one made from the name, unique as the name is.
    preset.id = o.value("id").toString().trimmed().left(64);
    if (preset.id.isEmpty() || ids.contains(preset.id))
      preset.id = presetIdFor(name);
    ids.insert(preset.id);
    result.presets.append(preset);
  }
  result.mappings = mappingsFromJson(object.value("mappings"));
  if (object.value("viewMode").toString() == QStringLiteral("preset"))
    result.viewMode = QStringLiteral("preset");
  if (object.value("presetLayout").toString() == QStringLiteral("grid"))
    result.presetLayout = QStringLiteral("grid");
  result.outputsExpanded = object.value("outputsExpanded").toBool();
  result.takeMode = object.value("takeMode").toBool();
  result.transition = object.value("transition").toString().left(256);
  result.transitionDuration = std::clamp(object.value("transitionDuration").toInt(500), minTransitionMs, maxTransitionMs);
  result.wideScenes = wideScenesFromJson(object.value("wideScenes"));
  result.multiview = multiviewFromJson(object.value("multiview"));
  return result;
}
ConfigStatus readConfiguration(const QByteArray &json, Configuration &config)
{
  config = Configuration();
  if (json.trimmed().isEmpty())
    return ConfigStatus::Missing;
  QJsonParseError parse;
  const auto doc = QJsonDocument::fromJson(json, &parse);
  if (!doc.isObject())
    return ConfigStatus::Malformed;
  const auto object = doc.object();
  const auto version = object.value("version");
  if (!version.isDouble())
    return ConfigStatus::Malformed;
  if (version.toDouble() > 1)
    return ConfigStatus::Unsupported;
  if (version.toDouble() != 1)
    return ConfigStatus::Malformed;
  for (const auto *field : {"routes", "presets", "mappings"})
    if (object.contains(field) && !object.value(field).isArray())
      return ConfigStatus::Malformed;
  config = Configuration::fromJson(object);
  return ConfigStatus::Loaded;
}
Configuration CollectionStore::load(const QByteArray &saved, const QByteArray &preserved)
{
  Configuration config;
  status_ = readConfiguration(saved, config);
  original_ = saved;
  preserved_ = preserved;
  changed_ = false;
  return config;
}
CollectionStore::Texts CollectionStore::save(const Configuration &current) const
{
  const bool unreadable = status_ == ConfigStatus::Unsupported || status_ == ConfigStatus::Malformed;
  if (unreadable && !changed_)
    return {original_, preserved_}; // Untouched: exactly what was there.
  const QByteArray text = QJsonDocument(current.toJson()).toJson(QJsonDocument::Compact);
  return {text, unreadable ? original_ : preserved_};
}
void selectSource(Assignment &route, const QString &uuid, const QString &name)
{
  route.sourceUuid = uuid;
  route.sourceName = name;
  route.black = uuid.isEmpty();
}
bool isSelected(const Assignment &route, const QString &uuid)
{
  return uuid.isEmpty() ? (route.black || route.sourceUuid.isEmpty())
                        : (!route.black && route.sourceUuid == uuid);
}
bool sameRoute(const Assignment &a, const Assignment &b)
{
  const auto shown = [](const Assignment &r) { return r.black ? QString() : r.sourceUuid; };
  return shown(a) == shown(b);
}
QRect Canvas::bounds() const
{
  QRect result;
  for (const auto &m : members)
    result = result.united(m.rect);
  return result;
}
bool Canvas::contains(const QString &displayId) const
{
  return std::any_of(members.begin(), members.end(), [&](const CanvasMember &m) { return m.displayId == displayId; });
}
CanvasPlacement Canvas::placement(const QString &displayId) const
{
  CanvasPlacement result;
  const auto member = std::find_if(members.begin(), members.end(), [&](const CanvasMember &m) { return m.displayId == displayId; });
  const QRect whole = bounds();
  if (member == members.end() || whole.isEmpty())
    return result;
  result.canvas = whole.size();
  result.rect = member->rect.translated(-whole.topLeft());
  result.fit = fit;
  result.area = member->area;
  if (blend) {
    result.blend = blendEdges(members, int(member - members.begin()));
    result.blendGamma = blendGamma;
  }
  return result;
}
QMargins blendEdges(const QVector<CanvasMember> &members, int index)
{
  QMargins edges;
  if (index < 0 || index >= members.size())
    return edges;
  const QRect m = members[index].rect;
  for (int i = 0; i < members.size(); ++i) {
    const QRect n = members[i].rect;
    const QRect overlap = m.intersected(n);
    if (i == index || overlap.isEmpty() || overlap == m)
      continue;
    // Beside it: the overlap runs along most of the shared edge.
    const bool across = overlap.height() * 2 >= std::min(m.height(), n.height());
    const bool along = overlap.width() * 2 >= std::min(m.width(), n.width());
    if (across && overlap.width() < m.width()) {
      if (n.left() > m.left())
        edges.setRight(std::max(edges.right(), overlap.width()));
      else if (n.right() < m.right())
        edges.setLeft(std::max(edges.left(), overlap.width()));
    }
    if (along && overlap.height() < m.height()) {
      if (n.top() > m.top())
        edges.setBottom(std::max(edges.bottom(), overlap.height()));
      else if (n.bottom() < m.bottom())
        edges.setTop(std::max(edges.top(), overlap.height()));
    }
  }
  return edges;
}
double blendWeight(double t, double gamma)
{
  // Paul Bourke's blend: an S curve, symmetric, so that f(t) + f(1 - t) = 1 in light.
  t = std::clamp(t, 0.0, 1.0);
  constexpr double power = 2.0;
  const double light = t < 0.5 ? 0.5 * std::pow(2.0 * t, power) : 1.0 - 0.5 * std::pow(2.0 * (1.0 - t), power);
  return std::pow(light, 1.0 / std::clamp(gamma, minBlendGamma, maxBlendGamma));
}
QString wideRoute(const QString &wideSceneId)
{
  return QStringLiteral("easy-matrix-wide:") + wideSceneId;
}
bool isWideRoute(const QString &uuid)
{
  return uuid.startsWith(QStringLiteral("easy-matrix-wide:"));
}
QJsonArray wideScenesToJson(const QVector<WideScene> &scenes)
{
  QJsonArray result;
  for (const auto &w : scenes) {
    QJsonArray layers;
    for (const auto &l : w.layers)
    {
      QJsonObject layer{{"sourceUuid", l.sourceUuid}, {"sourceName", l.sourceName}, {"fit", l.fit},
                        {"rect", QJsonArray{l.rect.x(), l.rect.y(), l.rect.width(), l.rect.height()}}};
      if (!l.crop.isNull()) // Only when set: shows saved before cropping stay as they were.
        layer.insert("crop", QJsonArray{l.crop.left(), l.crop.top(), l.crop.right(), l.crop.bottom()});
      layers.append(layer);
    }
    result.append(QJsonObject{{"id", w.id}, {"name", w.name}, {"canvasId", w.canvasId},
                              {"width", w.size.width()}, {"height", w.size.height()}, {"layers", layers}});
  }
  return result;
}
QVector<WideScene> wideScenesFromJson(const QJsonValue &value)
{
  QVector<WideScene> result;
  QSet<QString> ids;
  constexpr int reach = 1 << 18;
  for (const auto &entry : value.toArray()) {
    const auto o = entry.toObject();
    WideScene w;
    w.id = o.value("id").toString();
    w.name = o.value("name").toString().simplified().left(maxLabelLength);
    w.canvasId = o.value("canvasId").toString();
    const QSize size(o.value("width").toInt(), o.value("height").toInt());
    if (w.id.isEmpty() || w.name.isEmpty() || ids.contains(w.id) || size.width() <= 0 || size.height() <= 0 ||
        size.width() > maxSurfacePixels || size.height() > maxSurfacePixels)
      continue;
    w.size = size;
    for (const auto &layerEntry : o.value("layers").toArray()) {
      const auto l = layerEntry.toObject();
      WideLayer layer;
      layer.sourceUuid = l.value("sourceUuid").toString();
      layer.sourceName = l.value("sourceName").toString().left(256);
      const auto fit = l.value("fit").toString();
      if (fit == QStringLiteral("fill") || fit == QStringLiteral("stretch"))
        layer.fit = fit;
      const auto r = l.value("rect").toArray();
      if (layer.sourceUuid.isEmpty() || isWideRoute(layer.sourceUuid) || r.size() != 4)
        continue; // A wide scene never contains a wide scene: no loops.
      const int x = r[0].toInt(reach + 1), y = r[1].toInt(reach + 1), width = r[2].toInt(), height = r[3].toInt();
      if (std::abs(x) > reach || std::abs(y) > reach || width <= 0 || height <= 0 || width > maxSurfacePixels || height > maxSurfacePixels)
        continue;
      layer.rect = QRect(x, y, width, height);
      if (const auto c = l.value("crop").toArray(); c.size() == 4) {
        const auto side = [&](int i) { return std::clamp(c[i].toInt(), 0, maxSurfacePixels); };
        layer.crop = QMargins(side(0), side(1), side(2), side(3));
      }
      w.layers.append(layer);
    }
    ids.insert(w.id);
    result.append(w);
  }
  return result;
}
namespace {
QString viewContentName(ViewContent content)
{
  switch (content) {
  case ViewContent::Output: return QStringLiteral("output");
  case ViewContent::OutputPreview: return QStringLiteral("outputPreview");
  case ViewContent::ObsProgram: return QStringLiteral("program");
  case ViewContent::ObsPreview: return QStringLiteral("preview");
  case ViewContent::Stats: return QStringLiteral("stats");
  case ViewContent::Clock: return QStringLiteral("clock");
  case ViewContent::Source: break;
  }
  return QStringLiteral("source");
}
} // namespace
QString ViewCell::key() const
{
  const QString kind = viewContentName(content);
  return id.isEmpty() ? kind : kind + QLatin1Char(':') + id;
}
bool ViewCell::operator==(const ViewCell &o) const
{
  return content == o.content && id == o.id && name == o.name && area == o.area && showName == o.showName &&
    showTally == o.showTally && showResolution == o.showResolution && showAudio == o.showAudio && showSignal == o.showSignal;
}
bool ViewLayout::isFree(const QRect &area, int ignore) const
{
  if (area.isEmpty() || area.x() < 0 || area.y() < 0 || area.right() >= columns || area.bottom() >= rows)
    return false;
  for (int i = 0; i < cells.size(); ++i)
    if (i != ignore && cells[i].area.intersects(area))
      return false;
  return true;
}
QRect ViewLayout::firstFree(const QSize &size) const
{
  for (int y = 0; y + size.height() <= rows; ++y)
    for (int x = 0; x + size.width() <= columns; ++x)
      if (isFree(QRect(QPoint(x, y), size)))
        return QRect(QPoint(x, y), size);
  return {};
}
int ViewLayout::indexOf(const QString &key) const
{
  for (int i = 0; i < cells.size(); ++i)
    if (cells[i].key() == key)
      return i;
  return -1;
}
QSize ViewLayout::extent() const
{
  QSize size(1, 1);
  for (const auto &c : cells)
    size = size.expandedTo(QSize(c.area.right() + 1, c.area.bottom() + 1));
  return size;
}
bool ViewLayout::operator==(const ViewLayout &o) const
{
  return columns == o.columns && rows == o.rows && cells == o.cells;
}
const ViewPreset *MultiviewSettings::activePreset() const
{
  const int index = indexOf(active);
  return index >= 0 ? &presets[index] : nullptr;
}
int MultiviewSettings::indexOf(const QString &id) const
{
  for (int i = 0; i < presets.size(); ++i)
    if (presets[i].id == id)
      return i;
  return -1;
}
QString MultiviewSettings::newId() const
{
  int number = 1;
  while (indexOf(QStringLiteral("view:%1").arg(number)) >= 0)
    ++number;
  return QStringLiteral("view:%1").arg(number);
}
QJsonObject multiviewToJson(const MultiviewSettings &settings)
{
  QJsonArray presets;
  for (const auto &p : settings.presets) {
    QJsonArray cells;
    for (const auto &c : p.layout.cells) {
      QJsonObject cell{{"content", viewContentName(c.content)}, {"name", c.name},
                       {"area", QJsonArray{c.area.x(), c.area.y(), c.area.width(), c.area.height()}},
                       {"showName", c.showName}, {"showTally", c.showTally}, {"showResolution", c.showResolution},
                       {"showAudio", c.showAudio}, {"showSignal", c.showSignal}};
      if (!c.id.isEmpty())
        cell.insert("id", c.id);
      cells.append(cell);
    }
    presets.append(QJsonObject{{"id", p.id}, {"name", p.name}, {"columns", p.layout.columns}, {"rows", p.layout.rows}, {"cells", cells}});
  }
  QJsonObject result{{"presets", presets}};
  if (!settings.active.isEmpty())
    result.insert("active", settings.active);
  return result;
}
MultiviewSettings multiviewFromJson(const QJsonValue &value)
{
  MultiviewSettings settings;
  const auto object = value.toObject();
  for (const auto &entry : object.value("presets").toArray()) {
    const auto o = entry.toObject();
    ViewPreset p;
    p.id = o.value("id").toString();
    p.name = o.value("name").toString().simplified().left(maxLabelLength);
    if (p.id.isEmpty() || settings.indexOf(p.id) >= 0)
      continue;
    if (p.name.isEmpty())
      p.name = p.id;
    p.layout.columns = std::clamp(o.value("columns").toInt(4), 1, ViewLayout::maxSide);
    p.layout.rows = std::clamp(o.value("rows").toInt(3), 1, ViewLayout::maxSide);
    for (const auto &cellEntry : o.value("cells").toArray()) {
      const auto c = cellEntry.toObject();
      ViewCell cell;
      const QString content = c.value("content").toString();
      bool known = false;
      for (auto kind : {ViewContent::Output, ViewContent::OutputPreview, ViewContent::ObsProgram, ViewContent::ObsPreview,
                        ViewContent::Source, ViewContent::Stats, ViewContent::Clock})
        if (content == viewContentName(kind)) {
          cell.content = kind;
          known = true;
        }
      cell.id = c.value("id").toString();
      const bool needsId = cell.content == ViewContent::Output || cell.content == ViewContent::OutputPreview ||
        cell.content == ViewContent::Source;
      const auto a = c.value("area").toArray();
      if (!needsId)
        cell.id.clear();
      if (!known || (needsId && cell.id.isEmpty()) || a.size() != 4)
        continue;
      cell.name = c.value("name").toString().left(256);
      cell.area = QRect(a[0].toInt(), a[1].toInt(), a[2].toInt(), a[3].toInt());
      cell.showName = c.value("showName").toBool(true);
      cell.showTally = c.value("showTally").toBool(true);
      cell.showResolution = c.value("showResolution").toBool(false);
      cell.showAudio = c.value("showAudio").toBool(false);
      cell.showSignal = c.value("showSignal").toBool(false);
      if (!p.layout.isFree(cell.area) || p.layout.indexOf(cell.key()) >= 0)
        continue;
      p.layout.cells.append(cell);
    }
    settings.presets.append(p);
  }
  settings.active = object.value("active").toString();
  if (settings.indexOf(settings.active) < 0)
    settings.active.clear();
  return settings;
}
ViewLayout arrangedView(const ViewLayout &layout)
{
  // OBS's Preview and Program, then each picture on air with its preview beside it, then the rest.
  QVector<ViewCell> order;
  for (auto kind : {ViewContent::ObsPreview, ViewContent::ObsProgram})
    for (const auto &c : layout.cells)
      if (c.content == kind)
        order.append(c);
  QStringList pictures; // Outputs and canvases, in the order they first appear.
  for (const auto &c : layout.cells)
    if ((c.content == ViewContent::OutputPreview || c.content == ViewContent::Output) && !pictures.contains(c.id))
      pictures.append(c.id);
  for (const auto &id : pictures)
    for (auto kind : {ViewContent::OutputPreview, ViewContent::Output})
      for (const auto &c : layout.cells)
        if (c.content == kind && c.id == id)
          order.append(c);
  for (auto kind : {ViewContent::Source, ViewContent::Stats, ViewContent::Clock})
    for (const auto &c : layout.cells)
      if (c.content == kind)
        order.append(c);
  const auto sizeOf = [&layout](const ViewCell &c) {
    const bool big = c.content == ViewContent::ObsProgram || c.content == ViewContent::ObsPreview;
    const bool wide = c.id.startsWith(QStringLiteral("canvas:")) || isWideRoute(c.id);
    const int side = layout.columns >= 4 ? 2 : 1;
    return big ? QSize(side, side) : wide ? QSize(side, 1) : QSize(1, 1);
  };
  ViewLayout result;
  result.columns = layout.columns;
  for (result.rows = 1; result.rows <= ViewLayout::maxSide; ++result.rows) {
    result.cells.clear();
    bool all = true;
    for (auto c : order) {
      const QRect at = result.firstFree(sizeOf(c));
      if (at.isNull()) {
        all = false;
        break;
      }
      c.area = at;
      result.cells.append(c);
    }
    if (all)
      return result;
  }
  // Even the largest grid is full: as many as fit.
  result.rows = ViewLayout::maxSide;
  result.cells.clear();
  for (auto c : order) {
    const QRect at = result.firstFree(sizeOf(c));
    if (at.isNull())
      continue;
    c.area = at;
    result.cells.append(c);
  }
  return result;
}

QJsonArray canvasesToJson(const QVector<Canvas> &canvases)
{
  QJsonArray result;
  for (const auto &c : canvases) {
    QJsonArray members;
    for (const auto &m : c.members) {
      QJsonObject member{{"displayId", m.displayId}, {"rect", QJsonArray{m.rect.x(), m.rect.y(), m.rect.width(), m.rect.height()}}};
      if (!m.area.isEmpty()) // Only when set: canvases saved before stay as they were.
        member.insert("area", QJsonArray{m.area.x(), m.area.y(), m.area.width(), m.area.height()});
      members.append(member);
    }
    QJsonObject canvas{{"id", c.id}, {"name", c.name}, {"fit", c.fit}, {"members", members}};
    if (c.blend) { // Only when set: canvases saved before stay as they were.
      canvas.insert("blend", true);
      canvas.insert("blendGamma", c.blendGamma);
    }
    result.append(canvas);
  }
  return result;
}
QVector<Canvas> canvasesFromJson(const QJsonValue &value)
{
  QVector<Canvas> result;
  QSet<QString> ids;
  QSet<QString> placed; // An output belongs to one canvas at most.
  constexpr int reach = 1 << 18; // Positions may be negative while editing; sizes are output sizes.
  for (const auto &entry : value.toArray()) {
    const auto o = entry.toObject();
    Canvas c;
    c.id = o.value("id").toString();
    c.name = o.value("name").toString().simplified().left(maxLabelLength);
    if (c.id.isEmpty() || c.name.isEmpty() || ids.contains(c.id))
      continue;
    const auto fit = o.value("fit").toString();
    if (fit == QStringLiteral("fill") || fit == QStringLiteral("stretch"))
      c.fit = fit;
    c.blend = o.value("blend").toBool(false);
    if (const double gamma = o.value("blendGamma").toDouble(2.2); gamma >= minBlendGamma && gamma <= maxBlendGamma)
      c.blendGamma = gamma;
    for (const auto &memberEntry : o.value("members").toArray()) {
      const auto m = memberEntry.toObject();
      const auto id = m.value("displayId").toString();
      const auto r = m.value("rect").toArray();
      if (id.isEmpty() || placed.contains(id) || r.size() != 4)
        continue;
      const int x = r[0].toInt(reach + 1), y = r[1].toInt(reach + 1), w = r[2].toInt(), h = r[3].toInt();
      if (std::abs(x) > reach || std::abs(y) > reach || w <= 0 || h <= 0 || w > maxSurfacePixels || h > maxSurfacePixels)
        continue;
      placed.insert(id);
      QRect area;
      if (const auto a = m.value("area").toArray(); a.size() == 4) {
        const QRect wanted(a[0].toInt(-1), a[1].toInt(-1), a[2].toInt(), a[3].toInt());
        if (wanted.x() >= 0 && wanted.y() >= 0 && !wanted.isEmpty() && wanted.right() < maxSurfacePixels && wanted.bottom() < maxSurfacePixels)
          area = wanted;
      }
      c.members.append({id, QRect(x, y, w, h), area});
    }
    if (c.members.isEmpty())
      continue;
    ids.insert(c.id);
    result.append(c);
  }
  return result;
}
MappedView computeCanvasView(const CanvasPlacement &placement, int sourceWidth, int sourceHeight, int targetWidth, int targetHeight)
{
  MappedView view;
  if (!placement.active() || sourceWidth <= 0 || sourceHeight <= 0 || targetWidth <= 0 || targetHeight <= 0)
    return view;
  if (!placement.area.isEmpty()) {
    // An active area: the member's part goes there, the rest of the output stays black. In the
    // output's pixels, as an output's own area.
    const QRect area = placement.area.intersected(QRect(0, 0, targetWidth, targetHeight));
    if (area.isEmpty())
      return view;
    CanvasPlacement inside = placement;
    inside.area = QRect();
    view = computeCanvasView(inside, sourceWidth, sourceHeight, area.width(), area.height());
    view.x += area.x();
    view.y += area.y();
    return view;
  }
  // The source on the whole canvas, in canvas pixels.
  const double cw = placement.canvas.width();
  const double ch = placement.canvas.height();
  double px = 0, py = 0, pw = cw, ph = ch;
  if (placement.fit != QStringLiteral("stretch")) {
    const double sx = cw / sourceWidth;
    const double sy = ch / sourceHeight;
    const double scale = placement.fit == QStringLiteral("fill") ? std::max(sx, sy) : std::min(sx, sy);
    pw = sourceWidth * scale;
    ph = sourceHeight * scale;
    px = (cw - pw) / 2;
    py = (ch - ph) / 2;
  }
  // This member's share of it.
  const QRectF member(placement.rect);
  const QRectF shown = member.intersected(QRectF(px, py, pw, ph));
  if (shown.isEmpty())
    return view;
  // On the output: the member's rectangle stretched to the output's pixels. Edges are rounded
  // from the exact canvas position, so that neighbours meet on the same pixel boundary.
  const double toX = targetWidth / member.width();
  const double toY = targetHeight / member.height();
  const int x0 = int(std::lround((shown.left() - member.left()) * toX));
  const int x1 = int(std::lround((shown.right() - member.left()) * toX));
  const int y0 = int(std::lround((shown.top() - member.top()) * toY));
  const int y1 = int(std::lround((shown.bottom() - member.top()) * toY));
  if (x1 <= x0 || y1 <= y0)
    return view;
  // The source part that falls exactly on those pixels.
  const auto sourceX = [&](int x) { return (member.left() + x / toX - px) * sourceWidth / pw; };
  const auto sourceY = [&](int y) { return (member.top() + y / toY - py) * sourceHeight / ph; };
  view.valid = true;
  view.x = x0;
  view.y = y0;
  view.width = x1 - x0;
  view.height = y1 - y0;
  view.left = sourceX(x0);
  view.right = sourceX(x1);
  view.top = sourceY(y0);
  view.bottom = sourceY(y1);
  return view;
}
MappedView computeView(const OutputMapping &mapping, int sourceWidth, int sourceHeight, int targetWidth, int targetHeight)
{
  MappedView view;
  const QRect wholeSource(0, 0, sourceWidth, sourceHeight);
  const QRect wholeTarget(0, 0, targetWidth, targetHeight);
  const QRect source = mapping.crop.isEmpty() ? wholeSource : mapping.crop.intersected(wholeSource);
  const QRect area = mapping.area.isEmpty() ? wholeTarget : mapping.area.intersected(wholeTarget);
  if (source.isEmpty() || area.isEmpty())
    return view;
  view.valid = true;
  view.left = source.x();
  view.top = source.y();
  view.right = double(source.x()) + source.width();
  view.bottom = double(source.y()) + source.height();
  view.x = area.x();
  view.y = area.y();
  view.width = area.width();
  view.height = area.height();
  const double scaleX = double(area.width()) / source.width();
  const double scaleY = double(area.height()) / source.height();
  if (mapping.fit == QStringLiteral("stretch"))
    return view;
  if (mapping.fit == QStringLiteral("native")) {
    view.width = qMin(area.width(), source.width());
    view.height = qMin(area.height(), source.height());
    view.right = view.left + view.width;
    view.bottom = view.top + view.height;
  } else if (mapping.fit == QStringLiteral("fill")) {
    const double scale = qMax(scaleX, scaleY);
    const double shownWidth = area.width() / scale;
    const double shownHeight = area.height() / scale;
    view.left = source.x() + (source.width() - shownWidth) / 2;
    view.top = source.y() + (source.height() - shownHeight) / 2;
    view.right = view.left + shownWidth;
    view.bottom = view.top + shownHeight;
  } else {
    const double scale = qMin(scaleX, scaleY);
    view.width = qMax(1, qRound(source.width() * scale));
    view.height = qMax(1, qRound(source.height() * scale));
    view.x = area.x() + (area.width() - view.width) / 2;
    view.y = area.y() + (area.height() - view.height) / 2;
  }
  return view;
}
static QString hashed(const QString &text)
{
  return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex());
}
QVector<ScreenPlace> assignScreens(const QVector<ScreenIdentity> &screens)
{
  QVector<ScreenPlace> result(screens.size());
  QHash<QString, QVector<int>> groups;
  for (int i = 0; i < screens.size(); ++i)
    groups[screens[i].identity].append(i);
  for (const auto &group : groups) {
    QSet<int> taken;
    QVector<int> unbound;
    for (int index : group) {
      if (screens[index].boundSlot >= 0 && !taken.contains(screens[index].boundSlot))
        taken.insert(screens[index].boundSlot);
      else
        unbound.append(index);
    }
    std::sort(unbound.begin(), unbound.end(), [&](int a, int b) {
      return std::make_pair(screens[a].x, screens[a].y) < std::make_pair(screens[b].x, screens[b].y);
    });
    int next = 0;
    QHash<int, int> slotOf;
    for (int index : unbound) {
      while (taken.contains(next))
        ++next;
      taken.insert(next);
      slotOf.insert(index, next);
    }
    for (int index : group) {
      const int slot = slotOf.value(index, screens[index].boundSlot);
      const auto &identity = screens[index].identity;
      result[index] = {slot == 0 ? hashed(identity) : hashed(identity + QChar(0x1f) + QString::number(slot)),
                       slot, int(group.size())};
    }
  }
  return result;
}
} // namespace matrix
