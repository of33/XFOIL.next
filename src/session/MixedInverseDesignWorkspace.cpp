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

// File: src/session/MixedInverseDesignWorkspace.cpp
// Public Mixed Inverse (QDES) design workspace. All state mutations operate on
// a complete candidate SessionComposition and commit only after success; the
// QDES numerics are the existing session use cases and core kernels. No file,
// console or environment I/O is performed.

#include "xfoil/MixedInverseDesignWorkspace.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <exception>
#include <limits>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "xfoil/core/Result.h"
#include "xfoil/AnalysisConfig.h"
#include "xfoil/core/geometry/GeometryTypes.h"
#include "xfoil/core/inverse/QSpecKernels.h"
#include "xfoil/core/inviscid/Loads.h"
#include "xfoil/core/paneling/PanelingTypes.h"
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
                     "mixedInverse");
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
    double alphaDegrees) {
  session::SessionComposition candidate;

  const GeometrySetResult set = session::setGeometry(candidate, geometry);
  if (!set.success()) {
    const ErrorCategory category =
        set.error == GeometrySetError::tooManyPoints
            ? ErrorCategory::capacityExceeded
            : ErrorCategory::invalidArgument;
    return Result<session::SessionComposition>::fail(
        makeError(category, "mixedInverse.invalidGeometry", set.message));
  }

  if (!finitePanelingOptions(options)) {
    return Result<session::SessionComposition>::fail(
        makeError(ErrorCategory::invalidArgument,
                  "mixedInverse.invalidPaneling",
                  "Paneling parameters must be finite"));
  }
  if (options.panelCount < kMinPanelCount) {
    return Result<session::SessionComposition>::fail(
        makeError(ErrorCategory::invalidArgument,
                  "mixedInverse.invalidPaneling",
                  "Number of panel nodes must be at least 2"));
  }
  if (options.panelCount > kMaxPanelCount) {
    return Result<session::SessionComposition>::fail(
        makeError(ErrorCategory::capacityExceeded,
                  "mixedInverse.invalidPaneling",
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
                  "mixedInverse.invalidPaneling", stored.message));
  }

  const session::PanelingApplyResult applied = session::applyPaneling(candidate);
  if (!applied.ok) {
    return Result<session::SessionComposition>::fail(
        makeError(ErrorCategory::invalidState, "mixedInverse.panelingFailed",
                  applied.message));
  }

  // QDES SPECAL runs the canonical inviscid point kernel, which requires a
  // configured analysis session. The fresh-session canonical defaults are
  // applied here; SPECAL itself is inviscid (initializeQdesNumerics forces
  // the inviscid point configuration). No Mach/Re/Ncrit setup is exposed.
  const ConfigValidationResult configured =
      session::configure(candidate, AnalysisConfig{});
  if (!configured.success()) {
    return Result<session::SessionComposition>::fail(
        makeError(ErrorCategory::internal, "mixedInverse.internal",
                  configured.message));
  }

  candidate.viscous.viscals.alfa = alphaDegrees * kPi / 180.0;
  const session::QdesNumericsInitResult init =
      session::initializeQdesNumerics(candidate);
  if (!init.isOk()) {
    return Result<session::SessionComposition>::fail(
        makeError(ErrorCategory::numericalFailure,
                  "mixedInverse.initializationFailed", init.message));
  }
  return Result<session::SessionComposition>::ok(std::move(candidate));
}

Result<void> applyTargetDistribution(
    session::SessionComposition& session,
    const InverseTargetDistribution& target) {
  auto& inv = session.inverse;
  const int n = inv.shared.nsp;
  if (n < 2 || inv.shared.qspecs.empty() ||
      static_cast<int>(inv.shared.qspecs[0].s.size()) != n ||
      static_cast<int>(inv.shared.qspecs[0].q.size()) != n) {
    return failVoid(ErrorCategory::invalidState, "mixedInverse.notInitialized",
                    "Inverse state is not initialized");
  }

  if (target.points.size() != static_cast<std::size_t>(n)) {
    return failVoid(ErrorCategory::invalidArgument, "mixedInverse.invalidTarget",
                    "Target point count must equal the panel grid size");
  }

  auto& distribution = inv.shared.qspecs[0];
  for (int i = 0; i < n; ++i) {
    const std::size_t index = static_cast<std::size_t>(i);
    if (!std::isfinite(target.points[index].normalizedArcLength) ||
        !std::isfinite(target.points[index].incompressibleVelocityRatio)) {
      return failVoid(ErrorCategory::invalidArgument,
                      "mixedInverse.nonFiniteParameter",
                      "Target points must be finite");
    }
    if (target.points[index].normalizedArcLength !=
        distribution.s[index]) {
      return failVoid(ErrorCategory::invalidArgument,
                      "mixedInverse.invalidTarget",
                      "Target must use the workspace target grid");
    }
    distribution.q[index] =
        target.points[index].incompressibleVelocityRatio;
  }
  distribution.qp.assign(static_cast<std::size_t>(n), 0.0);
  distribution.al = inv.shared.algam;
  if (core::inverse::splQSpec(distribution).isErr()) {
    return failVoid(ErrorCategory::numericalFailure,
                    "mixedInverse.numericalFailure",
                    "Target distribution spline failed");
  }

  const auto& panel = session.paneling.panel;
  const auto load = core::inviscid::clCalc(
      panel.x, panel.y, distribution.q, distribution.qp,
      session.viscous.viscals.alfa, session.viscous.viscals.minf,
      session.operating.qinf, session.operating.momentReferenceX,
      session.operating.momentReferenceY);
  distribution.cl = load.cl;
  distribution.cm = load.cm;

  inv.validity.qspec = session::QSpecValidity::present;
  inv.validity.qspecOrigin = session::QSpecOrigin::menuEdits;
  return Result<void>::ok();
}

