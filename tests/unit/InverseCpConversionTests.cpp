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

// File: tests/unit/InverseCpConversionTests.cpp
// Public contract tests for the pure inverse Cp <-> Q conversion.

#include "TestSupport.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "xfoil/InverseCpConversion.h"

namespace {

using xfoil::InverseCpConversionContext;
using xfoil::InverseCpPoint;
using xfoil::InverseCpSampleLocation;
using xfoil::InverseCpSide;
using xfoil::InverseCpStagnationAnchor;
using xfoil::InverseCpTarget;
using xfoil::InverseQSign;
using xfoil::InverseTargetDistribution;
using xfoil::InverseTargetPoint;

constexpr double kScalarTol = 1.0e-12;
constexpr double kRoundTripTol = 1.0e-10;

InverseCpConversionContext makeContext(double mach) {
  InverseCpConversionContext context;
  context.machNumber = mach;
  return context;
}

double cpFromQ(double q, double mach) {
  const xfoil::Result<double> cp =
      xfoil::pressureCoefficientFromIncompressibleQ(q, makeContext(mach));
  if (cp.isErr()) {
    throw std::runtime_error("cpFromQ helper failed");
  }
  return cp.value();
}

InverseCpTarget makeTarget(double mach,
                           const std::function<double(double)>& upperQ,
                           const std::function<double(double)>& lowerQ,
                           const std::vector<double>& upperX,
                           const std::vector<double>& lowerX) {
  InverseCpTarget target;
  for (double x : upperX) {
    target.upper.push_back(InverseCpPoint{x, cpFromQ(upperQ(x), mach)});
  }
  for (double x : lowerX) {
    target.lower.push_back(InverseCpPoint{x, cpFromQ(lowerQ(x), mach)});
  }
  return target;
}

std::vector<InverseCpSampleLocation> makeGrid(
    const std::vector<double>& sspec, const std::vector<double>& x,
    const std::vector<InverseCpSide>& sides, std::size_t stagnationIndex) {
  std::vector<InverseCpSampleLocation> grid;
  grid.reserve(sspec.size());
  for (std::size_t index = 0; index < sspec.size(); ++index) {
    InverseCpSampleLocation sample;
    sample.normalizedArcLength = sspec[index];
    sample.xOverChord = x[index];
    sample.side = sides[index];
    if (index < stagnationIndex) {
      sample.qSign = InverseQSign::positive;
    } else if (index == stagnationIndex) {
      sample.qSign = InverseQSign::stagnation;
    } else {
      sample.qSign = InverseQSign::negative;
    }
    grid.push_back(sample);
  }
  return grid;
}

template <typename Modify>
std::vector<InverseCpSampleLocation> copyGrid(
    const std::vector<InverseCpSampleLocation>& grid, Modify modify) {
  std::vector<InverseCpSampleLocation> copy;
  copy.reserve(grid.size());
  for (std::size_t index = 0; index < grid.size(); ++index) {
    InverseCpSampleLocation sample = grid[index];
    modify(index, sample);
    copy.push_back(sample);
  }
  return copy;
}

double cpStagnation(double mach) {
  return cpFromQ(0.0, mach);
}

std::vector<InverseCpPoint> uniformCpSide(std::size_t count,
                                          double pressureCoefficient) {
  std::vector<InverseCpPoint> side;
  side.reserve(count);
  for (std::size_t index = 0; index < count; ++index) {
    const double x = count < 2
                         ? 0.0
                         : static_cast<double>(index) /
                               static_cast<double>(count - 1);
    side.push_back(InverseCpPoint{x, pressureCoefficient});
  }
  return side;
}

std::vector<InverseCpSampleLocation> uniformSamplingGrid(std::size_t count,
                                                         double xOverChord) {
  std::vector<InverseCpSampleLocation> grid;
  grid.reserve(count);
  const std::size_t stagnation = count / 2;
  for (std::size_t index = 0; index < count; ++index) {
    InverseCpSampleLocation sample;
    sample.normalizedArcLength =
        count < 2 ? 0.0
                  : static_cast<double>(index) /
                        static_cast<double>(count - 1);
    sample.xOverChord = xOverChord;
    sample.side = index <= stagnation ? InverseCpSide::upper
                                      : InverseCpSide::lower;
    if (index < stagnation) {
      sample.qSign = InverseQSign::positive;
    } else if (index == stagnation) {
      sample.qSign = InverseQSign::stagnation;
    } else {
      sample.qSign = InverseQSign::negative;
    }
    grid.push_back(sample);
  }
  return grid;
}

}  // namespace

TEST(unit, InverseCpTargetFromSurfaceDistribution) {
  xfoil::SurfaceDistribution surface;
  surface.kind = xfoil::SurfaceDistributionKind::inviscid;
  surface.x = {1.0, 0.5, 0.0, 0.5, 1.0};
  surface.y = {0.0, 0.05, 0.0, -0.05, 0.0};
  surface.cp = {-0.2, -0.8, 1.0, 0.1, -0.1};
  const auto target = xfoil::inverseCpTargetFromSurfaceDistribution(surface);
  CHECK(target.isOk());
  if (!target.isOk()) {
    return;
  }
  CHECK_EQ(target.value().upper.size(), std::size_t{3});
  CHECK_EQ(target.value().lower.size(), std::size_t{3});
  CHECK_EQ(target.value().upper.front().xOverChord, 0.0);
  CHECK_EQ(target.value().upper.back().xOverChord, 1.0);
  CHECK_EQ(target.value().lower.front().xOverChord, 0.0);
  CHECK_EQ(target.value().lower.back().xOverChord, 1.0);
  CHECK_EQ(target.value().upper[1].pressureCoefficient, -0.8);
  CHECK_EQ(target.value().lower[1].pressureCoefficient, 0.1);
  CHECK_EQ(target.value().upper.back().pressureCoefficient, -0.2);
  CHECK_EQ(target.value().lower.back().pressureCoefficient, -0.1);
}

