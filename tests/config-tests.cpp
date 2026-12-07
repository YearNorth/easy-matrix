// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#include "matrix-config.hpp"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <cmath>
#include <iostream>
#include <stdexcept>

static int checks = 0;
static void require(bool condition, const char *message)
{
  ++checks;
  if (!condition)
    throw std::runtime_error(message);
}
int main(int argc, char **argv)
{
  QCoreApplication app(argc, argv);
  using namespace matrix;
  try {
    Assignment a{"display-A", "Proiettore à", "uuid-A", "Scena uno", false};
    Assignment b{"display-B", "Display B", "uuid-A", "Scena uno", true};
    Configuration config{{a, b}, {{"Show principale", {a, b}}}};
    const auto loaded = Configuration::fromJson(QJsonDocument::fromJson(
      QJsonDocument(config.toJson()).toJson()).object());
    require(loaded.routes.size() == 2, "All outputs survive serialization");
    require(loaded.routes[0].displayName == a.displayName, "UTF-8 display names survive");
    require(loaded.routes[0].sourceUuid == loaded.routes[1].sourceUuid, "Fan-out survives serialization");
    require(loaded.routes[1].black, "Per-output black state survives");
    require(loaded.presets.size() == 1 && loaded.presets[0].routes.size() == 2, "Preset routes survive");
    require(loaded.toJson() == config.toJson(), "Configuration round-trip is lossless");
    require(isSelected(a, "uuid-A") && !isSelected(a, ""), "Exactly the assigned crosspoint is selected");
    a.black = true;
    require(isSelected(a, "") && !isSelected(a, "uuid-A"), "Black overrides source crosspoint");
    require(a.sourceUuid == "uuid-A", "Black retains the assignment");
    a.black = false;
    require(isSelected(a, "uuid-A"), "Unblack restores the assignment");
    selectSource(a, "uuid-B", "Camera B");
    require(a.sourceUuid == "uuid-B" && !a.black, "Routing replaces input and exits per-output black");
    selectSource(a, "uuid-B", "Camera B");
    require(a.sourceUuid == "uuid-B", "Repeated crosspoint click is idempotent");
    require(b.sourceUuid == "uuid-A" && b.black, "Routing one output leaves other outputs independent");
    require(isSelected(Assignment{}, ""), "Unassigned output is black");
    require(Configuration::fromJson({}).routes.isEmpty(), "Empty configuration is safe");
    require(Configuration::fromJson({{"version", 999}, {"routes", config.toJson()["routes"]}}).routes.isEmpty(),
      "Unsupported schema is rejected");
    const QString plainId = QString::fromLatin1(QCryptographicHash::hash(QByteArray("dell"), QCryptographicHash::Sha256).toHex());
    const auto single = assignScreens({{"dell", 100, 0}, {"lg", 0, 0}});
    require(single[0].id == plainId && single[0].total == 1 && single[1].total == 1, "A unique screen keeps its existing id");
    const auto twins = assignScreens({{"dell", 1920, 0}, {"dell", 0, 0}, {"lg", 3840, 0}});
    require(twins[0].id != twins[1].id && twins[0].total == 2, "Identical screens get different ids");
    require(twins[1].id == plainId && twins[1].position == 0 && twins[0].position == 1, "Identical screens are numbered from the left");
    const auto reordered = assignScreens({{"dell", 0, 0}, {"dell", 1920, 0}});
    require(reordered[0].id == twins[1].id && reordered[1].id == twins[0].id, "Ids do not depend on the system's screen order");
    const auto twoTwins = assignScreens({{"dell", 0, 0}, {"dell", 1920, 0}});
    const auto leftGone = assignScreens({{"dell", 1920, 0, 1}});
    require(leftGone[0].id == twoTwins[1].id && leftGone[0].position == 1, "Unplugging a twin leaves the other's output alone");
    const auto leftBack = assignScreens({{"dell", 1920, 0, 1}, {"dell", 0, 0}});
    require(leftBack[0].id == twoTwins[1].id && leftBack[1].id == twoTwins[0].id, "A returning twin takes the free output");
    const auto swapped = assignScreens({{"dell", 1920, 0, 0}, {"dell", 0, 0, 1}});
    require(swapped[0].id == twoTwins[0].id && swapped[1].id == twoTwins[1].id, "Moving connected twins does not swap their outputs");
    const auto corrupt = assignScreens({{"dell", 0, 0, 0}, {"dell", 1920, 0, 0}});
    require(corrupt[0].id != corrupt[1].id, "Two screens never share an output");
    const auto stacked = assignScreens({{"dell", 0, 1080}, {"dell", 0, 0}});
    require(stacked[1].position == 0, "Identical screens in a column are numbered from the top");
    Configuration view;
    view.viewMode = "preset";
    view.presetLayout = "grid";
    view.outputsExpanded = true;
    const auto viewLoaded = Configuration::fromJson(view.toJson());
    require(viewLoaded.viewMode == "preset" && viewLoaded.presetLayout == "grid" && viewLoaded.outputsExpanded, "View choices survive");
    require(Configuration::fromJson({{"version", 1}, {"viewMode", "x"}}).viewMode == "matrix", "Unknown view mode falls back to the matrix");
    const auto near = [](double a, double b) { return std::abs(a - b) < 0.001; };
    OutputMapping m;
    auto v = computeView(m, 1920, 1080, 3840, 2160);
    require(v.valid && v.x == 0 && v.y == 0 && v.width == 3840 && v.height == 2160 && near(v.right, 1920), "Default mapping fills an output of the same shape");
    v = computeView(m, 1920, 1080, 1000, 1000);
    require(v.width == 1000 && v.height == 563 && v.x == 0 && v.y == 218, "Default mapping keeps proportions, centred with black bars");
    m.area = QRect(100, 50, 960, 540);
    v = computeView(m, 1920, 1080, 1920, 1080);
    require(v.x == 100 && v.y == 50 && v.width == 960 && v.height == 540, "Active area places the image inside the output");
    m.area = QRect(1800, 1000, 500, 500);
    v = computeView(m, 1920, 1080, 1920, 1080);
    require(v.valid && v.x + v.width <= 1920 && v.y + v.height <= 1080, "Active area is clipped to the output");
    m.area = QRect(5000, 0, 100, 100);
    require(!computeView(m, 1920, 1080, 1920, 1080).valid, "An active area outside the output shows nothing");
    m = OutputMapping();
    m.crop = QRect(1920, 0, 1920, 1080);
    v = computeView(m, 3840, 1080, 1920, 1080);
    require(near(v.left, 1920) && near(v.right, 3840) && v.width == 1920 && v.height == 1080, "Crop sends one half of a wide canvas to this output");
    m.crop = QRect(3000, 0, 5000, 1080);
    v = computeView(m, 3840, 1080, 840, 1080);
    require(near(v.left, 3000) && near(v.right, 3840), "Crop is clipped to the source");
    m.crop = QRect(9000, 0, 100, 100);
    require(!computeView(m, 3840, 1080, 1920, 1080).valid, "A crop outside the source shows nothing");
    m = OutputMapping();
    m.fit = "stretch";
    v = computeView(m, 1920, 1080, 1000, 1000);
    require(v.width == 1000 && v.height == 1000 && near(v.right, 1920) && near(v.bottom, 1080), "Stretch fills the output, ignoring proportions");
    m.fit = "fill";
    v = computeView(m, 1920, 1080, 1000, 1000);
    require(v.width == 1000 && v.height == 1000 && near(v.left, 420) && near(v.right, 1500) && near(v.top, 0), "Fill covers the output, cropping the centre of the source");
    m.fit = "native";
    v = computeView(m, 1920, 1080, 800, 600);
    require(v.x == 0 && v.y == 0 && v.width == 800 && v.height == 600 && near(v.right, 800) && near(v.bottom, 600), "1:1 maps each source pixel to one output pixel from the top left");
    v = computeView(m, 640, 360, 1920, 1080);
    require(v.width == 640 && v.height == 360, "1:1 does not enlarge a smaller source");
    require(!computeView(OutputMapping(), 0, 0, 100, 100).valid && !computeView(OutputMapping(), 100, 100, 0, 0).valid, "Empty source or output shows nothing");
    require(OutputMapping().isDefault() && !OutputMapping().autoRestart, "A new mapping is the default, with no automatic reopening");
    OutputMapping reopening;
    reopening.displayId = "r";
    reopening.autoRestart = true;
    require(!reopening.isDefault() && mappingsFromJson(mappingsToJson({reopening}))[0].autoRestart, "Automatic reopening survives saving");
    OutputMapping named;
    named.displayId = "screen-a";
    named.label = QStringLiteral("LED centrale");
    require(!named.isDefault() && !named.sameAs(OutputMapping()) && mappingsFromJson(mappingsToJson({named}))[0].label == named.label,
      "An output label counts as a setting and survives saving");
    QJsonArray longLabel = mappingsToJson({named});
    auto entry = longLabel[0].toObject();
    entry["label"] = QString(200, QChar('x')) + QStringLiteral("  \n ");
    longLabel[0] = entry;
    require(mappingsFromJson(longLabel)[0].label.size() == maxLabelLength, "A stored label is trimmed to its maximum length");
    Configuration take;
    take.takeMode = true;
    take.transition = QStringLiteral("Dissolvenza");
    take.transitionDuration = 99999;
    const auto takeBack = Configuration::fromJson(take.toJson());
    require(takeBack.takeMode && takeBack.transition == take.transition && takeBack.transitionDuration == maxTransitionMs,
      "Preview/TAKE settings survive saving, with the duration kept in range");
    require(!config.toJson().contains("mappings"), "Mappings are no longer written into the collection");
    OutputMapping led;
    led.displayId = "display-A";
    led.fit = "native";
    led.area = QRect(0, 0, 1536, 864);
    led.crop = QRect(0, 0, 1920, 1080);
    led.windowSize = QSize(1280, 720);
    const QJsonObject legacyConfig{{"version", 1}, {"mappings", mappingsToJson({led})}};
    const auto mappedLoaded = Configuration::fromJson(legacyConfig);
    require(mappingsFromJson(mappingsToJson({led})).size() == 1, "Mappings survive the plugin's own file");
    require(mappedLoaded.mappings.size() == 1 && mappedLoaded.mappings[0].sameAs(led) && mappedLoaded.mappings[0].displayId == "display-A", "Mappings from older collections are still read");
    auto badMapping = legacyConfig;
    badMapping["mappings"] = QJsonArray{QJsonObject{{"displayId", "x"}, {"fit", "nope"}, {"area", QJsonArray{-5, 0, 10, 10}}, {"crop", "bad"}}, 7};
    const auto badLoaded = Configuration::fromJson(badMapping);
    require(badLoaded.mappings.size() == 1 && badLoaded.mappings[0].isDefault(), "Invalid mapping values fall back to the default");
    OutputMapping tooBig;
    tooBig.displayId = "w";
    tooBig.windowSize = QSize(16385, 400);
    require(mappingsFromJson(mappingsToJson({tooBig}))[0].windowSize.isEmpty(), "A window beyond the GPU limit is refused when read");
    tooBig.windowSize = QSize(16384, 400);
    require(mappingsFromJson(mappingsToJson({tooBig}))[0].windowSize == QSize(16384, 400), "A window at the GPU limit is accepted");
    const auto hugeRect = mappingsFromJson(QJsonArray{QJsonObject{{"displayId", "h"}, {"area", QJsonArray{2147483647, 0, 2147483647, 10}}}});
    require(hugeRect.size() == 1 && hugeRect[0].area.isEmpty(), "Absurd rectangles are refused before any arithmetic");
    Assignment followed{"display-C", "C", "", "", false};
    selectSource(followed, programRoute(), "Follow Program");
    require(isSelected(followed, programRoute()) && !isSelected(followed, "uuid-A"), "Follow Program is an ordinary crosspoint");
    require(isWindowOutput("window:1") && !isWindowOutput(plainId), "Floating outputs are recognised by id");
    auto malformed = config.toJson();
    auto routes = malformed["routes"].toArray();
    routes.append(routes[0]);
    routes.append(QJsonObject{{"displayId", ""}});
    routes.append("invalid");
    malformed["routes"] = routes;
    require(Configuration::fromJson(malformed).routes.size() == 2, "Malformed and duplicate display IDs are ignored");
    malformed["presets"] = QJsonArray{
      QJsonObject{{"name", " Show "}, {"routes", routes}},
      QJsonObject{{"name", "Show"}}, QJsonObject{{"name", " "}}, 42};
    const auto sanitized = Configuration::fromJson(malformed);
    require(sanitized.presets.size() == 1 && sanitized.presets[0].name == "Show", "Preset names are trimmed and deduplicated");
    require(sanitized.presets[0].routes.size() == 2, "Preset routes are sanitized too");

    // What a collection holds, and what the plugin writes back.
    Configuration read;
    const QByteArray v1 = QJsonDocument(config.toJson()).toJson(QJsonDocument::Compact);
    const QByteArray future = R"({"version":2,"routes":[],"layers":["new"]})";
    const QByteArray broken = R"({"version":1,"routes":)";
    require(readConfiguration({}, read) == ConfigStatus::Missing && readConfiguration("  ", read) == ConfigStatus::Missing,
            "An empty text is a new collection");
    require(readConfiguration(v1, read) == ConfigStatus::Loaded && read.toJson() == config.toJson(), "Version 1 loads");
    require(readConfiguration(future, read) == ConfigStatus::Unsupported && read.routes.isEmpty(), "A newer version is recognised");
    require(readConfiguration(broken, read) == ConfigStatus::Malformed, "Broken JSON is recognised");
    require(readConfiguration(R"({"version":1,"routes":"broken"})", read) == ConfigStatus::Malformed &&
            readConfiguration(R"({"version":1,"presets":{}})", read) == ConfigStatus::Malformed,
            "Incorrect routing containers are preserved as malformed configurations");
    require(readConfiguration(R"({"version":1.5})", read) == ConfigStatus::Unsupported &&
            readConfiguration(R"({"version":0.5})", read) == ConfigStatus::Malformed,
            "Fractional schema versions cannot be silently read as version 1");
    require(readConfiguration("[1,2]", read) == ConfigStatus::Malformed && readConfiguration(R"({"routes":[]})", read) == ConfigStatus::Malformed,
            "JSON that is not a configuration is recognised");

    CollectionStore store;
    store.load(v1, {});
    auto texts = store.save(config);
    require(texts.saved == v1 && texts.preserved.isEmpty(), "A readable configuration is saved as usual");
    const Configuration nothing;
    store.load(future, {});
    texts = store.save(nothing);
    require(texts.saved == future && texts.preserved.isEmpty(), "A newer configuration goes back unchanged while nothing changes");
    store.markChanged();
    texts = store.save(config);
    require(texts.saved == v1 && texts.preserved == future, "After a change the newer configuration is kept aside");
    store.load(broken, {});
    texts = store.save(nothing);
    require(texts.saved == broken, "A broken configuration goes back unchanged while nothing changes");
    store.markChanged();
    require(store.save(config).preserved == broken, "After a change the broken one is kept aside");
    store.load(v1, future);
    require(store.save(config).preserved == future, "What was kept aside stays kept at the next load and save");
    store.load({}, {});
    texts = store.save(config);
    require(store.status() == ConfigStatus::Missing && texts.saved == v1 && texts.preserved.isEmpty(),
            "A new collection saves the current configuration");

    {
      // Shared canvas: two 1920x1080 outputs side by side, one 1920x1080 picture.
      Canvas wall;
      wall.id = "canvas:1";
      wall.name = "LED";
      wall.members = {{"screen:A", QRect(0, 0, 1920, 1080), QRect()}, {"screen:B", QRect(1920, 0, 1920, 1080), QRect()}};
      require(wall.bounds() == QRect(0, 0, 3840, 1080), "The canvas is the rectangle around its members");
      const auto a = wall.placement("screen:A");
      const auto b = wall.placement("screen:B");
      require(a.active() && a.canvas == QSize(3840, 1080) && b.rect == QRect(1920, 0, 1920, 1080) && !wall.placement("other").active(),
              "Each member knows its place in the canvas");
      // Fit: the 16:9 picture is 1920 wide in the middle of a 3840 canvas, half on each output.
      auto va = computeCanvasView(a, 1920, 1080, 1920, 1080);
      auto vb = computeCanvasView(b, 1920, 1080, 1920, 1080);
      require(va.valid && va.x == 960 && va.width == 960 && va.left == 0 && va.right == 960 && va.top == 0 && va.bottom == 1080,
              "Fit: the left output shows the left half of the picture on its right half");
      require(vb.valid && vb.x == 0 && vb.width == 960 && vb.left == 960 && vb.right == 1920, "Fit: the right output continues exactly where the left one stops");
      // Stretch: each output shows half of the picture, full height.
      wall.fit = "stretch";
      va = computeCanvasView(wall.placement("screen:A"), 1920, 1080, 1920, 1080);
      vb = computeCanvasView(wall.placement("screen:B"), 1920, 1080, 1920, 1080);
      require(va.x == 0 && va.width == 1920 && va.left == 0 && va.right == 960 && vb.left == 960 && vb.right == 1920,
              "Stretch: half of the picture on each output, edge to edge");
      // Fill: the picture covers the 3840x1080 canvas, top and bottom cut.
      wall.fit = "fill";
      va = computeCanvasView(wall.placement("screen:A"), 1920, 1080, 1920, 1080);
      require(va.x == 0 && va.width == 1920 && va.height == 1080 && va.left == 0 && va.right == 960 &&
              std::abs(va.top - 270) < 1e-9 && std::abs(va.bottom - 810) < 1e-9, "Fill: the middle band of the picture over the whole wall");
      // A LED processor input smaller than its canvas place, and an odd split: still no seam.
      Canvas odd;
      odd.id = "canvas:2";
      odd.name = "Odd";
      odd.fit = "stretch";
      odd.members = {{"L", QRect(0, 0, 1000, 600)}, {"R", QRect(1000, 0, 777, 600)}};
      const auto l = computeCanvasView(odd.placement("L"), 1777, 1000, 1280, 768);
      const auto r = computeCanvasView(odd.placement("R"), 1777, 1000, 1024, 768);
      require(l.valid && r.valid && l.width == 1280 && r.width == 1024 && std::abs(l.right - r.left) < 1e-9 && std::abs(l.right - 1000) < 1e-9,
              "Outputs of another size than their place still meet on the same source column");
      // Not covered at all: nothing to draw, never an invalid rectangle.
      Canvas tall;
      tall.id = "canvas:3";
      tall.name = "Tall";
      tall.members = {{"T", QRect(0, 0, 1000, 100)}, {"U", QRect(0, 100, 1000, 4000)}};
      require(!computeCanvasView(tall.placement("T"), 1920, 1080, 1920, 1080).valid, "A member outside the fitted picture shows black");
      // Storage: round trip, and every kind of damage left out.
      const auto json = canvasesToJson({wall, odd});
      const auto back = canvasesFromJson(json);
      require(back.size() == 2 && back[0].members.size() == 2 && back[0].members[1].rect == wall.members[1].rect &&
              back[0].fit == "fill" && back[1].name == "Odd" && canvasesToJson(back) == json, "Canvases survive the file");
      auto broken = json;
      auto second = broken[1].toObject();
      second["members"] = QJsonArray{QJsonObject{{"displayId", "screen:A"}, {"rect", QJsonArray{0, 0, 10, 10}}},
                                     QJsonObject{{"displayId", "Z"}, {"rect", QJsonArray{0, 0, -5, 10}}},
                                     QJsonObject{{"displayId", "Y"}, {"rect", QJsonArray{1 << 30, 0, 10, 10}}}};
      broken[1] = second;
      broken.append(QJsonObject{{"id", "canvas:1"}, {"name", "Same id"}, {"members", QJsonArray{QJsonObject{{"displayId", "Q"}, {"rect", QJsonArray{0, 0, 10, 10}}}}}});
      broken.append(QJsonObject{{"id", "canvas:9"}, {"name", ""}, {"members", QJsonArray{QJsonObject{{"displayId", "P"}, {"rect", QJsonArray{0, 0, 10, 10}}}}}});
      const auto cleaned = canvasesFromJson(broken);
      require(cleaned.size() == 1 && cleaned[0].id == "canvas:1", "An output in two canvases, bad sizes, a repeated id or no name are left out");
      // The active area: saved only when set, and where the member's part goes on its output.
      auto led = wall;
      led.members[1].area = QRect(0, 0, 1728, 972);
      const auto withArea = canvasesFromJson(canvasesToJson({led}));
      require(withArea.size() == 1 && withArea[0].members[1].area == QRect(0, 0, 1728, 972) && withArea[0].members[0].area.isEmpty() &&
              !QJsonDocument(canvasesToJson({wall})).toJson().contains("area"), "A member's active area is stored, only when set");
      const auto inArea = computeCanvasView(led.placement("screen:B"), 1920, 1080, 1920, 1080);
      const auto whole = computeCanvasView(wall.placement("screen:B"), 1920, 1080, 1920, 1080);
      require(inArea.valid && inArea.x == 0 && inArea.y == 0 && inArea.width == 1728 && inArea.height == 972 &&
              std::abs(inArea.left - whole.left) < 1e-6 && std::abs(inArea.right - whole.right) < 1e-6,
              "An active area takes the same part of the picture into fewer pixels of the output");
    }
    {
      // A preset's title and timer (plan, 5.6): ticked or not, stored only when ticked, by id.
      Configuration show;
      Preset intervento{QStringLiteral("Intervento 1"), {}, {}};
      intervento.title = {QStringLiteral("row-7"), QStringLiteral("Luca Verdi")};
      Preset plain{QStringLiteral("Pausa"), {}, {}};
      show.presets = {intervento, plain};
      const auto json = QJsonDocument(show.toJson()).toJson();
      const auto back = Configuration::fromJson(QJsonDocument::fromJson(json).object());
      require(back.presets.size() == 2 && back.presets[0].title == intervento.title && !back.presets[0].timer.isSet() &&
              !back.presets[1].title.isSet() && !back.presets[1].timer.isSet(),
              "A preset keeps its ticked title by id; nothing ticked by default");
      require(!QJsonDocument(Configuration{{}, {plain}}.toJson()).toJson().contains("\"title\""),
              "A preset with nothing ticked saves as before");
      // As the first build saved them: "show" with an id reads as ticked, "clear" as nothing.
      QJsonObject older = show.toJson();
      QJsonArray list = older.value("presets").toArray();
      QJsonObject first = list[0].toObject();
      first.insert("title", QJsonObject{{"action", "show"}, {"id", "row-9"}, {"name", "Anna Neri"}});
      first.insert("timer", QJsonObject{{"action", "clear"}});
      list[0] = first;
      older.insert("presets", list);
      const auto read = Configuration::fromJson(older).presets[0];
      require(read.title.id == QStringLiteral("row-9") && read.title.name == QStringLiteral("Anna Neri") && !read.timer.isSet(),
              "The first build's presets read: a title shown stays ticked, a take-off is nothing ticked");
      // CuePlayer's cue: kept as the title and the timer, under "cue", by id.
      Preset withCue{QStringLiteral("Apertura"), {}, {}};
      withCue.cue = {QStringLiteral("cue-1"), QStringLiteral("1 Sigla")};
      const auto cueJson = QJsonDocument(Configuration{{}, {withCue, plain}}.toJson()).toJson();
      const auto cueBack = Configuration::fromJson(QJsonDocument::fromJson(cueJson).object());
      require(cueBack.presets.size() == 2 && cueBack.presets[0].cue == withCue.cue && !cueBack.presets[1].cue.isSet() &&
                cueJson.count("\"cue\"") == 1 && cueBack.presets[0].content(SuiteContent::Cue) == withCue.cue,
              "A preset keeps its ticked cue by id, under \"cue\"; nothing ticked saves as before");
    }
    {
      // The plugins' states: QuickOverlay's and TimeManager's at the top, CuePlayer's in players[0],
      // with the cue's number before its name and its file missing said.
      const SuiteState cues = suiteStateFromJson(SuiteContent::Cue, R"({"api":1,"nowMs":1,"players":[{"id":"player","name":"CuePlayer",
        "ready":"c2","onAir":"c1","cues":[{"id":"c1","number":"1","name":"Sigla","kind":"media","durationMs":95000,"end":"stop","gainDb":0},
        {"id":"c2","number":"2","name":"Logo","kind":"image","end":"hold","gainDb":0,"missing":true},{"id":"","name":"no id"}]}]})");
      require(cues.present && cues.items.size() == 2 && cues.items[0].name == QStringLiteral("1 Sigla") && !cues.items[0].missing &&
                cues.items[1].missing && cues.ready == QStringLiteral("c2") && cues.onAir == QStringLiteral("c1") &&
                cues.usable(QStringLiteral("c1")) && !cues.usable(QStringLiteral("c2")) && !cues.usable(QStringLiteral("c9")),
              "CuePlayer's state: its cues by id, number and name, the ready and on air ones; a cue whose file is missing cannot go on air");
      require(!suiteStateFromJson(SuiteContent::Cue, R"({"api":0})").present && !suiteStateFromJson(SuiteContent::Cue, "").present,
              "CuePlayer not loaded: not present");
      for (const char *none : {R"({"api":1,"players":[]})", R"({"api":1})", R"({"api":1,"players":[5]})"}) {
        const SuiteState empty = suiteStateFromJson(SuiteContent::Cue, none);
        require(empty.present && empty.items.isEmpty() && empty.ready.isEmpty(), "CuePlayer without a Player: there, with no cues");
      }
      const SuiteState titles = suiteStateFromJson(SuiteContent::Title, R"({"api":1,"ready":"r1","onAir":"","items":[{"id":"r1","title":"Luca"}]})");
      require(titles.present && titles.usable(QStringLiteral("r1")) && titles.items[0].name == QStringLiteral("Luca") && !titles.items[0].missing,
              "QuickOverlay's state reads as before");
      require(suitePluginName(SuiteContent::Cue) == QStringLiteral("CuePlayer") && QByteArray(contentKey(SuiteContent::Cue)) == "cue" &&
                suiteContents.size() == 3, "Three kinds, each with its plugin and its key");
    }
    {
      // Edge blending: zones from the overlaps, saved only when on, and a curve whose two sides
      // add up to one in light.
      Canvas pair;
      pair.id = QStringLiteral("canvas:1");
      pair.name = QStringLiteral("Proiettori");
      pair.members = {{"p:1", QRect(0, 0, 1920, 1080)}, {"p:2", QRect(1620, 0, 1920, 1080)}};
      require(blendEdges(pair.members, 0) == QMargins(0, 0, 300, 0) && blendEdges(pair.members, 1) == QMargins(300, 0, 0, 0),
              "Side by side with 300 px of overlap: the left one fades on its right, the right one on its left");
      require(pair.placement("p:1").blend.isNull() && !QJsonDocument(canvasesToJson({pair})).toJson().contains("blend"),
              "Without blending on, no zones and nothing saved");
      pair.blend = true;
      pair.blendGamma = 1.8;
      const auto blended = canvasesFromJson(canvasesToJson({pair}));
      require(blended.size() == 1 && blended[0].blend && std::abs(blended[0].blendGamma - 1.8) < 1e-9 &&
              blended[0].placement("p:2").blend == QMargins(300, 0, 0, 0) && blended[0].placement("p:2").blendGamma == 1.8,
              "Blending and its gamma are saved, and reach each output's placement");
      QJsonArray odd = canvasesToJson({pair});
      auto oddCanvas = odd[0].toObject();
      oddCanvas.insert("blendGamma", 9.0);
      odd[0] = oddCanvas;
      require(std::abs(canvasesFromJson(odd)[0].blendGamma - 2.2) < 1e-9, "A gamma out of range goes back to 2.2");
      // Two by two: each fades only towards the ones beside it, not the corner one.
      const QVector<CanvasMember> grid{{"a", QRect(0, 0, 1000, 600)}, {"b", QRect(900, 0, 1000, 600)},
                                       {"c", QRect(0, 520, 1000, 600)}, {"d", QRect(900, 520, 1000, 600)}};
      require(blendEdges(grid, 0) == QMargins(0, 0, 100, 80) && blendEdges(grid, 3) == QMargins(100, 80, 0, 0) &&
              blendEdges(grid, 1) == QMargins(100, 0, 0, 80), "In a grid each output fades towards the ones beside it");
      require(blendEdges({{"a", QRect(0, 0, 1000, 600)}, {"b", QRect(1000, 0, 1000, 600)}}, 0).isNull(),
              "Outputs that only touch have nothing to blend");
      bool even = true;
      for (double t = 0.0; t <= 1.0; t += 0.05) {
        const double gamma = 2.2;
        const double light = std::pow(blendWeight(t, gamma), gamma) + std::pow(blendWeight(1.0 - t, gamma), gamma);
        even = even && std::abs(light - 1.0) < 1e-9;
      }
      require(even && blendWeight(0.0, 2.2) == 0.0 && blendWeight(1.0, 2.2) == 1.0,
              "Across a zone the two projectors' light adds up to one, from nothing at the outer edge");
    }
    {
      // Wide scenes: saved with the show, only when there are some.
      Configuration plain;
      require(!plain.toJson().contains("wideScenes"), "A show without wide scenes saves as before");
      WideScene wide;
      wide.id = "wide:1";
      wide.name = "Plenaria";
      wide.canvasId = "canvas:1";
      wide.size = QSize(3840, 1080);
      wide.layers = {{"uuid-bg", "Fondale", QRect(0, 0, 3840, 1080), "stretch"}, {"uuid-slides", "Slide", QRect(1920, 0, 1920, 1080), "fit"}};
      Configuration show;
      show.wideScenes = {wide};
      const auto back = Configuration::fromJson(show.toJson());
      require(back.wideScenes.size() == 1 && back.wideScenes[0].size == QSize(3840, 1080) && back.wideScenes[0].layers.size() == 2 &&
              back.wideScenes[0].layers[0].fit == "stretch" && back.wideScenes[0].layers[1].rect == QRect(1920, 0, 1920, 1080) &&
              back.toJson() == show.toJson(), "Wide scenes and their layers survive the collection");
      require(isWideRoute(wideRoute("wide:1")) && !isWideRoute("uuid-bg"), "Routes tell wide scenes from OBS sources");
      {
        // Multiview layouts: saved with the show, only once there are some.
        require(!show.toJson().contains("multiview"), "A show without multiview layouts saves as before");
        Configuration viewed = show;
        ViewPreset regia{"view:1", "Regia", {}};
        regia.layout.cells = {{ViewContent::ObsProgram, {}, {}, QRect(2, 0, 2, 2)},
                              {ViewContent::Output, "canvas:1", "LED wall", QRect(0, 2, 2, 1)},
                              {ViewContent::OutputPreview, "canvas:1", "LED wall", QRect(2, 2, 2, 1)},
                              {ViewContent::Source, "uuid-cam", "Camera", QRect(0, 0, 1, 1), false, false, true}};
        viewed.multiview.presets = {regia};
        viewed.multiview.active = "view:1";
        const auto back = Configuration::fromJson(viewed.toJson());
        require(back.multiview == viewed.multiview && back.multiview.activePreset() && back.multiview.activePreset()->name == "Regia",
                "Multiview layouts and the active one survive the collection");
        auto damaged = viewed.toJson();
        auto view = damaged["multiview"].toObject();
        auto presets = view["presets"].toArray();
        auto first = presets[0].toObject();
        auto cells = first["cells"].toArray();
        cells.append(QJsonObject{{"content", "source"}, {"id", "uuid-x"}, {"area", QJsonArray{2, 0, 1, 1}}}); // Over Program.
        cells.append(QJsonObject{{"content", "source"}, {"id", "uuid-y"}, {"area", QJsonArray{3, 2, 2, 1}}}); // Outside.
        cells.append(QJsonObject{{"content", "output"}, {"area", QJsonArray{1, 0, 1, 1}}});                   // No id.
        cells.append(QJsonObject{{"content", "weather"}, {"area", QJsonArray{1, 1, 1, 1}}});                  // Unknown.
        first["cells"] = cells;
        presets[0] = first;
        view["presets"] = presets;
        view["active"] = "view:9";
        damaged["multiview"] = view;
        const auto repaired = Configuration::fromJson(damaged);
        require(repaired.multiview.presets.size() == 1 && repaired.multiview.presets[0].layout.cells.size() == 4 &&
                repaired.multiview.active.isEmpty(), "Invalid multiview cells are left out, an unknown active layout is automatic");
        const auto tidy = arrangedView(regia.layout);
        require(tidy.cells.size() == 4 && tidy.cells[0].content == ViewContent::ObsProgram && tidy.cells[0].area == QRect(0, 0, 2, 2) &&
                tidy.cells[1].content == ViewContent::OutputPreview && tidy.cells[1].area == QRect(2, 0, 2, 1) &&
                tidy.cells[2].content == ViewContent::Output && tidy.cells[2].area == QRect(2, 1, 2, 1) &&
                tidy.cells[3].area == QRect(0, 2, 1, 1), "Arrange: Program large, each canvas wide with its preview first, the rest after");
      }
      {
        Configuration cropped = show;
        cropped.wideScenes[0].layers[1].crop = QMargins(10, 20, 30, 40);
        const auto again = Configuration::fromJson(cropped.toJson());
        require(again.wideScenes[0].layers[1].crop == QMargins(10, 20, 30, 40) && again.wideScenes[0].layers[0].crop.isNull() &&
                !show.toJson().contains("crop"), "A layer's crop is saved, and only when set");
      }
      auto damaged = show.toJson();
      auto scenes = damaged["wideScenes"].toArray();
      auto first = scenes[0].toObject();
      first["layers"] = QJsonArray{QJsonObject{{"sourceUuid", wideRoute("wide:1")}, {"rect", QJsonArray{0, 0, 10, 10}}},
                                   QJsonObject{{"sourceUuid", "ok"}, {"rect", QJsonArray{0, 0, 0, 10}}},
                                   QJsonObject{{"sourceUuid", "ok"}, {"rect", QJsonArray{-20, 5, 10, 10}}}};
      scenes[0] = first;
      scenes.append(QJsonObject{{"id", "wide:2"}, {"name", "Zero"}, {"width", 0}, {"height", 1080}});
      scenes.append(QJsonObject{{"id", "wide:1"}, {"name", "Again"}, {"width", 100}, {"height", 100}});
      damaged["wideScenes"] = scenes;
      const auto cleaned = Configuration::fromJson(damaged).wideScenes;
      require(cleaned.size() == 1 && cleaned[0].layers.size() == 1 && cleaned[0].layers[0].rect == QRect(-20, 5, 10, 10),
              "A wide scene inside a wide scene, empty layers, no size or a repeated id are left out");
    }
    {
      // A preset may carry the OBS Program scene; presets without one save as before.
      Configuration show;
      Preset withProgram{"Intervento", {}, {}};
      withProgram.program.sourceUuid = "uuid-scene";
      withProgram.program.sourceName = "Camera e slide";
      show.presets = {withProgram, Preset{"Solo uscite", {}, {}}};
      const auto json = show.toJson();
      const auto back = Configuration::fromJson(json);
      require(back.presets.size() == 2 && back.presets[0].program.sourceUuid == "uuid-scene" &&
              back.presets[0].program.sourceName == "Camera e slide" && back.presets[1].program.sourceUuid.isEmpty() &&
              !json.value("presets").toArray()[1].toObject().contains("program") && back.toJson() == json,
              "A preset keeps its Program scene; one without saves as before");
    }
    {
      // Preset ids: saved, read back; presets saved before 2.3.0 (no id), repeated or damaged ids
      // get the one made from the name, the same at every load.
      Configuration show;
      Preset first{"Apertura", {}};
      first.id = "my-id";
      show.presets = {first, Preset{"Chiusura", {}}};
      const auto json = show.toJson();
      const auto saved = json.value("presets").toArray();
      require(saved[0].toObject().value("id").toString() == "my-id" &&
                saved[1].toObject().value("id").toString() == presetIdFor("Chiusura"),
              "Presets are saved with their id, or the one made from the name");
      const auto back = Configuration::fromJson(json);
      require(back.presets[0].id == "my-id" && back.presets[1].id == presetIdFor("Chiusura") && back.toJson() == json,
              "Preset ids are read back as saved");
      QJsonObject old = json;
      QJsonArray presets;
      presets.append(QJsonObject{{"name", "Apertura"}, {"routes", QJsonArray()}});
      presets.append(QJsonObject{{"id", "same"}, {"name", "Uno"}, {"routes", QJsonArray()}});
      presets.append(QJsonObject{{"id", "same"}, {"name", "Due"}, {"routes", QJsonArray()}});
      presets.append(QJsonObject{{"id", 42}, {"name", "Tre"}, {"routes", QJsonArray()}});
      old["presets"] = presets;
      const auto a = Configuration::fromJson(old), b = Configuration::fromJson(old);
      require(a.presets.size() == 4 && a.presets[0].id == presetIdFor("Apertura") && a.presets[1].id == "same" &&
                a.presets[2].id == presetIdFor("Due") && a.presets[3].id == presetIdFor("Tre") &&
                a.presets[0].id == b.presets[0].id,
              "A preset without id, with a repeated or a wrong one gets the id made from its name, at every load");
    }
    std::cout << checks << " configuration checks passed\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "FAIL: " << e.what() << '\n';
    return 1;
  }
}