Result<void> validateTargetSegment(
    const session::SessionComposition& session, std::size_t firstIndex,
    std::size_t lastIndex) {
  const int n = session.inverse.shared.nsp;
  if (n < 2) {
    return failVoid(ErrorCategory::invalidState, "mixedInverse.notInitialized",
                    "Inverse state is not initialized");
  }
  if (firstIndex >= lastIndex || lastIndex >= static_cast<std::size_t>(n)) {
    return failVoid(ErrorCategory::invalidArgument,
                    "mixedInverse.invalidSegment",
                    "Segment bounds must be distinct and inside 0..n-1");
  }
  const auto& qgamm = session.inverse.shared.qgamm;
  for (std::size_t i = firstIndex; i < lastIndex; ++i) {
    if (i + 1 < qgamm.size() && qgamm[i] >= 0.0 && qgamm[i + 1] < 0.0) {
      return failVoid(ErrorCategory::invalidArgument,
                      "mixedInverse.stagnationInTarget",
                      "Segment must not contain the stagnation point");
    }
  }
  return Result<void>::ok();
}

Result<void> applyTargetSegment(session::SessionComposition& session,
                                std::size_t firstIndex,
                                std::size_t lastIndex) {
  const int n = session.inverse.shared.nsp;
  const core::Status status = core::inverse::setTargetSegment(
      session.inverse.shared.target, static_cast<int>(firstIndex),
      static_cast<int>(lastIndex), n);
  if (status.isErr()) {
    return failVoid(ErrorCategory::invalidArgument,
                    "mixedInverse.invalidSegment", status.error().message);
  }
  return Result<void>::ok();
}

// Resolves one selected upper/lower x/c region against the existing current
// panel points. Only points on the requested side whose canonical x/c lies in
// the closed region are selected; no point is created or interpolated. The
// selected points form one contiguous index range, which becomes the segment.
Result<MixedInverseCpRegionMapping> resolveRegion(
    const session::SessionComposition& session,
    const InverseCpRegion& region) {
  const auto& inv = session.inverse;
  const int n = inv.shared.nsp;
  if (n < 2 ||
      inv.shared.sspec.size() != static_cast<std::size_t>(n) ||
      inv.shared.xspoc.size() != static_cast<std::size_t>(n)) {
    return Result<MixedInverseCpRegionMapping>::fail(
        makeError(ErrorCategory::invalidState, "mixedInverse.notInitialized",
                  "Inverse state is not initialized"));
  }
  const double start = region.startXOverChord;
  const double end = region.endXOverChord;
  if (!std::isfinite(start) || !std::isfinite(end) || start < 0.0 ||
      start > 1.0 || end < 0.0 || end > 1.0) {
    return Result<MixedInverseCpRegionMapping>::fail(
        makeError(ErrorCategory::invalidArgument, "mixedInverse.invalidRegion",
                  "Region x/c endpoints must be finite and in [0,1]"));
  }
  const double low = std::min(start, end);
  const double high = std::max(start, end);

  std::vector<std::size_t> selected;
  for (int i = 0; i < n; ++i) {
    const std::size_t index = static_cast<std::size_t>(i);
    const InverseCpSide pointSide = inv.shared.sspec[index] < inv.shared.ssple
                                        ? InverseCpSide::upper
                                        : InverseCpSide::lower;
    if (pointSide != region.side) {
      continue;
    }
    const double x =
        (i == 0 || i == n - 1) ? 1.0 : inv.shared.xspoc[index];
    if (x >= low && x <= high) {
      selected.push_back(index);
    }
  }
  if (selected.size() < 2) {
    return Result<MixedInverseCpRegionMapping>::fail(
        makeError(ErrorCategory::invalidArgument,
                  "mixedInverse.segmentTooShort",
                  "The selected region needs at least two panel points"));
  }
  const std::size_t first = selected.front();
  const std::size_t last = selected.back();
  if (last - first + 1 != selected.size()) {
    return Result<MixedInverseCpRegionMapping>::fail(
        makeError(ErrorCategory::invalidArgument,
                  "mixedInverse.regionNotContiguous",
                  "The selected region is not a contiguous panel range"));
  }

  double resolvedStart = 1.0;
  double resolvedEnd = 0.0;
  for (const std::size_t index : selected) {
    const double x = (index == 0 || index == static_cast<std::size_t>(n - 1))
                         ? 1.0
                         : inv.shared.xspoc[index];
    resolvedStart = std::min(resolvedStart, x);
    resolvedEnd = std::max(resolvedEnd, x);
  }

  MixedInverseCpRegionMapping mapping;
  mapping.requestedRegion = region;
  mapping.targetSegment.firstIndex = first;
  mapping.targetSegment.lastIndex = last;
  mapping.resolvedStartXOverChord = resolvedStart;
  mapping.resolvedEndXOverChord = resolvedEnd;
  return Result<MixedInverseCpRegionMapping>::ok(std::move(mapping));
}

Result<InverseCpSide> targetSegmentSideOf(
    const session::SessionComposition& session,
    const InverseTargetSegment& segment) {
  const auto& inv = session.inverse;
  const int n = inv.shared.nsp;
  if (n < 2 ||
      inv.shared.sspec.size() != static_cast<std::size_t>(n) ||
      segment.firstIndex > segment.lastIndex ||
      segment.lastIndex >= static_cast<std::size_t>(n)) {
    return Result<InverseCpSide>::fail(
        makeError(ErrorCategory::invalidArgument,
                  "mixedInverse.invalidSegment",
                  "The existing target segment is not valid"));
  }
  bool haveSide = false;
  InverseCpSide side = InverseCpSide::upper;
  for (std::size_t index = segment.firstIndex;
       index <= segment.lastIndex; ++index) {
    const InverseCpSide pointSide =
        inv.shared.sspec[index] < inv.shared.ssple
            ? InverseCpSide::upper
            : InverseCpSide::lower;
    if (!haveSide) {
      side = pointSide;
      haveSide = true;
    } else if (pointSide != side) {
      return Result<InverseCpSide>::fail(
          makeError(ErrorCategory::invalidState,
                    "mixedInverse.targetSegmentSideAmbiguous",
                    "The existing target segment crosses the airfoil "
                    "surface boundary; reset the target to current Q"));
    }
  }
  if (!haveSide) {
    return Result<InverseCpSide>::fail(
        makeError(ErrorCategory::invalidState,
                  "mixedInverse.targetSegmentSideAmbiguous",
                  "The existing target segment side is not unambiguous; "
                  "reset the target to current Q"));
  }
  return Result<InverseCpSide>::ok(side);
}

