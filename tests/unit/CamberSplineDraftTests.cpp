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

// File: tests/unit/CamberSplineDraftTests.cpp
// Public contract tests for the GUI-independent Added-Camber/Added-Loading
// spline-draft evaluators and the canonical read-only evaluation grid.

#include "TestSupport.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "xfoil/CamberDesignWorkspace.h"
#include "xfoil/CamberSplineDraft.h"
#include "xfoil/Types.h"
#include "xfoil/core/geometry/Naca.h"
#include "xfoil/core/geometry/GeometryParameters.h"
#include "xfoil/core/geometry_design/CamberSession.h"
#include "xfoil/core/geometry_design/GeometryDesignBuffer.h"
#include "xfoil/core/math/Spline.h"
#include "xfoil/geometry/AirfoilGeometry.h"

namespace {

using xfoil::AddedCamberPoint;
using xfoil::AddedLoadingDraftEvaluation;
using xfoil::AddedLoadingPoint;
using xfoil::AddedLoadingSummary;
using xfoil::CamberDesignWorkspace;
using xfoil::CamberEvaluationGrid;
using xfoil::Point2D;
using xfoil::geometry::AirfoilGeometry;

AirfoilGeometry makeNaca(int designation, bool sharpTrailingEdge = false) {
  const auto result =
      xfoil::core::geometry::nacaAirfoil(designation, sharpTrailingEdge, 123);
  if (result.isErr()) {
    throw std::runtime_error("NACA geometry creation failed");
  }
  const auto& buffer = result.value().buffer;
  std::vector<Point2D> points;
  points.reserve(buffer.x.size());
  for (std::size_t index = 0; index < buffer.x.size(); ++index) {
    points.push_back(Point2D{buffer.x[index], buffer.y[index]});
  }
  AirfoilGeometry geometry;
  if (!geometry.assign(buffer.name, points).success()) {
    throw std::runtime_error("AirfoilGeometry assignment failed");
  }
  return geometry;
}

CamberEvaluationGrid uniformGrid(double lower, double upper,
                                 std::size_t count) {
  CamberEvaluationGrid grid;
  grid.xOrigin = 0.0;
  grid.xChord = 1.0;
  grid.momentReference = 0.25;
  grid.x.reserve(count);
  for (std::size_t index = 0; index < count; ++index) {
    grid.x.push_back(lower + (upper - lower) *
                                 static_cast<double>(index) /
                                 static_cast<double>(count - 1));
  }
  return grid;
}

double maxAbsDifference(const std::vector<AddedCamberPoint>& first,
                        const std::vector<AddedCamberPoint>& second) {
  if (first.size() != second.size()) {
    return 1.0e9;
  }
  double difference = 0.0;
  for (std::size_t index = 0; index < first.size(); ++index) {
    difference = std::max(difference, std::abs(first[index].x - second[index].x));
    difference = std::max(difference, std::abs(first[index].y - second[index].y));
  }
  return difference;
}

double maxAbsDifference(const std::vector<AddedLoadingPoint>& first,
                        const std::vector<AddedLoadingPoint>& second) {
  if (first.size() != second.size()) {
    return 1.0e9;
  }
  double difference = 0.0;
  for (std::size_t index = 0; index < first.size(); ++index) {
    difference = std::max(difference, std::abs(first[index].x - second[index].x));
    difference = std::max(
        difference, std::abs(first[index].deltaCp - second[index].deltaCp));
  }
  return difference;
}

std::vector<AddedCamberPoint> appliedCamberCurve(
    const AirfoilGeometry& geometry,
    std::span<const AddedCamberPoint> control) {
  const auto coordinates = geometry.coordinates();
  const std::size_t count = coordinates.size();
  xfoil::core::geometry_design::GeometryDesignBuffer buffer;
  buffer.x.resize(count);
  buffer.y.resize(count);
  buffer.s.resize(count);
  buffer.xp.resize(count);
  buffer.yp.resize(count);
  for (std::size_t index = 0; index < count; ++index) {
    buffer.x[index] = coordinates[index].x;
    buffer.y[index] = coordinates[index].y;
  }
  xfoil::core::math::scalc(buffer.x, buffer.y, buffer.s);
  xfoil::core::math::segspl(buffer.x, buffer.s, buffer.xp);
  xfoil::core::math::segspl(buffer.y, buffer.s, buffer.yp);
  auto session = xfoil::core::geometry_design::initCamberSession(buffer);
  std::vector<xfoil::core::geometry_design::CamberInputPoint> points;
  points.reserve(control.size());
  for (const AddedCamberPoint& point : control) {
    points.push_back({point.x, point.y});
  }
  xfoil::core::geometry_design::inputAddedCamberPoints(session, points);
  std::vector<AddedCamberPoint> applied;
  applied.reserve(session.ncam);
  for (std::size_t index = 0; index < session.ncam; ++index) {
    applied.push_back(AddedCamberPoint{
        (session.xcam[index] - session.xcam.front()) / session.xbch,
        session.ycam[index] / session.xbch});
  }
  return applied;
}

}  // namespace

