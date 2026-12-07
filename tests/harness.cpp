// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
// Standalone real-libobs laboratory; no OBS profile or scene collection is modified.
#include "matrix-controller.hpp"
#include "obs-video-engine.hpp"
#include "matrix-dock.hpp"
#include "window-order.hpp"
#ifdef EASY_MATRIX_LAB_SUITE
// The suite's other plugins, their own controllers and interface (see CMakeLists.txt).
#include "QuickOverlay/src/controller/overlay-controller.hpp"
#include "QuickOverlay/src/obs/integration.hpp"
#include "TimeManager/src/controller/timer-controller.hpp"
#include "TimeManager/src/obs/integration.hpp"
#include "obs-suite-link.hpp"
// CuePlayer's state as the plugin writes it (its model), behind a stand-in for its calls.
#include "CuePlayer/src/model/integration.hpp"
#include <QFileInfo>
// Their texts come from their module in OBS; here the key is enough.
extern "C" const char *obs_module_text(const char *lookup) { return lookup; }
// CuePlayer's interface for the other plugins (its docs/INTEGRATION.md): cue_player_api, _state,
// _prepare, _take, _clear and the cue_player_changed signal, through OBS's proc handler. Its TAKE
// needs OBS's media player, which the lab has not; this stand-in keeps the contract: prepare makes
// a cue ready; take puts it on air (on air already: ok, nothing done; unknown or file missing: not
// ok), then the next cue is ready. The state is CuePlayer's own JSON, from its model.
namespace labcue {
cueplayer::Rundown rundown;
bool loaded = false;
int takes = 0, clears = 0; // Calls EasyMatrix made: never one it was not asked for.
void changed()
{
  calldata_t call = {};
  calldata_set_int(&call, "api", 1);
  signal_handler_signal(obs_get_signal_handler(), "cue_player_changed", &call);
  calldata_free(&call);
}
void install()
{
  static bool registered = false;
  loaded = true;
  if (registered)
    return;
  registered = true;
  proc_handler_t *procs = obs_get_proc_handler();
  proc_handler_add(procs, "void cue_player_api(out int version)",
                   [](void *, calldata_t *call) { calldata_set_int(call, "version", loaded ? 1 : 0); }, nullptr);
  proc_handler_add(procs, "void cue_player_state(out string json)", [](void *, calldata_t *call) {
    const QByteArray json = loaded ? cueplayer::integration::stateJson(rundown, {}, 0) : QByteArray();
    calldata_set_string(call, "json", json.constData());
  }, nullptr);
  proc_handler_add(procs, "void cue_player_prepare(in string id, out bool ok)", [](void *, calldata_t *call) {
    const QString id = QString::fromUtf8(calldata_string(call, "id"));
    const bool ok = loaded && rundown.cue(id);
    if (ok) {
      rundown.ready = id;
      changed();
    }
    calldata_set_bool(call, "ok", ok);
  }, nullptr);
  proc_handler_add(procs, "void cue_player_take(in string id, out bool ok)", [](void *, calldata_t *call) {
    ++takes;
    QString id = QString::fromUtf8(calldata_string(call, "id"));
    if (id.isEmpty())
      id = rundown.ready;
    const cueplayer::Cue *cue = loaded ? rundown.cue(id) : nullptr;
    bool ok = false;
    if (cue && id == rundown.onAir) {
      ok = true;
    } else if (cue && QFileInfo::exists(cue->path)) {
      rundown.onAir = id;
      if (const QString next = rundown.after(id); !next.isEmpty())
        rundown.ready = next;
      changed();
      ok = true;
    }
    calldata_set_bool(call, "ok", ok);
  }, nullptr);
  proc_handler_add(procs, "void cue_player_clear(in string player)", [](void *, calldata_t *) {
    ++clears;
    rundown.onAir.clear();
    changed();
  }, nullptr);
  signal_handler_add(obs_get_signal_handler(), "void cue_player_changed(int api)");
}
void uninstall()
{
  loaded = false;
  rundown = {};
  changed();
}
} // namespace labcue
#endif
#include "text.hpp"
#include "canvas-editor.hpp"
#include "multiview-editor.hpp"
#include "wide-scene-editor.hpp"
#include <QApplication>
#include <QElapsedTimer>
#include <QWindow>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDockWidget>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QJsonObject>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QLayout>
#include <QProgressBar>
#include <QPainter>
#include <QPushButton>
#include <QImage>
#include <QRegularExpression>
#include <QScrollArea>
#include <QToolButton>
#include <QStackedWidget>
#include <QTabBar>
#include <QTableWidget>
#include <QThread>
#include <QTimer>
#include <graphics/vec4.h>
#include <algorithm>
#include <iostream>
#include <atomic>
#include <set>
#ifdef _WIN32
#include <windows.h>
#endif

struct TestPattern { vec4 color; };
// The OBS side of an output: what its window draws, and its transition.
static matrix::ObsChannel &obsChannel(matrix::Output *o) { return matrix::ObsVideoEngine::channel(*o->video); }

static std::atomic_int renderedFrames{0};
static const char *patternName(void *) { return "EasyMatrix test pattern"; }
static void *patternCreate(obs_data_t *data, obs_source_t *)
{
  auto *pattern = new TestPattern;
  vec4_from_rgba(&pattern->color, uint32_t(obs_data_get_int(data, "color")));
  return pattern;
}
static void patternDestroy(void *data) { delete static_cast<TestPattern *>(data); }
static uint32_t patternWidth(void *) { return 1920; }
static uint32_t patternHeight(void *) { return 1080; }
static void patternRender(void *data, gs_effect_t *)
{
  ++renderedFrames;
  auto *pattern = static_cast<TestPattern *>(data);
  auto *effect = obs_get_base_effect(OBS_EFFECT_SOLID);
  gs_effect_set_vec4(gs_effect_get_param_by_name(effect, "color"), &pattern->color);
  while (gs_effect_loop(effect, "Solid"))
    gs_draw_sprite(nullptr, 0, 1920, 1080);
}
int main(int argc, char **argv)
{
#ifdef _WIN32
  const QString obsRoot = qEnvironmentVariable("EASY_MATRIX_OBS_ROOT", QStringLiteral("C:/Program Files/obs-studio"));
  const auto dllDirectory = QDir::toNativeSeparators(obsRoot + QStringLiteral("/bin/64bit"));
  SetDllDirectoryW(reinterpret_cast<LPCWSTR>(dllDirectory.utf16()));
#endif
  QApplication app(argc, argv);
  app.setApplicationName("EasyMatrix Lab");
  // Same as OBSApp: without it Qt makes every widget native and hides panel layout bugs.
  app.setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);
  // The checks below read the panel's Italian texts; the English panel has checks of its own.
  matrix::setLanguage(QStringLiteral("it-IT"));
#ifdef __APPLE__
  // The test executable lives outside OBS.app, so supply its shader directory.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  obs_add_data_path("/Applications/OBS.app/Contents/Frameworks/libobs.framework/Resources");
#pragma clang diagnostic pop
#elif defined(_WIN32)
  const auto obsData = (obsRoot + QStringLiteral("/data/libobs")).toUtf8();
#pragma warning(push)
#pragma warning(disable: 4996)
  obs_add_data_path(obsData.constData());
#pragma warning(pop)
#endif
  if (!obs_startup("en-US", nullptr, nullptr))
    return 2;
  obs_audio_info audio{};
  audio.samples_per_sec = 48000;
  audio.speakers = SPEAKERS_STEREO;
  if (!obs_reset_audio(&audio)) {
    obs_shutdown();
    return 4;
  }
  obs_video_info info{};
#ifdef __APPLE__
  info.graphics_module = app.arguments().contains("--metal")
    ? "/Applications/OBS.app/Contents/Frameworks/libobs-metal.dylib"
    : "/Applications/OBS.app/Contents/Frameworks/libobs-opengl.dylib";
#else
  // libobs uses LOAD_LIBRARY_SEARCH_DEFAULT_DIRS: PATH and the working directory
  // are insufficient when the laboratory executable lives outside the OBS directory.
  const auto graphicsModule = (obsRoot + QStringLiteral("/bin/64bit/libobs-d3d11.dll")).toUtf8();
  info.graphics_module = graphicsModule.constData();
#endif
  info.fps_num = 30;
  info.fps_den = 1;
  info.base_width = info.output_width = 1920;
  info.base_height = info.output_height = 1080;
  info.output_format = VIDEO_FORMAT_RGBA;
  info.colorspace = VIDEO_CS_709;
  info.range = VIDEO_RANGE_FULL;
  info.gpu_conversion = false;
  if (obs_reset_video(&info) != OBS_VIDEO_SUCCESS) {
    obs_shutdown();
    return 3;
  }
#ifdef __APPLE__
  // Fade, cut and the text of the multiview labels come from OBS's own plugins.
  for (const char *plugin : {"obs-transitions", "text-freetype2"}) {
    const QString base = QStringLiteral("/Applications/OBS.app/Contents/PlugIns/%1.plugin/Contents/").arg(plugin);
    const QByteArray binary = (base + QStringLiteral("MacOS/") + plugin).toUtf8();
    const QByteArray data = (base + QStringLiteral("Resources")).toUtf8();
    obs_module_t *module = nullptr;
    if (obs_open_module(&module, binary.constData(), data.constData()) == MODULE_SUCCESS)
      obs_init_module(module);
  }
#elif defined(_WIN32)
  for (const char *plugin : {"obs-transitions", "obs-text"}) {
    QString binary = obsRoot + QStringLiteral("/core/%1/%1.dll").arg(plugin);
    if (!QFileInfo::exists(binary))
      binary = obsRoot + QStringLiteral("/obs-plugins/64bit/%1.dll").arg(plugin);
    QString dataPath = obsRoot + QStringLiteral("/core/%1/data").arg(plugin);
    if (!QFileInfo::exists(dataPath))
      dataPath = obsRoot + QStringLiteral("/data/obs-plugins/%1").arg(plugin);
    const auto data = dataPath.toUtf8();
    obs_module_t *module = nullptr;
    if (obs_open_module(&module, binary.toUtf8().constData(), data.constData()) == MODULE_SUCCESS)
      obs_init_module(module);
  }
#endif
#ifdef __APPLE__
  // EASY_MATRIX_TEST_IDLE_VIDEO=file: OBS's media source, for the check on its size when idle.
  if (!qgetenv("EASY_MATRIX_TEST_IDLE_VIDEO").isEmpty() && qgetenv("EASY_MATRIX_TEST_VIDEO").isEmpty()) {
    const QString base = QStringLiteral("/Applications/OBS.app/Contents/PlugIns/obs-ffmpeg.plugin/Contents/");
    obs_module_t *module = nullptr;
    if (obs_open_module(&module, (base + QStringLiteral("MacOS/obs-ffmpeg")).toUtf8().constData(),
                        (base + QStringLiteral("Resources")).toUtf8().constData()) == MODULE_SUCCESS)
      obs_init_module(module);
  }
  // EASY_MATRIX_TEST_VIDEO=file: does an OBS media source play when only shown, as EasyMatrix
  // shows what it puts on its outputs, or only when active, as on Program? Not part of the lab.
  if (const QByteArray video = qgetenv("EASY_MATRIX_TEST_VIDEO"); !video.isEmpty()) {
    const QString base = QStringLiteral("/Applications/OBS.app/Contents/PlugIns/obs-ffmpeg.plugin/Contents/");
    obs_module_t *module = nullptr;
    if (obs_open_module(&module, (base + QStringLiteral("MacOS/obs-ffmpeg")).toUtf8().constData(),
                        (base + QStringLiteral("Resources")).toUtf8().constData()) == MODULE_SUCCESS)
      obs_init_module(module);
    const auto wait = [](int ms) {
      QEventLoop loop;
      QTimer::singleShot(ms, &loop, &QEventLoop::quit);
      loop.exec();
    };
    const auto probe = [&](const char *label, bool restartOnActivate, bool active) {
      obs_data_t *settings = obs_data_create();
      obs_data_set_bool(settings, "is_local_file", true);
      obs_data_set_string(settings, "local_file", video.constData());
      obs_data_set_bool(settings, "looping", true);
      obs_data_set_bool(settings, "restart_on_activate", restartOnActivate);
      obs_source_t *media = obs_source_create("ffmpeg_source", label, settings, nullptr);
      obs_data_release(settings);
      wait(500);
      if (active)
        obs_source_inc_active(media);
      else
        obs_source_inc_showing(media);
      wait(500);
      const int64_t t0 = obs_source_media_get_time(media);
      wait(1500);
      const int64_t t1 = obs_source_media_get_time(media);
      std::cout << "Media probe " << label << ": state " << int(obs_source_media_get_state(media)) << ", time " << t0
                << " -> " << t1 << " ms" << (t1 > t0 ? " (playing)" : " (not playing)") << std::endl;
      if (active)
        obs_source_dec_active(media);
      else
        obs_source_dec_showing(media);
      obs_source_remove(media);
      obs_source_release(media);
    };
    probe("default, shown", true, false);
    probe("default, active", true, true);
    probe("no restart on activate, shown", false, false);
    // The cue: activated and paused at once, does it show its first frame, still?
    {
      obs_data_t *settings = obs_data_create();
      obs_data_set_bool(settings, "is_local_file", true);
      obs_data_set_string(settings, "local_file", video.constData());
      obs_data_set_bool(settings, "looping", true);
      obs_source_t *media = obs_source_create("ffmpeg_source", "cue", settings, nullptr);
      obs_data_release(settings);
      wait(500);
      obs_source_inc_active(media);
      // The restart that activation causes runs on the media's own thread: pause once it plays.
      int shownAt = -1;
      for (int ms = 0; ms <= 1000 && shownAt < 0; ms += 10) {
        wait(10);
        if (obs_source_media_get_state(media) == OBS_MEDIA_STATE_PLAYING && obs_source_get_width(media) > 0) {
          obs_source_media_play_pause(media, true);
          shownAt = ms;
        }
      }
      const int64_t t0 = obs_source_media_get_time(media);
      wait(1000);
      const int64_t t1 = obs_source_media_get_time(media);
      std::cout << "Media probe cue: frame size " << obs_source_get_width(media) << "x" << obs_source_get_height(media)
                << " after " << shownAt << " ms, state " << int(obs_source_media_get_state(media)) << ", time " << t0 << " -> " << t1
                << (t1 == t0 ? " (held)" : " (moving)") << std::endl;
      obs_source_media_play_pause(media, false);
      wait(800);
      std::cout << "Media probe cue resumed: state " << int(obs_source_media_get_state(media)) << ", time "
                << obs_source_media_get_time(media) << " ms" << std::endl;
      obs_source_dec_active(media);
      obs_source_remove(media);
      obs_source_release(media);
    }
    // A TAKE through EasyMatrix's engine to a scene with the video: cued during the transition,
    // playing at its end.
    {
      obs_data_t *settings = obs_data_create();
      obs_data_set_bool(settings, "is_local_file", true);
      obs_data_set_string(settings, "local_file", video.constData());
      obs_data_set_bool(settings, "looping", true);
      obs_source_t *media = obs_source_create("ffmpeg_source", "cue take", settings, nullptr);
      obs_data_release(settings);
      obs_scene_t *from = obs_scene_create("Cue from");
      obs_scene_t *to = obs_scene_create("Cue to");
      obs_scene_add(to, media);
      {
        matrix::ObsVideoEngine engine(false);
        engine.listInputs();
        auto channel = engine.createChannel();
        matrix::Assignment fromRoute, toRoute;
        fromRoute.sourceUuid = QString::fromUtf8(obs_source_get_uuid(obs_scene_get_source(from)));
        toRoute.sourceUuid = QString::fromUtf8(obs_source_get_uuid(obs_scene_get_source(to)));
        engine.attachTransition(*channel, QStringLiteral("Dissolvenza"), fromRoute);
        engine.show(*channel, fromRoute, true, matrix::OutputMapping(), true);
        wait(400);
        engine.startTransition(*channel, toRoute, 1500);
        engine.show(*channel, toRoute, true, matrix::OutputMapping(), true);
        wait(300);
        const int64_t a = obs_source_media_get_time(media);
        const int stateA = int(obs_source_media_get_state(media));
        const uint32_t frameWidth = obs_source_get_width(media);
        wait(600);
        const int64_t b = obs_source_media_get_time(media);
        std::cout << "Media probe TAKE: during it state " << stateA << ", frame " << frameWidth << " wide, time " << a << " -> " << b
                  << (a == b ? " (cued, still)" : " (moving)") << std::endl;
        for (int i = 0; i < 20 && !engine.settleTransition(*channel); ++i)
          wait(100);
        wait(300);
        const int64_t c = obs_source_media_get_time(media);
        wait(800);
        const int64_t d = obs_source_media_get_time(media);
        std::cout << "Media probe TAKE: after it state " << int(obs_source_media_get_state(media)) << ", time " << c << " -> " << d
                  << (d > c ? " (playing)" : " (not playing)") << std::endl;
        engine.clear(*channel, true);
        engine.releaseTransition(*channel);
        engine.shutdown();
      }
      obs_source_remove(obs_scene_get_source(from));
      obs_source_remove(obs_scene_get_source(to));
      obs_scene_release(from);
      obs_scene_release(to);
      obs_source_remove(media);
      obs_source_release(media);
    }
    obs_shutdown();
    return 0;
  }
#endif
  obs_source_info sourceInfo{};
  sourceInfo.id = "easy_matrix_test_pattern";
  sourceInfo.type = OBS_SOURCE_TYPE_INPUT;
  sourceInfo.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW;
  sourceInfo.get_name = patternName;
  sourceInfo.create = patternCreate;
  sourceInfo.destroy = patternDestroy;
  sourceInfo.get_width = patternWidth;
  sourceInfo.get_height = patternHeight;
  sourceInfo.video_render = patternRender;
  obs_register_source(&sourceInfo);
  QVector<obs_source_t *> sources;
  const char *names[] = {"Test · blu", "Test · verde", "Test · rosso"};
  const uint32_t colors[] = {0xffe19139, 0xff8fce43, 0xff5050df};
  for (int i = 0; i < 3; ++i) {
    auto *data = obs_data_create();
    obs_data_set_int(data, "color", colors[i]);
    sources.append(obs_source_create(sourceInfo.id, names[i], data, nullptr));
    obs_data_release(data);
  }
#ifdef __APPLE__
  // EASY_MATRIX_TEST_FLYING_USER=dir: a real show's TAKE, rebuilt from its scene collection
  // (EASY_MATRIX_TEST_COLLECTION, read only): the OBS scene EASY_MATRIX_TEST_FROM to the custom
  // scene EASY_MATRIX_TEST_TO, on a canvas of two 1920x1080 outputs, with the installed Flying
  // Layers set as in that collection, through EasyMatrix's engine. Frames go to dir.
  if (const QString userDir = qEnvironmentVariable("EASY_MATRIX_TEST_FLYING_USER"); !userDir.isEmpty()) {
    for (const auto &[binary, data] : {std::pair{QStringLiteral("/Applications/OBS.app/Contents/PlugIns/image-source.plugin/Contents/MacOS/image-source"),
                                                 QStringLiteral("/Applications/OBS.app/Contents/PlugIns/image-source.plugin/Contents/Resources")},
                                       std::pair{QDir::homePath() + QStringLiteral("/Library/Application Support/obs-studio/plugins/flying-layers.plugin/Contents/MacOS/flying-layers"),
                                                 QDir::homePath() + QStringLiteral("/Library/Application Support/obs-studio/plugins/flying-layers.plugin/Contents/Resources")}}) {
      obs_module_t *module = nullptr;
      if (obs_open_module(&module, binary.toUtf8().constData(), data.toUtf8().constData()) == MODULE_SUCCESS)
        obs_init_module(module);
    }
    const auto wait = [](int ms) {
      QEventLoop loop;
      QTimer::singleShot(ms, &loop, &QEventLoop::quit);
      loop.exec();
    };
    // The user's own collection, read only: its sources and scenes as OBS saved them.
    const QString collectionPath = qEnvironmentVariable("EASY_MATRIX_TEST_COLLECTION");
    const QByteArray fromName = qgetenv("EASY_MATRIX_TEST_FROM");
    const QString toName = qEnvironmentVariable("EASY_MATRIX_TEST_TO");
    obs_data_t *collection = obs_data_create_from_json_file(collectionPath.toUtf8().constData());
    obs_data_array_t *savedSources = obs_data_get_array(collection, "sources");
    obs_load_sources(savedSources, nullptr, nullptr);
    obs_data_array_release(savedSources);
    QJsonObject easyMatrix;
    obs_data_t *modules = obs_data_get_obj(collection, "modules");
    easyMatrix = QJsonDocument::fromJson(QByteArray(obs_data_get_string(modules, "easy-matrix"))).object();
    obs_data_release(modules);
    obs_data_t *flySettings = nullptr;
    obs_data_array_t *savedTransitions = obs_data_get_array(collection, "transitions");
    for (size_t i = 0; i < obs_data_array_count(savedTransitions); ++i) {
      obs_data_t *entry = obs_data_array_item(savedTransitions, i);
      if (QString::fromUtf8(obs_data_get_string(entry, "id")) == QStringLiteral("flying_layers_transition"))
        flySettings = obs_data_get_obj(entry, "settings");
      obs_data_release(entry);
    }
    obs_data_array_release(savedTransitions);
    obs_data_release(collection);
    obs_source_t *scene4Source = obs_get_source_by_name(fromName.constData());
    obs_scene_t *scene4 = obs_scene_from_source(scene4Source);
    // EASY_MATRIX_TEST_FLYING_SETTINGS: "defaults" or a JSON object of settings to use instead.
    if (const QByteArray chosen = qgetenv("EASY_MATRIX_TEST_FLYING_SETTINGS"); !chosen.isEmpty()) {
      obs_data_release(flySettings);
      flySettings = chosen == "defaults" ? obs_data_create() : obs_data_create_from_json(chosen.constData());
    }
    std::cout << "User probe: Flying Layers settings " << obs_data_get_json(flySettings) << std::endl;
    obs_source_t *userFly = obs_source_create_private("flying_layers_transition", "Flying Layers", flySettings);
    obs_data_release(flySettings);
    const int takeMs = easyMatrix.value("transitionDuration").toInt(2000);
    std::cout << "User probe: " << fromName.constData() << " " << (scene4 ? "loaded" : "MISSING") << ", " << obs_source_get_width(scene4Source) << "x"
              << obs_source_get_height(scene4Source) << ", TAKE " << takeMs << " ms" << std::endl;
    {
      matrix::ObsVideoEngine engine(false);
      engine.listInputs();
      engine.setUserTransitions({userFly});
      matrix::WideSceneSpec spec;
      for (const auto &w : matrix::wideScenesFromJson(easyMatrix.value("wideScenes")))
        if (w.name == toName) {
          spec.route = matrix::wideRoute(w.id);
          spec.name = w.name;
          spec.size = w.size;
          spec.layers = w.layers;
        }
      std::cout << "User probe: custom scene " << spec.name.toStdString() << " " << spec.size.width() << "x" << spec.size.height()
                << ", " << spec.layers.size() << " layers" << std::endl;
      const auto uuid = [](obs_source_t *source) { return QString::fromUtf8(obs_source_get_uuid(source)); };
      engine.setWideScenes({spec});
      auto left = engine.createChannel();
      auto right = engine.createChannel();
      matrix::OutputMapping mapLeft, mapRight;
      mapLeft.canvas = {QSize(3840, 1080), QRect(0, 0, 1920, 1080), QStringLiteral("fit")};
      mapRight.canvas = {QSize(3840, 1080), QRect(1920, 0, 1920, 1080), QStringLiteral("fit")};
      matrix::Assignment from, to;
      from.sourceUuid = uuid(obs_scene_get_source(scene4));
      to.sourceUuid = spec.route;
      for (const auto &[channel, mapping] : {std::pair{left.get(), &mapLeft}, std::pair{right.get(), &mapRight}}) {
        engine.attachTransition(*channel, QStringLiteral("Flying Layers"), from);
        engine.show(*channel, from, true, *mapping, true);
      }
      wait(500);
      const auto grabBus = [&](matrix::VideoChannel &channel) {
        QImage image(480, 270, QImage::Format_ARGB32);
        obs_enter_graphics();
        gs_texrender_t *target = gs_texrender_create(GS_BGRA, GS_ZS_NONE);
        gs_stagesurf_t *stage = gs_stagesurface_create(480, 270, GS_BGRA);
        if (gs_texrender_begin(target, 480, 270)) {
          vec4 black;
          vec4_set(&black, 0.0f, 0.0f, 0.0f, 1.0f);
          gs_clear(GS_CLEAR_COLOR, &black, 0.0f, 0);
          gs_ortho(0.0f, 480.0f, 0.0f, 270.0f, -100.0f, 100.0f);
          matrix::drawBus(*matrix::ObsVideoEngine::channel(channel).bus, nullptr, 0, 0, 480, 270);
          gs_texrender_end(target);
          gs_stage_texture(stage, gs_texrender_get_texture(target));
          uint8_t *bytes = nullptr;
          uint32_t linesize = 0;
          if (gs_stagesurface_map(stage, &bytes, &linesize)) {
            for (int y = 0; y < 270; ++y)
              memcpy(image.scanLine(y), bytes + size_t(y) * linesize, 480 * 4);
            gs_stagesurface_unmap(stage);
          }
        }
        gs_stagesurface_destroy(stage);
        gs_texrender_destroy(target);
        obs_leave_graphics();
        return image;
      };
      const auto wall = [&] {
        QImage both(960, 270, QImage::Format_ARGB32);
        QPainter painter(&both);
        painter.drawImage(0, 0, grabBus(*left));
        painter.drawImage(480, 0, grabBus(*right));
        return both;
      };
      wall().save(QDir(userDir).filePath(QStringLiteral("u-000.png")));
      for (auto *channel : {left.get(), right.get()})
        engine.startTransition(*channel, to, takeMs);
      engine.show(*left, to, true, mapLeft, true);
      engine.show(*right, to, true, mapRight, true);
      QElapsedTimer clock;
      clock.start();
      for (int frame = 1; frame <= 30; ++frame) {
        wait(80);
        engine.settleTransition(*left);
        engine.settleTransition(*right);
        const float t = obs_transition_get_time(matrix::ObsVideoEngine::channel(*left).transition);
        wall().save(QDir(userDir).filePath(QStringLiteral("u-%1.png").arg(frame, 3, 10, QChar('0'))));
        std::cout << "User probe frame " << frame << " at " << clock.elapsed() << " ms, t=" << t << std::endl;
      }
      engine.clear(*left, true);
      engine.clear(*right, true);
      engine.releaseTransition(*left);
      engine.releaseTransition(*right);
      engine.shutdown();
    }
    obs_source_release(userFly);
    obs_source_release(scene4Source);
    obs_shutdown();
    return 0;
  }
