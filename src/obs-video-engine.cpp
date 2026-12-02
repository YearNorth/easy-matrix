// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#include "obs-video-engine.hpp"
#include "matrix-controller.hpp"
#include "render-surface.hpp"
#include <QTimer>
#include <algorithm>
#include <cstring>
#ifdef __APPLE__
#include <dispatch/dispatch.h>
#endif

namespace matrix {
namespace {
// A transition on a canvas output is as large as the canvas and places each side as
// computeCanvasView() places a source at rest: during a TAKE nothing moves, and nothing jumps
// at the end. Without it libobs sizes the transition to its larger side and puts the other one
// at the top left. "Fill" has no OBS equivalent: drawn through a transition even at rest in
// Preview/TAKE, it keeps libobs's own sizing, right at rest, jumping only during a TAKE.
void fitTransition(obs_source_t *transition, const CanvasPlacement &canvas)
{
  if (!transition)
    return;
  if (canvas.active() && canvas.fit != QStringLiteral("fill")) {
    obs_transition_set_size(transition, uint32_t(canvas.canvas.width()), uint32_t(canvas.canvas.height()));
    obs_transition_set_scale_type(transition, canvas.fit == QStringLiteral("stretch") ? OBS_TRANSITION_SCALE_STRETCH
                                                                                     : OBS_TRANSITION_SCALE_ASPECT);
    obs_transition_set_alignment(transition, OBS_ALIGN_CENTER);
  } else {
    // libobs's defaults: the larger side's size, native scale, top left.
    obs_transition_set_size(transition, 0, 0);
    obs_transition_set_scale_type(transition, OBS_TRANSITION_SCALE_MAX_ONLY);
    obs_transition_set_alignment(transition, OBS_ALIGN_LEFT | OBS_ALIGN_TOP);
  }
}
// The videos a source shows: itself, or the visible items of a scene or group, nested included.
void collectMedia(obs_source_t *source, std::vector<obs_source_t *> &found)
{
  if (!source || std::find(found.begin(), found.end(), source) != found.end())
    return;
  if (obs_source_get_output_flags(source) & OBS_SOURCE_CONTROLLABLE_MEDIA)
    found.push_back(source);
  obs_scene_t *scene = obs_scene_from_source(source);
  if (!scene)
    scene = obs_group_from_source(source);
  if (!scene)
    return;
  obs_scene_enum_items(scene, [](obs_scene_t *, obs_sceneitem_t *item, void *data) {
    if (obs_sceneitem_visible(item))
      collectMedia(obs_sceneitem_get_source(item), *static_cast<std::vector<obs_source_t *> *>(data));
    return true;
  }, &found);
}
const char *sourceSignals[] = {"source_create", "source_remove", "source_destroy", "source_rename"};
// Names offered when OBS has no transitions of its own to offer, as in the laboratory. They are
// saved with the show as the chosen transition, so they stay the same in every language.
const char *cutName = "Taglio";
const char *fadeName = "Dissolvenza";
struct SceneWalk {
  ObsVideoEngine *engine;
  QSet<QString> placed;
};
bool visitItem(obs_scene_t *, obs_sceneitem_t *item, void *data)
{
  auto *walk = static_cast<SceneWalk *>(data);
  obs_source_t *source = obs_sceneitem_get_source(item);
  walk->placed.insert(QString::fromUtf8(obs_source_get_uuid(source)));
  if (obs_sceneitem_is_group(item))
    obs_sceneitem_group_enum_items(item, visitItem, data);
  return true;
}
} // namespace

ObsChannel::~ObsChannel()
{
  // A retired window keeps the bus for a moment longer: it must not keep the source too.
  if (const auto frame = std::atomic_load(&bus->frame); frame && frame->source)
    bus->set(nullptr, false, true);
  if (const auto frame = std::atomic_load(&previewBus->frame); frame && frame->source)
    previewBus->set(nullptr, false, true);
  bus->setPattern(TestPattern::None, nullptr, nullptr, 0);
  if (activeHold) {
    obs_source_dec_active(activeHold);
    obs_source_release(activeHold);
  }
  if (incomingHold) {
    obs_source_dec_active(incomingHold);
    obs_source_release(incomingHold);
  }
  for (auto *media : cue)
    obs_source_release(media);
  if (transition) {
    obs_transition_clear(transition);
    obs_source_release(transition);
  }
}

ObsVideoEngine::ObsVideoEngine(bool useFrontend, QObject *parent)
  : VideoEngine(parent), useFrontend_(useFrontend)
{
  for (const auto *signal : sourceSignals)
    signal_handler_connect(obs_get_signal_handler(), signal, sourceEvent, this);
  // As OBS does for its own projectors: an idle computer must not switch the outputs off.
  sleepInhibit_ = os_inhibit_sleep_create("EasyMatrix projector");
  registerProgramSource();
  registerFreezeSource();
  obs_add_tick_callback(tickTransitions, this);
  probeTimer_.setInterval(100);
  connect(&probeTimer_, &QTimer::timeout, this, &ObsVideoEngine::checkProbes);
}
void ObsVideoEngine::tickTransitions(void *data, float)
{
  // Graphics thread, before any source ticks. A transition that has reached its end is set to
  // its new source here: the transition's own tick, just after, places that source, so no frame
  // shows it with the outgoing one's placement. Ended anywhere else, between a tick and a
  // render, sides of different sizes show one frame out of place: a flicker on canvases.
  auto *self = static_cast<ObsVideoEngine *>(data);
  std::vector<obs_source_t *> due;
  std::vector<obs_source_t *> cued;
  {
    std::lock_guard<std::mutex> lock(self->endingMutex_);
    // A cued video plays once its activation has restarted it, on its own thread: paused on its
    // first frames here, every frame, it enters the TAKE still.
    for (auto i = self->cueing_.begin(); i != self->cueing_.end();) {
      if (obs_source_media_get_state(*i) == OBS_MEDIA_STATE_PLAYING) {
        cued.push_back(*i);
        i = self->cueing_.erase(i);
      } else {
        ++i;
      }
    }
    for (auto i = self->ending_.begin(); i != self->ending_.end();) {
      if (obs_transition_get_time(*i) >= 1.0f) {
        due.push_back(*i);
        i = self->ending_.erase(i);
      } else {
        ++i;
      }
    }
  }
  for (auto *media : cued) {
    obs_source_media_play_pause(media, true);
    obs_source_release(media);
  }
  for (auto *transition : due) {
    obs_source_t *target = obs_transition_get_active_source(transition);
    obs_transition_set(transition, target);
    obs_source_release(target);
  }
  if (!due.empty()) {
    std::lock_guard<std::mutex> lock(self->endingMutex_);
    self->ended_.insert(self->ended_.end(), due.begin(), due.end());
  }
}
void ObsVideoEngine::releaseCue(ObsChannel &o, bool resume)
{
  std::vector<obs_source_t *> waiting;
  {
    std::lock_guard<std::mutex> lock(endingMutex_);
    for (auto *media : o.cue)
      for (auto i = cueing_.begin(); i != cueing_.end();)
        if (*i == media) {
          waiting.push_back(*i);
          i = cueing_.erase(i);
        } else {
          ++i;
        }
  }
  for (auto *media : waiting)
    obs_source_release(media);
  for (auto *media : o.cue) {
    if (resume && obs_source_media_get_state(media) == OBS_MEDIA_STATE_PAUSED)
      obs_source_media_play_pause(media, false);
    obs_source_release(media);
  }
  o.cue.clear();
  if (o.incomingHold) {
    obs_source_dec_active(o.incomingHold);
    obs_source_release(o.incomingHold);
    o.incomingHold = nullptr;
  }
}
void ObsVideoEngine::forgetEnding(obs_source_t *transition)
{
  std::vector<obs_source_t *> gone;
  {
    std::lock_guard<std::mutex> lock(endingMutex_);
    if (!transition) { // Everything, at shutdown.
      gone.insert(gone.end(), cueing_.begin(), cueing_.end());
      cueing_.clear();
    }
    for (auto *list : {&ending_, &ended_})
      for (auto i = list->begin(); i != list->end();) {
        if (!transition || *i == transition) {
          gone.push_back(*i);
          i = list->erase(i);
        } else {
          ++i;
        }
      }
  }
  for (auto *t : gone)
    obs_source_release(t); // Outside the lock: a release may destroy the transition.
}
ObsVideoEngine::~ObsVideoEngine() { shutdown(); }
void ObsVideoEngine::sourceEvent(void *data, calldata_t *)
{
  // Any thread: the signal reaches the UI thread queued.
  auto *self = static_cast<ObsVideoEngine *>(data);
  QMetaObject::invokeMethod(self, [self] { self->notifyInputs(); }, Qt::QueuedConnection);
}
void ObsVideoEngine::notifyInputs()
{
  if (!shuttingDown_)
    Q_EMIT inputsChanged();
}
void ObsVideoEngine::watchScene(obs_source_t *scene)
{
  // Scenes signal when an item is added or removed; global source signals do not.
  const QString uuid = QString::fromUtf8(obs_source_get_uuid(scene));
  if (watchedScenes_.contains(uuid))
    return;
  signal_handler_t *handler = obs_source_get_signal_handler(scene);
  signal_handler_connect(handler, "item_add", sourceEvent, this);
  signal_handler_connect(handler, "item_remove", sourceEvent, this);
  watchedScenes_.insert(uuid, obs_source_get_weak_source(scene));
}
void ObsVideoEngine::forgetInputs()
{
  for (auto *weak : watchedScenes_) {
    if (obs_source_t *scene = obs_weak_source_get_source(weak)) {
      signal_handler_t *handler = obs_source_get_signal_handler(scene);
      signal_handler_disconnect(handler, "item_add", sourceEvent, this);
      signal_handler_disconnect(handler, "item_remove", sourceEvent, this);
      obs_source_release(scene);
    }
    obs_weak_source_release(weak);
  }
  watchedScenes_.clear();
  known_.clear();
}
QVector<Input> ObsVideoEngine::listInputs()
{
  QVector<Input> inputs;
  if (shuttingDown_)
    return inputs;
  for (auto i = watchedScenes_.begin(); i != watchedScenes_.end();) {
    obs_source_t *scene = obs_weak_source_get_source(i.value());
    if (!scene) {
      obs_weak_source_release(i.value());
      i = watchedScenes_.erase(i);
    } else {
      obs_source_release(scene);
      ++i;
    }
  }
  QSet<QString> scenes;
  if (useFrontend_) {
    obs_frontend_source_list list{};
    obs_frontend_get_scenes(&list);
    for (size_t i = 0; i < list.sources.num; ++i) {
      auto *s = list.sources.array[i];
      const QString uuid = QString::fromUtf8(obs_source_get_uuid(s));
      inputs.append({uuid, QString::fromUtf8(obs_source_get_name(s)), true});
      scenes.insert(uuid);
    }
    obs_frontend_source_list_free(&list);
  } else {
    // Without the frontend, as in the laboratory: the scenes of the main canvas, as OBS lists them.
    std::pair<QVector<Input> *, QSet<QString> *> lists{&inputs, &scenes};
    obs_enum_scenes([](void *data, obs_source_t *s) {
      auto *found = static_cast<std::pair<QVector<Input> *, QSet<QString> *> *>(data);
      const QString uuid = QString::fromUtf8(obs_source_get_uuid(s));
      if (!obs_source_removed(s) && !obs_obj_is_private(s)) {
        found->first->append({uuid, QString::fromUtf8(obs_source_get_name(s)), true});
        found->second->insert(uuid);
      }
      return true;
    }, &lists);
  }
  // Deleting a source in OBS removes it from its scene, and OBS destroys it only once nothing
  // holds it any more. So a source counts as an input only while some scene, or a group in
  // one, contains it: otherwise it is gone for the user, and the plugin lets it go too.
  SceneWalk walk{this, {}};
  obs_enum_scenes([](void *data, obs_source_t *scene) {
    auto *w = static_cast<SceneWalk *>(data);
    w->engine->watchScene(scene);
    if (auto *s = obs_scene_from_source(scene))
      obs_scene_enum_items(s, visitItem, data);
    return true;
  }, &walk);
  QVector<Input> sources;
  obs_enum_sources([](void *data, obs_source_t *s) {
    if (!obs_source_removed(s) && (obs_source_get_output_flags(s) & OBS_SOURCE_VIDEO)) {
      auto *list = static_cast<QVector<Input> *>(data);
      list->append({QString::fromUtf8(obs_source_get_uuid(s)), QString::fromUtf8(obs_source_get_name(s)),
                    obs_source_get_type(s) == OBS_SOURCE_TYPE_SCENE});
    }
    return true;
  }, &sources);
  std::sort(sources.begin(), sources.end(), [](const Input &a, const Input &b) {
    if (a.scene != b.scene)
      return a.scene > b.scene;
    return QString::localeAwareCompare(a.name, b.name) < 0;
  });
  for (const auto &i : sources)
    if (!scenes.contains(i.uuid) && (i.scene || walk.placed.contains(i.uuid)))
      inputs.append(i);
  known_.clear();
  for (const auto &i : inputs)
    known_.insert(i.uuid);
  return inputs;
}
bool ObsVideoEngine::known(const QString &uuid) const
{
  return uuid == programRoute() || known_.contains(uuid) || wide_.contains(uuid);
}
std::unique_ptr<VideoChannel> ObsVideoEngine::createChannel()
{
  return std::make_unique<ObsChannel>();
}
obs_source_t *ObsVideoEngine::sourceFor(const Assignment &route)
{
  if (route.black || route.sourceUuid.isEmpty() || shuttingDown_)
    return nullptr;
  if (route.sourceUuid == programRoute()) {
    if (!programSource_)
      programSource_ = obs_source_create_private(programSourceId, "EasyMatrix Program", nullptr);
    return obs_source_get_ref(programSource_);
  }
  return sourceByUuid(route.sourceUuid);
}
obs_source_t *ObsVideoEngine::sourceByUuid(const QString &uuid)
{
  if (isFrozenRoute(uuid) && !shuttingDown_) {
    auto *still = frozen_.value(uuid.mid(frozenRoute(QString()).size()));
    return still ? obs_source_get_ref(still) : nullptr;
  }
  if (uuid.isEmpty() || uuid == programRoute() || shuttingDown_ || !known(uuid))
    return nullptr; // Gone for the user: see listInputs().
  if (auto *wide = wide_.value(uuid))
    return obs_source_get_ref(wide);
  auto *s = obs_get_source_by_uuid(uuid.toUtf8().constData());
  if (s && obs_source_removed(s)) {
    obs_source_release(s);
    return nullptr;
  }
  return s;
}
void ObsVideoEngine::setWideScenes(const QVector<WideSceneSpec> &scenes)
{
  if (shuttingDown_)
    return;
  QSet<QString> wanted;
  for (const auto &spec : scenes)
    wanted.insert(spec.route);
  for (auto i = wide_.begin(); i != wide_.end();) {
    if (wanted.contains(i.key())) {
      ++i;
      continue;
    }
    obs_source_release(i.value()); // Outputs showing it hold their own reference until their next sync.
    i = wide_.erase(i);
  }
  for (const auto &spec : scenes) {
    if (spec.size.isEmpty())
      continue;
    obs_source_t *scene = wide_.value(spec.route);
    if (scene && (obs_source_get_width(scene) != uint32_t(spec.size.width()) ||
                  obs_source_get_height(scene) != uint32_t(spec.size.height()))) {
      // A scene's own size is only read when it loads: a new size is a new scene.
      obs_source_release(scene);
      wide_.remove(spec.route);
      scene = nullptr;
    }
    if (!scene) {
      // Private, so OBS neither lists nor saves it; its own size, as OBS's groups have. Built as
      // libobs loads a saved private scene: on the main canvas, with the size in its settings.
      obs_data_t *description = obs_data_create();
      obs_data_t *settings = obs_data_create();
      obs_data_set_bool(settings, "custom_size", true);
      obs_data_set_int(settings, "cx", spec.size.width());
      obs_data_set_int(settings, "cy", spec.size.height());
      obs_data_set_string(description, "id", "scene");
      obs_data_set_string(description, "name", spec.name.toUtf8().constData());
      obs_data_set_obj(description, "settings", settings);
      scene = obs_load_private_source(description);
      obs_data_release(settings);
      obs_data_release(description);
      if (!scene)
        continue;
      obs_source_load(scene);
      wide_.insert(spec.route, scene);
    } else if (QString::fromUtf8(obs_source_get_name(scene)) != spec.name) {
      obs_source_set_name(scene, spec.name.toUtf8().constData());
    }
    syncLayers(scene, spec.layers);
  }
}
void ObsVideoEngine::syncLayers(obs_source_t *source, const QVector<WideLayer> &layers)
{
  obs_scene_t *scene = obs_scene_from_source(source);
  if (!scene)
    return;
  // Items are kept where their source stays: a video in a layer does not restart on each edit.
  std::vector<obs_sceneitem_t *> items;
  obs_scene_enum_items(scene, [](obs_scene_t *, obs_sceneitem_t *item, void *data) {
    obs_sceneitem_addref(item);
    static_cast<std::vector<obs_sceneitem_t *> *>(data)->push_back(item);
    return true;
  }, &items);
  std::vector<bool> used(items.size(), false);
  std::vector<obs_sceneitem_t *> ordered;
  for (const auto &layer : layers) {
    obs_source_t *child = sourceByUuid(layer.sourceUuid);
    if (!child)
      continue; // Gone from OBS: the layer waits until it comes back.
    obs_sceneitem_t *item = nullptr;
    for (size_t i = 0; i < items.size() && !item; ++i)
      if (!used[i] && obs_sceneitem_get_source(items[i]) == child) {
        used[i] = true;
        item = items[i];
      }
    if (!item) {
      item = obs_scene_add(scene, child);
      if (item) {
        obs_sceneitem_addref(item); // Released with the others below.
        items.push_back(item);
        used.push_back(true);
      }
    }
    obs_source_release(child);
    if (!item)
      continue;
    obs_transform_info info{};
    vec2_set(&info.pos, float(layer.rect.x()), float(layer.rect.y()));
    vec2_set(&info.scale, 1.0f, 1.0f);
    info.alignment = OBS_ALIGN_LEFT | OBS_ALIGN_TOP;
    info.bounds_type = layer.fit == QStringLiteral("stretch") ? OBS_BOUNDS_STRETCH
                     : layer.fit == QStringLiteral("fill")    ? OBS_BOUNDS_SCALE_OUTER
                                                              : OBS_BOUNDS_SCALE_INNER;
    info.bounds_alignment = OBS_ALIGN_CENTER;
    vec2_set(&info.bounds, float(layer.rect.width()), float(layer.rect.height()));
    info.crop_to_bounds = true; // "Fill" stays inside its rectangle.
    obs_sceneitem_set_info2(item, &info);
    const obs_sceneitem_crop crop{layer.crop.left(), layer.crop.top(), layer.crop.right(), layer.crop.bottom()};
    obs_sceneitem_set_crop(item, &crop);
    obs_sceneitem_set_visible(item, true);
    ordered.push_back(item);
  }
  for (size_t i = 0; i < items.size(); ++i)
    if (!used[i])
      obs_sceneitem_remove(items[i]);
  for (size_t i = 0; i < ordered.size(); ++i)
    obs_sceneitem_set_order_position(ordered[i], int(i));
  for (auto *item : items)
    obs_sceneitem_release(item);
}
void ObsVideoEngine::releaseWideScenes()
{
  for (auto *scene : wide_)
    obs_source_release(scene);
  wide_.clear();
}
void ObsVideoEngine::show(VideoChannel &c, const Assignment &route, bool live, const OutputMapping &mapping,
                          bool viaTransition)
{
  auto &o = channel(c);
  o.canvas = mapping.canvas;
  if (viaTransition && o.transition && !shuttingDown_) {
    fitTransition(o.transition, o.canvas);
    // Only corrects what the transition is heading for: a TAKE in progress already points at
    // the new route, so it goes on undisturbed. A removed source is never kept.
    obs_source_t *expected = sourceFor(route);
    obs_source_t *current = obs_transition_get_active_source(o.transition);
    if (current != expected)
      obs_transition_set(o.transition, expected);
    obs_source_release(current);
    obs_source_release(expected);
    // The transition is only shown: activating it would activate both its sides as a TAKE
    // starts. The engine keeps what is on air active itself; a TAKE moves that at its end.
    o.bus->set(o.transition, live, false, false, mapping, false);
    if (!o.taking) {
      obs_source_t *onAir = live ? obs_transition_get_active_source(o.transition) : nullptr;
      holdActive(o, onAir);
      obs_source_release(onAir);
    }
    return;
  }
  const bool program = route.sourceUuid == programRoute();
  // A source no longer among the inputs is missing: holding it would keep it alive in OBS.
  auto *s = program ? nullptr : sourceByUuid(route.sourceUuid);
  // On air means active, as on Program: videos play and tallies see it (see RenderFrame).
  o.bus->set(s, live, route.black, program, mapping, true);
  obs_source_release(s);
}
void ObsVideoEngine::showPreview(VideoChannel &c, const Assignment *route)
{
  // Preview sources are only shown, so only held, while a multiviewer can display them.
  obs_source_t *s = route ? sourceFor(*route) : nullptr;
  channel(c).previewBus->set(s, route != nullptr, s == nullptr);
  obs_source_release(s);
}
void ObsVideoEngine::holdActive(ObsChannel &o, obs_source_t *source)
{
  if (o.activeHold == source)
    return;
  // The new one first: a source on air before and after never drops to inactive.
  obs_source_t *next = source ? obs_source_get_ref(source) : nullptr;
  if (next)
    obs_source_inc_active(next);
  if (o.activeHold) {
    obs_source_dec_active(o.activeHold);
    obs_source_release(o.activeHold);
  }
  o.activeHold = next;
}
void ObsVideoEngine::clear(VideoChannel &c, bool live)
{
  auto &o = channel(c);
  releaseCue(o, true);
  holdActive(o, nullptr);
  o.taking = false;
  o.bus->set(nullptr, live, true);
  o.previewBus->set(nullptr, false, true);
  o.bus->setPattern(TestPattern::None, nullptr, nullptr, 0);
}
void ObsVideoEngine::setTestPattern(VideoChannel &c, TestPattern pattern, int number, const QString &info)
{
  auto &o = channel(c);
  if (pattern == TestPattern::None || shuttingDown_) {
    o.bus->setPattern(TestPattern::None, nullptr, nullptr, 0);
    return;
  }
  // One colour per output, so that screens side by side tell themselves apart. 0xAABBGGRR.
  static const uint32_t accents[] = {0xFF3AC0F5, 0xFF5BD44C, 0xFFE0904C, 0xFF4C52E0, 0xFFD45BC8, 0xFF3AE8E8, 0xFFE0D44C, 0xFF9C6BF0};
  const uint32_t accent = accents[size_t(std::max(0, number - 1)) % (sizeof(accents) / sizeof(accents[0]))];
  obs_source_t *big = label(QString::number(number), 256);
  obs_source_t *line = label(info, 64);
  o.bus->setPattern(pattern, big, line, accent);
  obs_source_release(big);
  obs_source_release(line);
}
bool ObsVideoEngine::freeze(VideoChannel &c, const QString &key)
{
  if (shuttingDown_)
    return false;
  // What the output draws now: its source, its transition (half-way through a TAKE, as seen),
  // or OBS's Program. Black stays black.
  const auto frame = std::atomic_load(&channel(c).bus->frame);
  obs_source_t *from = nullptr;
  if (frame && !frame->black) {
    if (frame->program) {
      if (!programSource_)
        programSource_ = obs_source_create_private(programSourceId, "EasyMatrix Program", nullptr);
      from = programSource_;
    } else if (frame->source && !obs_source_removed(frame->source)) {
      from = frame->source;
    }
  }
  uint32_t width = from ? obs_source_get_width(from) : 0;
  uint32_t height = from ? obs_source_get_height(from) : 0;
  if (from && obs_source_get_type(from) == OBS_SOURCE_TYPE_TRANSITION) {
    // As drawFrame(): a transition given a size draws in that frame.
    uint32_t tw = 0, th = 0;
    obs_transition_get_size(from, &tw, &th);
    if (tw && th) {
      width = tw;
      height = th;
    }
  }
  obs_source_t *still = createFreeze(from, width, height);
  if (!still)
    return false;
  releaseFreeze(key);
  frozen_.insert(key, still);
  return true;
}
void ObsVideoEngine::showFrozen(VideoChannel &c, const QString &key, const Assignment &behind, bool live,
                                const OutputMapping &mapping)
{
  auto &o = channel(c);
  o.canvas = mapping.canvas;
  obs_source_t *still = sourceByUuid(frozenRoute(key));
  // Drawn directly, never through the output's transition: the picture is taken from it.
  o.bus->set(still, live, still == nullptr, false, mapping, false);
  obs_source_release(still);
  if (!o.taking) {
    // A TAKE running behind moves what is held at its end, as without a freeze.
    obs_source_t *onAir = live ? sourceFor(behind) : nullptr;
    holdActive(o, onAir);
    obs_source_release(onAir);
  }
}
void ObsVideoEngine::releaseFreeze(const QString &key)
{
  obs_source_release(frozen_.take(key));
}
QVector<obs_source_t *> ObsVideoEngine::userTransitions() const
{
  QVector<obs_source_t *> result;
  if (useFrontend_) {
    obs_frontend_source_list list{};
    obs_frontend_get_transitions(&list);
    for (size_t i = 0; i < list.sources.num; ++i)
      if (obs_source_t *t = obs_source_get_ref(list.sources.array[i]))
        result.append(t);
    obs_frontend_source_list_free(&list);
  } else {
    for (auto *t : userTransitions_)
      if (obs_source_t *ref = obs_source_get_ref(t))
        result.append(ref);
  }
  return result;
}
void ObsVideoEngine::setUserTransitions(const QVector<obs_source_t *> &transitions)
{
  for (auto *t : userTransitions_)
    obs_source_release(t);
  userTransitions_.clear();
  if (shuttingDown_)
    return;
  for (auto *t : transitions)
    if (obs_source_t *ref = obs_source_get_ref(t))
      userTransitions_.append(ref);
  watchTransitions();
}
QStringList ObsVideoEngine::transitionNames() const
{
  QStringList names;
  for (auto *t : userTransitions()) {
    names.append(QString::fromUtf8(obs_source_get_name(t)));
    obs_source_release(t);
  }
  if (names.isEmpty())
    names = {QLatin1String(cutName), QLatin1String(fadeName)};
  return names;
}
QString ObsVideoEngine::currentTransitionName() const
{
  if (!useFrontend_)
    return labTransition_;
  QString name;
  if (obs_source_t *t = obs_frontend_get_current_transition()) {
    name = QString::fromUtf8(obs_source_get_name(t));
    obs_source_release(t);
  }
  return name;
}
bool ObsVideoEngine::transitionCuts(const QString &name) const
{
  bool cut = false, found = false;
  for (auto *t : userTransitions()) {
    if (!found && QString::fromUtf8(obs_source_get_name(t)) == name) {
      found = true;
      cut = std::string(obs_source_get_id(t)) == "cut_transition";
    }
    obs_source_release(t);
  }
  // Without the user's own list, the names attachTransition() falls back to.
  return found ? cut : name == QLatin1String(cutName);
}
void ObsVideoEngine::watchTransitions()
{
  if (shuttingDown_)
    return;
  // Only weak references: a transition the user deletes goes, and its watch with it.
  for (auto i = transitionWatches_.begin(); i != transitionWatches_.end();) {
    if (obs_weak_source_expired(i->origin)) {
      obs_weak_source_release(i->origin);
      for (auto *copy : i->copies)
        obs_weak_source_release(copy);
      i = transitionWatches_.erase(i);
      continue;
    }
    i->copies.erase(std::remove_if(i->copies.begin(), i->copies.end(), [](obs_weak_source_t *copy) {
      const bool gone = obs_weak_source_expired(copy);
      if (gone)
        obs_weak_source_release(copy);
      return gone;
    }), i->copies.end());
    ++i;
  }
  for (auto *t : userTransitions()) {
    const QString uuid = QString::fromUtf8(obs_source_get_uuid(t));
    if (!transitionWatches_.contains(uuid)) {
      signal_handler_t *handler = obs_source_get_signal_handler(t);
      signal_handler_connect(handler, "update", transitionUpdateEvent, this);
      signal_handler_connect(handler, "rename", transitionRenameEvent, this);
      transitionWatches_.insert(uuid, {obs_source_get_weak_source(t), {}});
    }
    obs_source_release(t);
  }
}
void ObsVideoEngine::refreshTransitions()
{
  watchTransitions();
}
void ObsVideoEngine::transitionUpdateEvent(void *data, calldata_t *call)
{
  // Any thread: libobs applies a video source's settings on the graphics thread.
  auto *self = static_cast<ObsVideoEngine *>(data);
  auto *source = static_cast<obs_source_t *>(calldata_ptr(call, "source"));
  if (!source)
    return;
  const QString uuid = QString::fromUtf8(obs_source_get_uuid(source));
  QMetaObject::invokeMethod(self, [self, uuid] { self->mirrorTransition(uuid); }, Qt::QueuedConnection);
}
void ObsVideoEngine::transitionRenameEvent(void *data, calldata_t *call)
{
  auto *self = static_cast<ObsVideoEngine *>(data);
  const QString from = QString::fromUtf8(calldata_string(call, "prev_name"));
  const QString to = QString::fromUtf8(calldata_string(call, "new_name"));
  QMetaObject::invokeMethod(self, [self, from, to] {
    if (!self->shuttingDown_)
      Q_EMIT self->transitionRenamed(from, to);
  }, Qt::QueuedConnection);
}
void ObsVideoEngine::mirrorTransition(const QString &uuid)
{
  if (shuttingDown_)
    return;
  const auto watch = transitionWatches_.find(uuid);
  if (watch == transitionWatches_.end())
    return;
  obs_source_t *origin = obs_weak_source_get_source(watch->origin);
  if (!origin)
    return;
  // The copies take the user's settings exactly, keys reset to default included: a plain
  // update would only merge. libobs applies them on its next frame, even during a TAKE.
  obs_data_t *settings = obs_source_get_settings(origin);
  for (auto i = watch->copies.begin(); i != watch->copies.end();) {
    if (obs_source_t *copy = obs_weak_source_get_source(*i)) {
      obs_source_reset_settings(copy, settings);
      obs_source_release(copy);
      ++i;
    } else {
      obs_weak_source_release(*i);
      i = watch->copies.erase(i);
    }
  }
  obs_data_release(settings);
  obs_source_release(origin);
}
void ObsVideoEngine::forgetTransitions()
{
  for (auto &watch : transitionWatches_) {
    if (obs_source_t *origin = obs_weak_source_get_source(watch.origin)) {
      signal_handler_t *handler = obs_source_get_signal_handler(origin);
      signal_handler_disconnect(handler, "update", transitionUpdateEvent, this);
      signal_handler_disconnect(handler, "rename", transitionRenameEvent, this);
      obs_source_release(origin);
    }
    obs_weak_source_release(watch.origin);
    for (auto *copy : watch.copies)
      obs_weak_source_release(copy);
  }
  transitionWatches_.clear();
  for (auto *t : userTransitions_)
    obs_source_release(t);
  userTransitions_.clear();
}
bool ObsVideoEngine::attachTransition(VideoChannel &c, const QString &name, const Assignment &onAir)
{
  auto &o = channel(c);
  if (o.transition)
    return true;
  if (shuttingDown_)
    return false;
  obs_source_t *t = nullptr;
  if (!name.isEmpty()) {
    // A private copy of the user's own transition, settings included: one per output,
    // because a transition runs between two sources at a time. It follows the user's
    // transition from then on: see mirrorTransition().
    watchTransitions();
    for (auto *user : userTransitions()) {
      if (!t && QString::fromUtf8(obs_source_get_name(user)) == name) {
        t = obs_source_duplicate(user, "EasyMatrix transition", true);
        // A transition that cannot be duplicated comes back as itself: nothing to follow.
        const auto watch = transitionWatches_.find(QString::fromUtf8(obs_source_get_uuid(user)));
        if (t && t != user && watch != transitionWatches_.end())
          watch->copies.append(obs_source_get_weak_source(t));
      }
      obs_source_release(user);
    }
  }
  if (!t) {
    const char *id = name == QLatin1String(cutName) ? "cut_transition" : "fade_transition";
    if (obs_source_get_display_name(id))
      t = obs_source_create_private(id, "EasyMatrix transition", nullptr);
  }
  if (t && obs_source_get_type(t) != OBS_SOURCE_TYPE_TRANSITION) {
    obs_source_release(t);
    t = nullptr;
  }
  if (!t) {
    blog(LOG_WARNING, "[EasyMatrix] No transition available: TAKE cuts");
    return false;
  }
  o.transition = t;
  fitTransition(t, o.canvas); // Before the first TAKE, which may start before the next show().
  obs_source_t *current = sourceFor(onAir);
  obs_transition_set(t, current);
  obs_source_release(current);
  return true;
}
bool ObsVideoEngine::hasTransition(const VideoChannel &c) const
{
  return channel(c).transition != nullptr;
}
void ObsVideoEngine::releaseTransition(VideoChannel &c)
{
  auto &o = channel(c);
  if (!o.transition)
    return;
  // Drops the sources at once: OBS checks at collection cleanup that none is still held.
  releaseCue(o, true);
  holdActive(o, nullptr);
  o.taking = false;
  forgetEnding(o.transition);
  obs_transition_clear(o.transition);
  obs_source_release(o.transition);
  o.transition = nullptr;
}
bool ObsVideoEngine::startTransition(VideoChannel &c, const Assignment &next, int durationMs)
{
  auto &o = channel(c);
  if (!o.transition)
    return false;
  obs_source_t *dest = sourceFor(next);
  // The outgoing source stays held active until the end. The incoming one is active too, so its
  // videos have a frame to enter with, but they are cued: paused on their first frames until
  // the TAKE ends. Videos already on air, or already playing, are left as they are.
  const auto frame = std::atomic_load(&o.bus->frame);
  const bool cueing = dest && frame && frame->live && !shuttingDown_;
  std::vector<obs_source_t *> media;
  if (cueing)
    collectMedia(dest, media);
  const bool started = obs_transition_start(o.transition, OBS_TRANSITION_MODE_AUTO, uint32_t(durationMs), dest);
  if (started && cueing) {
    releaseCue(o, false); // A TAKE over a TAKE: the newest one cues.
    std::vector<obs_source_t *> toCue;
    for (auto *m : media)
      if (!obs_source_active(m) && obs_source_media_get_state(m) != OBS_MEDIA_STATE_PLAYING) {
        o.cue.push_back(obs_source_get_ref(m));
        toCue.push_back(obs_source_get_ref(m));
      }
    {
      std::lock_guard<std::mutex> lock(endingMutex_);
      cueing_.insert(cueing_.end(), toCue.begin(), toCue.end());
    }
    o.incomingHold = obs_source_get_ref(dest);
    obs_source_inc_active(o.incomingHold);
  }
  obs_source_release(dest);
  o.taking = o.taking || started;
  if (started) {
    std::vector<obs_source_t *> stale;
    {
      std::lock_guard<std::mutex> lock(endingMutex_);
      if (std::find(ending_.begin(), ending_.end(), o.transition) == ending_.end())
        ending_.push_back(obs_source_get_ref(o.transition));
      // Ended but not yet settled, and started again: the new TAKE is what counts.
      for (auto i = ended_.begin(); i != ended_.end();)
        if (*i == o.transition) {
          stale.push_back(*i);
          i = ended_.erase(i);
        } else {
          ++i;
        }
    }
    for (auto *t : stale)
      obs_source_release(t);
  }
  return started;
}
float ObsVideoEngine::transitionTime(const VideoChannel &c) const
{
  const auto &o = channel(c);
  return o.transition ? obs_transition_get_time(o.transition) : -1.0f;
}
bool ObsVideoEngine::settleTransition(VideoChannel &c)
{
  // libobs ends a transition only once its audio has finished too, and only OBS's mixer
  // advances that: a private transition would stay half-way for ever. At its end the picture
  // is already the new source alone, so setting that source changes nothing on screen.
  auto &o = channel(c);
  if (!o.transition)
    return true;
  bool ended = false;
  bool running = false;
  obs_source_t *seen = nullptr;
  {
    std::lock_guard<std::mutex> lock(endingMutex_);
    if (const auto i = std::find(ended_.begin(), ended_.end(), o.transition); i != ended_.end()) {
      seen = *i;
      ended_.erase(i);
      ended = true;
    } else {
      running = std::find(ending_.begin(), ending_.end(), o.transition) != ending_.end();
    }
  }
  obs_source_release(seen);
  if (running)
    return false; // tickTransitions() ends it, at the start of a frame.
  if (!ended) {
    // Not started by startTransition(): ended here, as before.
    if (obs_transition_get_time(o.transition) < 1.0f)
      return false;
    obs_source_t *current = obs_transition_get_active_source(o.transition);
    obs_transition_set(o.transition, current);
    obs_source_release(current);
  }
  obs_source_t *target = obs_transition_get_active_source(o.transition);
  // Now the new source is on air alone: it stays active, and its cued videos start.
  o.taking = false;
  const auto frame = std::atomic_load(&o.bus->frame);
  holdActive(o, frame && frame->live ? target : nullptr); // Before the incoming hold goes.
  releaseCue(o, true);
  obs_source_release(target);
  return true;
}
Projector *ObsVideoEngine::createProjector(VideoChannel &c, QScreen *screen, const QString &name)
{
  return new Projector(channel(c).bus, screen, name);
}
void ObsVideoEngine::retireWindow(Projector *projector)
{
  // libobs-opengl may have queued an update on the main dispatch queue. It still reaches the
  // native view, which would crash if the window were gone, and it recreates a texture for the
  // surface, which leaks if the surface were gone. So both wait for the queue to empty: a short
  // delay lets a frame in flight finish, and the FIFO queue then runs after what it queued.
  retired_.removeAll(QPointer<Projector>());
  if (shuttingDown_) {
    projector->shutdownDisplay();
    projector->deleteLater();
    return;
  }
  retired_.append(projector);
  QTimer::singleShot(100, projector, [projector] {
#ifdef __APPLE__
    dispatch_async_f(dispatch_get_main_queue(), new QPointer<Projector>(projector), [](void *context) {
      auto *guard = static_cast<QPointer<Projector> *>(context);
      if (*guard) {
        (*guard)->shutdownDisplay();
        (*guard)->deleteLater();
      }
      delete guard;
    });
#else
    projector->shutdownDisplay();
    projector->deleteLater();
#endif
  });
}
Multiview *ObsVideoEngine::createMultiview(QScreen *screen, bool onTop)
{
  // On top means over OBS's main window, not over every window: its dialogs go over it.
  QWidget *main = !onTop ? nullptr : useFrontend_ ? static_cast<QWidget *>(obs_frontend_get_main_window()) : labMainWindow_.data();
  // Fullscreen on another screen: nothing of OBS's is under it, so nothing to stay over. On
  // Windows an owned window also hides with its owner, which a projector on its own screen must not.
  if (main && screen && main->screen() != screen)
    main = nullptr;
  return new Multiview(screen, main);
}
obs_source_t *ObsVideoEngine::label(const QString &text, int size)
{
  const QString key = size == 48 ? text : QStringLiteral("%1\x1f%2").arg(size).arg(text);
  if (auto *cached = labels_.value(key))
    return obs_source_get_ref(cached);
  if (labels_.size() > 128) {
    // Layouts hold their own references: only the cache is emptied.
    for (auto *l : labels_)
      obs_source_release(l);
    labels_.clear();
  }
#ifdef _WIN32
  static const char *ids[] = {"text_gdiplus_v3", "text_gdiplus_v2", "text_gdiplus"};
  static const char *face = "Arial";
#else
  static const char *ids[] = {"text_ft2_source_v2", "text_ft2_source"};
  static const char *face = "Helvetica";
#endif
  const char *id = nullptr;
  for (const auto *candidate : ids)
    if (obs_source_get_display_name(candidate)) {
      id = candidate;
      break;
    }
  if (!id)
    return nullptr; // Tiles without names, still with their coloured borders.
  obs_data_t *settings = obs_data_create();
  obs_data_t *font = obs_data_create();
  obs_data_set_string(font, "face", face);
  obs_data_set_int(font, "size", size);
  obs_data_set_obj(settings, "font", font);
  obs_data_set_string(settings, "text", text.toUtf8().constData());
  obs_source_t *created = obs_source_create_private(id, "EasyMatrix label", settings);
  obs_data_release(font);
  obs_data_release(settings);
  if (!created)
    return nullptr;
  labels_.insert(key, created);
  return obs_source_get_ref(created);
}
std::shared_ptr<SourceCapture> ObsVideoEngine::captureFor(const QString &uuid)
{
  // One capture per source, whatever the tiles, windows and previews showing it.
  if (uuid.isEmpty())
    return nullptr;
  if (auto capture = captures_.value(uuid).lock())
    return capture;
  obs_source_t *wide = wide_.value(uuid);
  obs_source_t *source = wide ? obs_source_get_ref(wide) : isWideRoute(uuid) ? nullptr : obs_get_source_by_uuid(uuid.toUtf8().constData());
  if (!source)
    return nullptr;
  auto capture = std::make_shared<SourceCapture>(source);
  obs_source_release(source);
  for (auto i = captures_.begin(); i != captures_.end();)
    i = i.value().expired() ? captures_.erase(i) : std::next(i);
  captures_.insert(uuid, capture);
  return capture;
}
std::shared_ptr<RenderBus> ObsVideoEngine::sourceBus(const QString &uuid)
{
  // One bus per source, shared by every tile, window and preview that shows it.
  if (uuid.isEmpty())
    return nullptr;
  if (auto bus = sourceBuses_.value(uuid).lock())
    return bus;
  // A custom scene is EasyMatrix's own private scene; anything else, OBS's.
  obs_source_t *wide = wide_.value(uuid);
  obs_source_t *source = wide ? obs_source_get_ref(wide) : isWideRoute(uuid) ? nullptr : obs_get_source_by_uuid(uuid.toUtf8().constData());
  if (!source)
    return nullptr;
  auto bus = std::make_shared<RenderBus>();
  bus->set(source, true, false); // Shown, as in OBS's own multiview; never made active.
  obs_source_release(source);
  for (auto i = sourceBuses_.begin(); i != sourceBuses_.end();)
    i = i.value().expired() ? sourceBuses_.erase(i) : std::next(i);
  sourceBuses_.insert(uuid, bus);
  return bus;
}
MultiviewPreview *ObsVideoEngine::createMultiviewPreview(QWidget *parent)
{
  return new MultiviewPreview(parent);
}
void ObsVideoEngine::setMultiviewTiles(MultiviewTarget &view, const MultiviewPlan &plan)
{
  if (shuttingDown_)
    return;
  auto layout = std::make_shared<MultiviewLayout>();
  const bool grid = plan.columns > 0 && plan.rows > 0;
  if (grid) {
    layout->columns = plan.columns;
    layout->rows = plan.rows;
    layout->editing = plan.editing;
    layout->selected = plan.selected;
  }
  prepared_ = plan.prepared;
  const auto next = nextOnAir();
  QStringList watched, tallied;
  obs_video_info video{};
  const bool hasVideo = obs_get_video_info(&video);
  for (const auto &tile : plan.tiles) {
    MultiviewCell cell;
    QSize resolution = tile.resolution;
    if (tile.kind == MultiviewTile::Kind::Program) {
      // OBS's Program as OBS outputs it, transitions included; its preview is the scene that comes next.
      if (!obsProgramBus_) {
        obsProgramBus_ = std::make_shared<RenderBus>();
        obsProgramBus_->set(nullptr, true, false, true);
      }
      if (grid && tile.previewOnly) {
        cell.program = sourceBus(tile.previewScene);
        // Light too, but at every frame: the next scene is watched for its moves.
        cell.capture = captureFor(tile.previewScene);
        cell.maxHeight = plan.tileHeight;
      } else {
        cell.program = obsProgramBus_;
        cell.obsProgram = true;
        if (tile.withPreview) {
          cell.preview = sourceBus(tile.previewScene);
          if (!cell.preview)
            cell.preview = std::make_shared<RenderBus>(); // Nothing comes next: the tile stays, empty.
        }
      }
      if (resolution.isEmpty() && hasVideo)
        resolution = QSize(int(video.base_width), int(video.base_height));
    } else if (tile.kind == MultiviewTile::Kind::Source) {
      cell.program = sourceBus(tile.sourceUuid); // Holds it shown; the capture draws it.
      cell.capture = captureFor(tile.sourceUuid);
      cell.divisor = plan.tileDivisor;
      cell.maxHeight = plan.tileHeight;
      if (obs_source_t *wide = wide_.value(tile.sourceUuid))
        resolution = QSize(int(obs_source_get_width(wide)), int(obs_source_get_height(wide)));
      else if (resolution.isEmpty())
        resolution = sourceSize(tile.sourceUuid);
      // At its own proportions: a 32:9 custom scene is not squeezed into a 16:9 tile.
      if (!resolution.isEmpty())
        cell.aspect = float(resolution.width()) / float(resolution.height());
    } else if (tile.channel) {
      const auto &o = channel(*tile.channel);
      cell.program = grid && tile.previewOnly ? o.previewBus : o.bus;
      cell.preview = !grid && tile.withPreview ? o.previewBus : nullptr;
      if (tile.kind == MultiviewTile::Kind::Canvas && !tile.canvasSize.isEmpty()) {
        cell.canvas = true;
        cell.aspect = float(tile.canvasSize.width()) / float(tile.canvasSize.height());
        // The leader's picture placed on the whole canvas, as all the members together show it.
        cell.placement.canvas.canvas = tile.canvasSize;
        cell.placement.canvas.rect = QRect(QPoint(0, 0), tile.canvasSize);
        cell.placement.canvas.fit = tile.canvasFit;
        for (const auto &m : tile.members) {
          MultiviewCell::Member member;
          member.bus = m.channel ? channel(*m.channel).bus : nullptr;
          member.x = float(m.rect.x()) / float(tile.canvasSize.width());
          member.y = float(m.rect.y()) / float(tile.canvasSize.height());
          member.width = float(m.rect.width()) / float(tile.canvasSize.width());
          member.height = float(m.rect.height()) / float(tile.canvasSize.height());
          member.label = label(m.label, 32);
          cell.members.push_back(member);
        }
      }
    }
    cell.onAir = tile.onAir;
    cell.pending = tile.pending;
    cell.previewOnly = grid && tile.previewOnly;
    cell.showTally = tile.showTally;
    if (tile.kind == MultiviewTile::Kind::Source) {
      const QChar tally = tallyOf(tile.sourceUuid, next);
      cell.onAir = tally == QLatin1Char('R');
      cell.previewTally = tally == QLatin1Char('G');
      tallied.append(tile.sourceUuid);
    }
    if (grid) {
      cell.x = tile.area.x();
      cell.y = tile.area.y();
      cell.w = std::max(1, tile.area.width());
      cell.h = std::max(1, tile.area.height());
    }
    QString name = tile.programLabel;
    if (tile.showResolution && !resolution.isEmpty())
      name += QStringLiteral(" · %1×%2").arg(resolution.width()).arg(resolution.height());
    if (!name.isEmpty())
      cell.programLabel = label(name);
    if (!grid && tile.withPreview)
      cell.previewLabel = label(tile.previewLabel);
    // The indicators, from the MultiMonitor plugin.
    if (tile.kind == MultiviewTile::Kind::Stats || tile.kind == MultiviewTile::Kind::Clock) {
      if (tile.kind == MultiviewTile::Kind::Stats) {
        if (!stats_)
          stats_ = std::make_unique<StatsMonitor>();
        cell.panel = stats_->panel();
      } else {
        if (!clock_)
          clock_ = std::make_unique<ClockMonitor>();
        cell.panel = clock_->panel();
      }
      cell.aspect = float(PanelTexture::width) / float(PanelTexture::height);
      cell.showTally = false;
    }
    if (tile.showAudio && !tile.watched.isEmpty())
      cell.meter = meterFor(tile.watched);
    if (tile.showSignal) {
      cell.signalShown = true;
      cell.signal = signalOf(tile.watched);
      if (cell.signal != Signal::Ok)
        cell.notice = label(signalText(cell.signal));
      watched.append(tile.watched);
    }
    layout->cells.push_back(cell);
  }
  for (auto *source : next)
    obs_source_release(source);
  watched_.insert(&view, watched);
  tallied_.insert(&view, tallied);
  view.setTiles(std::move(layout));
}
void ObsVideoEngine::clearMultiview(MultiviewTarget &view)
{
  // Drawing has stopped already (retire() removes the draw callback), so the labels can go
  // now: the window itself is only deleted later, possibly after libobs is gone.
  view.setTiles(nullptr);
  watched_.remove(&view);
  tallied_.remove(&view);
}
QString ObsVideoEngine::signalText(Signal signal)
{
  switch (signal) {
  case Signal::NoSignal: return text("Signal.None");
  case Signal::Error: return text("Signal.Error");
  case Signal::Stopped: return text("Signal.Stopped");
  case Signal::Missing: return text("Signal.Missing");
  case Signal::Ok: break;
  }
  return {};
}
Signal ObsVideoEngine::signalOf(const QString &uuid) const
{
  // Nothing watched (black), OBS's Program and EasyMatrix's own scenes always have a picture.
  if (uuid.isEmpty() || uuid == programRoute() || wide_.contains(uuid))
    return Signal::Ok;
  obs_source_t *source = obs_get_source_by_uuid(uuid.toUtf8().constData());
  if (!source || obs_source_removed(source)) {
    obs_source_release(source);
    return Signal::Missing;
  }
  Signal signal = Signal::Ok;
  if (obs_source_get_type(source) != OBS_SOURCE_TYPE_SCENE) {
    if (obs_source_get_output_flags(source) & OBS_SOURCE_CONTROLLABLE_MEDIA) {
      switch (obs_source_media_get_state(source)) {
      case OBS_MEDIA_STATE_ERROR: signal = Signal::Error; break;
      case OBS_MEDIA_STATE_ENDED:
      case OBS_MEDIA_STATE_STOPPED: signal = Signal::Stopped; break;
      default: break;
      }
    }
    // An async source that stops sending frames (a capture that lost its device) gives no size.
    if (signal == Signal::Ok && (!obs_source_get_width(source) || !obs_source_get_height(source)))
      signal = Signal::NoSignal;
  }
  obs_source_release(source);
  return signal;
}
QString ObsVideoEngine::multiviewSignals() const
{
  QString letters;
  for (const auto &list : watched_)
    for (const auto &uuid : list)
      letters += QLatin1Char("ONESM"[int(signalOf(uuid))]);
  // The tallies too: a source goes on or off air with no event (an item shown or hidden, the end
  // of a transition, OBS's or a TAKE's), and the multiviewer must follow.
  if (tallied_.isEmpty())
    return letters;
  const auto next = nextOnAir();
  for (const auto &list : tallied_)
    for (const auto &uuid : list)
      letters += tallyOf(uuid, next);
  for (auto *source : next)
    obs_source_release(source);
  return letters;
}
namespace {
// Whether target shows in scene: a visible item of it, or of a scene or group in it, at any
// depth, as OBS decides what a scene makes active. Hidden items do not count.
bool showsIn(obs_source_t *scene, obs_source_t *target, int depth)
{
  if (!scene || depth > 16) // OBS refuses scenes in themselves; this only guards against a loop.
    return false;
  obs_scene_t *s = obs_scene_from_source(scene);
  if (!s)
    s = obs_group_from_source(scene);
  if (!s)
    return false;
  struct Search {
    obs_source_t *target;
    int depth;
    bool found = false;
  } search{target, depth};
  obs_scene_enum_items(s, [](obs_scene_t *, obs_sceneitem_t *item, void *data) {
    auto *find = static_cast<Search *>(data);
    if (!obs_sceneitem_visible(item))
      return true;
    obs_source_t *child = obs_sceneitem_get_source(item);
    find->found = child == find->target || showsIn(child, find->target, find->depth + 1);
    return !find->found;
  }, &search);
  return search.found;
}
} // namespace
obs_source_t *ObsVideoEngine::studioPreviewSource() const
{
  if (useFrontend_)
    return obs_frontend_preview_program_mode_active() ? obs_frontend_get_current_preview_scene() : nullptr;
  if (!labStudio_ || labPreviewScene_.isEmpty())
    return nullptr;
  return obs_get_source_by_uuid(labPreviewScene_.toUtf8().constData());
}
std::vector<obs_source_t *> ObsVideoEngine::nextOnAir() const
{
  std::vector<obs_source_t *> next;
  if (obs_source_t *studio = studioPreviewSource())
    next.push_back(studio);
  for (const auto &uuid : prepared_)
    if (obs_source_t *source = wide_.value(uuid) ? obs_source_get_ref(wide_.value(uuid)) : obs_get_source_by_uuid(uuid.toUtf8().constData()))
      next.push_back(source);
  return next;
}
QChar ObsVideoEngine::tallyOf(const QString &uuid, const std::vector<obs_source_t *> &next) const
{
  obs_source_t *source = uuid.isEmpty()   ? nullptr
                       : wide_.value(uuid) ? obs_source_get_ref(wide_.value(uuid))
                                           : obs_get_source_by_uuid(uuid.toUtf8().constData());
  if (source && obs_source_removed(source)) {
    obs_source_release(source); // Deleted, though something may still hold it: not on air.
    source = nullptr;
  }
  QChar tally = QLatin1Char('-');
  // On air anywhere: OBS's Program, or an output, which makes what it shows active.
  if (source && obs_source_active(source))
    tally = QLatin1Char('R');
  // Else next: OBS's Studio preview or what the next TAKE puts on air, that scene or source, or
  // anything visible in it, nested scenes included.
  else if (source && std::any_of(next.begin(), next.end(), [&](obs_source_t *n) { return n == source || showsIn(n, source, 0); }))
    tally = QLatin1Char('G');
  obs_source_release(source);
  return tally;
}
bool ObsVideoEngine::hasAudio(const QString &uuid) const
{
  if (uuid == programRoute())
    return true;
  if (uuid.isEmpty() || wide_.contains(uuid))
    return false;
  obs_source_t *source = obs_get_source_by_uuid(uuid.toUtf8().constData());
  const bool audio = source && (obs_source_get_output_flags(source) & OBS_SOURCE_AUDIO);
  obs_source_release(source);
  return audio;
}
std::shared_ptr<AudioMeter> ObsVideoEngine::meterFor(const QString &uuid)
{
  // One meter per source, shared by every tile that shows it; Program's is the mix of track 1.
  if (auto existing = meters_.value(uuid).lock())
    return existing;
  std::shared_ptr<AudioMeter> meter;
  if (uuid == programRoute()) {
    meter = AudioMeter::forProgram();
  } else if (!wide_.contains(uuid)) {
    obs_source_t *source = obs_get_source_by_uuid(uuid.toUtf8().constData());
    meter = AudioMeter::forSource(source);
    obs_source_release(source);
  }
  if (meter)
    meters_.insert(uuid, meter);
  else
    meters_.remove(uuid);
  return meter;
}
QSize ObsVideoEngine::canvasSize() const
{
  obs_video_info video{};
  if (!obs_get_video_info(&video))
    return {};
  return {int(video.base_width), int(video.base_height)};
}
QString ObsVideoEngine::version() const
{
  return QString::fromUtf8(obs_get_version_string());
}
void ObsVideoEngine::setSleepInhibited(bool inhibited)
{
  if (sleepInhibit_ && inhibited != sleepActive_) {
    os_inhibit_sleep_set_active(sleepInhibit_, inhibited);
    sleepActive_ = inhibited;
  }
}
void ObsVideoEngine::shutdown()
{
  if (shuttingDown_)
    return;
  shuttingDown_ = true;
  obs_remove_tick_callback(tickTransitions, this); // Waits for a tick in progress.
  forgetEnding(nullptr);
  for (const auto *signal : sourceSignals)
    signal_handler_disconnect(obs_get_signal_handler(), signal, sourceEvent, this);
  forgetInputs();
  forgetTransitions();
  releaseWideScenes();
  for (auto *still : frozen_)
    obs_source_release(still);
  frozen_.clear();
  obs_source_release(programSource_);
  programSource_ = nullptr;
  // The panels' textures, while libobs is still there.
  if (stats_)
    stats_->shutdown();
  if (clock_)
    clock_->shutdown();
  watched_.clear();
  tallied_.clear();
  prepared_.clear();
  releaseProbes();
  for (const auto &weak : captures_)
    if (auto capture = weak.lock())
      capture->release();
  captures_.clear();
  // Sources a multiviewer still shows are let go before libobs goes, whoever holds the bus.
  for (const auto &weak : sourceBuses_)
    if (auto bus = weak.lock())
      bus->set(nullptr, false, false);
  sourceBuses_.clear();
  for (auto *label : labels_)
    obs_source_release(label);
  labels_.clear();
  // GPU surfaces must not outlive the shutdown of OBS, however recent their retirement.
  for (const auto &projector : retired_)
    if (projector)
      projector->shutdownDisplay();
  retired_.clear();
  if (sleepInhibit_) {
    os_inhibit_sleep_set_active(sleepInhibit_, false);
    os_inhibit_sleep_destroy(sleepInhibit_);
    sleepInhibit_ = nullptr;
    sleepActive_ = false;
  }
}

QString ObsVideoEngine::programScene() const
{
  if (!useFrontend_)
    return labProgram_ ? labProgramScene_ : QString();
  // What OBS's main output really shows, or is transitioning to. Not the frontend's current
  // scene: in Studio Mode OBS records a scene asked for during a transition as on air even
  // though it refuses to transition to it.
  obs_source_t *output = obs_get_output_source(0);
  if (output && obs_source_get_type(output) == OBS_SOURCE_TYPE_TRANSITION) {
    obs_source_t *active = obs_transition_get_active_source(output);
    obs_source_release(output);
    output = active;
  }
  if (!output)
    return publicScene(obs_frontend_get_current_scene());
  return publicScene(output);
}
QSize ObsVideoEngine::sourceSize(const QString &uuid) const
{
  if (uuid.isEmpty() || isWideRoute(uuid) || shuttingDown_)
    return {};
  obs_source_t *source = obs_get_source_by_uuid(uuid.toUtf8().constData());
  QSize size = source ? QSize(int(obs_source_get_width(source)), int(obs_source_get_height(source))) : QSize();
  if (!size.isEmpty()) {
    knownSizes_.insert(uuid, size); // Kept for when it stops: a media that ended has no size.
  } else if (knownSizes_.contains(uuid)) {
    size = knownSizes_.value(uuid);
  } else if (source) {
    const_cast<ObsVideoEngine *>(this)->probeSize(source, uuid);
  }
  obs_source_release(source);
  return size;
}
void ObsVideoEngine::probeSize(obs_source_t *source, const QString &uuid)
{
  // A media source that is not playing has no frame, so no size. A private copy of it, muted
  // and never on air, opens the same file and plays just long enough to give its first frame:
  // the user's own source is not touched, nor heard. Local files only, once per source.
  if (probes_.contains(uuid) || probed_.contains(uuid) || std::strcmp(obs_source_get_unversioned_id(source), "ffmpeg_source") != 0)
    return;
  probed_.insert(uuid);
  obs_data_t *settings = obs_source_get_settings(source);
  const bool local = obs_data_get_bool(settings, "is_local_file") && *obs_data_get_string(settings, "local_file");
  obs_data_t *copy = obs_data_create();
  if (local) {
    obs_data_apply(copy, settings);
    obs_data_set_bool(copy, "close_when_inactive", false);
    obs_data_set_bool(copy, "restart_on_activate", false); // Plays as soon as it is open.
    obs_data_set_bool(copy, "looping", false);
  }
  obs_data_release(settings);
  if (local) {
    obs_source_t *probe = obs_source_create_private("ffmpeg_source", "EasyMatrix size probe", copy);
    if (probe) {
      obs_source_set_muted(probe, true); // New private sources are not monitored either.
      obs_source_inc_showing(probe);     // Shown, never active: OBS's player decodes, nothing is heard.
      probes_.insert(uuid, {probe, os_gettime_ns()});
      probeTimer_.start();
    }
  }
  obs_data_release(copy);
}
void ObsVideoEngine::checkProbes()
{
  constexpr uint64_t patience = 5'000'000'000; // A file that gives no frame by then never will.
  const uint64_t now = os_gettime_ns();
  QStringList known;
  for (auto i = probes_.begin(); i != probes_.end();) {
    const QSize size(int(obs_source_get_width(i->source)), int(obs_source_get_height(i->source)));
    if (size.isEmpty() && now - i->started < patience) {
      ++i;
      continue;
    }
    if (!size.isEmpty()) {
      knownSizes_.insert(i.key(), size);
      known.append(i.key());
    }
    obs_source_dec_showing(i->source);
    obs_source_release(i->source);
    i = probes_.erase(i);
  }
  if (probes_.isEmpty())
    probeTimer_.stop();
  if (!known.isEmpty())
    Q_EMIT sourceSizesKnown();
}
void ObsVideoEngine::releaseProbes()
{
  probeTimer_.stop();
  for (const auto &p : probes_) {
    obs_source_dec_showing(p.source);
    obs_source_release(p.source);
  }
  probes_.clear();
}
bool ObsVideoEngine::programBusy() const
{
  if (!useFrontend_)
    return studioMode() && labBusy_;
  if (!obs_frontend_preview_program_mode_active())
    return false; // Outside Studio Mode OBS takes a new scene at once, from where it is.
  obs_source_t *output = obs_get_output_source(0);
  bool busy = false;
  if (output && obs_source_get_type(output) == OBS_SOURCE_TYPE_TRANSITION) {
    const float t = obs_transition_get_time(output); // The same test as OBS's.
    busy = t > 0.0f && t < 1.0f;
  }
  obs_source_release(output);
  return busy;
}
QString ObsVideoEngine::publicScene(obs_source_t *scene)
{
  // Studio Mode may put a private duplicate on air ("Duplicate scene"): the scene the user
  // knows, and the matrix lists, is the public one of the same name.
  if (scene && obs_obj_is_private(scene)) {
    obs_source_t *named = obs_get_source_by_name(obs_source_get_name(scene));
    obs_source_release(scene);
    scene = named;
  }
  const QString uuid = scene ? QString::fromUtf8(obs_source_get_uuid(scene)) : QString();
  obs_source_release(scene);
  return uuid;
}
bool ObsVideoEngine::studioMode() const
{
  return useFrontend_ ? obs_frontend_preview_program_mode_active() : labProgram_ && labStudio_;
}
QString ObsVideoEngine::studioPreviewScene() const
{
  if (!useFrontend_)
    return studioMode() ? labPreviewScene_ : QString();
  if (!obs_frontend_preview_program_mode_active())
    return {};
  return publicScene(obs_frontend_get_current_preview_scene());
}
void ObsVideoEngine::setProgramScene(const QString &uuid)
{
  if (shuttingDown_ || uuid.isEmpty())
    return;
  if (!useFrontend_) {
    if (labProgram_ && labProgramScene_ != uuid) {
      labProgramScene_ = uuid;
      Q_EMIT programChanged();
    }
    return;
  }
  // As obs-websocket does: in Studio Mode too, this transitions Program to the scene.
  obs_source_t *scene = obs_get_source_by_uuid(uuid.toUtf8().constData());
  if (scene && obs_source_get_type(scene) == OBS_SOURCE_TYPE_SCENE)
    obs_frontend_set_current_scene(scene);
  obs_source_release(scene);
}
void ObsVideoEngine::setStudioPreviewScene(const QString &uuid)
{
  if (shuttingDown_ || uuid.isEmpty() || !studioMode())
    return;
  if (!useFrontend_) {
    if (labPreviewScene_ != uuid) {
      labPreviewScene_ = uuid;
      Q_EMIT programChanged();
    }
    return;
  }
  obs_source_t *scene = obs_get_source_by_uuid(uuid.toUtf8().constData());
  if (scene && obs_source_get_type(scene) == OBS_SOURCE_TYPE_SCENE)
    obs_frontend_set_current_preview_scene(scene);
  obs_source_release(scene);
}
void ObsVideoEngine::takeStudio()
{
  if (shuttingDown_ || !studioMode())
    return;
  if (!useFrontend_) {
    // OBS swaps them in Studio Mode.
    std::swap(labProgramScene_, labPreviewScene_);
    Q_EMIT programChanged();
    return;
  }
  obs_frontend_preview_program_trigger_transition();
}
void ObsVideoEngine::setLabProgram(bool enabled, bool studio)
{
  if (useFrontend_)
    return;
  labProgram_ = enabled;
  labStudio_ = enabled && studio;
  if (!labStudio_)
    labPreviewScene_.clear();
  labBusy_ = false;
  Q_EMIT programChanged();
}
void ObsVideoEngine::setLabProgramBusy(bool busy)
{
  if (useFrontend_ || busy == labBusy_)
    return;
  labBusy_ = busy;
  if (!busy)
    Q_EMIT programChanged(); // As OBS's SCENE_CHANGED at the end of a transition.
}

void handleFrontendEvent(MatrixController &controller, obs_frontend_event type)
{
  switch (type) {
  case OBS_FRONTEND_EVENT_FINISHED_LOADING:
  case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
    controller.refreshSources();
    controller.refreshTransitions();
    // QuickOverlay and TimeManager load after EasyMatrix, and change with the collection too:
    // the presets' titles and timers are looked up again.
    if (auto *link = controller.suiteLink())
      Q_EMIT link->changed();
    break;
  case OBS_FRONTEND_EVENT_SCENE_LIST_CHANGED:
    controller.refreshSources();
    break;
  case OBS_FRONTEND_EVENT_TRANSITION_LIST_CHANGED:
    controller.refreshTransitions();
    controller.hostTransitionChanged(); // EasyMatrix's own may be gone: back to Follow Program.
    break;
  case OBS_FRONTEND_EVENT_TRANSITION_CHANGED:
    controller.hostTransitionChanged(); // Followed when the TAKE follows Program's.
    break;
  case OBS_FRONTEND_EVENT_SCENE_CHANGED:
  case OBS_FRONTEND_EVENT_PREVIEW_SCENE_CHANGED:
  case OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED:
  case OBS_FRONTEND_EVENT_STUDIO_MODE_DISABLED:
    // Program changed in OBS, by EasyMatrix or by hand: the Program column follows.
    Q_EMIT controller.engine()->programChanged();
    break;
  case OBS_FRONTEND_EVENT_TRANSITION_DURATION_CHANGED:
    // The duration is shared: changed in OBS, the panel shows it at once.
    Q_EMIT controller.viewChanged();
    break;
  case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP:
    // Not on SCENE_COLLECTION_CHANGING: OBS saves the outgoing collection after that
    // event, so clearing there would overwrite its presets and routes. CLEANUP comes
    // after the save and before OBS checks, on exit too, that no source is still held.
    controller.clearCollection();
    break;
  default:
    break;
  }
}
} // namespace matrix