TEST(unit, CamberSplineDraftMinimumSpacingIsSemanticallyOwn) {
  CHECK_NEAR(xfoil::camberSplineDraftMinimumSpacing, 1.0e-5, 0.0, 0.0);
}

TEST(unit, CamberSplineDraftEvaluatesAbsolutePointsExactly) {
  const CamberEvaluationGrid grid = uniformGrid(0.0, 1.0, 5);
  const std::vector<AddedCamberPoint> control = {
      {0.0, 0.0}, {0.5, 0.02}, {1.0, 0.0}};
  const auto result = xfoil::evaluateAddedCamberSplineDraft(control, grid);
  CHECK(result.isOk());
  if (!result.isOk()) {
    return;
  }
  CHECK_EQ(result.value().size(), std::size_t{5});
  CHECK_NEAR(result.value()[0].y, 0.0, 1.0e-12, 1.0e-12);
  CHECK_NEAR(result.value()[2].y, 0.02, 1.0e-12, 1.0e-12);
  CHECK_NEAR(result.value()[4].y, 0.0, 1.0e-12, 1.0e-12);
}

TEST(unit, CamberSplineDraftDoesNotMutateInput) {
  const CamberEvaluationGrid grid = uniformGrid(0.0, 1.0, 7);
  const std::vector<AddedCamberPoint> control = {
      {0.8, 0.01}, {0.2, -0.01}, {0.5, 0.02}};
  const std::vector<AddedCamberPoint> copy = control;
  const auto result = xfoil::evaluateAddedCamberSplineDraft(control, grid);
  CHECK(result.isOk());
  CHECK_EQ(control.size(), copy.size());
  for (std::size_t index = 0; index < control.size(); ++index) {
    CHECK_NEAR(control[index].x, copy[index].x, 0.0, 0.0);
    CHECK_NEAR(control[index].y, copy[index].y, 0.0, 0.0);
  }
}

TEST(unit, CamberSplineDraftPreservesSlopeBreakDuplicates) {
  const CamberEvaluationGrid grid = uniformGrid(0.0, 1.0, 5);
  const std::vector<AddedCamberPoint> control = {
      {0.0, 0.0}, {0.5, 0.01}, {0.5, -0.01}, {1.0, 0.0}};
  const auto result = xfoil::evaluateAddedCamberSplineDraft(control, grid);
  CHECK(result.isOk());
}

TEST(unit, CamberSplineDraftRejectsInvalidInput) {
  const CamberEvaluationGrid grid = uniformGrid(0.0, 1.0, 5);
  const std::vector<AddedCamberPoint> tooFew = {{0.0, 0.0}};
  const auto tooFewResult =
      xfoil::evaluateAddedCamberSplineDraft(tooFew, grid);
  CHECK(tooFewResult.isErr());
  if (tooFewResult.isErr()) {
    CHECK_EQ(tooFewResult.error().code,
             std::string{"camberSplineDraft.tooFewPoints"});
  }

  const std::vector<AddedCamberPoint> outside = {{0.0, 0.0}, {1.2, 0.0}};
  const auto outsideResult =
      xfoil::evaluateAddedCamberSplineDraft(outside, grid);
  CHECK(outsideResult.isErr());
  if (outsideResult.isErr()) {
    CHECK_EQ(outsideResult.error().code,
             std::string{"camberSplineDraft.invalidStations"});
  }

  CamberEvaluationGrid invalidGrid = grid;
  invalidGrid.x[1] = invalidGrid.x[0];
  const std::vector<AddedCamberPoint> valid = {{0.0, 0.0}, {1.0, 0.0}};
  const auto invalidGridResult =
      xfoil::evaluateAddedCamberSplineDraft(valid, invalidGrid);
  CHECK(invalidGridResult.isErr());
  if (invalidGridResult.isErr()) {
    CHECK_EQ(invalidGridResult.error().code,
             std::string{"camberSplineDraft.invalidGrid"});
  }
}

