// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
// RoutingModel on its own: no video engine, no OBS. The same rules the plugin runs on.
#include "routing-model.hpp"
#include <QCoreApplication>
#include <QJsonDocument>
#include <algorithm>
#include <iostream>
#include <stdexcept>

static int checks = 0;
static void require(bool condition, const char *message)
{
  ++checks;
  if (!condition)
    throw std::runtime_error(message);
}
namespace {
// An owner that extends the routing part, as MatrixController does.
struct Extended : matrix::RouteState {
  int engineData = 7;
};
} // namespace
int main(int argc, char **argv)
{
  QCoreApplication app(argc, argv);
  using namespace matrix;
  try {
    int made = 0;
    RoutingModel model([&made] { ++made; return std::make_unique<Extended>(); });
    model.setInputs({{"cam", "Camera 1", false}, {"slide", "Slide", false}, {"stage", "Palco", true}});
    auto &a = model.add("screen-A", "Display A");
    model.add("screen-B", "Display B");
    require(made == 2 && dynamic_cast<Extended *>(&a) && static_cast<Extended &>(a).engineData == 7,
            "Outputs come from the owner's factory");
    require(model.find("screen-B") && !model.find("nope"), "Outputs are found by display id");
    require(isSelected(a.assignment, QString()), "A new output shows nothing");

    // Direct mode: a click goes on air.
    require(model.route("screen-A", "cam") == RoutingModel::RouteResult::OnAir && a.assignment.sourceUuid == "cam" &&
            a.assignment.sourceName == "Camera 1" && !a.assignment.black, "A click puts the input on air");
    require(model.route("screen-A", "gone") == RoutingModel::RouteResult::Ignored && a.assignment.sourceUuid == "cam",
            "An unknown input changes nothing");
    require(model.route("nope", "cam") == RoutingModel::RouteResult::Ignored, "An unknown output changes nothing");
    require(model.route("screen-A", programRoute()) == RoutingModel::RouteResult::OnAir &&
            a.assignment.sourceName == "Follow Program" && model.inputAvailable(programRoute()), "Follow Program is always an input");
    model.route("screen-A", QString());
    require(a.assignment.black && isSelected(a.assignment, QString()), "An empty input is black");
    model.route("screen-A", "cam");
    require(model.toggleBlack("screen-A") && a.assignment.black && model.toggleBlack("screen-A") && !a.assignment.black,
            "Black toggles");

    // Names follow the inputs.
    model.setInputs({{"cam", "Camera grande", false}, {"slide", "Slide", false}, {"stage", "Palco", true}});
    require(a.assignment.sourceName == "Camera grande", "A renamed input renames the route");
    require(!model.inputAvailable("gone") && model.inputAvailable("slide"), "Availability follows the inputs");

    // Preview/TAKE.
    require(model.setTakeMode(true) && !model.setTakeMode(true), "Take mode reports a change only once");
    require(model.route("screen-A", "slide") == RoutingModel::RouteResult::Prepared && a.pending &&
            a.assignment.sourceUuid == "cam" && a.preview.sourceUuid == "slide", "With Preview on a click only prepares");
    require(RoutingModel::next(a).sourceUuid == "slide" && a.preview.displayId == "screen-A", "The preparation knows its output");
    model.route("screen-A", "cam");
    require(!a.pending && !model.hasPending(), "Preparing what is on air cancels the preparation");
    model.route("screen-A", "slide");
    model.route("screen-B", "stage");
    require(model.discard() && !model.hasPending() && a.assignment.sourceUuid == "cam" && !model.discard(),
            "Discard forgets what was prepared and leaves the air alone");
    model.route("screen-A", "slide");
    model.route("screen-B", "stage");
    const auto moved = model.take();
    require(moved == QStringList({"screen-A", "screen-B"}) && a.assignment.sourceUuid == "slide" &&
            model.find("screen-B")->assignment.sourceUuid == "stage" && !model.hasPending(), "TAKE puts every preparation on air");
    require(model.take().isEmpty(), "A second TAKE has nothing to do");
    model.route("screen-A", QString());
    model.take();
    require(a.assignment.black, "TAKE to black");
    model.route("screen-A", "cam");
    require(model.setTakeMode(false) && !a.pending, "Leaving take mode forgets the preparation");
    require(model.take().isEmpty(), "TAKE does nothing in direct mode");

    // Transitions.
    require(model.setTransition("Dissolvenza", 800) == RoutingModel::TransitionChange::Kind, "A new transition is a change of kind");
    require(model.setTransition("Dissolvenza", 900) == RoutingModel::TransitionChange::Duration, "A new duration keeps the kind");
    require(model.setTransition("Dissolvenza", 900) == RoutingModel::TransitionChange::None, "The same setting is no change");
    model.setTransition("Dissolvenza", 999999);
    require(model.transitionDuration() == maxTransitionMs, "The duration is clamped");

    // Presets.
    model.route("screen-A", "cam");
    model.route("screen-B", "stage");
    require(model.savePreset(" Apertura ") && model.presets().size() == 1 && model.presets()[0].name == "Apertura",
            "A preset is saved with a trimmed name");
    require(!model.savePreset("  "), "A preset needs a name");
    require(model.isPresetActive("Apertura"), "The routes on air are the preset just saved");
    model.route("screen-A", "slide");
    require(!model.isPresetActive("Apertura"), "A different route is not the preset");
    bool found = false;
    require(model.recallPreset("Apertura", &found).isEmpty() && found && a.assignment.sourceUuid == "cam",
            "Recall puts the preset on air");
    model.recallPreset("missing", &found);
    require(!found, "Recalling an unknown preset reports it");
    model.savePreset("Apertura"); // Overwrites.
    require(model.presets().size() == 1, "Saving under an existing name overwrites");
    {
      // Stable ids, for remote controls: from the name, kept through a save over it.
      const QString id = model.presets()[0].id;
      require(!id.isEmpty() && id == presetIdFor("Apertura") && id != presetIdFor("apertura") && id.size() == 36,
              "A preset's id is the UUID made from its name");
      model.savePreset("Apertura");
      require(model.presets()[0].id == id && model.presetById(id) == &model.presets()[0] && !model.presetById("nope") &&
                !model.presetById(QString()), "Saving over a preset keeps its id; presets are found by id");
      Configuration other = model.configuration();
      other.presets[0].id = "kept-id";
      Preset noId{"Senza id", {}};
      other.presets.append(noId);
      RoutingModel loaded;
      loaded.load(other);
      require(loaded.presets()[0].id == "kept-id" && loaded.presets()[1].id == presetIdFor("Senza id"),
              "A loaded configuration keeps its ids and gives one to a preset without");
      loaded.savePreset("Apertura");
      require(loaded.presets()[0].id == "kept-id", "A saved id stays through a save over it, even if not made from the name");
    }

    // A preset knows a screen that is absent: recall creates it, black if the preset says so.
    Preset withAbsent{"Con assente", {model.find("screen-A")->assignment}};
    Assignment absent;
    absent.displayId = "screen-C";
    absent.displayName = "Display C";
    absent.sourceUuid = "slide";
    withAbsent.routes.append(absent);
    Configuration config = model.configuration();
    config.presets.append(withAbsent);
    model.load(config);
    require(model.outputs().size() == 2 && made >= 4, "Loading recreates the outputs through the factory");
    const auto created = model.recallPreset("Con assente");
    require(created == QStringList({"screen-C"}) && model.find("screen-C")->assignment.sourceUuid == "slide",
            "Recall creates the outputs the preset knows");
    require(model.find("screen-B")->assignment.black, "Outputs not in the preset go black");

    // Recall with Preview on only prepares, and a preset can be the next TAKE.
    model.recallPreset("Apertura");
    model.setTakeMode(true);
    model.route("screen-A", "slide");
    require(model.savePreset("Preparato") && model.presets().last().routes[0].sourceUuid == "slide",
            "With Preview on, a preset saves what is prepared");
    model.discard();
    model.recallPreset("Preparato");
    require(model.find("screen-A")->pending && model.find("screen-A")->assignment.sourceUuid == "cam" &&
            model.isPresetPrepared("Preparato") && !model.isPresetActive("Preparato"), "Recall with Preview on prepares the preset");
    model.take();
    require(model.isPresetActive("Preparato") && !model.isPresetPrepared("Preparato"), "TAKE puts the prepared preset on air");

    // Removing an output takes it out of the presets too.
    model.remove("screen-C");
    require(!model.find("screen-C") && std::none_of(model.presets().begin(), model.presets().end(), [](const Preset &p) {
      return std::any_of(p.routes.begin(), p.routes.end(), [](const Assignment &r) { return r.displayId == "screen-C"; });
    }), "A removed output leaves every preset");
    require(model.deletePreset("Preparato") && !model.deletePreset("Preparato"), "Presets are deleted once");

    // Configuration round trip, through JSON as the plugin saves it.
    model.setViewMode("preset");
    model.setPresetLayout("grid");
    model.setOutputsExpanded(true);
    model.add("window:1", "Finestra 1");
    const auto saved = Configuration::fromJson(QJsonDocument::fromJson(QJsonDocument(model.configuration().toJson()).toJson()).object());
    RoutingModel restored;
    restored.load(saved);
    require(restored.outputs().size() == model.outputs().size() && restored.presets().size() == model.presets().size() &&
            restored.takeMode() && restored.transitionName() == "Dissolvenza" && restored.viewMode() == "preset" &&
            restored.presetLayout() == "grid" && restored.outputsExpanded(), "Everything survives saving and loading");
    require(restored.find("screen-A")->assignment.sourceUuid == model.find("screen-A")->assignment.sourceUuid,
            "Routes survive saving and loading");

    RoutingModel blackModel;
    blackModel.setInputs({{"cam", "Camera", false}});
    blackModel.add("screen", "Screen");
    blackModel.route("screen", "cam");
    blackModel.setTakeMode(true);
    blackModel.route("screen", QString());
    blackModel.take();
    require(blackModel.find("screen")->assignment.black && blackModel.find("screen")->assignment.sourceUuid.isEmpty(),
            "TAKE to black clears the previous source UUID");
    blackModel.savePreset("Black");
    RoutingModel blackRestored;
    blackRestored.load(Configuration::fromJson(blackModel.configuration().toJson()));
    require(blackRestored.find("screen")->assignment.black && blackRestored.presets()[0].routes[0].black,
            "Black routes and presets remain black after reloading");
    auto legacyBlack = blackModel.configuration();
    legacyBlack.routes[0].sourceUuid = "cam";
    blackRestored.load(legacyBlack);
    require(blackRestored.find("screen")->assignment.black, "A legacy black assignment is never put back on air by loading");
    blackRestored.setInputs({{"cam", "Camera", false}});
    blackRestored.setTakeMode(false);
    blackRestored.route("screen", "cam");
    require(!blackRestored.find("screen")->assignment.black, "Selecting a source releases a legacy black assignment");

    // A new collection: window outputs, presets and inputs go, screens stay black.
    model.route("screen-A", "slide");
    model.add("ndi:1", "NDI");
    model.clearCollection();
    require(!model.find("window:1") && !model.find("ndi:1") && model.find("screen-A") && model.find("screen-A")->assignment.black &&
            !model.find("screen-A")->pending && model.presets().isEmpty() && model.inputs().isEmpty(),
            "Clearing the collection keeps only the screens, black");

    std::cout << checks << " routing checks passed\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "FAIL: " << e.what() << '\n';
    return 1;
  }
}
