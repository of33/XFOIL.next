// XFOIL.next
//
// Copyright (C) 2026 Olaf Frommann
// https://github.com/of33/XFOIL.next
//
// XFOIL.next is based on XFOIL 6.99 by Mark Drela and
// Harold Youngren.
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program. If not, see <https://www.gnu.org/licenses/>.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// File: src/session/FullInverseDesignWorkspace.cpp
// Public Full Inverse (MDES) design workspace. All state mutations operate on
// a complete candidate SessionComposition and commit only after success; the
// MDES numerics are the existing session use cases and core kernels. No file,
// console or environment I/O is performed.

#include "xfoil/FullInverseDesignWorkspace.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <exception>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "xfoil/core/Limits.h"
#include "xfoil/core/Result.h"
#include "xfoil/core/geometry/GeometryTypes.h"
#include "xfoil/core/inverse/CircleGeometry.h"
#include "xfoil/core/inverse/InverseState.h"
#include "xfoil/core/inverse/QSpecKernels.h"
#include "xfoil/core/math/Spline.h"
#include "xfoil/session/InverseCpSampling.h"
#include "xfoil/session/SessionOps.h"
#include "xfoil/session/SessionState.h"

namespace xfoil {
namespace {

constexpr double kPi = std::numbers::pi_v<double>;
constexpr std::size_t kMinPanelCount = 2;
constexpr std::size_t kMaxPanelCount = 595;

Error makeError(ErrorCategory category, std::string code, std::string message) {
  return Error::make(category, std::move(code), std::move(message),
                     "fullInverse");
}

Error cancellationError() {
  return Error::make(ErrorCategory::cancelled, "analysis.cancelled",
                     "The inverse design operation was cancelled", "inverse");
}

Error callbackFailureError() {
  return Error::make(ErrorCategory::invalidArgument,
                     "progress.callbackFailure",
                     "The progress callback failed", "progress");
}

bool cancelRequested(const InverseExecutionControl& control) {
  return control.cancellation != nullptr &&
         control.cancellation->isCancellationRequested();
}

core::inverse::InverseIterationControl makeInverseControl(
    const InverseExecutionControl& control, InverseDesignPhase phase,
    std::optional<std::size_t> iterationLimit, bool hasResidual) {
  core::inverse::InverseIterationControl coreControl;
  if (control.cancellation != nullptr) {
    const CancellationToken* token = control.cancellation;
    coreControl.cancelled = [token]() {
      return token->isCancellationRequested();
    };
  }
  if (control.progress) {
    const InverseProgressCallback callback = control.progress;
    coreControl.onIteration =
        [callback, phase, iterationLimit, hasResidual](
            const core::inverse::InverseIterationEvent& event) {
          InverseIterationProgress progress;
          progress.phase = phase;
          progress.iteration = static_cast<std::size_t>(event.iteration);
          progress.iterationLimit = iterationLimit;
          if (hasResidual) {
            progress.residual = event.residual;
          }
          progress.status =
              event.converged ? InverseConvergenceStatus::converged
                              : InverseConvergenceStatus::notConverged;
          callback(progress);
        };
  }
  return coreControl;
}

Result<void> failVoid(ErrorCategory category, std::string code,
                      std::string message) {
  return Result<void>::fail(
      makeError(category, std::move(code), std::move(message)));
}

InverseTargetDistribution distributionFromGrid(const std::vector<double>& s,
                                                 const std::vector<double>& q) {
  InverseTargetDistribution distribution;
  const std::size_t count = std::min(s.size(), q.size());
  distribution.points.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    distribution.points.push_back(InverseTargetPoint{s[i], q[i]});
  }
  return distribution;
}

InverseTargetDistribution currentDesignDistribution(
    const session::SessionComposition& session) {
  const auto& inv = session.inverse;
  return distributionFromGrid(inv.shared.sspec, inv.shared.qgamm);
}

Result<void> rebuildDerivedQspec(session::SessionComposition& session) {
  auto& inv = session.inverse;
  if (inv.shared.qspecs.empty() ||
      inv.shared.sspec.size() != static_cast<std::size_t>(inv.shared.nsp)) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.notInitialized",
                    "Inverse state is not initialized");
  }
  core::inverse::FullInverseState state;
  state.circle = inv.shared.circle;
  state.minf = session.viscous.viscals.minf;
  state.qinf = session.operating.qinf;
  state.sspec = inv.shared.sspec;
  state.nsp = inv.shared.nsp;
  std::vector<core::inverse::QSpecDistribution> qspecs = inv.shared.qspecs;
  for (auto& distribution : qspecs) {
    distribution.s = state.sspec;
    const auto st = core::inverse::qSpecCirc(state, distribution,
                                             inv.shared.iacqsp);
    if (st.isErr()) {
      return failVoid(ErrorCategory::numericalFailure,
                      "fullInverse.numericalFailure",
                      "Derived operating distribution generation failed");
    }
  }
  inv.shared.qspecs = std::move(qspecs);
  return Result<void>::ok();
}

bool sameDesignDistribution(const InverseTargetDistribution& left,
                            const InverseTargetDistribution& right) {
  if (left.points.size() != right.points.size()) {
    return false;
  }
  for (std::size_t i = 0; i < left.points.size(); ++i) {
    if (left.points[i].normalizedArcLength !=
            right.points[i].normalizedArcLength ||
        left.points[i].incompressibleVelocityRatio !=
            right.points[i].incompressibleVelocityRatio) {
      return false;
    }
  }
  return true;
}

bool finitePanelingOptions(const PanelingOptions& options) {
  return std::isfinite(options.bunchingParameter) &&
         std::isfinite(options.teToLeDensityRatio) &&
         std::isfinite(options.refinementDensityRatio) &&
         std::isfinite(options.upperRefinementStart) &&
         std::isfinite(options.upperRefinementEnd) &&
         std::isfinite(options.lowerRefinementStart) &&
         std::isfinite(options.lowerRefinementEnd);
}

