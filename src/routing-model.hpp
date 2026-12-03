// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#pragma once
// What the matrix is set to, with no video engine behind it: outputs and their routes, what is
// prepared for the next TAKE, presets and the settings saved with them. Plain data and rules,
// tested on their own; MatrixController applies the result to a VideoEngine.
#include "matrix-config.hpp"
#include <QStringList>
#include <functional>
#include <memory>
#include <vector>

namespace matrix {
// Something an output can show: a source or a scene of the engine.
struct Input {
  QString uuid;
  QString name;
  bool scene = false;
  bool wide = false; // An EasyMatrix wide scene: uuid is its wideRoute().
};
// The routing part of an output. MatrixController extends it with what the engine needs.
struct RouteState {
  virtual ~RouteState() = default;
  Assignment assignment; // What is on air.
  Assignment preview;    // What goes on air at the next TAKE. Only meaningful while pending.
  bool pending = false;
};
class RoutingModel {
public:
  using Factory = std::function<std::unique_ptr<RouteState>()>;
  // The factory creates every output, so that the owner can extend RouteState.
  explicit RoutingModel(Factory make = {});

  // Outputs, in the order the panel lists them ("Out 1", "Out 2"…).
  const std::vector<std::unique_ptr<RouteState>> &outputs() const { return outputs_; }
  RouteState *find(const QString &displayId) const;
  RouteState &add(const QString &displayId, const QString &displayName);
  // Also takes the output out of every preset.
  void remove(const QString &displayId);

  // Inputs, as the engine reports them. Routes take the current names.
  const QVector<Input> &inputs() const { return inputs_; }
  void setInputs(const QVector<Input> &inputs);
  bool inputAvailable(const QString &uuid) const; // "program" always is.

  enum class RouteResult { Ignored, OnAir, Prepared };
  // A click on a crosspoint: on air at once, or prepared with Preview/TAKE on. An empty uuid
  // is black. Ignored for an unknown output or input.
  RouteResult route(const QString &displayId, const QString &uuid);
  bool toggleBlack(const QString &displayId);
  // What an output shows after the next TAKE.
  static Assignment next(const RouteState &output) { return output.pending ? output.preview : output.assignment; }

  // Preview/TAKE.
  bool takeMode() const { return takeMode_; }
  bool setTakeMode(bool enabled); // Forgets what was prepared. False if nothing changed.
  bool hasPending() const;
  QStringList take();             // Puts what was prepared on air; the outputs that changed.
  bool discard();                 // Forgets what was prepared. False if there was nothing.

  enum class TransitionChange { None, Duration, Kind };
  const QString &transitionName() const { return transitionName_; }
  int transitionDuration() const { return transitionDuration_; }
  TransitionChange setTransition(const QString &name, int durationMs);

  // Presets: complete snapshots of every output's route.
  const QVector<Preset> &presets() const { return presets_; }
  bool savePreset(const QString &name); // With Preview/TAKE, what is prepared.
  // On air at once, or prepared with Preview/TAKE on; outputs not in the preset go black.
  // Returns the outputs it had to create, for screens the preset knows but that are absent.
  QStringList recallPreset(const QString &name, bool *found = nullptr);
  bool deletePreset(const QString &name);
  bool setPresetProgram(const QString &name, const Assignment &program); // The Program column's part.
  // The title and the timer of the suite's other plugins (plan, 5.6).
  bool setPresetContent(const QString &name, const PresetContent &title, const PresetContent &timer);
  const Preset *preset(const QString &name) const;
  const Preset *presetById(const QString &id) const; // By its stable id (Preset::id).
  bool isPresetActive(const QString &name) const;   // The routes on air are this preset.
  bool isPresetPrepared(const QString &name) const; // The next TAKE puts this preset on air.

  // Panel settings, saved with the routes.
  const QString &viewMode() const { return viewMode_; }
  const QString &presetLayout() const { return presetLayout_; }
  bool outputsExpanded() const { return outputsExpanded_; }
  bool setViewMode(const QString &mode);
  bool setPresetLayout(const QString &layout);
  bool setOutputsExpanded(bool expanded);

  Configuration configuration() const;
  // Replaces every output, preset and setting. Mappings are not the model's.
  void load(const Configuration &config);
  // The scene collection is going away: its window outputs, presets and inputs go with it,
  // and the screens stay with nothing on them.
  void clearCollection();

private:
  std::unique_ptr<RouteState> make() const;
  void setPending(RouteState &output, const Assignment &next);
  Factory factory_;
  std::vector<std::unique_ptr<RouteState>> outputs_;
  QVector<Input> inputs_;
  QVector<Preset> presets_;
  bool takeMode_ = false;
  QString transitionName_;
  int transitionDuration_ = 500;
  QString viewMode_ = QStringLiteral("matrix");
  QString presetLayout_ = QStringLiteral("list");
  bool outputsExpanded_ = false;
};
} // namespace matrix
