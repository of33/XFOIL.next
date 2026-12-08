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

// File: tests/unit/InverseCpDraftTests.cpp
// Pure inverse Cp draft contracts: full-profile control-point evaluation,
// selected-region additive ΔCp with C1 attachment, explicit evaluation grids,
// validation/atomic failure, exact source preservation outside the region and
// owning results. No workspace, GUI, file or Q conversion is involved.

#include "TestSupport.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "xfoil/InverseCpDraft.h"

namespace {

using xfoil::FullProfileInverseCpDraft;
using xfoil::InverseCpCurveDraft;
using xfoil::InverseCpDeltaPoint;
using xfoil::InverseCpPoint;
using xfoil::InverseCpSide;
using xfoil::InverseCpTarget;
using xfoil::SelectedRegionInverseCpDraft;

InverseCpPoint point(double x, double cp) {
  return InverseCpPoint{x, cp};
}

std::vector<InverseCpPoint> curve(
    std::initializer_list<std::pair<double, double>> values) {
  std::vector<InverseCpPoint> points;
  points.reserve(values.size());
  for (const auto& value : values) {
    points.push_back(point(value.first, value.second));
  }
  return points;
}

std::vector<double> grid(std::initializer_list<double> values) {
  return std::vector<double>(values);
}

double sourceUpper(double x) {
  return -0.5 + 0.3 * x - 0.2 * x * x;
}

double sourceLower(double x) {
  return 0.2 - 0.1 * x;
}

InverseCpTarget sourceTarget(std::size_t count = 11) {
  InverseCpTarget source;
  source.upper.reserve(count);
  source.lower.reserve(count);
  for (std::size_t index = 0; index < count; ++index) {
    const double x =
        static_cast<double>(index) / static_cast<double>(count - 1);
    source.upper.push_back(point(x, sourceUpper(x)));
    source.lower.push_back(point(x, sourceLower(x)));
  }
  return source;
}

FullProfileInverseCpDraft makeFullDraft(
    const std::vector<InverseCpPoint>& upper,
    const std::vector<InverseCpPoint>& lower) {
  FullProfileInverseCpDraft draft;
  draft.upper.controlPoints = upper;
  draft.lower.controlPoints = lower;
  return draft;
}

SelectedRegionInverseCpDraft makeRegionDraft(
    InverseCpSide side, double start, double end,
    std::vector<InverseCpDeltaPoint> points) {
  SelectedRegionInverseCpDraft draft;
  draft.side = side;
  draft.startXOverChord = start;
  draft.endXOverChord = end;
  draft.controlPoints = std::move(points);
  return draft;
}

double cpAt(const std::vector<InverseCpPoint>& side, double x) {
  for (std::size_t index = 0; index < side.size(); ++index) {
    if (side[index].xOverChord == x) {
      return side[index].pressureCoefficient;
    }
  }
  return std::numeric_limits<double>::quiet_NaN();
}

}  // namespace

TEST(unit, InverseCpFullDraftLinearControlPoints) {
  const FullProfileInverseCpDraft draft = makeFullDraft(
      curve({{0.0, -0.2}, {0.5, -0.6}, {1.0, 0.1}}),
      curve({{0.0, -0.1}, {0.5, 0.2}, {1.0, 0.0}}));
  const std::vector<double> upperGrid = grid({0.0, 0.25, 0.5, 0.75, 1.0});
  const std::vector<double> lowerGrid = grid({0.0, 0.25, 0.5, 0.75, 1.0});

  const auto result =
      xfoil::evaluateFullProfileCpDraft(draft, upperGrid, lowerGrid);
  CHECK(result.isOk());
  if (!result.isOk()) {
    return;
  }
  CHECK_EQ(result.value().upper.size(), upperGrid.size());
  CHECK_EQ(result.value().lower.size(), lowerGrid.size());
  CHECK_NEAR(cpAt(result.value().upper, 0.0), -0.2, 1.0e-12, 0.0);
  CHECK_NEAR(cpAt(result.value().upper, 0.5), -0.6, 1.0e-12, 0.0);
  CHECK_NEAR(cpAt(result.value().upper, 1.0), 0.1, 1.0e-12, 0.0);
  CHECK_NEAR(cpAt(result.value().lower, 0.5), 0.2, 1.0e-12, 0.0);
}