Result<geometry::AirfoilGeometry> geometryFromPanel(
    const session::SessionComposition& session, std::string_view name) {
  const auto& panel = session.paneling.panel;
  if (panel.x.size() != panel.y.size() || panel.x.size() < 2) {
    return Result<geometry::AirfoilGeometry>::fail(
        makeError(ErrorCategory::internal, "mixedInverse.internal",
                  "Panel geometry is inconsistent"));
  }
  std::vector<Point2D> points;
  points.reserve(panel.x.size());
  for (std::size_t i = 0; i < panel.x.size(); ++i) {
    if (!std::isfinite(panel.x[i]) || !std::isfinite(panel.y[i])) {
      return Result<geometry::AirfoilGeometry>::fail(
          makeError(ErrorCategory::numericalFailure,
                    "mixedInverse.numericalFailure",
                    "Working geometry contains non-finite coordinates"));
    }
    points.push_back(Point2D{panel.x[i], panel.y[i]});
  }
  geometry::AirfoilGeometry geometry;
  if (!geometry.assign(name, points).success()) {
    return Result<geometry::AirfoilGeometry>::fail(
        makeError(ErrorCategory::internal, "mixedInverse.internal",
                  "Working geometry assignment failed"));
  }
  return Result<geometry::AirfoilGeometry>::ok(std::move(geometry));
}

Result<void> commandStatus(session::QdesCommandStatus status,
                           const char* what) {
  switch (status) {
    case session::QdesCommandStatus::ok:
      return Result<void>::ok();
    case session::QdesCommandStatus::notInitialized:
      return failVoid(ErrorCategory::invalidState,
                      "mixedInverse.notInitialized",
                      std::string{what} + ": inverse state is not initialized");
    case session::QdesCommandStatus::coreError:
      return failVoid(ErrorCategory::numericalFailure,
                      "mixedInverse.numericalFailure",
                      std::string{what} + ": core error");
  }
  return failVoid(ErrorCategory::internal, "mixedInverse.internal",
                  "Unknown QDES command status");
}

// Owning snapshot of the dirty-relevant inverse state.
struct Snapshot {
  std::vector<double> values;
  bool hasResult{false};
  std::string resultName;
  std::vector<Point2D> resultPoints;
  InverseConvergenceStatus status{InverseConvergenceStatus::notRun};
};

Snapshot makeSnapshot(
    const session::SessionComposition& session, bool restoreAvailable,
    const std::optional<MixedInverseDesignResult>& result) {
  Snapshot snapshot;
  const auto& inv = session.inverse;
  auto push = [&snapshot](double value) { snapshot.values.push_back(value); };

  push(static_cast<double>(inv.shared.nsp));
  push(inv.shared.algam);
  for (const double value : inv.shared.sspec) {
    push(value);
  }
  for (const double value : inv.shared.qgamm) {
    push(value);
  }
  if (!inv.shared.qspecs.empty()) {
    const auto& d = inv.shared.qspecs[0];
    push(d.al);
    push(d.cl);
    push(d.cm);
    for (const double value : d.s) {
      push(value);
    }
    for (const double value : d.q) {
      push(value);
    }
    for (const double value : d.qp) {
      push(value);
    }
  }
  push(inv.flags.lqSlop ? 1.0 : 0.0);
  push(inv.flags.lcpxx ? 1.0 : 0.0);
  push(static_cast<double>(inv.shared.target.iq1));
  push(static_cast<double>(inv.shared.target.iq2));
  push(inv.shared.target.liqset ? 1.0 : 0.0);
  push(restoreAvailable ? 1.0 : 0.0);
  for (const double value : session.geometry.buffer.x) {
    push(value);
  }
  for (const double value : session.geometry.buffer.y) {
    push(value);
  }

  snapshot.hasResult = result.has_value();
  if (result.has_value()) {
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
         left.status == right.status;
}

}  // namespace

class MixedInverseDesignWorkspace::Impl {
 public:
  geometry::AirfoilGeometry source;
  PanelingOptions paneling;
  double alphaDegrees{0.0};
  bool hasSource{false};
  session::SessionComposition composition;
  std::optional<MixedInverseDesignResult> result;
  MixedInverseDiagnostics diagnostics;
  bool restoreAvailable{false};
  Snapshot checkpoint;

  void invalidateResult() {
    result.reset();
    diagnostics = {};
  }

  [[nodiscard]] Snapshot snapshot() const {
    return makeSnapshot(composition, restoreAvailable, result);
  }
};

MixedInverseDesignWorkspace::MixedInverseDesignWorkspace()
    : impl_(std::make_unique<Impl>()) {}

MixedInverseDesignWorkspace::~MixedInverseDesignWorkspace() = default;

MixedInverseDesignWorkspace::MixedInverseDesignWorkspace(
    MixedInverseDesignWorkspace&&) noexcept = default;

MixedInverseDesignWorkspace& MixedInverseDesignWorkspace::operator=(
    MixedInverseDesignWorkspace&&) noexcept = default;

Result<void> MixedInverseDesignWorkspace::adopt(
    MixedInverseDesignSetup setup) {
  if (!std::isfinite(setup.alphaDegrees)) {
    return failVoid(ErrorCategory::invalidArgument,
                    "mixedInverse.nonFiniteParameter",
                    "Alpha must be finite");
  }
  Result<session::SessionComposition> built = buildInitializedComposition(
      setup.geometry, setup.paneling, setup.alphaDegrees);
  if (built.isErr()) {
    return Result<void>::fail(built.error());
  }
  impl_->source = std::move(setup.geometry);
  impl_->paneling = setup.paneling;
  impl_->alphaDegrees = setup.alphaDegrees;
  impl_->composition = std::move(built.value());
  impl_->hasSource = true;
  impl_->invalidateResult();
  impl_->restoreAvailable = false;
  impl_->checkpoint = impl_->snapshot();
  return Result<void>::ok();
}

bool MixedInverseDesignWorkspace::hasGeometry() const noexcept {
  return impl_->hasSource;
}

const geometry::AirfoilGeometry&
MixedInverseDesignWorkspace::sourceGeometry() const noexcept {
  return impl_->source;
}