Result<session::SessionComposition> buildInitializedComposition(
    const geometry::AirfoilGeometry& geometry, const PanelingOptions& options,
    std::optional<double> operatingAlphaDegrees) {
  session::SessionComposition candidate;

  const GeometrySetResult set = session::setGeometry(candidate, geometry);
  if (!set.success()) {
    const ErrorCategory category =
        set.error == GeometrySetError::tooManyPoints
            ? ErrorCategory::capacityExceeded
            : ErrorCategory::invalidArgument;
    return Result<session::SessionComposition>::fail(
        makeError(category, "fullInverse.invalidGeometry", set.message));
  }

  if (!finitePanelingOptions(options)) {
    return Result<session::SessionComposition>::fail(
        makeError(ErrorCategory::invalidArgument,
                  "fullInverse.invalidPaneling",
                  "Paneling parameters must be finite"));
  }
  if (options.panelCount < kMinPanelCount) {
    return Result<session::SessionComposition>::fail(
        makeError(ErrorCategory::invalidArgument,
                  "fullInverse.invalidPaneling",
                  "Number of panel nodes must be at least 2"));
  }
  if (options.panelCount > kMaxPanelCount) {
    return Result<session::SessionComposition>::fail(
        makeError(ErrorCategory::capacityExceeded,
                  "fullInverse.invalidPaneling",
                  "Panel count exceeds the supported maximum"));
  }

  core::paneling::PanelingParameters parameters = candidate.paneling.parameters;
  parameters.panelCount = static_cast<int>(options.panelCount);
  parameters.bunchingParam = options.bunchingParameter;
  parameters.teToLeDensityRatio = options.teToLeDensityRatio;
  parameters.refinementDensityRatio = options.refinementDensityRatio;
  parameters.upperRefinementRange = {options.upperRefinementStart,
                                    options.upperRefinementEnd};
  parameters.lowerRefinementRange = {options.lowerRefinementStart,
                                     options.lowerRefinementEnd};

  const session::SessionOperationStatus stored =
      session::setPanelingParameters(candidate, parameters);
  if (!stored.ok) {
    return Result<session::SessionComposition>::fail(
        makeError(ErrorCategory::invalidArgument,
                  "fullInverse.invalidPaneling", stored.message));
  }

  const session::PanelingApplyResult applied = session::applyPaneling(candidate);
  if (!applied.ok) {
    return Result<session::SessionComposition>::fail(
        makeError(ErrorCategory::invalidState, "fullInverse.panelingFailed",
                  applied.message));
  }

  // Optional explicit operating alpha: initialize the inverse operating state
  // at the adopted operating point instead of the canonical default. This
  // only seeds the operating distribution; the design input is still the
  // workspace's own initialization and no analysis Cp data is copied in.
  if (operatingAlphaDegrees.has_value()) {
    if (!std::isfinite(*operatingAlphaDegrees)) {
      return Result<session::SessionComposition>::fail(
          makeError(ErrorCategory::invalidArgument,
                    "fullInverse.invalidOperatingAlpha",
                    "Operating alpha must be finite"));
    }
    candidate.viscous.viscals.alfa =
        *operatingAlphaDegrees * kPi / 180.0;
  }
  const session::MdesNumericsInitResult init =
      session::initializeMdesNumerics(candidate);
  if (!init.isOk()) {
    const ErrorCategory category =
        init.status == session::MdesNumericsInitStatus::capacityError
            ? ErrorCategory::capacityExceeded
            : ErrorCategory::numericalFailure;
    return Result<session::SessionComposition>::fail(
        makeError(category, "fullInverse.initializationFailed", init.message));
  }
  return Result<session::SessionComposition>::ok(std::move(candidate));
}

struct PreparedDesign {
  core::inverse::QSpecDistribution design;
  InverseTargetDistribution canonical;
  InverseOperatingSpecificationKind kind{
      InverseOperatingSpecificationKind::alpha};
  std::vector<double> operatingValues;
  int iacqsp{1};
};

Result<PreparedDesign> prepareDesignDefinition(
    const session::SessionComposition& session,
    const FullInverseDesignDefinition& definition) {
  const auto& inv = session.inverse;
  const int nsp = inv.shared.nsp;
  if (nsp < 2 ||
      inv.shared.sspec.size() != static_cast<std::size_t>(nsp)) {
    return Result<PreparedDesign>::fail(
        makeError(ErrorCategory::invalidState, "fullInverse.notInitialized",
                  "Inverse state is not initialized"));
  }

  if (definition.operatingValues.empty() ||
      definition.operatingValues.size() > maxFullInverseOperatingValues) {
    return Result<PreparedDesign>::fail(
        makeError(ErrorCategory::invalidArgument,
                  "fullInverse.invalidDefinition",
                  "One to five operating values are required"));
  }
  for (const double value : definition.operatingValues) {
    if (!std::isfinite(value)) {
      return Result<PreparedDesign>::fail(
          makeError(ErrorCategory::invalidArgument,
                    "fullInverse.nonFiniteParameter",
                    "Operating values must be finite"));
    }
  }

  const auto& points = definition.designDistribution.points;
  if (points.size() < 2) {
    return Result<PreparedDesign>::fail(
        makeError(ErrorCategory::invalidArgument,
                  "fullInverse.invalidDistribution",
                  "At least two target points are required"));
  }
  if (points.size() > core::splineWorkspaceCapacity) {
    return Result<PreparedDesign>::fail(
        makeError(ErrorCategory::capacityExceeded,
                  "fullInverse.capacityExceeded",
                  "Target distribution exceeds the spline capacity"));
  }

  std::vector<double> xs;
  std::vector<double> ys;
  xs.reserve(points.size());
  ys.reserve(points.size());
  for (std::size_t i = 0; i < points.size(); ++i) {
    const double sValue = points[i].normalizedArcLength;
    const double qValue = points[i].incompressibleVelocityRatio;
    if (!std::isfinite(sValue) || !std::isfinite(qValue)) {
      return Result<PreparedDesign>::fail(
          makeError(ErrorCategory::invalidArgument,
                    "fullInverse.nonFiniteParameter",
                    "Target points must be finite"));
    }
    if (sValue < 0.0 || sValue > 1.0) {
      return Result<PreparedDesign>::fail(
          makeError(ErrorCategory::invalidArgument,
                    "fullInverse.invalidDistribution",
                    "normalizedArcLength must be in [0,1]"));
    }
    if (i > 0 && sValue <= xs.back()) {
      return Result<PreparedDesign>::fail(
          makeError(ErrorCategory::invalidArgument,
                    "fullInverse.invalidDistribution",
                    "normalizedArcLength must be strictly increasing"));
    }
    xs.push_back(sValue);
    ys.push_back(qValue);
  }

  std::vector<double> yp(ys.size(), 0.0);
  core::math::splind(ys, xs, yp, -999.0, -999.0);

  PreparedDesign prepared;
  prepared.design.s.assign(inv.shared.sspec.begin(), inv.shared.sspec.end());
  prepared.design.q.resize(static_cast<std::size_t>(nsp));
  for (int i = 0; i < nsp; ++i) {
    prepared.design.q[static_cast<std::size_t>(i)] = core::math::seval(
        inv.shared.sspec[static_cast<std::size_t>(i)], ys, yp, xs);
  }
  prepared.design.qp.assign(static_cast<std::size_t>(nsp), 0.0);
  bool hasPositive = false;
  bool hasNegative = false;
  for (const double value : prepared.design.q) {
    if (value > 0.0) {
      hasPositive = true;
    } else if (value < 0.0) {
      hasNegative = true;
    }
  }
  if (!hasPositive || !hasNegative) {
    return Result<PreparedDesign>::fail(
        makeError(ErrorCategory::invalidArgument,
                  "fullInverse.invalidDistribution",
                  "Target distribution must contain a stagnation point"));
  }
  if (core::inverse::splQSpec(prepared.design).isErr()) {
    return Result<PreparedDesign>::fail(
        makeError(ErrorCategory::numericalFailure,
                  "fullInverse.numericalFailure",
                  "Target distribution spline failed"));
  }
  prepared.canonical =
      distributionFromGrid(prepared.design.s, prepared.design.q);
  prepared.kind = definition.operatingKind;
  prepared.operatingValues = definition.operatingValues;
  prepared.iacqsp =
      definition.operatingKind == InverseOperatingSpecificationKind::alpha
          ? 1
          : 2;
  return Result<PreparedDesign>::ok(std::move(prepared));
}