TEST(unit, InverseCpFullDraftCubicControlPoints) {
  std::vector<InverseCpPoint> upper;
  for (std::size_t index = 0; index <= 4; ++index) {
    const double x = static_cast<double>(index) / 4.0;
    upper.push_back(point(x, 1.0 - 3.0 * x + 2.0 * x * x - x * x * x));
  }
  const FullProfileInverseCpDraft draft =
      makeFullDraft(upper, curve({{0.0, 0.0}, {1.0, 0.0}}));
  std::vector<double> upperGrid;
  for (std::size_t index = 0; index <= 8; ++index) {
    upperGrid.push_back(static_cast<double>(index) / 8.0);
  }
  const std::vector<double> lowerGrid = grid({0.0, 1.0});

  const auto result =
      xfoil::evaluateFullProfileCpDraft(draft, upperGrid, lowerGrid);
  CHECK(result.isOk());
  if (!result.isOk()) {
    return;
  }
  for (const InverseCpPoint& control : upper) {
    CHECK_NEAR(cpAt(result.value().upper, control.xOverChord),
               control.pressureCoefficient, 1.0e-12, 0.0);
  }
}

TEST(unit, InverseCpFullDraftDifferentUpperLowerGrids) {
  const FullProfileInverseCpDraft draft = makeFullDraft(
      curve({{0.0, -0.2}, {0.5, -0.6}, {1.0, 0.1}}),
      curve({{0.0, -0.1}, {0.5, 0.2}, {1.0, 0.0}}));
  std::vector<double> upperGrid;
  for (std::size_t index = 0; index <= 10; ++index) {
    upperGrid.push_back(static_cast<double>(index) / 10.0);
  }
  const std::vector<double> lowerGrid = grid({0.0, 0.3, 0.6, 1.0});

  const auto result =
      xfoil::evaluateFullProfileCpDraft(draft, upperGrid, lowerGrid);
  CHECK(result.isOk());
  if (!result.isOk()) {
    return;
  }
  CHECK_EQ(result.value().upper.size(), upperGrid.size());
  CHECK_EQ(result.value().lower.size(), lowerGrid.size());
  for (std::size_t index = 0; index < upperGrid.size(); ++index) {
    CHECK_EQ(result.value().upper[index].xOverChord, upperGrid[index]);
  }
  for (std::size_t index = 0; index < lowerGrid.size(); ++index) {
    CHECK_EQ(result.value().lower[index].xOverChord, lowerGrid[index]);
  }
}

TEST(unit, InverseCpFullDraftDoesNotAdjustStagnationCp) {
  const FullProfileInverseCpDraft draft = makeFullDraft(
      curve({{0.0, -0.2}, {0.5, 2.0}, {1.0, 0.1}}),
      curve({{0.0, -0.1}, {0.5, 0.2}, {1.0, 0.0}}));
  const std::vector<double> evaluationGrid = grid({0.0, 0.5, 1.0});
  const auto result = xfoil::evaluateFullProfileCpDraft(
      draft, evaluationGrid, evaluationGrid);
  CHECK(result.isOk());
  if (!result.isOk()) {
    return;
  }
  CHECK_NEAR(cpAt(result.value().upper, 0.5), 2.0, 1.0e-12, 0.0);
}