geometry::AirfoilGeometry MixedInverseDesignWorkspace::workingGeometry() const {
  if (!impl_->hasSource) {
    return geometry::AirfoilGeometry{};
  }
  Result<geometry::AirfoilGeometry> geometry =
      geometryFromPanel(impl_->composition, impl_->source.name());
  if (geometry.isErr()) {
    return geometry::AirfoilGeometry{};
  }
  return std::move(geometry.value());
}

PanelingOptions MixedInverseDesignWorkspace::panelingOptions() const {
  return impl_->paneling;
}

double MixedInverseDesignWorkspace::alphaDegrees() const noexcept {
  return impl_->alphaDegrees;
}

InverseTargetDistribution
MixedInverseDesignWorkspace::currentDistribution() const {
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

InverseTargetDistribution
MixedInverseDesignWorkspace::targetDistribution() const {
  InverseTargetDistribution distribution;
  const auto& inv = impl_->composition.inverse;
  if (inv.shared.qspecs.empty()) {
    return distribution;
  }
  const auto& d = inv.shared.qspecs[0];
  const std::size_t count = std::min(d.s.size(), d.q.size());
  distribution.points.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    distribution.points.push_back(InverseTargetPoint{d.s[i], d.q[i]});
  }
  return distribution;
}

std::optional<InverseTargetSegment>
MixedInverseDesignWorkspace::targetSegment() const {
  const auto& target = impl_->composition.inverse.shared.target;
  if (!target.liqset) {
    return std::nullopt;
  }
  InverseTargetSegment segment;
  if (target.iq1 >= 0) {
    segment.firstIndex = static_cast<std::size_t>(target.iq1);
  }
  if (target.iq2 >= 0) {
    segment.lastIndex = static_cast<std::size_t>(target.iq2);
  }
  return segment;
}

Result<MixedInverseCpSnapshot> MixedInverseDesignWorkspace::cpSnapshot(
    const InverseCpConversionContext& context) const {
  if (!impl_->hasSource) {
    return Result<MixedInverseCpSnapshot>::fail(
        makeError(ErrorCategory::invalidState, "mixedInverse.noGeometry",
                  "No geometry has been adopted"));
  }
  const session::InverseCpSamplingGrid sampling =
      session::buildInverseCpSamplingGrid(impl_->composition);
  if (!sampling.ok) {
    return Result<MixedInverseCpSnapshot>::fail(
        makeError(ErrorCategory::invalidState, "mixedInverse.cpSamplingFailed",
                  sampling.message));
  }
  const Result<InverseCpStagnationAnchor> anchor =
      validateInverseCpSamplingGrid(sampling.samples, context);
  if (anchor.isErr()) {
    return Result<MixedInverseCpSnapshot>::fail(anchor.error());
  }

  const auto& shared = impl_->composition.inverse.shared;
  const Result<std::vector<double>> currentQ = session::resampleQToCpGrid(
      shared.qgamm, shared.sspec, sampling.samples, true);
  if (currentQ.isErr()) {
    return Result<MixedInverseCpSnapshot>::fail(currentQ.error());
  }
  const Result<InverseCpTarget> currentCp = inverseQToCpTarget(
      session::distributionOnCpGrid(sampling.samples, currentQ.value()),
      sampling.samples, context);
  if (currentCp.isErr()) {
    return Result<MixedInverseCpSnapshot>::fail(currentCp.error());
  }

  if (shared.qspecs.empty() ||
      shared.qspecs[0].s.size() != static_cast<std::size_t>(shared.nsp) ||
      shared.qspecs[0].q.size() != static_cast<std::size_t>(shared.nsp)) {
    return Result<MixedInverseCpSnapshot>::fail(
        makeError(ErrorCategory::invalidState,
                  "mixedInverse.cpSnapshotUnavailable",
                  "The mixed inverse target distribution is not available"));
  }
  const auto& targetSpec = shared.qspecs[0];
  const std::vector<double> targetS(targetSpec.s.begin(), targetSpec.s.end());
  const std::vector<double> targetQ(targetSpec.q.begin(), targetSpec.q.end());
  const Result<std::vector<double>> targetOnGrid =
      session::resampleQToCpGrid(targetQ, targetS, sampling.samples, false);
  if (targetOnGrid.isErr()) {
    return Result<MixedInverseCpSnapshot>::fail(targetOnGrid.error());
  }
  const Result<InverseCpTarget> targetCp = inverseQToCpTarget(
      session::distributionOnCpGrid(sampling.samples, targetOnGrid.value()),
      sampling.samples, context);
  if (targetCp.isErr()) {
    return Result<MixedInverseCpSnapshot>::fail(targetCp.error());
  }

  MixedInverseCpSnapshot snapshot;
  snapshot.current = currentCp.value();
  snapshot.target = targetCp.value();
  snapshot.stagnation = anchor.value();
  snapshot.targetSegment = targetSegment();
  if (snapshot.targetSegment.has_value()) {
    const Result<InverseCpSide> segmentSide =
        targetSegmentSideOf(impl_->composition, *snapshot.targetSegment);
    if (segmentSide.isOk()) {
      snapshot.targetSegmentSide = segmentSide.value();
    }
  }
  if (!session::addSharedLeadingEdgePoint(snapshot.current) ||
      !session::addSharedLeadingEdgePoint(snapshot.target)) {
    return Result<MixedInverseCpSnapshot>::fail(
        makeError(ErrorCategory::invalidState,
                  "mixedInverse.cpSnapshotUnavailable",
                  "The Cp snapshot has no leading-edge point"));
  }
  return Result<MixedInverseCpSnapshot>::ok(std::move(snapshot));
}

Result<MixedInverseCpRegionMapping>
MixedInverseDesignWorkspace::cpRegionMapping(
    const InverseCpRegion& region) const {
  if (!impl_->hasSource) {
    return Result<MixedInverseCpRegionMapping>::fail(
        makeError(ErrorCategory::invalidState, "mixedInverse.noGeometry",
                  "No geometry has been adopted"));
  }
  return resolveRegion(impl_->composition, region);
}

