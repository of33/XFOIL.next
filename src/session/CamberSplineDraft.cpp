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

// File: src/session/CamberSplineDraft.cpp
// Pure Added-Camber/Added-Loading spline-draft evaluation on the canonical
// CAMB grid. The functions reuse the same SEGSPL, camberFromLoading and
// trapezoidal integral kernels as the owning workspace.

#include "xfoil/CamberSplineDraft.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <utility>
#include <vector>

#include "xfoil/core/Limits.h"
#include "xfoil/core/geometry_design/CamberLoading.h"
#include "xfoil/core/geometry_design/CamberThickness.h"
#include "xfoil/core/math/Sort.h"
#include "xfoil/core/math/Spline.h"

namespace xfoil {
namespace {

constexpr const char* kContext = "camberSplineDraft";

Error makeError(ErrorCategory category, const char* code,
                const char* message) {
  return Error::make(category, code, message, kContext);
}

template <typename T>
Result<T> failAs(ErrorCategory category, const char* code,
                 const char* message) {
  return Result<T>::fail(makeError(category, code, message));
}

bool finite(double value) noexcept {
  return std::isfinite(value);
}

bool inUnitInterval(double value) noexcept {
  return value >= 0.0 && value <= 1.0;
}

Result<void> validateGrid(const CamberEvaluationGrid& grid) {
  if (grid.x.size() < 2) {
    return Result<void>::fail(makeError(
        ErrorCategory::invalidArgument, "camberSplineDraft.invalidGrid",
        "The evaluation grid needs at least two points."));
  }
  if (!finite(grid.xOrigin) || !finite(grid.xChord) ||
      !(grid.xChord > 0.0) || !finite(grid.momentReference)) {
    return Result<void>::fail(makeError(
        ErrorCategory::invalidArgument, "camberSplineDraft.invalidGrid",
        "The evaluation-grid mapping is not finite and positive."));
  }
  for (std::size_t index = 0; index < grid.x.size(); ++index) {
    if (!finite(grid.x[index])) {
      return Result<void>::fail(makeError(
          ErrorCategory::invalidArgument, "camberSplineDraft.invalidGrid",
          "The evaluation grid contains a non-finite value."));
    }
    if (index > 0 && !(grid.x[index] > grid.x[index - 1])) {
      return Result<void>::fail(makeError(
          ErrorCategory::invalidArgument, "camberSplineDraft.invalidGrid",
          "The evaluation grid is not strictly increasing."));
    }
  }
  return Result<void>::ok();
}

Result<void> validateCamberPoints(
    std::span<const AddedCamberPoint> points) {
  if (points.size() < 2) {
    return Result<void>::fail(makeError(
        ErrorCategory::invalidArgument, "camberSplineDraft.tooFewPoints",
        "At least two Added-Camber control points are required."));
  }
  if (points.size() > core::camberTableCapacity) {
    return Result<void>::fail(makeError(
        ErrorCategory::capacityExceeded, "camberSplineDraft.capacityExceeded",
        "The Added-Camber control points exceed the supported capacity."));
  }
  for (const AddedCamberPoint& point : points) {
    if (!finite(point.x) || !finite(point.y)) {
      return Result<void>::fail(makeError(
          ErrorCategory::invalidArgument, "camberSplineDraft.nonFinite",
          "The Added-Camber control points contain a non-finite value."));
    }
    if (!inUnitInterval(point.x)) {
      return Result<void>::fail(makeError(
          ErrorCategory::invalidArgument, "camberSplineDraft.invalidStations",
          "Added-Camber x/c must lie within [0,1]."));
    }
  }
  return Result<void>::ok();
}

Result<void> validateLoadingPoints(
    std::span<const AddedLoadingPoint> points) {
  if (points.size() < 2) {
    return Result<void>::fail(makeError(
        ErrorCategory::invalidArgument, "camberSplineDraft.tooFewPoints",
        "At least two Added-Loading control points are required."));
  }
  if (points.size() > core::camberTableCapacity) {
    return Result<void>::fail(makeError(
        ErrorCategory::capacityExceeded, "camberSplineDraft.capacityExceeded",
        "The Added-Loading control points exceed the supported capacity."));
  }
  std::size_t leadingEdgeCount = 0;
  std::size_t trailingEdgeCount = 0;
  std::vector<double> stations;
  stations.reserve(points.size());
  for (const AddedLoadingPoint& point : points) {
    if (!finite(point.x) || !finite(point.deltaCp)) {
      return Result<void>::fail(makeError(
          ErrorCategory::invalidArgument, "camberSplineDraft.nonFinite",
          "The Added-Loading control points contain a non-finite value."));
    }
    if (!inUnitInterval(point.x)) {
      return Result<void>::fail(makeError(
          ErrorCategory::invalidArgument, "camberSplineDraft.invalidStations",
          "Added-Loading x/c must lie within [0,1]."));
    }
    if (point.x == 0.0) {
      ++leadingEdgeCount;
    }
    if (point.x == 1.0) {
      ++trailingEdgeCount;
    }
    stations.push_back(point.x);
  }
  if (leadingEdgeCount != 1 || trailingEdgeCount != 1) {
    return Result<void>::fail(makeError(
        ErrorCategory::invalidArgument, "camberSplineDraft.invalidStations",
        "Added Loading requires exactly one x/c = 0 and one x/c = 1 point."));
  }
  std::sort(stations.begin(), stations.end());
  for (std::size_t index = 0; index < stations.size();) {
    std::size_t end = index + 1;
    while (end < stations.size() && stations[end] == stations[index]) {
      ++end;
    }
    const double station = stations[index];
    if (station != 0.0 && station != 1.0 && end - index > 2) {
      return Result<void>::fail(makeError(
          ErrorCategory::invalidArgument, "camberSplineDraft.duplicateX",
          "At most two identical inner Added-Loading x/c values are allowed."));
    }
    index = end;
  }
  return Result<void>::ok();
}

// Maps a public normalized x/c,y/c pair into the canonical CAMB coordinate
// system. YBCH is canonically zero (CAMB 95), so the transform is the affine
// x-origin/x-chord mapping plus the x-chord y scale used by INPC/RDAC.
double toCamberX(const CamberEvaluationGrid& grid, const AddedCamberPoint& p) {
  return grid.xOrigin + p.x * grid.xChord;
}

double toCamberY(const CamberEvaluationGrid& grid, const AddedCamberPoint& p) {
  return p.y * grid.xChord;
}

AddedCamberPoint toPublicCamber(const CamberEvaluationGrid& grid, double x,
                                double y) {
  AddedCamberPoint point;
  point.x = (x - grid.xOrigin) / grid.xChord;
  point.y = y / grid.xChord;
  return point;
}

AddedLoadingPoint toPublicLoading(const CamberEvaluationGrid& grid, double x,
                                  double deltaCp) {
  AddedLoadingPoint point;
  point.x = (x - grid.xOrigin) / grid.xChord;
  point.deltaCp = deltaCp;
  return point;
}

// Canonical INPC/INPP preprocessing: sort ascending with synchronous
// companion values and reduce leading/trailing duplicates and more than two
// identical inner values. The active prefix is truncated to keep the owning
// vectors consistent with the active length.
Result<void> canonicalize(std::vector<double>& x, std::vector<double>& y) {
  if (x.size() < 2) {
    return Result<void>::fail(makeError(
        ErrorCategory::invalidArgument, "camberSplineDraft.tooFewPoints",
        "At least two distinct control points are required."));
  }
  const core::math::Diagnostic sortStatus = core::math::sortDup(x, y);
  if (sortStatus != core::math::Diagnostic::completed) {
    return Result<void>::fail(makeError(
        ErrorCategory::internal, "camberSplineDraft.sortFailed",
        "The control-point ordering did not complete."));
  }
  std::size_t active = x.size();
  core::math::fixDup(active, x, y);
  x.resize(active);
  y.resize(active);
  if (active < 2) {
    return Result<void>::fail(makeError(
        ErrorCategory::invalidArgument, "camberSplineDraft.tooFewPoints",
        "At least two distinct control points are required."));
  }
  return Result<void>::ok();
}

}  // namespace

Result<std::vector<AddedCamberPoint>> evaluateAddedCamberSplineDraft(
    std::span<const AddedCamberPoint> controlPoints,
    const CamberEvaluationGrid& grid) {
  const Result<void> gridValid = validateGrid(grid);
  if (gridValid.isErr()) {
    return Result<std::vector<AddedCamberPoint>>::fail(gridValid.error());
  }
  const Result<void> pointsValid = validateCamberPoints(controlPoints);
  if (pointsValid.isErr()) {
    return Result<std::vector<AddedCamberPoint>>::fail(pointsValid.error());
  }

  std::vector<double> x;
  std::vector<double> y;
  x.reserve(controlPoints.size());
  y.reserve(controlPoints.size());
  for (const AddedCamberPoint& point : controlPoints) {
    x.push_back(toCamberX(grid, point));
    y.push_back(toCamberY(grid, point));
  }
  const Result<void> canonical = canonicalize(x, y);
  if (canonical.isErr()) {
    return Result<std::vector<AddedCamberPoint>>::fail(canonical.error());
  }

  std::vector<double> derivative;
  try {
    derivative.assign(x.size(), 0.0);
    core::math::segspl(y, x, derivative);
  } catch (const std::exception&) {
    return failAs<std::vector<AddedCamberPoint>>(
        ErrorCategory::numericalFailure, "camberSplineDraft.numericalFailure",
        "The Added-Camber spline could not be built.");
  } catch (...) {
    return failAs<std::vector<AddedCamberPoint>>(
        ErrorCategory::internal, "camberSplineDraft.internal",
        "The Added-Camber spline could not be built.");
  }

  std::vector<AddedCamberPoint> result;
  result.reserve(grid.x.size());
  for (double station : grid.x) {
    const double value = core::math::seval(station, y, derivative, x);
    if (!finite(value)) {
      return failAs<std::vector<AddedCamberPoint>>(
          ErrorCategory::numericalFailure,
          "camberSplineDraft.numericalFailure",
          "The evaluated Added Camber is not finite.");
    }
    result.push_back(toPublicCamber(grid, station, value));
  }
  return Result<std::vector<AddedCamberPoint>>::ok(std::move(result));
}

Result<AddedLoadingDraftEvaluation> evaluateAddedLoadingSplineDraft(
    std::span<const AddedLoadingPoint> controlPoints,
    const CamberEvaluationGrid& grid) {
  const Result<void> gridValid = validateGrid(grid);
  if (gridValid.isErr()) {
    return Result<AddedLoadingDraftEvaluation>::fail(gridValid.error());
  }
  const Result<void> pointsValid = validateLoadingPoints(controlPoints);
  if (pointsValid.isErr()) {
    return Result<AddedLoadingDraftEvaluation>::fail(pointsValid.error());
  }

  std::vector<double> x;
  std::vector<double> y;
  x.reserve(controlPoints.size());
  y.reserve(controlPoints.size());
  for (const AddedLoadingPoint& point : controlPoints) {
    x.push_back(grid.xOrigin + point.x * grid.xChord);
    y.push_back(point.deltaCp);
  }
  const Result<void> canonical = canonicalize(x, y);
  if (canonical.isErr()) {
    return Result<AddedLoadingDraftEvaluation>::fail(canonical.error());
  }

  std::vector<double> derivative;
  std::vector<double> pcam;
  std::vector<double> pcamp;
  try {
    derivative.assign(x.size(), 0.0);
    core::math::segspl(y, x, derivative);
    pcam.reserve(grid.x.size());
    pcamp.reserve(grid.x.size());
    for (double station : grid.x) {
      pcam.push_back(core::math::seval(station, y, derivative, x));
      pcamp.push_back(core::math::deval(station, y, derivative, x));
    }
  } catch (const std::exception&) {
    return failAs<AddedLoadingDraftEvaluation>(
        ErrorCategory::numericalFailure, "camberSplineDraft.numericalFailure",
        "The Added-Loading spline could not be built.");
  } catch (...) {
    return failAs<AddedLoadingDraftEvaluation>(
        ErrorCategory::internal, "camberSplineDraft.internal",
        "The Added-Loading spline could not be built.");
  }

  core::geometry_design::CamberLoadingResult camber;
  try {
    camber = core::geometry_design::camberFromLoading(grid.x, pcam, pcamp);
  } catch (const std::exception&) {
    return failAs<AddedLoadingDraftEvaluation>(
        ErrorCategory::numericalFailure, "camberSplineDraft.numericalFailure",
        "The Added Camber could not be derived from the loading.");
  } catch (...) {
    return failAs<AddedLoadingDraftEvaluation>(
        ErrorCategory::internal, "camberSplineDraft.internal",
        "The Added Camber could not be derived from the loading.");
  }

  AddedLoadingDraftEvaluation result;
  result.loading.reserve(x.size());
  for (std::size_t index = 0; index < x.size(); ++index) {
    if (!finite(x[index]) || !finite(y[index])) {
      return failAs<AddedLoadingDraftEvaluation>(
          ErrorCategory::numericalFailure,
          "camberSplineDraft.numericalFailure",
          "The canonical loading definition is not finite.");
    }
    result.loading.push_back(toPublicLoading(grid, x[index], y[index]));
  }

  result.loadingCurve.reserve(grid.x.size());
  for (std::size_t index = 0; index < grid.x.size(); ++index) {
    result.loadingCurve.push_back(
        toPublicLoading(grid, grid.x[index], pcam[index]));
  }

  result.addedCamber.reserve(grid.x.size());
  for (std::size_t index = 0; index < grid.x.size(); ++index) {
    if (!finite(pcam[index]) || !finite(camber.y[index])) {
      return failAs<AddedLoadingDraftEvaluation>(
          ErrorCategory::numericalFailure,
          "camberSplineDraft.numericalFailure",
          "The evaluated Added Camber is not finite.");
    }
    result.addedCamber.push_back(
        toPublicCamber(grid, grid.x[index], camber.y[index]));
  }

  const core::geometry_design::LoadingIntegrals integrals =
      core::geometry_design::loadingIntegrals(grid.x, pcam,
                                              grid.momentReference);
  if (!finite(integrals.clx) || !finite(integrals.cmx)) {
    return failAs<AddedLoadingDraftEvaluation>(
        ErrorCategory::numericalFailure,
        "camberSplineDraft.numericalFailure",
        "The Added-Loading summary is not finite.");
  }
  result.summary.deltaLiftCoefficient = integrals.clx;
  result.summary.deltaMomentCoefficient = integrals.cmx;
  return Result<AddedLoadingDraftEvaluation>::ok(std::move(result));
}

}  // namespace xfoil

// End: src/session/CamberSplineDraft.cpp