Result<void> compilePreparedDesign(session::SessionComposition& session,
                                   const PreparedDesign& prepared,
                                   InverseTargetDistribution& compiledDesign) {
  auto& inv = session.inverse;
  const int nsp = inv.shared.nsp;
  const int count = static_cast<int>(prepared.operatingValues.size());
  const bool alphaKind =
      prepared.kind == InverseOperatingSpecificationKind::alpha;

  std::vector<core::inverse::QSpecDistribution> qspecs(
      static_cast<std::size_t>(count));
  for (int k = 0; k < count; ++k) {
    const double value =
        prepared.operatingValues[static_cast<std::size_t>(k)];
    qspecs[static_cast<std::size_t>(k)].al =
        alphaKind ? value * kPi / 180.0 : 0.0;
    qspecs[static_cast<std::size_t>(k)].cl = alphaKind ? 0.0 : value;
    qspecs[static_cast<std::size_t>(k)].s = prepared.design.s;
  }
  qspecs[0].q = prepared.design.q;
  qspecs[0].qp = prepared.design.qp;

  core::inverse::FullInverseState state;
  state.circle = inv.shared.circle;
  state.minf = session.viscous.viscals.minf;
  state.qinf = session.operating.qinf;
  state.sspec = inv.shared.sspec;
  state.nsp = nsp;

  if (core::inverse::calcCoefficients(state.circle, prepared.design.q,
                                      inv.flags.lqSym)
          .isErr()) {
    return failVoid(ErrorCategory::numericalFailure,
                    "fullInverse.numericalFailure",
                    "Cn coefficient computation failed");
  }
  for (int k = 0; k < count; ++k) {
    if (core::inverse::qSpecCirc(state, qspecs[static_cast<std::size_t>(k)],
                                 prepared.iacqsp)
            .isErr()) {
      return failVoid(ErrorCategory::numericalFailure,
                      "fullInverse.numericalFailure",
                      "Target-Q generation failed");
    }
  }

  inv.shared.circle = state.circle;
  compiledDesign = prepared.canonical;
  inv.shared.qspecs = std::move(qspecs);
  inv.shared.nqsp = count;
  inv.shared.iacqsp = prepared.iacqsp;
  inv.validity.qspec = session::QSpecValidity::present;
  inv.validity.qspecOrigin = session::QSpecOrigin::menuEdits;
  return Result<void>::ok();
}

Result<void> applyOperatingSpecificationValues(
    session::SessionComposition& session,
    InverseOperatingSpecificationKind kind,
    std::span<const double> values) {
  auto& inv = session.inverse;
  if (inv.shared.qspecs.empty() ||
      inv.shared.sspec.size() != static_cast<std::size_t>(inv.shared.nsp)) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.notInitialized",
                    "Inverse state is not initialized");
  }
  if (values.empty() || values.size() > maxFullInverseOperatingValues) {
    return failVoid(ErrorCategory::invalidArgument,
                    "fullInverse.invalidDefinition",
                    "One to five operating values are required");
  }
  for (const double value : values) {
    if (!std::isfinite(value)) {
      return failVoid(ErrorCategory::invalidArgument,
                      "fullInverse.nonFiniteParameter",
                      "Operating values must be finite");
    }
  }
  const bool alphaKind =
      kind == InverseOperatingSpecificationKind::alpha;
  const int iacqsp = alphaKind ? 1 : 2;
  const int count = static_cast<int>(values.size());

  core::inverse::FullInverseState state;
  state.circle = inv.shared.circle;
  state.minf = session.viscous.viscals.minf;
  state.qinf = session.operating.qinf;
  state.sspec = inv.shared.sspec;
  state.nsp = inv.shared.nsp;

  std::vector<core::inverse::QSpecDistribution> qspecs(
      static_cast<std::size_t>(count));
  for (int k = 0; k < count; ++k) {
    auto& distribution = qspecs[static_cast<std::size_t>(k)];
    distribution.s = state.sspec;
    const double value = values[static_cast<std::size_t>(k)];
    distribution.al = alphaKind ? value * kPi / 180.0 : 0.0;
    distribution.cl = alphaKind ? 0.0 : value;
    if (core::inverse::qSpecCirc(state, distribution, iacqsp).isErr()) {
      return failVoid(ErrorCategory::numericalFailure,
                      "fullInverse.numericalFailure",
                      "Target-Q generation failed");
    }
  }
  inv.shared.qspecs = std::move(qspecs);
  inv.shared.nqsp = count;
  inv.shared.iacqsp = iacqsp;
  inv.validity.qspec = session::QSpecValidity::present;
  inv.validity.qspecOrigin = session::QSpecOrigin::menuEdits;
  return Result<void>::ok();
}

bool sameOperatingSpecification(
    const session::SessionComposition& session,
    InverseOperatingSpecificationKind kind,
    std::span<const double> values) {
  const auto& inv = session.inverse;
  const int expected = kind == InverseOperatingSpecificationKind::alpha ? 1 : 2;
  if (inv.shared.iacqsp != expected ||
      inv.shared.qspecs.size() != values.size()) {
    return false;
  }
  for (std::size_t k = 0; k < values.size(); ++k) {
    const auto& d = inv.shared.qspecs[k];
    if (kind == InverseOperatingSpecificationKind::alpha) {
      if (d.al != values[k] * kPi / 180.0) {
        return false;
      }
    } else if (d.cl != values[k]) {
      return false;
    }
  }
  return true;
}

double linearCpAt(const std::vector<InverseCpPoint>& side, double x) {
  if (side.empty()) {
    return 0.0;
  }
  const auto position = std::lower_bound(
      side.begin(), side.end(), x, [](const InverseCpPoint& point, double value) {
        return point.xOverChord < value;
      });
  if (position == side.begin()) {
    return side.front().pressureCoefficient;
  }
  if (position == side.end()) {
    return side.back().pressureCoefficient;
  }
  if (position->xOverChord == x) {
    return position->pressureCoefficient;
  }
  const auto previous = std::prev(position);
  const double span = position->xOverChord - previous->xOverChord;
  const double t = (x - previous->xOverChord) / span;
  return previous->pressureCoefficient +
         t * (position->pressureCoefficient - previous->pressureCoefficient);
}

// The Cp-to-Q conversion evaluates the target with the canonical Cp spline.
// Near the leading edge that spline can overshoot the stagnation Cp because
// the fixed stagnation anchor and the adjacent analysis node differ sharply.
// Pre-resampling with linear interpolation on the exact sampling stations
// keeps every evaluated Cp at or below the analysis value, so only the single
// leading-edge stagnation produces Q = 0 and the MDES nose stays regular.
Result<InverseCpTarget> resampleCpTargetToSamples(
    const InverseCpTarget& target,
    std::span<const InverseCpSampleLocation> samples) {
  const Result<void> structure = validateInverseCpTargetStructure(target);
  if (structure.isErr()) {
    return Result<InverseCpTarget>::fail(structure.error());
  }
  std::vector<double> upperX;
  std::vector<double> lowerX;
  for (const InverseCpSampleLocation& sample : samples) {
    if (sample.side == InverseCpSide::upper) {
      upperX.push_back(sample.xOverChord);
    } else {
      lowerX.push_back(sample.xOverChord);
    }
  }
  const auto normalize = [](std::vector<double>& values) {
    values.push_back(0.0);
    values.push_back(1.0);
    std::sort(values.begin(), values.end());
    values.erase(std::unique(values.begin(), values.end()), values.end());
  };
  normalize(upperX);
  normalize(lowerX);
  InverseCpTarget resampled;
  resampled.upper.reserve(upperX.size());
  for (const double x : upperX) {
    resampled.upper.push_back(
        InverseCpPoint{x, linearCpAt(target.upper, x)});
  }
  resampled.lower.reserve(lowerX.size());
  for (const double x : lowerX) {
    resampled.lower.push_back(
        InverseCpPoint{x, linearCpAt(target.lower, x)});
  }
  const Result<void> resampledStructure =
      validateInverseCpTargetStructure(resampled);
  if (resampledStructure.isErr()) {
    return Result<InverseCpTarget>::fail(resampledStructure.error());
  }
  return Result<InverseCpTarget>::ok(std::move(resampled));
}