Result<MixedInverseCpRegionMapping>
MixedInverseDesignWorkspace::setCpTargetRegion(
    const InverseCpTarget& target, const InverseCpRegion& region,
    const InverseCpConversionContext& context) {
  if (!impl_->hasSource) {
    return Result<MixedInverseCpRegionMapping>::fail(
        makeError(ErrorCategory::invalidState, "mixedInverse.noGeometry",
                  "No geometry has been adopted"));
  }
  const Result<MixedInverseCpRegionMapping> resolved =
      resolveRegion(impl_->composition, region);
  if (resolved.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(resolved.error());
  }
  const std::size_t first = resolved.value().targetSegment.firstIndex;
  const std::size_t last = resolved.value().targetSegment.lastIndex;

  const Result<void> segmentCheck =
      validateTargetSegment(impl_->composition, first, last);
  if (segmentCheck.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(segmentCheck.error());
  }

  const session::InverseCpSamplingGrid sampling =
      session::buildInverseCpSamplingGrid(impl_->composition);
  if (!sampling.ok) {
    return Result<MixedInverseCpRegionMapping>::fail(
        makeError(ErrorCategory::invalidState, "mixedInverse.cpSamplingFailed",
                  sampling.message));
  }
  const Result<InverseCpStagnationAnchor> anchor =
      validateInverseCpSamplingGrid(sampling.samples, context);
  if (anchor.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(anchor.error());
  }

  const auto& shared = impl_->composition.inverse.shared;
  const Result<std::vector<double>> currentQ = session::resampleQToCpGrid(
      shared.qgamm, shared.sspec, sampling.samples, true);
  if (currentQ.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(currentQ.error());
  }
  const Result<std::vector<double>> userCp =
      resampleInverseCpTargetCp(target, sampling.samples, context);
  if (userCp.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(userCp.error());
  }

  std::vector<double> compositeCp;
  compositeCp.reserve(sampling.samples.size());
  for (std::size_t i = 0; i < sampling.samples.size(); ++i) {
    const InverseCpSampleLocation& sample = sampling.samples[i];
    const bool inRegion =
        sample.side == region.side &&
        sample.xOverChord >= resolved.value().resolvedStartXOverChord &&
        sample.xOverChord <= resolved.value().resolvedEndXOverChord;
    if (inRegion) {
      compositeCp.push_back(userCp.value()[i]);
      continue;
    }
    const Result<double> cp =
        pressureCoefficientFromIncompressibleQ(currentQ.value()[i], context);
    if (cp.isErr()) {
      return Result<MixedInverseCpRegionMapping>::fail(cp.error());
    }
    compositeCp.push_back(cp.value());
  }

  InverseCpTarget composite;
  composite.upper.reserve(sampling.samples.size());
  composite.lower.reserve(sampling.samples.size());
  for (std::size_t i = 0; i < sampling.samples.size(); ++i) {
    const InverseCpPoint point{sampling.samples[i].xOverChord, compositeCp[i]};
    if (sampling.samples[i].side == InverseCpSide::upper) {
      composite.upper.push_back(point);
    } else {
      composite.lower.push_back(point);
    }
  }
  const auto byChord = [](const InverseCpPoint& firstPoint,
                          const InverseCpPoint& secondPoint) {
    return firstPoint.xOverChord < secondPoint.xOverChord;
  };
  std::sort(composite.upper.begin(), composite.upper.end(), byChord);
  std::sort(composite.lower.begin(), composite.lower.end(), byChord);
  if (!session::addSharedLeadingEdgePoint(composite)) {
    return Result<MixedInverseCpRegionMapping>::fail(
        makeError(ErrorCategory::invalidState,
                  "mixedInverse.cpSnapshotUnavailable",
                  "The Cp target has no leading-edge point"));
  }

  const Result<InverseTargetDistribution> converted =
      inverseCpTargetToQ(composite, sampling.samples, context);
  if (converted.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(converted.error());
  }

  // Panel-grid target: exact current Q outside the segment, converted Q at
  // the existing panel nodes inside it. Inserted display-grid samples do not
  // create panel points.
  std::vector<double> panelQ(shared.qgamm.begin(), shared.qgamm.end());
  for (std::size_t i = 0; i < sampling.samples.size(); ++i) {
    const int source = sampling.sourceIndex[i];
    if (source < 0) {
      continue;
    }
    const std::size_t panelIndex = static_cast<std::size_t>(source);
    if (panelIndex < first || panelIndex > last) {
      continue;
    }
    if (panelIndex >= panelQ.size()) {
      return Result<MixedInverseCpRegionMapping>::fail(
          makeError(ErrorCategory::internal, "mixedInverse.internal",
                    "Sampling source index leaves the panel grid"));
    }
    panelQ[panelIndex] =
        converted.value().points[i].incompressibleVelocityRatio;
  }

  // Preserve the current target grid. The target QSPEC may use a grid that
  // differs from the panel SSPEC after a reset or an earlier region edit;
  // applyTargetDistribution requires this exact workspace target grid.
  InverseTargetDistribution targetDistribution = this->targetDistribution();
  const std::size_t panelCount =
      std::min(panelQ.size(), targetDistribution.points.size());
  for (std::size_t i = 0; i < panelCount; ++i) {
    targetDistribution.points[i].incompressibleVelocityRatio = panelQ[i];
  }

  session::SessionComposition candidate = impl_->composition;
  Result<void> applied = applyTargetDistribution(candidate, targetDistribution);
  if (applied.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(applied.error());
  }
  const Result<void> segmentApplied =
      applyTargetSegment(candidate, first, last);
  if (segmentApplied.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(segmentApplied.error());
  }
  impl_->composition = std::move(candidate);
  impl_->invalidateResult();
  impl_->restoreAvailable = false;
  return Result<MixedInverseCpRegionMapping>::ok(resolved.value());
}