TEST(unit, CamberSplineDraftPreviewMatchesWorkspaceApply) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  const CamberEvaluationGrid grid = workspace.camberEvaluationGrid();
  CHECK(grid.x.size() >= 2);
  CHECK(grid.xChord > 0.0);

  const std::vector<AddedCamberPoint> control = {
      {0.0, 0.0}, {0.2, 0.01}, {0.5, 0.02}, {0.8, 0.01}, {1.0, 0.0}};
  const auto preview = xfoil::evaluateAddedCamberSplineDraft(control, grid);
  CHECK(preview.isOk());
  CHECK(workspace.setAddedCamberFromPoints(control).isOk());
  const std::vector<AddedCamberPoint> applied =
      appliedCamberCurve(makeNaca(2412), control);
  if (preview.isOk()) {
    CHECK_NEAR(maxAbsDifference(preview.value(), applied), 0.0, 1.0e-12,
               1.0e-12);
  }
}

TEST(unit, LoadingSplineDraftEvaluatesEndpointsAndSummary) {
  const CamberEvaluationGrid grid = uniformGrid(0.0, 1.0, 9);
  const std::vector<AddedLoadingPoint> control = {
      {0.0, 0.0}, {0.25, 0.4}, {0.5, 0.8}, {0.75, 0.4}, {1.0, 0.1}};
  const auto result = xfoil::evaluateAddedLoadingSplineDraft(control, grid);
  CHECK(result.isOk());
  if (!result.isOk()) {
    return;
  }
  CHECK_EQ(result.value().loading.size(), std::size_t{5});
  CHECK_EQ(result.value().loadingCurve.size(), std::size_t{9});
  CHECK_NEAR(result.value().loadingCurve.front().x, 0.0, 1.0e-12,
             1.0e-12);
  CHECK_NEAR(result.value().loadingCurve.back().x, 1.0, 1.0e-12,
             1.0e-12);
  CHECK_NEAR(result.value().loading.front().x, 0.0, 1.0e-12, 1.0e-12);
  CHECK_NEAR(result.value().loading.back().x, 1.0, 1.0e-12, 1.0e-12);
  CHECK_NEAR(result.value().loading.back().deltaCp, 0.1, 1.0e-12, 1.0e-12);
  CHECK_EQ(result.value().addedCamber.size(), std::size_t{9});
  CHECK(result.value().summary.deltaLiftCoefficient != 0.0);
  CHECK(std::isfinite(result.value().summary.deltaMomentCoefficient));
}

TEST(unit, LoadingSplineDraftPreservesSlopeBreak) {
  const CamberEvaluationGrid grid = uniformGrid(0.0, 1.0, 9);
  const std::vector<AddedLoadingPoint> control = {
      {0.0, 0.0}, {0.5, 0.5}, {0.5, -0.5}, {1.0, 0.0}};
  const auto result = xfoil::evaluateAddedLoadingSplineDraft(control, grid);
  CHECK(result.isOk());
  if (!result.isOk()) {
    return;
  }
  CHECK_EQ(result.value().loading.size(), std::size_t{4});
  CHECK_NEAR(result.value().loading[1].x, 0.5, 1.0e-12, 1.0e-12);
  CHECK_NEAR(result.value().loading[2].x, 0.5, 1.0e-12, 1.0e-12);
}

TEST(unit, LoadingSplineDraftDoesNotMutateInput) {
  const CamberEvaluationGrid grid = uniformGrid(0.0, 1.0, 7);
  const std::vector<AddedLoadingPoint> control = {
      {0.8, 0.3}, {0.0, 0.0}, {0.4, 0.7}, {1.0, 0.1}};
  const std::vector<AddedLoadingPoint> copy = control;
  const auto result = xfoil::evaluateAddedLoadingSplineDraft(control, grid);
  CHECK(result.isOk());
  CHECK_EQ(control.size(), copy.size());
  for (std::size_t index = 0; index < control.size(); ++index) {
    CHECK_NEAR(control[index].x, copy[index].x, 0.0, 0.0);
    CHECK_NEAR(control[index].deltaCp, copy[index].deltaCp, 0.0, 0.0);
  }
}