Result<geometry::AirfoilGeometry> geometryFromBuffer(
    const session::SessionComposition& session) {
  const auto& buffer = session.geometry.buffer;
  if (buffer.x.size() != buffer.y.size() || buffer.x.size() < 2) {
    return Result<geometry::AirfoilGeometry>::fail(
        makeError(ErrorCategory::internal, "fullInverse.internal",
                  "Result buffer geometry is inconsistent"));
  }
  std::vector<Point2D> points;
  points.reserve(buffer.x.size());
  for (std::size_t i = 0; i < buffer.x.size(); ++i) {
    if (!std::isfinite(buffer.x[i]) || !std::isfinite(buffer.y[i])) {
      return Result<geometry::AirfoilGeometry>::fail(
          makeError(ErrorCategory::numericalFailure,
                    "fullInverse.numericalFailure",
                    "Result geometry contains non-finite coordinates"));
    }
    points.push_back(Point2D{buffer.x[i], buffer.y[i]});
  }
  geometry::AirfoilGeometry geometry;
  if (!geometry.assign(buffer.name, points).success()) {
    return Result<geometry::AirfoilGeometry>::fail(
        makeError(ErrorCategory::internal, "fullInverse.internal",
                  "Result geometry assignment failed"));
  }
  return Result<geometry::AirfoilGeometry>::ok(std::move(geometry));
}

FullInverseDiagnostics diagnosticsFromMapgen(
    const core::inverse::MapgenDiagnostics& mapgen) {
  FullInverseDiagnostics diagnostics;
  diagnostics.iterations = mapgen.iterations.size();
  if (!mapgen.iterations.empty()) {
    diagnostics.maxCoefficientIncrement = mapgen.iterations.back().dcnMax;
  }
  diagnostics.status = mapgen.converged
                           ? InverseConvergenceStatus::converged
                           : InverseConvergenceStatus::notConverged;
  return diagnostics;
}

Result<void> commandStatus(session::MdesCommandStatus status,
                           const char* what) {
  switch (status) {
    case session::MdesCommandStatus::ok:
      return Result<void>::ok();
    case session::MdesCommandStatus::notInitialized:
      return failVoid(ErrorCategory::invalidState, "fullInverse.notInitialized",
                      std::string{what} + ": inverse state is not initialized");
    case session::MdesCommandStatus::invalidState:
      return failVoid(ErrorCategory::invalidState, "fullInverse.operationFailed",
                      std::string{what} + ": invalid inverse state");
  }
  return failVoid(ErrorCategory::internal, "fullInverse.internal",
                  "Unknown MDES command status");
}

// Owning snapshot of the dirty-relevant inverse state.
struct Snapshot {
  std::vector<double> values;
  bool hasResult{false};
  std::string resultName;
  std::vector<Point2D> resultPoints;
  std::size_t iterations{0};
  double maxCoefficientIncrement{0.0};
  InverseConvergenceStatus status{InverseConvergenceStatus::notRun};
};

Snapshot makeSnapshot(
    const session::SessionComposition& session,
    const InverseTargetDistribution& designDistribution,
    FullInverseDesignInputState designInputState,
    const std::optional<FullInverseDesignResult>& result) {
  Snapshot snapshot;
  const auto& inv = session.inverse;
  auto push = [&snapshot](double value) { snapshot.values.push_back(value); };

  push(static_cast<double>(inv.shared.nqsp));
  push(static_cast<double>(inv.shared.iacqsp));
  push(inv.shared.algam);
  push(inv.shared.clgam);
  push(inv.shared.cmgam);
  push(static_cast<double>(inv.shared.nsp));
  push(inv.shared.ssple);
  for (const double value : inv.shared.sspec) {
    push(value);
  }
  for (const double value : inv.shared.qgamm) {
    push(value);
  }
  push(designInputState == FullInverseDesignInputState::active ? 0.0 : 1.0);
  for (const auto& point : designDistribution.points) {
    push(point.incompressibleVelocityRatio);
  }
  for (const auto& distribution : inv.shared.qspecs) {
    push(distribution.al);
    push(distribution.cl);
    push(distribution.cm);
    for (const double value : distribution.q) {
      push(value);
    }
  }
  push(inv.flags.lqSym ? 1.0 : 0.0);
  push(inv.flags.lqSlop ? 1.0 : 0.0);
  push(static_cast<double>(inv.shared.target.iq1));
  push(static_cast<double>(inv.shared.target.iq2));
  push(inv.shared.target.liqset ? 1.0 : 0.0);
  push(inv.shared.circle.dzte.real());
  push(inv.shared.circle.dzte.imag());
  push(inv.shared.circle.agte);
  for (const auto& coefficient : inv.shared.circle.coeff.cn) {
    push(coefficient.real());
    push(coefficient.imag());
  }

  snapshot.hasResult = result.has_value();
  if (result.has_value()) {
    snapshot.iterations = result->diagnostics.iterations;
    snapshot.maxCoefficientIncrement =
        result->diagnostics.maxCoefficientIncrement;
    snapshot.status = result->diagnostics.status;
    snapshot.resultName = std::string{result->geometry.name()};
    const auto coordinates = result->geometry.coordinates();
    snapshot.resultPoints.assign(coordinates.begin(), coordinates.end());
  }
  return snapshot;
}

bool samePoints(const std::vector<Point2D>& left,
                const std::vector<Point2D>& right) {
  if (left.size() != right.size()) {
    return false;
  }
  for (std::size_t i = 0; i < left.size(); ++i) {
    if (left[i].x != right[i].x || left[i].y != right[i].y) {
      return false;
    }
  }
  return true;
}

bool sameSnapshot(const Snapshot& left, const Snapshot& right) {
  return left.values == right.values && left.hasResult == right.hasResult &&
         left.resultName == right.resultName &&
         samePoints(left.resultPoints, right.resultPoints) &&
         left.iterations == right.iterations &&
         left.maxCoefficientIncrement == right.maxCoefficientIncrement &&
         left.status == right.status;
}

}  // namespace

class FullInverseDesignWorkspace::Impl {
 public:
  geometry::AirfoilGeometry source;
  PanelingOptions paneling;
  std::optional<double> operatingAlphaDegrees;
  bool hasSource{false};
  session::SessionComposition composition;
  std::optional<FullInverseDesignResult> result;
  FullInverseDiagnostics diagnostics;
  InverseTargetDistribution designDistribution;
  FullInverseDesignInputState designInputState{
      FullInverseDesignInputState::active};
  Snapshot checkpoint;

  void invalidateResult() {
    result.reset();
    diagnostics = {};
  }

  [[nodiscard]] Snapshot snapshot() const {
    return makeSnapshot(composition, designDistribution, designInputState,
                        result);
  }
};

FullInverseDesignWorkspace::FullInverseDesignWorkspace()
    : impl_(std::make_unique<Impl>()) {}

FullInverseDesignWorkspace::~FullInverseDesignWorkspace() = default;

FullInverseDesignWorkspace::FullInverseDesignWorkspace(
    FullInverseDesignWorkspace&&) noexcept = default;

FullInverseDesignWorkspace& FullInverseDesignWorkspace::operator=(
    FullInverseDesignWorkspace&&) noexcept = default;

Result<void> FullInverseDesignWorkspace::adopt(FullInverseDesignSetup setup) {
  Result<session::SessionComposition> built =
      buildInitializedComposition(setup.geometry, setup.paneling,
                                  setup.operatingAlphaDegrees);
  if (built.isErr()) {
    return Result<void>::fail(built.error());
  }
  impl_->source = std::move(setup.geometry);
  impl_->paneling = setup.paneling;
  impl_->operatingAlphaDegrees = setup.operatingAlphaDegrees;
  impl_->composition = std::move(built.value());
  impl_->designDistribution = currentDesignDistribution(impl_->composition);
  impl_->designInputState = FullInverseDesignInputState::active;
  impl_->hasSource = true;
  impl_->invalidateResult();
  impl_->checkpoint = impl_->snapshot();
  return Result<void>::ok();
}