#endif
#ifdef __APPLE__
  // EASY_MATRIX_TEST_FLYING=dir: a TAKE with the installed Flying Layers, from a 1920x1080 scene
  // to a 3840x1080 custom scene sharing two sources, sized as EasyMatrix sizes a canvas's
  // transition. Frames go to dir as PNG, with where the shared blue layer is. Not part of the lab.
  if (const QString flyDir = qEnvironmentVariable("EASY_MATRIX_TEST_FLYING"); !flyDir.isEmpty()) {
    const QString base = QDir::homePath() + QStringLiteral("/Library/Application Support/obs-studio/plugins/flying-layers.plugin/Contents/");
    obs_module_t *module = nullptr;
    if (obs_open_module(&module, (base + QStringLiteral("MacOS/flying-layers")).toUtf8().constData(),
                        (base + QStringLiteral("Resources")).toUtf8().constData()) == MODULE_SUCCESS)
      obs_init_module(module);
    const auto wait = [](int ms) {
      QEventLoop loop;
      QTimer::singleShot(ms, &loop, &QEventLoop::quit);
      loop.exec();
    };
    const auto place = [](obs_scene_t *into, obs_source_t *source, int x, int y, int w, int h) {
      obs_sceneitem_t *it = obs_scene_add(into, source);
      obs_transform_info info{};
      vec2_set(&info.pos, float(x), float(y));
      vec2_set(&info.scale, 1.0f, 1.0f);
      info.alignment = OBS_ALIGN_LEFT | OBS_ALIGN_TOP;
      info.bounds_type = OBS_BOUNDS_STRETCH;
      info.bounds_alignment = OBS_ALIGN_CENTER;
      vec2_set(&info.bounds, float(w), float(h));
      info.crop_to_bounds = true;
      obs_sceneitem_set_info2(it, &info);
    };
    obs_scene_t *standard = obs_scene_create_private("Standard probe");
    place(standard, sources[0], 100, 100, 400, 300);   // Blue: shared.
    place(standard, sources[2], 1400, 700, 400, 300);  // Red: shared.
    obs_data_t *wideSettings = obs_data_create();
    obs_data_set_bool(wideSettings, "custom_size", true);
    obs_data_set_int(wideSettings, "cx", 3840);
    obs_data_set_int(wideSettings, "cy", 1080);
    obs_data_t *wideDescription = obs_data_create();
    obs_data_set_string(wideDescription, "id", "scene");
    obs_data_set_string(wideDescription, "name", "Custom probe");
    obs_data_set_obj(wideDescription, "settings", wideSettings);
    obs_source_t *custom = obs_load_private_source(wideDescription);
    obs_data_release(wideSettings);
    obs_data_release(wideDescription);
    obs_source_load(custom);
    place(obs_scene_from_source(custom), sources[0], 0, 0, 1000, 1080);
    place(obs_scene_from_source(custom), sources[2], 2840, 0, 1000, 1080);
    obs_source_t *fly = obs_source_create_private("flying_layers_transition", "FL probe", nullptr);
    std::cout << "Flying probe: transition " << (fly ? "created" : "MISSING") << std::endl;
    obs_transition_set_size(fly, 3840, 1080);
    obs_transition_set_scale_type(fly, OBS_TRANSITION_SCALE_ASPECT);
    obs_transition_set_alignment(fly, OBS_ALIGN_CENTER);
    obs_transition_set(fly, obs_scene_get_source(standard));
    obs_source_inc_showing(fly);
    wait(300);
    const auto grab = [&](int w, int h) {
      QImage image(w, h, QImage::Format_ARGB32);
      image.fill(Qt::magenta);
      obs_enter_graphics();
      gs_texrender_t *target = gs_texrender_create(GS_BGRA, GS_ZS_NONE);
      gs_stagesurf_t *stage = gs_stagesurface_create(uint32_t(w), uint32_t(h), GS_BGRA);
      if (gs_texrender_begin(target, uint32_t(w), uint32_t(h))) {
        vec4 black;
        vec4_set(&black, 0.0f, 0.0f, 0.0f, 1.0f);
        gs_clear(GS_CLEAR_COLOR, &black, 0.0f, 0);
        gs_ortho(0.0f, 3840.0f, 0.0f, 1080.0f, -100.0f, 100.0f);
        obs_source_video_render(fly);
        gs_texrender_end(target);
        gs_stage_texture(stage, gs_texrender_get_texture(target));
        uint8_t *data = nullptr;
        uint32_t linesize = 0;
        if (gs_stagesurface_map(stage, &data, &linesize)) {
          for (int y = 0; y < h; ++y)
            memcpy(image.scanLine(y), data + size_t(y) * linesize, size_t(w) * 4);
          gs_stagesurface_unmap(stage);
        }
      }
      gs_stagesurface_destroy(stage);
      gs_texrender_destroy(target);
      obs_leave_graphics();
      return image;
    };
    // Where the blue layer is, in canvas pixels, from a 960x270 picture of the 3840x1080 frame.
    const auto blueBox = [](const QImage &image) {
      int x0 = 1 << 20, x1 = -1, y0 = 1 << 20, y1 = -1;
      for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) {
          const QRgb p = image.pixel(x, y);
          if (qBlue(p) > 150 && qRed(p) < 110) {
            x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y);
          }
        }
      return x1 < 0 ? QRect() : QRect(x0 * 4, y0 * 4, (x1 - x0 + 1) * 4, (y1 - y0 + 1) * 4);
    };
    QImage before = grab(960, 270);
    before.save(QDir(flyDir).filePath(QStringLiteral("fly-00-before.png")));
    std::cout << "Flying probe at rest: blue " << blueBox(before).x() << "," << blueBox(before).y() << " " << blueBox(before).width() << "x" << blueBox(before).height() << std::endl;
    obs_transition_start(fly, OBS_TRANSITION_MODE_AUTO, 1500, custom);
    QElapsedTimer clock;
    clock.start();
    for (int frame = 1; frame <= 18; ++frame) {
      wait(100);
      const float t = obs_transition_get_time(fly);
      const QImage image = grab(960, 270);
      image.save(QDir(flyDir).filePath(QStringLiteral("fly-%1.png").arg(frame, 2, 10, QChar('0'))));
      const QRect box = blueBox(image);
      std::cout << "Flying probe t=" << t << " blue " << box.x() << "," << box.y() << " " << box.width() << "x" << box.height() << std::endl;
      if (t >= 1.0f) {
        obs_source_t *target = obs_transition_get_active_source(fly);
        obs_transition_set(fly, target);
        obs_source_release(target);
      }
    }
    obs_source_dec_showing(fly);
    obs_transition_clear(fly);
    obs_source_release(fly);
    obs_source_release(custom);
    obs_scene_release(standard);
    // The same TAKE through EasyMatrix's own engine: a canvas of two 1920x1080 outputs, the
    // installed Flying Layers as the user's transition, the custom scene built by the engine.
    {
      obs_scene_t *shown = obs_scene_create("Standard pipeline"); // Public: an input, as in OBS.
      place(shown, sources[0], 100, 100, 400, 300);
      place(shown, sources[2], 1400, 700, 400, 300);
      obs_source_t *userFly = obs_source_create_private("flying_layers_transition", "Flying Layers", nullptr);
      {
        matrix::ObsVideoEngine engine(false);
        engine.listInputs();
        engine.setUserTransitions({userFly});
        matrix::WideSceneSpec spec;
        spec.route = matrix::wideRoute(QStringLiteral("probe"));
        spec.name = QStringLiteral("Custom pipeline");
        spec.size = QSize(3840, 1080);
        spec.layers = {{QString::fromUtf8(obs_source_get_uuid(sources[0])), QStringLiteral("blue"), QRect(0, 0, 1000, 1080), QStringLiteral("stretch")},
                       {QString::fromUtf8(obs_source_get_uuid(sources[2])), QStringLiteral("red"), QRect(2840, 0, 1000, 1080), QStringLiteral("stretch")}};
        engine.setWideScenes({spec});
        auto left = engine.createChannel();
        auto right = engine.createChannel();
        matrix::OutputMapping mapLeft, mapRight;
        mapLeft.canvas = {QSize(3840, 1080), QRect(0, 0, 1920, 1080), QStringLiteral("fit")};
        mapRight.canvas = {QSize(3840, 1080), QRect(1920, 0, 1920, 1080), QStringLiteral("fit")};
        matrix::Assignment standardRoute;
        standardRoute.sourceUuid = QString::fromUtf8(obs_source_get_uuid(obs_scene_get_source(shown)));
        matrix::Assignment customRoute;
        customRoute.sourceUuid = spec.route;
        for (const auto &[channel, mapping] : {std::pair{left.get(), &mapLeft}, std::pair{right.get(), &mapRight}}) {
          engine.attachTransition(*channel, QStringLiteral("Flying Layers"), standardRoute);
          engine.show(*channel, standardRoute, true, *mapping, true);
        }
        wait(300);
        const auto grabBus = [&](matrix::VideoChannel &channel) {
          QImage image(480, 270, QImage::Format_ARGB32);
          obs_enter_graphics();
          gs_texrender_t *target = gs_texrender_create(GS_BGRA, GS_ZS_NONE);
          gs_stagesurf_t *stage = gs_stagesurface_create(480, 270, GS_BGRA);
          if (gs_texrender_begin(target, 480, 270)) {
            vec4 black;
            vec4_set(&black, 0.0f, 0.0f, 0.0f, 1.0f);
            gs_clear(GS_CLEAR_COLOR, &black, 0.0f, 0);
            gs_ortho(0.0f, 480.0f, 0.0f, 270.0f, -100.0f, 100.0f);
            matrix::drawBus(*matrix::ObsVideoEngine::channel(channel).bus, nullptr, 0, 0, 480, 270);
            gs_texrender_end(target);
            gs_stage_texture(stage, gs_texrender_get_texture(target));
            uint8_t *data = nullptr;
            uint32_t linesize = 0;
            if (gs_stagesurface_map(stage, &data, &linesize)) {
              for (int y = 0; y < 270; ++y)
                memcpy(image.scanLine(y), data + size_t(y) * linesize, 480 * 4);
              gs_stagesurface_unmap(stage);
            }
          }
          gs_stagesurface_destroy(stage);
          gs_texrender_destroy(target);
          obs_leave_graphics();
          return image;
        };
        const auto wall = [&] {
          QImage both(960, 270, QImage::Format_ARGB32);
          QPainter painter(&both);
          painter.drawImage(0, 0, grabBus(*left));
          painter.drawImage(480, 0, grabBus(*right));
          return both;
        };
        const QImage atRest = wall();
        atRest.save(QDir(flyDir).filePath(QStringLiteral("em-00-before.png")));
        std::cout << "EasyMatrix probe at rest: blue " << blueBox(atRest).x() << "," << blueBox(atRest).y() << " "
                  << blueBox(atRest).width() << "x" << blueBox(atRest).height() << std::endl;
        for (auto *channel : {left.get(), right.get()})
          engine.startTransition(*channel, customRoute, 1500);
        engine.show(*left, customRoute, true, mapLeft, true);
        engine.show(*right, customRoute, true, mapRight, true);
        for (int frame = 1; frame <= 18; ++frame) {
          wait(100);
          engine.settleTransition(*left);
          engine.settleTransition(*right);
          const float t = obs_transition_get_time(matrix::ObsVideoEngine::channel(*left).transition);
          const QImage image = wall();
          image.save(QDir(flyDir).filePath(QStringLiteral("em-%1.png").arg(frame, 2, 10, QChar('0'))));
          const QRect box = blueBox(image);
          std::cout << "EasyMatrix probe t=" << t << " blue " << box.x() << "," << box.y() << " " << box.width() << "x" << box.height() << std::endl;
        }
        engine.clear(*left, true);
        engine.clear(*right, true);
        engine.releaseTransition(*left);
        engine.releaseTransition(*right);
        engine.shutdown();
      }
      obs_source_release(userFly);
      obs_source_remove(obs_scene_get_source(shown));
      obs_scene_release(shown);
    }
    for (auto *source : sources)
      obs_source_release(source);
    obs_shutdown();
    return 0;
  }