TEST(unit, InverseCpTargetFromSurfaceDistributionCanonicalizesLeadingEdge) {
  xfoil::SurfaceDistribution surface;
  surface.x = {1.0, 0.5, 1.0e-5, 0.5, 1.0};
  surface.y = {0.0, 0.05, 0.0, -0.05, 0.0};
  surface.cp = {-0.2, -0.8, 1.0, 0.1, -0.1};
  const auto target = xfoil::inverseCpTargetFromSurfaceDistribution(surface);
  CHECK(target.isOk());
  if (!target.isOk()) {
    return;
  }
  CHECK_EQ(target.value().upper.front().xOverChord, 0.0);
  CHECK_EQ(target.value().lower.front().xOverChord, 0.0);
  CHECK_EQ(target.value().upper.size(), std::size_t{3});
  CHECK_EQ(target.value().lower.size(), std::size_t{3});
  CHECK_EQ(target.value().upper.front().pressureCoefficient, 1.0);
  CHECK_EQ(target.value().lower.front().pressureCoefficient, 1.0);
}

TEST(unit, InverseCpTargetFromSurfaceDistributionClampsChordRoundoff) {
  xfoil::SurfaceDistribution surface;
  surface.kind = xfoil::SurfaceDistributionKind::inviscid;
  surface.x = {1.0 + 5.0e-13, 0.5, 0.0, 0.5, 1.0 - 5.0e-13};
  surface.y = {0.0, 0.05, 0.0, -0.05, 0.0};
  surface.cp = {-0.2, -0.8, 1.0, 0.1, -0.1};
  const auto target = xfoil::inverseCpTargetFromSurfaceDistribution(surface);
  CHECK(target.isOk());
  if (!target.isOk()) {
    return;
  }
  CHECK_EQ(target.value().upper.back().xOverChord, 1.0);
  CHECK_EQ(target.value().lower.back().xOverChord, 1.0);

  auto invalid = surface;
  invalid.x.front() = 1.0 + 1.0e-4;
  CHECK(xfoil::inverseCpTargetFromSurfaceDistribution(invalid).isErr());
  invalid = surface;
  invalid.x[2] = -1.0e-4;
  CHECK(xfoil::inverseCpTargetFromSurfaceDistribution(invalid).isErr());
}

TEST(unit, InverseCpTargetFromSurfaceDistributionRejectsInvalid) {
  xfoil::SurfaceDistribution surface;
  surface.x = {1.0, 0.5, 0.0, 0.5, 1.0};
  surface.y = {0.0, 0.05, 0.0, -0.05, 0.0};
  surface.cp = {-0.2, -0.8, 1.0, 0.1, -0.1};
  auto invalid = surface;
  invalid.cp.pop_back();
  CHECK(xfoil::inverseCpTargetFromSurfaceDistribution(invalid).isErr());
  invalid = surface;
  invalid.cp[1] = std::numeric_limits<double>::quiet_NaN();
  CHECK(xfoil::inverseCpTargetFromSurfaceDistribution(invalid).isErr());
  invalid = surface;
  invalid.x[1] = 0.0;
  CHECK(xfoil::inverseCpTargetFromSurfaceDistribution(invalid).isErr());
  invalid = surface;
  invalid.x[0] = 0.9;
  CHECK(xfoil::inverseCpTargetFromSurfaceDistribution(invalid).isErr());
}

TEST(unit, InverseCpScalarRoundTrip) {
  for (double mach : {0.0, 0.2, 0.3, 0.5}) {
    const InverseCpConversionContext context = makeContext(mach);
    for (double q : {-1.5, -0.5, 0.0, 0.2, 1.0, 1.2}) {
      const xfoil::Result<double> cp =
          xfoil::pressureCoefficientFromIncompressibleQ(q, context);
      CHECK(cp.isOk());
      const xfoil::Result<double> magnitude =
          xfoil::incompressibleQMagnitudeFromCp(cp.value(), context);
      CHECK(magnitude.isOk());
      CHECK_NEAR(magnitude.value(), std::abs(q), kScalarTol, kScalarTol);
    }
  }
}

TEST(unit, InverseCpScalarSignAndStagnation) {
  for (double mach : {0.0, 0.2, 0.3, 0.5}) {
    const InverseCpConversionContext context = makeContext(mach);
    const double positive = cpFromQ(0.4, mach);
    const double negative = cpFromQ(-0.4, mach);
    CHECK_NEAR(positive, negative, kScalarTol, kScalarTol);

    const double stagnation = cpStagnation(mach);
    const double expected = 1.0 / (std::sqrt(1.0 - mach * mach) +
                                   0.5 * mach * mach /
                                       (1.0 + std::sqrt(1.0 - mach * mach)));
    CHECK_NEAR(stagnation, expected, kScalarTol, kScalarTol);
    const xfoil::Result<double> zero =
        xfoil::incompressibleQMagnitudeFromCp(stagnation, context);
    CHECK(zero.isOk());
    CHECK_NEAR(zero.value(), 0.0, 1.0e-7, 1.0e-7);

    const xfoil::Result<double> above =
        xfoil::incompressibleQMagnitudeFromCp(stagnation + 1.0e-6, context);
    CHECK(above.isErr());
    if (above.isErr()) {
      CHECK_EQ(above.error().code, std::string("inverseCp.cpOutOfRange"));
    }
  }
  const xfoil::Result<double> atZero =
      xfoil::incompressibleQMagnitudeFromCp(1.0, makeContext(0.0));
  CHECK(atZero.isOk());
  CHECK_NEAR(atZero.value(), 0.0, kScalarTol, kScalarTol);
}