bool FullInverseDesignWorkspace::hasGeometry() const noexcept {
  return impl_->hasSource;
}

const geometry::AirfoilGeometry&
FullInverseDesignWorkspace::sourceGeometry() const noexcept {
  return impl_->source;
}

PanelingOptions FullInverseDesignWorkspace::panelingOptions() const {
  return impl_->paneling;
}

InverseTargetDistribution FullInverseDesignWorkspace::currentDistribution()
    const {
  InverseTargetDistribution distribution;
  const auto& inv = impl_->composition.inverse;
  const std::size_t count =
      std::min(inv.shared.sspec.size(), inv.shared.qgamm.size());
  distribution.points.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    distribution.points.push_back(
        InverseTargetPoint{inv.shared.sspec[i], inv.shared.qgamm[i]});
  }
  return distribution;
}

FullInverseDesignDefinition FullInverseDesignWorkspace::designDefinition()
    const {
  FullInverseDesignDefinition definition;
  const auto& inv = impl_->composition.inverse;
  definition.operatingKind =
      inv.shared.iacqsp == 2
          ? InverseOperatingSpecificationKind::liftCoefficient
          : InverseOperatingSpecificationKind::alpha;
  for (const auto& distribution : inv.shared.qspecs) {
    definition.operatingValues.push_back(
        definition.operatingKind == InverseOperatingSpecificationKind::alpha
            ? distribution.al * 180.0 / kPi
            : distribution.cl);
  }
  definition.designDistribution = impl_->designDistribution;
  return definition;
}

FullInverseOperatingSnapshot
FullInverseDesignWorkspace::derivedOperatingDistributions() const {
  FullInverseOperatingSnapshot snapshot;
  const auto& inv = impl_->composition.inverse;
  snapshot.kind =
      inv.shared.iacqsp == 2
          ? InverseOperatingSpecificationKind::liftCoefficient
          : InverseOperatingSpecificationKind::alpha;
  snapshot.distributions.reserve(inv.shared.qspecs.size());
  for (const auto& distribution : inv.shared.qspecs) {
    FullInverseOperatingDistribution derived;
    derived.operatingValue =
        snapshot.kind == InverseOperatingSpecificationKind::alpha
            ? distribution.al * 180.0 / kPi
            : distribution.cl;
    derived.distribution =
        distributionFromGrid(distribution.s, distribution.q);
    snapshot.distributions.push_back(std::move(derived));
  }
  return snapshot;
}

FullInverseDesignInputState
FullInverseDesignWorkspace::designInputState() const noexcept {
  return impl_->designInputState;
}

std::optional<FullInverseOperatingDistribution>
FullInverseDesignWorkspace::effectiveOperatingDistribution() const {
  const auto& inv = impl_->composition.inverse;
  if (inv.shared.qspecs.empty() ||
      inv.shared.sspec.size() != static_cast<std::size_t>(inv.shared.nsp)) {
    return std::nullopt;
  }
  const auto& first = inv.shared.qspecs.front();
  FullInverseOperatingDistribution effective;
  effective.operatingValue =
      inv.shared.iacqsp == 2 ? first.cl : first.al * 180.0 / kPi;
  effective.distribution = distributionFromGrid(first.s, first.q);
  return effective;
}

Result<FullInverseCpSnapshot> FullInverseDesignWorkspace::cpSnapshot(
    const InverseCpConversionContext& context) const {
  if (!impl_->hasSource) {
    return Result<FullInverseCpSnapshot>::fail(
        makeError(ErrorCategory::invalidState, "fullInverse.noGeometry",
                  "No geometry has been adopted"));
  }
  const session::InverseCpSamplingGrid sampling =
      session::buildInverseCpSamplingGrid(impl_->composition);
  if (!sampling.ok) {
    return Result<FullInverseCpSnapshot>::fail(
        makeError(ErrorCategory::invalidState, "fullInverse.cpSamplingFailed",
                  sampling.message));
  }
  const Result<InverseCpStagnationAnchor> anchor =
      validateInverseCpSamplingGrid(sampling.samples, context);
  if (anchor.isErr()) {
    return Result<FullInverseCpSnapshot>::fail(anchor.error());
  }

  const auto& shared = impl_->composition.inverse.shared;
  const Result<std::vector<double>> currentQ = session::resampleQToCpGrid(
      shared.qgamm, shared.sspec, sampling.samples, true);
  if (currentQ.isErr()) {
    return Result<FullInverseCpSnapshot>::fail(currentQ.error());
  }
  const Result<InverseCpTarget> currentCp = inverseQToCpTarget(
      session::distributionOnCpGrid(sampling.samples, currentQ.value()), sampling.samples,
      context);
  if (currentCp.isErr()) {
    return Result<FullInverseCpSnapshot>::fail(currentCp.error());
  }

  InverseTargetDistribution targetDistribution;
  if (impl_->designInputState == FullInverseDesignInputState::active) {
    targetDistribution = impl_->designDistribution;
  } else {
    const std::optional<FullInverseOperatingDistribution> effective =
        effectiveOperatingDistribution();
    if (!effective.has_value()) {
      return Result<FullInverseCpSnapshot>::fail(
          makeError(ErrorCategory::invalidState,
                    "fullInverse.cpSnapshotUnavailable",
                    "The effective operating distribution is not available"));
    }
    targetDistribution = effective->distribution;
  }
  std::vector<double> targetS;
  std::vector<double> targetQ;
  targetS.reserve(targetDistribution.points.size());
  targetQ.reserve(targetDistribution.points.size());
  for (const InverseTargetPoint& point : targetDistribution.points) {
    targetS.push_back(point.normalizedArcLength);
    targetQ.push_back(point.incompressibleVelocityRatio);
  }
  const Result<std::vector<double>> targetOnGrid =
      session::resampleQToCpGrid(targetQ, targetS, sampling.samples, false);
  if (targetOnGrid.isErr()) {
    return Result<FullInverseCpSnapshot>::fail(targetOnGrid.error());
  }
  const Result<InverseCpTarget> targetCp = inverseQToCpTarget(
      session::distributionOnCpGrid(sampling.samples, targetOnGrid.value()),
      sampling.samples, context);
  if (targetCp.isErr()) {
    return Result<FullInverseCpSnapshot>::fail(targetCp.error());
  }

  FullInverseCpSnapshot snapshot;
  snapshot.current = currentCp.value();
  snapshot.effectiveTarget = targetCp.value();
  snapshot.stagnation = anchor.value();
  snapshot.designInputState = impl_->designInputState;
  if (!session::addSharedLeadingEdgePoint(snapshot.current) ||
      !session::addSharedLeadingEdgePoint(snapshot.effectiveTarget)) {
    return Result<FullInverseCpSnapshot>::fail(
        makeError(ErrorCategory::invalidState,
                  "fullInverse.cpSnapshotUnavailable",
                  "The Cp snapshot has no leading-edge point"));
  }
  return Result<FullInverseCpSnapshot>::ok(std::move(snapshot));
}