#endif
  auto *scene = obs_scene_create("Scena test · blu + verde");
  obs_scene_add(scene, sources[0]);
  auto *item = obs_scene_add(scene, sources[1]);
  vec2 scale;
  vec2_set(&scale, 0.5f, 0.5f);
  obs_sceneitem_set_scale(item, &scale);
  // In OBS a source exists for the user only inside a scene: red gets one of its own.
  auto *redScene = obs_scene_create("Scena test · rosso");
  obs_scene_add(redScene, sources[2]);
  auto *engine = new matrix::ObsVideoEngine(false);
  // OBS's chosen transition in the laboratory: a cut, so a click in Diretta (which follows it)
  // shows at once and the rendering checks read the new picture. Fades are tested on purpose.
  engine->setLabCurrentTransition(QStringLiteral("Taglio"));
  auto *controller = new matrix::MatrixController(engine);
  QTemporaryDir mappingStore;
  controller->setMappingStore(mappingStore.filePath("mappings.json"));
  controller->refreshSources();
  QMainWindow window;
  auto *dock = new matrix::MatrixDock(controller);
  // A real dock, as in OBS: it can float and be moved with its previews inside.
  auto *holder = new QDockWidget(QStringLiteral("EasyMatrix"), &window);
  holder->setWidget(dock);
  window.addDockWidget(Qt::BottomDockWidgetArea, holder);
  // --windows N: several floating outputs, to try the panel without external displays.
  const auto windowsArgument = app.arguments().indexOf("--windows");
  if (windowsArgument >= 0 && windowsArgument + 1 < app.arguments().size())
    for (int i = app.arguments()[windowsArgument + 1].toInt(); i > 0; --i)
      controller->addWindowOutput();
  window.setWindowTitle("EasyMatrix — laboratorio libobs");
  window.resize(1050, 780);
  // OBS order: the collection is loaded, so the cards are rebuilt, before the main window exists.
  controller->load(controller->configuration());
  window.show();
  int failures = 0;
  // EASY_MATRIX_TEST_TIMES=1: milliseconds since the start before each line, to see where time goes.
  QElapsedTimer clock;
  clock.start();
  const bool times = !qgetenv("EASY_MATRIX_TEST_TIMES").isEmpty();
  auto check = [&failures, &clock, times](bool pass, const char *text) {
    if (times)
      std::cout << clock.elapsed() << " ";
    std::cout << (pass ? "PASS " : "FAIL ") << text << std::endl;
    if (!pass)
      ++failures;
  };
  // --only a,b: only these sections of the lab, as scripts/test-changed.sh picks them from the
  // files changed. The setup, the collection changes, Preview/TAKE and the cleanup always run:
  // later sections stand on them. Without --only, everything runs.
  static const QStringList sections{"panel",    "presets", "screens",   "floating", "mapping", "labels",     "patterns",
                                    "canvas",   "multiview", "wide",    "program",  "transitions", "freeze", "suite"};
  QStringList only;
  if (const int at = app.arguments().indexOf("--only"); at >= 0 && at + 1 < app.arguments().size())
    only = app.arguments()[at + 1].split(QLatin1Char(','), Qt::SkipEmptyParts);
  if (app.arguments().contains("--list-sections")) {
    std::cout << sections.join(QLatin1Char(' ')).toStdString() << std::endl;
    return 0;
  }
  for (const auto &name : only)
    if (!sections.contains(name)) {
      std::cerr << "Unknown section: " << name.toStdString() << ". Sections: " << sections.join(QLatin1Char(' ')).toStdString() << std::endl;
      return 2;
    }
  const auto runs = [only](const char *name) { return only.isEmpty() || only.contains(QLatin1String(name)); };
  const bool selfTest = app.arguments().contains("--self-test");
  const int benchmarkArg = app.arguments().indexOf("--benchmark-seconds");
  const int benchmarkSeconds = benchmarkArg >= 0 ? std::clamp(app.arguments().value(benchmarkArg + 1).toInt(), 1, 3600) : 0;
  if (selfTest) {
    // Exercise the controller's persistence without any visible output or personal files.
    matrix::MatrixController probe(new matrix::ObsVideoEngine(false));
    probe.refreshSources();
    const QString probeId = probe.outputs().front()->assignment.displayId;
    const QString blue = QString::fromUtf8(obs_source_get_uuid(sources[0]));
    matrix::CollectionStore store;
    const QByteArray future = R"({"version":99,"routes":[],"future":"keep"})";
    probe.load(store.load(future, {}));
    int edits = 0, saves = 0, notices = 0;
    QObject::connect(&probe, &matrix::MatrixController::configurationEdited, &probe, [&] { ++edits; store.markChanged(); });
    QObject::connect(&probe, &matrix::MatrixController::configurationChanged, &probe, [&] { ++saves; });
    QObject::connect(&probe, &matrix::MatrixController::message, &probe, [&](const QString &) { ++notices; });
    probe.route(probeId, blue);
    check(edits == 1 && saves == 0 && store.save(probe.configuration()).preserved == future,
          "An edit preserves the unreadable collection even before the deferred save");
    probe.load(store.load(future, {}));
    QEventLoop wait;
    QTimer::singleShot(650, &wait, &QEventLoop::quit);
    wait.exec();
    check(saves == 0 && store.save(probe.configuration()).saved == future,
          "Loading a collection cancels the outgoing save timer and leaves future data untouched");

    QTemporaryDir files;
    const QString path = files.filePath("mappings.json");
    probe.setMappingStore(path);
    matrix::OutputMapping mapping;
    mapping.label = QStringLiteral("LED test");
    probe.setOutputMapping(probeId, mapping);
    probe.saveMappings();
    check(edits == 1, "Installation mappings do not mark a scene collection as edited");
    {
      QFile file(path);
      check(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write("broken mapping JSON") == 19,
            "The broken mapping fixture is written");
    }
    probe.setMappingStore(path);
    QFile backup(path + QStringLiteral(".non-letto"));
    check(backup.open(QIODevice::ReadOnly) && backup.readAll() == QByteArray("broken mapping JSON") && probe.output(probeId)->mapping.label == mapping.label,
          "A broken mapping file is backed up without clearing the current mappings");
    probe.saveMappings();
    {
      QFile file(path);
      check(file.open(QIODevice::ReadOnly) && QJsonDocument::fromJson(file.readAll()).object().value("mappings").toArray().size() == 1,
            "Recovered mappings can be saved after the original has been preserved");
    }
    const QString directory = files.filePath("unreadable-directory");
    QDir().mkpath(directory);
    probe.setMappingStore(directory);
    probe.saveMappings();
    check(QFileInfo(directory).isDir() && probe.output(probeId)->mapping.label == mapping.label,
          "If recovery cannot copy the original, saving cannot replace it");
    QCoreApplication::processEvents();
    check(notices >= 2, "Recovery errors reach the panel after its startup connections exist");

    matrix::RenderBus bus;
    bus.set(sources[0], false, false);
    const auto unchanged = std::atomic_load(&bus.frame);
    bus.set(sources[0], false, false);
    check(std::atomic_load(&bus.frame) == unchanged, "Unchanged routing reuses the immutable render snapshot");
    bus.set(sources[0], false, false, false, mapping);
    check(std::atomic_load(&bus.frame) != unchanged, "A mapping change replaces the render snapshot");
  }
  const auto pluginArgument = app.arguments().indexOf("--verify-plugin");
  if (pluginArgument >= 0 && pluginArgument + 1 < app.arguments().size()) {
    obs_module_t *module = nullptr;
    const auto binary = app.arguments()[pluginArgument + 1].toUtf8();
    check(obs_open_module(&module, binary.constData(), "") == MODULE_SUCCESS,
          "Packaged plugin loads and passes the libobs module ABI/export checks");
    check(module && QString::fromUtf8(obs_get_module_author(module)) == QStringLiteral("YearNorth"),
          "The packaged plugin tells OBS its author is YearNorth");
    // No obs_init_module: the harness is not the full OBS frontend.
  }
  if (selfTest && !controller->outputs().empty()) {
    const QString id = controller->outputs()[0]->assignment.displayId;
    const QString blue =QString::fromUtf8(obs_source_get_uuid(sources[0]));
    const QString green = QString::fromUtf8(obs_source_get_uuid(sources[1]));
    auto initial = controller->configuration();
    initial.routes.append({"lab-offline", "Test disconnected display", blue, "Test · blu", false});
    controller->load(initial);
    controller->route(id, blue);
    controller->route("lab-offline", blue);
    check(controller->output(id)->assignment.sourceUuid == controller->output("lab-offline")->assignment.sourceUuid,
      "One source can feed multiple output assignments");
    controller->route("lab-offline", green);
    check(controller->output(id)->assignment.sourceUuid == blue, "Switching an output leaves the other assignment independent");
    controller->start("lab-offline");
    check(!controller->output("lab-offline")->projector, "Disconnected displays cannot start a projector");
    controller->savePreset("Blue");
    controller->route(id, green);
    controller->recallPreset("Blue");
    check(controller->output(id)->assignment.sourceUuid == blue, "Preset restores source by UUID");
    controller->route(id, green);
    controller->route(id, blue);
    controller->start(id);
    QTimer::singleShot(1000, &window, [&, id, blue, green] {
      auto *out = controller->output(id);
      const auto settle = [] {
        QEventLoop loop;
        QTimer::singleShot(300, &loop, &QEventLoop::quit);
        loop.exec();
      };
      check(dock->findChildren<matrix::RenderSurface *>().isEmpty(), "The panel creates no native video surfaces");
      auto *table = dock->findChild<QTableWidget *>();
      check(table && table->rowCount() == controller->inputs().size() + 1 && table->item(0, 0)->text() == QStringLiteral("Follow Program"),
        "The matrix has a Follow Program row and no black row");
      if (runs("panel")) {
      // Compact panel: it must fit beside the other OBS docks.
      const auto minimum = dock->minimumSizeHint().expandedTo(dock->minimumSize());
      std::cout << "Panel minimum size: " << minimum.width() << "x" << minimum.height() << std::endl;
      check(minimum.width() <= 320 && minimum.height() <= 280, "The panel fits in 320x280 points");
      controller->setTakeMode(true);
      const auto takeMinimum = dock->minimumSizeHint().expandedTo(dock->minimumSize());
      std::cout << "Panel minimum size with Preview/TAKE: " << takeMinimum.width() << "x" << takeMinimum.height() << std::endl;
      // One more row, with words instead of bare icons: transition, Scarta and TAKE.
      check(takeMinimum.width() <= 320 && takeMinimum.height() <= 320, "With Preview/TAKE on, the panel fits in 320x320 points");
      check(dock->findChild<QPushButton *>(QStringLiteral("take"))->text() == QStringLiteral("TAKE") &&
        dock->findChild<QPushButton *>(QStringLiteral("take"))->width() >= dock->findChild<QPushButton *>(QStringLiteral("take"))->sizeHint().width() &&
        dock->findChild<QToolButton *>(QStringLiteral("directToggle"))->isChecked() == !controller->takeMode(),
        "TAKE has room for its whole text");
      {
        auto *directButton = dock->findChild<QToolButton *>(QStringLiteral("directToggle"));
        auto *previewButton = dock->findChild<QToolButton *>(QStringLiteral("takeToggle"));
        check(!directButton->icon().isNull() && !previewButton->icon().isNull() &&
          directButton->toolButtonStyle() == Qt::ToolButtonIconOnly && previewButton->toolButtonStyle() == Qt::ToolButtonIconOnly &&
          directButton->width() == 32 && previewButton->width() == 32 && directButton->height() == 26 &&
          directButton->accessibleName() == QStringLiteral("Diretta") && !previewButton->accessibleName().isEmpty() &&
          !directButton->toolTip().isEmpty() && !previewButton->toolTip().isEmpty(),
          "Diretta and Preview are icon buttons like Matrice and Preset, named in tooltips and for screen readers");
      }
      {
        // The same panel in English, as OBS set to English shows it: every text found, still compact.
        matrix::setLanguage(QStringLiteral("en-US"));
        auto *english = new matrix::MatrixDock(controller);
        english->show();
        settle();
        const auto englishMinimum = english->minimumSizeHint().expandedTo(english->minimumSize());
        std::cout << "English panel minimum size with Preview/TAKE: " << englishMinimum.width() << "x" << englishMinimum.height() << std::endl;
        check(englishMinimum.width() <= 320 && englishMinimum.height() <= 320, "In English, with Preview/TAKE on, the panel fits in 320x320 points");
        QStringList shown;
        for (auto *widget : english->findChildren<QWidget *>()) {
          shown << widget->toolTip() << widget->accessibleName();
          if (auto *button = qobject_cast<QAbstractButton *>(widget))
            shown << button->text();
          if (auto *label = qobject_cast<QLabel *>(widget))
            shown << label->text();
          if (auto *edit = qobject_cast<QLineEdit *>(widget))
            shown << edit->placeholderText();
          if (auto *combo = qobject_cast<QComboBox *>(widget)) {
            shown << combo->placeholderText();
            for (int i = 0; i < combo->count(); ++i)
              shown << combo->itemText(i);
          }
          if (auto *tabs = qobject_cast<QTabBar *>(widget))
            for (int i = 0; i < tabs->count(); ++i)
              shown << tabs->tabText(i) << tabs->tabToolTip(i);
          if (auto *table = qobject_cast<QTableWidget *>(widget))
            for (int c = 0; c < table->columnCount(); ++c)
              if (auto *heading = table->horizontalHeaderItem(c))
                shown << heading->text() << heading->toolTip();
        }
        const QRegularExpression key(QStringLiteral("^[A-Z][A-Za-z]*(\\.[A-Za-z]+)+$"));
        QStringList leaked;
        for (const auto &t : shown)
          if (key.match(t).hasMatch() || t == QStringLiteral("Scarta") || t == QStringLiteral("Uscite") || t == QStringLiteral("Diretta"))
            leaked << t;
        if (!leaked.isEmpty())
          std::cout << "Untranslated: " << leaked.join(QStringLiteral(", ")).toStdString() << std::endl;
        check(leaked.isEmpty(), "The English panel shows no key and no Italian word");
        check(english->findChild<QPushButton *>(QStringLiteral("discard"))->accessibleName() == QStringLiteral("Discard") &&
          english->findChild<QToolButton *>(QStringLiteral("directToggle"))->text() == QStringLiteral("Direct") &&
          english->findChild<QToolButton *>(QStringLiteral("outputsToggle"))->text() == QStringLiteral("Outputs"),
          "The English panel speaks English");
        delete english;
        matrix::setLanguage(QStringLiteral("it-IT"));
      }
      controller->setTakeMode(false);
      check(dock->findChild<QWidget *>(QStringLiteral("takeBar"))->isVisible() &&
        !dock->findChild<QPushButton *>(QStringLiteral("take"))->isEnabled() &&
        !dock->findChild<QPushButton *>(QStringLiteral("discard"))->isEnabled() &&
        dock->findChild<QComboBox *>(QStringLiteral("transitions"))->isEnabled(),
        "In Diretta the TAKE row stays: TAKE and Scarta off, the transition still chosen there");
      auto *outputsList = dock->findChild<QScrollArea *>();
      auto *outputsToggle = dock->findChild<QToolButton *>(QStringLiteral("outputsToggle"));
      check(outputsList->isHidden() && outputsToggle->isEnabled(), "The outputs list starts collapsed in matrix mode");
      outputsToggle->click();
      check(!outputsList->isHidden() && controller->outputsExpanded(), "The outputs list opens with a click");
      controller->setViewMode("preset");
      check(!outputsList->isHidden() && outputsToggle->isEnabled(), "In preset mode the outputs list keeps its state and can be closed");
      outputsToggle->click();
      check(outputsList->isHidden() && !controller->outputsExpanded(), "The outputs list closes in preset mode too");
      outputsToggle->click();
      controller->setViewMode("matrix");
      outputsToggle->click();
      check(outputsList->isHidden() && !controller->outputsExpanded(), "The outputs list closes again in matrix mode");
      {
        // Every screen out of the matrix: no row to list, so the section takes no room at all, and
        // its heading says why in its tooltip. Even when it had been left open.
        controller->setOutputsExpanded(true);
        QStringList excluded, running; // Taking a screen out stops its output: put it all back after.
        for (auto *o : controller->outputs())
          if (!matrix::isAddedOutput(o->assignment.displayId) && !controller->isControlScreen(o->assignment.displayId)) {
            if (o->projector)
              running << o->assignment.displayId;
            controller->setControlScreen(o->assignment.displayId, true);
            excluded << o->assignment.displayId;
          }
        settle();
        bool onlyScreens = true;
        for (auto *o : controller->outputs())
          onlyScreens = onlyScreens && !matrix::isAddedOutput(o->assignment.displayId);
        if (const int at = app.arguments().indexOf(QStringLiteral("--save-patterns")); at >= 0 && at + 1 < app.arguments().size())
          dock->grab().toImage().save(QDir(app.arguments()[at + 1]).filePath(QStringLiteral("outputs-none.png")));
        check(onlyScreens && !excluded.isEmpty() && outputsList->isHidden() && !outputsToggle->isEnabled() &&
          outputsToggle->text() == QStringLiteral("Uscite · nessuna") && outputsToggle->arrowType() == Qt::NoArrow &&
          outputsToggle->toolTip().contains(QStringLiteral("Tutti gli schermi sono fuori dalla matrice")),
          "Every screen out of the matrix: the Outputs section takes no room, says «nessuna» and why");
        for (const auto &screen : excluded)
          controller->setControlScreen(screen, false);
        for (const auto &screen : running)
          controller->start(screen);
        controller->setOutputsExpanded(false);
        settle();
        check(outputsList->isHidden() && outputsToggle->isEnabled() && outputsToggle->text() == QStringLiteral("Uscite") &&
          outputsToggle->arrowType() == Qt::RightArrow, "With the screens back the section is as before, closed");
      }
      auto *filterButton = dock->findChild<QPushButton *>(QStringLiteral("filterButton"));
      auto *filterMenu = filterButton->findChild<QMenu *>();
      check(!filterButton->menu() && filterMenu && filterMenu->actions().size() == 3, "The filter icon has no menu arrow painted over it");
      const int allRows = table->rowCount();
      filterMenu->actions()[1]->trigger();
      check(table->rowCount() < allRows && table->rowCount() >= 1 && filterButton->isChecked(), "Filtering hides inputs and lights the button, keeping Follow Program");
      filterMenu->actions()[0]->trigger();
      check(table->rowCount() == allRows && !filterButton->isChecked(), "Removing the filter restores the inputs");
      auto *matrixView = dock->findChild<QToolButton *>(QStringLiteral("matrixView"));
      auto *presetView = dock->findChild<QToolButton *>(QStringLiteral("presetView"));
      check(matrixView && presetView && !matrixView->icon().isNull() && !presetView->icon().isNull() &&
        matrixView->toolButtonStyle() == Qt::ToolButtonIconOnly && presetView->toolButtonStyle() == Qt::ToolButtonIconOnly,
        "Matrix and Preset are icon buttons, with no text");
      check(matrixView->width() == presetView->width() && matrixView->width() == 32 && matrixView->height() == 26 &&
        matrixView->accessibleName() == QStringLiteral("Matrice") && presetView->accessibleName() == QStringLiteral("Preset") &&
        !matrixView->toolTip().isEmpty() && !presetView->toolTip().isEmpty(),
        "The view buttons are as wide as their icon, named for screen readers and in their tooltips");
      check(!dock->findChild<QPushButton *>(QStringLiteral("listLayout"))->icon().isNull() &&
        !dock->findChild<QPushButton *>(QStringLiteral("gridLayout"))->icon().isNull(), "The preset layouts are icon buttons");
      presetView->click();
      check(controller->viewMode() == QStringLiteral("preset") && presetView->isChecked() && !matrixView->isChecked(),
        "The Preset button switches the view");
      matrixView->click();
      check(controller->viewMode() == QStringLiteral("matrix") && matrixView->isChecked(), "The Matrix button switches the view back");
      controller->setViewMode("preset");
      check(presetView->isChecked() && !matrixView->isChecked(), "The view buttons follow a view loaded from the collection");
      controller->setViewMode("matrix");
      check(!dock->findChild<QPushButton *>(QStringLiteral("blackout")), "There is no blackout control");
      // The panel has its own look, from the approved draft, set on the panel only: the rest of
      // OBS keeps its theme.
      check(dock->styleSheet().contains(QStringLiteral("#easyMatrix")) && qApp->styleSheet().isEmpty() &&
        window.styleSheet().isEmpty(), "The panel's own style applies to the panel only");
      check(dock->findChild<QToolButton *>(QStringLiteral("outputsToggle"))->toolTip().contains(QStringLiteral(EASY_MATRIX_VERSION)) &&
        dock->findChild<QLabel *>(QStringLiteral("versionLabel"))->isHidden() ==
          QString::fromUtf8(obs_get_version_string()).startsWith(QStringLiteral(EASY_MATRIX_TESTED_OBS)),
        "The version is in the tooltip of Uscite, and shows in the panel only on an untested OBS");
      {
        // Credits and donations: in a dialog behind a small button, never among the live controls.
        auto *aboutButton = dock->findChild<QPushButton *>(QStringLiteral("about"));
        check(aboutButton && aboutButton->property("iconOnly").toBool() && aboutButton->size() == QSize(26, 26) &&
          dock->findChild<QToolButton *>(QStringLiteral("outputsToggle"))->toolTip().contains(QStringLiteral("Giordano Fiacchini")),
          "A square i button opens the credits, and the tooltip of Uscite names the author");
        std::unique_ptr<QDialog> about(dock->createAboutDialog());
        QStringList texts;
        for (auto *label : about->findChildren<QLabel *>())
          texts.append(label->text());
        const QString all = texts.join(QChar('\n'));
        auto *donate = about->findChild<QPushButton *>(QStringLiteral("donate"));
        check(all.contains(QStringLiteral("Sviluppato da Giordano Fiacchini")) && all.contains(QStringLiteral("© 2026 YearNorth · Licenza")) &&
          all.count(QStringLiteral("Giordano Fiacchini")) == 1 &&
          all.contains(QStringLiteral("YearNorth")) && all.contains(QStringLiteral("https://yearnorth.com")) &&
          all.contains(QStringLiteral("GPL-2.0-or-later")) && all.contains(QStringLiteral(EASY_MATRIX_VERSION)) &&
          all.contains(QStringLiteral("è gratuito e open source")) && all.contains(QStringLiteral("ridistribuirlo")) &&
          all.contains(QStringLiteral("github.com/YearNorth/easy-matrix")) && all.contains(QStringLiteral("donazione facoltativa")) &&
          !all.contains(QStringLiteral("acquist")),
          "The credits say EasyMatrix is free and open source, where its code is, and that a donation is optional");
        check(donate && donate->text() == QStringLiteral("Offrimi un caffè") &&
          donate->property("url").toString() == QStringLiteral("https://buymeacoffee.com/yearnorth") &&
          !about->findChild<QCheckBox *>(), "The i button is information only, with Buy Me a Coffee for donations");
        auto *page = about->findChild<QPushButton *>(QStringLiteral("productPage"));
        check(page && page->property("url").toString() == QStringLiteral("https://yearnorth.com/it/easymatrix#get-plugin") &&
          about->windowTitle() == QStringLiteral("Informazioni su EasyMatrix"),
          "Informazioni links to the plugin's page on the site, as in every YearNorth plugin");
        // EASY_MATRIX_ABOUT_PNG=<file>: a picture of the dialog, for checking its look.
        if (const auto png = qEnvironmentVariable("EASY_MATRIX_ABOUT_PNG"); !png.isEmpty()) {
          about->show();
          QCoreApplication::processEvents();
          about->grab().save(png);
          about->hide();
        }
      }
      // Icon buttons are square and use the plugin's own icons, not the OBS theme's.
      {
        bool square = true;
        bool ownIcons = true;
        int count = 0;
        for (auto *button : dock->findChildren<QPushButton *>()) {
          if (!button->property("iconOnly").toBool())
            continue;
          ++count;
          square = square && button->width() == 26 && button->height() == 26 && button->minimumSize() == QSize(26, 26) && button->maximumSize() == QSize(26, 26);
          ownIcons = ownIcons && button->property("class").toString().isEmpty() && (!button->icon().isNull() || !button->text().isEmpty());
        }
        check(count >= 12 && square, "Every icon button is a 26 x 26 square");
        // An OBS theme that widens push buttons, as in the user's OBS: they must stay square.
        qApp->setStyleSheet(QStringLiteral("QPushButton { min-width: 40px; padding: 4px 12px; min-height: 30px; }"));
        QCoreApplication::processEvents();
        bool stillSquare = true;
        for (auto *button : dock->findChildren<QPushButton *>())
          if (button->property("iconOnly").toBool())
            stillSquare = stillSquare && button->sizeHint() == QSize(26, 26) && button->minimumWidth() <= 26 && button->maximumWidth() >= 26 && button->width() == 26 && button->height() == 26;
        // Yami's margins above and below every button and field too, which cut the outputs' buttons.
        // Elsewhere the panel keeps the theme's own, as QuickOverlay and TimeManager do.
        qApp->setStyleSheet(QStringLiteral("QPushButton { min-width: 40px; padding: 4px 12px; min-height: 30px; height: 20px; max-height: 20px; }"
                                           "QComboBox, QPushButton { margin-top: 2px; margin-bottom: 2px; }"));
        QCoreApplication::processEvents();
        bool insideRows = true;
        int rowButtons = 0;
        for (auto *row : dock->findChildren<QWidget *>(QStringLiteral("outputRow")))
          for (auto *button : row->findChildren<QPushButton *>()) {
            ++rowButtons;
            insideRows = insideRows && row->rect().contains(button->geometry()) && button->sizeHint().height() == 26;
          }
        check(rowButtons >= 2 && insideRows, "Under a theme with margins, the outputs' buttons fit their row, whole");
        qApp->setStyleSheet(QString());
        QCoreApplication::processEvents();
        check(stillSquare, "Icon buttons stay square under a theme that widens push buttons");
        check(ownIcons, "Icon buttons carry the plugin's icons and no OBS theme class");
        auto *discardButton = dock->findChild<QPushButton *>(QStringLiteral("discard"));
        check(discardButton->property("iconOnly").toBool() && discardButton->accessibleName() == QStringLiteral("Scarta"), "Scarta is an icon with its name for screen readers");
        auto *takeBarWidget = dock->findChild<QWidget *>(QStringLiteral("takeBar"));
        auto *takeButtonInRow = dock->findChild<QPushButton *>(QStringLiteral("take"));
        auto *transitionsInRow = dock->findChild<QComboBox *>(QStringLiteral("transitions"));
        auto *rootLayout = dock->layout();
        check(rootLayout->itemAt(rootLayout->count() - 1)->widget() == takeBarWidget,
          "The TAKE row is the last of the panel");
        auto *takeRowLayout = takeBarWidget->layout()->itemAt(0)->layout();
        check(takeRowLayout && takeRowLayout->indexOf(transitionsInRow) == 0 && takeRowLayout->indexOf(takeButtonInRow) == 1 &&
          takeRowLayout->indexOf(discardButton) == 2 && takeRowLayout->spacing() == 6,
          "Transition, TAKE and Scarta in that order, the same space between them");
        check(!dock->findChild<QSpinBox *>(QStringLiteral("transitionDuration")), "The TAKE has no duration of its own: it is OBS's");
      }
      }
      // Follow Program: the Program output, never a source reference that could dangle.
      obs_set_output_source(0, obs_scene_get_source(scene));
      controller->route(id, matrix::programRoute());
      settle();
      const auto followed = std::atomic_load(&obsChannel(out).bus->frame);
      check(followed && followed->program && !followed->source && followed->live && controller->sourceAvailable(matrix::programRoute()),
        "Follow Program renders the Program output");
      const int framesBefore = renderedFrames.load();
      settle();
      check(renderedFrames.load() > framesBefore, "Program keeps rendering while an output follows it");
      obs_set_output_source(0, nullptr);
      controller->route(id, blue);
      // Confirmations: answers the dialog that opens next, by button text.
      const auto answerNext = [](const QString &answer) {
        QTimer::singleShot(150, [answer] {
          if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            for (auto *button : box->buttons())
              if (button->text() == answer)
                button->click();
        });
      };
      dock->requestSavePreset("Da confermare");
      controller->route(id, green);
      answerNext("Annulla");
      dock->requestSavePreset("Da confermare");
      const auto confirmedRoute = [&] {
        const auto p = std::find_if(controller->presets().begin(), controller->presets().end(),
          [](const matrix::Preset &p) { return p.name == QStringLiteral("Da confermare"); });
        const auto r = std::find_if(p->routes.begin(), p->routes.end(), [&](const matrix::Assignment &r) { return r.displayId == id; });
        return r->sourceUuid;
      };
      check(confirmedRoute() == blue, "Cancelling the overwrite keeps the existing preset");
      answerNext("Sovrascrivi");
      dock->requestSavePreset("Da confermare");
      check(confirmedRoute() == green, "Confirming the overwrite replaces the preset");
      const auto presetCount = controller->presets().size();
      answerNext("Annulla");
      dock->requestDeleteSelectedPreset();
      check(controller->presets().size() == presetCount, "Cancelling the deletion keeps the preset");
      answerNext("Elimina");
      dock->requestDeleteSelectedPreset();
      check(controller->presets().size() == presetCount - 1, "Confirming the deletion removes the preset");
      if (runs("presets")) {
      // Mode switch and preset views.
      auto *pages = dock->findChild<QStackedWidget *>();
      auto *presetList = dock->findChild<QListWidget *>();
      controller->route(id, blue);
      controller->savePreset("Griglia");
      controller->setViewMode("preset");
      controller->setPresetLayout("grid");
      settle();
      check(pages->currentIndex() == 1 && presetList->viewMode() == QListView::IconMode && presetList->count() == controller->presets().size(),
        "Preset mode shows the presets in a grid");
      const auto tile = presetList->visualItemRect(presetList->item(0));
      check(tile.width() >= 140 && tile.height() >= 50, "Grid presets are full-size tiles");
      controller->setPresetLayout("list");
      check(presetList->viewMode() == QListView::ListMode, "Preset mode can show a list");
      controller->route(id, green);
      for (int i = 0; i < presetList->count(); ++i)
        if (presetList->item(i)->data(Qt::UserRole + 3).toString() == QStringLiteral("Griglia"))
          Q_EMIT presetList->itemClicked(presetList->item(i));
      check(out->assignment.sourceUuid == blue && controller->isPresetActive(QStringLiteral("Griglia")),
        "Clicking a preset recalls it and marks it active");
      controller->route(id, green);
      for (int i = 0; i < presetList->count(); ++i)
        if (presetList->item(i)->data(Qt::UserRole + 3).toString() == QStringLiteral("Griglia"))
          check(!presetList->item(i)->data(Qt::UserRole + 4).toBool() && presetList->item(i)->text() == QStringLiteral("Griglia") && presetList->item(i)->toolTip() == QStringLiteral("Griglia"),
            "Preset rows hold the plain name, with the full name as tooltip");
      check(!controller->isPresetActive(QStringLiteral("Griglia")), "Changing a route clears the active mark");
      const auto savedView = controller->configuration();
      check(savedView.viewMode == QStringLiteral("preset") && savedView.presetLayout == QStringLiteral("list"), "The chosen view is saved");
      controller->setViewMode("matrix");
      check(pages->currentIndex() == 0, "Matrix mode brings the matrix back");
      controller->route(id, blue);
      }
      if (runs("screens")) {
      controller->route(id, blue);
      if (!out->projector)
        controller->start(id);
      settle();
      // Identical screens and buttons that explain themselves.
      check(!dock->findChild<QPushButton *>(QStringLiteral("startExternal")) && !dock->findChild<QPushButton *>(QStringLiteral("stopAll")) &&
        !dock->findChild<QPushButton *>(QStringLiteral("removeOutput")) &&
        dock->findChild<QToolButton *>(QStringLiteral("outputsToggle"))->text() == QStringLiteral("Uscite"),
        "No start-external, stop-all or per-row remove buttons, and no on-air count on Uscite");
      check(out->rendering && out->projector && out->projector->hasDisplay(), "Native projector creates a GPU rendering surface");
      {
        QElapsedTimer placed; // Past the second placement check, at 300 ms.
        placed.start();
        while (placed.elapsed() < 400)
          QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
      }
      check(out->projector && out->projector->onTargetScreen() && out->projector->windowHandle()->screen() == out->screen &&
        out->screen->geometry().contains(out->projector->geometry().center()) && out->projector->isFullScreen(),
        "The projector is fullscreen on its own screen, checked after it is shown");
      check(controller->isSleepInhibited(), "A running projector keeps the Mac awake");
      out->projector->setGeometry(0, 0, 300, 200);
      Q_EMIT out->screen->geometryChanged(out->screen->geometry());
      check(out->projector->width() == 300 || out->projector->geometry() == out->screen->geometry(), "A change of screen geometry is not handled inside the signal");
      QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
      {
        // A fullscreen change is an animated transition: give it time to end.
        QEventLoop transition;
        QTimer::singleShot(1500, &transition, &QEventLoop::quit);
        transition.exec();
      }
      check(out->projector->isFullScreen() && out->projector->width() == out->screen->geometry().width() &&
        out->projector->height() > out->screen->geometry().height() * 9 / 10, "A projector follows a change of screen geometry");
      check(renderedFrames.load() > 0, "GPU callback renders real source video frames");
      check(obs_source_showing(sources[0]), "Routed source is showing while projector runs");
      controller->route(id, green);
      for (int i = 0; i < 300; ++i)
        controller->route(id, i % 2 == 0 ? blue : green);
      const auto frame = std::atomic_load(&obsChannel(out).bus->frame);
      check(frame && frame->source == sources[1] && frame->live, "Switch replaces live render snapshot");
      controller->toggleBlack(id);
      check(out->assignment.black && out->assignment.sourceUuid == green, "Black retains routed source");
      controller->toggleBlack(id);
      controller->recallPreset("Blue");
      check(out->assignment.sourceUuid == blue, "Preset recall restores the route on a running projector");
      controller->stop(id);
      check(!out->rendering && !out->projector, "Stopping destroys the projector synchronously");
      check(!controller->isSleepInhibited(), "With no projector the Mac may sleep again");
      // Qt emits the screen signals from inside a window callback: no window may die during them.
      QPointer<QWidget> card = dock->findChild<QWidget *>(QStringLiteral("outputRow"));
      Q_EMIT qGuiApp->screenAdded(QGuiApplication::primaryScreen());
      check(!card.isNull(), "screenAdded does not rebuild the panel during the signal");
      QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
      check(card.isNull(), "The panel is rebuilt after screenAdded returns");
      controller->start(id);
      QPointer<matrix::Projector> orphan = out->projector;
      out->screen = nullptr; // State left behind once Qt has deleted the removed QScreen.
      Q_EMIT qGuiApp->screenRemoved(QGuiApplication::primaryScreen());
      check(!orphan.isNull() && out->projector, "screenRemoved does not destroy projectors during the signal");
      QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
      check(!out->projector && !out->rendering && (orphan.isNull() || !orphan->isVisible()), "A projector left without a screen is stopped afterwards");
      // A projector stopped right after a resize: libobs-opengl still has an update queued.
      const auto allocationsBefore = bnum_allocs();
      for (int i = 0; i < 6; ++i) {
        controller->addWindowOutput();
        const QString quick = controller->outputs().back()->assignment.displayId;
        settle();
        controller->output(quick)->projector->resize(420 + i * 7, 260 + i * 5);
        QThread::msleep(60);
        controller->stop(quick);
        controller->removeOutput(quick);
        settle();
      }
      settle();
      check(bnum_allocs() <= allocationsBefore, "Stopping a projector right after a resize leaks nothing");
      // Automatic reopening: a screen that drops out and returns, as a restarting processor does.
      const auto dropScreen = [&] {
        out->screen = nullptr;
        Q_EMIT qGuiApp->screenRemoved(QGuiApplication::primaryScreen());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
      };
      const auto waitPastRestart = [] {
        QEventLoop wait;
        QTimer::singleShot(2400, &wait, &QEventLoop::quit);
        wait.exec();
      };
      controller->start(id);
      settle();
      dropScreen();
      waitPastRestart();
      check(!out->projector && !out->restartPending, "By default a projector stays closed when its screen returns");
      matrix::OutputMapping reopen;
      reopen.autoRestart = true;
      controller->setOutputMapping(id, reopen);
      dropScreen();
      waitPastRestart();
      check(!out->projector && !out->restartPending, "A projector that was not running is not opened by its screen returning");
      controller->start(id);
      settle();
      dropScreen();
      check(!out->projector && out->restartPending, "With the option on, a lost screen leaves the output waiting");
      QWidget *waitingRow = nullptr;
      for (auto *row : dock->findChildren<QWidget *>(QStringLiteral("outputRow")))
        if (row->property("displayId").toString() == id)
          waitingRow = row;
      check(waitingRow && waitingRow->property("stateText").toString() == QStringLiteral("In attesa") &&
        waitingRow->property("tally").toString() == QStringLiteral("warn") && waitingRow->findChild<QLabel *>(QStringLiteral("outputFlag"))->isVisibleTo(waitingRow),
        "The list shows the output waiting to reopen: orange strip and clock");
      settle();
      settle();
      check(!out->projector && out->restartPending, "It waits for the signal to settle before reopening");
      waitPastRestart();
      check(out->projector && !out->restartPending, "The projector reopens when its screen has returned");
      dropScreen();
      for (int i = 0; i < 4; ++i)
        settle();
      dropScreen();
      for (int i = 0; i < 4; ++i)
        settle();
      check(!out->projector && out->restartPending, "A stale restart timer cannot reopen before the latest screen return settles");
      waitPastRestart();
      check(out->projector && !out->restartPending, "Only the latest screen-return timer reopens the output");
      settle();
      dropScreen();
      controller->stopAll();
      waitPastRestart();
      check(!out->projector && !out->restartPending, "Stopping all cancels a waiting reopening");
      controller->start(id);
      settle();
      controller->stop(id);
      dropScreen();
      waitPastRestart();
      check(!out->projector, "A projector stopped by hand does not come back");
      controller->setOutputMapping(id, matrix::OutputMapping());
      }
      if (runs("floating")) {
      // Floating outputs: independent from physical displays, removable, absent from presets once removed.
      const auto outputsBefore = controller->outputs().size();
      controller->addWindowOutput();
      const QString floatingId = controller->outputs().back()->assignment.displayId;
      auto *floating = controller->output(floatingId);
      check(controller->outputs().size() == outputsBefore + 1 && floating->projector && !floating->projector->isFullScreen() && !floating->screen,
        "A floating output opens a normal window without a physical display");
      controller->route(floatingId, blue);
      settle();
      check(floating->rendering && std::atomic_load(&obsChannel(floating).bus->frame)->source == sources[0], "A floating output renders its routed source");
      floating->projector->showMinimized();
      settle();
      settle();
      QPointer<QWidget> floatingRow;
      for (auto *row : dock->findChildren<QWidget *>(QStringLiteral("outputRow")))
        if (row->property("displayId").toString() == floatingId)
          floatingRow = row;
      check(floatingRow && floatingRow->property("stateText").toString() == QStringLiteral("Nascosta") &&
        floatingRow->property("tally").toString() == QStringLiteral("warn"), "A minimised window is not reported as on air");
      floating->projector->showNormal();
      settle();
      settle();
      check(floatingRow && floatingRow->property("stateText").toString() == QStringLiteral("In onda") &&
        floatingRow->property("tally").toString() == QStringLiteral("live") &&
        !floatingRow->findChild<QLabel *>(QStringLiteral("outputFlag"))->isVisibleTo(floatingRow), "A restored window is on air again: green strip, no warning");
      matrix::OutputMapping tooLarge;
      tooLarge.windowSize = QSize(20000, 400);
      controller->setOutputMapping(floatingId, tooLarge);
      settle();
      check(floating->mapping.windowSize.width() == 16384 && floating->projector && floating->projector->hasDisplay(), "A window beyond the GPU limit is clamped, without a crash");
      controller->setOutputMapping(floatingId, matrix::OutputMapping());
      floating->projector->resize(640, 360);
      settle();
      const int widthBefore = floating->projector->width();
      QTimer::singleShot(200, [] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
          return;
        const auto spins = dialog->findChildren<QSpinBox *>();
        spins[spins.size() - 2]->setValue(1000);
        spins[spins.size() - 1]->setValue(500);
        dialog->reject();
      });
      dock->requestOutputSettings(floatingId);
      settle();
      check(floating->projector->width() == widthBefore && floating->mapping.isDefault(), "Cancel also restores the window size");
      controller->refreshScreens();
      check(floating->projector, "Refreshing screens leaves floating outputs running");
      controller->savePreset("Con finestra");
      QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
      QCoreApplication::sendEvent(floating->projector.data(), &escape);
      settle();
      check(controller->output(floatingId) && !controller->output(floatingId)->projector, "Esc closes the window and keeps the output");
      controller->removeOutput(floatingId);
      const auto withWindow = std::find_if(controller->presets().begin(), controller->presets().end(),
        [](const matrix::Preset &preset) { return preset.name == QStringLiteral("Con finestra"); });
      check(!controller->output(floatingId) && withWindow != controller->presets().end() &&
        std::none_of(withWindow->routes.begin(), withWindow->routes.end(),
          [&](const matrix::Assignment &route) { return route.displayId == floatingId; }),
        "Removing a floating output also removes it from presets");
      }
      if (runs("mapping")) {
      // Output mapping: part of the installation, on air at once, untouched by presets.
      matrix::OutputMapping led;
      led.fit = "native";
      led.area = QRect(0, 0, 640, 360);
      led.crop = QRect(0, 0, 960, 540);
      controller->route(id, blue);
      controller->setOutputMapping(id, led);
      auto mappedFrame = std::atomic_load(&obsChannel(out).bus->frame);
      check(mappedFrame->mapping.sameAs(led) && mappedFrame->source == sources[0], "A mapping reaches the render frame at once");
      controller->route(id, green);
      check(std::atomic_load(&obsChannel(out).bus->frame)->mapping.sameAs(led), "Switching source keeps the mapping");
      controller->savePreset("Con mappatura");
      controller->setOutputMapping(id, matrix::OutputMapping());
      controller->recallPreset("Con mappatura");
      check(out->mapping.isDefault(), "Recalling a preset does not change the mapping");
      controller->setOutputMapping(id, led);
      controller->saveMappings();
      const auto storedMappings = [&] {
        QFile file(mappingStore.filePath("mappings.json"));
        if (!file.open(QIODevice::ReadOnly))
          return QVector<matrix::OutputMapping>();
        return matrix::mappingsFromJson(QJsonDocument::fromJson(file.readAll()).object().value("mappings"));
      };
      check(storedMappings().size() == 1 && storedMappings()[0].displayId == id && storedMappings()[0].sameAs(led) &&
        !controller->configuration().toJson().contains("mappings"), "The mapping is stored by the plugin, not in the collection");
      controller->setMappingStore(mappingStore.filePath("mappings.json"));
      check(out->mapping.sameAs(led), "A stored mapping comes back when the plugin starts");
      bool dialogSeen = false;
      QTimer::singleShot(200, [&dialogSeen, &controller, id] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
          return;
        // Scaling and area are the canvas editor's now; a crop from an earlier version stays while ticked.
        auto *legacy = dialog->findChild<QCheckBox *>(QStringLiteral("legacyCrop"));
        dialogSeen = legacy && dialog->findChild<QPushButton *>(QStringLiteral("arrangeOutput")) && !dialog->findChild<QComboBox *>();
        if (legacy)
          legacy->setChecked(false);
        if (!controller->output(id)->mapping.crop.isEmpty())
          dialogSeen = false; // The change must already be on air.
        dialog->reject();
      });
      dock->requestOutputSettings(id);
      check(dialogSeen && out->mapping.sameAs(led), "Output settings: an earlier crop can go, live, scaling and area are arranged in the canvas editor; Cancel puts it back");
      // The canvas editor arranges an output on its own too: its scaling and active area.
      bool singleSeen = false;
      bool areaDrawn = false;
      QTimer::singleShot(200, [&] {
        auto *editor = qobject_cast<matrix::CanvasEditor *>(QApplication::activeModalWidget());
        if (!editor)
          return;
        auto *list = editor->findChild<QComboBox *>(QStringLiteral("canvasList"));
        auto *fitBox = editor->findChild<QComboBox *>(QStringLiteral("canvasFit"));
        auto *areaOn = editor->findChild<QCheckBox *>(QStringLiteral("canvasAreaOn"));
        auto *areaWidth = editor->findChild<QSpinBox *>(QStringLiteral("canvasAreaWidth"));
        const bool shown = list && list->currentText().contains(controller->outputTitle(id)) && fitBox && fitBox->count() == 4;
        fitBox->setCurrentIndex(fitBox->findData(QStringLiteral("stretch")));
        areaOn->setChecked(false);
        const bool whole = out->mapping.area.isEmpty() && out->mapping.fit == QStringLiteral("stretch");
        areaOn->setChecked(true);
        areaWidth->setValue(320);
        Q_EMIT areaWidth->editingFinished();
        singleSeen = shown && whole && out->mapping.area.width() == 320;
        // Drawn with the mouse: on an output on its own a drag draws its active area, in the middle.
        areaOn->setChecked(false);
        auto *view = editor->view();
        const auto send = [view](QEvent::Type type, const QPointF &at, Qt::MouseButtons buttons) {
          QMouseEvent event(type, at, view->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, buttons, Qt::NoModifier);
          QCoreApplication::sendEvent(view, &event);
        };
        const QPointF from(view->width() * 0.35, view->height() * 0.35), to(view->width() * 0.65, view->height() * 0.65);
        send(QEvent::MouseButtonPress, from, Qt::LeftButton);
        send(QEvent::MouseMove, (from + to) / 2, Qt::LeftButton);
        send(QEvent::MouseMove, to, Qt::LeftButton);
        send(QEvent::MouseButtonRelease, to, Qt::NoButton);
        const QSize pixels = controller->outputPixelSize(id).isEmpty() ? QSize(1920, 1080) : controller->outputPixelSize(id);
        const QRect drawn = out->mapping.area;
        areaDrawn = !drawn.isEmpty() && drawn.x() > 0 && drawn.y() > 0 && drawn.right() < pixels.width() &&
          drawn.bottom() < pixels.height() && std::abs(drawn.center().x() - pixels.width() / 2) < pixels.width() / 10;
        editor->revert(); // Undo changes, then Close.
        editor->accept();
      });
      {
        matrix::CanvasEditor editor(controller, dock, id);
        editor.exec();
      }
      check(singleSeen && out->mapping.sameAs(led), "The canvas editor arranges an output on its own, live, and Undo changes puts it back");
      check(areaDrawn, "An output's active area is drawn with the mouse in the canvas editor");
      controller->setOutputMapping(id, matrix::OutputMapping());
      controller->saveMappings();
      check(storedMappings().isEmpty(), "A default mapping is not stored");
      table->setCurrentCell(2, 1);
      controller->recallPreset("Con mappatura");
      check(table->currentRow() == 2 && table->currentColumn() == 1, "Recalling a preset keeps the keyboard position in the matrix");
      // Control-room screens: ticked in Options, they leave the matrix, the outputs and the
      // automatic multiview, never show an output, and are kept with the mappings.
      {
        const QString route = controller->output(id)->assignment.sourceUuid;
        const bool wasRunning = out->projector;
        const auto columns = table->columnCount();
        auto *outputsArea = dock->findChild<QScrollArea *>();
        const int listHeight = outputsArea ? outputsArea->height() : 0;
        int rowsShown = 0;
        for (auto *row : dock->findChildren<QWidget *>(QStringLiteral("outputRow")))
          rowsShown += row->property("displayId").toString().isEmpty() ? 0 : 1;
        // Options: one rule, ticked = in the matrix, under a heading the plugin draws. The menu opens
        // over the panel: with one screen only (a laptop) the output under test is that screen, and its
        // full-screen window would cover the panel and close the menu at once. Stopped meanwhile, as an
        // operator would; started again at the end of this block.
        if (out->projector && out->screen && out->screen == dock->window()->screen()) {
          controller->stop(id);
          settle();
        }
        // The panel's window active first, as under an operator's click: macOS closes a menu that
        // opens while its window is still being activated.
        dock->window()->raise();
        dock->window()->activateWindow();
        for (int tries = 0; tries < 20 && QApplication::activeWindow() != dock->window(); ++tries)
          settle();
        bool offered = false;
        bool headed = false;
        QTimer::singleShot(200, [&] {
          for (auto *menu : QApplication::topLevelWidgets())
            if (auto *m = qobject_cast<QMenu *>(menu); m && m->isVisible()) {
              for (auto *action : m->actions())
                if (action->objectName() == QStringLiteral("controlScreen:") + id && action->isCheckable() && action->isChecked())
                  offered = true;
              auto *heading = m->findChild<QLabel *>(QStringLiteral("optionsHeading"));
              headed = heading && heading->text() == QStringLiteral("Nella matrice") && heading->isVisible() &&
                m->actions().value(0) && m->actions().value(0)->objectName().isEmpty();
              if (const int at = app.arguments().indexOf(QStringLiteral("--save-patterns")); at >= 0 && at + 1 < app.arguments().size())
                m->grab().toImage().save(QDir(app.arguments()[at + 1]).filePath(QStringLiteral("options-menu.png")));
              m->close();
            }
        });
        dock->findChild<QPushButton *>(QStringLiteral("options"))->click();
        check(headed, "The Options menu opens with the heading «Nella matrice»: ticked rows are in it");
        controller->setControlScreen(id, true); // From the controller: the panel asks first when an output runs.
        settle();
        bool rowGone = true;
        for (auto *row : dock->findChildren<QWidget *>(QStringLiteral("outputRow")))
          rowGone = rowGone && row->property("displayId").toString() != id;
        // The list of outputs shrinks by that row: no empty line where the screen was.
        const int rowsAfter = rowsShown - 1;
        const bool listShrinks = outputsArea && (rowsAfter >= 4 ? outputsArea->height() == listHeight
                                                                : outputsArea->height() < listHeight);
        check(listShrinks, "The outputs list loses the control-room screen's row, with no empty line left");
        controller->start(id);
        controller->openMultiview();
        // Its window may take a few frames to show on Metal: wait for it, rather than one settle().
        std::shared_ptr<const matrix::MultiviewLayout> shown;
        for (int tries = 0; tries < 20 && !shown; ++tries) {
          settle();
          for (auto *w : QApplication::topLevelWidgets())
            if (auto *view = qobject_cast<matrix::Multiview *>(w); view && view->isVisible())
              shown = view->tiles();
        }
        const bool notTiled = shown && std::none_of(shown->cells.begin(), shown->cells.end(),
          [&](const matrix::MultiviewCell &cell) { return cell.program == obsChannel(out).bus; });
        controller->closeMultiview();
        controller->saveMappings();
        QFile stored(mappingStore.filePath("mappings.json"));
        const bool kept = stored.open(QIODevice::ReadOnly) &&
          QJsonDocument::fromJson(stored.readAll()).object().value("controlScreens").toArray().contains(id);
        check(offered && controller->isControlScreen(id) && !out->projector && table->columnCount() == columns - 1 && rowGone && notTiled &&
          kept && controller->output(id)->assignment.sourceUuid == route,
          "A control-room screen leaves the matrix, the outputs and the automatic multiview, shows nothing, keeps its route");
        controller->setControlScreen(id, false);
        settle();
        check(!controller->isControlScreen(id) && table->columnCount() == columns, "Unticked, the screen comes back as an output");
        if (wasRunning)
          controller->start(id);
        settle();
      }
      }
      // Offline outputs can go; a connected screen always keeps its output.
      check(controller->canRemoveOutput("lab-offline") && !controller->canRemoveOutput(id), "Only offline or floating outputs can be removed");
      controller->removeOutput(id);
      check(controller->output(id), "A connected screen keeps its output");
      answerNext("Rimuovi");
      dock->requestRemoveOutput("lab-offline");
      settle();
      check(!controller->output("lab-offline"), "An offline output can be removed from the panel");
      controller->route(id, green);
      controller->savePreset("Prima del nome");
      obs_source_set_name(sources[1], "Test · verde rinominato");
      controller->refreshSources();
      check(out->assignment.sourceName == QStringLiteral("Test · verde rinominato"), "Rename preserves UUID routing and updates label");
      controller->recallPreset("Prima del nome");
      check(out->assignment.sourceName == QStringLiteral("Test · verde rinominato"), "Recalling an older preset shows the current source name");
      obs_source_remove(sources[1]);
      controller->refreshSources();
      const auto missing = std::atomic_load(&obsChannel(out).bus->frame);
      check(missing && !missing->source && !controller->sourceAvailable(green), "Deleted source becomes a missing route with black rendering");
      const auto config = controller->configuration();
      controller->load(config);
      check(!controller->output(id)->projector && !controller->output(id)->rendering, "Loading settings never opens a projector");
      auto withOldBlack = controller->configuration();
      for (auto &route : withOldBlack.routes)
        if (route.displayId == id) {
          route.sourceUuid = blue;
          route.black = true;
        }
      controller->load(withOldBlack);
      check(controller->output(id)->assignment.black, "A saved black assignment stays black on reload");
      controller->route(id, blue);
      check(!controller->output(id)->assignment.black, "Selecting a source releases a saved black assignment");
      // Mapping belongs to the installation, floating outputs to the collection. The same mapping
      // as the mapping section's, set here too: this part always runs.
      matrix::OutputMapping installed;
      installed.fit = "native";
      installed.area = QRect(0, 0, 640, 360);
      installed.crop = QRect(0, 0, 960, 540);
      controller->setOutputMapping(id, installed);
      controller->addWindowOutput();
      const QString leavingWindow = controller->outputs().back()->assignment.displayId;
      controller->route(leavingWindow, blue);
      const auto leavingBus = obsChannel(controller->output(leavingWindow)).bus;
      // Same order as OBS: CHANGING, then the save of the outgoing collection, then CLEANUP.
      controller->route(id, blue);
      const auto mappingBefore = controller->output(id)->mapping; // Whatever earlier sections left.
      matrix::handleFrontendEvent(*controller, OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGING);
      const auto saved = controller->configuration();
      const auto savedRoute = std::find_if(saved.routes.begin(), saved.routes.end(),
        [&](const matrix::Assignment &route) { return route.displayId == id; });
      check(!saved.presets.isEmpty() && savedRoute != saved.routes.end() && savedRoute->sourceUuid == blue,
        "Outgoing collection keeps presets and routes for the save that follows CHANGING");
      matrix::handleFrontendEvent(*controller, OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP);
      const auto cleared = std::atomic_load(&obsChannel(controller->output(id)).bus->frame);
      check(controller->presets().isEmpty() && controller->output(id)->assignment.sourceUuid.isEmpty() &&
        cleared && !cleared->source, "CLEANUP clears presets and releases all source references");
      check(controller->output(id)->mapping.sameAs(mappingBefore), "The mapping survives a change of collection");
      check(!controller->output(leavingWindow), "Floating outputs do not leak into the next collection");
      check(!std::atomic_load(&leavingBus->frame)->source, "A window on its way out does not hold its source during the cleanup");
      matrix::Configuration olderCollection;
      olderCollection.routes.append({"lab-old", "Vecchia", "", "", false});
      matrix::OutputMapping oldMapping;
      oldMapping.displayId = "lab-old";
      oldMapping.fit = "stretch";
      olderCollection.mappings.append(oldMapping);
      controller->load(olderCollection);
      check(controller->output("lab-old") && controller->output("lab-old")->mapping.fit == QStringLiteral("stretch"), "A mapping from an older collection is adopted once");
      // Deleting a source in OBS only removes it from its scene: the plugin must let it go.
      {
        auto *data = obs_data_create();
        obs_data_set_int(data, "color", 0xff30d0f0);
        obs_source_t *yellow = obs_source_create("easy_matrix_test_pattern", "Test · giallo", data, nullptr);
        obs_data_release(data);
        obs_sceneitem_t *yellowItem = obs_scene_add(redScene, yellow);
        obs_weak_source_t *weakYellow = obs_source_get_weak_source(yellow);
        const QString yellowId = QString::fromUtf8(obs_source_get_uuid(yellow));
        obs_source_release(yellow); // Only the scene holds it now, as in OBS.
        settle();
        const auto listed = [&] {
          return std::any_of(controller->inputs().begin(), controller->inputs().end(),
            [&](const matrix::Input &i) { return i.uuid == yellowId; });
        };
        check(listed(), "A source added to a scene appears among the inputs");
        controller->route(id, yellowId);
        check(std::atomic_load(&obsChannel(controller->output(id)).bus->frame)->source != nullptr, "An output can take the new source");
        obs_sceneitem_remove(yellowItem);
        settle();
        check(!listed(), "A source deleted from its scene leaves the inputs");
        check(!std::atomic_load(&obsChannel(controller->output(id)).bus->frame)->source && !controller->sourceAvailable(yellowId),
          "An output routed to a deleted source shows black and lets it go");
        obs_wait_for_destroy_queue();
        obs_source_t *still = obs_weak_source_get_source(weakYellow);
        check(!still, "Nothing in the plugin keeps a deleted source alive");
        obs_source_release(still);
        obs_weak_source_release(weakYellow);
      }
      if (runs("labels")) {
      // Output labels: the user's names, kept with the installation.
      {
        matrix::OutputMapping named;
        named.label = QStringLiteral("  LED   centrale  ");
        controller->setOutputMapping(id, named);
        int column = 0;
        for (size_t c = 0; c < controller->outputs().size(); ++c)
          if (controller->outputs()[c]->assignment.displayId == id)
            column = int(c) + 1;
        check(controller->outputTitle(id) == QStringLiteral("LED centrale") &&
          table->horizontalHeaderItem(column)->text() == QStringLiteral("LED centrale"), "A label names the output in the matrix");
        controller->saveMappings();
        QFile file(mappingStore.filePath("mappings.json"));
        const bool opened = file.open(QIODevice::ReadOnly);
        const auto stored = matrix::mappingsFromJson(QJsonDocument::fromJson(file.readAll()).object().value("mappings"));
        check(opened && std::any_of(stored.begin(), stored.end(), [&](const matrix::OutputMapping &m) {
          return m.displayId == id && m.label == QStringLiteral("LED centrale"); }) &&
          !controller->configuration().toJson().contains("mappings"), "The label is stored with the mapping, outside the collection");
        bool removeOffered = true;
        QTimer::singleShot(200, [&removeOffered] {
          if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
            removeOffered = dialog->findChild<QPushButton *>(QStringLiteral("removeOutput")) != nullptr;
            auto *edit = dialog->findChild<QLineEdit *>(QStringLiteral("outputLabel"));
            removeOffered = removeOffered || !edit || edit->text() != QStringLiteral("LED centrale");
            dialog->reject();
          }
        });
        dock->requestOutputSettings(id);
        check(!removeOffered, "The settings show the label, and no Remove for a connected screen");
        controller->setOutputMapping(id, matrix::OutputMapping());
        check(controller->outputTitle(id).startsWith(QStringLiteral("Out ")), "Without a label the output is Out N again");
        controller->addWindowOutput();
        const QString doomed = controller->outputs().back()->assignment.displayId;
        QTimer::singleShot(200, [] {
          if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
            if (auto *button = dialog->findChild<QPushButton *>(QStringLiteral("removeOutput")))
              button->click();
        });
        dock->requestOutputSettings(doomed);
        settle();
        check(!controller->output(doomed), "A floating output is removed from its settings");
      }
      }
      // Test patterns: drawn off screen and read back, as the output's window would show them.
      {
        controller->route(id, blue);
        controller->start(id);
        settle();
        auto *po = controller->output(id);
        const auto renderBus = [](const matrix::RenderBus &bus, int w, int h) {
          QImage image(w, h, QImage::Format_ARGB32);
          image.fill(Qt::magenta);
          obs_enter_graphics();
          gs_texrender_t *target = gs_texrender_create(GS_BGRA, GS_ZS_NONE);
          gs_stagesurf_t *stage = gs_stagesurface_create(uint32_t(w), uint32_t(h), GS_BGRA);
          if (target && stage && gs_texrender_begin(target, uint32_t(w), uint32_t(h))) {
            vec4 black;
            vec4_set(&black, 0.0f, 0.0f, 0.0f, 1.0f);
            gs_clear(GS_CLEAR_COLOR, &black, 0.0f, 0);
            gs_ortho(0.0f, float(w), 0.0f, float(h), -100.0f, 100.0f);
            matrix::drawBus(bus, nullptr, 0, 0, w, h);
            gs_texrender_end(target);
            gs_stage_texture(stage, gs_texrender_get_texture(target));
            uint8_t *data = nullptr;
            uint32_t linesize = 0;
            if (gs_stagesurface_map(stage, &data, &linesize)) {
              for (int y = 0; y < h; ++y)
                memcpy(image.scanLine(y), data + size_t(y) * linesize, size_t(w) * 4);
              gs_stagesurface_unmap(stage);
            }
          }
          gs_stagesurface_destroy(stage);
          gs_texrender_destroy(target);
          obs_leave_graphics();
          return image;
        };
        // --save-patterns DIR: the images below, as PNG files, to look at.
        const int saveArgument = app.arguments().indexOf(QStringLiteral("--save-patterns"));
        const QString saveDir = saveArgument >= 0 && saveArgument + 1 < app.arguments().size() ? app.arguments()[saveArgument + 1] : QString();
        const auto keep = [&saveDir](const QImage &picture, const char *name) {
          if (!saveDir.isEmpty())
            picture.save(QDir(saveDir).filePath(QString::fromLatin1(name)));
        };
        const auto closeTo = [](QRgb pixel, int r, int g, int b) {
          return std::abs(qRed(pixel) - r) <= 12 && std::abs(qGreen(pixel) - g) <= 12 && std::abs(qBlue(pixel) - b) <= 12;
        };
        const auto rowOf = [&](const QString &outputId) -> QWidget * {
          for (auto *row : dock->findChildren<QWidget *>(QStringLiteral("outputRow")))
            if (row->property("displayId").toString() == outputId)
              return row;
          return nullptr;
        };
        if (runs("patterns")) {
        controller->setOutputMapping(id, matrix::OutputMapping()); // The whole output: the grid's edges are its edges.
        auto *patternButton = dock->findChild<QPushButton *>(QStringLiteral("testPatterns"));
        check(patternButton && patternButton->isVisible() && !patternButton->isChecked() && !controller->hasTestPatterns(),
          "The panel offers test patterns, none on at first");
        controller->setTestPattern(id, matrix::TestPattern::Bars);
        auto pattern = std::atomic_load(&obsChannel(po).bus->pattern);
        obs_data_t *infoSettings = pattern && pattern->info ? obs_source_get_settings(pattern->info) : nullptr;
        const QString info = infoSettings ? QString::fromUtf8(obs_data_get_string(infoSettings, "text")) : QString();
        obs_data_release(infoSettings);
        std::cout << "Identification line: " << info.toStdString() << std::endl;
        check(pattern && pattern->kind == matrix::TestPattern::Bars && pattern->number && info.startsWith(controller->outputTitle(id)) &&
          info.contains(QStringLiteral(" × ")), "The pattern carries the output's number, name and size");
        auto *patternRow = rowOf(id);
        check(patternRow && patternRow->property("stateText").toString() == QStringLiteral("Test") &&
          patternRow->property("tally").toString() == QStringLiteral("warn") && patternButton->isChecked() &&
          patternRow->toolTip().contains(QStringLiteral("Test: Barre colore")), "The row says a test pattern is on air, in orange");
        QImage image = renderBus(*obsChannel(po).bus, 640, 360);
        keep(renderBus(*obsChannel(po).bus, 1920, 1080), "bars.png");
        check(closeTo(image.pixel(10, 10), 191, 191, 191) && closeTo(image.pixel(137, 10), 191, 191, 0) &&
          closeTo(image.pixel(630, 10), 0, 0, 191) && closeTo(image.pixel(5, 355), 0, 0, 0) && closeTo(image.pixel(635, 355), 255, 255, 255),
          "Colour bars: 75% bars over a grey scale, the picture underneath not drawn");
        controller->setTestPattern(id, matrix::TestPattern::Grid);
        image = renderBus(*obsChannel(po).bus, 640, 360);
        keep(renderBus(*obsChannel(po).bus, 1920, 1080), "grid.png");
        check(closeTo(image.pixel(0, 100), 255, 255, 255) && closeTo(image.pixel(639, 100), 255, 255, 255) &&
          closeTo(image.pixel(100, 0), 255, 255, 255) && closeTo(image.pixel(100, 359), 255, 255, 255) &&
          closeTo(image.pixel(100, 30), 0, 0, 0) && !closeTo(image.pixel(320, 60), 0, 0, 0) && !closeTo(image.pixel(284, 30), 0, 0, 0),
          "Grid: white edges on the first and last pixels, the centre line and the cells");
        controller->setTestPattern(id, matrix::TestPattern::Identify);
        image = renderBus(*obsChannel(po).bus, 640, 360);
        keep(renderBus(*obsChannel(po).bus, 1920, 1080), "identify.png");
        const QRgb border = image.pixel(1, 180);
        // The picture's exact values depend on the backend's sRGB handling (Metal encodes it here):
        // what matters is that it is still there, blue, beside the border.
        const QRgb picture = image.pixel(40, 40);
        check(!closeTo(border, 0x39, 0x91, 0xE1) && !closeTo(border, 0, 0, 0) && qBlue(picture) > qRed(picture) + 60 && qBlue(picture) > 150 &&
          qRed(image.pixel(320, 230)) < 60 && qBlue(image.pixel(320, 230)) < 80,
          "Identification: a coloured border and a dark plate over the picture, which stays on air");
        // Every output its own colour.
        const auto before = controller->outputs();
        controller->addWindowOutput();
        settle();
        QString added;
        for (auto *o : controller->outputs())
          if (std::find(before.begin(), before.end(), o) == before.end())
            added = o->assignment.displayId;
        controller->setAllTestPatterns(matrix::TestPattern::Identify);
        const auto all = controller->outputs();
        bool allIdentified = true;
        std::set<uint32_t> accents;
        for (auto *o : all) {
          const auto p = std::atomic_load(&obsChannel(o).bus->pattern);
          allIdentified = allIdentified && p && p->kind == matrix::TestPattern::Identify;
          if (p)
            accents.insert(p->accent);
        }
        check(all.size() >= 2 && allIdentified && accents.size() == all.size(), "Identify all: every output, each in its own colour");
        // The menu, as the operator uses it: everything off in one click.
        // Waits for the menu itself, not a fixed time: a busy machine opens it later.
        bool menuSeen = false;
        auto *menuWatch = new QTimer;
        int menuTries = 0;
        QObject::connect(menuWatch, &QTimer::timeout, [&menuSeen, &menuTries, menuWatch] {
          auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
          if (!menu || !menu->findChild<QAction *>(QStringLiteral("clearPatterns"))) {
            if (++menuTries > 60)
              menuWatch->stop();
            return;
          }
          menuWatch->stop();
          auto *identifyAll = menu->findChild<QAction *>(QStringLiteral("identifyAll"));
          auto *clearAll = menu->findChild<QAction *>(QStringLiteral("clearPatterns"));
          menuSeen = identifyAll && identifyAll->isChecked() && clearAll->isEnabled();
          clearAll->trigger();
          menu->close();
        });
        menuWatch->start(50);
        patternButton->click();
        menuWatch->stop();
        delete menuWatch;
        settle();
        check(menuSeen && !controller->hasTestPatterns() && !patternButton->isChecked() &&
          !std::atomic_load(&obsChannel(po).bus->pattern), "The menu shows the patterns on, and removes them all at once");
        check(!controller->configuration().toJson().contains("pattern"), "Test patterns are never saved with the show");
        // With a pattern on, the multiviewer draws it in the output's tile.
        controller->setTestPattern(id, matrix::TestPattern::Grid);
        controller->openMultiview();
        settle();
        check(controller->multiviewOpen(), "The multiviewer opens with a test pattern on");
        controller->closeMultiview();
        controller->setTestPattern(id, matrix::TestPattern::None);
        if (!added.isEmpty())
          controller->removeOutput(added);
        settle();
        check(!controller->hasTestPatterns() && !controller->output(added), "Test patterns off, the extra window gone");
        }
        // Shared canvas: two windows showing one picture, one column in the matrix.
        if (runs("canvas") || runs("multiview") || runs("wide") || runs("freeze")) {
          const auto before = controller->outputs();
          controller->addWindowOutput();
          controller->addWindowOutput();
          QStringList windows;
          for (auto *o : controller->outputs())
            if (std::find(before.begin(), before.end(), o) == before.end())
              windows.append(o->assignment.displayId);
          check(windows.size() == 2, "Two windows for the canvas");
          const QString lead = windows.value(0);
          const QString redSource = QString::fromUtf8(obs_source_get_uuid(sources[2]));
          const auto pause = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
          };
          const QString follow = windows.value(1);
          const int columnsBefore = table->columnCount();
          matrix::Canvas wall;
          wall.id = controller->newCanvasId();
          wall.name = QStringLiteral("LED wall");
          wall.members = {{lead, QRect(0, 0, 640, 360)}, {follow, QRect(640, 0, 640, 360)}};
          controller->setCanvases({wall});
          settle();
          check(controller->canvases().size() == 1 && controller->canvasLeader(follow) == lead && controller->canvasLeader(id) == id,
            "A canvas leads from its first output");
          int canvasColumn = -1;
          for (int c = 1; c < table->columnCount(); ++c)
            if (table->horizontalHeaderItem(c)->text() == QStringLiteral("LED wall"))
              canvasColumn = c;
          check(table->columnCount() == columnsBefore - 1 && canvasColumn > 0 &&
            table->horizontalHeaderItem(canvasColumn)->toolTip().contains(controller->outputTitle(follow)),
            "In the matrix the canvas is one column, named after it");
          controller->route(follow, blue); // Any member routes the whole canvas.
          controller->start(lead);
          controller->start(follow);
          settle();
          auto *leadOut = controller->output(lead);
          auto *followOut = controller->output(follow);
          check(leadOut->assignment.sourceUuid == blue && followOut->assignment.sourceUuid == blue, "Routing the canvas routes all its outputs");
          // On air means active, as on Program: a video set to restart when active plays.
          // On air means active, as on Program, always: a video set to restart when active plays.
          check(obs_source_active(sources[0]) && std::atomic_load(&obsChannel(leadOut).bus->frame)->active,
            "What is on air on an output is active in OBS");
          check(!controller->programAvailable(),
            "No option to turn that off: without a Program there is no Program column either");
          controller->toggleBlack(lead);
          // Blue is still on air on another output of the lab: look at the canvas's own frames.
          check(!std::atomic_load(&obsChannel(leadOut).bus->frame)->active && !std::atomic_load(&obsChannel(followOut).bus->frame)->active,
            "Black makes nothing active");
          controller->toggleBlack(lead);
          const auto leadFrame = std::atomic_load(&obsChannel(leadOut).bus->frame);
          const auto followFrame = std::atomic_load(&obsChannel(followOut).bus->frame);
          check(leadFrame && followFrame && leadFrame->mapping.canvas.canvas == QSize(1280, 360) &&
            followFrame->mapping.canvas.rect == QRect(640, 0, 640, 360), "Each output draws its own place in the canvas");
          // Fit: the 16:9 picture sits in the middle of the 32:9 canvas, half on each window.
          const QImage left = renderBus(*obsChannel(leadOut).bus, 640, 360);
          const QImage right = renderBus(*obsChannel(followOut).bus, 640, 360);
          const auto isBlue = [](QRgb p) { return qBlue(p) > qRed(p) + 60 && qBlue(p) > 150; };
          const auto isBlack = [](QRgb p) { return qRed(p) < 10 && qGreen(p) < 10 && qBlue(p) < 10; };
          check(isBlack(left.pixel(100, 180)) && isBlue(left.pixel(500, 180)) && isBlue(right.pixel(100, 180)) && isBlack(right.pixel(500, 180)) &&
            isBlue(left.pixel(639, 180)) && isBlue(right.pixel(0, 180)), "Fit: the picture runs across the seam, black bars at the far ends");
          if (runs("freeze")) {
            // Freeze: the whole canvas holds one picture, taken once, while the route changes behind.
            const QString keepTransition = controller->transitionName();
            const int keepDuration = controller->transitionDuration();
            controller->setTransition(QStringLiteral("Dissolvenza"), 600);
            QPushButton *freezeButton = nullptr;
            for (auto *row : dock->findChildren<QWidget *>(QStringLiteral("outputRow")))
              if (row->property("displayId").toString() == follow)
                freezeButton = row->findChild<QPushButton *>(QStringLiteral("freeze"));
            check(freezeButton && freezeButton->isEnabled() && !freezeButton->isChecked() &&
              freezeButton->toolTip().contains(QStringLiteral("LED wall")),
              "Each output row has a Freeze button; on a canvas it freezes the canvas");
            freezeButton->click(); // From a follower: the whole canvas.
            settle();
            const auto shows = [&](matrix::Output *o) {
              const auto f = std::atomic_load(&obsChannel(o).bus->frame);
              return f && f->source ? QString::fromUtf8(obs_source_get_id(f->source)) : QString();
            };
            check(controller->isFrozen(lead) && controller->isFrozen(follow) && freezeButton->isChecked() &&
              shows(leadOut) == QLatin1String(matrix::freezeSourceId) && shows(followOut) == QLatin1String(matrix::freezeSourceId) &&
              std::atomic_load(&obsChannel(leadOut).bus->frame)->source == std::atomic_load(&obsChannel(followOut).bus->frame)->source,
              "Freeze: both outputs of the canvas show one still picture");
            const QImage frozenLeft = renderBus(*obsChannel(leadOut).bus, 640, 360);
            const QImage frozenRight = renderBus(*obsChannel(followOut).bus, 640, 360);
            controller->route(lead, redSource); // Behind the picture.
            settle();
            const QImage stillLeft = renderBus(*obsChannel(leadOut).bus, 640, 360);
            const QImage stillRight = renderBus(*obsChannel(followOut).bus, 640, 360);
            check(leadOut->assignment.sourceUuid == redSource && !leadOut->taking &&
              isBlack(stillLeft.pixel(100, 180)) && isBlue(stillLeft.pixel(500, 180)) && isBlue(stillRight.pixel(100, 180)) &&
              isBlack(stillRight.pixel(500, 180)) && isBlue(stillLeft.pixel(639, 180)) && isBlue(stillRight.pixel(0, 180)) &&
              stillLeft.pixel(500, 180) == frozenLeft.pixel(500, 180) && stillRight.pixel(100, 180) == frozenRight.pixel(100, 180),
              "While frozen a new route goes on air behind: the picture stays still, the wall in one piece");
            check(obs_source_active(sources[2]), "Behind the freeze the route on air is active: its videos go on");
            check(freezeButton->parentWidget()->property("stateText").toString() == QStringLiteral("Freeze"),
              "The row says Freeze, in the warning colour, as a test pattern");
            controller->setFrozen(lead, false);
            check(!controller->isFrozen(follow) && leadOut->taking && followOut->taking,
              "Releasing the freeze goes to the route on air through the transition");
            pause(250);
            const QImage half = renderBus(*obsChannel(leadOut).bus, 640, 360);
            const QRgb mid = half.pixel(500, 180);
            check(qRed(mid) > 40 && qBlue(mid) > 40, "Half-way the still picture fades into the route on air");
            pause(900);
            const QImage after = renderBus(*obsChannel(followOut).bus, 640, 360);
            check(!leadOut->taking && qRed(after.pixel(100, 180)) > 150 && qRed(after.pixel(100, 180)) > qBlue(after.pixel(100, 180)) + 80 && !freezeButton->isChecked(),
              "Then the route on air alone, and the button is off");
            // Stopping every output of a frozen canvas ends the freeze; one still running keeps it.
            controller->setFrozen(lead, true);
            controller->stop(follow);
            check(controller->isFrozen(lead), "One output of the canvas stopped: the freeze holds on the other");
            controller->stop(lead);
            check(!controller->isFrozen(lead) && !controller->canFreeze(lead), "All stopped: no freeze, and none to start");
            controller->start(lead);
            controller->start(follow);
            settle();
            // A single output freezes alone, and the canvas editor ending the canvas ends its freeze.
            controller->setFrozen(lead, true);
            auto none = controller->canvases();
            controller->setCanvases({});
            check(!controller->isFrozen(lead) && shows(leadOut) != QLatin1String(matrix::freezeSourceId),
              "Changing the canvases ends their freeze");
            controller->setCanvases(none);
            settle();
            controller->route(lead, blue);
            controller->setTransition(keepTransition, keepDuration);
            settle();
          }
          {
            // An active area on the right output, as a LED processor using part of its input:
            // its part of the canvas goes into the top left quarter, the rest stays black.
            auto withArea = controller->canvases();
            withArea[0].members[1].area = QRect(0, 0, 320, 180);
            controller->setCanvases(withArea);
            const QImage inArea = renderBus(*obsChannel(followOut).bus, 640, 360);
            check(std::atomic_load(&obsChannel(followOut).bus->frame)->mapping.canvas.area == QRect(0, 0, 320, 180) &&
              isBlue(inArea.pixel(50, 90)) && isBlack(inArea.pixel(250, 90)) && isBlack(inArea.pixel(100, 270)) && isBlack(inArea.pixel(500, 180)),
              "A canvas output's active area: its part of the picture goes there, the rest of the output is black");
            withArea[0].members[1].area = QRect();
            controller->setCanvases(withArea);
          }
          if (runs("canvas")) {
            // Edge blending: the two windows overlap by 160 px, as two projectors would. In the
            // overlap each fades out towards its own edge; elsewhere the picture is untouched.
            auto projectors = controller->canvases();
            projectors[0].members[1].rect = QRect(480, 0, 640, 360);
            controller->setCanvases(projectors);
            const QImage plainLeft = renderBus(*obsChannel(leadOut).bus, 640, 360);
            projectors[0].blend = true;
            controller->setCanvases(projectors);
            const QImage left = renderBus(*obsChannel(leadOut).bus, 640, 360);
            const QImage right = renderBus(*obsChannel(followOut).bus, 640, 360);
            const double full = qBlue(plainLeft.pixel(560, 180));
            const double expected = full * matrix::blendWeight(0.5, 2.2);
            const auto within = [](double value, double wanted) { return std::abs(value - wanted) <= 8.0; };
            check(std::atomic_load(&obsChannel(leadOut).bus->frame)->mapping.canvas.blend == QMargins(0, 0, 160, 0) &&
              std::atomic_load(&obsChannel(followOut).bus->frame)->mapping.canvas.blend == QMargins(160, 0, 0, 0),
              "Blending: each output fades where the other overlaps it");
            const bool fades = left.pixel(400, 180) == plainLeft.pixel(400, 180) && within(qBlue(left.pixel(560, 180)), expected) &&
              qBlue(left.pixel(638, 180)) < 12 && within(qBlue(right.pixel(80, 180)), expected) && qBlue(right.pixel(1, 180)) < 12 &&
              qBlue(right.pixel(300, 180)) > full - 8;
            if (!fades) // The values, to tell a wrong curve from a wrong place.
              std::cerr << "Blending values: full=" << full << " expected=" << expected << " l400=" << std::hex << left.pixel(400, 180) << "/" << plainLeft.pixel(400, 180) << " l560=" << left.pixel(560, 180) << " l638=" << left.pixel(638, 180) << " r80=" << right.pixel(80, 180) << " r1=" << right.pixel(1, 180) << " r300=" << right.pixel(300, 180) << std::dec << std::endl;
            check(fades, "Drawn: untouched outside the overlap, half-way across it the gamma-corrected half, nothing at the edges");
            projectors[0].blend = false;
            projectors[0].members[1].rect = QRect(640, 0, 640, 360);
            controller->setCanvases(projectors);
          }
          controller->toggleBlack(follow);
          check(leadOut->assignment.black && followOut->assignment.black, "Black goes to the whole canvas");
          controller->toggleBlack(lead);
          controller->setTakeMode(true);
          controller->route(lead, redSource);
          check(leadOut->pending && followOut->pending && followOut->preview.sourceUuid == redSource && followOut->assignment.sourceUuid == blue,
            "With Preview the whole canvas is prepared");
          controller->take();
          pause(800);
          check(leadOut->assignment.sourceUuid == redSource && followOut->assignment.sourceUuid == redSource && !followOut->pending,
            "One TAKE puts the whole canvas on air");
          // The multiviewer: the canvas is one tile, its whole picture with each screen's part.
          // A multiviewer's tiles drawn off screen, as its window draws them.
          const auto renderTiles = [](const matrix::MultiviewLayout &t, int w, int h) {
            QImage image(w, h, QImage::Format_ARGB32);
            image.fill(Qt::magenta);
            obs_enter_graphics();
            gs_texrender_t *target = gs_texrender_create(GS_BGRA, GS_ZS_NONE);
            gs_stagesurf_t *stage = gs_stagesurface_create(uint32_t(w), uint32_t(h), GS_BGRA);
            if (target && stage && gs_texrender_begin(target, uint32_t(w), uint32_t(h))) {
              vec4 black;
              vec4_set(&black, 0.0f, 0.0f, 0.0f, 1.0f);
              gs_clear(GS_CLEAR_COLOR, &black, 0.0f, 0);
              gs_ortho(0.0f, float(w), 0.0f, float(h), -100.0f, 100.0f);
              matrix::drawMultiview(t, 0, 0, float(w), float(h));
              gs_texrender_end(target);
              gs_stage_texture(stage, gs_texrender_get_texture(target));
              uint8_t *data = nullptr;
              uint32_t linesize = 0;
              if (gs_stagesurface_map(stage, &data, &linesize)) {
                for (int y = 0; y < h; ++y)
                  memcpy(image.scanLine(y), data + size_t(y) * linesize, size_t(w) * 4);
                gs_stagesurface_unmap(stage);
              }
            }
            gs_stagesurface_destroy(stage);
            gs_texrender_destroy(target);
            obs_leave_graphics();
            return image;
          };
          if (runs("multiview")) {
            controller->openMultiview();
            settle();
            std::shared_ptr<const matrix::MultiviewLayout> tiles;
            for (auto *w : QApplication::topLevelWidgets())
              if (auto *view = qobject_cast<matrix::Multiview *>(w); view && view->isVisible())
                tiles = view->tiles();
            const auto wallCells = [&] {
              int count = 0;
              for (const auto &cell : tiles->cells)
                count += cell.canvas ? 1 : 0;
              return count;
            };
            const auto findCanvas = [&]() -> const matrix::MultiviewCell * {
              for (const auto &cell : tiles->cells)
                if (cell.canvas)
                  return &cell;
              return nullptr;
            };
            const auto *wallCell = tiles ? findCanvas() : nullptr;
            const bool memberAlone = tiles && std::any_of(tiles->cells.begin(), tiles->cells.end(), [&](const matrix::MultiviewCell &cell) {
              return !cell.canvas && (cell.program == obsChannel(leadOut).bus || cell.program == obsChannel(followOut).bus);
            });
            check(tiles && wallCells() == 1 && wallCell && std::abs(wallCell->aspect - 1280.0f / 360.0f) < 0.01f &&
              wallCell->members.size() == 2 && std::abs(wallCell->members[1].x - 0.5f) < 0.001f && wallCell->preview &&
              wallCell->placement.canvas.rect == QRect(0, 0, 1280, 360) && !memberAlone,
              "The multiview shows a canvas as one tile, with its screens marked, instead of one tile per output");
            if (tiles) {
              // Drawn off screen: the canvas tile shows the red now on the wall, in the middle of the 32:9 picture.
              constexpr int w = 1280, h = 720;
              const QImage image = renderTiles(*tiles, w, h);
              keep(image, "multiview.png");
              obs_video_info video{};
              const float obsAspect = obs_get_video_info(&video) ? float(video.base_width) / float(video.base_height) : 16.0f / 9;
              std::vector<std::pair<float, bool>> shapes;
              size_t wallIndex = 0;
              for (size_t i = 0; i < tiles->cells.size(); ++i) {
                shapes.emplace_back(tiles->cells[i].aspect > 0 ? tiles->cells[i].aspect : obsAspect, tiles->cells[i].preview != nullptr);
                if (tiles->cells[i].canvas)
                  wallIndex = i;
              }
              const auto place = matrix::layoutMultiview(shapes, w, h)[wallIndex];
              // The PGM picture is the second one of the pair, one slot to the right.
              // Beside the seam, which is marked in white.
              const QRgb middle = image.pixel(int(place.x + place.slot + place.width * 0.4f), int(place.y + place.height / 2));
              const QRgb end = image.pixel(int(place.x + place.slot + place.width * 0.05f), int(place.y + place.height / 2));
              // Not an absolute black: Metal's off-screen targets encode to sRGB, lifting the dark grey.
              check(qRed(middle) > qBlue(middle) + 60 && qRed(middle) > 150 && std::abs(qRed(end) - qBlue(end)) < 20 &&
                qRed(end) < qRed(middle) - 60,
                "The canvas tile draws the whole wall: the picture in the middle, the bars at the far ends");
            }
            // OBS's Program, with the Program column: first, red, with the next scene beside it.
            engine->setLabProgram(true);
            controller->setProgramColumn(true);
            settle();
            for (auto *w : QApplication::topLevelWidgets())
              if (auto *view = qobject_cast<matrix::Multiview *>(w); view && view->isVisible())
                tiles = view->tiles();
            check(tiles && !tiles->cells.empty() && tiles->cells.front().obsProgram && tiles->cells.front().preview && wallCells() == 1,
              "With the Program column, OBS's Program is the first tile, with its preview in Preview/TAKE");
            controller->setProgramColumn(false);
            engine->setLabProgram(false);
            // A layout of the show's own, from the MultiMonitor plugin: cells on a grid.
            {
              const QString blueSource = QString::fromUtf8(obs_source_get_uuid(sources[0]));
              matrix::MultiviewSettings views;
              matrix::ViewPreset regia;
              regia.id = QStringLiteral("view:1");
              regia.name = QStringLiteral("Regia");
              matrix::ViewCell wallNow, wallNext, camera;
              wallNow.content = matrix::ViewContent::Output;
              wallNow.id = wall.id;
              wallNow.area = QRect(0, 0, 2, 1);
              wallNext.content = matrix::ViewContent::OutputPreview;
              wallNext.id = wall.id;
              wallNext.area = QRect(2, 0, 2, 1);
              camera.content = matrix::ViewContent::Source;
              camera.id = blueSource;
              camera.name = QStringLiteral("Test · blu");
              camera.area = QRect(0, 1, 2, 2);
              camera.showResolution = true;
              regia.layout.cells = {wallNow, wallNext, camera};
              views.presets = {regia};
              views.active = regia.id;
              controller->setMultiviewSettings(views, true);
              settle();
              for (auto *w : QApplication::topLevelWidgets())
                if (auto *view = qobject_cast<matrix::Multiview *>(w); view && view->isVisible())
                  tiles = view->tiles();
              const bool laidOut = tiles && tiles->columns == 4 && tiles->rows == 3 && tiles->cells.size() == 3 &&
                tiles->cells[0].canvas && tiles->cells[0].w == 2 && tiles->cells[1].previewOnly &&
                tiles->cells[1].program == obsChannel(leadOut).previewBus && tiles->cells[2].program && tiles->cells[2].onAir;
              check(laidOut, "A layout puts each cell where it was placed: the wall on air and next, and any source, on air or not");
              if (tiles) {
                // The source cell, two units square in the bottom left, shows the blue.
                const QImage image = renderTiles(*tiles, 1280, 720);
                keep(image, "multiview-layout.png");
                check(isBlue(image.pixel(320, 480)), "A source cell draws its source");
                // Light tiles, from MultiMonitor: drawn from one shared capture, half rate and 540p by default,
                // in the same colours as the source drawn directly.
                const auto &light = tiles->cells[2];
                const QImage direct = renderBus(*light.program, 640, 360);
                const QRgb captured = image.pixel(320, 480), straight = direct.pixel(320, 180);
                check(light.capture && light.divisor == 2 && light.maxHeight == 540 &&
                  // Within the lab's usual colour tolerance: on Metal the first capture may be made in the
                  // multiview window's colour space rather than in this off-screen one.
                  std::abs(qRed(captured) - qRed(straight)) <= 12 && std::abs(qGreen(captured) - qGreen(straight)) <= 12 &&
                  std::abs(qBlue(captured) - qBlue(straight)) <= 12,
                  "A source tile is light: a shared capture, at half rate and 540p, in the source's own colours");
                controller->setTileQuality(1, 0);
                settle();
                for (auto *w : QApplication::topLevelWidgets())
                  if (auto *view = qobject_cast<matrix::Multiview *>(w); view && view->isVisible())
                    tiles = view->tiles();
                check(tiles && tiles->cells.size() == 3 && tiles->cells[2].divisor == 1 && tiles->cells[2].maxHeight == 0 &&
                  tiles->cells[2].capture == light.capture, "Rate and resolution reach the tiles, and the capture stays shared");
                // This computer's choices, kept with the mappings: written only when not the defaults.
                controller->setMultiviewOnTop(false);
                controller->saveMappings();
                const auto storedView = [&] {
                  QFile stored(mappingStore.filePath("mappings.json"));
                  return stored.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(stored.readAll()).object() : QJsonObject();
                };
                const auto lightStored = storedView();
                controller->setTileQuality(2, 540);
                controller->saveMappings();
                const auto defaultsStored = storedView();
                check(lightStored.value("tileDivisor").toInt() == 1 && lightStored.value("tileHeight").toInt(-1) == 0 &&
                  !defaultsStored.contains("tileDivisor") && !defaultsStored.contains("multiviewOnTop"),
                  "Tile rate and resolution are kept with the mappings, and only when not the defaults");
                check(matrix::captureSize(1920, 1080, 540).width == 960 && matrix::captureSize(640, 360, 540).height == 360 &&
                  !matrix::captureDue(10, 10, 1, true) && matrix::captureDue(12, 10, 2, true) && !matrix::captureDue(11, 10, 2, true),
                  "Captures are never larger than the source, and made once every so many frames");
              }
              check(controller->configuration().toJson().contains("multiview"), "Multiview layouts are saved with the show");
              // The editor: the automatic layout first, then the show's; the live preview; Cancel.
              bool edited = false;
              QTimer::singleShot(300, [&] {
                auto *editor = qobject_cast<matrix::MultiviewEditor *>(QApplication::activeModalWidget());
                if (!editor)
                  return;
                keep(editor->grab().toImage(), "multiview-editor.png");
                auto *presetsBox = editor->findChild<QComboBox *>(QStringLiteral("viewPresets"));
                auto *items = editor->findChild<QListWidget *>(QStringLiteral("viewItems"));
                const auto previewTiles = editor->preview() ? editor->preview()->tiles() : nullptr;
                bool listed = presetsBox && presetsBox->count() == 2 && presetsBox->currentIndex() == 1 && items && previewTiles &&
                  previewTiles->editing && previewTiles->cells.size() == 3;
                // Untick the source: it leaves the layout and the multiviewer at once.
                for (int i = 0; items && i < items->count(); ++i)
                  if (items->item(i)->data(Qt::UserRole).toString() == QStringLiteral("source:") + blueSource)
                    items->item(i)->setCheckState(Qt::Unchecked);
                QCoreApplication::processEvents();
                listed = listed && controller->multiviewSettings().activePreset() &&
                  controller->multiviewSettings().activePreset()->layout.cells.size() == 2;
                // Arrange: the preview first, then what is on air, side by side.
                editor->findChild<QPushButton *>(QStringLiteral("viewArrange"))->click();
                const auto &arranged = controller->multiviewSettings().activePreset()->layout.cells;
                edited = listed && arranged.size() == 2 && arranged[0].content == matrix::ViewContent::OutputPreview &&
                  arranged[0].area == QRect(0, 0, 2, 1) && arranged[1].area == QRect(2, 0, 2, 1);
                editor->revert(); // Undo changes, then Close.
                editor->accept();
              });
              dock->showMultiviewEditor();
              check(edited, "The editor lists the layouts and what can be shown, previews live and edits the multiviewer at once");
              check(controller->multiviewSettings() == views, "Undo changes puts the layouts back");
              // The indicators, from the MultiMonitor plugin: OBS's Program with its VU, the load
              // panel, the clock, a source gone (its signal says so), and a custom scene.
              {
                matrix::ViewPreset signals;
                signals.id = QStringLiteral("view:2");
                signals.name = QStringLiteral("Indicatori");
                matrix::ViewCell program, stats, clock, gone;
                program.content = matrix::ViewContent::ObsProgram;
                program.area = QRect(0, 0, 2, 2);
                program.showAudio = true;
                stats.content = matrix::ViewContent::Stats;
                stats.area = QRect(2, 0, 1, 1);
                clock.content = matrix::ViewContent::Clock;
                clock.area = QRect(3, 0, 1, 1);
                gone.content = matrix::ViewContent::Source;
                gone.id = QString::fromUtf8(obs_source_get_uuid(sources[1])); // Removed from OBS earlier.
                gone.name = QStringLiteral("Test · verde");
                gone.area = QRect(2, 1, 1, 1);
                gone.showSignal = true;
                signals.layout.cells = {program, stats, clock, gone};
                auto withSignals = views;
                withSignals.presets.append(signals);
                withSignals.active = signals.id;
                controller->setMultiviewSettings(withSignals, false);
                pause(1200); // The panels draw once a second.
                for (auto *w : QApplication::topLevelWidgets())
                  if (auto *view = qobject_cast<matrix::Multiview *>(w); view && view->isVisible())
                    tiles = view->tiles();
                const bool indicators = tiles && tiles->cells.size() == 4 && tiles->cells[0].obsProgram && tiles->cells[0].meter &&
                  tiles->cells[1].panel && tiles->cells[1].panel->texture() && tiles->cells[2].panel &&
                  tiles->cells[3].signalShown && tiles->cells[3].signal == matrix::Signal::Missing && tiles->cells[3].notice &&
                  !tiles->cells[3].onAir;
                check(indicators, "Program's VU meter, the load and clock panels, and a missing source's signal");
                if (tiles)
                  keep(renderTiles(*tiles, 1280, 720), "multiview-indicators.png");
                check(controller->canMeter(program) && !controller->canMeter(stats), "A VU meter only where there is audio");
              }
              {
                // Tallies of source tiles: green for what shows in OBS's Studio preview, nested scenes
                // included and hidden items not; and red or green follow changes that send no event.
                const auto pattern = [](const char *name, uint32_t colour) {
                  auto *data = obs_data_create();
                  obs_data_set_int(data, "color", colour);
                  obs_source_t *source = obs_source_create("easy_matrix_test_pattern", name, data, nullptr);
                  obs_data_release(data);
                  return source;
                };
                obs_source_t *leaf = pattern("Tally · nested", 0xff3050f0);
                obs_source_t *hidden = pattern("Tally · hidden", 0xff30f050);
                obs_scene_t *inner = obs_scene_create("Tally inner");
                obs_scene_t *outer = obs_scene_create("Tally outer");
                obs_scene_add(inner, leaf);
                obs_scene_add(outer, obs_scene_get_source(inner));
                obs_sceneitem_t *hiddenItem = obs_scene_add(outer, hidden);
                obs_sceneitem_set_visible(hiddenItem, false);
                const auto uuidOf = [](obs_source_t *src) { return QString::fromUtf8(obs_source_get_uuid(src)); };
                matrix::ViewPreset tally;
                tally.id = QStringLiteral("view:tally");
                tally.name = QStringLiteral("Tally");
                tally.layout.columns = 3;
                tally.layout.rows = 1;
                QVector<matrix::ViewCell> cells;
                int column = 0;
                for (obs_source_t *src : {leaf, hidden, obs_scene_get_source(inner)}) {
                  matrix::ViewCell cell;
                  cell.content = matrix::ViewContent::Source;
                  cell.id = uuidOf(src);
                  cell.name = QString::fromUtf8(obs_source_get_name(src));
                  cell.area = QRect(column++, 0, 1, 1);
                  cells.append(cell);
                }
                tally.layout.cells = cells;
                auto withTally = views;
                withTally.presets.append(tally);
                withTally.active = tally.id;
                engine->setLabProgram(true, true);
                engine->setStudioPreviewScene(uuidOf(obs_scene_get_source(outer)));
                controller->setMultiviewSettings(withTally, false);
                settle();
                const auto tallyTiles = [&] {
                  std::shared_ptr<const matrix::MultiviewLayout> shown;
                  for (auto *w : QApplication::topLevelWidgets())
                    if (auto *view = qobject_cast<matrix::Multiview *>(w); view && view->isVisible())
                      shown = view->tiles();
                  return shown;
                };
                auto t = tallyTiles();
                check(t && t->cells.size() == 3 && t->cells[0].previewTally && !t->cells[0].onAir && !t->cells[1].previewTally &&
                  t->cells[2].previewTally,
                  "Studio preview: green for a source inside a nested scene and for that scene, not for a hidden item");
                // No event from OBS: an item shown with the eye, a source going on air and off again.
                obs_sceneitem_set_visible(hiddenItem, true);
                pause(800);
                t = tallyTiles();
                check(t && t->cells.size() == 3 && t->cells[1].previewTally, "An item shown in the preview turns green by itself");
                obs_source_inc_active(leaf);
                pause(800);
                t = tallyTiles();
                const bool red = t && t->cells.size() == 3 && t->cells[0].onAir && !t->cells[0].previewTally;
                obs_source_dec_active(leaf);
                pause(800);
                t = tallyTiles();
                check(red && t && t->cells.size() == 3 && !t->cells[0].onAir && t->cells[0].previewTally,
                  "On air turns red, and off air back again, by itself, as at the end of a transition");
                // Red is OBS's own "active": a scene on air makes active only what shows in it. A
                // hidden item of a scene on air stays off air, nested scenes count.
                obs_sceneitem_set_visible(hiddenItem, false);
                obs_source_inc_active(obs_scene_get_source(outer));
                pause(800);
                t = tallyTiles();
                const bool nestedRed = t && t->cells.size() == 3 && t->cells[0].onAir && t->cells[2].onAir && !t->cells[1].onAir;
                obs_source_dec_active(obs_scene_get_source(outer));
                check(nestedRed && !obs_source_active(hidden), "A scene on air: red inside nested scenes, not for its hidden items");
                // Point 3: what the next TAKE of EasyMatrix puts on air is green too, as in OBS's preview.
                engine->setLabProgram(false);
                controller->setTakeMode(true);
                pause(800);
                t = tallyTiles();
                const bool nothingNext = t && t->cells.size() == 3 && !t->cells[0].previewTally && !t->cells[2].previewTally;
                controller->route(lead, uuidOf(obs_scene_get_source(inner)));
                pause(800);
                t = tallyTiles();
                check(nothingNext && leadOut->pending && t && t->cells.size() == 3 && t->cells[0].previewTally && t->cells[2].previewTally &&
                  !t->cells[1].previewTally && !t->cells[0].onAir,
                  "Preview/TAKE: the scene prepared on a running output, and what shows in it, are green");
                controller->discardPending();
                pause(800);
                t = tallyTiles();
                check(!leadOut->pending && t && t->cells.size() == 3 && !t->cells[0].previewTally && !t->cells[2].previewTally,
                  "Discarded, they are no longer green");
                controller->setTakeMode(false);
                controller->setMultiviewSettings(views, false);
                settle();
                obs_source_remove(obs_scene_get_source(outer));
                obs_source_remove(obs_scene_get_source(inner));
                obs_scene_release(outer);
                obs_scene_release(inner);
                obs_source_release(leaf);
                obs_source_release(hidden);
              }
              {
                // On top: over OBS's main window (here a stand-in), and only over it: OBS's dialogs
                // go over the multiview. No window over every window any more.
                // Without the fullscreen button, as the windowed multiview: the lab has a fullscreen
                // output, and macOS would open the stand-in fullscreen in a Space of its own.
                QMainWindow obsWindow(nullptr, Qt::Window | Qt::CustomizeWindowHint | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
                obsWindow.setWindowTitle(QStringLiteral("OBS (lab)"));
                obsWindow.resize(800, 500);
                obsWindow.show();
                engine->setLabMainWindow(&obsWindow);
                controller->setMultiviewOnTop(true);
                settle();
                matrix::Multiview *view = nullptr;
                for (auto *w : QApplication::topLevelWidgets())
                  if (auto *v = qobject_cast<matrix::Multiview *>(w); v && v->isVisible())
                    view = v;
                const bool owned = view && view->windowHandle()->transientParent() == obsWindow.windowHandle() &&
                  !view->windowFlags().testFlag(Qt::WindowStaysOnTopHint);
                // The window server reorders a moment later: wait for it, at most a second and a half.
                const auto order = [](QWindow *w) { return matrix::windoworder::frontToBack(w); };
                const auto overObs = [&](QWindow *front, QWindow *back) {
                  for (int i = 0; i < 30; ++i) {
                    const int a = order(front), b = order(back);
                    if (a >= 0 && b >= 0 && a < b)
                      return true;
                    pause(50);
                  }
                  std::cout << "  window order: " << order(front) << " / " << order(back) << std::endl;
                  return false;
                };
                check(owned && controller->multiviewOpen() && overObs(view->windowHandle(), obsWindow.windowHandle()),
                  "On top: the multiview opens over OBS's main window, owned by it (Windows), placed over it (macOS)");
                // A click on OBS's window, already the key one: macOS brings it in front with no focus
                // change, so nothing reaches Qt. The multiview goes back over it all the same.
                matrix::windoworder::activateApplication();
                obsWindow.activateWindow();
                settle();
                pause(300);
                matrix::windoworder::placeAbove(view->windowHandle(), obsWindow.windowHandle());
                matrix::windoworder::clickInFront(obsWindow.windowHandle());
                settle();
                check(view && overObs(view->windowHandle(), obsWindow.windowHandle()),
                  "A click on OBS's window, already active: the multiview goes back over it");
                // macOS: on OBS's screen, as a window, the multiview is a child of OBS's window, so
                // macOS orders the two together and nothing ever shows OBS's over it.
#ifdef Q_OS_MACOS
                const bool tieExpected = true;
#else
                const bool tieExpected = false;
#endif
                const auto tied = [&] { return matrix::windoworder::isChildOf(view->windowHandle(), obsWindow.windowHandle()); };
                matrix::windoworder::clickInFront(obsWindow.windowHandle(), true);
                settle();
                check(view && overObs(view->windowHandle(), obsWindow.windowHandle()) && tied() == tieExpected,
                  "A click inside OBS's window: the multiview stays over it, tied to it on its screen (macOS)");
                // The multiview the key window, then a click on OBS's: the window server orders OBS's
                // window in front before the application sees the click; tied, the multiview comes too.
                view->activateWindow();
                settle();
                pause(300);
                matrix::windoworder::clickInFront(obsWindow.windowHandle(), true);
                obsWindow.activateWindow();
                settle();
                check(view && overObs(view->windowHandle(), obsWindow.windowHandle()) && tied() == tieExpected,
                  "The multiview active, a click on OBS's window: it stays over it");
                {
                  // Tied, the multiview still moves on its own: OBS's window stays where it is.
                  const QPoint obsAt = obsWindow.pos(), viewAt = view->pos();
                  view->move(viewAt + QPoint(40, 30));
                  settle();
                  pause(200);
                  const bool movedAlone = view->pos() == viewAt + QPoint(40, 30) && obsWindow.pos() == obsAt;
                  view->move(viewAt);
                  settle();
                  check(movedAlone && tied() == tieExpected, "The multiview moved on its own: OBS's window stays, the multiview stays tied");
                }
                QDialog properties(&obsWindow);
                properties.setWindowTitle(QStringLiteral("Proprietà (lab)"));
                properties.resize(300, 200);
                properties.show();
                settle();
                check(view && overObs(properties.windowHandle(), view->windowHandle()), "An OBS dialog opens over the multiview, never under it");
                properties.close();
                settle();
                check(view && overObs(view->windowHandle(), obsWindow.windowHandle()), "The dialog closed, the multiview is over OBS's window again");
                {
                  // Fullscreen on OBS's screen it stays over OBS; on another screen nothing is under it,
                  // and on Windows an owned window would hide when OBS is minimised.
                  auto *same = engine->createMultiview(obsWindow.screen(), true);
                  const bool sameOwned = same->windowHandle()->transientParent() == obsWindow.windowHandle();
                  settle();
                  pause(200);
                  // Covering the screen it is not tied: it must not move with OBS's window.
                  const bool sameFree = !matrix::windoworder::isChildOf(same->windowHandle(), obsWindow.windowHandle());
                  delete same;
                  QScreen *other = nullptr;
                  for (auto *screen : QGuiApplication::screens())
                    if (screen != obsWindow.screen())
                      other = screen;
                  bool otherFree = true;
                  if (other) {
                    auto *apart = engine->createMultiview(other, true);
                    otherFree = !apart->windowHandle()->transientParent();
                    delete apart;
                  }
                  check(sameOwned && sameFree && otherFree, other ? "Fullscreen: over OBS on its screen, an ordinary window on another screen"
                                                      : "Fullscreen on OBS's screen: over OBS (one screen here: another screen not checked)");
                }
                controller->setMultiviewOnTop(false);
                settle();
                view = nullptr;
                for (auto *w : QApplication::topLevelWidgets())
                  if (auto *v = qobject_cast<matrix::Multiview *>(w); v && v->isVisible())
                    view = v;
                check(view && !view->windowHandle()->transientParent(), "Off: an ordinary window again");
                engine->setLabMainWindow(nullptr);
              }
              controller->setMultiviewSettings({}, true);
            }
            controller->closeMultiview();
            settle();
          }
          {
            // Rows of equal height: a 32:9 canvas twice as wide as a 16:9 output, all inside the window.
            const auto places = matrix::layoutMultiview({{16.0f / 9, true}, {32.0f / 9, false}, {16.0f / 9, false}}, 1600, 900);
            bool inside = places.size() == 3;
            for (size_t i = 0; inside && i < places.size(); ++i)
              inside = places[i].width > 100 && places[i].x >= 0 && places[i].y >= 0 &&
                places[i].x + places[i].width * (i == 0 ? 2 : 1) + places[i].slot * 0 <= 1600 && places[i].y + places[i].height <= 900;
            check(inside && std::abs(places[1].width - 2 * places[2].width) <= 2 && places[0].height == places[1].height &&
              places[0].slot > places[0].width, "The multiview lays tiles out in rows by their real proportions, inside the window");
          }
          controller->setTakeMode(false);
          // A member's own settings say the canvas decides its placement.
          bool noted = false;
          QTimer::singleShot(250, [&noted] {
            if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
              noted = dialog->findChild<QLabel *>(QStringLiteral("inCanvas")) != nullptr;
              dialog->reject();
            }
          });
          dock->requestOutputSettings(follow);
          check(noted, "A member's settings say that the canvas places its picture");
          // Wide scene: a background over the whole canvas, slides on the right output.
          if (runs("wide")) {
            matrix::WideScene plenary;
            plenary.id = QStringLiteral("wide:1");
            plenary.name = QStringLiteral("Plenaria");
            plenary.canvasId = wall.id;
            // Green was removed from OBS by an earlier check: its layer waits, the others show.
            const QString green = QString::fromUtf8(obs_source_get_uuid(sources[1]));
            const QString redBackground = QString::fromUtf8(obs_source_get_uuid(sources[2]));
            plenary.layers = {{redBackground, QStringLiteral("Test · rosso"), QRect(0, 0, 1280, 360), QStringLiteral("stretch")},
                              {green, QStringLiteral("Test · verde"), QRect(0, 0, 200, 100), QStringLiteral("fit")},
                              {blue, QStringLiteral("Test · blu"), QRect(640, 0, 640, 360), QStringLiteral("fit")}};
            controller->setWideScenes({plenary});
            settle();
            const QString route = matrix::wideRoute(plenary.id);
            obs_source_t *built = engine->wideScene(route);
            int builtItems = 0;
            if (built)
              obs_scene_enum_items(obs_scene_from_source(built), [](obs_scene_t *, obs_sceneitem_t *, void *count) {
                ++*static_cast<int *>(count);
                return true;
              }, &builtItems);
            check(built && obs_source_get_width(built) == 1280 && obs_source_get_height(built) == 360 && builtItems == 2,
              "A wide scene is built as large as its canvas, without the layer whose source is gone");
            check(!controller->inputs().isEmpty() && controller->inputs().front().uuid == route && controller->inputs().front().wide &&
              table->rowCount() > 1 && table->item(1, 0) && table->item(1, 0)->data(Qt::UserRole + 7).toString() == QStringLiteral("Scena custom"),
              "Wide scenes are the first inputs in the matrix");
            controller->route(lead, route);
            settle();
            const QImage wideLeft = renderBus(*obsChannel(leadOut).bus, 640, 360);
            const QImage wideRight = renderBus(*obsChannel(followOut).bus, 640, 360);
            const auto isRed = [](QRgb p) { return qRed(p) > qGreen(p) + 60 && qRed(p) > qBlue(p) + 60; };
            check(isRed(wideLeft.pixel(320, 180)) && isRed(wideLeft.pixel(5, 5)) && isBlue(wideRight.pixel(320, 180)) && isBlue(wideRight.pixel(5, 5)),
              "On the wall: the background on the left output, the slides exactly on the right one");
            obs_sceneitem_t *slidesBefore = obs_scene_find_source(obs_scene_from_source(built), obs_source_get_name(sources[0]));
            plenary.layers[2].rect = QRect(0, 0, 640, 360);
            controller->setWideScenes({plenary});
            settle();
            obs_sceneitem_t *slidesAfter = obs_scene_find_source(obs_scene_from_source(engine->wideScene(route)), obs_source_get_name(sources[0]));
            check(engine->wideScene(route) == built && slidesBefore && slidesBefore == slidesAfter,
              "Moving a layer keeps its scene item: a video in it does not restart");
            const QImage movedLeft = renderBus(*obsChannel(leadOut).bus, 640, 360);
            check(isBlue(movedLeft.pixel(320, 180)), "The moved layer is on air at once");
            // Preview/TAKE on the canvas, from the custom scene to a standard 16:9 one: the standard
            // scene is where it sits at rest during the whole fade, half on each screen.
            controller->setTransition(QStringLiteral("Dissolvenza"), 1200);
            controller->setTakeMode(true);
            uint32_t transitionWidth = 0;
            uint32_t transitionHeight = 0;
            obs_transition_get_size(obsChannel(leadOut).transition, &transitionWidth, &transitionHeight);
            check(transitionWidth == 1280 && transitionHeight == 360, "A canvas output's transition is as large as the canvas");
            controller->route(lead, blue);
            controller->take();
            pause(500);
            const QImage fadeRight = renderBus(*obsChannel(followOut).bus, 640, 360);
            // The right screen: the standard scene's blue comes in on its left half only (the red
            // background fades out everywhere). Shifted to the left, it would not be there at all.
            check(qBlue(fadeRight.pixel(100, 180)) > qBlue(fadeRight.pixel(500, 180)) + 50,
              "During the TAKE the standard scene fades in where it will stay, not shifted to the left");
            pause(1100);
            const QImage takenLeft = renderBus(*obsChannel(leadOut).bus, 640, 360);
            const QImage takenRight = renderBus(*obsChannel(followOut).bus, 640, 360);
            check(isBlack(takenLeft.pixel(100, 180)) && isBlue(takenLeft.pixel(500, 180)) && isBlue(takenRight.pixel(100, 180)) &&
              isBlack(takenRight.pixel(500, 180)), "In Preview/TAKE a standard scene is centred on the canvas: the left screen shows its half");
            controller->route(lead, route);
            controller->take();
            pause(1400);
            controller->setTakeMode(false);
            check(controller->configuration().toJson().contains("wideScenes"), "Wide scenes are saved with the show");
            {
              // A custom scene in the multiview: offered by the editor, a tile at its own proportions.
              const auto items = controller->multiviewItems();
              const bool offered = std::any_of(items.begin(), items.end(), [&](const auto &i) {
                return i.id == route && i.group == matrix::MatrixController::ViewItem::CustomScenes;
              });
              matrix::MultiviewSettings wideView;
              matrix::ViewPreset preset;
              preset.id = QStringLiteral("view:1");
              preset.name = QStringLiteral("Plenaria");
              matrix::ViewCell custom;
              custom.content = matrix::ViewContent::Source;
              custom.id = route;
              custom.area = QRect(0, 0, 2, 1);
              custom.showResolution = true;
              preset.layout.cells = {custom};
              wideView.presets = {preset};
              wideView.active = preset.id;
              controller->openMultiview();
              controller->setMultiviewSettings(wideView, false);
              settle();
              std::shared_ptr<const matrix::MultiviewLayout> shown;
              for (auto *w : QApplication::topLevelWidgets())
                if (auto *view = qobject_cast<matrix::Multiview *>(w); view && view->isVisible())
                  shown = view->tiles();
              check(offered && shown && shown->cells.size() == 1 && shown->cells[0].program && shown->cells[0].onAir &&
                std::abs(shown->cells[0].aspect - 1280.0f / 360.0f) < 0.01f,
                "Custom scenes are offered by the multiview editor, and drawn at their own proportions, on air");
              controller->setMultiviewSettings({}, false);
              controller->closeMultiview();
              settle();
            }
            // EASY_MATRIX_TEST_IDLE_VIDEO=file: a video not playing has no size in OBS; the custom
            // scene editor still learns it, from a private, muted copy that plays a moment.
            if (const QByteArray video = qgetenv("EASY_MATRIX_TEST_IDLE_VIDEO"); !video.isEmpty()) {
              obs_data_t *settings = obs_data_create();
              obs_data_set_string(settings, "local_file", video.constData());
              obs_data_set_bool(settings, "restart_on_activate", true);
              obs_source_t *idle = obs_source_create("ffmpeg_source", "Video fermo", settings, nullptr);
              obs_data_release(settings);
              const QString idleUuid = QString::fromUtf8(obs_source_get_uuid(idle));
              pause(500);
              const bool unknownAtFirst = obs_source_get_width(idle) == 0 && engine->sourceSize(idleUuid).isEmpty();
              bool told = false;
              const auto connection = QObject::connect(engine, &matrix::VideoEngine::sourceSizesKnown, [&told] { told = true; });
              for (int i = 0; i < 60 && !told; ++i)
                pause(100);
              QObject::disconnect(connection);
              const QSize learnt = engine->sourceSize(idleUuid);
              std::cout << "Idle video: " << learnt.width() << "x" << learnt.height() << std::endl;
              check(unknownAtFirst && told && !learnt.isEmpty() && obs_source_get_width(idle) == 0 && !obs_source_active(idle),
                "A video that is not playing gets its size from a private copy, the source itself untouched");
              obs_source_remove(idle);
              obs_source_release(idle);
            }
            // The editor: the canvas's outputs as places to fill, and Cancel.
            bool editorSeen = false;
            bool editorScale = false, editorCrop = false, editorAspect = false, editorNative = false, editorFit = false, editorDrag = false;
            QTimer::singleShot(300, [&] {
              auto *editor = qobject_cast<matrix::WideSceneEditor *>(QApplication::activeModalWidget());
              if (!editor)
                return;
              keep(editor->grab().toImage(), "wide-editor.png");
              auto *layers = editor->findChild<QListWidget *>(QStringLiteral("wideLayers"));
              auto *occupy = editor->findChild<QComboBox *>(QStringLiteral("wideOccupy"));
              auto *onAirNote = editor->findChild<QLabel *>(QStringLiteral("wideOnAir"));
              const bool listed = layers && layers->count() == 3 && layers->item(1)->text().contains(QStringLiteral("mancante")) &&
                occupy && occupy->count() == 4 && onAirNote && onAirNote->isVisible();
              // The top layer (the slides) onto the second output.
              layers->setCurrentRow(0);
              occupy->setCurrentIndex(3);
              Q_EMIT occupy->activated(3);
              editorSeen = listed && controller->wideScenes().value(0).layers.value(2).rect == QRect(640, 0, 640, 360);
              // Exact sizes: the 1920×1080 slides are a third of their size on a 640×360 output.
              const auto layer = [&] { return controller->wideScenes().value(0).layers.value(2); };
              auto *scaleLabel = editor->findChild<QLabel *>(QStringLiteral("wideScale"));
              editorScale = scaleLabel && scaleLabel->text().contains(QStringLiteral("1920")) && scaleLabel->text().contains(QStringLiteral("33%"));
              // Crop 480 source pixels off the left: the picture keeps its scale, the rectangle loses 160.
              auto *cropLeft = editor->findChild<QSpinBox *>(QStringLiteral("wideCropLeft"));
              cropLeft->setValue(480);
              Q_EMIT cropLeft->editingFinished();
              settle();
              obs_sceneitem_t *croppedItem = obs_scene_find_source(obs_scene_from_source(engine->wideScene(route)), "Test · blu");
              obs_sceneitem_crop itemCrop{};
              if (croppedItem)
                obs_sceneitem_get_crop(croppedItem, &itemCrop);
              editorCrop = layer().crop == QMargins(480, 0, 0, 0) && layer().rect == QRect(800, 0, 480, 360) && itemCrop.left == 480;
              // A width typed with the proportions kept: the height follows the cropped 1440×1080.
              auto *widthBox = editor->findChild<QSpinBox *>(QStringLiteral("wideWidth"));
              widthBox->setValue(960);
              Q_EMIT widthBox->editingFinished();
              editorAspect = layer().rect.size() == QSize(960, 720);
              // 1:1, around the same centre.
              const QPoint centre = layer().rect.center();
              editor->findChild<QPushButton *>(QStringLiteral("wideNative"))->click();
              editorNative = layer().rect.size() == QSize(1440, 1080) && (layer().rect.center() - centre).manhattanLength() <= 1;
              // Free proportions, then Fit to source takes the bands away without moving the picture.
              editor->findChild<QPushButton *>(QStringLiteral("wideKeepAspect"))->setChecked(false);
              editor->findChild<QSpinBox *>(QStringLiteral("wideHeight"))->setValue(360);
              Q_EMIT editor->findChild<QSpinBox *>(QStringLiteral("wideHeight"))->editingFinished();
              const QRect banded = layer().rect;
              editor->findChild<QPushButton *>(QStringLiteral("wideFitSource"))->click();
              editorFit = banded.size() == QSize(1440, 360) && layer().rect.size() == QSize(480, 360) && layer().rect.center().x() == banded.center().x();
              // Dragging the corner with the proportions kept, and an edge with Cmd/Ctrl crops.
              editor->findChild<QPushButton *>(QStringLiteral("wideKeepAspect"))->setChecked(true);
              editor->view()->dragBy(matrix::LayerView::Handle::Corner, QPoint(160, 0), Qt::AltModifier);
              editorDrag = layer().rect.size() == QSize(640, 480);
              const QRect beforeCrop = layer().rect;
              editor->view()->dragBy(matrix::LayerView::Handle::Right, QPoint(-64, 0), Qt::ControlModifier | Qt::AltModifier);
              // 64 canvas pixels at 640/1440 scale are 144 source pixels.
              editorDrag = editorDrag && layer().crop == QMargins(480, 0, 144, 0) && layer().rect.width() == beforeCrop.width() - 64 &&
                layer().rect.height() == beforeCrop.height();
              editor->revert(); // Undo changes, then Close.
              editor->accept();
            });
            dock->showWideSceneEditor();
            check(editorSeen, "The editor lists the layers, marks the missing one, warns it is on air and puts a layer on an output");
            check(editorScale, "The editor shows the source's size and the scale it is drawn at");
            check(editorCrop, "Crop takes source pixels off, keeps the picture's scale and reaches OBS's scene item");
            check(editorAspect, "A width typed with the proportions kept brings the height with it");
            check(editorNative, "1:1 gives one source pixel per canvas pixel, around the same centre");
            check(editorFit, "Fit to source takes the bands away without moving the picture");
            check(editorDrag, "The corner keeps the proportions, and Cmd/Ctrl on an edge crops at the picture's scale");
            check(controller->wideScenes().value(0).layers.value(2).rect == QRect(0, 0, 640, 360) &&
              controller->wideScenes().value(0).layers.value(2).crop.isNull(), "Undo changes puts the wide scene back");
            // Snapping onto edges and centres: a layer's centre onto a screen's centre.
            int line = 0;
            check(matrix::LayerView::snapShift({100, 150, 200}, {0, 320, 640}, 8, &line) == 0 &&
              matrix::LayerView::snapShift({215, 315, 415}, {0, 320, 640}, 8, &line) == 5 && line == 320,
              "Layers snap by their centres too, onto the centre of a screen or of the canvas");
            check(matrix::LayerView::withAspect(QSize(1920, 1080), 640, 0, true) == QSize(640, 360) &&
              matrix::LayerView::placed(QRect(0, 0, 1000, 1000), QSize(1920, 1080), QStringLiteral("fit")) == QRectF(0, 218.75, 1000, 562.5),
              "Proportions and placement follow the source's own size");
            // Two buttons: Canvas and Custom scenes, each opening its own editor.
            bool customOpened = false;
            QTimer::singleShot(300, [&customOpened] {
              if (auto *editor = qobject_cast<matrix::WideSceneEditor *>(QApplication::activeModalWidget())) {
                customOpened = true;
                editor->reject();
              }
            });
            auto *customButton = dock->findChild<QPushButton *>(QStringLiteral("wideScenes"));
            customButton->click();
            check(customOpened && customButton->isChecked() && dock->findChild<QPushButton *>(QStringLiteral("canvases"))->isVisible(),
              "Canvas and Custom scenes are two buttons, each opening its editor");
          }
          // The editor: arrange in a column, then Cancel puts the canvas back.
          auto *canvasButton = dock->findChild<QPushButton *>(QStringLiteral("canvases"));
          bool seen = false;
          bool identified = false;
          bool overlapped = false;
          QTimer::singleShot(300, [&] {
            auto *editor = qobject_cast<matrix::CanvasEditor *>(QApplication::activeModalWidget());
            if (!editor)
              return;
            auto *list = editor->findChild<QListWidget *>(QStringLiteral("canvasOutputs"));
            int ticked = 0;
            for (int i = 0; list && i < list->count(); ++i)
              ticked += list->item(i)->checkState() == Qt::Checked ? 1 : 0;
            identified = leadOut->pattern == matrix::TestPattern::Identify && followOut->pattern == matrix::TestPattern::Identify &&
              controller->output(id)->pattern == matrix::TestPattern::None;
            keep(editor->grab().toImage(), "canvas-editor.png");
            editor->findChild<QPushButton *>(QStringLiteral("canvasColumn"))->click();
            seen = ticked == 2 && controller->canvases().value(0).members.value(1).rect == QRect(0, 360, 640, 360);
            // Projectors: arranged with an overlap, then blended, live.
            editor->findChild<QSpinBox *>(QStringLiteral("canvasOverlap"))->setValue(160);
            editor->findChild<QPushButton *>(QStringLiteral("canvasRow"))->click();
            auto *blendBox = editor->findChild<QCheckBox *>(QStringLiteral("canvasBlend"));
            auto *gammaBox = editor->findChild<QDoubleSpinBox *>(QStringLiteral("canvasBlendGamma"));
            const bool gammaOffBefore = gammaBox && !gammaBox->isEnabled();
            blendBox->setChecked(true);
            gammaBox->setValue(2.0);
            const auto blended = controller->canvases().value(0);
            overlapped = blended.members.value(1).rect == QRect(480, 0, 640, 360) && blended.blend && std::abs(blended.blendGamma - 2.0) < 1e-9 &&
              gammaOffBefore && gammaBox->isEnabled() &&
              std::atomic_load(&obsChannel(followOut).bus->frame)->mapping.canvas.blend == QMargins(160, 0, 0, 0);
            keep(editor->grab().toImage(), "canvas-editor-blend.png");
            editor->revert(); // Undo changes, then Close.
            editor->accept();
          });
          dock->showCanvasEditor();
          check(overlapped, "In the editor outputs are arranged with an overlap and blended, live");
          check(!controller->canvases().value(0).blend, "Cancel takes the blending back too");
          check(canvasButton->isChecked() && seen && identified, "The editor shows the canvas, identifies its outputs and arranges them live");
          check(controller->canvases().value(0).members.value(1).rect == QRect(640, 0, 640, 360) &&
            leadOut->pattern == matrix::TestPattern::None, "Undo changes puts the canvas back, Close the patterns");
          QTimer::singleShot(300, [&] {
            if (auto *editor = qobject_cast<matrix::CanvasEditor *>(QApplication::activeModalWidget())) {
              editor->findChild<QPushButton *>(QStringLiteral("canvasColumn"))->click();
              editor->accept();
            }
          });
          dock->showCanvasEditor();
          check(controller->canvases().value(0).members.value(1).rect == QRect(0, 360, 640, 360), "Close keeps the new arrangement");
          if (runs("wide")) {
            obs_source_t *resized = engine->wideScene(matrix::wideRoute(QStringLiteral("wide:1")));
            check(resized && obs_source_get_width(resized) == 640 && obs_source_get_height(resized) == 720,
              "A wide scene follows its canvas when the outputs are rearranged");
            controller->setWideScenes({});
            check(!engine->wideScene(matrix::wideRoute(QStringLiteral("wide:1"))) &&
              std::none_of(controller->inputs().begin(), controller->inputs().end(), [](const matrix::Input &i) { return i.wide; }),
              "A deleted wide scene leaves OBS and the inputs");
          }
          // Snapping: an edge within reach jumps onto the neighbour's edge.
          check(matrix::CanvasView::snapped(QRect(0, 0, 100, 50), QPoint(196, 3), {QRect(300, 0, 100, 50)}, 8) == QPoint(200, 0) &&
            matrix::CanvasView::snapped(QRect(0, 0, 100, 50), QPoint(150, 30), {QRect(300, 0, 100, 50)}, 8) == QPoint(150, 30),
            "Dragged outputs snap to their neighbours' edges, and only nearby");
          // Stored with the mappings, read back the same.
          controller->saveMappings();
          QFile mappingsFile(mappingStore.filePath("mappings.json"));
          const bool readable = mappingsFile.open(QIODevice::ReadOnly);
          const auto stored = matrix::canvasesFromJson(QJsonDocument::fromJson(mappingsFile.readAll()).object().value("canvases"));
          check(readable && stored.size() == 1 && stored[0].name == QStringLiteral("LED wall") && stored[0].members.size() == 2 &&
            !controller->configuration().toJson().contains("canvases"), "Canvases are stored with the mappings, not with the show");
          controller->setMappingStore(mappingStore.filePath("mappings.json"));
          check(controller->canvases().size() == 1 && controller->canvases()[0].members[1].rect == QRect(0, 360, 640, 360),
            "Canvases are read back from the file");
          controller->removeOutput(follow);
          settle();
          check(controller->canvases().size() == 1 && controller->canvases()[0].members.size() == 1, "A removed output leaves its canvas");
          controller->removeOutput(lead);
          settle();
          check(controller->canvases().isEmpty() && table->columnCount() == columnsBefore - 2,
            "A canvas without outputs goes too");
        }
      }
      if (runs("wide")) {
      // Assumptions for wide scenes, checked on the real libobs: a private scene can have its own
      // size, wider than the OBS canvas, and a transition takes the size it is given.
      {
        // Built as the engine builds its wide scenes: a private scene loaded with its own size.
        obs_data_t *wideSettings = obs_data_create();
        obs_data_set_bool(wideSettings, "custom_size", true);
        obs_data_set_int(wideSettings, "cx", 3840);
        obs_data_set_int(wideSettings, "cy", 1080);
        obs_data_t *wideDescription = obs_data_create();
        obs_data_set_string(wideDescription, "id", "scene");
        obs_data_set_string(wideDescription, "name", "EasyMatrix wide probe");
        obs_data_set_obj(wideDescription, "settings", wideSettings);
        obs_source_t *wide = obs_load_private_source(wideDescription);
        obs_data_release(wideSettings);
        obs_data_release(wideDescription);
        obs_source_load(wide);
        obs_scene_t *wideScene = obs_scene_from_source(wide);
        obs_sceneitem_t *layer = wideScene ? obs_scene_add(wideScene, sources[0]) : nullptr;
        if (layer) {
          vec2 position;
          vec2_set(&position, 1920.0f, 0.0f);
          obs_sceneitem_set_pos(layer, &position);
        }
        std::cout << "Wide probe: " << obs_source_get_width(wide) << "x" << obs_source_get_height(wide) << std::endl;
        check(wide && obs_source_get_width(wide) == 3840 && obs_source_get_height(wide) == 1080 && layer,
          "Probe: a private scene can be wider than the OBS canvas, with layers in it");
        // EasyMatrix's transitions are copies with no size of their own: libobs sizes them to the
        // larger of their two sides, on the next frame. A wide scene goes through at its own size.
        obs_source_t *fade = obs_source_create_private("fade_transition", "EasyMatrix wide fade", nullptr);
        obs_transition_set(fade, sources[0]);
        obs_transition_start(fade, OBS_TRANSITION_MODE_AUTO, 300, wide);
        {
          QEventLoop loop;
          QTimer::singleShot(150, &loop, &QEventLoop::quit);
          loop.exec();
        }
        std::cout << "Wide probe through a transition: " << obs_source_get_width(fade) << "x" << obs_source_get_height(fade) << std::endl;
        check(obs_source_get_width(fade) == 3840 && obs_source_get_height(fade) == 1080,
          "Probe: a transition between a 16:9 source and a wide scene takes the wide size");
        obs_transition_clear(fade);
        obs_source_release(fade);
        obs_source_release(wide);
      }
      }
      // Preview/TAKE: prepare, then one TAKE with a private transition per output.
      const auto waitMs = [](int ms) {
        QEventLoop wait;
        QTimer::singleShot(ms, &wait, &QEventLoop::quit);
        wait.exec();
      };
      const auto activeOf = [](obs_source_t *transition) {
        obs_source_t *active = obs_transition_get_active_source(transition);
        obs_source_release(active);
        return active;
      };
      const auto sideOf = [](obs_source_t *transition, obs_transition_target side) {
        obs_source_t *child = obs_transition_get_source(transition, side);
        obs_source_release(child);
        return child;
      };
      const QString red = QString::fromUtf8(obs_source_get_uuid(sources[2]));
      const auto isSelectedPreview = [](matrix::Output *o, const QString &uuid) { return o->pending && matrix::isSelected(o->preview, uuid); };
      check(obs_source_get_display_name("fade_transition") && obs_source_get_display_name("cut_transition"),
        "The OBS transitions are available in the laboratory");
      if (!obs_source_get_display_name("fade_transition") || !obs_source_get_display_name("cut_transition")) {
        controller->stopAll();
        QTimer::singleShot(250, &app, &QApplication::quit);
        return;
      }
      controller->load(matrix::Configuration());
      auto *tk = controller->output(id);
      controller->route(id, blue);
      controller->start(id);
      settle();
      controller->setTakeMode(true);
      check(obsChannel(tk).transition && std::atomic_load(&obsChannel(tk).bus->frame)->source == obsChannel(tk).transition && tk->rendering,
        "In Preview/TAKE each output is drawn through its own private transition");
      check(obsChannel(tk).transition && activeOf(obsChannel(tk).transition) == sources[0], "Turning Preview/TAKE on keeps what is on air");
      controller->route(id, red);
      check(tk->pending && tk->assignment.sourceUuid == blue && activeOf(obsChannel(tk).transition) == sources[0],
        "A click with PVW on only prepares the output");
      int redRow = -1;
      for (int r = 0; r < table->rowCount(); ++r)
        if (table->item(r, 0)->text().contains(QStringLiteral("Test · rosso")))
          redRow = r;
      int column = 0;
      for (size_t c = 0; c < controller->outputs().size(); ++c)
        if (controller->outputs()[c]->assignment.displayId == id)
          column = int(c) + 1;
      check(redRow >= 0 && table->item(redRow, column)->data(Qt::UserRole + 5).toBool() &&
        !table->item(redRow, column)->data(Qt::UserRole + 1).toBool(), "The matrix marks the prepared crosspoint apart from the one on air");
      controller->route(id, blue);
      check(!tk->pending, "Clicking what is on air cancels the preparation");
      auto *takeButton = dock->findChild<QPushButton *>(QStringLiteral("take"));
      check(takeButton && !takeButton->isEnabled(), "TAKE is disabled with nothing prepared");
      controller->route(id, red);
      check(takeButton && takeButton->isEnabled() && takeButton->isVisible(), "TAKE is enabled while something is prepared");
      {
        const QString keys = QKeySequence(Qt::CTRL | Qt::Key_Return).toString(QKeySequence::NativeText);
#ifdef __APPLE__
        const bool systemKeys = keys.contains(QChar(0x2318)); // ⌘ on the Mac.
#else
        const bool systemKeys = !keys.contains(QChar(0x2318)) && keys.startsWith(QStringLiteral("Ctrl"));
#endif
        std::cout << "TAKE tooltip: " << takeButton->toolTip().toStdString() << std::endl;
        check(systemKeys && takeButton->toolTip().contains(QStringLiteral("(%1)").arg(keys)),
          "The TAKE tooltip shows the shortcut as this system writes it");
      }
      // Long enough that the checks during it have room on a busy machine: 350 ms in, it is still running.
      controller->setTransition(QStringLiteral("Dissolvenza"), 1600);
      check(obsChannel(tk).transition && std::string(obs_source_get_id(obsChannel(tk).transition)) == "fade_transition" && activeOf(obsChannel(tk).transition) == sources[0],
        "Choosing a transition rebuilds it on what is on air");
      check(takeButton->text() == QStringLiteral("TAKE") && takeButton->toolTip().contains(QStringLiteral(": 1 (")),
        "TAKE always says TAKE, as in the whole suite; how many outputs it puts on air is in its tooltip");
      {
        QWidget *takeRow = nullptr;
        for (auto *row : dock->findChildren<QWidget *>(QStringLiteral("outputRow")))
          if (row->property("displayId").toString() == id)
            takeRow = row;
        check(takeRow && takeRow->height() <= 30 && takeRow->property("tally").toString() == QStringLiteral("live") &&
          takeRow->toolTip().contains(QStringLiteral("Con TAKE: Test · rosso")) && takeRow->toolTip().contains(QStringLiteral("Mostra Test · blu")),
          "The row stays one line: green strip on air, the prepared source after the arrow");
        check(table->horizontalHeaderItem(column)->data(Qt::UserRole).toString() == QStringLiteral("live"),
          "The column heading's dot is green while the output is on air");
      }
      takeButton->click();
      check(!tk->pending && tk->assignment.sourceUuid == red && activeOf(obsChannel(tk).transition) == sources[2], "TAKE puts the prepared route on air");
      waitMs(100);
      check(dock->findChild<QWidget *>(QStringLiteral("takeProgress"))->isVisible() && controller->takeProgress() > 0.0f,
        "A bar shows the TAKE in progress");
      check(!dock->findChild<QProgressBar *>(), "The TAKE bar is drawn by the plugin, not a QProgressBar in the system colour");
      waitMs(250);
      check(sideOf(obsChannel(tk).transition, OBS_TRANSITION_SOURCE_A) == sources[0] && sideOf(obsChannel(tk).transition, OBS_TRANSITION_SOURCE_B) == sources[2] &&
        obs_source_showing(sources[0]) && obs_source_showing(sources[2]), "During the fade both sources are shown");
      check(obs_source_active(sources[2]) && obs_source_active(sources[0]),
        "During the TAKE both sides are active: the outgoing one runs on, the incoming one's videos have a frame to enter with");
      const float halfway = obs_transition_get_time(obsChannel(tk).transition);
      check(halfway > 0.05f && halfway < 0.95f, "The fade runs over time, ticked by libobs");
      controller->refreshSources(); // A sync in the middle must not cut the fade short.
      check(sideOf(obsChannel(tk).transition, OBS_TRANSITION_SOURCE_B) == sources[2], "A refresh during a TAKE leaves it running");
      waitMs(1700);
      check(sideOf(obsChannel(tk).transition, OBS_TRANSITION_SOURCE_A) == sources[2] && !sideOf(obsChannel(tk).transition, OBS_TRANSITION_SOURCE_B),
        "The fade ends on the new source");
      check(obs_source_active(sources[2]) && !obs_source_active(sources[0]), "At the end of the TAKE the new source becomes active");
      check(obs_source_showing(sources[2]) && !obs_source_showing(sources[0]), "Afterwards only the source on air is shown");
      controller->setTransition(QStringLiteral("Taglio"), 800);
      controller->route(id, blue);
      controller->take();
      waitMs(150);
      check(sideOf(obsChannel(tk).transition, OBS_TRANSITION_SOURCE_A) == sources[0] && !sideOf(obsChannel(tk).transition, OBS_TRANSITION_SOURCE_B),
        "The cut transition switches at once");
      controller->setTransition(QStringLiteral("Dissolvenza"), 300);
      controller->route(id, QString());
      controller->take();
      waitMs(500);
      check(tk->assignment.black && !activeOf(obsChannel(tk).transition) && !obs_source_showing(sources[0]), "TAKE to black fades out and releases the source");
      controller->route(id, matrix::programRoute());
      controller->take();
      waitMs(500);
      auto *programChild = activeOf(obsChannel(tk).transition);
      check(programChild && std::string(obs_source_get_id(programChild)) == matrix::programSourceId,
        "Follow Program goes through the plugin's private Program source");
      std::vector<std::string> listed;
      obs_enum_sources([](void *data, obs_source_t *s) {
        static_cast<std::vector<std::string> *>(data)->push_back(obs_source_get_id(s));
        return true;
      }, &listed);
      check(std::find(listed.begin(), listed.end(), matrix::programSourceId) == listed.end(),
        "The Program source is private: OBS does not list it");
      controller->route(id, red);
      controller->take();
      waitMs(400);
      controller->savePreset(QStringLiteral("Rosso"));
      controller->route(id, blue);
      controller->savePreset(QStringLiteral("Preparato blu"));
      const auto preparedPreset = std::find_if(controller->presets().begin(), controller->presets().end(),
        [](const matrix::Preset &p) { return p.name == QStringLiteral("Preparato blu"); });
      check(preparedPreset != controller->presets().end() && preparedPreset->routes.size() == controller->outputs().size() &&
        std::any_of(preparedPreset->routes.begin(), preparedPreset->routes.end(),
          [&](const matrix::Assignment &r) { return r.displayId == id && r.sourceUuid == blue; }) &&
        tk->assignment.sourceUuid == red, "Saving a preset with PVW on stores what was prepared");
      controller->route(id, red);
      controller->recallPreset(QStringLiteral("Preparato blu"));
      check(tk->pending && tk->assignment.sourceUuid == red && controller->isPresetPrepared(QStringLiteral("Preparato blu")) &&
        !controller->isPresetActive(QStringLiteral("Preparato blu")), "With PVW on, recalling a preset only prepares it");
      controller->take();
      check(controller->isPresetActive(QStringLiteral("Preparato blu")) && !controller->isPresetPrepared(QStringLiteral("Preparato blu")),
        "TAKE puts the prepared preset on air");
      waitMs(400);
      controller->route(id, red);
      controller->discardPending();
      check(!tk->pending && tk->assignment.sourceUuid == blue, "Scarta forgets what was prepared and leaves the air alone");
