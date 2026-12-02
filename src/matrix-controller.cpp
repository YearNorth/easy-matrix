// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#include "matrix-controller.hpp"
#include "text.hpp"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QtDebug>
#include <algorithm>

namespace matrix {
static QString screenIdentity(QScreen *screen)
{
  // Never use a transient monitor index as identity. Desktop position only separates
  // screens the system reports as identical: see assignScreens().
  return screen->manufacturer() + QChar(0x1f) + screen->model() +
    QChar(0x1f) + (screen->serialNumber().isEmpty() ? screen->name() : screen->serialNumber());
}
MatrixController::MatrixController(VideoEngine *engine, QObject *parent)
  : QObject(parent), engine_(engine), model_([this] {
      auto output = std::make_unique<Output>();
      output->video = engine_->createChannel();
      return output;
    })
{
  engine_->setParent(nullptr); // Owned here, not by a QObject parent.
  sourceRefresh_.setSingleShot(true);
  sourceRefresh_.setInterval(60);
  connect(&sourceRefresh_, &QTimer::timeout, this, &MatrixController::refreshSources);
  saveTimer_.setSingleShot(true);
  saveTimer_.setInterval(500);
  connect(&saveTimer_, &QTimer::timeout, this, [this] {
    if (!shuttingDown_)
      Q_EMIT configurationChanged();
  });
  connect(engine_.get(), &VideoEngine::inputsChanged, this, &MatrixController::scheduleRefresh);
  connect(engine_.get(), &VideoEngine::programChanged, this, &MatrixController::programChanged);
  connect(engine_.get(), &VideoEngine::transitionRenamed, this, [this](const QString &from, const QString &to) {
    if (shuttingDown_)
      return;
    // The same transition under a new name: the outputs' copies already follow it.
    if (from == attachedTransition_)
      attachedTransition_ = to;
    if (from == model_.transitionName()) {
      model_.setTransition(to, model_.transitionDuration());
      changed();
    }
    Q_EMIT viewChanged();
  });
  // Queued on purpose: Qt emits these from inside QCocoaWindow::windowDidChangeScreen,
  // which keeps using its window afterwards. Refreshing here destroys native windows
  // (projectors, previews), so doing it synchronously is a use-after-free.
  connect(qGuiApp, &QGuiApplication::screenAdded, this, [this] { refreshScreens(); }, Qt::QueuedConnection);
  connect(qGuiApp, &QGuiApplication::screenRemoved, this, [this] { refreshScreens(); }, Qt::QueuedConnection);
  connect(qGuiApp, &QGuiApplication::primaryScreenChanged, this, &MatrixController::routesChanged, Qt::QueuedConnection);
  mappingTimer_.setSingleShot(true);
  mappingTimer_.setInterval(300);
  connect(&mappingTimer_, &QTimer::timeout, this, &MatrixController::saveMappings);
  transitionTimer_.setInterval(50);
  signalTimer_.setInterval(500);
  connect(&signalTimer_, &QTimer::timeout, this, [this] {
    const QString now = engine_->multiviewSignals();
    if (now == signals_)
      return;
    signals_ = now;
    updateMultiview();
    Q_EMIT multiviewSignalsChanged(); // The editor's preview too.
  });
  signalTimer_.start(); // Cheap: nothing to check while no multiviewer shows a signal or a source's tally.
  // OBS ends its transition with SCENE_CHANGED; this only makes sure nothing waits forever.
  programQueueTimer_.setInterval(40);
  connect(&programQueueTimer_, &QTimer::timeout, this, &MatrixController::releaseQueuedProgram);
  connect(&transitionTimer_, &QTimer::timeout, this, &MatrixController::finishTransitions);
  connect(this, &MatrixController::routesChanged, this, &MatrixController::updateMultiview);
  connect(this, &MatrixController::topologyChanged, this, &MatrixController::updateMultiview);
  // Numbers, names and sizes on the patterns follow the outputs.
  connect(this, &MatrixController::topologyChanged, this, &MatrixController::updatePatterns);
  connect(this, &MatrixController::routesChanged, this, &MatrixController::updatePatterns);
  patternTimer_.setInterval(1000);
  connect(&patternTimer_, &QTimer::timeout, this, &MatrixController::updatePatterns);
  connect(this, &MatrixController::viewChanged, this, &MatrixController::updateMultiview);
  refreshScreens();
}
MatrixController::~MatrixController() { shutdown(); }
void MatrixController::shutdown()
{
  if (shuttingDown_)
    return;
  shuttingDown_ = true;
  sourceRefresh_.stop();
  saveTimer_.stop();
  transitionTimer_.stop();
  patternTimer_.stop();
  signalTimer_.stop();
  programQueueTimer_.stop();
  // First: from now on the engine holds nothing new, and windows are deleted at once.
  engine_->shutdown();
  stopAll();
  closeMultiview();
  for (auto *o : outputs())
    engine_->clear(*o->video);
  releaseAllTransitions();
  if (mappingTimer_.isActive()) {
    mappingTimer_.stop();
    saveMappings();
  }
  sleepActive_ = false;
}
std::vector<Output *> MatrixController::outputs() const
{
  std::vector<Output *> result;
  result.reserve(model_.outputs().size());
  for (const auto &o : model_.outputs())
    result.push_back(static_cast<Output *>(o.get()));
  return result;
}
Output *MatrixController::output(const QString &id) const
{
  return static_cast<Output *>(model_.find(id));
}
QString MatrixController::outputTitle(const QString &id) const
{
  const auto list = outputs();
  for (size_t i = 0; i < list.size(); ++i)
    if (list[i]->assignment.displayId == id)
      return list[i]->mapping.label.isEmpty() ? QStringLiteral("Out %1").arg(i + 1) : list[i]->mapping.label;
  return {};
}
void MatrixController::updateSleepInhibition()
{
  const bool active = hasRunningProjectors() || multiview_;
  if (active != sleepActive_) {
    engine_->setSleepInhibited(active);
    sleepActive_ = active;
  }
}
void MatrixController::applyStoredMapping(Output &o)
{
  o.mapping = mappings_.value(o.assignment.displayId);
  o.mapping.displayId = o.assignment.displayId;
}
void MatrixController::setMappingStore(const QString &path)
{
  mappingStore_ = path;
  mappingStoreBlocked_ = false;
  auto loaded = mappings_;
  QFile file(path);
  if (!file.exists()) {
    loaded.clear();
    canvases_.clear();
    programColumn_ = false;
    multiviewOnTop_ = false;
    controlScreens_.clear();
    tileDivisor_ = 2;
    tileHeight_ = 540;
  } else {
    // A file that is there but cannot be read must not be replaced by the next save: it may be
    // the only copy of the installation's labels, crops and areas.
    QString problem;
    if (!file.open(QIODevice::ReadOnly)) {
      problem = file.errorString();
    } else {
      QJsonParseError parse;
      const auto doc = QJsonDocument::fromJson(file.readAll(), &parse);
      const auto object = doc.object();
      if (!doc.isObject())
        problem = text("Mappings.InvalidJson").arg(parse.errorString());
      else if (object.contains("version") && object.value("version").toDouble(-1) != 1)
        problem = text("Mappings.UnsupportedVersion");
      else if (!object.value("mappings").isArray())
        problem = text("Mappings.UnknownFormat");
      else {
        loaded.clear();
        for (const auto &m : mappingsFromJson(object.value("mappings")))
          loaded.insert(m.displayId, m);
        canvases_ = canvasesFromJson(object.value("canvases"));
        programColumn_ = object.value("programColumn").toBool();
        multiviewOnTop_ = object.value("multiviewOnTop").toBool();
        controlScreens_.clear();
        for (const auto &id : object.value("controlScreens").toArray())
          if (!id.toString().isEmpty() && !controlScreens_.contains(id.toString()))
            controlScreens_.append(id.toString());
        tileDivisor_ = unsigned(std::clamp(object.value("tileDivisor").toInt(2), 1, 4));
        tileHeight_ = unsigned(std::clamp(object.value("tileHeight").toInt(540), 0, 4320));
      }
    }
    if (!problem.isEmpty()) {
      file.close();
      QString backup = path + QStringLiteral(".non-letto");
      if (QFile::exists(backup))
        backup += QStringLiteral(".") + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
      if (QFile::copy(path, backup)) {
        qWarning("[EasyMatrix] Mappings not read (%s): kept as %s", qUtf8Printable(problem), qUtf8Printable(backup));
        const auto notice = text("Mappings.KeptAs").arg(problem, backup);
        QTimer::singleShot(0, this, [this, notice] { Q_EMIT message(notice); });
      } else {
        // Without a copy, saving would destroy it: leave it alone until it is fixed by hand.
        mappingStoreBlocked_ = true;
        qWarning("[EasyMatrix] Mappings not read (%s) and not copied: they will not be saved", qUtf8Printable(problem));
        const auto notice = text("Mappings.Blocked").arg(problem, path);
        QTimer::singleShot(0, this, [this, notice] { Q_EMIT message(notice); });
      }
    }
  }
  mappings_ = std::move(loaded);
  for (auto *o : outputs())
    applyStoredMapping(*o);
  alignCanvases();
  for (auto *o : outputs())
    sync(*o);
  Q_EMIT topologyChanged();
  Q_EMIT routesChanged();
}
void MatrixController::saveMappings()
{
  if (mappingStore_.isEmpty() || mappingStoreBlocked_)
    return;
  QDir().mkpath(QFileInfo(mappingStore_).path());
  QSaveFile file(mappingStore_);
  QJsonObject content{{"version", 1}, {"mappings", mappingsToJson(mappings_.values().toVector())}};
  if (!canvases_.isEmpty())
    content.insert("canvases", canvasesToJson(canvases_));
  if (programColumn_)
    content.insert("programColumn", true);
  if (multiviewOnTop_)
    content.insert("multiviewOnTop", true);
  if (!controlScreens_.isEmpty())
    content.insert("controlScreens", QJsonArray::fromStringList(controlScreens_));
  if (tileDivisor_ != 2 || tileHeight_ != 540) {
    content.insert("tileDivisor", int(tileDivisor_));
    content.insert("tileHeight", int(tileHeight_));
  }
  const auto bytes = QJsonDocument(content).toJson();
  if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
    qWarning("[EasyMatrix] Could not save the output mappings");
    Q_EMIT message(text("Mappings.SaveFailed").arg(mappingStore_, file.errorString()));
  }
}
void MatrixController::screenGeometryChanged()
{
  for (auto *o : outputs())
    if (o->screen && o->projector && !isWindowOutput(o->assignment.displayId))
      o->projector->matchScreen(o->screen);
  if (multiview_ && multiviewScreenPtr_)
    multiview_->matchScreen(multiviewScreenPtr_);
  Q_EMIT routesChanged();
}
void MatrixController::scheduleRefresh()
{
  if (!shuttingDown_ && !sourceRefresh_.isActive())
    sourceRefresh_.start();
}
void MatrixController::discardPending()
{
  const bool any = model_.discard() || !programPending_.isEmpty() || pendingTitle_ || pendingTimer_;
  programPending_.clear(); // OBS's own Studio preview is left as it is: it is also the operator's.
  dropPendingContent();     // In the plugins the item stays ready: it is also the operator's.
  for (auto *o : outputs())
    syncPreview(*o);
  if (any)
    Q_EMIT routesChanged();
}
void MatrixController::refreshSources()
{
  if (shuttingDown_)
    return;
  auto inputs = engine_->listInputs();
  if (engine_->features().wideScenes) {
    // Layers find their sources among the inputs just listed; wide scenes come first, as the
    // pictures made for the walls.
    pushWideScenes();
    QVector<Input> wide;
    for (const auto &w : wideScenes_)
      wide.append({wideRoute(w.id), w.name, true, true});
    inputs = wide + inputs;
  }
  model_.setInputs(inputs);
  for (auto *o : outputs())
    sync(*o);
  Q_EMIT sourcesChanged();
  Q_EMIT routesChanged();
}
Configuration MatrixController::configuration() const
{
  Configuration config = model_.configuration();
  config.wideScenes = wideScenes_;
  config.multiview = views_;
  return config;
}
QSize MatrixController::wideSceneSize(const WideScene &scene) const
{
  for (const auto &c : canvases_)
    if (c.id == scene.canvasId && !c.bounds().isEmpty())
      return c.bounds().size();
  return scene.size;
}
void MatrixController::pushWideScenes()
{
  if (!engine_->features().wideScenes || shuttingDown_)
    return;
  QVector<WideSceneSpec> specs;
  for (auto &w : wideScenes_) {
    w.size = wideSceneSize(w); // Saved with the show: the size survives a missing canvas.
    specs.append({wideRoute(w.id), w.name, w.size, w.layers});
  }
  engine_->setWideScenes(specs);
}
void MatrixController::setWideScenes(const QVector<WideScene> &scenes)
{
  if (shuttingDown_)
    return;
  // The size first, from the canvas: the file's rules leave out a scene without one.
  QVector<WideScene> sized = scenes;
  for (auto &w : sized) {
    w.size = wideSceneSize(w);
    if (w.size.isEmpty())
      w.size = engine_->canvasSize().isEmpty() ? QSize(1920, 1080) : engine_->canvasSize();
  }
  // Through the file format: the same rules as a saved show.
  wideScenes_ = wideScenesFromJson(wideScenesToJson(sized));
  refreshSources();
  changed();
}
bool MatrixController::onAir(const QString &uuid) const
{
  for (const auto *o : outputs())
    if ((o->projector || o->streaming) && !o->assignment.black && o->assignment.sourceUuid == uuid)
      return true;
  return false;
}
void MatrixController::refreshScreens()
{
  if (shuttingDown_)
    return;
  const auto screens = QGuiApplication::screens();
  if (multiview_ && !multiviewScreenId_.isEmpty() &&
      (!multiviewScreenPtr_ || !screens.contains(multiviewScreenPtr_.data()))) {
    closeMultiview();
    Q_EMIT message(text("Multiview.ScreenGone"));
  }
  QVector<ScreenIdentity> identities;
  for (auto *s : screens) {
    const auto identity = screenIdentity(s);
    const auto bound = boundSlots_.value(s, qMakePair(QString(), -1));
    identities.append({identity, s->geometry().x(), s->geometry().y(), bound.first == identity ? bound.second : -1});
  }
  const auto places = assignScreens(identities);
  QHash<QScreen *, QString> ids;
  boundSlots_.clear();
  for (int i = 0; i < screens.size(); ++i) {
    ids.insert(screens[i], places[i].id);
    boundSlots_.insert(screens[i], qMakePair(identities[i].identity, places[i].position));
    connect(screens[i], &QScreen::geometryChanged, this, &MatrixController::screenGeometryChanged,
            Qt::ConnectionType(Qt::QueuedConnection | Qt::UniqueConnection));
  }
  for (auto *o : outputs()) {
    if (isAddedOutput(o->assignment.displayId))
      continue;
    // A removed QScreen may already be deleted, which leaves the QPointer null.
    if (!o->screen || ids.value(o->screen) != o->assignment.displayId) {
      if (o->projector) {
        stop(o->assignment.displayId);
        o->restartPending = o->mapping.autoRestart; // After stop(), which cancels any waiting.
      }
      o->screen = nullptr;
    }
  }
  bool identical = false;
  for (int i = 0; i < screens.size(); ++i) {
    auto *s = screens[i];
    const QString id = places[i].id;
    identical = identical || places[i].total > 1;
    auto *o = output(id);
    if (!o) {
      o = &out(model_.add(id, QString()));
      applyStoredMapping(*o);
    }
    const bool returned = !o->screen;
    o->screen = s;
    if (returned && o->restartPending)
      restartWhenSettled(id);
    o->assignment.displayName = places[i].total > 1 || places[i].position > 0
      ? QStringLiteral("%1 (%2)").arg(s->name()).arg(places[i].position + 1) : s->name();
  }
  Q_EMIT topologyChanged();
  if (identical)
    Q_EMIT message(text("Screens.Identical"));
}
void MatrixController::restartWhenSettled(const QString &id)
{
  // A screen that has just returned may still be changing mode, and a processor may drop out
  // again while it restarts: wait a moment, and check everything again at that point.
  const auto generation = ++restartGeneration_;
  output(id)->restartGeneration = generation;
  QTimer::singleShot(2000, this, [this, id, generation] {
    auto *o = output(id);
    if (!o || o->restartGeneration != generation || !o->restartPending || !o->screen || o->projector || shuttingDown_)
      return;
    o->restartPending = false;
    start(id);
    if (o->projector)
      Q_EMIT message(text("Projector.Reopened").arg(o->assignment.displayName));
  });
}
void MatrixController::sync(Output &o)
{
  if (isFrozen(o.assignment.displayId) && !shuttingDown_) {
    // The still picture, with the route on air behind it.
    engine_->showFrozen(*o.video, freezeKey(o.assignment.displayId), o.assignment, o.rendering, drawnMapping(o));
  } else {
    // With Preview/TAKE each output is drawn through a transition of its own. In Diretta only
    // while a click's transition runs: then the output goes back to showing its route directly.
    const bool viaTransition = (model_.takeMode() || o.taking) && !shuttingDown_;
    if (viaTransition) {
      attachedTransition_ = effectiveTransition();
      engine_->attachTransition(*o.video, attachedTransition_, o.assignment);
    }
    engine_->show(*o.video, o.assignment, o.rendering, drawnMapping(o), viaTransition);
  }
  syncPreview(o);
  if (o.pattern != TestPattern::None) {
    const auto list = outputs();
    syncPattern(o, int(std::find(list.begin(), list.end(), &o) - list.begin()) + 1);
  }
}
void MatrixController::syncPattern(Output &o, int number)
{
  if (o.pattern == TestPattern::None || shuttingDown_) {
    engine_->setTestPattern(*o.video, TestPattern::None, number, QString());
    return;
  }
  // "Out 2 · DELL U2720Q · 1920 × 1080": which output, on which screen, at which size.
  QStringList info{outputTitle(o.assignment.displayId), o.assignment.displayName};
  const QSize pixels = outputPixelSize(o.assignment.displayId);
  if (!pixels.isEmpty())
    info.append(QStringLiteral("%1 × %2").arg(pixels.width()).arg(pixels.height()));
  engine_->setTestPattern(*o.video, o.pattern, number, info.join(QStringLiteral(" · ")));
}
void MatrixController::updatePatterns()
{
  if (shuttingDown_)
    return;
  int number = 0;
  for (auto *o : outputs())
    syncPattern(*o, ++number);
  if (hasTestPatterns())
    patternTimer_.start();
  else
    patternTimer_.stop();
}
void MatrixController::setTestPattern(const QString &id, TestPattern pattern)
{
  auto *o = output(id);
  if (!o || shuttingDown_ || !engine_->features().testPatterns || o->pattern == pattern)
    return;
  o->pattern = pattern;
  updatePatterns();
  Q_EMIT routesChanged();
}
void MatrixController::setAllTestPatterns(TestPattern pattern)
{
  if (shuttingDown_ || !engine_->features().testPatterns)
    return;
  for (auto *o : outputs())
    o->pattern = pattern;
  updatePatterns();
  Q_EMIT routesChanged();
}
bool MatrixController::hasTestPatterns() const
{
  const auto list = outputs();
  return std::any_of(list.begin(), list.end(), [](const Output *o) { return o->pattern != TestPattern::None; });
}
void MatrixController::syncPreview(Output &o)
{
  // The next picture is only needed, so its input only held, while a multiviewer shows it.
  if ((multiview_ || multiviewEditing_) && model_.takeMode() && !shuttingDown_) {
    const Assignment next = RoutingModel::next(o);
    engine_->showPreview(*o.video, &next);
  } else {
    engine_->showPreview(*o.video, nullptr);
  }
}
void MatrixController::finishTransitions()
{
  bool running = false;
  for (auto *o : outputs()) {
    if (!o->taking || !engine_->hasTransition(*o->video))
      continue;
    if (engine_->settleTransition(*o->video)) {
      o->taking = false;
      if (!model_.takeMode()) {
        // Diretta: the click's transition has ended; the output shows its route directly again.
        engine_->releaseTransition(*o->video);
        sync(*o);
      }
    } else
      running = true;
  }
  if (!running) {
    transitionTimer_.stop();
    if (transitionRebuildPending_)
      rebuildTransitions();
  }
}
void MatrixController::releaseAllTransitions()
{
  for (auto *o : outputs()) {
    o->taking = false;
    engine_->releaseTransition(*o->video);
  }
}
float MatrixController::takeProgress() const
{
  float progress = -1.0f;
  for (auto *o : outputs())
    if (o->taking && engine_->hasTransition(*o->video)) {
      const float t = std::clamp(engine_->transitionTime(*o->video), 0.0f, 1.0f);
      progress = progress < 0.0f ? t : std::min(progress, t);
    }
  return progress;
}
void MatrixController::take()
{
  if (!model_.takeMode() || shuttingDown_)
    return;
  const auto moved = model_.take();
  for (const auto &id : moved)
    transitionTo(*output(id), nullptr);
  // Program after the outputs, in the same moment: a video shared with an output is already
  // cued there, so it starts when the TAKE ends on the wall and in the stream alike.
  bool tookProgram = false;
  if (!programPending_.isEmpty() && programColumn()) {
    const QString scene = programPending_;
    programPending_.clear();
    if (engine_->studioMode() && !engine_->programBusy()) {
      programQueued_.clear();
      engine_->setStudioPreviewScene(scene);
      engine_->takeStudio();
    } else {
      sendProgram(scene);
    }
    tookProgram = true;
  }
  // The preset's title and timer, in the same moment: each with its own transition and OBS's
  // duration, so they all end together.
  const bool tookContent = takeContent();
  if (!moved.isEmpty())
    changed();
  else if (tookProgram || tookContent)
    Q_EMIT routesChanged();
}
void MatrixController::transitionTo(Output &o, const Assignment *from)
{
  // From what the output shows to its route on air, through its transition: TAKE, or a click in
  // Diretta (from: what it showed before). A cut, or no transition at all, simply shows it.
  if (isFrozen(o.assignment.displayId)) {
    sync(o); // Behind the still picture: nothing to see until it goes.
    return;
  }
  if (!model_.takeMode() && (!from || !o.rendering || engine_->transitionCuts(effectiveTransition()))) {
    sync(o);
    return;
  }
  if (!engine_->hasTransition(*o.video))
    attachedTransition_ = effectiveTransition();
  engine_->attachTransition(*o.video, attachedTransition_, from && !engine_->hasTransition(*o.video) ? *from : o.assignment);
  if (engine_->hasTransition(*o.video)) {
    o.taking = engine_->startTransition(*o.video, o.assignment, transitionDuration());
    if (o.taking)
      transitionTimer_.start();
  }
  sync(o);
}
bool MatrixController::isProgramScene(const QString &uuid) const
{
  if (uuid.isEmpty() || uuid == programRoute() || isWideRoute(uuid))
    return false;
  const auto &list = inputs();
  return std::any_of(list.begin(), list.end(), [&](const Input &i) { return i.uuid == uuid && i.scene && !i.wide; });
}
void MatrixController::routeProgram(const QString &uuid)
{
  if (shuttingDown_ || !programColumn() || !isProgramScene(uuid))
    return;
  if (model_.takeMode()) {
    // Clicking what is on air cancels the preparation, as on the outputs.
    programPending_ = uuid == programScene() ? QString() : uuid;
    if (!programPending_.isEmpty() && engine_->studioMode())
      engine_->setStudioPreviewScene(uuid);
  } else {
    sendProgram(uuid);
  }
  Q_EMIT routesChanged();
}
void MatrixController::sendProgram(const QString &uuid)
{
  if (engine_->programBusy()) {
    // OBS in Studio Mode would drop it, yet count it as on air: it goes when the running
    // transition ends. What is on air already only cancels the wait.
    programQueued_ = uuid == programScene() ? QString() : uuid;
    if (programQueued_.isEmpty())
      programQueueTimer_.stop();
    else
      programQueueTimer_.start();
    return;
  }
  programQueued_.clear();
  programQueueTimer_.stop();
  engine_->setProgramScene(uuid);
}
void MatrixController::releaseQueuedProgram()
{
  if (programQueued_.isEmpty()) {
    programQueueTimer_.stop();
    return;
  }
  if (shuttingDown_ || engine_->programBusy())
    return;
  const QString scene = programQueued_;
  programQueued_.clear();
  programQueueTimer_.stop();
  if (programColumn() && isProgramScene(scene) && scene != programScene())
    engine_->setProgramScene(scene);
  Q_EMIT routesChanged();
}
void MatrixController::programChanged()
{
  if (shuttingDown_)
    return;
  releaseQueuedProgram();
  // Only what EasyMatrix prepared is pending: OBS's own preview is the operator's, until
  // EasyMatrix prepares a scene there. From then on a change made in OBS is followed.
  if (!programPending_.isEmpty()) {
    const QString program = programScene();
    if (programPending_ == program) {
      programPending_.clear(); // Taken in OBS.
    } else if (engine_->studioMode()) {
      const QString preview = engine_->studioPreviewScene();
      if (preview == program)
        programPending_.clear();
      else if (isProgramScene(preview))
        programPending_ = preview;
    }
  }
  Q_EMIT routesChanged();
}
void MatrixController::setProgramColumn(bool shown)
{
  if (shuttingDown_ || shown == programColumn_)
    return;
  programColumn_ = shown;
  if (!shown) {
    programPending_.clear();
    programQueued_.clear();
    programQueueTimer_.stop();
  }
  mappingTimer_.start();
  Q_EMIT topologyChanged();
  Q_EMIT viewChanged();
}
void MatrixController::setTakeMode(bool enabled)
{
  if (shuttingDown_ || !model_.setTakeMode(enabled))
    return;
  programPending_.clear();
  dropPendingContent();
  // Leaving: every output goes back to its input first, then the transitions can go. Diretta
  // attaches one again for each click.
  for (auto *o : outputs())
    sync(*o);
  if (!enabled)
    releaseAllTransitions();
  Q_EMIT viewChanged();
  changed();
}
int MatrixController::transitionDuration() const
{
  const int host = engine_->hostTransitionDuration();
  return host >= 0 ? std::clamp(host, minTransitionMs, maxTransitionMs) : model_.transitionDuration();
}
void MatrixController::setTransition(const QString &name, int durationMs)
{
  // With OBS the duration is OBS's own and is changed only there: the show keeps the kind.
  const bool shared = engine_->hostTransitionDuration() >= 0;
  const int duration = shared || durationMs < 0 ? model_.transitionDuration()
                                                : std::clamp(durationMs, minTransitionMs, maxTransitionMs);
  const auto change = model_.setTransition(name, duration);
  if (change == RoutingModel::TransitionChange::None)
    return;
  if (change == RoutingModel::TransitionChange::Kind)
    rebuildTransitions();
  Q_EMIT viewChanged();
  changed();
}
QString MatrixController::effectiveTransition() const
{
  const QString own = model_.transitionName();
  if (!own.isEmpty() && engine_->transitionNames().contains(own))
    return own;
  return engine_->currentTransitionName(); // Empty without one: the engine fades.
}
void MatrixController::rebuildTransitions()
{
  // Rebuilt from the new transition, on what is on air now. A TAKE in progress ends at once.
  transitionRebuildPending_ = false;
  for (auto *o : outputs())
    engine_->clear(*o->video, o->rendering);
  releaseAllTransitions();
  for (auto *o : outputs())
    sync(*o);
}
void MatrixController::hostTransitionChanged()
{
  if (shuttingDown_)
    return;
  Q_EMIT viewChanged(); // The panel's list and its tooltip.
  if (!model_.takeMode() || effectiveTransition() == attachedTransition_)
    return;
  // Never cut a TAKE short for this: the copies change once it has ended.
  const auto list = outputs();
  const bool running = std::any_of(list.begin(), list.end(), [](const Output *o) { return o->taking; });
  if (running)
    transitionRebuildPending_ = true;
  else
    rebuildTransitions();
}
static QString routeTitle(const Assignment &route)
{
  if (route.black || route.sourceUuid.isEmpty())
    return text("Route.Black");
  if (route.sourceUuid == programRoute())
    return QStringLiteral("Program");
  return route.sourceName;
}
void MatrixController::updateMultiview()
{
  if (!multiview_ || shuttingDown_)
    return;
  const auto *preset = views_.activePreset();
  engine_->setMultiviewTiles(*multiview_, multiviewPlan(preset ? &preset->layout : nullptr));
}
void MatrixController::setMultiviewSettings(const MultiviewSettings &settings, bool persist)
{
  if (shuttingDown_ || settings == views_)
    return;
  views_ = settings;
  updateMultiview();
  if (persist)
    changed();
}
bool MatrixController::canMeter(const ViewCell &cell) const
{
  switch (cell.content) {
  case ViewContent::ObsProgram:
  case ViewContent::Output:
    return true;
  case ViewContent::Source:
    return engine_->hasAudio(cell.id);
  default:
    return false;
  }
}
void MatrixController::setTileQuality(unsigned divisor, unsigned maxHeight)
{
  divisor = std::clamp(divisor, 1u, 4u);
  if (shuttingDown_ || (divisor == tileDivisor_ && maxHeight == tileHeight_))
    return;
  tileDivisor_ = divisor;
  tileHeight_ = maxHeight;
  mappingTimer_.start();
  updateMultiview();
  Q_EMIT multiviewSignalsChanged(); // The editor's preview draws again too.
}
void MatrixController::setControlScreen(const QString &displayId, bool control)
{
  if (shuttingDown_ || displayId.isEmpty() || control == isControlScreen(displayId))
    return;
  if (control) {
    // Nothing goes on air in the control room: an output running there stops, and stays stopped.
    if (auto *o = output(displayId); o && (o->projector || o->restartPending))
      stop(displayId);
    controlScreens_.append(displayId);
  } else {
    controlScreens_.removeAll(displayId);
  }
  mappingTimer_.start();
  Q_EMIT topologyChanged();
  Q_EMIT routesChanged();
}
void MatrixController::setMultiviewOnTop(bool onTop)
{
  if (shuttingDown_ || onTop == multiviewOnTop_)
    return;
  multiviewOnTop_ = onTop;
  mappingTimer_.start(); // This computer's choice, as the column: with the mappings.
  // A window flag cannot change safely on an open OBS surface: its native view would be
  // recreated under libobs. The multiviewer opens again, where and as large as it was.
  if (multiview_) {
    const QString screen = multiviewScreenId_;
    const QRect geometry = multiview_->geometry();
    openMultiview(screen);
    if (screen.isEmpty() && multiview_)
      multiview_->setGeometry(geometry);
  }
  Q_EMIT viewChanged();
}
void MatrixController::setMultiviewEditing(bool editing)
{
  if (editing == multiviewEditing_)
    return;
  multiviewEditing_ = editing;
  for (auto *o : outputs())
    syncPreview(*o);
}
float MatrixController::multiviewAspect() const
{
  if (multiview_ && multiview_->width() > 0 && multiview_->height() > 0)
    return float(multiview_->width()) / float(multiview_->height());
  const QSize size = engine_->canvasSize();
  return size.isEmpty() ? 16.0f / 9.0f : float(size.width()) / float(size.height());
}
QVector<MatrixController::ViewItem> MatrixController::multiviewItems() const
{
  QVector<ViewItem> items;
  // The matrix's own pictures: each canvas, then the outputs on their own, on air and next.
  const auto picture = [&items](const QString &id, const QString &name) {
    items.append({ViewContent::Output, id, name, ViewItem::Matrix});
    items.append({ViewContent::OutputPreview, id, name, ViewItem::Matrix});
  };
  for (const auto &c : canvases_)
    picture(c.id, c.name);
  for (auto *o : outputs())
    if (!canvasOf(o->assignment.displayId) && !isControlScreen(o->assignment.displayId))
      picture(o->assignment.displayId, outputTitle(o->assignment.displayId));
  if (engine_->hasProgram()) {
    items.append({ViewContent::ObsProgram, {}, text("View.ObsProgram"), ViewItem::Obs});
    items.append({ViewContent::ObsPreview, {}, text("View.ObsPreview"), ViewItem::Obs});
  }
  items.append({ViewContent::Stats, {}, text("Stats.Title"), ViewItem::Indicators});
  items.append({ViewContent::Clock, {}, text("Clock.Title"), ViewItem::Indicators});
  for (const auto &i : inputs())
    if (i.wide)
      items.append({ViewContent::Source, i.uuid, i.name, ViewItem::CustomScenes});
  for (const auto &i : inputs())
    if (i.scene && !i.wide)
      items.append({ViewContent::Source, i.uuid, i.name, ViewItem::Scenes});
  for (const auto &i : inputs())
    if (!i.scene && !i.wide && i.uuid != programRoute())
      items.append({ViewContent::Source, i.uuid, i.name, ViewItem::Sources});
  return items;
}
ViewLayout MatrixController::automaticView() const
{
  ViewLayout layout;
  for (const auto &item : multiviewItems())
    if (item.group == ViewItem::Obs || item.group == ViewItem::Matrix)
    {
      ViewCell cell;
      cell.content = item.content;
      cell.id = item.id;
      cell.name = item.name;
      layout.cells.append(cell);
    }
  layout.rows = ViewLayout::maxSide; // Room for all of them: arrangedView() takes the rows it needs.
  return arrangedView(layout);
}
MultiviewPlan MatrixController::multiviewPlan(const ViewLayout *layout) const
{
  MultiviewPlan plan;
  plan.tileDivisor = tileDivisor_;
  plan.tileHeight = tileHeight_;
  const bool takeMode = model_.takeMode();
  const auto sceneName = [this](const QString &uuid) {
    for (const auto &i : inputs())
      if (i.uuid == uuid)
        return i.name;
    return uuid.isEmpty() ? text("Route.Black") : QString();
  };
  const auto running = [](const Output &o) { return o.rendering && (o.projector || o.streaming); };
  if (takeMode) {
    for (const auto *o : outputs())
      // Follow Program is OBS's Program, already on air: nothing to prepare.
      if (o->pending && running(*o) && !o->preview.black && o->preview.sourceUuid != programRoute())
        plan.prepared.append(o->preview.sourceUuid);
    if (!programPending_.isEmpty() && programColumn())
      plan.prepared.append(programPending_);
    plan.prepared.removeDuplicates();
    plan.prepared.removeAll(QString());
  }
  const auto canvasTile = [&](const Canvas &c, MultiviewTile &tile) {
    const auto *lead = output(c.members.front().displayId);
    tile.kind = MultiviewTile::Kind::Canvas;
    tile.channel = lead->video.get();
    tile.pending = lead->pending;
    tile.canvasSize = c.bounds().size();
    tile.canvasFit = c.fit;
    tile.resolution = tile.canvasSize;
    for (const auto &m : c.members) {
      const auto *o = output(m.displayId);
      tile.onAir = tile.onAir || (o && running(*o));
      tile.members.append({o ? o->video.get() : nullptr, m.rect.translated(-c.bounds().topLeft()), outputTitle(m.displayId)});
    }
    return lead;
  };
  // After the route: why a tile is black (stopped), or that it holds still (frozen).
  const auto stopped = [&](const Canvas *c, const Output &o) {
    const QString frozen = isFrozen(o.assignment.displayId) ? text("Multiview.Frozen") : QString();
    if (!c)
      return o.projector ? frozen : text("Multiview.Stopped");
    for (const auto &m : c->members)
      if (const auto *member = output(m.displayId); member && member->projector)
        return frozen;
    return text("Multiview.Stopped");
  };
  const auto obsTile = [&](MultiviewTile &tile) {
    tile.kind = MultiviewTile::Kind::Program;
    tile.onAir = true;
    tile.previewScene = !programPending_.isEmpty() ? programPending_ : engine_->studioMode() ? engine_->studioPreviewScene() : QString();
    tile.pending = !programPending_.isEmpty();
  };
  if (!layout) {
    // Automatic: OBS's Program first when the matrix drives it, then each canvas, then the outputs.
    if (programColumn()) {
      MultiviewTile tile;
      obsTile(tile);
      tile.withPreview = takeMode || engine_->studioMode();
      tile.programLabel = QStringLiteral("PGM · OBS — %1").arg(sceneName(programScene()));
      if (tile.withPreview)
        tile.previewLabel = QStringLiteral("PVW · OBS — %1").arg(tile.previewScene.isEmpty() ? QStringLiteral("—") : sceneName(tile.previewScene));
      plan.tiles.append(tile);
    }
    for (const auto &c : canvases_) {
      if (c.members.isEmpty() || !output(c.members.front().displayId))
        continue;
      MultiviewTile tile;
      const auto *lead = canvasTile(c, tile);
      tile.withPreview = takeMode;
      tile.programLabel = QStringLiteral("%1%2 — %3%4").arg(takeMode ? QStringLiteral("PGM · ") : QString(), c.name,
        routeTitle(lead->assignment), stopped(&c, *lead));
      if (takeMode)
        tile.previewLabel = QStringLiteral("PVW · %1 — %2").arg(c.name, routeTitle(RoutingModel::next(*lead)));
      plan.tiles.append(tile);
    }
    for (auto *o : outputs()) {
      if (const auto *c = canvasOf(o->assignment.displayId); c && !c->members.isEmpty() && output(c->members.front().displayId))
        continue; // In its canvas's tile.
      if (isControlScreen(o->assignment.displayId))
        continue; // The control room's own screen: nothing on air to watch.
      const QString name = outputTitle(o->assignment.displayId);
      MultiviewTile tile;
      tile.channel = o->video.get();
      tile.withPreview = takeMode;
      tile.onAir = running(*o);
      tile.pending = o->pending;
      // A stopped output has a black tile: say why, so it is not mistaken for a fault.
      tile.programLabel = QStringLiteral("%1%2 — %3%4").arg(takeMode ? QStringLiteral("PGM · ") : QString(), name,
        routeTitle(o->assignment), stopped(nullptr, *o));
      if (takeMode)
        tile.previewLabel = QStringLiteral("PVW · %1 — %2").arg(name, routeTitle(RoutingModel::next(*o)));
      plan.tiles.append(tile);
    }
    return plan;
  }
  // A layout: each cell where it was put, with what it asks to show.
  plan.columns = layout->columns;
  plan.rows = layout->rows;
  for (const auto &cell : layout->cells) {
    MultiviewTile tile;
    tile.area = cell.area;
    tile.showTally = cell.showTally;
    tile.showResolution = cell.showResolution;
    tile.previewOnly = cell.content == ViewContent::OutputPreview || cell.content == ViewContent::ObsPreview;
    QString title;
    switch (cell.content) {
    case ViewContent::ObsProgram:
    case ViewContent::ObsPreview:
      obsTile(tile);
      title = tile.previewOnly ? QStringLiteral("PVW · OBS — %1").arg(tile.previewScene.isEmpty() ? QStringLiteral("—") : sceneName(tile.previewScene))
                               : QStringLiteral("PGM · OBS — %1").arg(sceneName(programScene()));
      if (!tile.previewOnly)
        tile.watched = programRoute(); // The mix that goes out.
      break;
    case ViewContent::Stats:
      tile.kind = MultiviewTile::Kind::Stats;
      title = text("Stats.Title");
      break;
    case ViewContent::Clock:
      tile.kind = MultiviewTile::Kind::Clock;
      title = text("Clock.Title");
      break;
    case ViewContent::Source: {
      tile.kind = MultiviewTile::Kind::Source;
      tile.sourceUuid = cell.id;
      tile.watched = cell.id;
      const QString name = sceneName(cell.id);
      title = name.isEmpty() ? text("Wide.Missing").arg(cell.name) : name;
      break;
    }
    case ViewContent::Output:
    case ViewContent::OutputPreview: {
      const Canvas *canvas = nullptr;
      for (const auto &c : canvases_)
        if (c.id == cell.id && !c.members.isEmpty() && output(c.members.front().displayId))
          canvas = &c;
      const Output *o = canvas ? output(canvas->members.front().displayId) : output(cell.id);
      if (canvas) {
        canvasTile(*canvas, tile);
      } else if (o) {
        tile.channel = o->video.get();
        tile.onAir = running(*o);
        tile.pending = o->pending;
        tile.resolution = outputPixelSize(o->assignment.displayId);
      }
      const QString name = canvas ? canvas->name : o ? outputTitle(o->assignment.displayId) : QString();
      if (!o) {
        title = text("Wide.Missing").arg(cell.name);
      } else if (tile.previewOnly) {
        // In Direct there is no next picture: the cell says so rather than going black unexplained.
        title = takeMode ? QStringLiteral("PVW · %1 — %2").arg(name, routeTitle(RoutingModel::next(*o)))
                         : QStringLiteral("PVW · %1 — %2").arg(name, text("Mode.Direct"));
        if (!takeMode)
          tile.channel = nullptr;
      } else {
        title = QStringLiteral("%1 — %2%3").arg(name, routeTitle(o->assignment), stopped(canvas, *o));
        // What is on air there: its audio and its signal. Black has neither.
        if (!o->assignment.black)
          tile.watched = o->assignment.sourceUuid;
      }
      break;
    }
    }
    if (cell.showName)
      tile.programLabel = title;
    tile.showAudio = cell.showAudio && !tile.previewOnly;
    tile.showSignal = cell.showSignal && !tile.previewOnly && (cell.content == ViewContent::Source || cell.content == ViewContent::Output);
    plan.tiles.append(tile);
  }
  return plan;
}
void MatrixController::openMultiview(const QString &id)
{
  if (shuttingDown_)
    return;
  QScreen *screen = nullptr;
  if (!id.isEmpty()) {
    auto *o = output(id);
    if (!o || !o->screen || isWindowOutput(id))
      return;
    if (o->projector) {
      Q_EMIT message(text("Multiview.OutputRunning").arg(o->assignment.displayName));
      return;
    }
    screen = o->screen;
  }
  closeMultiview();
  auto *view = engine_->features().multiview ? engine_->createMultiview(screen, multiviewOnTop_) : nullptr;
  if (!view) {
    Q_EMIT message(text("Multiview.Unavailable"));
    return;
  }
  multiview_ = view;
  multiviewScreenId_ = id;
  multiviewScreenPtr_ = screen;
  connect(view, &RenderSurface::displayFailed, this, [this, view] {
    Q_EMIT message(text("Multiview.RenderFailed"));
    QTimer::singleShot(0, view, [view] { view->retire(); });
  });
  connect(view, &Projector::closed, this, [this, view] {
    view->disconnect(this);
    engine_->clearMultiview(*view);
    engine_->retireWindow(view);
    if (multiview_ != view)
      return;
    multiview_ = nullptr;
    multiviewScreenId_.clear();
    multiviewScreenPtr_ = nullptr;
    for (auto *o : outputs())
      syncPreview(*o);
    updateSleepInhibition();
    Q_EMIT viewChanged();
  });
  for (auto *o : outputs())
    syncPreview(*o);
  updateMultiview();
  if (screen)
    view->showFullScreenOn();
  else
    view->show();
  updateSleepInhibition();
  Q_EMIT viewChanged();
}
void MatrixController::closeMultiview()
{
  if (auto *view = multiview_.data())
    view->retire(); // Emits closed(), which does the rest.
}
void MatrixController::changed()
{
  if (!shuttingDown_)
    Q_EMIT configurationEdited();
  if (!shuttingDown_)
    saveTimer_.start();
  Q_EMIT routesChanged();
}
void MatrixController::route(const QString &displayId, const QString &uuid)
{
  if (shuttingDown_)
    return;
  // A canvas is routed as one: through its leader, which the other members follow.
  const QString id = canvasLeader(displayId);
  QHash<QString, Assignment> before; // What each output showed: a click in Diretta starts from it.
  for (auto *o : outputs())
    if (canvasLeader(o->assignment.displayId) == id)
      before.insert(o->assignment.displayId, o->assignment);
  switch (model_.route(id, uuid)) {
  case RoutingModel::RouteResult::Ignored:
    return;
  case RoutingModel::RouteResult::Prepared:
    // Prepared only: nothing on air changes, so nothing to save either.
    alignCanvases();
    for (auto *o : outputs())
      if (canvasLeader(o->assignment.displayId) == id)
        syncPreview(*o);
    Q_EMIT routesChanged();
    return;
  case RoutingModel::RouteResult::OnAir:
    alignCanvases();
    for (auto *o : outputs())
      if (canvasLeader(o->assignment.displayId) == id)
        transitionTo(*o, before.contains(o->assignment.displayId) ? &before[o->assignment.displayId] : nullptr);
    changed();
    return;
  }
}
void MatrixController::toggleBlack(const QString &displayId)
{
  const QString id = canvasLeader(displayId);
  QHash<QString, Assignment> before;
  for (auto *o : outputs())
    if (canvasLeader(o->assignment.displayId) == id)
      before.insert(o->assignment.displayId, o->assignment);
  if (model_.toggleBlack(id)) {
    alignCanvases();
    for (auto *o : outputs())
      if (canvasLeader(o->assignment.displayId) == id)
        transitionTo(*o, before.contains(o->assignment.displayId) ? &before[o->assignment.displayId] : nullptr);
    changed();
  }
}
QString MatrixController::freezeKey(const QString &displayId) const
{
  if (const auto *c = canvasOf(displayId))
    return c->id;
  return displayId;
}
bool MatrixController::canFreeze(const QString &displayId) const
{
  // A running output, or a canvas with one: there is a picture to hold.
  if (!engine_->features().freeze || shuttingDown_)
    return false;
  const QString key = freezeKey(displayId);
  for (auto *o : outputs())
    if (freezeKey(o->assignment.displayId) == key && o->rendering)
      return true;
  return false;
}
void MatrixController::setFrozen(const QString &displayId, bool frozen)
{
  if (frozen == isFrozen(displayId) || (frozen && !canFreeze(displayId)) || shuttingDown_)
    return;
  const QString key = freezeKey(displayId);
  std::vector<Output *> members;
  for (auto *o : outputs())
    if (freezeKey(o->assignment.displayId) == key)
      members.push_back(o);
  if (frozen) {
    // One picture for a whole canvas, taken from its leader: every member shows its own part of
    // it, so the wall stays in one piece.
    auto *leader = output(canvasLeader(displayId));
    if (!leader || !engine_->freeze(*leader->video, key))
      return;
    frozen_.insert(key);
    for (auto *o : members)
      sync(*o);
  } else {
    // From the still picture to what is on air now, as a click in Diretta: through the TAKE's
    // transition, at once with a cut. An output already drawn through its transition (Preview/TAKE)
    // first shows the still picture through it.
    frozen_.remove(key);
    for (auto *o : members) {
      Assignment still = o->assignment;
      still.sourceUuid = frozenRoute(key);
      still.black = false;
      if (engine_->hasTransition(*o->video))
        engine_->show(*o->video, still, o->rendering, drawnMapping(*o), true);
      transitionTo(*o, &still);
    }
    engine_->releaseFreeze(key); // A transition leaving it keeps it until its end.
  }
  Q_EMIT routesChanged();
}
void MatrixController::dropFreeze(const QString &key)
{
  if (!frozen_.remove(key))
    return;
  for (auto *o : outputs())
    if (freezeKey(o->assignment.displayId) == key)
      sync(*o);
  engine_->releaseFreeze(key);
}
void MatrixController::dropAllFreezes()
{
  const auto keys = frozen_.values();
  for (const auto &key : keys)
    dropFreeze(key);
}
const Canvas *MatrixController::canvasOf(const QString &displayId) const
{
  for (const auto &c : canvases_)
    if (c.contains(displayId))
      return &c;
  return nullptr;
}
QString MatrixController::canvasLeader(const QString &displayId) const
{
  if (const auto *c = canvasOf(displayId))
    for (const auto &m : c->members)
      if (output(m.displayId))
        return m.displayId;
  return displayId;
}
QString MatrixController::newCanvasId() const
{
  int number = 1;
  const auto taken = [this](const QString &id) {
    return std::any_of(canvases_.begin(), canvases_.end(), [&](const Canvas &c) { return c.id == id; });
  };
  while (taken(QStringLiteral("canvas:%1").arg(number)))
    ++number;
  return QStringLiteral("canvas:%1").arg(number);
}
OutputMapping MatrixController::drawnMapping(const Output &o) const
{
  OutputMapping drawn = o.mapping;
  if (const auto *c = canvasOf(o.assignment.displayId))
    drawn.canvas = c->placement(o.assignment.displayId);
  return drawn;
}
void MatrixController::alignCanvases()
{
  // Followers take the leader's route, black and preparation; never its name or place.
  for (const auto &c : canvases_) {
    const auto *leader = output(canvasLeader(c.members.front().displayId));
    if (!leader)
      continue;
    for (const auto &m : c.members) {
      auto *o = output(m.displayId);
      if (!o || o == leader)
        continue;
      o->assignment.sourceUuid = leader->assignment.sourceUuid;
      o->assignment.sourceName = leader->assignment.sourceName;
      o->assignment.black = leader->assignment.black;
      o->pending = leader->pending;
      o->preview = leader->preview;
      o->preview.displayId = o->assignment.displayId;
      o->preview.displayName = o->assignment.displayName;
      if (!o->pending)
        o->preview = Assignment();
    }
  }
}
void MatrixController::setCanvases(const QVector<Canvas> &canvases)
{
  if (shuttingDown_)
    return;
  // A frozen canvas's picture no longer fits its members: they show what is on air again.
  dropAllFreezes();
  // Through the file format: the same rules as a saved file, such as one canvas per output.
  canvases_ = canvasesFromJson(canvasesToJson(canvases));
  mappingTimer_.start();
  pushWideScenes(); // A wide scene is as large as its canvas.
  alignCanvases();
  for (auto *o : outputs())
    sync(*o);
  Q_EMIT topologyChanged();
  Q_EMIT routesChanged();
}
void MatrixController::start(const QString &id)
{
  if (isStreamOutput(id)) {
    startStream(id);
    return;
  }
  auto *o = output(id);
  const bool floating = isWindowOutput(id);
  if (!o || (!o->screen && !floating) || o->projector || shuttingDown_ || isControlScreen(id))
    return; // A control-room screen never shows an output.
  if (!floating && multiview_ && multiviewScreenPtr_ && o->screen == multiviewScreenPtr_) {
    Q_EMIT message(text("Output.MultiviewThere").arg(o->assignment.displayName));
    return;
  }
  o->error.clear();
  auto *projector = engine_->createProjector(*o->video, floating ? nullptr : o->screen.data(),
    floating ? o->assignment.displayName : o->screen->name());
  o->projector = projector;
  connect(projector, &Projector::closed, this, [this, id, projector] {
    projector->disconnect(this);
    engine_->retireWindow(projector);
    auto *current = output(id);
    if (!current || current->projector != projector)
      return;
    current->projector = nullptr;
    current->rendering = false;
    sync(*current);
    updateSleepInhibition();
    Q_EMIT routesChanged();
  });
  connect(projector, &Projector::onScreenChanged, this, &MatrixController::routesChanged);
  connect(projector, &RenderSurface::displayReady, this, [this, id] {
    if (auto *current = output(id)) {
      current->rendering = true;
      sync(*current);
      Q_EMIT routesChanged();
    }
  });
  connect(projector, &RenderSurface::displayFailed, this, [this, id] {
    if (auto *current = output(id)) {
      current->error = text("Output.RenderError");
      Q_EMIT message(text("Output.RenderFailed").arg(current->assignment.displayName));
      QTimer::singleShot(0, this, [this, id] { stop(id); });
    }
  });
  if (floating) {
    if (!o->mapping.windowSize.isEmpty())
      projector->setPixelSize(o->mapping.windowSize);
    projector->show();
  }
  else
    projector->showFullScreenOn();
  updateSleepInhibition();
  // A projector which never gets an exposed rendering surface is not "live".
  QTimer::singleShot(3000, this, [this, id, projector = QPointer<Projector>(projector)] {
    auto *current = output(id);
    if (projector && !projector->hasDisplay() && current && current->projector == projector) {
      current->error = text("Output.NoSurface");
      stop(id);
    }
  });
  Q_EMIT routesChanged();
}
void MatrixController::startStream(const QString &id)
{
  auto *o = output(id);
  if (!o || o->streaming || shuttingDown_)
    return;
  QString error;
  const QSize size = outputPixelSize(id);
  // The name receivers see: the user's label, or one that says where it comes from.
  const QString name = o->mapping.label.isEmpty() ? QStringLiteral("EasyMatrix %1").arg(o->assignment.displayName) : o->mapping.label;
  if (!engine_->startStream(*o->video, name, size, &error)) {
    o->error = error.isEmpty() ? text("Output.NotStarted") : error;
    Q_EMIT message(text("Output.StartFailed").arg(outputTitle(id), o->error));
    Q_EMIT routesChanged();
    return;
  }
  o->error.clear();
  o->streaming = true;
  o->rendering = true;
  sync(*o);
  updateSleepInhibition();
  Q_EMIT routesChanged();
}
void MatrixController::stop(const QString &id)
{
  auto *o = output(id);
  if (!o)
    return;
  o->restartPending = false;
  if (o->streaming) {
    engine_->stopStream(*o->video);
    o->streaming = false;
  }
  // This stops drawing at once, before the engine can shut down; see retireWindow().
  if (auto *p = o->projector.data())
    p->retire();
  o->projector = nullptr;
  o->rendering = false;
  // A freeze lasts while something shows it: the output, or another member of its canvas.
  if (isFrozen(id) && !canFreeze(id))
    dropFreeze(freezeKey(id));
  sync(*o);
  updateSleepInhibition();
  Q_EMIT routesChanged();
}
void MatrixController::startExternal()
{
  int started = 0;
  for (auto *o : outputs())
    if (o->screen && o->screen != QGuiApplication::primaryScreen() && !o->projector) {
      start(o->assignment.displayId);
      ++started;
    }
  Q_EMIT message(started ? text("Projectors.Started").arg(started)
                         : text("Projectors.None"));
}
bool MatrixController::hasExternalScreens() const
{
  const auto list = outputs();
  return std::any_of(list.begin(), list.end(), [](const Output *o) {
    return o->screen && o->screen != QGuiApplication::primaryScreen();
  });
}
bool MatrixController::hasRunningProjectors() const
{
  const auto list = outputs();
  return std::any_of(list.begin(), list.end(), [](const Output *o) { return !o->projector.isNull() || o->streaming; });
}
bool MatrixController::hasPendingRestart() const
{
  const auto list = outputs();
  return std::any_of(list.begin(), list.end(), [](const Output *o) { return o->restartPending; });
}
void MatrixController::setOutputMapping(const QString &id, const OutputMapping &mapping)
{
  auto *o = output(id);
  if (!o || shuttingDown_)
    return;
  const QString oldLabel = o->mapping.label;
  const QSize oldSize = o->mapping.windowSize;
  o->mapping = mapping;
  o->mapping.displayId = id;
  if (!mapping.autoRestart)
    o->restartPending = false;
  o->mapping.label = o->mapping.label.simplified().left(maxLabelLength);
  if (o->mapping.windowSize.width() > maxSurfacePixels || o->mapping.windowSize.height() > maxSurfacePixels)
    o->mapping.windowSize = o->mapping.windowSize.boundedTo(QSize(maxSurfacePixels, maxSurfacePixels));
  if (o->mapping.isDefault())
    mappings_.remove(id);
  else
    mappings_.insert(id, o->mapping);
  mappingTimer_.start();
  if (o->projector && isWindowOutput(id) && !o->mapping.windowSize.isEmpty())
    o->projector->setPixelSize(o->mapping.windowSize);
  if (o->projector && isWindowOutput(id))
    o->projector->setWindowTitle(QStringLiteral("EasyMatrix — %1").arg(outputTitle(id)));
  sync(*o);
  // A network output takes its name and size when it starts: restart it on a change.
  if (o->streaming && (o->mapping.label != oldLabel || o->mapping.windowSize != oldSize)) {
    engine_->stopStream(*o->video);
    o->streaming = false;
    startStream(id);
  }
  if (o->mapping.label != oldLabel)
    Q_EMIT topologyChanged(); // Headings, rows and multiview show the new name.
  Q_EMIT routesChanged();
}
QSize MatrixController::outputPixelSize(const QString &id) const
{
  const auto *o = output(id);
  if (!o)
    return {};
  if (isStreamOutput(id))
    return o->mapping.windowSize.isEmpty() ? engine_->canvasSize() : o->mapping.windowSize;
  if (o->projector)
    return o->projector->size() * o->projector->devicePixelRatioF();
  if (o->screen)
    return o->screen->size() * o->screen->devicePixelRatio();
  return o->mapping.windowSize;
}
void MatrixController::setViewMode(const QString &mode)
{
  if (!model_.setViewMode(mode))
    return;
  Q_EMIT viewChanged();
  changed();
}
void MatrixController::setOutputsExpanded(bool expanded)
{
  if (!model_.setOutputsExpanded(expanded))
    return;
  Q_EMIT viewChanged();
  changed();
}
void MatrixController::setPresetLayout(const QString &layout)
{
  if (!model_.setPresetLayout(layout))
    return;
  Q_EMIT viewChanged();
  changed();
}
void MatrixController::stopAll()
{
  for (auto *o : outputs())
    stop(o->assignment.displayId);
}
void MatrixController::addWindowOutput()
{
  if (shuttingDown_)
    return;
  int number = 1;
  while (output(QStringLiteral("window:%1").arg(number)))
    ++number;
  const QString id = QStringLiteral("window:%1").arg(number);
  applyStoredMapping(out(model_.add(id, text("Output.WindowName").arg(number))));
  Q_EMIT topologyChanged();
  changed();
  start(id);
}
void MatrixController::addStreamOutput()
{
  if (shuttingDown_ || !engine_->features().streams)
    return;
  int number = 1;
  while (output(QStringLiteral("ndi:%1").arg(number)))
    ++number;
  const QString id = QStringLiteral("ndi:%1").arg(number);
  applyStoredMapping(out(model_.add(id, QStringLiteral("NDI %1").arg(number))));
  Q_EMIT topologyChanged();
  changed();
  start(id);
}
bool MatrixController::canRemoveOutput(const QString &id) const
{
  const auto *o = output(id);
  return o && (isAddedOutput(id) || !o->screen);
}
void MatrixController::refreshTransitions()
{
  if (shuttingDown_)
    return;
  engine_->refreshTransitions();
  Q_EMIT viewChanged();
}
void MatrixController::removeOutput(const QString &id)
{
  if (!canRemoveOutput(id))
    return;
  stop(id);
  // A retired window keeps the channel's picture for a moment longer: not its input too.
  engine_->clear(*output(id)->video);
  engine_->releaseTransition(*output(id)->video);
  model_.remove(id); // Also from every preset.
  mappings_.remove(id);
  for (auto &c : canvases_)
    c.members.erase(std::remove_if(c.members.begin(), c.members.end(), [&](const CanvasMember &m) { return m.displayId == id; }), c.members.end());
  canvases_.erase(std::remove_if(canvases_.begin(), canvases_.end(), [](const Canvas &c) { return c.members.isEmpty(); }), canvases_.end());
  mappingTimer_.start();
  Q_EMIT topologyChanged();
  changed();
}
void MatrixController::savePreset(const QString &name, const PresetContent &title, const PresetContent &timer)
{
  if (!model_.savePreset(name))
    return;
  model_.setPresetContent(name.trimmed(), title, timer);
  if (programColumn()) {
    // As for the outputs: with Preview/TAKE what is prepared, otherwise what is on air.
    Assignment program;
    program.sourceUuid = model_.takeMode() && !programPending_.isEmpty() ? programPending_ : programScene();
    for (const auto &i : inputs())
      if (i.uuid == program.sourceUuid)
        program.sourceName = i.name;
    model_.setPresetProgram(name.trimmed(), program);
  }
  Q_EMIT presetsChanged();
  changed();
}
void MatrixController::recallPreset(const QString &name)
{
  if (shuttingDown_)
    return;
  bool found = false;
  const auto created = model_.recallPreset(name, &found);
  if (!found)
    return;
  for (const auto &id : created)
    applyStoredMapping(*output(id));
  // A preset saved before a canvas existed may differ between its members: the leader decides.
  alignCanvases();
  for (auto *o : outputs())
    sync(*o);
  // Its Program scene too, with the outputs: prepared in Preview/TAKE, on air at once in Direct.
  if (const auto *preset = model_.preset(name); preset && programColumn() && isProgramScene(preset->program.sourceUuid))
    routeProgram(preset->program.sourceUuid);
  const QStringList missing = missingContent(name);
  if (const auto *preset = model_.preset(name))
    recallContent(*preset);
  Q_EMIT topologyChanged();
  if (model_.takeMode()) {
    Q_EMIT routesChanged();
    Q_EMIT message(text("Presets.InPreview").arg(name));
  } else {
    changed();
    Q_EMIT message(text("Presets.Recalled").arg(name));
  }
  if (!missing.isEmpty())
    Q_EMIT message(text("Presets.ContentMissing").arg(name, missing.join(QStringLiteral(", "))));
}
void MatrixController::setSuiteLink(SuiteLink *link)
{
  delete suite_;
  suite_ = link;
  dropPendingContent();
  if (suite_) {
    suite_->setParent(this);
    // Titles and timers renamed, removed, put on air: the presets' marks follow.
    connect(suite_, &SuiteLink::changed, this, &MatrixController::presetsChanged);
  }
}
SuiteState MatrixController::suiteState(SuiteContent kind) const
{
  return suite_ ? suite_->state(kind) : SuiteState();
}
void MatrixController::setPresetContent(const QString &name, const PresetContent &title, const PresetContent &timer)
{
  if (shuttingDown_ || !model_.setPresetContent(name, title, timer))
    return;
  Q_EMIT presetsChanged();
  changed();
}
QStringList MatrixController::missingContent(const QString &name) const
{
  QStringList missing;
  const auto *preset = model_.preset(name);
  if (!preset)
    return missing;
  for (auto kind : {SuiteContent::Title, SuiteContent::Timer}) {
    const PresetContent &content = kind == SuiteContent::Title ? preset->title : preset->timer;
    if (!content.isSet())
      continue;
    const QString plugin = kind == SuiteContent::Title ? QStringLiteral("QuickOverlay") : QStringLiteral("TimeManager");
    const SuiteState state = suiteState(kind);
    if (!state.present || !state.item(content.id))
      missing << QStringLiteral("%1 (%2)").arg(content.name.isEmpty() ? content.id : content.name, plugin);
  }
  return missing;
}
const PresetContent *MatrixController::pendingContent(SuiteContent kind) const
{
  const auto &p = kind == SuiteContent::Title ? pendingTitle_ : pendingTimer_;
  return p ? &*p : nullptr;
}
void MatrixController::recallContent(const Preset &preset)
{
  // A new recall replaces what the last one prepared, even when it leaves the content alone.
  dropPendingContent();
  if (!suite_)
    return;
  for (auto kind : {SuiteContent::Title, SuiteContent::Timer}) {
    const PresetContent &content = kind == SuiteContent::Title ? preset.title : preset.timer;
    if (!content.isSet())
      continue; // Not ticked: nothing goes on air.
    const SuiteState state = suite_->state(kind);
    if (!state.present || !state.item(content.id))
      continue; // Missing: said by missingContent(), and nothing done.
    if (model_.takeMode()) {
      // Prepared, as a click in the plugin's panel; on air at the TAKE.
      suite_->prepare(kind, content.id);
      pending(kind) = content;
    } else {
      suite_->take(kind, content.id);
    }
  }
}
bool MatrixController::takeContent()
{
  bool any = false;
  for (auto kind : {SuiteContent::Title, SuiteContent::Timer}) {
    auto &p = pending(kind);
    if (!p)
      continue;
    any = true;
    if (suite_)
      suite_->take(kind, p->id);
    p.reset();
  }
  return any;
}
void MatrixController::dropPendingContent()
{
  pendingTitle_.reset();
  pendingTimer_.reset();
}
void MatrixController::deletePreset(const QString &name)
{
  model_.deletePreset(name);
  Q_EMIT presetsChanged();
  changed();
}
void MatrixController::load(const Configuration &config)
{
  saveTimer_.stop(); // A pending edit belongs to the outgoing collection.
  transitionTimer_.stop();
  dropPendingContent();
  programQueued_.clear(); // Its scenes are the outgoing collection's.
  programQueueTimer_.stop();
  stopAll();
  for (auto *o : outputs())
    engine_->clear(*o->video);
  releaseAllTransitions();
  // Older versions kept mappings with the show: adopt them once.
  for (const auto &mapping : config.mappings) {
    if (!mappings_.contains(mapping.displayId) && !mapping.isDefault()) {
      mappings_.insert(mapping.displayId, mapping);
      mappingTimer_.start();
    }
  }
  model_.load(config);
  wideScenes_ = config.wideScenes;
  views_ = config.multiview;
  for (auto *o : outputs())
    applyStoredMapping(*o);
  alignCanvases();
  refreshScreens();
  refreshSources();
  Q_EMIT presetsChanged();
  Q_EMIT viewChanged();
}
void MatrixController::clearCollection()
{
  saveTimer_.stop();
  dropPendingContent();
  stopAll();
  // A retired window keeps its channel's picture for a moment longer: not the input too.
  // Test patterns end with the show: the next collection starts without them.
  for (auto *o : outputs()) {
    o->pattern = TestPattern::None;
    engine_->clear(*o->video);
  }
  patternTimer_.stop();
  releaseAllTransitions();
  // Wide scenes belong to the show: their private scenes go before OBS checks what is held.
  wideScenes_.clear();
  engine_->setWideScenes({});
  views_ = {};
  // Floating outputs belong to the collection: the next one brings its own, if any.
  model_.clearCollection();
  engine_->forgetInputs();
  Q_EMIT topologyChanged();
  Q_EMIT sourcesChanged();
  Q_EMIT routesChanged();
  Q_EMIT presetsChanged();
}
} // namespace matrix