Result<MixedInverseCpRegionMapping>
MixedInverseDesignWorkspace::extendCpTargetRegion(
    const InverseCpTarget& target, const InverseCpRegion& region,
    const InverseCpConversionContext& context) {
  if (!impl_->hasSource) {
    return Result<MixedInverseCpRegionMapping>::fail(
        makeError(ErrorCategory::invalidState, "mixedInverse.noGeometry",
                  "No geometry has been adopted"));
  }
  const std::optional<InverseTargetSegment> existing = targetSegment();
  if (!existing.has_value()) {
    return setCpTargetRegion(target, region, context);
  }
  const Result<InverseCpSide> existingSide =
      targetSegmentSideOf(impl_->composition, *existing);
  if (existingSide.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(
        existingSide.error());
  }
  if (existingSide.value() != region.side) {
    return Result<MixedInverseCpRegionMapping>::fail(
        makeError(ErrorCategory::invalidArgument,
                  "mixedInverse.targetSideLocked",
                  "The current QDES target segment is on the other airfoil "
                  "surface. Reset the target to current Q before editing "
                  "the other airfoil surface."));
  }

  const Result<MixedInverseCpRegionMapping> resolved =
      resolveRegion(impl_->composition, region);
  if (resolved.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(resolved.error());
  }
  const std::size_t newFirst =
      resolved.value().targetSegment.firstIndex;
  const std::size_t newLast =
      resolved.value().targetSegment.lastIndex;
  const Result<void> newSegmentCheck =
      validateTargetSegment(impl_->composition, newFirst, newLast);
  if (newSegmentCheck.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(
        newSegmentCheck.error());
  }
  const std::size_t unionFirst = std::min(existing->firstIndex, newFirst);
  const std::size_t unionLast = std::max(existing->lastIndex, newLast);
  const Result<void> unionCheck =
      validateTargetSegment(impl_->composition, unionFirst, unionLast);
  if (unionCheck.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(unionCheck.error());
  }
  const Result<InverseCpSide> unionSide = targetSegmentSideOf(
      impl_->composition,
      InverseTargetSegment{unionFirst, unionLast});
  if (unionSide.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(unionSide.error());
  }
  if (unionSide.value() != region.side) {
    return Result<MixedInverseCpRegionMapping>::fail(
        makeError(ErrorCategory::invalidState,
                  "mixedInverse.targetSegmentSideAmbiguous",
                  "The extended target segment side is not unambiguous; "
                  "reset the target to current Q"));
  }

  const session::InverseCpSamplingGrid sampling =
      session::buildInverseCpSamplingGrid(impl_->composition);
  if (!sampling.ok) {
    return Result<MixedInverseCpRegionMapping>::fail(
        makeError(ErrorCategory::invalidState, "mixedInverse.cpSamplingFailed",
                  sampling.message));
  }
  const Result<InverseCpStagnationAnchor> anchor =
      validateInverseCpSamplingGrid(sampling.samples, context);
  if (anchor.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(anchor.error());
  }
  const Result<MixedInverseCpSnapshot> cp = cpSnapshot(context);
  if (cp.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(cp.error());
  }
  // The conversion only consumes the new-region Cp; outside values are
  // replaced from the existing target Q below. Use the canonical current Cp
  // outside so the full target validation has a valid stagnation anchor even
  // when the existing target Q's display Cp differs there.
  const Result<std::vector<double>> baselineCp =
      resampleInverseCpTargetCp(cp.value().current, sampling.samples, context);
  if (baselineCp.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(baselineCp.error());
  }
  const Result<std::vector<double>> userCp =
      resampleInverseCpTargetCp(target, sampling.samples, context);
  if (userCp.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(userCp.error());
  }

  std::vector<double> compositeCp;
  compositeCp.reserve(sampling.samples.size());
  for (std::size_t i = 0; i < sampling.samples.size(); ++i) {
    const InverseCpSampleLocation& sample = sampling.samples[i];
    const bool inNewRegion =
        sample.side == region.side &&
        sample.xOverChord >= resolved.value().resolvedStartXOverChord &&
        sample.xOverChord <= resolved.value().resolvedEndXOverChord;
    compositeCp.push_back(
        inNewRegion ? userCp.value()[i] : baselineCp.value()[i]);
  }

  InverseCpTarget composite;
  composite.upper.reserve(sampling.samples.size());
  composite.lower.reserve(sampling.samples.size());
  for (std::size_t i = 0; i < sampling.samples.size(); ++i) {
    const InverseCpPoint point{sampling.samples[i].xOverChord,
                               compositeCp[i]};
    if (sampling.samples[i].side == InverseCpSide::upper) {
      composite.upper.push_back(point);
    } else {
      composite.lower.push_back(point);
    }
  }
  const auto byChord = [](const InverseCpPoint& firstPoint,
                          const InverseCpPoint& secondPoint) {
    return firstPoint.xOverChord < secondPoint.xOverChord;
  };
  std::sort(composite.upper.begin(), composite.upper.end(), byChord);
  std::sort(composite.lower.begin(), composite.lower.end(), byChord);
  if (!session::addSharedLeadingEdgePoint(composite)) {
    return Result<MixedInverseCpRegionMapping>::fail(
        makeError(ErrorCategory::invalidState,
                  "mixedInverse.cpSnapshotUnavailable",
                  "The Cp target has no leading-edge point"));
  }
  const Result<InverseTargetDistribution> converted =
      inverseCpTargetToQ(composite, sampling.samples, context);
  if (converted.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(converted.error());
  }

  // Start from the existing target Q, which is the cumulative baseline.
  const InverseTargetDistribution baseline = targetDistribution();
  std::vector<double> panelQ;
  panelQ.reserve(baseline.points.size());
  for (const InverseTargetPoint& point : baseline.points) {
    panelQ.push_back(point.incompressibleVelocityRatio);
  }
  for (std::size_t i = 0; i < sampling.samples.size(); ++i) {
    const int source = sampling.sourceIndex[i];
    if (source < 0) {
      continue;
    }
    const std::size_t panelIndex = static_cast<std::size_t>(source);
    if (panelIndex < newFirst || panelIndex > newLast) {
      continue;
    }
    if (panelIndex >= panelQ.size()) {
      return Result<MixedInverseCpRegionMapping>::fail(
          makeError(ErrorCategory::internal, "mixedInverse.internal",
                    "Sampling source index leaves the panel grid"));
    }
    panelQ[panelIndex] =
        converted.value().points[i].incompressibleVelocityRatio;
  }

  // Preserve the existing target grid exactly. The target QSPEC may use a
  // grid that is not identical to the current panel SSPEC (for example after
  // an earlier region edit), and applyTargetDistribution requires the exact
  // workspace target grid.
  InverseTargetDistribution targetDistribution = baseline;
  const std::size_t panelCount =
      std::min(panelQ.size(), targetDistribution.points.size());
  for (std::size_t i = 0; i < panelCount; ++i) {
    targetDistribution.points[i].incompressibleVelocityRatio = panelQ[i];
  }

  session::SessionComposition candidate = impl_->composition;
  Result<void> applied =
      applyTargetDistribution(candidate, targetDistribution);
  if (applied.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(applied.error());
  }
  const Result<void> segmentApplied =
      applyTargetSegment(candidate, unionFirst, unionLast);
  if (segmentApplied.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(
        segmentApplied.error());
  }
  impl_->composition = std::move(candidate);
  impl_->invalidateResult();
  impl_->restoreAvailable = false;
  return Result<MixedInverseCpRegionMapping>::ok(resolved.value());
}

