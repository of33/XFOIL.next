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

// File: src/session/InverseCpConversion.cpp
// Pure Cp <-> Q conversion of inverse design. The Karman-Tsien relation is
// the exact inverse of the canonical CPCALC (fortran-src/xfoil.f COMSET and
// CPCALC, core::inviscid::cpCalc). It does not use QCOMP/QINCOM. No session,
// workspace, GUI or file state is read or written.

#include "xfoil/InverseCpConversion.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <span>
#include <utility>
#include <vector>

#include "xfoil/core/math/Spline.h"

namespace xfoil {
namespace {

constexpr const char* kContext = "inverseCp";

// Canonical inverse convergence tolerance: QCCALC AEPS and SCINIT SEPS are
// both 5.0e-7 (core::inverse::CircleGeometry). The same documented inverse
// accuracy is used for the stagnation-Cp consistency check.
constexpr double kStagnationCpTolerance = 5.0e-7;
// Geometry import/re-paneling can leave a TE or LE x/c a few ulps
// outside [0,1]. Accept and clamp that roundoff, but reject real
// out-of-chord coordinates.
constexpr double kSurfaceXOverChordTolerance = 1.0e-6;

Error makeError(ErrorCategory category, const char* code, const char* message) {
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

struct KarmanTsien {
  double beta{};
  double bfac{};
};

Result<KarmanTsien> karmanTsien(const InverseCpConversionContext& context) {
  const double mach = context.machNumber;
  if (!std::isfinite(mach) || mach < 0.0 || mach >= 1.0) {
    return failAs<KarmanTsien>(ErrorCategory::invalidArgument,
                               "inverseCp.invalidMach",
                               "Mach number must be finite and in [0,1)");
  }
  const double beta = std::sqrt(1.0 - mach * mach);
  const double bfac = 0.5 * mach * mach / (1.0 + beta);
  return Result<KarmanTsien>::ok(KarmanTsien{beta, bfac});
}

double stagnationPressureCoefficient(const KarmanTsien& kt) {
  return 1.0 / (kt.beta + kt.bfac);
}

Result<void> validateCpSideStructure(
    const std::vector<InverseCpPoint>& side) {
  if (side.empty()) {
    return failVoid(ErrorCategory::invalidArgument, "inverseCp.missingSide",
                    "A Cp target side is missing");
  }
  if (side.size() < 2) {
    return failVoid(ErrorCategory::invalidArgument, "inverseCp.tooFewPoints",
                    "A Cp target side needs at least two points");
  }
  for (std::size_t index = 0; index < side.size(); ++index) {
    const InverseCpPoint& point = side[index];
    if (!std::isfinite(point.xOverChord)) {
      return failVoid(ErrorCategory::invalidArgument,
                      "inverseCp.invalidTarget",
                      "Cp target x/c is not finite");
    }
    if (!std::isfinite(point.pressureCoefficient)) {
      return failVoid(ErrorCategory::invalidArgument, "inverseCp.nonFiniteCp",
                      "Cp target contains a non-finite Cp");
    }
    if (point.xOverChord < 0.0 || point.xOverChord > 1.0) {
      return failVoid(ErrorCategory::invalidArgument,
                      "inverseCp.invalidTarget",
                      "Cp target x/c must be in [0,1]");
    }
    if (index > 0 && !(point.xOverChord > side[index - 1].xOverChord)) {
      return failVoid(ErrorCategory::invalidArgument,
                      "inverseCp.nonMonotonic",
                      "Cp target x/c must be strictly increasing per side");
    }
  }
  if (side.front().xOverChord != 0.0 || side.back().xOverChord != 1.0) {
    return failVoid(ErrorCategory::invalidArgument,
                    "inverseCp.incompleteCoverage",
                    "Cp target side must span x/c from 0 to 1");
  }
  return Result<void>::ok();
}

Result<void> validateCpSide(const std::vector<InverseCpPoint>& side,
                            double cpStagnation) {
  const Result<void> structure = validateCpSideStructure(side);
  if (structure.isErr()) {
    return structure;
  }
  for (const InverseCpPoint& point : side) {
    if (point.pressureCoefficient > cpStagnation) {
      return failVoid(ErrorCategory::invalidArgument,
                      "inverseCp.cpOutOfRange",
                      "Cp exceeds the stagnation Cp for this Mach number");
    }
  }
  return Result<void>::ok();
}

struct SideSpline {
  std::vector<double> x;
  std::vector<double> cp;
  std::vector<double> coefficients;
};

Result<SideSpline> buildSideSpline(
    const std::vector<InverseCpPoint>& points) {
  SideSpline spline;
  spline.x.reserve(points.size());
  spline.cp.reserve(points.size());
  for (const InverseCpPoint& point : points) {
    spline.x.push_back(point.xOverChord);
    spline.cp.push_back(point.pressureCoefficient);
  }
  spline.coefficients.assign(points.size(), 0.0);
  try {
    if (points.size() <= xfoil::inverseCpSplineBoundary) {
      core::math::splind(spline.cp, spline.x, spline.coefficients, -999.0,
                         -999.0);
    } else {
      // Beyond the SPLINE/SPLIND NMAX boundary the canonical
      // non-oscillating splina is the documented large-input path.
      core::math::splina(spline.cp, spline.x, spline.coefficients);
    }
  } catch (const std::exception&) {
    return failAs<SideSpline>(ErrorCategory::numericalFailure,
                              "inverseCp.interpolationFailed",
                              "Cp spline construction failed");
  } catch (...) {
    return failAs<SideSpline>(ErrorCategory::numericalFailure,
                              "inverseCp.interpolationFailed",
                              "Cp spline construction failed");
  }
  return Result<SideSpline>::ok(std::move(spline));
}

Result<double> evaluateSideCp(const SideSpline& spline, double xOverChord) {
  if (xOverChord < spline.x.front() || xOverChord > spline.x.back()) {
    return failAs<double>(ErrorCategory::invalidArgument,
                          "inverseCp.incompleteCoverage",
                          "The sampling x/c is not covered by the Cp side");
  }
  double cp = 0.0;
  try {
    cp = core::math::seval(xOverChord, spline.cp, spline.coefficients,
                           spline.x);
  } catch (const std::exception&) {
    return failAs<double>(ErrorCategory::numericalFailure,
                          "inverseCp.interpolationFailed",
                          "Cp spline evaluation failed");
  } catch (...) {
    return failAs<double>(ErrorCategory::numericalFailure,
                          "inverseCp.interpolationFailed",
                          "Cp spline evaluation failed");
  }
  if (!std::isfinite(cp)) {
    return failAs<double>(ErrorCategory::invalidArgument,
                          "inverseCp.nonFiniteCp",
                          "The interpolated Cp is not finite");
  }
  return Result<double>::ok(cp);
}

}  // namespace

Result<double> incompressibleQMagnitudeFromCp(
    double pressureCoefficient, const InverseCpConversionContext& context) {
  if (!std::isfinite(pressureCoefficient)) {
    return failAs<double>(ErrorCategory::invalidArgument,
                          "inverseCp.nonFiniteCp",
                          "Cp must be finite");
  }
  const Result<KarmanTsien> kt = karmanTsien(context);
  if (kt.isErr()) {
    return Result<double>::fail(kt.error());
  }
  const double cpStagnation = stagnationPressureCoefficient(kt.value());
  if (pressureCoefficient > cpStagnation) {
    return failAs<double>(ErrorCategory::invalidArgument,
                          "inverseCp.cpOutOfRange",
                          "Cp exceeds the stagnation Cp for this Mach number");
  }
  const double denominator = 1.0 - kt.value().bfac * pressureCoefficient;
  if (!(denominator > 0.0)) {
    return failAs<double>(ErrorCategory::invalidArgument,
                          "inverseCp.cpOutOfRange",
                          "Cp is outside the Karman-Tsien range");
  }
  const double cpIncompressible =
      kt.value().beta * pressureCoefficient / denominator;
  double oneMinusCp = 1.0 - cpIncompressible;
  if (oneMinusCp < 0.0) {
    // At the exact stagnation Cp the algebraic roundoff can be slightly
    // negative; clamp it to zero. Larger violations are real range errors.
    if (oneMinusCp > -1.0e-12) {
      oneMinusCp = 0.0;
    } else {
      return failAs<double>(ErrorCategory::invalidArgument,
                            "inverseCp.cpOutOfRange",
                            "Cp is outside the Karman-Tsien range");
    }
  } else if (oneMinusCp < 1.0e-12) {
    // Q below 1e-6 is stagnation scale; the Cp roundoff is not a physical
    // speed and is reported as the exact stagnation value Q = 0.
    oneMinusCp = 0.0;
  }
  const double magnitude = std::sqrt(oneMinusCp);
  if (!std::isfinite(magnitude)) {
    return failAs<double>(ErrorCategory::numericalFailure,
                          "inverseCp.numericalFailure",
                          "The incompressible Q magnitude is not finite");
  }
  return Result<double>::ok(magnitude);
}

Result<double> pressureCoefficientFromIncompressibleQ(
    double signedIncompressibleQ, const InverseCpConversionContext& context) {
  if (!std::isfinite(signedIncompressibleQ)) {
    return failAs<double>(ErrorCategory::invalidArgument,
                          "inverseCp.numericalFailure",
                          "Incompressible Q must be finite");
  }
  const Result<KarmanTsien> kt = karmanTsien(context);
  if (kt.isErr()) {
    return Result<double>::fail(kt.error());
  }
  const double cpIncompressible =
      1.0 - signedIncompressibleQ * signedIncompressibleQ;
  const double denominator = kt.value().beta + kt.value().bfac * cpIncompressible;
  if (!(denominator > 0.0)) {
    return failAs<double>(ErrorCategory::numericalFailure,
                          "inverseCp.numericalFailure",
                          "Q is outside the valid Karman-Tsien range");
  }
  const double cp = cpIncompressible / denominator;
  if (!std::isfinite(cp)) {
    return failAs<double>(ErrorCategory::numericalFailure,
                          "inverseCp.numericalFailure",
                          "The pressure coefficient is not finite");
  }
  return Result<double>::ok(cp);
}

Result<void> validateInverseCpTarget(
    const InverseCpTarget& target,
    const InverseCpConversionContext& context) {
  const Result<KarmanTsien> kt = karmanTsien(context);
  if (kt.isErr()) {
    return Result<void>::fail(kt.error());
  }
  const double cpStagnation = stagnationPressureCoefficient(kt.value());
  const Result<void> upper = validateCpSide(target.upper, cpStagnation);
  if (upper.isErr()) {
    return upper;
  }
  return validateCpSide(target.lower, cpStagnation);
}

Result<void> validateInverseCpTargetStructure(
    const InverseCpTarget& target) {
  const Result<void> upper = validateCpSideStructure(target.upper);
  if (upper.isErr()) {
    return upper;
  }
  return validateCpSideStructure(target.lower);
}

Result<InverseCpStagnationAnchor> validateInverseCpSamplingGrid(
    std::span<const InverseCpSampleLocation> samplingGrid,
    const InverseCpConversionContext& context) {
  const Result<KarmanTsien> kt = karmanTsien(context);
  if (kt.isErr()) {
    return Result<InverseCpStagnationAnchor>::fail(kt.error());
  }
  if (samplingGrid.empty()) {
    return failAs<InverseCpStagnationAnchor>(
        ErrorCategory::invalidArgument, "inverseCp.invalidSamplingGrid",
        "The sampling grid is empty");
  }
  if (samplingGrid.size() > xfoil::maxInverseCpSamplingPoints) {
    return failAs<InverseCpStagnationAnchor>(
        ErrorCategory::capacityExceeded, "inverseCp.capacityExceeded",
        "The sampling grid exceeds the target-distribution capacity");
  }
  std::size_t stagnationCount = 0;
  std::size_t stagnationIndex = 0;
  for (std::size_t index = 0; index < samplingGrid.size(); ++index) {
    const InverseCpSampleLocation& sample = samplingGrid[index];
    if (!std::isfinite(sample.normalizedArcLength) ||
        !std::isfinite(sample.xOverChord)) {
      return failAs<InverseCpStagnationAnchor>(
          ErrorCategory::invalidArgument, "inverseCp.invalidSamplingGrid",
          "The sampling grid contains a non-finite value");
    }
    if (sample.normalizedArcLength < 0.0 ||
        sample.normalizedArcLength > 1.0 ||
        sample.xOverChord < 0.0 || sample.xOverChord > 1.0) {
      return failAs<InverseCpStagnationAnchor>(
          ErrorCategory::invalidArgument, "inverseCp.invalidSamplingGrid",
          "Sampling SSPEC and x/c must be in [0,1]");
    }
    if (index > 0 &&
        !(sample.normalizedArcLength >
          samplingGrid[index - 1].normalizedArcLength)) {
      return failAs<InverseCpStagnationAnchor>(
          ErrorCategory::invalidArgument, "inverseCp.invalidSamplingGrid",
          "Sampling SSPEC must be strictly increasing");
    }
    if (sample.qSign == InverseQSign::stagnation) {
      ++stagnationCount;
      stagnationIndex = index;
    }
  }
  if (stagnationCount != 1) {
    return failAs<InverseCpStagnationAnchor>(
        ErrorCategory::invalidArgument, "inverseCp.stagnationAmbiguous",
        "The sampling grid must contain exactly one stagnation point");
  }
  if (stagnationIndex == 0 ||
      stagnationIndex + 1 >= samplingGrid.size()) {
    return failAs<InverseCpStagnationAnchor>(
        ErrorCategory::invalidArgument, "inverseCp.invalidSamplingGrid",
        "The stagnation point needs samples on both sides");
  }
  for (std::size_t index = 0; index < samplingGrid.size(); ++index) {
    const InverseQSign sign = samplingGrid[index].qSign;
    if (index < stagnationIndex && sign != InverseQSign::positive) {
      return failAs<InverseCpStagnationAnchor>(
          ErrorCategory::invalidArgument, "inverseCp.invalidSamplingGrid",
          "Samples before the stagnation point must be positive");
    }
    if (index > stagnationIndex && sign != InverseQSign::negative) {
      return failAs<InverseCpStagnationAnchor>(
          ErrorCategory::invalidArgument, "inverseCp.invalidSamplingGrid",
          "Samples after the stagnation point must be negative");
    }
  }
  const InverseCpSampleLocation& stagnation = samplingGrid[stagnationIndex];
  InverseCpStagnationAnchor anchor;
  anchor.normalizedArcLength = stagnation.normalizedArcLength;
  anchor.xOverChord = stagnation.xOverChord;
  anchor.side = stagnation.side;
  anchor.stagnationPressureCoefficient =
      stagnationPressureCoefficient(kt.value());
  return Result<InverseCpStagnationAnchor>::ok(anchor);
}

Result<InverseTargetDistribution> inverseCpTargetToQ(
    const InverseCpTarget& target,
    std::span<const InverseCpSampleLocation> samplingGrid,
    const InverseCpConversionContext& context) {
  const Result<void> targetCheck = validateInverseCpTarget(target, context);
  if (targetCheck.isErr()) {
    return Result<InverseTargetDistribution>::fail(targetCheck.error());
  }
  const Result<InverseCpStagnationAnchor> anchorCheck =
      validateInverseCpSamplingGrid(samplingGrid, context);
  if (anchorCheck.isErr()) {
    return Result<InverseTargetDistribution>::fail(anchorCheck.error());
  }
  const Result<SideSpline> upperSpline = buildSideSpline(target.upper);
  if (upperSpline.isErr()) {
    return Result<InverseTargetDistribution>::fail(upperSpline.error());
  }
  const Result<SideSpline> lowerSpline = buildSideSpline(target.lower);
  if (lowerSpline.isErr()) {
    return Result<InverseTargetDistribution>::fail(lowerSpline.error());
  }

  const double cpStagnation =
      anchorCheck.value().stagnationPressureCoefficient;
  InverseTargetDistribution distribution;
  distribution.points.reserve(samplingGrid.size());
  for (const InverseCpSampleLocation& sample : samplingGrid) {
    const SideSpline& spline =
        sample.side == InverseCpSide::upper ? upperSpline.value()
                                            : lowerSpline.value();
    const Result<double> cp = evaluateSideCp(spline, sample.xOverChord);
    if (cp.isErr()) {
      return Result<InverseTargetDistribution>::fail(cp.error());
    }
    double q = 0.0;
    if (sample.qSign == InverseQSign::stagnation) {
      if (std::abs(cp.value() - cpStagnation) > kStagnationCpTolerance) {
        return failAs<InverseTargetDistribution>(
            ErrorCategory::invalidArgument, "inverseCp.stagnationMismatch",
            "The Cp at the stagnation anchor does not equal the stagnation "
            "Cp");
      }
    } else {
      // The canonical target points are validated against the stagnation Cp
      // before interpolation. A cubic side spline can still overshoot the
      // stagnation value by roundoff or a tiny amount near a steep leading-
      // edge segment; clamp that overshoot instead of exposing a spurious
      // range error. A real target point above the limit is rejected above.
      const double sampledCp = std::min(cp.value(), cpStagnation);
      const Result<double> magnitude =
          incompressibleQMagnitudeFromCp(sampledCp, context);
      if (magnitude.isErr()) {
        return Result<InverseTargetDistribution>::fail(magnitude.error());
      }
      q = sample.qSign == InverseQSign::positive ? magnitude.value()
                                                 : -magnitude.value();
    }
    distribution.points.push_back(
        InverseTargetPoint{sample.normalizedArcLength, q});
  }
  return Result<InverseTargetDistribution>::ok(std::move(distribution));
}

Result<std::vector<double>> resampleInverseCpTargetCp(
    const InverseCpTarget& target,
    std::span<const InverseCpSampleLocation> samplingGrid,
    const InverseCpConversionContext& context) {
  const Result<void> targetCheck = validateInverseCpTarget(target, context);
  if (targetCheck.isErr()) {
    return Result<std::vector<double>>::fail(targetCheck.error());
  }
  const Result<SideSpline> upperSpline = buildSideSpline(target.upper);
  if (upperSpline.isErr()) {
    return Result<std::vector<double>>::fail(upperSpline.error());
  }
  const Result<SideSpline> lowerSpline = buildSideSpline(target.lower);
  if (lowerSpline.isErr()) {
    return Result<std::vector<double>>::fail(lowerSpline.error());
  }
  std::vector<double> values;
  values.reserve(samplingGrid.size());
  for (const InverseCpSampleLocation& sample : samplingGrid) {
    const SideSpline& spline = sample.side == InverseCpSide::upper
                                   ? upperSpline.value()
                                   : lowerSpline.value();
    const Result<double> cp = evaluateSideCp(spline, sample.xOverChord);
    if (cp.isErr()) {
      return Result<std::vector<double>>::fail(cp.error());
    }
    values.push_back(cp.value());
  }
  return Result<std::vector<double>>::ok(std::move(values));
}

Result<InverseCpTarget> inverseCpTargetFromSurfaceDistribution(
    const SurfaceDistribution& distribution) {
  const std::size_t count = distribution.x.size();
  if (distribution.y.size() != count || distribution.cp.size() != count ||
      count < 5) {
    return failAs<InverseCpTarget>(
        ErrorCategory::invalidArgument, "inverseCp.invalidSurfaceDistribution",
        "SurfaceDistribution x, y and cp must have equal lengths and at "
        "least five points");
  }
  std::vector<double> x(count, 0.0);
  std::size_t leadingEdge = 0;
  for (std::size_t index = 0; index < count; ++index) {
    if (!std::isfinite(distribution.x[index]) ||
        !std::isfinite(distribution.y[index])) {
      return failAs<InverseCpTarget>(
          ErrorCategory::invalidArgument,
          "inverseCp.invalidSurfaceDistribution",
          "SurfaceDistribution contains a non-finite coordinate");
    }
    if (!std::isfinite(distribution.cp[index])) {
      return failAs<InverseCpTarget>(
          ErrorCategory::invalidArgument, "inverseCp.nonFiniteCp",
          "SurfaceDistribution contains a non-finite Cp");
    }
    double station = distribution.x[index];
    if (station < 0.0) {
      if (station < -kSurfaceXOverChordTolerance) {
        return failAs<InverseCpTarget>(
            ErrorCategory::invalidArgument,
            "inverseCp.invalidSurfaceDistribution",
            "SurfaceDistribution x/c lies outside [0,1]");
      }
      station = 0.0;
    } else if (station > 1.0) {
      if (station > 1.0 + kSurfaceXOverChordTolerance) {
        return failAs<InverseCpTarget>(
            ErrorCategory::invalidArgument,
            "inverseCp.invalidSurfaceDistribution",
            "SurfaceDistribution x/c lies outside [0,1]");
      }
      station = 1.0;
    } else if (std::abs(station - 1.0) <= kSurfaceXOverChordTolerance) {
      station = 1.0;
    }
    x[index] = station;
    if (station < x[leadingEdge]) {
      leadingEdge = index;
    }
  }
  if (x.front() != 1.0 || x.back() != 1.0) {
    return failAs<InverseCpTarget>(
        ErrorCategory::invalidArgument, "inverseCp.incompleteCoverage",
        "SurfaceDistribution does not contain both TE endpoints at x/c = 1");
  }
  std::size_t leadingEdgeCount = 0;
  for (const double station : x) {
    if (station == x[leadingEdge]) {
      ++leadingEdgeCount;
    }
  }
  if (leadingEdgeCount != 1 || leadingEdge == 0 ||
      leadingEdge + 1 >= count) {
    return failAs<InverseCpTarget>(
        ErrorCategory::invalidArgument, "inverseCp.missingSide",
        "SurfaceDistribution does not contain one separated leading edge "
        "with distinct upper and lower sides");
  }
  for (std::size_t index = 0; index < leadingEdge; ++index) {
    if (!(x[index] > x[index + 1])) {
      return failAs<InverseCpTarget>(
          ErrorCategory::invalidArgument,
          "inverseCp.nonMonotonic",
          "The upper-surface x/c stations are not strictly decreasing");
    }
  }
  for (std::size_t index = leadingEdge; index + 1 < count; ++index) {
    if (!(x[index] < x[index + 1])) {
      return failAs<InverseCpTarget>(
          ErrorCategory::invalidArgument,
          "inverseCp.nonMonotonic",
          "The lower-surface x/c stations are not strictly increasing");
    }
  }

  InverseCpTarget target;
  target.upper.reserve(leadingEdge + 1);
  for (std::size_t index = leadingEdge + 1; index-- > 0;) {
    target.upper.push_back(InverseCpPoint{
        index == leadingEdge ? 0.0 : x[index],
        distribution.cp[index]});
  }
  target.lower.reserve(count - leadingEdge);
  for (std::size_t index = leadingEdge; index < count; ++index) {
    target.lower.push_back(InverseCpPoint{
        index == leadingEdge ? 0.0 : x[index],
        distribution.cp[index]});
  }
  const Result<void> structure =
      validateInverseCpTargetStructure(target);
  if (structure.isErr()) {
    return Result<InverseCpTarget>::fail(structure.error());
  }
  return Result<InverseCpTarget>::ok(std::move(target));
}

Result<InverseCpTarget> inverseCpTargetWithStagnationAnchor(
    const InverseCpTarget& target,
    const InverseCpStagnationAnchor& anchor) {
  const Result<void> structure =
      validateInverseCpTargetStructure(target);
  if (structure.isErr()) {
    return Result<InverseCpTarget>::fail(structure.error());
  }
  if (!std::isfinite(anchor.xOverChord) || anchor.xOverChord < 0.0 ||
      anchor.xOverChord > 1.0 ||
      !std::isfinite(anchor.stagnationPressureCoefficient)) {
    return Result<InverseCpTarget>::fail(Error::make(
        ErrorCategory::invalidArgument, "inverseCp.invalidStagnationAnchor",
        "The external Cp stagnation anchor is invalid.", "inverse.cpDraft"));
  }
  InverseCpTarget normalized = target;
  std::vector<InverseCpPoint>& side =
      anchor.side == InverseCpSide::upper ? normalized.upper
                                          : normalized.lower;
  const auto position = std::lower_bound(
      side.begin(), side.end(), anchor.xOverChord,
      [](const InverseCpPoint& point, double x) {
        return point.xOverChord < x;
      });
  if (position != side.end() &&
      position->xOverChord == anchor.xOverChord) {
    position->pressureCoefficient =
        anchor.stagnationPressureCoefficient;
  } else {
    side.insert(position, InverseCpPoint{
                              anchor.xOverChord,
                              anchor.stagnationPressureCoefficient});
  }
  if (!side.empty() && side.front().xOverChord == 0.0) {
    side.front().pressureCoefficient =
        anchor.stagnationPressureCoefficient;
  }
  const Result<void> normalizedStructure =
      validateInverseCpTargetStructure(normalized);
  if (normalizedStructure.isErr()) {
    return Result<InverseCpTarget>::fail(normalizedStructure.error());
  }
  return Result<InverseCpTarget>::ok(std::move(normalized));
}

Result<InverseCpTarget> inverseQToCpTarget(
    const InverseTargetDistribution& distribution,
    std::span<const InverseCpSampleLocation> samplingGrid,
    const InverseCpConversionContext& context) {
  const Result<InverseCpStagnationAnchor> anchorCheck =
      validateInverseCpSamplingGrid(samplingGrid, context);
  if (anchorCheck.isErr()) {
    return Result<InverseCpTarget>::fail(anchorCheck.error());
  }
  if (distribution.points.size() != samplingGrid.size()) {
    return failAs<InverseCpTarget>(ErrorCategory::invalidArgument,
                                   "inverseCp.invalidSamplingGrid",
                                   "The distribution and sampling grid sizes "
                                   "do not match");
  }

  InverseCpTarget target;
  target.upper.reserve(samplingGrid.size());
  target.lower.reserve(samplingGrid.size());
  for (std::size_t index = 0; index < samplingGrid.size(); ++index) {
    if (distribution.points[index].normalizedArcLength !=
        samplingGrid[index].normalizedArcLength) {
      return failAs<InverseCpTarget>(ErrorCategory::invalidArgument,
                                     "inverseCp.invalidSamplingGrid",
                                     "The distribution and sampling grids use "
                                     "different SSPEC stations");
    }
    double cpValue = 0.0;
    if (samplingGrid[index].qSign == InverseQSign::stagnation) {
      // The stagnation sample is q == 0 by construction. Recomputing Cp from
      // a small roundoff/relocated Q would put it a few 1e-5 below the
      // canonical stagnation Cp and make a following target round trip fail.
      cpValue = anchorCheck.value().stagnationPressureCoefficient;
    } else {
      const Result<double> cp = pressureCoefficientFromIncompressibleQ(
          distribution.points[index].incompressibleVelocityRatio, context);
      if (cp.isErr()) {
        return Result<InverseCpTarget>::fail(cp.error());
      }
      cpValue = cp.value();
    }
    const InverseCpPoint point{samplingGrid[index].xOverChord, cpValue};
    if (samplingGrid[index].side == InverseCpSide::upper) {
      target.upper.push_back(point);
    } else {
      target.lower.push_back(point);
    }
  }

  const auto byChord = [](const InverseCpPoint& first,
                          const InverseCpPoint& second) {
    return first.xOverChord < second.xOverChord;
  };
  std::sort(target.upper.begin(), target.upper.end(), byChord);
  std::sort(target.lower.begin(), target.lower.end(), byChord);
  return Result<InverseCpTarget>::ok(std::move(target));
}

}  // namespace xfoil

// End: src/session/InverseCpConversion.cpp