TEST(unit, InverseCpFullDraftValidation) {
  const std::vector<double> goodGrid = grid({0.0, 1.0});
  const std::vector<double> goodLower = grid({0.0, 1.0});
  const InverseCpCurveDraft goodLowerCurve = [] {
    InverseCpCurveDraft curveDraft;
    curveDraft.controlPoints = curve({{0.0, 0.0}, {1.0, 0.0}});
    return curveDraft;
  }();

  const auto checkFullError =
      [&](const std::vector<InverseCpPoint>& upper,
          const std::string& expected) {
        FullProfileInverseCpDraft draft;
        draft.upper.controlPoints = upper;
        draft.lower = goodLowerCurve;
        const auto result = xfoil::evaluateFullProfileCpDraft(
            draft, goodGrid, goodLower);
        CHECK(result.isErr());
        if (result.isErr()) {
          CHECK_EQ(result.error().code, expected);
        }
      };

  checkFullError(curve({{0.0, 0.0}}), "inverseCp.tooFewControlPoints");
  checkFullError(curve({{0.1, 0.0}, {0.5, 0.1}, {1.0, 0.0}}),
                 "inverseCp.incompleteCoverage");
  checkFullError(curve({{0.0, 0.0}, {0.5, 0.1}, {0.9, 0.0}}),
                 "inverseCp.incompleteCoverage");
  checkFullError(curve({{0.0, 0.0}, {0.6, 0.1}, {0.5, 0.2}, {1.0, 0.0}}),
                 "inverseCp.nonMonotonic");
  checkFullError(curve({{0.0, 0.0}, {0.5, 0.1}, {0.5, 0.2}, {1.0, 0.0}}),
                 "inverseCp.nonMonotonic");
  checkFullError(
      curve({{0.0, 0.0},
             {std::numeric_limits<double>::quiet_NaN(), 0.1},
             {1.0, 0.0}}),
      "inverseCp.invalidControlPoints");
  checkFullError(
      curve({{0.0, 0.0},
             {0.5, std::numeric_limits<double>::infinity()},
             {1.0, 0.0}}),
      "inverseCp.nonFiniteCp");
  checkFullError(curve({{0.0, 0.0}, {-0.5, 0.1}, {1.0, 0.0}}),
                 "inverseCp.invalidControlPoints");

  std::vector<InverseCpPoint> tooMany;
  tooMany.reserve(xfoil::inverseCpSplineBoundary + 1);
  for (std::size_t index = 0; index <= xfoil::inverseCpSplineBoundary;
       ++index) {
    const double x = static_cast<double>(index) /
                     static_cast<double>(xfoil::inverseCpSplineBoundary);
    tooMany.push_back(point(x, x));
  }
  checkFullError(tooMany, "inverseCp.capacityExceeded");
}

TEST(unit, InverseCpEvaluationGridValidation) {
  const FullProfileInverseCpDraft draft = makeFullDraft(
      curve({{0.0, 0.0}, {1.0, 0.0}}),
      curve({{0.0, 0.0}, {1.0, 0.0}}));
  const std::vector<double> good = grid({0.0, 1.0});

  const auto checkGridError = [&](const std::vector<double>& upper,
                                  const std::string& expected) {
    const auto result =
        xfoil::evaluateFullProfileCpDraft(draft, upper, good);
    CHECK(result.isErr());
    if (result.isErr()) {
      CHECK_EQ(result.error().code, expected);
    }
  };

  checkGridError(grid({0.0}), "inverseCp.invalidEvaluationGrid");
  checkGridError(grid({0.0, 0.5}), "inverseCp.incompleteCoverage");
  checkGridError(grid({0.5, 1.0}), "inverseCp.incompleteCoverage");
  checkGridError(grid({0.0, 0.6, 0.5, 1.0}), "inverseCp.nonMonotonic");
  checkGridError(grid({0.0, 0.5, 0.5, 1.0}), "inverseCp.nonMonotonic");
  checkGridError(grid({0.0, 0.5, 1.2}), "inverseCp.invalidEvaluationGrid");
  checkGridError(
      grid({0.0, std::numeric_limits<double>::quiet_NaN(), 1.0}),
      "inverseCp.invalidEvaluationGrid");

  std::vector<double> tooMany;
  tooMany.reserve(xfoil::maxInverseCpSamplingPoints + 1);
  for (std::size_t index = 0; index <= xfoil::maxInverseCpSamplingPoints;
       ++index) {
    tooMany.push_back(static_cast<double>(index) /
                      static_cast<double>(xfoil::maxInverseCpSamplingPoints));
  }
  checkGridError(tooMany, "inverseCp.capacityExceeded");
}

