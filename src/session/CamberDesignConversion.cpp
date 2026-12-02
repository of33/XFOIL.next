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

// File: src/session/CamberDesignConversion.cpp
// Pure SurfaceDistribution -> AddedLoadingDraft conversion. The numerical
// path follows the historical dcpout Cp-along-contour spline and separate
// upper/lower SINVRT inversion; it never writes session, workspace, GUI or
// file state.

#include "xfoil/CamberDesignConversion.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <span>
#include <utility>
#include <vector>

#include "xfoil/core/Limits.h"
#include "xfoil/core/math/Spline.h"

namespace xfoil {
namespace {

constexpr const char* kContext = "camberConversion";
constexpr double kInverseXTolerance = 1.0e-5;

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

void buildSpline(std::span<const double> values,
                 std::span<const double> parameter,
                 std::span<double> coefficients) {
  if (values.size() <= core::splineWorkspaceCapacity) {
    core::math::spline(values, parameter, coefficients);
  } else {
    core::math::splina(values, parameter, coefficients);
  }
}

Result<void> validateDistribution(const SurfaceDistribution& d,
                                  std::size_t& leadingEdge) {
  const std::size_t count = d.x.size();
  if (d.y.size() != count || d.cp.size() != count) {
    return failAs<void>(ErrorCategory::invalidArgument,
                        "camberConversion.invalidDistribution",
                        "SurfaceDistribution x, y and cp must have equal "
                        "lengths.");
  }
  if (count < 5) {
    return failAs<void>(ErrorCategory::invalidArgument,
                        "camberConversion.invalidDistribution",
                        "SurfaceDistribution has too few contour points.");
  }
  for (std::size_t index = 0; index < count; ++index) {
    if (!finite(d.x[index]) || !finite(d.y[index])) {
      return failAs<void>(ErrorCategory::invalidArgument,
                          "camberConversion.invalidDistribution",
                          "SurfaceDistribution contains a non-finite "
                          "coordinate.");
    }
    if (!finite(d.cp[index])) {
      return failAs<void>(ErrorCategory::invalidArgument,
                          "camberConversion.nonFiniteCp",
                          "SurfaceDistribution contains a non-finite Cp.");
    }
    if (d.x[index] < 0.0 || d.x[index] > 1.0) {
      return failAs<void>(ErrorCategory::invalidArgument,
                          "camberConversion.invalidDistribution",
                          "SurfaceDistribution x/c lies outside [0,1].");
    }
  }
  if (d.x.front() != 1.0 || d.x.back() != 1.0) {
    return failAs<void>(ErrorCategory::invalidArgument,
                        "camberConversion.incompleteCoverage",
                        "SurfaceDistribution does not contain both TE "
                        "endpoints at x/c = 1.");
  }

  leadingEdge = 0;
  for (std::size_t index = 1; index < count; ++index) {
    if (d.x[index] < d.x[leadingEdge]) {
      leadingEdge = index;
    }
  }
  std::size_t leadingEdgeCount = 0;
  for (double x : d.x) {
    if (x == d.x[leadingEdge]) {
      ++leadingEdgeCount;
    }
  }
  if (leadingEdgeCount != 1) {
    return failAs<void>(ErrorCategory::invalidArgument,
                        "camberConversion.invalidDistribution",
                        "SurfaceDistribution does not contain exactly one "
                        "leading-edge separation point.");
  }
  if (leadingEdge == 0 || leadingEdge + 1 >= count) {
    return failAs<void>(ErrorCategory::invalidArgument,
                        "camberConversion.missingSide",
                        "SurfaceDistribution does not contain separate "
                        "upper and lower sides.");
  }

  // Upper runs TE -> LE with strictly decreasing x. Lower runs LE -> TE with
  // strictly increasing x. This makes the one-dimensional side inversion
  // unambiguous and excludes hidden duplicate/wake stations.
  for (std::size_t index = 0; index < leadingEdge; ++index) {
    if (!(d.x[index] > d.x[index + 1])) {
      return failAs<void>(ErrorCategory::invalidArgument,
                          "camberConversion.invalidDistribution",
                          "The upper-surface x/c stations are not strictly "
                          "decreasing.");
    }
  }
  for (std::size_t index = leadingEdge; index + 1 < count; ++index) {
    if (!(d.x[index] < d.x[index + 1])) {
      return failAs<void>(ErrorCategory::invalidArgument,
                          "camberConversion.invalidDistribution",
                          "The lower-surface x/c stations are not strictly "
                          "increasing.");
    }
  }
  return Result<void>::ok();
}

Result<double> evaluateSideCp(
    const SurfaceDistribution& distribution,
    std::span<const double> arcLength,
    std::span<const double> xSpline,
    std::span<const double> cpSpline, std::size_t sideBegin,
    std::size_t sideEnd, double targetX) {
  const double sideXMin =
      std::min(distribution.x[sideBegin], distribution.x[sideEnd]);
  const double sideXMax =
      std::max(distribution.x[sideBegin], distribution.x[sideEnd]);
  if (targetX < sideXMin || targetX > sideXMax) {
    return failAs<double>(ErrorCategory::invalidArgument,
                          "camberConversion.incompleteCoverage",
                          "The target x/c is not covered by both surfaces.");
  }
  const double sideSMin =
      std::min(arcLength[sideBegin], arcLength[sideEnd]);
  const double sideSMax =
      std::max(arcLength[sideBegin], arcLength[sideEnd]);

  double s = sideSMin;
  bool seeded = false;
  for (std::size_t index = sideBegin; index < sideEnd; ++index) {
    const double x0 = distribution.x[index];
    const double x1 = distribution.x[index + 1];
    const double lo = std::min(x0, x1);
    const double hi = std::max(x0, x1);
    if (targetX >= lo && targetX <= hi) {
      const double fraction = (targetX - x0) / (x1 - x0);
      s = arcLength[index] +
          fraction * (arcLength[index + 1] - arcLength[index]);
      seeded = true;
      break;
    }
  }
  if (!seeded || !finite(s)) {
    return failAs<double>(ErrorCategory::internal,
                          "camberConversion.interpolationFailed",
                          "The side inversion seed is not finite.");
  }

  const core::math::Diagnostic status =
      core::math::sinvrt(s, targetX, distribution.x, xSpline, arcLength);
  if (status != core::math::Diagnostic::completed) {
    return failAs<double>(ErrorCategory::invalidArgument,
                          "camberConversion.interpolationFailed",
                          "The side x/c inversion did not converge.");
  }
  if (s < sideSMin || s > sideSMax) {
    return failAs<double>(ErrorCategory::invalidArgument,
                          "camberConversion.interpolationFailed",
                          "The side inversion left the covered surface "
                          "interval.");
  }

  const double xAt = core::math::seval(
      s, distribution.x, xSpline, arcLength);
  if (!finite(xAt) || std::abs(xAt - targetX) > kInverseXTolerance) {
    return failAs<double>(ErrorCategory::invalidArgument,
                          "camberConversion.interpolationFailed",
                          "The side inversion did not reproduce the target "
                          "x/c.");
  }
  const double cp =
      core::math::seval(s, distribution.cp, cpSpline, arcLength);
  if (!finite(cp)) {
    return failAs<double>(ErrorCategory::invalidArgument,
                          "camberConversion.nonFiniteCp",
                          "The interpolated side Cp is not finite.");
  }
  return Result<double>::ok(cp);
}

}  // namespace

Result<AddedLoadingDraft> addedLoadingFromSurfaceDistribution(
    const SurfaceDistribution& distribution) {
  std::size_t leadingEdge = 0;
  const Result<void> valid = validateDistribution(distribution, leadingEdge);
  if (valid.isErr()) {
    return Result<AddedLoadingDraft>::fail(valid.error());
  }
  const std::size_t count = distribution.x.size();

  std::vector<double> targetX;
  targetX.reserve(count + 2);
  for (std::size_t index = 1; index < leadingEdge; ++index) {
    targetX.push_back(distribution.x[index]);
  }
  for (std::size_t index = leadingEdge + 1; index + 1 < count; ++index) {
    targetX.push_back(distribution.x[index]);
  }
  targetX.push_back(0.0);
  targetX.push_back(1.0);
  std::sort(targetX.begin(), targetX.end());
  targetX.erase(std::unique(targetX.begin(), targetX.end()), targetX.end());
  if (targetX.size() > core::camberTableCapacity) {
    return failAs<AddedLoadingDraft>(
        ErrorCategory::capacityExceeded,
        "camberConversion.capacityExceeded",
        "The union of upper/lower x/c stations exceeds the supported "
        "capacity.");
  }
  if (targetX.size() < 2) {
    return failAs<AddedLoadingDraft>(
        ErrorCategory::invalidArgument,
        "camberConversion.numericalFailure",
        "The conversion produced too few loading points.");
  }

  std::vector<double> arcLength(count);
  std::vector<double> xSpline(count);
  std::vector<double> cpSpline(count);
  try {
    core::math::scalc(distribution.x, distribution.y, arcLength);
    if (!finite(arcLength.front()) || !finite(arcLength.back()) ||
        !(arcLength.back() > arcLength.front())) {
      return failAs<AddedLoadingDraft>(
          ErrorCategory::invalidArgument,
          "camberConversion.invalidDistribution",
          "The surface arc length is degenerate.");
    }
    buildSpline(distribution.x, arcLength, xSpline);
    buildSpline(distribution.cp, arcLength, cpSpline);
  } catch (const std::exception&) {
    return failAs<AddedLoadingDraft>(
        ErrorCategory::internal,
        "camberConversion.numericalFailure",
        "The Cp spline construction failed.");
  } catch (...) {
    return failAs<AddedLoadingDraft>(
        ErrorCategory::internal,
        "camberConversion.numericalFailure",
        "The Cp spline construction failed.");
  }

  AddedLoadingDraft draft;
  draft.points.reserve(targetX.size());
  for (double x : targetX) {
    double deltaCp = 0.0;
    if (x == 0.0) {
      deltaCp = 0.0;
    } else if (x == 1.0) {
      deltaCp = distribution.cp.back() - distribution.cp.front();
    } else {
      const Result<double> upper = evaluateSideCp(
          distribution, arcLength, xSpline, cpSpline, 0, leadingEdge, x);
      if (upper.isErr()) {
        return Result<AddedLoadingDraft>::fail(upper.error());
      }
      const Result<double> lower = evaluateSideCp(
          distribution, arcLength, xSpline, cpSpline, leadingEdge,
          count - 1, x);
      if (lower.isErr()) {
        return Result<AddedLoadingDraft>::fail(lower.error());
      }
      deltaCp = lower.value() - upper.value();
      if (!finite(deltaCp)) {
        return failAs<AddedLoadingDraft>(
            ErrorCategory::internal,
            "camberConversion.numericalFailure",
            "The converted loading is not finite.");
      }
    }
    draft.points.push_back(AddedLoadingPoint{x, deltaCp});
  }

  if (draft.points.size() < 2) {
    return failAs<AddedLoadingDraft>(
        ErrorCategory::internal,
        "camberConversion.numericalFailure",
        "The conversion produced too few loading points.");
  }
  return Result<AddedLoadingDraft>::ok(std::move(draft));
}

}  // namespace xfoil

// End: src/session/CamberDesignConversion.cpp