TEST(unit, InverseCpScalarValidation) {
  for (double mach : {-0.1, 1.0, 1.5}) {
    const xfoil::Result<double> result =
        xfoil::incompressibleQMagnitudeFromCp(0.0, makeContext(mach));
    CHECK(result.isErr());
    if (result.isErr()) {
      CHECK_EQ(result.error().code, std::string("inverseCp.invalidMach"));
    }
  }
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const xfoil::Result<double> badMach =
      xfoil::incompressibleQMagnitudeFromCp(0.0, makeContext(nan));
  CHECK(badMach.isErr());
  if (badMach.isErr()) {
    CHECK_EQ(badMach.error().code, std::string("inverseCp.invalidMach"));
  }
  const xfoil::Result<double> badCp =
      xfoil::incompressibleQMagnitudeFromCp(nan, makeContext(0.0));
  CHECK(badCp.isErr());
  if (badCp.isErr()) {
    CHECK_EQ(badCp.error().code, std::string("inverseCp.nonFiniteCp"));
  }
  const xfoil::Result<double> badQ =
      xfoil::pressureCoefficientFromIncompressibleQ(nan, makeContext(0.0));
  CHECK(badQ.isErr());
  if (badQ.isErr()) {
    CHECK_EQ(badQ.error().code, std::string("inverseCp.numericalFailure"));
  }
  // A very large Q leaves the valid Karman-Tsien range at Mach 0.5.
  const xfoil::Result<double> largeQ =
      xfoil::pressureCoefficientFromIncompressibleQ(10.0, makeContext(0.5));
  CHECK(largeQ.isErr());
  if (largeQ.isErr()) {
    CHECK_EQ(largeQ.error().code, std::string("inverseCp.numericalFailure"));
  }
}

TEST(unit, InverseCpTargetValidation) {
  const InverseCpConversionContext context = makeContext(0.3);
  const std::vector<double> grid{0.0, 0.2, 0.5, 0.8, 1.0};
  const auto linear = [](double x) { return 0.2 - 1.2 * x; };

  InverseCpTarget valid;
  for (double x : grid) {
    valid.upper.push_back(InverseCpPoint{x, linear(x)});
    valid.lower.push_back(InverseCpPoint{x, linear(x)});
  }
  CHECK(xfoil::validateInverseCpTarget(valid, context).isOk());

  InverseCpTarget missingUpper = valid;
  missingUpper.upper.clear();
  const auto missing = xfoil::validateInverseCpTarget(missingUpper, context);
  CHECK(missing.isErr());
  if (missing.isErr()) {
    CHECK_EQ(missing.error().code, std::string("inverseCp.missingSide"));
  }

  InverseCpTarget tooFew;
  tooFew.upper = {{0.0, 0.0}, {1.0, -1.0}};
  tooFew.lower = {{0.0, 0.0}};
  const auto few = xfoil::validateInverseCpTarget(tooFew, context);
  CHECK(few.isErr());
  if (few.isErr()) {
    CHECK_EQ(few.error().code, std::string("inverseCp.tooFewPoints"));
  }

  InverseCpTarget unsorted = valid;
  std::swap(unsorted.upper[1], unsorted.upper[2]);
  const auto order = xfoil::validateInverseCpTarget(unsorted, context);
  CHECK(order.isErr());
  if (order.isErr()) {
    CHECK_EQ(order.error().code, std::string("inverseCp.nonMonotonic"));
  }

  InverseCpTarget duplicate = valid;
  duplicate.upper[1].xOverChord = duplicate.upper[0].xOverChord;
  const auto dup = xfoil::validateInverseCpTarget(duplicate, context);
  CHECK(dup.isErr());
  if (dup.isErr()) {
    CHECK_EQ(dup.error().code, std::string("inverseCp.nonMonotonic"));
  }

  InverseCpTarget outside = valid;
  outside.upper[0].xOverChord = -0.1;
  const auto range = xfoil::validateInverseCpTarget(outside, context);
  CHECK(range.isErr());
  if (range.isErr()) {
    CHECK_EQ(range.error().code, std::string("inverseCp.invalidTarget"));
  }

  InverseCpTarget nonFinite = valid;
  nonFinite.upper[1].pressureCoefficient =
      std::numeric_limits<double>::quiet_NaN();
  const auto nan = xfoil::validateInverseCpTarget(nonFinite, context);
  CHECK(nan.isErr());
  if (nan.isErr()) {
    CHECK_EQ(nan.error().code, std::string("inverseCp.nonFiniteCp"));
  }

  InverseCpTarget coverage = valid;
  coverage.upper.back().xOverChord = 0.9;
  const auto incomplete =
      xfoil::validateInverseCpTarget(coverage, context);
  CHECK(incomplete.isErr());
  if (incomplete.isErr()) {
    CHECK_EQ(incomplete.error().code,
             std::string("inverseCp.incompleteCoverage"));
  }

  InverseCpTarget hot = valid;
  hot.upper[0].pressureCoefficient = cpStagnation(0.3) + 1.0;
  const auto outOfRange = xfoil::validateInverseCpTarget(hot, context);
  CHECK(outOfRange.isErr());
  if (outOfRange.isErr()) {
    CHECK_EQ(outOfRange.error().code,
             std::string("inverseCp.cpOutOfRange"));
  }

  InverseCpTarget differentGrids = valid;
  differentGrids.lower = {{0.0, 0.2}, {0.25, -0.1}, {0.75, -0.7},
                          {1.0, -1.0}};
  CHECK(xfoil::validateInverseCpTarget(differentGrids, context).isOk());

  const InverseCpTarget before = valid;
  std::ignore = xfoil::validateInverseCpTarget(valid, context);
  CHECK_EQ(valid.upper.size(), before.upper.size());
  for (std::size_t index = 0; index < valid.upper.size(); ++index) {
    CHECK_EQ(valid.upper[index].xOverChord, before.upper[index].xOverChord);
    CHECK_EQ(valid.upper[index].pressureCoefficient,
             before.upper[index].pressureCoefficient);
  }
}