Result<void> FullInverseDesignWorkspace::setCpDesignTarget(
    const InverseCpTarget& target,
    const InverseCpConversionContext& context) {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.noGeometry",
                    "No geometry has been adopted");
  }
  const session::InverseCpSamplingGrid sampling =
      session::buildInverseCpSamplingGrid(impl_->composition);
  if (!sampling.ok) {
    return failVoid(ErrorCategory::invalidState,
                    "fullInverse.cpSamplingFailed", sampling.message);
  }
  const Result<InverseTargetDistribution> canonical =
      inverseCpTargetToQ(target, sampling.samples, context);
  if (canonical.isErr()) {
    return Result<void>::fail(canonical.error());
  }
  // The canonical Cp spline reproduces the source profile exactly. Only when
  // it overshoots the stagnation Cp near the leading edge does a
  // non-stagnation sample quantize to Q = 0, which makes low-Cl MDES designs
  // singular. In that case fall back to a linear resample on the exact
  // sampling stations; otherwise keep the canonical conversion untouched.
  bool spuriousZero = false;
  for (std::size_t index = 0; index < sampling.samples.size(); ++index) {
    // The shared leading-edge station (x/c = 0) is allowed to carry Q = 0 on
    // either side; only a non-stagnation zero further aft is an overshoot
    // artifact that breaks the MDES nose.
    if (sampling.samples[index].xOverChord > 0.0 &&
        sampling.samples[index].qSign != InverseQSign::stagnation &&
        canonical.value().points[index].incompressibleVelocityRatio == 0.0) {
      spuriousZero = true;
    }
  }
  InverseTargetDistribution converted = canonical.value();
  if (spuriousZero) {
    const Result<InverseCpTarget> aligned =
        resampleCpTargetToSamples(target, sampling.samples);
    if (aligned.isErr()) {
      return Result<void>::fail(aligned.error());
    }
    const Result<InverseTargetDistribution> linear =
        inverseCpTargetToQ(aligned.value(), sampling.samples, context);
    if (linear.isErr()) {
      return Result<void>::fail(linear.error());
    }
    converted = linear.value();
  }
  FullInverseDesignDefinition definition = designDefinition();
  if (definition.operatingValues.empty() ||
      definition.operatingValues.size() > maxFullInverseOperatingValues) {
    return failVoid(ErrorCategory::invalidState,
                    "fullInverse.invalidDefinition",
                    "No valid operating specification is available");
  }
  definition.designDistribution = std::move(converted);
  return setDesignDefinition(definition);
}

Result<void> FullInverseDesignWorkspace::seedInitialCpTarget(
    const InverseCpTarget& target,
    const InverseCpConversionContext& context,
    FullInverseInitialTarget initialTarget) {
  const Result<FullInverseCpSnapshot> snapshot = cpSnapshot(context);
  if (snapshot.isErr()) {
    return Result<void>::fail(snapshot.error());
  }
  // Validate the transferred Analysis Cp against the workspace sampling anchor
  // so an invalid external distribution still fails atomically.
  const Result<InverseCpTarget> normalized =
      inverseCpTargetWithStagnationAnchor(target, snapshot.value().stagnation);
  if (normalized.isErr()) {
    return Result<void>::fail(normalized.error());
  }
  const Result<void> range =
      validateInverseCpTarget(normalized.value(), context);
  if (range.isErr()) {
    return Result<void>::fail(range.error());
  }
  if (initialTarget == FullInverseInitialTarget::transferredCp) {
    // Use the original transferred Cp (for example a viscous Analysis Cp) as
    // the design target. The current Qspec is left untouched so the editor
    // shows the current inviscid state against the requested target.
    const Result<void> design =
        setCpDesignTarget(normalized.value(), context);
    if (design.isErr()) {
      return design;
    }
  } else {
    // The adopted workspace already owns the source solution Qspec at the
    // selected operating point. Using that exact Qspec as the initial design
    // target reproduces the source geometry for an unchanged Cp; converting the
    // Cp through a spline would shift the profile and can create a spurious
    // leading-edge Q = 0. Only later Cp edits go through setCpDesignTarget.
    FullInverseDesignDefinition definition = designDefinition();
    definition.designDistribution =
        currentDesignDistribution(impl_->composition);
    const Result<void> design = setDesignDefinition(definition);
    if (design.isErr()) {
      return design;
    }
  }
  // The initial seeded state is a clean checkpoint, not a user edit.
  impl_->checkpoint = impl_->snapshot();
  return Result<void>::ok();
}

Result<void> FullInverseDesignWorkspace::setOperatingSpecification(
    InverseOperatingSpecificationKind kind, std::span<const double> values) {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.noGeometry",
                    "No geometry has been adopted");
  }
  session::SessionComposition candidate = impl_->composition;
  const Result<void> status =
      applyOperatingSpecificationValues(candidate, kind, values);
  if (status.isErr()) {
    return status;
  }
  impl_->composition = std::move(candidate);
  return Result<void>::ok();
}

Result<void>
FullInverseDesignWorkspace::useEffectiveOperatingDistributionAsDesign() {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.noGeometry",
                    "No geometry has been adopted");
  }
  const auto effective = effectiveOperatingDistribution();
  if (!effective.has_value()) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.notInitialized",
                    "Effective operating distribution is not available");
  }
  FullInverseDesignDefinition definition = designDefinition();
  definition.designDistribution = effective->distribution;
  definition.operatingKind = impl_->composition.inverse.shared.iacqsp == 2
                                 ? InverseOperatingSpecificationKind::liftCoefficient
                                 : InverseOperatingSpecificationKind::alpha;
  definition.operatingValues = {effective->operatingValue};
  session::SessionComposition candidate = impl_->composition;
  auto prepared = prepareDesignDefinition(candidate, definition);
  if (prepared.isErr()) {
    return Result<void>::fail(prepared.error());
  }
  InverseTargetDistribution compiledDesign;
  const Result<void> applied =
      compilePreparedDesign(candidate, prepared.value(), compiledDesign);
  if (applied.isErr()) {
    return applied;
  }
  impl_->composition = std::move(candidate);
  impl_->designDistribution = std::move(compiledDesign);
  impl_->designInputState = FullInverseDesignInputState::active;
  impl_->invalidateResult();
  return Result<void>::ok();
}

InverseTargetSegment FullInverseDesignWorkspace::targetSegment() const {
  const auto& target = impl_->composition.inverse.shared.target;
  InverseTargetSegment segment;
  if (target.iq1 >= 0) {
    segment.firstIndex = static_cast<std::size_t>(target.iq1);
  }
  if (target.iq2 >= 0) {
    segment.lastIndex = static_cast<std::size_t>(target.iq2);
  }
  return segment;
}

bool FullInverseDesignWorkspace::hasResult() const noexcept {
  return impl_->result.has_value();
}

std::optional<FullInverseDesignResult> FullInverseDesignWorkspace::result()
    const {
  return impl_->result;
}

FullInverseDiagnostics FullInverseDesignWorkspace::diagnostics() const {
  return impl_->diagnostics;
}

bool FullInverseDesignWorkspace::isDirty() const {
  if (!impl_->hasSource) {
    return false;
  }
  return !sameSnapshot(impl_->snapshot(), impl_->checkpoint);
}

Result<void> FullInverseDesignWorkspace::setDesignDefinition(
    const FullInverseDesignDefinition& definition) {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.noGeometry",
                    "No geometry has been adopted");
  }
  session::SessionComposition candidate = impl_->composition;
  auto prepared = prepareDesignDefinition(candidate, definition);
  if (prepared.isErr()) {
    return Result<void>::fail(prepared.error());
  }
  const bool designChanged =
      !sameDesignDistribution(impl_->designDistribution,
                              prepared.value().canonical);
  if (!designChanged) {
    if (sameOperatingSpecification(candidate, definition.operatingKind,
                                   definition.operatingValues)) {
      return Result<void>::ok();
    }
    const Result<void> operating = applyOperatingSpecificationValues(
        candidate, definition.operatingKind, definition.operatingValues);
    if (operating.isErr()) {
      return operating;
    }
    impl_->composition = std::move(candidate);
    return Result<void>::ok();
  }
  InverseTargetDistribution compiledDesign;
  const Result<void> applied = compilePreparedDesign(
      candidate, prepared.value(), compiledDesign);
  if (applied.isErr()) {
    return applied;
  }
  impl_->composition = std::move(candidate);
  impl_->designDistribution = std::move(compiledDesign);
  impl_->designInputState = FullInverseDesignInputState::active;
  impl_->invalidateResult();
  return Result<void>::ok();
}