bool MixedInverseDesignWorkspace::hasResult() const noexcept {
  return impl_->result.has_value();
}

std::optional<MixedInverseDesignResult>
MixedInverseDesignWorkspace::result() const {
  return impl_->result;
}

MixedInverseDiagnostics MixedInverseDesignWorkspace::diagnostics() const {
  return impl_->diagnostics;
}

bool MixedInverseDesignWorkspace::canRestore() const noexcept {
  return impl_->hasSource && impl_->restoreAvailable;
}

bool MixedInverseDesignWorkspace::isDirty() const {
  if (!impl_->hasSource) {
    return false;
  }
  return !sameSnapshot(impl_->snapshot(), impl_->checkpoint);
}

Result<void> MixedInverseDesignWorkspace::setTargetDistribution(
    const InverseTargetDistribution& target) {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "mixedInverse.noGeometry",
                    "No geometry has been adopted");
  }
  session::SessionComposition candidate = impl_->composition;
  Result<void> applied = applyTargetDistribution(candidate, target);
  if (applied.isErr()) {
    return applied;
  }
  impl_->composition = std::move(candidate);
  impl_->invalidateResult();
  impl_->restoreAvailable = false;
  return Result<void>::ok();
}

Result<void>
MixedInverseDesignWorkspace::resetTargetToCurrentDistribution() {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "mixedInverse.noGeometry",
                    "No geometry has been adopted");
  }
  session::SessionComposition candidate = impl_->composition;
  const Result<void> status =
      commandStatus(session::qdesQspecReset(candidate), "QSET");
  if (status.isErr()) {
    return status;
  }
  impl_->composition = std::move(candidate);
  impl_->invalidateResult();
  impl_->restoreAvailable = false;
  return Result<void>::ok();
}

Result<void>
MixedInverseDesignWorkspace::resetCpTargetToCurrentDistribution() {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "mixedInverse.noGeometry",
                    "No geometry has been adopted");
  }
  session::SessionComposition candidate = impl_->composition;
  const Result<void> status =
      commandStatus(session::qdesQspecReset(candidate), "QSET");
  if (status.isErr()) {
    return status;
  }
  const int n = candidate.inverse.shared.nsp;
  if (n < 2) {
    return failVoid(ErrorCategory::invalidState,
                    "mixedInverse.notInitialized",
                    "Inverse state is not initialized");
  }
  candidate.inverse.shared.target.iq1 = 0;
  candidate.inverse.shared.target.iq2 = n - 1;
  candidate.inverse.shared.target.liqset = false;
  impl_->composition = std::move(candidate);
  impl_->invalidateResult();
  impl_->restoreAvailable = false;
  return Result<void>::ok();
}

Result<void> MixedInverseDesignWorkspace::setTargetSegment(
    std::size_t firstIndex, std::size_t lastIndex) {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "mixedInverse.noGeometry",
                    "No geometry has been adopted");
  }
  const Result<void> check =
      validateTargetSegment(impl_->composition, firstIndex, lastIndex);
  if (check.isErr()) {
    return check;
  }
  session::SessionComposition candidate = impl_->composition;
  const Result<void> applied =
      applyTargetSegment(candidate, firstIndex, lastIndex);
  if (applied.isErr()) {
    return applied;
  }
  impl_->composition = std::move(candidate);
  impl_->invalidateResult();
  impl_->restoreAvailable = false;
  return Result<void>::ok();
}

Result<void> MixedInverseDesignWorkspace::clearTargetSegment() {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "mixedInverse.noGeometry",
                    "No geometry has been adopted");
  }
  const int n = impl_->composition.inverse.shared.nsp;
  if (n < 2) {
    return failVoid(ErrorCategory::invalidState,
                    "mixedInverse.notInitialized",
                    "Inverse state is not initialized");
  }
  session::SessionComposition candidate = impl_->composition;
  candidate.inverse.shared.target.iq1 = 0;
  candidate.inverse.shared.target.iq2 = n - 1;
  candidate.inverse.shared.target.liqset = false;
  impl_->composition = std::move(candidate);
  impl_->invalidateResult();
  impl_->restoreAvailable = false;
  return Result<void>::ok();
}

Result<void> MixedInverseDesignWorkspace::smoothTargetSegment() {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "mixedInverse.noGeometry",
                    "No geometry has been adopted");
  }
  session::SessionComposition candidate = impl_->composition;
  session::QdesForceReport report;
  const Result<void> status = commandStatus(
      session::qdesSmoothTargetSegment(candidate, report), "SMOO");
  if (status.isErr()) {
    return status;
  }
  impl_->composition = std::move(candidate);
  impl_->invalidateResult();
  impl_->restoreAvailable = false;
  return Result<void>::ok();
}

Result<void> MixedInverseDesignWorkspace::setSlopeMatching(bool enabled) {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "mixedInverse.noGeometry",
                    "No geometry has been adopted");
  }
  session::SessionComposition candidate = impl_->composition;
  if (candidate.inverse.flags.lqSlop != enabled) {
    (void)session::mdesToggleSlopeMatch(candidate);
    impl_->composition = std::move(candidate);
    impl_->invalidateResult();
    impl_->restoreAvailable = false;
  }
  return Result<void>::ok();
}