TEST(unit, InverseCpSamplingGridValidation) {
  const InverseCpConversionContext context = makeContext(0.3);
  const std::vector<double> sspec{0.0, 0.2, 0.5, 0.8, 1.0};
  const std::vector<double> x{1.0, 0.4, 0.0, 0.4, 1.0};
  const std::vector<InverseCpSide> sides{
      InverseCpSide::upper, InverseCpSide::upper, InverseCpSide::upper,
      InverseCpSide::lower, InverseCpSide::lower};
  const auto grid = makeGrid(sspec, x, sides, 2);
  const auto anchor = xfoil::validateInverseCpSamplingGrid(grid, context);
  CHECK(anchor.isOk());
  if (anchor.isOk()) {
    CHECK_EQ(anchor.value().normalizedArcLength, 0.5);
    CHECK_EQ(anchor.value().xOverChord, 0.0);
    CHECK(anchor.value().side == InverseCpSide::upper);
    CHECK_NEAR(anchor.value().stagnationPressureCoefficient,
               cpStagnation(0.3), kScalarTol, kScalarTol);
  }

  {
    auto shuffled = grid;
    std::swap(shuffled[1].normalizedArcLength,
              shuffled[2].normalizedArcLength);
    const auto result =
        xfoil::validateInverseCpSamplingGrid(shuffled, context);
    CHECK(result.isErr());
    if (result.isErr()) {
      CHECK_EQ(result.error().code,
               std::string("inverseCp.invalidSamplingGrid"));
    }
  }
  {
    auto noStagnation = grid;
    for (auto& sample : noStagnation) {
      if (sample.qSign == InverseQSign::stagnation) {
        sample.qSign = InverseQSign::negative;
      }
    }
    const auto result =
        xfoil::validateInverseCpSamplingGrid(noStagnation, context);
    CHECK(result.isErr());
    if (result.isErr()) {
      CHECK_EQ(result.error().code,
               std::string("inverseCp.stagnationAmbiguous"));
    }
  }
  {
    auto two = copyGrid(
        grid, [](std::size_t index, InverseCpSampleLocation& sample) {
          if (index == 3) {
            sample.qSign = InverseQSign::stagnation;
          }
        });
    const auto result = xfoil::validateInverseCpSamplingGrid(two, context);
    CHECK(result.isErr());
    if (result.isErr()) {
      CHECK_EQ(result.error().code,
               std::string("inverseCp.stagnationAmbiguous"));
    }
  }
  {
    auto wrongSign = copyGrid(
        grid, [](std::size_t index, InverseCpSampleLocation& sample) {
          if (index == 0) {
            sample.qSign = InverseQSign::negative;
          }
        });
    const auto result =
        xfoil::validateInverseCpSamplingGrid(wrongSign, context);
    CHECK(result.isErr());
    if (result.isErr()) {
      CHECK_EQ(result.error().code,
               std::string("inverseCp.invalidSamplingGrid"));
    }
  }
  {
    auto outside = copyGrid(
        grid, [](std::size_t index, InverseCpSampleLocation& sample) {
          if (index == 1) {
            sample.xOverChord = 1.5;
          }
        });
    const auto result = xfoil::validateInverseCpSamplingGrid(outside, context);
    CHECK(result.isErr());
    if (result.isErr()) {
      CHECK_EQ(result.error().code,
               std::string("inverseCp.invalidSamplingGrid"));
    }
  }
  {
    auto endpoints = makeGrid(std::vector<double>{0.0, 0.5},
                              std::vector<double>{1.0, 0.0},
                              std::vector<InverseCpSide>{InverseCpSide::upper,
                                                         InverseCpSide::upper},
                              0);
    const auto result =
        xfoil::validateInverseCpSamplingGrid(endpoints, context);
    CHECK(result.isErr());
    if (result.isErr()) {
      CHECK_EQ(result.error().code,
               std::string("inverseCp.invalidSamplingGrid"));
    }
  }
}

TEST(unit, InverseCpSamplingAllowsLowerSideBeforeStagnation) {
  // The stagnation is on the lower side; a lower-side sample ahead of it is
  // positive. The validation must not assume upper == positive.
  const InverseCpConversionContext context = makeContext(0.2);
  const std::vector<double> sspec{0.0, 0.4, 0.5, 0.52, 1.0};
  const std::vector<double> x{1.0, 0.3, 0.05, 0.02, 1.0};
  const std::vector<InverseCpSide> sides{
      InverseCpSide::upper, InverseCpSide::lower, InverseCpSide::lower,
      InverseCpSide::lower, InverseCpSide::lower};
  const auto grid = makeGrid(sspec, x, sides, 3);
  const auto anchor = xfoil::validateInverseCpSamplingGrid(grid, context);
  CHECK(anchor.isOk());
  if (anchor.isOk()) {
    CHECK(anchor.value().side == InverseCpSide::lower);
    CHECK_EQ(anchor.value().xOverChord, 0.02);
  }
}