Result<void>
FullInverseDesignWorkspace::resetDesignDistributionToCurrent() {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.noGeometry",
                    "No geometry has been adopted");
  }
  session::SessionComposition candidate = impl_->composition;
  const Result<void> status =
      commandStatus(session::mdesQspecReset(candidate), "QSET");
  if (status.isErr()) {
    return status;
  }
  impl_->designDistribution = currentDesignDistribution(candidate);
  impl_->designInputState = FullInverseDesignInputState::active;
  impl_->composition = std::move(candidate);
  impl_->invalidateResult();
  return Result<void>::ok();
}

Result<void> FullInverseDesignWorkspace::setSymmetry(bool enabled) {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.noGeometry",
                    "No geometry has been adopted");
  }
  session::SessionComposition candidate = impl_->composition;
  if (candidate.inverse.flags.lqSym != enabled) {
    bool newState = false;
    const Result<void> status = commandStatus(
        session::mdesToggleSymmetry(candidate, newState), "SYMM");
    if (status.isErr()) {
      return status;
    }
    if (enabled) {
      impl_->designInputState =
          FullInverseDesignInputState::supersededByCompiledState;
    }
  }
  impl_->composition = std::move(candidate);
  impl_->invalidateResult();
  return Result<void>::ok();
}

Result<void> FullInverseDesignWorkspace::setTrailingEdgeGap(double dx,
                                                            double dy) {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.noGeometry",
                    "No geometry has been adopted");
  }
  if (!std::isfinite(dx) || !std::isfinite(dy)) {
    return failVoid(ErrorCategory::invalidArgument,
                    "fullInverse.nonFiniteParameter",
                    "Trailing-edge gap must be finite");
  }
  session::SessionComposition candidate = impl_->composition;
  const Result<void> status =
      commandStatus(session::mdesSetTeGap(candidate, dx, dy), "TGAP");
  if (status.isErr()) {
    return status;
  }
  impl_->composition = std::move(candidate);
  impl_->invalidateResult();
  return Result<void>::ok();
}

Result<void> FullInverseDesignWorkspace::setTrailingEdgeAngle(
    double degrees) {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.noGeometry",
                    "No geometry has been adopted");
  }
  if (!std::isfinite(degrees)) {
    return failVoid(ErrorCategory::invalidArgument,
                    "fullInverse.nonFiniteParameter",
                    "Trailing-edge angle must be finite");
  }
  session::SessionComposition candidate = impl_->composition;
  const Result<void> status =
      commandStatus(session::mdesSetTeAngle(candidate, degrees), "TANG");
  if (status.isErr()) {
    return status;
  }
  impl_->composition = std::move(candidate);
  impl_->invalidateResult();
  return Result<void>::ok();
}

Result<void> FullInverseDesignWorkspace::setTargetSegment(
    std::size_t firstIndex, std::size_t lastIndex) {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.noGeometry",
                    "No geometry has been adopted");
  }
  const int nsp = impl_->composition.inverse.shared.nsp;
  if (nsp < 2) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.notInitialized",
                    "Inverse state is not initialized");
  }
  if (firstIndex >= lastIndex ||
      lastIndex >= static_cast<std::size_t>(nsp)) {
    return failVoid(ErrorCategory::invalidArgument,
                    "fullInverse.invalidSegment",
                    "Segment bounds must be distinct and inside 0..nsp-1");
  }
  session::SessionComposition candidate = impl_->composition;
  const core::Status status = core::inverse::setTargetSegment(
      candidate.inverse.shared.target, static_cast<int>(firstIndex),
      static_cast<int>(lastIndex), nsp);
  if (status.isErr()) {
    return failVoid(ErrorCategory::invalidArgument,
                    "fullInverse.invalidSegment", status.error().message);
  }
  impl_->composition = std::move(candidate);
  return Result<void>::ok();
}

Result<void> FullInverseDesignWorkspace::clearTargetSegment() {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.noGeometry",
                    "No geometry has been adopted");
  }
  const int nsp = impl_->composition.inverse.shared.nsp;
  if (nsp < 2) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.notInitialized",
                    "Inverse state is not initialized");
  }
  session::SessionComposition candidate = impl_->composition;
  candidate.inverse.shared.target.iq1 = 0;
  candidate.inverse.shared.target.iq2 = nsp - 1;
  candidate.inverse.shared.target.liqset = false;
  impl_->composition = std::move(candidate);
  return Result<void>::ok();
}

Result<void> FullInverseDesignWorkspace::smoothTargetSegment() {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.noGeometry",
                    "No geometry has been adopted");
  }
  session::SessionComposition candidate = impl_->composition;
  const FullInverseDesignDefinition current = designDefinition();
  core::inverse::QSpecDistribution design;
  design.s = candidate.inverse.shared.sspec;
  design.q.reserve(current.designDistribution.points.size());
  for (const auto& point : current.designDistribution.points) {
    design.q.push_back(point.incompressibleVelocityRatio);
  }
  design.qp.assign(design.q.size(), 0.0);
  if (design.s.size() != design.q.size()) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.notInitialized",
                    "Design distribution is not initialized");
  }
  const auto smoothed = core::inverse::smooQ(
      design, candidate.inverse.shared.target.iq1,
      candidate.inverse.shared.target.iq2, candidate.inverse.flags.lqSlop);
  if (smoothed.isErr()) {
    return failVoid(ErrorCategory::invalidArgument,
                    "fullInverse.invalidSegment", smoothed.error().message);
  }
  FullInverseDesignDefinition definition = current;
  definition.designDistribution = distributionFromGrid(design.s, design.q);
  auto prepared = prepareDesignDefinition(candidate, definition);
  if (prepared.isErr()) {
    return Result<void>::fail(prepared.error());
  }
  InverseTargetDistribution compiledDesign;
  const Result<void> applied = compilePreparedDesign(
      candidate, prepared.value(), compiledDesign);
  if (applied.isErr()) {
    return applied;
  }
  impl_->composition = std::move(candidate);
  impl_->designDistribution = std::move(compiledDesign);
  impl_->designInputState = FullInverseDesignInputState::active;
  impl_->invalidateResult();
  return Result<void>::ok();
}

Result<void> FullInverseDesignWorkspace::applyTargetFilter() {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.noGeometry",
                    "No geometry has been adopted");
  }
  session::SessionComposition candidate = impl_->composition;
  session::MdesSpectrumReport report;
  const Result<void> status =
      commandStatus(session::mdesApplyFilter(candidate, report), "FILT");
  if (status.isErr()) {
    return status;
  }
  impl_->designInputState =
      FullInverseDesignInputState::supersededByCompiledState;
  impl_->composition = std::move(candidate);
  impl_->invalidateResult();
  return Result<void>::ok();
}

Result<void> FullInverseDesignWorkspace::setSlopeMatching(bool enabled) {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.noGeometry",
                    "No geometry has been adopted");
  }
  session::SessionComposition candidate = impl_->composition;
  if (candidate.inverse.flags.lqSlop != enabled) {
    (void)session::mdesToggleSlopeMatch(candidate);
  }
  impl_->composition = std::move(candidate);
  return Result<void>::ok();
}