TEST(unit, InverseCpFullDraftDoesNotMutateInputs) {
  FullProfileInverseCpDraft draft = makeFullDraft(
      curve({{0.0, -0.2}, {0.5, -0.6}, {1.0, 0.1}}),
      curve({{0.0, -0.1}, {0.5, 0.2}, {1.0, 0.0}}));
  const FullProfileInverseCpDraft before = draft;
  std::vector<double> upperGrid = grid({0.0, 0.25, 0.5, 0.75, 1.0});
  std::vector<double> lowerGrid = grid({0.0, 0.5, 1.0});
  const std::vector<double> upperBefore = upperGrid;
  const std::vector<double> lowerBefore = lowerGrid;

  const auto result =
      xfoil::evaluateFullProfileCpDraft(draft, upperGrid, lowerGrid);
  CHECK(result.isOk());
  CHECK_EQ(draft.upper.controlPoints.size(),
           before.upper.controlPoints.size());
  for (std::size_t index = 0; index < draft.upper.controlPoints.size();
       ++index) {
    CHECK_EQ(draft.upper.controlPoints[index].xOverChord,
             before.upper.controlPoints[index].xOverChord);
    CHECK_EQ(draft.upper.controlPoints[index].pressureCoefficient,
             before.upper.controlPoints[index].pressureCoefficient);
  }
  CHECK(upperGrid == upperBefore);
  CHECK(lowerGrid == lowerBefore);
}

TEST(unit, InverseCpFullDraftResultIsOwning) {
  xfoil::InverseCpTarget target;
  {
    const FullProfileInverseCpDraft draft = makeFullDraft(
        curve({{0.0, -0.2}, {0.5, -0.6}, {1.0, 0.1}}),
        curve({{0.0, -0.1}, {0.5, 0.2}, {1.0, 0.0}}));
    std::vector<double> upperGrid = grid({0.0, 0.5, 1.0});
    std::vector<double> lowerGrid = grid({0.0, 0.5, 1.0});
    const auto result =
        xfoil::evaluateFullProfileCpDraft(draft, upperGrid, lowerGrid);
    CHECK(result.isOk());
    if (result.isOk()) {
      target = result.value();
    }
  }
  CHECK_EQ(target.upper.size(), std::size_t{3});
  CHECK_EQ(target.lower.size(), std::size_t{3});
  CHECK_NEAR(cpAt(target.upper, 0.5), -0.6, 1.0e-12, 0.0);
}

TEST(unit, InverseCpSelectedRegionUpper) {
  const InverseCpTarget source = sourceTarget();
  const std::vector<double> evaluationGrid = grid(
      {0.0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0});
  const SelectedRegionInverseCpDraft draft = makeRegionDraft(
      InverseCpSide::upper, 0.3, 0.7,
      {InverseCpDeltaPoint{0.3, 0.0}, InverseCpDeltaPoint{0.5, 0.4},
       InverseCpDeltaPoint{0.7, 0.0}});

  const auto result = xfoil::applySelectedRegionCpDraft(
      source, draft, evaluationGrid, evaluationGrid);
  CHECK(result.isOk());
  if (!result.isOk()) {
    return;
  }
  CHECK_NEAR(cpAt(result.value().upper, 0.5),
             sourceUpper(0.5) + 0.4, 1.0e-9, 0.0);
  CHECK_NEAR(cpAt(result.value().upper, 0.3), sourceUpper(0.3), 1.0e-12,
             0.0);
  CHECK_NEAR(cpAt(result.value().upper, 0.7), sourceUpper(0.7), 1.0e-12,
             0.0);
  CHECK_NEAR(cpAt(result.value().upper, 0.2), sourceUpper(0.2), 1.0e-12,
             0.0);
  CHECK_NEAR(cpAt(result.value().upper, 0.8), sourceUpper(0.8), 1.0e-12,
             0.0);
  for (const double x : {0.0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9,
                         1.0}) {
    CHECK_NEAR(cpAt(result.value().lower, x), sourceLower(x), 1.0e-12,
               0.0);
  }
}