TEST(unit, InverseCpTargetToQSymmetric) {
  const double mach = 0.3;
  const InverseCpConversionContext context = makeContext(mach);
  const std::vector<double> x{0.0, 0.1, 0.3, 0.6, 1.0};
  // The stagnation is at x = 0, so both target curves use the stagnation Cp
  // there.
  const auto target = makeTarget(
      mach, [](double value) { return -1.5 * value; },
      [](double value) { return 1.5 * value; }, x, x);

  const std::vector<double> sspec{0.0, 0.2, 0.5, 0.8, 1.0};
  const std::vector<double> sampleX{1.0, 0.3, 0.0, 0.3, 1.0};
  const std::vector<InverseCpSide> sides{
      InverseCpSide::upper, InverseCpSide::upper, InverseCpSide::upper,
      InverseCpSide::lower, InverseCpSide::lower};
  const auto grid = makeGrid(sspec, sampleX, sides, 2);
  const auto result = xfoil::inverseCpTargetToQ(target, grid, context);
  CHECK(result.isOk());
  if (result.isErr()) {
    return;
  }
  const InverseTargetDistribution& out = result.value();
  CHECK_EQ(out.points.size(), std::size_t{5});
  CHECK(out.points[0].incompressibleVelocityRatio > 0.0);
  CHECK(out.points[1].incompressibleVelocityRatio > 0.0);
  CHECK_EQ(out.points[2].incompressibleVelocityRatio, 0.0);
  CHECK(out.points[3].incompressibleVelocityRatio < 0.0);
  CHECK(out.points[4].incompressibleVelocityRatio < 0.0);
  for (std::size_t index = 0; index < sspec.size(); ++index) {
    CHECK_EQ(out.points[index].normalizedArcLength, sspec[index]);
  }
  const double expectedHead = xfoil::incompressibleQMagnitudeFromCp(
                                  target.upper[4].pressureCoefficient, context)
                                  .value();
  CHECK_NEAR(out.points[0].incompressibleVelocityRatio, expectedHead,
             kRoundTripTol, kRoundTripTol);
}

TEST(unit, InverseCpTargetToQLinearInterpolation) {
  // A linear Cp curve is reproduced exactly by the cubic spline, so a sample
  // between the target stations has a known closed-form expectation.
  const double mach = 0.3;
  const InverseCpConversionContext context = makeContext(mach);
  const double stagnation = cpStagnation(mach);
  InverseCpTarget target;
  const std::vector<double> nodes{0.0, 0.2, 0.5, 0.8, 1.0};
  for (double value : nodes) {
    const double cp = stagnation - 1.2 * value;
    target.upper.push_back(InverseCpPoint{value, cp});
    target.lower.push_back(InverseCpPoint{value, cp});
  }
  const std::vector<double> sspec{0.0, 0.25, 0.5, 0.75, 1.0};
  const std::vector<double> sampleX{1.0, 0.35, 0.0, 0.65, 1.0};
  const std::vector<InverseCpSide> sides{
      InverseCpSide::upper, InverseCpSide::upper, InverseCpSide::upper,
      InverseCpSide::lower, InverseCpSide::lower};
  const auto grid = makeGrid(sspec, sampleX, sides, 2);
  const auto result = xfoil::inverseCpTargetToQ(target, grid, context);
  CHECK(result.isOk());
  if (result.isErr()) {
    return;
  }
  const double expectedUpper =
      xfoil::incompressibleQMagnitudeFromCp(stagnation - 1.2 * 0.35, context)
          .value();
  const double expectedLower =
      xfoil::incompressibleQMagnitudeFromCp(stagnation - 1.2 * 0.65, context)
          .value();
  CHECK_NEAR(result.value().points[1].incompressibleVelocityRatio,
             expectedUpper, 1.0e-9, 1.0e-9);
  CHECK_NEAR(result.value().points[3].incompressibleVelocityRatio,
             -expectedLower, 1.0e-9, 1.0e-9);
}

TEST(unit, InverseCpTargetToQStagnationOnLower) {
  const double mach = 0.2;
  const InverseCpConversionContext context = makeContext(mach);
  const std::vector<double> nodes{0.0, 0.02, 0.05, 0.3, 1.0};
  // The lower-side target is zero at the x = 0.02 stagnation node, so its Cp
  // there is the stagnation Cp.
  const auto target = makeTarget(
      mach, [](double value) { return 1.0 - value; },
      [](double value) { return 0.5 * (value - 0.02) / 0.98; }, nodes, nodes);
  const std::vector<double> sspec{0.0, 0.4, 0.5, 0.52, 1.0};
  const std::vector<double> sampleX{1.0, 0.3, 0.05, 0.02, 1.0};
  const std::vector<InverseCpSide> sides{
      InverseCpSide::upper, InverseCpSide::lower, InverseCpSide::lower,
      InverseCpSide::lower, InverseCpSide::lower};
  const auto grid = makeGrid(sspec, sampleX, sides, 3);
  const auto result = xfoil::inverseCpTargetToQ(target, grid, context);
  CHECK(result.isOk());
  if (result.isErr()) {
    return;
  }
  CHECK(result.value().points[2].incompressibleVelocityRatio > 0.0);
  CHECK_EQ(result.value().points[3].incompressibleVelocityRatio, 0.0);
  CHECK(result.value().points[4].incompressibleVelocityRatio < 0.0);
}

