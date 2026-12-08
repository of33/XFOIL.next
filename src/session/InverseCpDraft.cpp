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

// File: src/session/InverseCpDraft.cpp
// Pure inverse Cp draft evaluation. Full-profile drafts and selected-region
// additive ΔCp drafts are interpolated with the canonical SPLIND/SEVAL path.
// No Mach context, no workspace, no GUI, no QDES/MDES operation and no file
// I/O is involved.

#include "xfoil/InverseCpDraft.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <exception>
#include <limits>
#include <span>
#include <utility>
#include <vector>

#include "xfoil/core/math/Spline.h"

namespace xfoil {
namespace {

constexpr const char* kContext = "inverseCp";

Error makeError(ErrorCategory category, const char* code,
                const char* message) {
  return Error::make(category, code, message, kContext);
}

template <typename T>
Result<T> failAs(ErrorCategory category, const char* code,
                 const char* message) {
  return Result<T>::fail(makeError(category, code, message));
}

Result<void> failVoid(ErrorCategory category, const char* code,
                      const char* message) {
  return Result<void>::fail(makeError(category, code, message));
}

// Floating-representation guard only. A mathematically exact minimum spacing
// can differ by a few ulps when x values are stored as doubles; this guard
// accepts that representation noise but still rejects a real below-limit gap.
bool belowMinimumSpacing(double spacing) {
  constexpr double roundoff =
      64.0 * std::numeric_limits<double>::epsilon();
  return spacing < inverseCpDraftMinimumSpacing - roundoff;
}

struct DraftSpline {
  std::vector<double> x;
  std::vector<double> values;
  std::vector<double> coefficients;
};

struct ResolvedRegion {
  double start{};
  double end{};
};

Result<void> validateEvaluationGrid(std::span<const double> grid) {
  if (grid.size() < 2) {
    return failVoid(ErrorCategory::invalidArgument,
                    "inverseCp.invalidEvaluationGrid",
                    "An evaluation grid needs at least two points");
  }
  if (grid.size() > maxInverseCpSamplingPoints) {
    return failVoid(ErrorCategory::capacityExceeded,
                    "inverseCp.capacityExceeded",
                    "The evaluation grid exceeds the inverse Cp capacity");
  }
  for (std::size_t index = 0; index < grid.size(); ++index) {
    if (!std::isfinite(grid[index]) || grid[index] < 0.0 ||
        grid[index] > 1.0) {
      return failVoid(ErrorCategory::invalidArgument,
                      "inverseCp.invalidEvaluationGrid",
                      "Evaluation grid x/c must be finite and in [0,1]");
    }
    if (index > 0 && !(grid[index] > grid[index - 1])) {
      return failVoid(ErrorCategory::invalidArgument,
                      "inverseCp.nonMonotonic",
                      "Evaluation grid x/c must be strictly increasing");
    }
  }
  if (grid.front() != 0.0 || grid.back() != 1.0) {
    return failVoid(ErrorCategory::invalidArgument,
                    "inverseCp.incompleteCoverage",
                    "Evaluation grid must span x/c from 0 to 1");
  }
  return Result<void>::ok();
}

Result<void> validateCurveControlPoints(
    const std::vector<InverseCpPoint>& points) {
  if (points.size() < 2) {
    return failVoid(ErrorCategory::invalidArgument,
                    "inverseCp.tooFewControlPoints",
                    "A Cp control-point curve needs at least two points");
  }
  if (points.size() > inverseCpSplineBoundary) {
    return failVoid(ErrorCategory::capacityExceeded,
                    "inverseCp.capacityExceeded",
                    "The control-point count exceeds the SPLIND capacity");
  }
  for (std::size_t index = 0; index < points.size(); ++index) {
    const InverseCpPoint& point = points[index];
    if (!std::isfinite(point.xOverChord)) {
      return failVoid(ErrorCategory::invalidArgument,
                      "inverseCp.invalidControlPoints",
                      "Control-point x/c is not finite");
    }
    if (!std::isfinite(point.pressureCoefficient)) {
      return failVoid(ErrorCategory::invalidArgument,
                      "inverseCp.nonFiniteCp",
                      "Control-point Cp is not finite");
    }
    if (point.xOverChord < 0.0 || point.xOverChord > 1.0) {
      return failVoid(ErrorCategory::invalidArgument,
                      "inverseCp.invalidControlPoints",
                      "Control-point x/c must be in [0,1]");
    }
    if (index > 0) {
      const double spacing =
          point.xOverChord - points[index - 1].xOverChord;
      if (!(spacing > 0.0)) {
        return failVoid(ErrorCategory::invalidArgument,
                        "inverseCp.nonMonotonic",
                        "Control-point x/c must be strictly increasing");
      }
      if (belowMinimumSpacing(spacing)) {
        return failVoid(ErrorCategory::invalidArgument,
                        "inverseCp.minimumSpacing",
                        "Control-point x/c spacing is below the draft "
                        "minimum");
      }
    }
  }
  if (points.front().xOverChord != 0.0 ||
      points.back().xOverChord != 1.0) {
    return failVoid(ErrorCategory::invalidArgument,
                    "inverseCp.incompleteCoverage",
                    "Control points must include x/c = 0 and x/c = 1");
  }
  return Result<void>::ok();
}

Result<ResolvedRegion> validateDeltaDraft(
    const SelectedRegionInverseCpDraft& draft) {
  const double startInput = draft.startXOverChord;
  const double endInput = draft.endXOverChord;
  if (!std::isfinite(startInput) || !std::isfinite(endInput) ||
      startInput < 0.0 || startInput > 1.0 || endInput < 0.0 ||
      endInput > 1.0) {
    return failAs<ResolvedRegion>(
        ErrorCategory::invalidArgument, "inverseCp.invalidRegion",
        "Region x/c endpoints must be finite and in [0,1]");
  }
  ResolvedRegion region;
  region.start = std::min(startInput, endInput);
  region.end = std::max(startInput, endInput);
  if (!(region.start < region.end)) {
    return failAs<ResolvedRegion>(
        ErrorCategory::invalidArgument, "inverseCp.invalidRegion",
        "The selected region must have distinct endpoints");
  }

  const std::vector<InverseCpDeltaPoint>& points = draft.controlPoints;
  if (points.size() < 2) {
    return failAs<ResolvedRegion>(
        ErrorCategory::invalidArgument, "inverseCp.tooFewControlPoints",
        "A ΔCp draft needs at least two boundary control points");
  }
  if (points.size() > inverseCpSplineBoundary) {
    return failAs<ResolvedRegion>(
        ErrorCategory::capacityExceeded, "inverseCp.capacityExceeded",
        "The ΔCp control-point count exceeds the SPLIND capacity");
  }
  for (std::size_t index = 0; index < points.size(); ++index) {
    const InverseCpDeltaPoint& point = points[index];
    if (!std::isfinite(point.xOverChord)) {
      return failAs<ResolvedRegion>(
          ErrorCategory::invalidArgument, "inverseCp.invalidControlPoints",
          "ΔCp control-point x/c is not finite");
    }
    if (!std::isfinite(point.deltaPressureCoefficient)) {
      return failAs<ResolvedRegion>(
          ErrorCategory::invalidArgument, "inverseCp.nonFiniteCp",
          "ΔCp control-point value is not finite");
    }
    if (point.xOverChord < region.start || point.xOverChord > region.end) {
      return failAs<ResolvedRegion>(
          ErrorCategory::invalidArgument, "inverseCp.invalidControlPoints",
          "ΔCp control points must lie inside the selected region");
    }
    if (index > 0) {
      const double spacing =
          point.xOverChord - points[index - 1].xOverChord;
      if (!(spacing > 0.0)) {
        return failAs<ResolvedRegion>(
            ErrorCategory::invalidArgument, "inverseCp.nonMonotonic",
            "ΔCp control-point x/c must be strictly increasing");
      }
      if (belowMinimumSpacing(spacing)) {
        return failAs<ResolvedRegion>(
            ErrorCategory::invalidArgument, "inverseCp.minimumSpacing",
            "ΔCp control-point x/c spacing is below the draft minimum");
      }
    }
  }
  if (points.front().xOverChord != region.start ||
      points.back().xOverChord != region.end) {
    return failAs<ResolvedRegion>(
        ErrorCategory::invalidArgument, "inverseCp.endpointConstraint",
        "ΔCp control points must sit on the region boundaries");
  }
  if (points.front().deltaPressureCoefficient != 0.0 ||
      points.back().deltaPressureCoefficient != 0.0) {
    return failAs<ResolvedRegion>(
        ErrorCategory::invalidArgument, "inverseCp.endpointConstraint",
        "ΔCp must be zero at the region boundaries");
  }
  return Result<ResolvedRegion>::ok(region);
}

Result<DraftSpline> buildCurveSpline(
    const std::vector<InverseCpPoint>& points, double startSlope,
    double endSlope) {
  DraftSpline spline;
  spline.x.reserve(points.size());
  spline.values.reserve(points.size());
  for (const InverseCpPoint& point : points) {
    spline.x.push_back(point.xOverChord);
    spline.values.push_back(point.pressureCoefficient);
  }
  spline.coefficients.assign(points.size(), 0.0);
  try {
    core::math::splind(spline.values, spline.x, spline.coefficients,
                       startSlope, endSlope);
  } catch (const std::exception&) {
    return failAs<DraftSpline>(ErrorCategory::numericalFailure,
                               "inverseCp.splineFailed",
                               "The Cp draft spline construction failed");
  } catch (...) {
    return failAs<DraftSpline>(ErrorCategory::numericalFailure,
                               "inverseCp.splineFailed",
                               "The Cp draft spline construction failed");
  }
  return Result<DraftSpline>::ok(std::move(spline));
}

Result<DraftSpline> buildDeltaSpline(
    const std::vector<InverseCpDeltaPoint>& points) {
  DraftSpline spline;
  spline.x.reserve(points.size());
  spline.values.reserve(points.size());
  for (const InverseCpDeltaPoint& point : points) {
    spline.x.push_back(point.xOverChord);
    spline.values.push_back(point.deltaPressureCoefficient);
  }
  spline.coefficients.assign(points.size(), 0.0);
  try {
    // Explicit zero first derivatives at both region boundaries: the
    // additive ΔCp attaches with C1 continuity to the unchanged source Cp.
    core::math::splind(spline.values, spline.x, spline.coefficients, 0.0,
                       0.0);
  } catch (const std::exception&) {
    return failAs<DraftSpline>(ErrorCategory::numericalFailure,
                               "inverseCp.splineFailed",
                               "The ΔCp draft spline construction failed");
  } catch (...) {
    return failAs<DraftSpline>(ErrorCategory::numericalFailure,
                               "inverseCp.splineFailed",
                               "The ΔCp draft spline construction failed");
  }
  return Result<DraftSpline>::ok(std::move(spline));
}

Result<double> evaluateSpline(const DraftSpline& spline, double xOverChord) {
  if (xOverChord < spline.x.front() || xOverChord > spline.x.back()) {
    return failAs<double>(ErrorCategory::invalidArgument,
                          "inverseCp.incompleteCoverage",
                          "The evaluation x/c is outside the spline range");
  }
  double value = 0.0;
  try {
    value = core::math::seval(xOverChord, spline.values,
                              spline.coefficients, spline.x);
  } catch (const std::exception&) {
    return failAs<double>(ErrorCategory::numericalFailure,
                          "inverseCp.splineFailed",
                          "The Cp draft spline evaluation failed");
  } catch (...) {
    return failAs<double>(ErrorCategory::numericalFailure,
                          "inverseCp.splineFailed",
                          "The Cp draft spline evaluation failed");
  }
  if (!std::isfinite(value)) {
    return failAs<double>(ErrorCategory::numericalFailure,
                          "inverseCp.numericalFailure",
                          "The Cp draft spline value is not finite");
  }
  return Result<double>::ok(value);
}

Result<std::vector<double>> resampleCurve(
    const std::vector<InverseCpPoint>& points,
    std::span<const double> grid) {
  if (points.size() > inverseCpSplineBoundary) {
    return failAs<std::vector<double>>(
        ErrorCategory::capacityExceeded, "inverseCp.capacityExceeded",
        "The source Cp side exceeds the SPLIND capacity");
  }
  const Result<DraftSpline> spline =
      buildCurveSpline(points, -999.0, -999.0);
  if (spline.isErr()) {
    return Result<std::vector<double>>::fail(spline.error());
  }
  std::vector<double> values;
  values.reserve(grid.size());
  for (const double xOverChord : grid) {
    const Result<double> value = evaluateSpline(spline.value(), xOverChord);
    if (value.isErr()) {
      return Result<std::vector<double>>::fail(value.error());
    }
    values.push_back(value.value());
  }
  return Result<std::vector<double>>::ok(std::move(values));
}

Result<std::vector<double>> evaluateDeltaOnGrid(
    const DraftSpline& spline, const ResolvedRegion& region,
    std::span<const double> grid) {
  std::vector<double> values(grid.size(), 0.0);
  for (std::size_t index = 0; index < grid.size(); ++index) {
    const double xOverChord = grid[index];
    if (xOverChord < region.start || xOverChord > region.end ||
        xOverChord == region.start || xOverChord == region.end) {
      values[index] = 0.0;
      continue;
    }
    const Result<double> delta = evaluateSpline(spline, xOverChord);
    if (delta.isErr()) {
      return Result<std::vector<double>>::fail(delta.error());
    }
    values[index] = delta.value();
  }
  return Result<std::vector<double>>::ok(std::move(values));
}

Result<std::vector<InverseCpPoint>> buildSide(
    std::span<const double> grid, const std::vector<double>& source,
    const std::vector<double>& delta, bool applyDelta) {
  std::vector<InverseCpPoint> side;
  side.reserve(grid.size());
  for (std::size_t index = 0; index < grid.size(); ++index) {
    const double cp =
        applyDelta ? source[index] + delta[index] : source[index];
    if (!std::isfinite(cp)) {
      return failAs<std::vector<InverseCpPoint>>(
          ErrorCategory::numericalFailure, "inverseCp.numericalFailure",
          "The evaluated Cp is not finite");
    }
    side.push_back(InverseCpPoint{grid[index], cp});
  }
  return Result<std::vector<InverseCpPoint>>::ok(std::move(side));
}

}  // namespace

Result<InverseCpTarget> evaluateFullProfileCpDraft(
    const FullProfileInverseCpDraft& draft,
    std::span<const double> upperEvaluationGrid,
    std::span<const double> lowerEvaluationGrid) {
  const Result<void> upperGrid = validateEvaluationGrid(upperEvaluationGrid);
  if (upperGrid.isErr()) {
    return Result<InverseCpTarget>::fail(upperGrid.error());
  }
  const Result<void> lowerGrid = validateEvaluationGrid(lowerEvaluationGrid);
  if (lowerGrid.isErr()) {
    return Result<InverseCpTarget>::fail(lowerGrid.error());
  }
  const Result<void> upperPoints =
      validateCurveControlPoints(draft.upper.controlPoints);
  if (upperPoints.isErr()) {
    return Result<InverseCpTarget>::fail(upperPoints.error());
  }
  const Result<void> lowerPoints =
      validateCurveControlPoints(draft.lower.controlPoints);
  if (lowerPoints.isErr()) {
    return Result<InverseCpTarget>::fail(lowerPoints.error());
  }

  const Result<DraftSpline> upperSpline =
      buildCurveSpline(draft.upper.controlPoints, -999.0, -999.0);
  if (upperSpline.isErr()) {
    return Result<InverseCpTarget>::fail(upperSpline.error());
  }
  const Result<DraftSpline> lowerSpline =
      buildCurveSpline(draft.lower.controlPoints, -999.0, -999.0);
  if (lowerSpline.isErr()) {
    return Result<InverseCpTarget>::fail(lowerSpline.error());
  }

  InverseCpTarget target;
  target.upper.reserve(upperEvaluationGrid.size());
  for (const double xOverChord : upperEvaluationGrid) {
    const Result<double> value = evaluateSpline(upperSpline.value(), xOverChord);
    if (value.isErr()) {
      return Result<InverseCpTarget>::fail(value.error());
    }
    target.upper.push_back(InverseCpPoint{xOverChord, value.value()});
  }
  target.lower.reserve(lowerEvaluationGrid.size());
  for (const double xOverChord : lowerEvaluationGrid) {
    const Result<double> value = evaluateSpline(lowerSpline.value(), xOverChord);
    if (value.isErr()) {
      return Result<InverseCpTarget>::fail(value.error());
    }
    target.lower.push_back(InverseCpPoint{xOverChord, value.value()});
  }

  const Result<void> structure = validateInverseCpTargetStructure(target);
  if (structure.isErr()) {
    return Result<InverseCpTarget>::fail(structure.error());
  }
  return Result<InverseCpTarget>::ok(std::move(target));
}

Result<InverseCpTarget> applySelectedRegionCpDraft(
    const InverseCpTarget& source,
    const SelectedRegionInverseCpDraft& draft,
    std::span<const double> upperEvaluationGrid,
    std::span<const double> lowerEvaluationGrid) {
  const Result<void> upperGrid = validateEvaluationGrid(upperEvaluationGrid);
  if (upperGrid.isErr()) {
    return Result<InverseCpTarget>::fail(upperGrid.error());
  }
  const Result<void> lowerGrid = validateEvaluationGrid(lowerEvaluationGrid);
  if (lowerGrid.isErr()) {
    return Result<InverseCpTarget>::fail(lowerGrid.error());
  }
  const Result<void> sourceStructure =
      validateInverseCpTargetStructure(source);
  if (sourceStructure.isErr()) {
    return Result<InverseCpTarget>::fail(sourceStructure.error());
  }
  const Result<ResolvedRegion> region = validateDeltaDraft(draft);
  if (region.isErr()) {
    return Result<InverseCpTarget>::fail(region.error());
  }

  const Result<std::vector<double>> upperSource =
      resampleCurve(source.upper, upperEvaluationGrid);
  if (upperSource.isErr()) {
    return Result<InverseCpTarget>::fail(upperSource.error());
  }
  const Result<std::vector<double>> lowerSource =
      resampleCurve(source.lower, lowerEvaluationGrid);
  if (lowerSource.isErr()) {
    return Result<InverseCpTarget>::fail(lowerSource.error());
  }

  const Result<DraftSpline> deltaSpline =
      buildDeltaSpline(draft.controlPoints);
  if (deltaSpline.isErr()) {
    return Result<InverseCpTarget>::fail(deltaSpline.error());
  }

  std::vector<double> upperDelta;
  std::vector<double> lowerDelta;
  if (draft.side == InverseCpSide::upper) {
    const Result<std::vector<double>> delta = evaluateDeltaOnGrid(
        deltaSpline.value(), region.value(), upperEvaluationGrid);
    if (delta.isErr()) {
      return Result<InverseCpTarget>::fail(delta.error());
    }
    upperDelta = delta.value();
  } else {
    const Result<std::vector<double>> delta = evaluateDeltaOnGrid(
        deltaSpline.value(), region.value(), lowerEvaluationGrid);
    if (delta.isErr()) {
      return Result<InverseCpTarget>::fail(delta.error());
    }
    lowerDelta = delta.value();
  }

  const Result<std::vector<InverseCpPoint>> upper = buildSide(
      upperEvaluationGrid, upperSource.value(), upperDelta,
      draft.side == InverseCpSide::upper);
  if (upper.isErr()) {
    return Result<InverseCpTarget>::fail(upper.error());
  }
  const Result<std::vector<InverseCpPoint>> lower = buildSide(
      lowerEvaluationGrid, lowerSource.value(), lowerDelta,
      draft.side == InverseCpSide::lower);
  if (lower.isErr()) {
    return Result<InverseCpTarget>::fail(lower.error());
  }

  InverseCpTarget target;
  target.upper = upper.value();
  target.lower = lower.value();
  const Result<void> structure = validateInverseCpTargetStructure(target);
  if (structure.isErr()) {
    return Result<InverseCpTarget>::fail(structure.error());
  }
  return Result<InverseCpTarget>::ok(std::move(target));
}

}  // namespace xfoil

// End: src/session/InverseCpDraft.cpp