TEST(unit, InverseCpSelectedRegionLowerAndReversedInput) {
  const InverseCpTarget source = sourceTarget();
  const std::vector<double> evaluationGrid =
      grid({0.0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0});
  const SelectedRegionInverseCpDraft forward = makeRegionDraft(
      InverseCpSide::lower, 0.2, 0.8,
      {InverseCpDeltaPoint{0.2, 0.0}, InverseCpDeltaPoint{0.5, -0.3},
       InverseCpDeltaPoint{0.8, 0.0}});
  const SelectedRegionInverseCpDraft reversed = makeRegionDraft(
      InverseCpSide::lower, 0.8, 0.2,
      {InverseCpDeltaPoint{0.2, 0.0}, InverseCpDeltaPoint{0.5, -0.3},
       InverseCpDeltaPoint{0.8, 0.0}});

  const auto forwardResult = xfoil::applySelectedRegionCpDraft(
      source, forward, evaluationGrid, evaluationGrid);
  const auto reversedResult = xfoil::applySelectedRegionCpDraft(
      source, reversed, evaluationGrid, evaluationGrid);
  CHECK(forwardResult.isOk());
  CHECK(reversedResult.isOk());
  if (!forwardResult.isOk() || !reversedResult.isOk()) {
    return;
  }
  CHECK_NEAR(cpAt(forwardResult.value().lower, 0.5),
             sourceLower(0.5) - 0.3, 1.0e-9, 0.0);
  for (std::size_t index = 0; index < evaluationGrid.size(); ++index) {
    CHECK_EQ(forwardResult.value().lower[index].xOverChord,
             reversedResult.value().lower[index].xOverChord);
    CHECK_EQ(forwardResult.value().lower[index].pressureCoefficient,
             reversedResult.value().lower[index].pressureCoefficient);
  }
  for (const double x : evaluationGrid) {
    CHECK_NEAR(cpAt(forwardResult.value().upper, x), sourceUpper(x), 1.0e-12,
               0.0);
  }
}

TEST(unit, InverseCpSelectedRegionHasC1Boundaries) {
  InverseCpTarget source;
  source.upper = curve({{0.0, -0.5}, {1.0, -0.5}});
  source.lower = curve({{0.0, 0.2}, {1.0, 0.2}});
  const double start = 0.3;
  const double end = 0.7;
  const double h = 1.0e-5;
  const std::vector<double> evaluationGrid =
      grid({0.0, start - h, start, start + h, 0.5, end - h, end, end + h, 1.0});
  const SelectedRegionInverseCpDraft draft = makeRegionDraft(
      InverseCpSide::upper, start, end,
      {InverseCpDeltaPoint{start, 0.0}, InverseCpDeltaPoint{0.5, 0.5},
       InverseCpDeltaPoint{end, 0.0}});

  const auto result = xfoil::applySelectedRegionCpDraft(
      source, draft, evaluationGrid, evaluationGrid);
  CHECK(result.isOk());
  if (!result.isOk()) {
    return;
  }
  CHECK_NEAR(cpAt(result.value().upper, start), -0.5, 1.0e-12, 0.0);
  CHECK_NEAR(cpAt(result.value().upper, end), -0.5, 1.0e-12, 0.0);
  const double leftSlope =
      (cpAt(result.value().upper, start + h) -
       cpAt(result.value().upper, start)) /
      h;
  const double rightSlope =
      (cpAt(result.value().upper, end) -
       cpAt(result.value().upper, end - h)) /
      h;
  CHECK_NEAR(leftSlope, 0.0, 2.0e-3, 0.0);
  CHECK_NEAR(rightSlope, 0.0, 2.0e-3, 0.0);
}