#ifdef EASY_MATRIX_LAB_SUITE
      if (runs("suite")) {
        // The plan's 5.6: a preset prepares a QuickOverlay title and a TimeManager timer, one TAKE
        // puts them on air with the outputs. Their real controllers, behind their real interface.
        auto *overlay = new quickoverlay::OverlayController;
        quickoverlay::Project overlayProject = quickoverlay::Project::defaults();
        quickoverlay::RundownItem luca;
        luca.id = QStringLiteral("row-luca");
        luca.label = QStringLiteral("Luca Verdi");
        luca.templateId = overlayProject.templates.first().id;
        luca.channelId = overlayProject.channels.first().id;
        luca.themeId = overlayProject.activeThemeId;
        quickoverlay::RundownItem anna = luca;
        anna.id = QStringLiteral("row-anna");
        anna.label = QStringLiteral("Anna Neri");
        overlayProject.rundown = {luca, anna};
        overlay->loadProject(overlayProject);
        quickoverlay::integration::install(overlay);
        auto *timers = new timemanager::TimerController;
        timemanager::Project timerProject = timemanager::Project::defaults();
        const QString otherTimer = timerProject.timers.first().id;
        timemanager::Timer talk;
        talk.id = QStringLiteral("timer-talk");
        talk.name = QStringLiteral("Intervento");
        talk.styleId = timerProject.styles.first().id;
        timerProject.timers.append(talk);
        timers->loadProject(timerProject);
        timemanager::integration::install(timers);
        controller->setSuiteLink(new matrix::ObsSuiteLink);
        using matrix::PresetContent;
        using matrix::SuiteContent;
        const auto titles = controller->suiteState(SuiteContent::Title);
        const auto clocks = controller->suiteState(SuiteContent::Timer);
        check(titles.present && titles.items.size() == 2 && titles.item(QStringLiteral("row-luca")) &&
          titles.item(QStringLiteral("row-luca"))->name == QStringLiteral("Luca Verdi") && clocks.present &&
          clocks.item(QStringLiteral("timer-talk")) && clocks.item(QStringLiteral("timer-talk"))->name == QStringLiteral("Intervento"),
          "Suite: QuickOverlay's titles and TimeManager's timers, by stable id, through OBS's proc handler");
        const auto onAirTitle = [&] { return overlay->channel().onAirItem(); };
        const auto onAirTimer = [&] { return timers->project().onAirId; };
        const auto presetNamed = [&](const QString &name) -> const matrix::Preset * {
          for (const auto &p : controller->presets())
            if (p.name == name)
              return &p;
          return nullptr;
        };
        // Saving: the title and the timer ready now are offered, off at first.
        overlay->prepareItem(QStringLiteral("row-luca"));
        timers->prepareTimer(QStringLiteral("timer-talk"));
        controller->setTakeMode(true);
        bool offered = false;
        QTimer::singleShot(200, [&] {
          auto *ask = qobject_cast<QDialog *>(QApplication::activeModalWidget());
          auto *name = ask ? ask->findChild<QLineEdit *>(QStringLiteral("presetName")) : nullptr;
          auto *title = ask ? ask->findChild<QCheckBox *>(QStringLiteral("presetTitle")) : nullptr;
          auto *timer = ask ? ask->findChild<QCheckBox *>(QStringLiteral("presetTimer")) : nullptr;
          offered = name && title && timer && !title->isChecked() && !timer->isChecked() &&
            title->text().contains(QStringLiteral("Luca Verdi")) && timer->text().contains(QStringLiteral("Intervento"));
          if (name && title && timer) {
            name->setText(QStringLiteral("Intervento 1"));
            title->setChecked(true);
            timer->setChecked(true);
          }
          if (ask)
            ask->accept();
        });
        dock->findChild<QPushButton *>(QStringLiteral("savePreset"))->click();
        check(offered, "Saving a preset offers the title and the timer ready now, off at first");
        const auto *intervento = presetNamed(QStringLiteral("Intervento 1"));
        check(intervento && intervento->title.id == QStringLiteral("row-luca") &&
          intervento->timer.id == QStringLiteral("timer-talk") && intervento->timer.name == QStringLiteral("Intervento"),
          "The preset keeps them by id");
        // Elsewhere in the two plugins, then the recall in Preview: prepared, nothing on air.
        overlay->prepareItem(QStringLiteral("row-anna"));
        timers->prepareTimer(otherTimer);
        controller->recallPreset(QStringLiteral("Intervento 1"));
        check(overlay->channel().readyItem() == QStringLiteral("row-luca") && timers->project().selectedId == QStringLiteral("timer-talk") &&
          onAirTitle().isEmpty() && onAirTimer().isEmpty() && controller->hasPendingTake(),
          "Recalled in Preview: the title and the timer are ready in their plugins, nothing on air");
        // The operator prepares another title by hand: the TAKE still puts the preset's on air.
        overlay->prepareItem(QStringLiteral("row-anna"));
        controller->take();
        const auto *running = timers->project().find(QStringLiteral("timer-talk"));
        check(onAirTitle() == QStringLiteral("row-luca") && onAirTimer() == QStringLiteral("timer-talk") && running && running->running &&
          !controller->hasPendingTake(),
          "One TAKE puts the preset's title and timer on air, the timer running; never what was prepared by hand");
        // A preset with nothing ticked puts nothing on air, and takes nothing off.
        controller->savePreset(QStringLiteral("Pausa"));
        controller->recallPreset(QStringLiteral("Pausa"));
        controller->take();
        check(onAirTitle() == QStringLiteral("row-luca") && onAirTimer() == QStringLiteral("timer-talk"),
          "Nothing ticked: the TAKE puts nothing on air and leaves what is there");
        overlay->clear();
        timers->clear();
        // Discarding what was prepared: the next TAKE leaves them alone.
        controller->recallPreset(QStringLiteral("Intervento 1"));
        controller->discardPending();
        controller->take();
        check(onAirTitle().isEmpty() && onAirTimer().isEmpty() && !controller->hasPendingTake(), "Discarded: the TAKE puts neither on air");
        // A later recall with nothing ticked drops what an earlier one prepared.
        controller->savePreset(QStringLiteral("Solo uscite"));
        controller->recallPreset(QStringLiteral("Intervento 1"));
        controller->recallPreset(QStringLiteral("Solo uscite"));
        controller->take();
        check(onAirTitle().isEmpty() && onAirTimer().isEmpty(), "A later recall with nothing ticked drops what an earlier one prepared: the TAKE puts nothing on air");
        // Direct: on air at the recall.
        controller->setTakeMode(false);
        controller->recallPreset(QStringLiteral("Intervento 1"));
        check(onAirTitle() == QStringLiteral("row-luca") && onAirTimer() == QStringLiteral("timer-talk"), "In Direct the recall puts them on air at once");
        overlay->clear();
        timers->clear();
        // The list says what each preset brings.
        settle();
        QListWidget *presetList = nullptr;
        for (auto *list : dock->findChildren<QListWidget *>())
          for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->data(Qt::UserRole + 3).toString() == QStringLiteral("Intervento 1"))
              presetList = list;
        const auto itemOf = [&](const QString &name) -> QListWidgetItem * {
          for (int i = 0; presetList && i < presetList->count(); ++i)
            if (presetList->item(i)->data(Qt::UserRole + 3).toString() == name)
              return presetList->item(i);
          return nullptr;
        };
        const auto iconsOf = [&](const QString &name) {
          auto *item = itemOf(name);
          return item ? item->data(Qt::UserRole + 9).value<QPixmap>() : QPixmap();
        };
        check(itemOf(QStringLiteral("Intervento 1")) && !iconsOf(QStringLiteral("Intervento 1")).isNull() &&
          iconsOf(QStringLiteral("Intervento 1")).deviceIndependentSize().width() > iconsOf(QStringLiteral("Intervento 1")).deviceIndependentSize().height() * 1.5 &&
          iconsOf(QStringLiteral("Pausa")).isNull() && !itemOf(QStringLiteral("Intervento 1"))->data(Qt::UserRole + 10).toBool() &&
          itemOf(QStringLiteral("Intervento 1"))->toolTip().contains(QStringLiteral("Titolo: Luca Verdi")) &&
          itemOf(QStringLiteral("Intervento 1"))->toolTip().contains(QStringLiteral("Timer: Intervento")),
          "In the preset list two small icons say a preset brings a title and a timer; the tooltip names them");
        if (const int at = app.arguments().indexOf(QStringLiteral("--save-patterns")); at >= 0 && at + 1 < app.arguments().size() && presetList)
        {
          presetList->grab().toImage().save(QDir(app.arguments()[at + 1]).filePath(QStringLiteral("preset-icons.png")));
          controller->setPresetLayout(QStringLiteral("grid"));
          settle();
          presetList->grab().toImage().save(QDir(app.arguments()[at + 1]).filePath(QStringLiteral("preset-icons-grid.png")));
          controller->setPresetLayout(QStringLiteral("list"));
          settle();
        }
        // Changed after saving, from the preset's menu: another title.
        bool menuSeen = false;
        // The menu may take a few frames to show (Metal): look for it until it is there.
        int menuTries = 0;
        std::function<void()> whenMenu;
        whenMenu = [&] {
          if (!QApplication::activePopupWidget() && ++menuTries < 40) {
            QTimer::singleShot(50, whenMenu);
            return;
          }
          auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
          auto *sub = menu ? menu->findChild<QMenu *>(QStringLiteral("presetMenuTitle")) : nullptr;
          QAction *anne = nullptr, *keep = nullptr;
          for (auto *a : sub ? sub->actions() : QList<QAction *>()) {
            if (a->text() == QStringLiteral("Anna Neri"))
              anne = a;
            if (a->text() == QStringLiteral("Nessuno"))
              keep = a;
          }
          QAction *luca = nullptr;
          for (auto *a : sub ? sub->actions() : QList<QAction *>())
            if (a->text() == QStringLiteral("Luca Verdi"))
              luca = a;
          menuSeen = anne && keep && luca && luca->isChecked() && !keep->isChecked();
          if (anne)
            anne->trigger();
          if (menu)
            menu->close();
        };
        QTimer::singleShot(50, whenMenu);
        dock->showPresetMenu(QStringLiteral("Intervento 1"), QPoint(100, 100));
        check(menuSeen && presetNamed(QStringLiteral("Intervento 1"))->title.id == QStringLiteral("row-anna"),
          "The preset's menu lists the titles, the current one ticked, and changes it");
        // A title gone from the rundown: said, and the recall does nothing with it.
        overlayProject.rundown = {luca};
        overlay->loadProject(overlayProject);
        settle();
        const QStringList missing = controller->missingContent(QStringLiteral("Intervento 1"));
        check(missing == QStringList{QStringLiteral("Anna Neri (QuickOverlay)")} && itemOf(QStringLiteral("Intervento 1")) &&
          itemOf(QStringLiteral("Intervento 1"))->data(Qt::UserRole + 10).toBool(),
          "A title no longer in the rundown is marked missing, in orange");
        controller->setTakeMode(true);
        controller->recallPreset(QStringLiteral("Intervento 1"));
        controller->take();
        check(onAirTitle().isEmpty() && onAirTimer() == QStringLiteral("timer-talk"), "A missing title does nothing; the timer still goes on air");
        // Without the plugins: presets keep what they name, and do nothing with it.
        timers->clear();
        controller->setSuiteLink(nullptr);
        controller->recallPreset(QStringLiteral("Intervento 1"));
        check(presetNamed(QStringLiteral("Intervento 1"))->timer.id == QStringLiteral("timer-talk") && !controller->hasPendingTake() &&
          controller->missingContent(QStringLiteral("Intervento 1")).size() == 2,
          "Without the plugins presets keep their title and timer, and recall only the outputs");
        controller->discardPending();
        controller->setTakeMode(false);
        {
          // CuePlayer's cue, the preset's third content: the same rules as the title and the timer.
          QTemporaryDir media;
          const auto file = [&](const QString &name) {
            QFile f(media.filePath(name));
            if (f.open(QIODevice::WriteOnly))
              f.write("lab");
            return f.fileName();
          };
          cueplayer::Cue sigla, applauso, logo;
          sigla.id = QStringLiteral("cue-sigla");
          sigla.number = QStringLiteral("1");
          sigla.name = QStringLiteral("Sigla");
          sigla.path = file(QStringLiteral("sigla.mp4"));
          applauso.id = QStringLiteral("cue-applauso");
          applauso.number = QStringLiteral("2");
          applauso.name = QStringLiteral("Applauso");
          applauso.path = file(QStringLiteral("applauso.wav"));
          logo.id = QStringLiteral("cue-logo");
          logo.number = QStringLiteral("3");
          logo.name = QStringLiteral("Logo");
          logo.path = media.filePath(QStringLiteral("logo.png")); // Not there: its file is missing.
          labcue::rundown = {};
          labcue::rundown.cues = {sigla, applauso, logo};
          labcue::takes = labcue::clears = 0;
          labcue::install();
          controller->setSuiteLink(new matrix::ObsSuiteLink);
          const auto cues = controller->suiteState(SuiteContent::Cue);
          check(cues.present && cues.items.size() == 3 && cues.item(QStringLiteral("cue-sigla")) &&
                  cues.item(QStringLiteral("cue-sigla"))->name == QStringLiteral("1 Sigla") && cues.usable(QStringLiteral("cue-sigla")) &&
                  cues.item(QStringLiteral("cue-logo"))->missing && !cues.usable(QStringLiteral("cue-logo")),
                "Suite: CuePlayer's cues, by stable id, number and name, and a cue whose file is missing, through OBS's proc handler");
          // Saving: the cue ready now is offered, off at first.
          labcue::rundown.ready = QStringLiteral("cue-sigla");
          controller->setTakeMode(true);
          bool cueOffered = false;
          QTimer::singleShot(200, [&] {
            auto *ask = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            auto *name = ask ? ask->findChild<QLineEdit *>(QStringLiteral("presetName")) : nullptr;
            auto *cue = ask ? ask->findChild<QCheckBox *>(QStringLiteral("presetCue")) : nullptr;
            cueOffered = name && cue && !cue->isChecked() && cue->text().contains(QStringLiteral("1 Sigla"));
            if (name && cue) {
              name->setText(QStringLiteral("Apertura"));
              cue->setChecked(true);
            }
            if (ask)
              ask->accept();
          });
          dock->findChild<QPushButton *>(QStringLiteral("savePreset"))->click();
          check(cueOffered && presetNamed(QStringLiteral("Apertura")) && presetNamed(QStringLiteral("Apertura"))->cue.id == QStringLiteral("cue-sigla"),
                "Saving a preset offers the cue ready in CuePlayer, off at first; ticked, the preset keeps it by id");
          // Recalled in Preview: ready in CuePlayer, nothing on air; then the operator readies
          // another cue by hand, and the TAKE still puts the preset's on air.
          labcue::rundown.ready = QStringLiteral("cue-applauso");
          controller->recallPreset(QStringLiteral("Apertura"));
          check(labcue::rundown.ready == QStringLiteral("cue-sigla") && labcue::rundown.onAir.isEmpty() && labcue::takes == 0 &&
                  controller->hasPendingTake() && controller->pendingContent(SuiteContent::Cue) &&
                  !controller->pendingContent(SuiteContent::Timer),
                "Recalled in Preview: the cue is ready in CuePlayer, nothing on air; prepared as a cue, not as a timer");
          labcue::rundown.ready = QStringLiteral("cue-applauso");
          controller->take();
          check(labcue::rundown.onAir == QStringLiteral("cue-sigla") && labcue::takes == 1 && !controller->hasPendingTake(),
                "One TAKE puts the preset's cue on air with the outputs; never the one readied by hand");
          // Nothing ticked: no TAKE of a cue, and the one on air is not stopped.
          controller->savePreset(QStringLiteral("Senza cue"));
          controller->recallPreset(QStringLiteral("Senza cue"));
          controller->take();
          check(labcue::rundown.onAir == QStringLiteral("cue-sigla") && labcue::takes == 1 && labcue::clears == 0,
                "A preset without a cue starts none and stops none: CuePlayer goes on on its own");
          // Discarded: the next TAKE leaves CuePlayer alone.
          labcue::rundown.onAir.clear();
          controller->recallPreset(QStringLiteral("Apertura"));
          controller->discardPending();
          controller->take();
          check(labcue::rundown.onAir.isEmpty() && labcue::takes == 1, "Discarded: the TAKE puts no cue on air");
          // Direct: on air at the recall.
          controller->setTakeMode(false);
          controller->recallPreset(QStringLiteral("Apertura"));
          check(labcue::rundown.onAir == QStringLiteral("cue-sigla") && labcue::takes == 2, "In Direct the recall puts the cue on air at once");
          // The list: a third small icon, the cue named in the tooltip.
          controller->setPresetContent(QStringLiteral("Apertura"), SuiteContent::Title, {QStringLiteral("row-luca"), QStringLiteral("Luca Verdi")});
          controller->setPresetContent(QStringLiteral("Apertura"), SuiteContent::Timer, {QStringLiteral("timer-talk"), QStringLiteral("Intervento")});
          settle();
          const QPixmap two = iconsOf(QStringLiteral("Intervento 1")), three = iconsOf(QStringLiteral("Apertura"));
          check(itemOf(QStringLiteral("Apertura")) && !three.isNull() &&
                  three.deviceIndependentSize().width() > two.deviceIndependentSize().width() * 1.3 &&
                  itemOf(QStringLiteral("Apertura"))->toolTip().contains(QStringLiteral("Cue: 1 Sigla")) &&
                  !itemOf(QStringLiteral("Apertura"))->data(Qt::UserRole + 10).toBool(),
                "In the preset list a third small icon says a preset brings a cue; the tooltip names it");
          if (const int at = app.arguments().indexOf(QStringLiteral("--save-patterns")); at >= 0 && at + 1 < app.arguments().size() && presetList) {
            presetList->grab().toImage().save(QDir(app.arguments()[at + 1]).filePath(QStringLiteral("preset-icons-cue.png")));
            controller->setPresetLayout(QStringLiteral("grid"));
            settle();
            presetList->grab().toImage().save(QDir(app.arguments()[at + 1]).filePath(QStringLiteral("preset-icons-cue-grid.png")));
            controller->setPresetLayout(QStringLiteral("list"));
            settle();
          }
          // The preset's menu: the cues, the one whose file is missing said; chosen, the preset
          // is marked missing and its recall skips the cue.
          bool cueMenuSeen = false;
          int cueMenuTries = 0;
          std::function<void()> whenCueMenu;
          whenCueMenu = [&] {
            if (!QApplication::activePopupWidget() && ++cueMenuTries < 40) {
              QTimer::singleShot(50, whenCueMenu);
              return;
            }
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            auto *sub = menu ? menu->findChild<QMenu *>(QStringLiteral("presetMenuCue")) : nullptr;
            QAction *chosen = nullptr, *current = nullptr;
            for (auto *a : sub ? sub->actions() : QList<QAction *>()) {
              if (a->text() == matrix::text("Presets.Content.FileMissing").arg(QStringLiteral("3 Logo")))
                chosen = a;
              if (a->text() == QStringLiteral("1 Sigla"))
                current = a;
            }
            cueMenuSeen = chosen && current && current->isChecked() && sub->title() == matrix::text("Presets.Menu.Cue");
            if (chosen)
              chosen->trigger();
            if (menu)
              menu->close();
          };
          QTimer::singleShot(50, whenCueMenu);
          dock->showPresetMenu(QStringLiteral("Apertura"), QPoint(100, 100));
          settle();
          check(cueMenuSeen && presetNamed(QStringLiteral("Apertura"))->cue.id == QStringLiteral("cue-logo"),
                "The preset's menu lists the cues, a missing file said, and changes the cue");
          check(controller->missingContent(QStringLiteral("Apertura")) == QStringList{QStringLiteral("3 Logo (CuePlayer)")} &&
                  itemOf(QStringLiteral("Apertura")) && itemOf(QStringLiteral("Apertura"))->data(Qt::UserRole + 10).toBool(),
                "A cue whose file is missing is marked missing, in orange: its TAKE would not start");
          labcue::rundown.onAir.clear();
          controller->setTakeMode(true);
          controller->recallPreset(QStringLiteral("Apertura"));
          controller->take();
          check(labcue::rundown.onAir.isEmpty() && labcue::takes == 2 && onAirTimer() == QStringLiteral("timer-talk"),
                "A cue whose file is missing does nothing; the timer still goes on air");
          timers->clear();
          overlay->clear();
          controller->discardPending();
          // CuePlayer not loaded: the preset keeps its cue, says it, and does nothing with it.
          controller->setPresetContent(QStringLiteral("Apertura"), SuiteContent::Cue, {QStringLiteral("cue-sigla"), QStringLiteral("1 Sigla")});
          labcue::uninstall();
          controller->recallPreset(QStringLiteral("Apertura"));
          controller->take();
          check(presetNamed(QStringLiteral("Apertura"))->cue.id == QStringLiteral("cue-sigla") && labcue::takes == 2 &&
                  controller->missingContent(QStringLiteral("Apertura")).contains(QStringLiteral("1 Sigla (CuePlayer)")),
                "Without CuePlayer the preset keeps its cue, marks it missing, and recalls the rest");
          timers->clear();
          overlay->clear();
          controller->setTakeMode(false);
          controller->setSuiteLink(nullptr);
          for (const auto &name : {QStringLiteral("Apertura"), QStringLiteral("Senza cue")})
            controller->deletePreset(name);
        }
        for (const auto &name : {QStringLiteral("Intervento 1"), QStringLiteral("Pausa"), QStringLiteral("Solo uscite")})
          controller->deletePreset(name);
        quickoverlay::integration::uninstall();
        timemanager::integration::uninstall();
        delete overlay;
        delete timers;
        settle();
      }