TEST(unit, InverseCpTargetToQRejectsInvalidCp) {
  const double mach = 0.3;
  const InverseCpConversionContext context = makeContext(mach);
  InverseCpTarget target;
  const std::vector<double> nodes{0.0, 0.5, 1.0};
  for (double value : nodes) {
    target.upper.push_back(InverseCpPoint{value, 0.0});
    target.lower.push_back(InverseCpPoint{value, 0.0});
  }
  target.upper[1].pressureCoefficient = cpStagnation(mach) + 1.0;
  const std::vector<double> sspec{0.0, 0.5, 1.0};
  const std::vector<double> sampleX{1.0, 0.0, 1.0};
  const std::vector<InverseCpSide> sides{InverseCpSide::upper,
                                         InverseCpSide::upper,
                                         InverseCpSide::lower};
  const auto grid = makeGrid(sspec, sampleX, sides, 1);
  const auto result = xfoil::inverseCpTargetToQ(target, grid, context);
  CHECK(result.isErr());
  if (result.isErr()) {
    CHECK_EQ(result.error().code, std::string("inverseCp.cpOutOfRange"));
  }
}

TEST(unit, InverseQToCpSplitAndSort) {
  const double mach = 0.3;
  const InverseCpConversionContext context = makeContext(mach);
  const std::vector<double> x{0.0, 0.1, 0.3, 0.6, 1.0};
  const auto target = makeTarget(
      mach, [](double value) { return -1.5 * value; },
      [](double value) { return 1.5 * value; }, x, x);
  const std::vector<double> sspec{0.0, 0.2, 0.5, 0.8, 1.0};
  const std::vector<double> sampleX{1.0, 0.3, 0.0, 0.3, 1.0};
  const std::vector<InverseCpSide> sides{
      InverseCpSide::upper, InverseCpSide::upper, InverseCpSide::upper,
      InverseCpSide::lower, InverseCpSide::lower};
  const auto grid = makeGrid(sspec, sampleX, sides, 2);
  const auto distribution =
      xfoil::inverseCpTargetToQ(target, grid, context);
  CHECK(distribution.isOk());
  if (distribution.isErr()) {
    return;
  }
  const auto back =
      xfoil::inverseQToCpTarget(distribution.value(), grid, context);
  CHECK(back.isOk());
  if (back.isErr()) {
    return;
  }
  CHECK_EQ(back.value().upper.size(), std::size_t{3});
  CHECK_EQ(back.value().lower.size(), std::size_t{2});
  // Upper samples arrive TE -> LE; the output is sorted ascending x/c.
  CHECK_EQ(back.value().upper.front().xOverChord, 0.0);
  CHECK_EQ(back.value().upper.back().xOverChord, 1.0);
  for (std::size_t index = 1; index < back.value().upper.size(); ++index) {
    CHECK(back.value().upper[index].xOverChord >
          back.value().upper[index - 1].xOverChord);
  }
  for (std::size_t index = 1; index < back.value().lower.size(); ++index) {
    CHECK(back.value().lower[index].xOverChord >
          back.value().lower[index - 1].xOverChord);
  }
}

TEST(unit, InverseQToCpRoundTrip) {
  const double mach = 0.5;
  const InverseCpConversionContext context = makeContext(mach);
  const std::vector<double> nodes{0.0, 0.1, 0.3, 0.6, 1.0};
  // The stagnation is at x = 0, so both target curves use the stagnation Cp
  // there; the remaining samples are at target nodes.
  const auto target = makeTarget(
      mach, [](double value) { return -1.2 * value; },
      [](double value) { return -1.2 * value; }, nodes, nodes);
  const std::vector<double> sspec{0.0, 0.2, 0.5, 0.8, 1.0};
  const std::vector<double> sampleX{1.0, 0.3, 0.0, 0.3, 1.0};
  const std::vector<InverseCpSide> sides{
      InverseCpSide::upper, InverseCpSide::upper, InverseCpSide::upper,
      InverseCpSide::lower, InverseCpSide::lower};
  const auto grid = makeGrid(sspec, sampleX, sides, 2);
  const auto distribution =
      xfoil::inverseCpTargetToQ(target, grid, context);
  CHECK(distribution.isOk());
  if (distribution.isErr()) {
    return;
  }
  const auto back =
      xfoil::inverseQToCpTarget(distribution.value(), grid, context);
  CHECK(back.isOk());
  if (back.isErr()) {
    return;
  }
  // sample x are target nodes, so the roundtrip reproduces the target Cp.
  // Upper samples x = 1.0, 0.3, 0.0 sort to nodes 4, 2, 0; lower samples
  // x = 0.3, 1.0 sort to nodes 2, 4.
  CHECK_EQ(back.value().upper.size(), std::size_t{3});
  CHECK_EQ(back.value().lower.size(), std::size_t{2});
  CHECK_NEAR(back.value().upper[0].pressureCoefficient,
             target.upper[0].pressureCoefficient, kRoundTripTol,
             kRoundTripTol);
  CHECK_NEAR(back.value().upper[1].pressureCoefficient,
             target.upper[2].pressureCoefficient, kRoundTripTol,
             kRoundTripTol);
  CHECK_NEAR(back.value().upper[2].pressureCoefficient,
             target.upper[4].pressureCoefficient, kRoundTripTol,
             kRoundTripTol);
  CHECK_NEAR(back.value().lower[0].pressureCoefficient,
             target.lower[2].pressureCoefficient, kRoundTripTol,
             kRoundTripTol);
  CHECK_NEAR(back.value().lower[1].pressureCoefficient,
             target.lower[4].pressureCoefficient, kRoundTripTol,
             kRoundTripTol);
}