TEST(unit, InverseCpSelectedRegionShortRegionAndTrivialDelta) {
  const InverseCpTarget source = sourceTarget();
  const std::vector<double> evaluationGrid =
      grid({0.0, 0.4, 0.4001, 1.0});
  const SelectedRegionInverseCpDraft draft = makeRegionDraft(
      InverseCpSide::upper, 0.4, 0.4001,
      {InverseCpDeltaPoint{0.4, 0.0}, InverseCpDeltaPoint{0.4001, 0.0}});
  const auto result = xfoil::applySelectedRegionCpDraft(
      source, draft, evaluationGrid, evaluationGrid);
  CHECK(result.isOk());
  if (!result.isOk()) {
    return;
  }
  for (const double x : evaluationGrid) {
    CHECK_NEAR(cpAt(result.value().upper, x), sourceUpper(x), 1.0e-12, 0.0);
    CHECK_NEAR(cpAt(result.value().lower, x), sourceLower(x), 1.0e-12, 0.0);
  }
}

TEST(unit, InverseCpSelectedRegionValidation) {
  const InverseCpTarget source = sourceTarget();
  const std::vector<double> evaluationGrid = grid({0.0, 0.5, 1.0});

  const auto checkDeltaError =
      [&](const SelectedRegionInverseCpDraft& draft,
          const std::string& expected) {
        const auto result = xfoil::applySelectedRegionCpDraft(
            source, draft, evaluationGrid, evaluationGrid);
        CHECK(result.isErr());
        if (result.isErr()) {
          CHECK_EQ(result.error().code, expected);
        }
      };

  checkDeltaError(
      makeRegionDraft(InverseCpSide::upper, 0.5, 0.5,
                      {InverseCpDeltaPoint{0.5, 0.0}}),
      "inverseCp.invalidRegion");
  checkDeltaError(
      makeRegionDraft(InverseCpSide::upper, -0.1, 0.7,
                      {InverseCpDeltaPoint{-0.1, 0.0},
                       InverseCpDeltaPoint{0.7, 0.0}}),
      "inverseCp.invalidRegion");
  checkDeltaError(
      makeRegionDraft(InverseCpSide::upper, 0.3, 1.2,
                      {InverseCpDeltaPoint{0.3, 0.0},
                       InverseCpDeltaPoint{1.2, 0.0}}),
      "inverseCp.invalidRegion");
  checkDeltaError(
      makeRegionDraft(InverseCpSide::upper, 0.3, 0.7,
                      {InverseCpDeltaPoint{0.5, 0.0}}),
      "inverseCp.tooFewControlPoints");
  checkDeltaError(
      makeRegionDraft(InverseCpSide::upper, 0.3, 0.7,
                      {InverseCpDeltaPoint{0.31, 0.0},
                       InverseCpDeltaPoint{0.7, 0.0}}),
      "inverseCp.endpointConstraint");
  checkDeltaError(
      makeRegionDraft(InverseCpSide::upper, 0.3, 0.7,
                      {InverseCpDeltaPoint{0.3, 0.1},
                       InverseCpDeltaPoint{0.7, 0.0}}),
      "inverseCp.endpointConstraint");
  checkDeltaError(
      makeRegionDraft(InverseCpSide::upper, 0.3, 0.7,
                      {InverseCpDeltaPoint{0.3, 0.0},
                       InverseCpDeltaPoint{0.8, 0.0}}),
      "inverseCp.invalidControlPoints");
  checkDeltaError(
      makeRegionDraft(InverseCpSide::upper, 0.3, 0.7,
                      {InverseCpDeltaPoint{0.3, 0.0},
                       InverseCpDeltaPoint{0.6, 0.2},
                       InverseCpDeltaPoint{0.5, 0.1},
                       InverseCpDeltaPoint{0.7, 0.0}}),
      "inverseCp.nonMonotonic");
  checkDeltaError(
      makeRegionDraft(InverseCpSide::upper, 0.3, 0.7,
                      {InverseCpDeltaPoint{0.3, 0.0},
                       InverseCpDeltaPoint{0.5, 0.2},
                       InverseCpDeltaPoint{0.5, 0.3},
                       InverseCpDeltaPoint{0.7, 0.0}}),
      "inverseCp.nonMonotonic");
  checkDeltaError(
      makeRegionDraft(InverseCpSide::upper, 0.3, 0.7,
                      {InverseCpDeltaPoint{0.3, 0.0},
                       InverseCpDeltaPoint{
                           std::numeric_limits<double>::quiet_NaN(), 0.2},
                       InverseCpDeltaPoint{0.7, 0.0}}),
      "inverseCp.invalidControlPoints");
  checkDeltaError(
      makeRegionDraft(InverseCpSide::upper, 0.3, 0.7,
                      {InverseCpDeltaPoint{0.3, 0.0},
                       InverseCpDeltaPoint{
                           0.5, std::numeric_limits<double>::infinity()},
                       InverseCpDeltaPoint{0.7, 0.0}}),
      "inverseCp.nonFiniteCp");

  std::vector<InverseCpDeltaPoint> tooMany;
  tooMany.reserve(xfoil::inverseCpSplineBoundary + 1);
  for (std::size_t index = 0; index <= xfoil::inverseCpSplineBoundary;
       ++index) {
    const double fraction =
        static_cast<double>(index) /
        static_cast<double>(xfoil::inverseCpSplineBoundary);
    const double x = 0.3 + 0.4 * fraction;
    const bool boundary = index == 0 || index == xfoil::inverseCpSplineBoundary;
    tooMany.push_back(
        InverseCpDeltaPoint{x, boundary ? 0.0 : 0.1});
  }
  checkDeltaError(makeRegionDraft(InverseCpSide::upper, 0.3, 0.7, tooMany),
                  "inverseCp.capacityExceeded");

  InverseCpTarget broken = source;
  broken.lower.clear();
  const auto missingSide = xfoil::applySelectedRegionCpDraft(
      broken,
      makeRegionDraft(InverseCpSide::upper, 0.3, 0.7,
                      {InverseCpDeltaPoint{0.3, 0.0},
                       InverseCpDeltaPoint{0.7, 0.0}}),
      evaluationGrid, evaluationGrid);
  CHECK(missingSide.isErr());
  if (missingSide.isErr()) {
    CHECK_EQ(missingSide.error().code, std::string("inverseCp.missingSide"));
  }
}