Result<void> MixedInverseDesignWorkspace::setEndpointCurvatureConstraint(
    bool enabled) {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "mixedInverse.noGeometry",
                    "No geometry has been adopted");
  }
  session::SessionComposition candidate = impl_->composition;
  if (candidate.inverse.flags.lcpxx != enabled) {
    (void)session::qdesToggleCpxxConstraint(candidate);
    impl_->composition = std::move(candidate);
    impl_->invalidateResult();
    impl_->restoreAvailable = false;
  }
  return Result<void>::ok();
}

Result<MixedInverseDesignResult> MixedInverseDesignWorkspace::execute(
    std::size_t maxIterations) {
  return execute(maxIterations, InverseExecutionControl{});
}

Result<MixedInverseDesignResult> MixedInverseDesignWorkspace::execute(
    std::size_t maxIterations, const InverseExecutionControl& control) {
  if (!impl_->hasSource) {
    return Result<MixedInverseDesignResult>::fail(
        makeError(ErrorCategory::invalidState, "mixedInverse.noGeometry",
                  "No geometry has been adopted"));
  }
  if (cancelRequested(control)) {
    return Result<MixedInverseDesignResult>::fail(cancellationError());
  }
  if (!impl_->composition.inverse.shared.target.liqset) {
    return Result<MixedInverseDesignResult>::fail(
        makeError(ErrorCategory::invalidState, "mixedInverse.targetNotMarked",
                  "A target segment must be marked before execute"));
  }
  if (maxIterations >
      static_cast<std::size_t>(std::numeric_limits<int>::max())) {
    return Result<MixedInverseDesignResult>::fail(
        makeError(ErrorCategory::capacityExceeded,
                  "mixedInverse.capacityExceeded",
                  "Iteration limit exceeds the supported maximum"));
  }
  const core::inverse::InverseIterationControl coreControl = makeInverseControl(
      control, InverseDesignPhase::mixedInverseIteration, maxIterations, false);
  session::SessionComposition candidate = impl_->composition;
  session::QdesExecuteResult executed;
  try {
    executed = session::executeQdesMixedDesign(
        candidate, static_cast<int>(maxIterations), &coreControl);
  } catch (const std::exception&) {
    return Result<MixedInverseDesignResult>::fail(callbackFailureError());
  } catch (...) {
    return Result<MixedInverseDesignResult>::fail(callbackFailureError());
  }
  switch (executed.status) {
    case session::QdesExecuteStatus::ok:
      break;
    case session::QdesExecuteStatus::cancelled:
      return Result<MixedInverseDesignResult>::fail(cancellationError());
    case session::QdesExecuteStatus::targetNotMarked:
      return Result<MixedInverseDesignResult>::fail(
          makeError(ErrorCategory::invalidState,
                    "mixedInverse.targetNotMarked",
                    "A target segment must be marked before execute"));
    case session::QdesExecuteStatus::stagnationInTarget:
      return Result<MixedInverseDesignResult>::fail(
          makeError(ErrorCategory::invalidArgument,
                    "mixedInverse.stagnationInTarget",
                    "Target segment must not contain the stagnation point"));
    case session::QdesExecuteStatus::notInitialized:
      return Result<MixedInverseDesignResult>::fail(
          makeError(ErrorCategory::invalidState,
                    "mixedInverse.notInitialized", executed.message));
    case session::QdesExecuteStatus::coreError:
      return Result<MixedInverseDesignResult>::fail(
          makeError(ErrorCategory::numericalFailure,
                    "mixedInverse.numericalFailure", executed.message));
  }
  Result<geometry::AirfoilGeometry> geometry =
      geometryFromPanel(candidate, impl_->source.name());
  if (geometry.isErr()) {
    return Result<MixedInverseDesignResult>::fail(geometry.error());
  }
  MixedInverseDesignResult result;
  result.geometry = std::move(geometry.value());
  result.diagnostics.iterations = executed.iterations;
  result.diagnostics.status =
      executed.converged ? InverseConvergenceStatus::converged
                         : InverseConvergenceStatus::notConverged;
  impl_->composition = std::move(candidate);
  impl_->result = result;
  impl_->diagnostics = result.diagnostics;
  impl_->restoreAvailable = true;
  return Result<MixedInverseDesignResult>::ok(std::move(result));
}

Result<void> MixedInverseDesignWorkspace::restoreBeforeLastExecute() {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "mixedInverse.noGeometry",
                    "No geometry has been adopted");
  }
  if (!impl_->restoreAvailable) {
    return failVoid(ErrorCategory::invalidState, "mixedInverse.noRestorePoint",
                    "No restore point is available");
  }
  session::SessionComposition candidate = impl_->composition;
  const session::QdesRestoreResult restored =
      session::restoreQdesCurrentFromBuffer(candidate);
  switch (restored.status) {
    case session::QdesRestoreStatus::ok:
      break;
    case session::QdesRestoreStatus::bufferTooSmall:
      return failVoid(ErrorCategory::invalidState,
                      "mixedInverse.bufferTooSmall", restored.message);
    case session::QdesRestoreStatus::coreError:
      return failVoid(ErrorCategory::numericalFailure,
                      "mixedInverse.numericalFailure", restored.message);
  }
  impl_->composition = std::move(candidate);
  impl_->invalidateResult();
  impl_->restoreAvailable = false;
  return Result<void>::ok();
}

Result<void> MixedInverseDesignWorkspace::markClean() {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "mixedInverse.noGeometry",
                    "No geometry has been adopted");
  }
  impl_->checkpoint = impl_->snapshot();
  return Result<void>::ok();
}

Result<void> MixedInverseDesignWorkspace::resetToSource() {
  if (!impl_->hasSource) {
    return failVoid(ErrorCategory::invalidState, "mixedInverse.noGeometry",
                    "No geometry has been adopted");
  }
  Result<session::SessionComposition> built = buildInitializedComposition(
      impl_->source, impl_->paneling, impl_->alphaDegrees);
  if (built.isErr()) {
    return Result<void>::fail(built.error());
  }
  impl_->composition = std::move(built.value());
  impl_->invalidateResult();
  impl_->restoreAvailable = false;
  impl_->checkpoint = impl_->snapshot();
  return Result<void>::ok();
}

}  // namespace xfoil

// End: src/session/MixedInverseDesignWorkspace.cpp