TEST(unit, InverseQToCpForcesCanonicalStagnationCp) {
  const double mach = 0.3;
  const InverseCpConversionContext context = makeContext(mach);
  const std::vector<double> nodes{0.0, 0.1, 0.3, 0.6, 1.0};
  const auto target = makeTarget(
      mach, [](double value) { return -1.2 * value; },
      [](double value) { return -1.2 * value; }, nodes, nodes);
  const std::vector<double> sspec{0.0, 0.2, 0.5, 0.8, 1.0};
  const std::vector<double> sampleX{1.0, 0.3, 0.0, 0.3, 1.0};
  const std::vector<InverseCpSide> sides{
      InverseCpSide::upper, InverseCpSide::upper, InverseCpSide::upper,
      InverseCpSide::lower, InverseCpSide::lower};
  const auto grid = makeGrid(sspec, sampleX, sides, 2);
  auto distribution =
      xfoil::inverseCpTargetToQ(target, grid, context);
  CHECK(distribution.isOk());
  if (distribution.isErr()) {
    return;
  }
  // A relocated stagnation station can carry a small nonzero Q here; the
  // Q-to-Cp reconstruction must still emit the canonical stagnation Cp.
  distribution.value().points[2].incompressibleVelocityRatio = 0.00375;
  const auto back =
      xfoil::inverseQToCpTarget(distribution.value(), grid, context);
  CHECK(back.isOk());
  if (back.isErr()) {
    return;
  }
  const double stagnation = cpStagnation(mach);
  CHECK_NEAR(back.value().upper.front().pressureCoefficient, stagnation,
             1.0e-12, 1.0e-12);
}

TEST(unit, InverseQToCpGridMismatch) {
  const InverseCpConversionContext context = makeContext(0.2);
  const std::vector<double> sspec{0.0, 0.5, 1.0};
  const std::vector<double> x{1.0, 0.0, 1.0};
  const std::vector<InverseCpSide> sides{InverseCpSide::upper,
                                         InverseCpSide::upper,
                                         InverseCpSide::lower};
  const auto grid = makeGrid(sspec, x, sides, 1);
  InverseTargetDistribution distribution;
  distribution.points = {{0.0, 1.0}, {0.5, 0.0}};
  const auto shortResult =
      xfoil::inverseQToCpTarget(distribution, grid, context);
  CHECK(shortResult.isErr());
  if (shortResult.isErr()) {
    CHECK_EQ(shortResult.error().code,
             std::string("inverseCp.invalidSamplingGrid"));
  }
  distribution.points = {{0.0, 1.0}, {0.4, 0.0}, {1.0, -1.0}};
  const auto stationResult =
      xfoil::inverseQToCpTarget(distribution, grid, context);
  CHECK(stationResult.isErr());
  if (stationResult.isErr()) {
    CHECK_EQ(stationResult.error().code,
             std::string("inverseCp.invalidSamplingGrid"));
  }
}

TEST(unit, InverseQToCpKeepsSignOutOfCp) {
  const InverseCpConversionContext context = makeContext(0.3);
  const double positive = xfoil::pressureCoefficientFromIncompressibleQ(
                              0.6, context)
                              .value();
  const double negative = xfoil::pressureCoefficientFromIncompressibleQ(
                              -0.6, context)
                              .value();
  CHECK_NEAR(positive, negative, kScalarTol, kScalarTol);
}

TEST(unit, InverseCpStagnationContract) {
  for (double mach : {0.0, 0.3}) {
    const double stagnation = cpStagnation(mach);
    const InverseCpConversionContext context = makeContext(mach);
    const std::vector<double> sspec{0.0, 0.5, 1.0};

    for (InverseCpSide side : {InverseCpSide::upper, InverseCpSide::lower}) {
      InverseCpTarget target;
      target.upper = {{0.0, stagnation}, {0.5, stagnation}, {1.0, stagnation}};
      target.lower = {{0.0, stagnation}, {0.5, stagnation}, {1.0, stagnation}};
      std::vector<double> sampleX{1.0, 0.0, 1.0};
      std::vector<InverseCpSide> sides{InverseCpSide::upper,
                                       InverseCpSide::upper,
                                       InverseCpSide::lower};
      if (side == InverseCpSide::lower) {
        sides = {InverseCpSide::upper, InverseCpSide::lower,
                 InverseCpSide::lower};
      }
      const auto grid = makeGrid(sspec, sampleX, sides, 1);
      CHECK(xfoil::inverseCpTargetToQ(target, grid, context).isOk());
    }

    // Correct anchor Cp for upper and lower produces Q = 0 and a valid
    // Cp -> Q -> Cp roundtrip at the anchor.
    for (InverseCpSide side : {InverseCpSide::upper, InverseCpSide::lower}) {
      InverseCpTarget target;
      target.upper = {{0.0, stagnation}, {1.0, stagnation}};
      target.lower = {{0.0, stagnation}, {1.0, stagnation}};
      const std::vector<InverseCpSide> sides{
          InverseCpSide::upper,
          side,
          InverseCpSide::lower};
      const auto grid = makeGrid(sspec, std::vector<double>{1.0, 0.0, 1.0},
                                 sides, 1);
      const auto converted =
          xfoil::inverseCpTargetToQ(target, grid, context);
      CHECK(converted.isOk());
      if (converted.isErr()) {
        return;
      }
      CHECK_EQ(converted.value().points[1].incompressibleVelocityRatio, 0.0);
      const auto back =
          xfoil::inverseQToCpTarget(converted.value(), grid, context);
      CHECK(back.isOk());
      if (back.isErr()) {
        return;
      }
      const std::vector<InverseCpPoint>& sideTarget =
          side == InverseCpSide::upper ? back.value().upper
                                       : back.value().lower;
      bool found = false;
      for (const InverseCpPoint& point : sideTarget) {
        if (point.xOverChord == 0.0) {
          CHECK_NEAR(point.pressureCoefficient, stagnation, kScalarTol,
                     kScalarTol);
          found = true;
        }
      }
      CHECK(found);
    }

    for (double delta : {1.0e-3, 0.5}) {
      InverseCpTarget target;
      const double anchorCp = stagnation - delta;
      target.upper = {{0.0, anchorCp}, {0.5, stagnation}, {1.0, stagnation}};
      target.lower = {{0.0, anchorCp}, {0.5, stagnation}, {1.0, stagnation}};
      CHECK(xfoil::validateInverseCpTarget(target, context).isOk());
      const auto grid = makeGrid(sspec, std::vector<double>{1.0, 0.0, 1.0},
                                 std::vector<InverseCpSide>{
                                     InverseCpSide::upper,
                                     InverseCpSide::upper,
                                     InverseCpSide::lower},
                                 1);
      const InverseCpTarget before = target;
      const auto result =
          xfoil::inverseCpTargetToQ(target, grid, context);
      CHECK(result.isErr());
      if (result.isErr()) {
        CHECK_EQ(result.error().code,
                 std::string("inverseCp.stagnationMismatch"));
      }
      CHECK_EQ(target.upper.size(), before.upper.size());
      for (std::size_t index = 0; index < target.upper.size(); ++index) {
        CHECK_EQ(target.upper[index].xOverChord,
                 before.upper[index].xOverChord);
        CHECK_EQ(target.upper[index].pressureCoefficient,
                 before.upper[index].pressureCoefficient);
      }
    }
  }
}