TEST(unit, InverseCpSelectedRegionDoesNotMutateInputs) {
  const InverseCpTarget source = sourceTarget();
  const InverseCpTarget sourceBefore = source;
  std::vector<double> evaluationGrid =
      grid({0.0, 0.25, 0.5, 0.75, 1.0});
  const std::vector<double> gridBefore = evaluationGrid;
  SelectedRegionInverseCpDraft draft = makeRegionDraft(
      InverseCpSide::upper, 0.25, 0.75,
      {InverseCpDeltaPoint{0.25, 0.0}, InverseCpDeltaPoint{0.5, 0.2},
       InverseCpDeltaPoint{0.75, 0.0}});
  const SelectedRegionInverseCpDraft draftBefore = draft;

  const auto result = xfoil::applySelectedRegionCpDraft(
      source, draft, evaluationGrid, evaluationGrid);
  CHECK(result.isOk());
  CHECK(evaluationGrid == gridBefore);
  CHECK_EQ(source.upper.size(), sourceBefore.upper.size());
  for (std::size_t index = 0; index < source.upper.size(); ++index) {
    CHECK_EQ(source.upper[index].xOverChord, sourceBefore.upper[index].xOverChord);
    CHECK_EQ(source.upper[index].pressureCoefficient,
             sourceBefore.upper[index].pressureCoefficient);
  }
  CHECK_EQ(draft.controlPoints.size(), draftBefore.controlPoints.size());
  for (std::size_t index = 0; index < draft.controlPoints.size(); ++index) {
    CHECK_EQ(draft.controlPoints[index].xOverChord,
             draftBefore.controlPoints[index].xOverChord);
    CHECK_EQ(draft.controlPoints[index].deltaPressureCoefficient,
             draftBefore.controlPoints[index].deltaPressureCoefficient);
  }
}