Result<std::vector<FullInverseCoefficientRow>>
FullInverseDesignWorkspace::coefficientSpectrum() const {
  session::MdesDumpData data;
  const session::MdesDumpStatus status =
      session::currentMdesCnDumpData(impl_->composition, data);
  if (status != session::MdesDumpStatus::available) {
    return Result<std::vector<FullInverseCoefficientRow>>::fail(
        makeError(ErrorCategory::invalidState, "fullInverse.notInitialized",
                  "Coefficient spectrum is not available"));
  }
  std::vector<FullInverseCoefficientRow> rows;
  rows.reserve(data.rows.size());
  for (const auto& row : data.rows) {
    rows.push_back(FullInverseCoefficientRow{
        static_cast<std::size_t>(row.m), row.cnReal, row.cnImag, row.piqReal,
        row.piqImag});
  }
  return Result<std::vector<FullInverseCoefficientRow>>::ok(std::move(rows));
}

Result<FullInverseDesignResult> FullInverseDesignWorkspace::perturbAndExecute(
    std::size_t modeIndex, double realIncrement, double imaginaryIncrement) {
  return perturbAndExecute(modeIndex, realIncrement, imaginaryIncrement,
                           InverseExecutionControl{});
}

Result<FullInverseDesignResult> FullInverseDesignWorkspace::perturbAndExecute(
    std::size_t modeIndex, double realIncrement, double imaginaryIncrement,
    const InverseExecutionControl& control) {
  if (!impl_->hasSource) {
    return Result<FullInverseDesignResult>::fail(
        makeError(ErrorCategory::invalidState, "fullInverse.noGeometry",
                  "No geometry has been adopted"));
  }
  if (cancelRequested(control)) {
    return Result<FullInverseDesignResult>::fail(cancellationError());
  }
  if (!std::isfinite(realIncrement) || !std::isfinite(imaginaryIncrement)) {
    return Result<FullInverseDesignResult>::fail(
        makeError(ErrorCategory::invalidArgument,
                  "fullInverse.nonFiniteParameter",
                  "Perturbation increments must be finite"));
  }
  session::SessionComposition candidate = impl_->composition;
  const int mc = candidate.inverse.shared.circle.grid.mc;
  if (mc < 1 || modeIndex >= static_cast<std::size_t>(mc)) {
    return Result<FullInverseDesignResult>::fail(
        makeError(ErrorCategory::invalidArgument,
                  "fullInverse.invalidCoefficientIndex",
                  "Coefficient index is outside 0..mc-1"));
  }
  const core::inverse::InverseIterationControl coreControl = makeInverseControl(
      control, InverseDesignPhase::fullInverseIteration, std::nullopt, true);
  session::MdesPerturbResult perturb;
  try {
    perturb = session::mdesPerturbCoefficientAndExecute(
        candidate, static_cast<int>(modeIndex) + 1, realIncrement,
        imaginaryIncrement, &coreControl);
  } catch (const std::exception&) {
    return Result<FullInverseDesignResult>::fail(callbackFailureError());
  } catch (...) {
    return Result<FullInverseDesignResult>::fail(callbackFailureError());
  }
  if (perturb.status == session::MdesPerturbStatus::cancelled) {
    return Result<FullInverseDesignResult>::fail(cancellationError());
  }
  if (perturb.status != session::MdesPerturbStatus::ok) {
    const bool invalidIndex =
        perturb.status == session::MdesPerturbStatus::invalidIndex;
    const bool notInitialized =
        perturb.status == session::MdesPerturbStatus::notInitialized;
    return Result<FullInverseDesignResult>::fail(makeError(
        invalidIndex ? ErrorCategory::invalidArgument
                     : (notInitialized ? ErrorCategory::invalidState
                                       : ErrorCategory::numericalFailure),
        invalidIndex ? "fullInverse.invalidCoefficientIndex"
                     : (notInitialized ? "fullInverse.notInitialized"
                                       : "fullInverse.numericalFailure"),
        perturb.message));
  }
  const Result<void> derived = rebuildDerivedQspec(candidate);
  if (derived.isErr()) {
    return Result<FullInverseDesignResult>::fail(derived.error());
  }
  Result<geometry::AirfoilGeometry> geometry = geometryFromBuffer(candidate);
  if (geometry.isErr()) {
    return Result<FullInverseDesignResult>::fail(geometry.error());
  }
  FullInverseDesignResult result;
  result.geometry = std::move(geometry.value());
  result.diagnostics = diagnosticsFromMapgen(perturb.execute.mapgen);
  impl_->designInputState =
      FullInverseDesignInputState::supersededByCompiledState;
  impl_->composition = std::move(candidate);
  impl_->result = result;
  impl_->diagnostics = result.diagnostics;
  return Result<FullInverseDesignResult>::ok(std::move(result));
}

Result<FullInverseDesignResult> FullInverseDesignWorkspace::execute() {
  return execute(InverseExecutionControl{});
}

Result<FullInverseDesignResult> FullInverseDesignWorkspace::execute(
    const InverseExecutionControl& control) {
  if (!impl_->hasSource) {
    return Result<FullInverseDesignResult>::fail(
        makeError(ErrorCategory::invalidState, "fullInverse.noGeometry",
                  "No geometry has been adopted"));
  }
  if (cancelRequested(control)) {
    return Result<FullInverseDesignResult>::fail(cancellationError());
  }
  const core::inverse::InverseIterationControl coreControl = makeInverseControl(
      control, InverseDesignPhase::fullInverseIteration, std::nullopt, true);
  session::SessionComposition candidate = impl_->composition;
  session::MdesExecuteResult executed;
  try {
    executed = session::executeMdesDesign(candidate, &coreControl);
  } catch (const std::exception&) {
    return Result<FullInverseDesignResult>::fail(callbackFailureError());
  } catch (...) {
    return Result<FullInverseDesignResult>::fail(callbackFailureError());
  }
  switch (executed.status) {
    case session::MdesExecuteStatus::ok:
      break;
    case session::MdesExecuteStatus::cancelled:
      return Result<FullInverseDesignResult>::fail(cancellationError());
    case session::MdesExecuteStatus::notInitialized:
      return Result<FullInverseDesignResult>::fail(
          makeError(ErrorCategory::invalidState, "fullInverse.notInitialized",
                    executed.message));
    case session::MdesExecuteStatus::coreError:
      return Result<FullInverseDesignResult>::fail(
          makeError(ErrorCategory::numericalFailure,
                    "fullInverse.numericalFailure", executed.message));
  }
  Result<geometry::AirfoilGeometry> geometry = geometryFromBuffer(candidate);
  if (geometry.isErr()) {
    return Result<FullInverseDesignResult>::fail(geometry.error());
  }
  FullInverseDesignResult result;
  result.geometry = std::move(geometry.value());
  result.diagnostics = diagnosticsFromMapgen(executed.mapgen);
  impl_->composition = std::move(candidate);
  impl_->result = result;
  impl_->diagnostics = result.diagnostics;
  return Result<FullInverseDesignResult>::ok(std::move(result));
}

Result<void> FullInverseDesignWorkspace::markClean() {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.noGeometry",
                    "No geometry has been adopted");
  }
  impl_->checkpoint = impl_->snapshot();
  return Result<void>::ok();
}

Result<void> FullInverseDesignWorkspace::resetToSource() {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "fullInverse.noGeometry",
                    "No geometry has been adopted");
  }
  Result<session::SessionComposition> built =
      buildInitializedComposition(impl_->source, impl_->paneling,
                                  impl_->operatingAlphaDegrees);
  if (built.isErr()) {
    return Result<void>::fail(built.error());
  }
  impl_->composition = std::move(built.value());
  impl_->designDistribution = currentDesignDistribution(impl_->composition);
  impl_->designInputState = FullInverseDesignInputState::active;
  impl_->invalidateResult();
  impl_->checkpoint = impl_->snapshot();
  return Result<void>::ok();
}

}  // namespace xfoil

// End: src/session/FullInverseDesignWorkspace.cpp