TEST(unit, LoadingSplineDraftRejectsInvalidInput) {
  const CamberEvaluationGrid grid = uniformGrid(0.0, 1.0, 7);
  const std::vector<AddedLoadingPoint> missingEndpoint = {
      {0.0, 0.0}, {0.5, 0.5}};
  const auto missing =
      xfoil::evaluateAddedLoadingSplineDraft(missingEndpoint, grid);
  CHECK(missing.isErr());
  if (missing.isErr()) {
    CHECK_EQ(missing.error().code,
             std::string{"camberSplineDraft.invalidStations"});
  }

  const std::vector<AddedLoadingPoint> triple = {
      {0.0, 0.0}, {0.5, 0.1}, {0.5, 0.2}, {0.5, 0.3}, {1.0, 0.0}};
  const auto tripleResult =
      xfoil::evaluateAddedLoadingSplineDraft(triple, grid);
  CHECK(tripleResult.isErr());
  if (tripleResult.isErr()) {
    CHECK_EQ(tripleResult.error().code,
             std::string{"camberSplineDraft.duplicateX"});
  }
}

TEST(unit, LoadingSplineDraftPreviewMatchesWorkspaceApply) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  const CamberEvaluationGrid grid = workspace.camberEvaluationGrid();
  const std::vector<AddedLoadingPoint> control = {
      {0.0, 0.0}, {0.2, 0.3}, {0.5, 0.8}, {0.8, 0.3}, {1.0, 0.05}};
  const auto preview =
      xfoil::evaluateAddedLoadingSplineDraft(control, grid);
  CHECK(preview.isOk());
  const auto appliedSummary =
      workspace.setAddedLoadingFromPoints(control);
  CHECK(appliedSummary.isOk());
  if (!preview.isOk() || !appliedSummary.isOk()) {
    return;
  }
  CHECK_NEAR(maxAbsDifference(preview.value().loading,
                              workspace.addedLoadingPoints()),
             0.0, 1.0e-12, 1.0e-12);
  CHECK_NEAR(maxAbsDifference(preview.value().addedCamber,
                              workspace.addedCamberPoints()),
             0.0, 1.0e-9, 1.0e-9);
  const std::optional<AddedLoadingSummary> stored =
      workspace.addedLoadingSummary();
  CHECK(stored.has_value());
  if (stored.has_value()) {
    CHECK_NEAR(preview.value().summary.deltaLiftCoefficient,
               stored->deltaLiftCoefficient, 1.0e-12, 1.0e-12);
    CHECK_NEAR(preview.value().summary.deltaMomentCoefficient,
               stored->deltaMomentCoefficient, 1.0e-12, 1.0e-12);
  }
}

TEST(unit, CamberEvaluationGridIsEmptyWithoutGeometry) {
  CamberDesignWorkspace workspace;
  const CamberEvaluationGrid grid = workspace.camberEvaluationGrid();
  CHECK(grid.x.empty());
  CHECK_NEAR(grid.xOrigin, 0.0, 0.0, 0.0);
  CHECK_NEAR(grid.xChord, 0.0, 0.0, 0.0);
}

TEST(unit, CamberEvaluationGridIsOwnedAndStableAcrossOperations) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  const CamberEvaluationGrid first = workspace.camberEvaluationGrid();
  CHECK_EQ(first.x.size(), std::size_t{201});
  CHECK(first.xChord > 0.0);
  CHECK(!workspace.isDirty());

  CamberEvaluationGrid copy = first;
  copy.x[0] = 42.0;
  CHECK(first.x[0] != 42.0);

  CHECK(workspace.scaleThicknessCamber(1.1, 1.0).isOk());
  const CamberEvaluationGrid second = workspace.camberEvaluationGrid();
  CHECK_EQ(second.x.size(), std::size_t{201});

  CHECK(workspace.resetToSource().isOk());
  const CamberEvaluationGrid reset = workspace.camberEvaluationGrid();
  CHECK_EQ(reset.x.size(), std::size_t{201});
  CHECK(!workspace.isDirty());
}

TEST(unit, TwoWorkspacesOwnIndependentEvaluationGrids) {
  CamberDesignWorkspace first;
  CamberDesignWorkspace second;
  CHECK(first.adopt(makeNaca(2412)).isOk());
  CHECK(second.adopt(makeNaca(12)).isOk());
  const CamberEvaluationGrid a = first.camberEvaluationGrid();
  const CamberEvaluationGrid b = second.camberEvaluationGrid();
  CHECK_EQ(a.x.size(), b.x.size());
  bool differs = false;
  for (std::size_t index = 0; index < a.x.size(); ++index) {
    if (std::abs(a.x[index] - b.x[index]) > 1.0e-12) {
      differs = true;
      break;
    }
  }
  CHECK(!differs);
}

// End: tests/unit/CamberSplineDraftTests.cpp