TEST(unit, InverseCpSelectedRegionResultIsOwning) {
  xfoil::InverseCpTarget target;
  {
    const InverseCpTarget source = sourceTarget();
    std::vector<double> evaluationGrid =
        grid({0.0, 0.25, 0.5, 0.75, 1.0});
    const SelectedRegionInverseCpDraft draft = makeRegionDraft(
        InverseCpSide::upper, 0.25, 0.75,
        {InverseCpDeltaPoint{0.25, 0.0}, InverseCpDeltaPoint{0.5, 0.2},
         InverseCpDeltaPoint{0.75, 0.0}});
    const auto result = xfoil::applySelectedRegionCpDraft(
        source, draft, evaluationGrid, evaluationGrid);
    CHECK(result.isOk());
    if (result.isOk()) {
      target = result.value();
    }
  }
  CHECK_EQ(target.upper.size(), std::size_t{5});
  CHECK_EQ(target.lower.size(), std::size_t{5});
  CHECK_NEAR(cpAt(target.upper, 0.5), sourceUpper(0.5) + 0.2, 1.0e-9, 0.0);
}


TEST(unit, InverseCpDraftMinimumSpacingContract) {
  CHECK_EQ(xfoil::inverseCpDraftMinimumSpacing, 1.0e-5);

  const std::vector<double> upperGrid = grid({0.0, 0.5, 1.0});
  const std::vector<double> lowerGrid = grid({0.0, 0.5, 1.0});
  const auto evaluateFull = [&](const std::vector<InverseCpPoint>& upper) {
    FullProfileInverseCpDraft draft = makeFullDraft(
        upper, curve({{0.0, 0.0}, {1.0, 0.0}}));
    return xfoil::evaluateFullProfileCpDraft(draft, upperGrid, lowerGrid);
  };

  const auto exactLimit = evaluateFull(
      curve({{0.0, 0.0},
             {xfoil::inverseCpDraftMinimumSpacing, 0.1},
             {1.0, 0.0}}));
  CHECK(exactLimit.isOk());

  const auto belowLimit = evaluateFull(
      curve({{0.0, 0.0},
             {0.5 * xfoil::inverseCpDraftMinimumSpacing, 0.1},
             {1.0, 0.0}}));
  CHECK(belowLimit.isErr());
  if (belowLimit.isErr()) {
    CHECK_EQ(belowLimit.error().code, std::string("inverseCp.minimumSpacing"));
  }

  const InverseCpTarget source = sourceTarget();
  const std::vector<double> evaluationGrid = grid({0.0, 0.5, 1.0});
  const auto regionExact = xfoil::applySelectedRegionCpDraft(
      source,
      makeRegionDraft(InverseCpSide::upper, 0.4, 0.5,
                      {InverseCpDeltaPoint{0.4, 0.0},
                       InverseCpDeltaPoint{
                           0.4 + xfoil::inverseCpDraftMinimumSpacing, 0.1},
                       InverseCpDeltaPoint{0.5, 0.0}}),
      evaluationGrid, evaluationGrid);
  CHECK(regionExact.isOk());

  const auto regionBelow = xfoil::applySelectedRegionCpDraft(
      source,
      makeRegionDraft(InverseCpSide::upper, 0.4, 0.5,
                      {InverseCpDeltaPoint{0.4, 0.0},
                       InverseCpDeltaPoint{
                           0.4 + 0.5 * xfoil::inverseCpDraftMinimumSpacing,
                           0.1},
                       InverseCpDeltaPoint{0.5, 0.0}}),
      evaluationGrid, evaluationGrid);
  CHECK(regionBelow.isErr());
  if (regionBelow.isErr()) {
    CHECK_EQ(regionBelow.error().code,
             std::string("inverseCp.minimumSpacing"));
  }
}

// End: tests/unit/InverseCpDraftTests.cpp