TEST(unit, InverseCpCapacityPerSideAndSampling) {
  const double mach = 0.3;
  const double stagnation = cpStagnation(mach);
  const InverseCpConversionContext context = makeContext(mach);
  const std::vector<double> sspec{0.0, 0.5, 1.0};
  const auto smallGrid = makeGrid(
      sspec, std::vector<double>{1.0, 0.0, 1.0},
      std::vector<InverseCpSide>{InverseCpSide::upper, InverseCpSide::upper,
                                 InverseCpSide::lower},
      1);

  // The per-side spline boundary is 2500: exactly at the boundary the neutral
  // splind is used, one point above the canonical splina path is used. Both
  // succeed; there is no artificial per-side point cap.
  for (std::size_t count : {std::size_t{2500}, std::size_t{2501}}) {
    InverseCpTarget target;
    target.upper = uniformCpSide(count, stagnation);
    target.lower = uniformCpSide(count, stagnation);
    CHECK(xfoil::validateInverseCpTarget(target, context).isOk());
    const auto result =
        xfoil::inverseCpTargetToQ(target, smallGrid, context);
    CHECK(result.isOk());
    if (result.isOk()) {
      CHECK_EQ(result.value().points.size(), smallGrid.size());
    }
  }

  // Upper and lower are independent; a total above 2500 is allowed when both
  // sides are individually valid.
  {
    InverseCpTarget target;
    target.upper = uniformCpSide(2000, stagnation);
    target.lower = uniformCpSide(3000, stagnation);
    CHECK(xfoil::validateInverseCpTarget(target, context).isOk());
    const auto result =
        xfoil::inverseCpTargetToQ(target, smallGrid, context);
    CHECK(result.isOk());
    if (result.isOk()) {
      CHECK_EQ(result.value().points.size(), smallGrid.size());
    }
  }

  // The sampling grid is validated independently against the target-
  // distribution capacity: exactly 2500 succeeds with no truncation, 2501 is
  // rejected.
  {
    InverseCpTarget target;
    target.upper = uniformCpSide(2, stagnation);
    target.lower = uniformCpSide(2, stagnation);
    const auto grid = uniformSamplingGrid(2500, 0.5);
    const auto result =
        xfoil::inverseCpTargetToQ(target, grid, context);
    CHECK(result.isOk());
    if (result.isOk()) {
      CHECK_EQ(result.value().points.size(), grid.size());
      CHECK_EQ(result.value().points.size(), std::size_t{2500});
    }
  }
  {
    InverseCpTarget target;
    target.upper = uniformCpSide(2, stagnation);
    target.lower = uniformCpSide(2, stagnation);
    const auto grid = uniformSamplingGrid(2501, 0.5);
    const auto result =
        xfoil::inverseCpTargetToQ(target, grid, context);
    CHECK(result.isErr());
    if (result.isErr()) {
      CHECK_EQ(result.error().code,
               std::string("inverseCp.capacityExceeded"));
    }
  }

  // Sampling-grid capacity is independent of the Cp side point counts.
  {
    InverseCpTarget target;
    target.upper = uniformCpSide(2501, stagnation);
    target.lower = uniformCpSide(2501, stagnation);
    const auto grid = uniformSamplingGrid(2501, 0.5);
    const auto result =
        xfoil::inverseCpTargetToQ(target, grid, context);
    CHECK(result.isErr());
    if (result.isErr()) {
      CHECK_EQ(result.error().code,
               std::string("inverseCp.capacityExceeded"));
    }
  }
}

// End: tests/unit/InverseCpConversionTests.cpp