#endif
      if (runs("program")) {
      // The Program column, against a Program simulated as OBS's: normal, then Studio Mode.
      {
        const auto sceneUuid = [](obs_scene_t *sc) { return QString::fromUtf8(obs_source_get_uuid(obs_scene_get_source(sc))); };
        const QString sceneA = sceneUuid(scene);
        const QString sceneB = sceneUuid(redScene);
        engine->setLabProgram(true);
        engine->setProgramScene(sceneA);
        controller->setTakeMode(false);
        settle();
        auto *optionsButton = dock->findChild<QPushButton *>(QStringLiteral("options"));
        check(optionsButton && optionsButton->isVisible() && !controller->programColumn(), "With a Program the Options button is there, the column off");
        // In the menu: «Program OBS» under the heading, ticked when it is in the matrix; ticking it adds it.
        bool listed = false;
        QTimer::singleShot(200, [&] {
          for (auto *w : QApplication::topLevelWidgets())
            if (auto *m = qobject_cast<QMenu *>(w); m && m->isVisible()) {
              const auto actions = m->actions();
              int program = -1, separator = -1, screen = -1;
              for (int i = 0; i < actions.size(); ++i) {
                if (actions[i]->objectName() == QStringLiteral("programColumn"))
                  program = i;
                else if (actions[i]->isSeparator() && separator < 0)
                  separator = i;
                else if (actions[i]->objectName().startsWith(QStringLiteral("controlScreen:")) && screen < 0)
                  screen = i;
              }
              listed = program == 1 && separator == 2 && screen == 3 && actions[program]->text() == QStringLiteral("Program OBS") &&
                actions[program]->isCheckable() && !actions[program]->isChecked();
              if (const int at = app.arguments().indexOf(QStringLiteral("--save-patterns")); at >= 0 && at + 1 < app.arguments().size())
                m->grab().toImage().save(QDir(app.arguments()[at + 1]).filePath(QStringLiteral("options-menu-program.png")));
              if (program >= 0)
                actions[program]->trigger();
              m->close();
            }
        });
        optionsButton->click();
        settle();
        check(listed && controller->programColumn(),
          "Options: the heading, «Program OBS» unticked while out of the matrix, a line, then the screens; ticking it adds the PGM column");
        int programCol = -1;
        for (int c = 1; c < table->columnCount(); ++c)
          if (table->horizontalHeaderItem(c)->text() == QStringLiteral("PGM"))
            programCol = c;
        int rowA = -1, rowB = -1, rowSource = -1;
        for (int r = 0; r < table->rowCount(); ++r) {
          const QString label = table->item(r, 0)->text();
          if (label == QString::fromUtf8(obs_source_get_name(obs_scene_get_source(scene))))
            rowA = r;
          if (label == QString::fromUtf8(obs_source_get_name(obs_scene_get_source(redScene))))
            rowB = r;
          if (label == QStringLiteral("Test · blu"))
            rowSource = r;
        }
        check(programCol == 1 && rowA > 0 && rowB > 0 && rowSource > 0 &&
          table->item(rowSource, programCol)->data(Qt::UserRole + 8).toBool() && !table->item(rowA, programCol)->data(Qt::UserRole + 8).toBool() &&
          table->item(rowA, programCol)->data(Qt::UserRole + 1).toBool(),
          "The Program column comes first, takes OBS scenes only, and marks the one on air");
        controller->routeProgram(QString::fromUtf8(obs_source_get_uuid(sources[0])));
        check(engine->programScene() == sceneA, "A source never goes on Program");
        table->cellClicked(rowB, programCol);
        check(engine->programScene() == sceneB && table->item(rowB, programCol)->data(Qt::UserRole + 1).toBool(),
          "In Direct a click puts the scene on Program at once");
        // Preview/TAKE: prepared with an output, both on air with one TAKE.
        controller->setTakeMode(true);
        controller->route(id, red);
        table->cellClicked(rowA, programCol);
        auto *programTake = dock->findChild<QPushButton *>(QStringLiteral("take"));
        check(engine->programScene() == sceneB && controller->programPending() == sceneA &&
          table->item(rowA, programCol)->data(Qt::UserRole + 5).toBool() && programTake->text() == QStringLiteral("TAKE") &&
          programTake->toolTip().contains(QStringLiteral(": 2 (")),
          "In Preview the Program scene is prepared, with the output, for one TAKE");
        controller->take();
        settle();
        check(engine->programScene() == sceneA && controller->programPending().isEmpty() && tk->assignment.sourceUuid == red,
          "One TAKE puts the output and Program on air together");
        controller->routeProgram(sceneB);
        controller->discardPending();
        check(controller->programPending().isEmpty() && engine->programScene() == sceneA, "Scarta forgets the Program preparation too");
        // Studio Mode: the prepared scene goes to OBS's preview; OBS's own preview is followed only
        // once EasyMatrix prepared something.
        engine->setLabProgram(true, true);
        engine->setProgramScene(sceneA);
        engine->setStudioPreviewScene(sceneB);
        check(controller->programPending().isEmpty(), "OBS's own Studio preview is not taken for a preparation");
        controller->routeProgram(sceneB);
        check(controller->programPending() == sceneB && engine->studioPreviewScene() == sceneB, "In Studio Mode the preparation is OBS's preview too");
        engine->setStudioPreviewScene(sceneA);
        check(controller->programPending().isEmpty(), "Put back to what is on air in OBS, the preparation goes");
        controller->routeProgram(sceneB);
        controller->take();
        settle();
        check(engine->programScene() == sceneB && controller->programPending().isEmpty(), "TAKE runs OBS's Studio transition");
        // Direct, while OBS runs a Studio transition, which refuses another: the click waits for its end.
        controller->setTakeMode(false);
        engine->setLabProgramBusy(true);
        controller->routeProgram(sceneA);
        check(engine->programScene() == sceneB && controller->programNext() == sceneA,
              "During a Studio transition a Program click waits, shown as next");
        engine->setLabProgramBusy(false);
        settle();
        check(engine->programScene() == sceneA && controller->programNext().isEmpty(),
              "When the Studio transition ends, the waiting scene goes on air");
        engine->setLabProgramBusy(true);
        controller->routeProgram(sceneB);
        controller->routeProgram(sceneA);
        check(controller->programNext().isEmpty(), "Clicking what is on air cancels the wait");
        engine->setLabProgramBusy(false);
        settle();
        check(engine->programScene() == sceneA, "With the wait cancelled, nothing goes on air after the transition");
        // Presets carry the Program scene.
        controller->setTakeMode(false);
        engine->setLabProgram(true);
        engine->setProgramScene(sceneA);
        controller->savePreset(QStringLiteral("Con Program"));
        const auto *saved = controller->model().preset(QStringLiteral("Con Program"));
        check(saved && saved->program.sourceUuid == sceneA, "A preset saves the Program scene");
        engine->setProgramScene(sceneB);
        controller->recallPreset(QStringLiteral("Con Program"));
        check(engine->programScene() == sceneA, "Recalling it in Direct puts the scene back on Program");
        controller->deletePreset(QStringLiteral("Con Program"));
        controller->saveMappings();
        {
          QFile stored(mappingStore.filePath("mappings.json"));
          const bool opened = stored.open(QIODevice::ReadOnly);
          check(opened && QJsonDocument::fromJson(stored.readAll()).object().value("programColumn").toBool(), "The column is stored with the mappings");
        }
        controller->setProgramColumn(false);
        settle();
        bool gone = true;
        for (int c = 1; c < table->columnCount(); ++c)
          gone = gone && table->horizontalHeaderItem(c)->text() != QStringLiteral("PGM");
        check(gone, "Turned off, the column goes");
        engine->setLabProgram(false);
        controller->setTakeMode(true);
        controller->route(id, blue);
        controller->take();
        settle();
      }
      }
      if (runs("transitions")) {
      // The user's own transition, as OBS lists it: the outputs' copies follow its settings.
      if (obs_source_get_display_name("swipe_transition")) {
        obs_data_t *initial = obs_data_create();
        obs_data_set_string(initial, "direction", "left");
        obs_source_t *swipe = obs_source_create_private("swipe_transition", "Lab swipe", initial);
        obs_data_release(initial);
        engine->setUserTransitions({swipe});
        controller->setTransition(QStringLiteral("Lab swipe"), 300);
        const auto copySetting = [&](const char *key) {
          obs_data_t *settings = obsChannel(tk).transition ? obs_source_get_settings(obsChannel(tk).transition) : nullptr;
          const std::string value = settings ? obs_data_get_string(settings, key) : "";
          obs_data_release(settings);
          return value;
        };
        check(obsChannel(tk).transition && obsChannel(tk).transition != swipe &&
          std::string(obs_source_get_id(obsChannel(tk).transition)) == "swipe_transition" && copySetting("direction") == "left",
          "The output's transition is a private copy of the user's, with its settings");
        obs_data_t *edit = obs_data_create();
        obs_data_set_string(edit, "direction", "right");
        obs_source_update(swipe, edit);
        obs_data_release(edit);
        waitMs(200);
        check(copySetting("direction") == "right", "A setting changed in OBS reaches the copy at once, without a new TAKE");
        controller->setTransition(QStringLiteral("Lab swipe"), 1500); // Only the duration: same copies.
        controller->route(id, red);
        controller->take();
        waitMs(100);
        obs_data_t *during = obs_data_create();
        obs_data_set_string(during, "direction", "up");
        obs_source_update(swipe, during);
        obs_data_release(during);
        waitMs(400);
        check(copySetting("direction") == "up" && tk->taking && obs_transition_get_time(obsChannel(tk).transition) < 1.0f,
          "A change during a TAKE applies to it, while it runs");
        waitMs(1400);
        check(!tk->taking && tk->assignment.sourceUuid == red && activeOf(obsChannel(tk).transition) == sources[2],
          "That TAKE still ends on the new source");
        obs_data_t *empty = obs_data_create();
        obs_source_reset_settings(swipe, empty); // As the Defaults button does.
        obs_data_release(empty);
        waitMs(200);
        obs_data_t *copySettings = obs_source_get_settings(obsChannel(tk).transition);
        check(!obs_data_has_user_value(copySettings, "direction"), "A setting reset to default in OBS is reset in the copy too");
        obs_data_release(copySettings);
        obs_source_t *copyBefore = obsChannel(tk).transition;
        obs_source_set_name(swipe, "Lab swipe renamed");
        waitMs(100);
        check(controller->transitionName() == QStringLiteral("Lab swipe renamed") && obsChannel(tk).transition == copyBefore,
          "Renaming the transition in OBS keeps it chosen, and the outputs keep their copies");
        auto *transitionList = dock->findChild<QComboBox *>(QStringLiteral("transitions"));
        check(transitionList->currentText() == QStringLiteral("Lab swipe renamed"), "The panel shows the new name");
        check(transitionList->itemData(0).toString().isEmpty() && transitionList->itemText(0) == QStringLiteral("Follow Program") &&
          transitionList->findData(QStringLiteral("Lab swipe renamed")) > 0, "The list offers Follow Program first, then OBS's transitions");
        // Follow Program: the transition chosen in OBS, followed when it changes there.
        engine->setLabCurrentTransition(QStringLiteral("Lab swipe renamed"));
        controller->setTransition(QString());
        check(controller->effectiveTransition() == QStringLiteral("Lab swipe renamed") && obsChannel(tk).transition &&
          std::string(obs_source_get_id(obsChannel(tk).transition)) == "swipe_transition" && transitionList->currentIndex() == 0,
          "Follow Program uses the transition chosen in OBS");
        engine->setLabCurrentTransition(QString());
        controller->hostTransitionChanged();
        check(obsChannel(tk).transition && std::string(obs_source_get_id(obsChannel(tk).transition)) == "fade_transition",
          "When OBS's choice changes, the outputs follow it");
        controller->setTransition(QStringLiteral("Lab swipe renamed"));
        engine->setLabCurrentTransition(QStringLiteral("Lab swipe renamed"));
        controller->hostTransitionChanged();
        check(controller->transitionName() == QStringLiteral("Lab swipe renamed") && transitionList->currentIndex() > 0,
          "A transition of EasyMatrix's own stays chosen whatever Program's is");
        engine->setLabCurrentTransition(QString());
        engine->setUserTransitions({});
        controller->hostTransitionChanged();
        check(obsChannel(tk).transition && std::string(obs_source_get_id(obsChannel(tk).transition)) == "fade_transition" &&
          transitionList->currentIndex() == 0, "A transition deleted in OBS falls back to Follow Program");
        controller->setTransition(QStringLiteral("Dissolvenza"), 300);
        obs_source_release(swipe);
        waitMs(100);
        check(obsChannel(tk).transition && std::string(obs_source_get_id(obsChannel(tk).transition)) == "fade_transition",
          "The laboratory's own transitions come back");
      }
      }
      // Loading a preset to edit it off air, from direct mode.
      controller->setTakeMode(false);
      controller->route(id, red);
      auto *presetCombo = dock->findChildren<QComboBox *>().value(0);
      for (auto *combo : dock->findChildren<QComboBox *>())
        if (combo->findText(QStringLiteral("Preparato blu")) >= 0)
          presetCombo = combo;
      presetCombo->setCurrentText(QStringLiteral("Preparato blu"));
      dock->findChild<QPushButton *>(QStringLiteral("loadPreview"))->click();
      check(controller->takeMode() && tk->pending && tk->assignment.sourceUuid == red && isSelectedPreview(tk, blue),
        "Carica in Preview loads a preset without putting it on air");
      controller->discardPending();
      controller->setTakeMode(false);
      controller->route(id, blue);
      controller->setTakeMode(true);
      waitMs(400);
      const auto savedTake = matrix::Configuration::fromJson(controller->configuration().toJson());
      check(savedTake.takeMode && savedTake.transition == QStringLiteral("Dissolvenza") && savedTake.transitionDuration == 300,
        "Preview/TAKE, transition and duration are saved with the collection");
      controller->route(id, red);
      controller->setTakeMode(false);
      check(!obsChannel(tk).transition && !tk->pending && std::atomic_load(&obsChannel(tk).bus->frame)->source == sources[0],
        "Turning PVW off drops what was prepared and the transitions");
      // Diretta with the TAKE's transition, a fade here: the click goes on air at once, through it.
      controller->route(id, red);
      waitMs(100);
      check(obsChannel(tk).transition && tk->taking && sideOf(obsChannel(tk).transition, OBS_TRANSITION_SOURCE_B) == sources[2],
        "In Diretta a click goes on air at once with the TAKE's transition");
      waitMs(500);
      check(!tk->taking && !obsChannel(tk).transition && std::atomic_load(&obsChannel(tk).bus->frame)->source == sources[2],
        "When the click's transition ends the output shows its route directly again");
      controller->setTransition(QStringLiteral("Taglio"));
      controller->route(id, blue);
      check(!obsChannel(tk).transition && std::atomic_load(&obsChannel(tk).bus->frame)->source == sources[0],
        "With a cut chosen, a click in Diretta shows the new route straight away");
      controller->setTransition(QStringLiteral("Dissolvenza"));
      controller->route(id, red);
      waitMs(500);
      if (runs("multiview")) {
      // Multiview: one surface for all tiles, in a window or full screen.
      controller->setTakeMode(true);
      controller->route(id, blue);
      controller->stop(id);
      settle();
      check(!obs_source_showing(sources[0]), "A prepared source is not held while no multiview is open");
      controller->openMultiview();
      settle();
      matrix::Multiview *view = nullptr;
      for (auto *w : QApplication::topLevelWidgets())
        if (auto *candidate = qobject_cast<matrix::Multiview *>(w))
          if (candidate->isVisible())
            view = candidate;
      check(controller->multiviewOpen() && view && view->hasDisplay() && !view->isFullScreen(), "The multiview opens in a window with a surface");
      check(dock->findChild<QPushButton *>(QStringLiteral("multiview"))->isChecked(), "The panel shows that the multiview is open");
      {
        // Scoped: a copy kept here would hold the source for the rest of the test.
        const auto preview = std::atomic_load(&obsChannel(tk).previewBus->frame);
        check(preview && preview->live && preview->source == sources[0] && obs_source_showing(sources[0]),
          "The multiview shows the prepared source");
      }
      const int tilesBefore = renderedFrames;
      waitMs(500);
      check(renderedFrames > tilesBefore, "The multiview draws its tiles");
#ifdef _WIN32
      check(obs_source_get_display_name("text_gdiplus_v3") || obs_source_get_display_name("text_gdiplus_v2"),
#else
      check(obs_source_get_display_name("text_ft2_source_v2") || obs_source_get_display_name("text_ft2_source"),
#endif
        "Text sources for the tile names are available");
      controller->start(id);
      settle();
      check(tk->projector, "An output can run while the multiview is in a window");
      controller->closeMultiview();
      settle();
      check(!controller->multiviewOpen() && !std::atomic_load(&obsChannel(tk).previewBus->frame)->live && !obs_source_showing(sources[0]),
        "Closing the multiview releases the preview sources");
      controller->openMultiview(id);
      settle();
      check(!controller->multiviewOpen(), "No full-screen multiview on a screen with a running output");
      controller->stop(id);
      settle();
      controller->openMultiview(id);
      settle();
      check(controller->multiviewOpen() && controller->multiviewScreen() == id, "The multiview opens full screen on a free screen");
      controller->start(id);
      check(!tk->projector, "An output cannot start on the screen showing the multiview");
      QPointer<matrix::Multiview> fullView;
      for (auto *w : QApplication::topLevelWidgets())
        if (auto *candidate = qobject_cast<matrix::Multiview *>(w))
          if (candidate->isVisible())
            fullView = candidate;
      QKeyEvent escapeView(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
      if (fullView)
        QCoreApplication::sendEvent(fullView.data(), &escapeView);
      settle();
      check(!controller->multiviewOpen(), "Esc closes the multiview");
      settle();
      // Deletion waits for the main event loop, which this nested test never returns to.
      check(fullView.isNull() || !fullView->hasDisplay(), "A closed multiview gives up its GPU surface");
      }
      // A collection change releases transitions and prepared sources.
      controller->start(id);
      settle();
      controller->route(id, red);
      controller->openMultiview();
      settle();
      matrix::handleFrontendEvent(*controller, OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP);
      check(!obsChannel(tk).transition && !tk->pending && !obs_source_showing(sources[0]) && !obs_source_showing(sources[2]),
        "CLEANUP releases the transitions and the prepared sources");
      controller->closeMultiview();
      controller->setTakeMode(false);
      controller->stop(id);
      QTimer::singleShot(250, &app, &QApplication::quit);
    });
  } else if (benchmarkSeconds) {
    // Stable, repeatable rendering load plus periodic routing, mapping and TAKE changes.
    // All output windows and configurations belong to this temporary laboratory.
    auto *cpu = os_cpu_usage_info_start();
    auto *timer = new QTimer(&window);
    timer->setInterval(1000);
    auto *elapsed = new QElapsedTimer;
    elapsed->start();
    controller->setTakeMode(true);
    controller->setTransition(QStringLiteral("Dissolvenza"), 200);
    controller->setOutputsExpanded(true);
    for (auto *o : controller->outputs()) {
      if (!matrix::isWindowOutput(o->assignment.displayId))
        continue;
      matrix::OutputMapping mapping;
      mapping.windowSize = QSize(1920, 1080);
      controller->setOutputMapping(o->assignment.displayId, mapping);
      controller->start(o->assignment.displayId);
    }
    QObject::connect(timer, &QTimer::timeout, &window, [&, cpu, elapsed, timer] {
      const int seconds = int(elapsed->elapsed() / 1000);
      for (auto *o : controller->outputs()) {
        if (!matrix::isWindowOutput(o->assignment.displayId))
          continue;
        controller->route(o->assignment.displayId, QString::fromUtf8(obs_source_get_uuid(sources[seconds % 3])));
        auto mapping = o->mapping;
        mapping.fit = seconds % 2 ? QStringLiteral("fit") : QStringLiteral("fill");
        controller->setOutputMapping(o->assignment.displayId, mapping);
      }
      controller->take();
      const QJsonObject stats{{"seconds", seconds}, {"cpuPercent", os_cpu_usage_info_query(cpu)},
        {"residentMiB", double(os_get_proc_resident_size()) / (1024 * 1024)}, {"fps", obs_get_active_fps()},
        {"renderMs", double(obs_get_average_frame_time_ns()) / 1e6}, {"laggedFrames", int(obs_get_lagged_frames())},
        {"patternDraws", renderedFrames.load()}};
      std::cout << "BENCH " << QJsonDocument(stats).toJson(QJsonDocument::Compact).constData() << std::endl;
      if (seconds >= benchmarkSeconds) {
        timer->stop();
        os_cpu_usage_info_destroy(cpu);
        delete elapsed;
        app.quit();
      }
    });
    timer->start();
    const int screenshot = app.arguments().indexOf("--screenshot");
    if (screenshot >= 0) {
      const QString path = app.arguments().value(screenshot + 1);
      QTimer::singleShot(3500, &window, [&, path] { window.grab().save(path); });
    }
  } else if (!controller->outputs().empty()) {
    controller->route(controller->outputs()[0]->assignment.displayId,
                      QString::fromUtf8(obs_source_get_uuid(obs_scene_get_source(scene))));
    // --multiview: Preview/TAKE with something prepared, to look at the multiviewer.
    if (app.arguments().contains("--multiview")) {
      controller->setTakeMode(true);
      for (const auto &o : controller->outputs())
        if (matrix::isWindowOutput(o->assignment.displayId))
          controller->start(o->assignment.displayId);
      int n = 0;
      for (const auto &o : controller->outputs()) {
        controller->route(o->assignment.displayId, QString::fromUtf8(obs_source_get_uuid(sources[n % 3])));
        ++n;
      }
      controller->take();
      controller->route(controller->outputs().back()->assignment.displayId, QString::fromUtf8(obs_source_get_uuid(sources[2])));
      controller->openMultiview();
      controller->setOutputsExpanded(true);
    }
  }
  const int result = app.exec();
  controller->shutdown();
  delete dock;
  delete controller;
  obs_source_remove(obs_scene_get_source(scene));
  obs_scene_release(scene);
  obs_source_remove(obs_scene_get_source(redScene));
  obs_scene_release(redScene);
  for (auto *source : sources) {
    obs_source_remove(source);
    obs_source_release(source);
  }
  obs_wait_for_destroy_queue();
  obs_shutdown();
  // As OBS reports it on exit. Compare with an idle run: libobs itself leaves a few.
  std::cout << "Allocations left after shutdown: " << bnum_allocs() << std::endl;
  return failures ? 1 : result;
}
