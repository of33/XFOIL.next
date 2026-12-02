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

// File: tests/unit/CamberDesignWorkspaceTests.cpp
// Public contract tests for xfoil::CamberDesignWorkspace. The tests cover
// ownership, source/working separation, output lifetime, adoption atomicity,
// reset, markClean, owning CAMB staging, replacement semantics, scaling and
// checkpoint behavior. CDES-2 does not expose ADD, GUI or file I/O.

#include "TestSupport.h"

#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "xfoil/CamberDesignWorkspace.h"
#include "xfoil/Limits.h"
#include "xfoil/Types.h"
#include "xfoil/core/Limits.h"
#include "xfoil/core/geometry/Naca.h"
#include "xfoil/geometry/AirfoilGeometry.h"

namespace {

using xfoil::CamberDesignOutput;
using xfoil::CamberDesignWorkspace;
using xfoil::ErrorCategory;
using xfoil::Point2D;
using xfoil::Result;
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

AirfoilGeometry makeCircle(std::size_t pointCount) {
  std::vector<Point2D> points;
  points.reserve(pointCount);
  constexpr double twoPi = 6.28318530717958647692;
  for (std::size_t index = 0; index < pointCount; ++index) {
    const double angle = twoPi * static_cast<double>(index) /
                         static_cast<double>(pointCount);
    points.push_back(Point2D{std::cos(angle), std::sin(angle)});
  }
  AirfoilGeometry geometry;
  if (!geometry.assign("circle", points).success()) {
    throw std::runtime_error("circle geometry assignment failed");
  }
  return geometry;
}

bool equalCoordinates(const AirfoilGeometry& first,
                      const AirfoilGeometry& second) {
  const auto a = first.coordinates();
  const auto b = second.coordinates();
  if (a.size() != b.size()) {
    return false;
  }
  for (std::size_t index = 0; index < a.size(); ++index) {
    if (a[index].x != b[index].x || a[index].y != b[index].y) {
      return false;
    }
  }
  return true;
}

void expectError(const Result<void>& result, ErrorCategory category) {
  CHECK(result.isErr());
  if (result.isErr()) {
    CHECK(result.error().category == category);
    CHECK(!result.error().code.empty());
    CHECK(!result.error().message.empty());
  }
}

}  // namespace

TEST(unit, CamberDesignWorkspaceEmptyState) {
  CamberDesignWorkspace workspace;
  CHECK_FALSE(workspace.hasGeometry());
  CHECK_FALSE(workspace.isDirty());
  CHECK(workspace.sourceGeometry().empty());
  CHECK(workspace.workingGeometry().empty());
  CHECK(workspace.output().geometry.empty());
  expectError(workspace.markClean(), ErrorCategory::invalidState);
  expectError(workspace.resetToSource(), ErrorCategory::invalidState);
}

TEST(unit, CamberDesignWorkspaceAdoptionIsOwning) {
  AirfoilGeometry input = makeNaca(2412);
  const std::string originalName{input.name()};
  const AirfoilGeometry snapshot = input;

  CamberDesignWorkspace workspace;
  const Result<void> adopted = workspace.adopt(input);
  CHECK(adopted.isOk());
  CHECK(workspace.hasGeometry());
  CHECK_FALSE(workspace.isDirty());
  CHECK_EQ(std::string{workspace.sourceGeometry().name()}, originalName);
  CHECK_EQ(std::string{workspace.workingGeometry().name()}, originalName);
  CHECK(equalCoordinates(workspace.sourceGeometry(), snapshot));
  CHECK(equalCoordinates(workspace.workingGeometry(), snapshot));

  input.setName("changed");
  CHECK(equalCoordinates(workspace.sourceGeometry(), snapshot));
  CHECK(equalCoordinates(workspace.workingGeometry(), snapshot));
}

TEST(unit, CamberDesignWorkspaceSourceAndWorkingAreIndependent) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());

  const AirfoilGeometry source = workspace.sourceGeometry();
  const AirfoilGeometry working = workspace.workingGeometry();
  CHECK_EQ(source.name(), working.name());
  CHECK(equalCoordinates(source, working));
  CHECK(workspace.markClean().isOk());
  CHECK(workspace.resetToSource().isOk());
  CHECK(equalCoordinates(workspace.sourceGeometry(), source));
  CHECK(equalCoordinates(workspace.workingGeometry(), source));
  CHECK_FALSE(workspace.isDirty());
}

TEST(unit, CamberDesignWorkspaceOutputIsOwningAndIndependent) {
  CamberDesignOutput output;
  {
    CamberDesignWorkspace workspace;
    CHECK(workspace.adopt(makeNaca(4415)).isOk());
    output = workspace.output();
  }
  CHECK_FALSE(output.geometry.empty());
  CHECK_EQ(std::string{output.geometry.name()}, std::string{"NACA 4415"});

  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  const CamberDesignOutput first = workspace.output();
  const CamberDesignOutput second = workspace.output();
  CHECK(equalCoordinates(first.geometry, second.geometry));

  const AirfoilGeometry replacement = makeNaca(12);
  CamberDesignOutput mutableOutput = first;
  CHECK(mutableOutput.geometry.assign(
      "changed", replacement.coordinates()).success());
  CHECK(equalCoordinates(second.geometry, workspace.workingGeometry()));
  CHECK(!equalCoordinates(mutableOutput.geometry,
                          workspace.workingGeometry()));
}

TEST(unit, CamberDesignWorkspaceFailedAdoptionKeepsPreviousState) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  const AirfoilGeometry beforeSource = workspace.sourceGeometry();
  const AirfoilGeometry beforeWorking = workspace.workingGeometry();

  expectError(workspace.adopt(AirfoilGeometry{}),
              ErrorCategory::invalidArgument);
  CHECK(equalCoordinates(workspace.sourceGeometry(), beforeSource));
  CHECK(equalCoordinates(workspace.workingGeometry(), beforeWorking));
  CHECK_FALSE(workspace.isDirty());
  CHECK(workspace.markClean().isOk());
}

TEST(unit, CamberDesignWorkspaceRejectsIncompleteGeometry) {
  const AirfoilGeometry geometry;
  CHECK(geometry.empty());
  CamberDesignWorkspace workspace;
  expectError(workspace.adopt(geometry), ErrorCategory::invalidArgument);
  CHECK_FALSE(workspace.hasGeometry());
}

TEST(unit, CamberDesignWorkspaceRejectsDegenerateGeometry) {
  std::vector<Point2D> points = {
      {0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}};
  AirfoilGeometry geometry;
  CHECK(geometry.assign("degenerate", points).success());
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(geometry).isErr());
  CHECK_FALSE(workspace.hasGeometry());
}

TEST(unit, CamberDesignWorkspaceRejectsCapacityOverflow) {
  CamberDesignWorkspace workspace;
  const AirfoilGeometry geometry =
      makeCircle(xfoil::limits::maxInputCoordinates + 1);
  expectError(workspace.adopt(geometry), ErrorCategory::capacityExceeded);
  CHECK_FALSE(workspace.hasGeometry());
}

TEST(unit, CamberDesignWorkspaceReAdoptionReplacesStateAndIsClean) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(12)).isOk());
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  CHECK_EQ(std::string{workspace.sourceGeometry().name()},
           std::string{"NACA 2412"});
  CHECK_EQ(std::string{workspace.workingGeometry().name()},
           std::string{"NACA 2412"});
  CHECK_FALSE(workspace.isDirty());
}

TEST(unit, CamberDesignWorkspaceMarkCleanIsStable) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  const AirfoilGeometry source = workspace.sourceGeometry();
  const AirfoilGeometry working = workspace.workingGeometry();
  CHECK(workspace.markClean().isOk());
  CHECK(workspace.markClean().isOk());
  CHECK_FALSE(workspace.isDirty());
  CHECK(equalCoordinates(workspace.sourceGeometry(), source));
  CHECK(equalCoordinates(workspace.workingGeometry(), working));
}

TEST(unit, CamberDesignWorkspaceInstancesAreIndependent) {
  CamberDesignWorkspace first;
  CamberDesignWorkspace second;
  CHECK(first.adopt(makeNaca(2412)).isOk());
  CHECK(second.adopt(makeNaca(12)).isOk());
  CHECK_EQ(std::string{first.sourceGeometry().name()},
           std::string{"NACA 2412"});
  CHECK_EQ(std::string{second.sourceGeometry().name()},
           std::string{"NACA 0012"});
  CHECK_FALSE(equalCoordinates(first.workingGeometry(),
                               second.workingGeometry()));
  CHECK(first.markClean().isOk());
  CHECK(second.markClean().isOk());
  CHECK_FALSE(first.isDirty());
  CHECK_FALSE(second.isDirty());
}

// End: tests/unit/CamberDesignWorkspaceTests.cpp

TEST(unit, CamberDesignWorkspaceStagingStartsNeutral) {
  CamberDesignWorkspace workspace;
  const Result<void> adopted = workspace.adopt(makeNaca(2412));
  CHECK(adopted.isOk());
  CHECK_FALSE(workspace.hasStagedAddition());
  CHECK_FALSE(workspace.isDirty());
  CHECK(workspace.addedCamberPoints().empty());
  CHECK(workspace.addedLoadingPoints().empty());
  CHECK_FALSE(workspace.addedLoadingSummary().has_value());
}

TEST(unit, CamberDesignWorkspaceSetCurrentCamberlineIsOwnedAndDirty) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  const auto before = workspace.workingGeometry();
  const auto beforeSource = workspace.sourceGeometry();

  CHECK(workspace.setAddedCamberFromCurrentCamberline().isOk());
  CHECK(workspace.hasStagedAddition());
  CHECK(workspace.isDirty());
  CHECK(!workspace.addedCamberPoints().empty());
  CHECK(workspace.addedLoadingPoints().empty());
  CHECK_FALSE(workspace.addedLoadingSummary().has_value());
  CHECK(equalCoordinates(workspace.workingGeometry(), before));
  CHECK(equalCoordinates(workspace.sourceGeometry(), beforeSource));
}

TEST(unit, CamberDesignWorkspaceSetCamberPointsSortsAndOwns) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  const auto before = workspace.workingGeometry();
  const std::vector<xfoil::AddedCamberPoint> input = {
      {0.8, 0.02}, {0.2, 0.01}, {0.5, 0.03}};
  CHECK(workspace.setAddedCamberFromPoints(input).isOk());
  const auto points = workspace.addedCamberPoints();
  CHECK_EQ(points.size(), 3u);
  CHECK_NEAR(points[0].x, 0.2, 1.0e-12, 1.0e-12);
  CHECK_NEAR(points[1].x, 0.5, 1.0e-12, 1.0e-12);
  CHECK_NEAR(points[2].x, 0.8, 1.0e-12, 1.0e-12);
  CHECK_NEAR(points[0].y, 0.01, 1.0e-12, 1.0e-12);
  CHECK_NEAR(points[1].y, 0.03, 1.0e-12, 1.0e-12);
  CHECK_NEAR(points[2].y, 0.02, 1.0e-12, 1.0e-12);
  CHECK(equalCoordinates(workspace.workingGeometry(), before));
}

TEST(unit, CamberDesignWorkspaceLoadingReferenceAndSign) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  const auto before = workspace.workingGeometry();
  const std::vector<xfoil::AddedLoadingPoint> input = {
      {1.0, 0.0}, {0.2, -0.5}, {0.5, -1.0}, {0.0, 0.0}, {0.8, -0.5}};
  const auto result = workspace.setAddedLoadingFromPoints(input);
  CHECK(result.isOk());
  if (result.isOk()) {
    CHECK_NEAR(result.value().deltaLiftCoefficient, -0.587, 2.0e-3,
               2.0e-3);
    CHECK_NEAR(result.value().deltaMomentCoefficient, 0.147, 2.0e-3,
               2.0e-3);
    CHECK(result.value().deltaLiftCoefficient < 0.0);
    CHECK(result.value().deltaMomentCoefficient > 0.0);
  }
  CHECK(workspace.isDirty());
  CHECK(workspace.hasStagedAddition());
  const auto loading = workspace.addedLoadingPoints();
  CHECK_EQ(loading.size(), input.size());
  CHECK_NEAR(loading.front().x, 0.0, 0.0, 0.0);
  CHECK_NEAR(loading.back().x, 1.0, 0.0, 0.0);
  CHECK_NEAR(loading.front().deltaCp, 0.0, 0.0, 0.0);
  CHECK_NEAR(loading.back().deltaCp, 0.0, 0.0, 0.0);
  const auto camber = workspace.addedCamberPoints();
  CHECK_EQ(camber.size(), 201u);
  bool negative = false;
  for (const auto& point : camber) {
    if (point.y < -1.0e-4) {
      negative = true;
      break;
    }
  }
  CHECK(negative);
  CHECK(equalCoordinates(workspace.workingGeometry(), before));
}

TEST(unit, CamberDesignWorkspaceLoadingReplaceHasNoHiddenAccumulation) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  const std::vector<xfoil::AddedLoadingPoint> first = {
      {0.0, 0.0}, {0.5, -1.0}, {1.0, 0.0}};
  const std::vector<xfoil::AddedLoadingPoint> second = {
      {0.0, 0.25}, {0.4, 0.75}, {1.0, -0.25}};
  CHECK(workspace.setAddedLoadingFromPoints(first).isOk());
  CHECK(workspace.setAddedLoadingFromPoints(second).isOk());
  const auto loading = workspace.addedLoadingPoints();
  CHECK_EQ(loading.size(), 3u);
  CHECK_NEAR(loading[0].deltaCp, 0.25, 0.0, 0.0);
  CHECK_NEAR(loading[1].x, 0.4, 1.0e-12, 1.0e-12);
  CHECK_NEAR(loading[1].deltaCp, 0.75, 0.0, 0.0);
  CHECK_NEAR(loading[2].deltaCp, -0.25, 0.0, 0.0);
}

TEST(unit, CamberDesignWorkspaceLoadingRequiresExplicitEndpoints) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  const std::vector<xfoil::AddedLoadingPoint> missingLeading = {
      {0.2, 0.5}, {0.8, 0.5}, {1.0, 0.0}};
  const auto missing = workspace.setAddedLoadingFromPoints(missingLeading);
  CHECK(missing.isErr());
  if (missing.isErr()) {
    CHECK_EQ(missing.error().code, std::string("camberDesign.invalidStations"));
  }
  const std::vector<xfoil::AddedLoadingPoint> duplicateLeading = {
      {0.0, 0.0}, {0.0, 0.5}, {0.5, 0.5}, {1.0, 0.0}};
  const auto duplicate =
      workspace.setAddedLoadingFromPoints(duplicateLeading);
  CHECK(duplicate.isErr());
  if (duplicate.isErr()) {
    CHECK_EQ(duplicate.error().code,
             std::string("camberDesign.invalidStations"));
  }
  CHECK_FALSE(workspace.hasStagedAddition());
  CHECK_FALSE(workspace.isDirty());
}

TEST(unit, CamberDesignWorkspaceLoadingValidationAndCapacity) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());

  const std::vector<xfoil::AddedLoadingPoint> threeDuplicates = {
      {0.0, 0.0}, {0.5, 1.0}, {0.5, 2.0}, {0.5, 3.0}, {1.0, 0.0}};
  const auto duplicate =
      workspace.setAddedLoadingFromPoints(threeDuplicates);
  CHECK(duplicate.isErr());
  if (duplicate.isErr()) {
    CHECK_EQ(duplicate.error().code,
             std::string("camberDesign.loadingDuplicateX"));
  }

  std::vector<xfoil::AddedLoadingPoint> nonFinite = {
      {0.0, 0.0}, {0.5, std::numeric_limits<double>::infinity()}, {1.0, 0.0}};
  const auto finite = workspace.setAddedLoadingFromPoints(nonFinite);
  CHECK(finite.isErr());
  if (finite.isErr()) {
    CHECK_EQ(finite.error().code,
             std::string("camberDesign.nonFiniteParameter"));
  }

  const std::vector<xfoil::AddedLoadingPoint> outside = {
      {0.0, 0.0}, {1.1, 1.0}, {1.0, 0.0}};
  const auto range = workspace.setAddedLoadingFromPoints(outside);
  CHECK(range.isErr());
  if (range.isErr()) {
    CHECK_EQ(range.error().code,
             std::string("camberDesign.invalidStations"));
  }

  const std::vector<xfoil::AddedLoadingPoint> tooFew = {{0.0, 0.0}};
  const auto few = workspace.setAddedLoadingFromPoints(tooFew);
  CHECK(few.isErr());
  if (few.isErr()) {
    CHECK_EQ(few.error().code,
             std::string("camberDesign.loadingTooFewPoints"));
  }

  std::vector<xfoil::AddedLoadingPoint> tooMany;
  tooMany.reserve(xfoil::core::camberTableCapacity + 1);
  for (std::size_t index = 0;
       index < xfoil::core::camberTableCapacity + 1; ++index) {
    const double x = static_cast<double>(index) /
                     static_cast<double>(xfoil::core::camberTableCapacity);
    tooMany.push_back({x, 0.0});
  }
  tooMany.front().x = 0.0;
  tooMany.back().x = 1.0;
  const auto capacity = workspace.setAddedLoadingFromPoints(tooMany);
  CHECK(capacity.isErr());
  if (capacity.isErr()) {
    CHECK_EQ(capacity.error().code,
             std::string("camberDesign.capacityExceeded"));
  }
}

TEST(unit, CamberDesignWorkspaceLoadingInteriorSlopeBreakAllowed) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  const std::vector<xfoil::AddedLoadingPoint> input = {
      {0.0, 0.0}, {0.5, 0.5}, {0.5, -0.5}, {1.0, 0.0}};
  CHECK(workspace.setAddedLoadingFromPoints(input).isOk());
  const auto points = workspace.addedLoadingPoints();
  CHECK_EQ(points.size(), 4u);
  CHECK_NEAR(points[1].x, 0.5, 0.0, 0.0);
  CHECK_NEAR(points[2].x, 0.5, 0.0, 0.0);
}

TEST(unit, CamberDesignWorkspaceScaleAllAndZero) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  const std::vector<xfoil::AddedLoadingPoint> input = {
      {0.0, 0.0}, {0.2, 1.0}, {0.5, 2.0}, {0.8, 3.0}, {1.0, 0.0}};
  const auto base = workspace.setAddedLoadingFromPoints(input);
  CHECK(base.isOk());
  const std::vector<xfoil::AddedLoadingPoint> before =
      workspace.addedLoadingPoints();
  const auto scaled = workspace.scaleStagedAddition(2.0);
  CHECK(scaled.isOk());
  const auto points = workspace.addedLoadingPoints();
  CHECK_EQ(points.size(), before.size());
  for (std::size_t index = 0; index < before.size(); ++index) {
    CHECK_NEAR(points[index].deltaCp, 2.0 * before[index].deltaCp, 0.0, 0.0);
  }
  if (scaled.isOk() && scaled.value().has_value()) {
    CHECK_NEAR(scaled.value()->deltaLiftCoefficient,
               2.0 * base.value().deltaLiftCoefficient, 1.0e-12, 1.0e-12);
    CHECK_NEAR(scaled.value()->deltaMomentCoefficient,
               2.0 * base.value().deltaMomentCoefficient, 1.0e-12, 1.0e-12);
  } else {
    CHECK(false);
  }

  const auto zero = workspace.scaleStagedAddition(0.0);
  CHECK(zero.isOk());
  CHECK(workspace.hasStagedAddition());
  const auto neutral = workspace.addedLoadingPoints();
  for (const auto& point : neutral) {
    CHECK_NEAR(point.deltaCp, 0.0, 0.0, 0.0);
  }
  const auto summary = workspace.addedLoadingSummary();
  CHECK(summary.has_value());
  if (summary.has_value()) {
    CHECK_NEAR(summary->deltaLiftCoefficient, 0.0, 0.0, 0.0);
    CHECK_NEAR(summary->deltaMomentCoefficient, 0.0, 0.0, 0.0);
  }
}

TEST(unit, CamberDesignWorkspaceScaleNegativeOneAndNonFinite) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  const std::vector<xfoil::AddedLoadingPoint> input = {
      {0.0, 0.0}, {0.2, -0.5}, {0.5, -1.0}, {0.8, -0.5}, {1.0, 0.0}};
  const auto base = workspace.setAddedLoadingFromPoints(input);
  CHECK(base.isOk());
  const double cl = base.value().deltaLiftCoefficient;
  const double cm = base.value().deltaMomentCoefficient;
  const auto scaled = workspace.scaleStagedAddition(-1.0);
  CHECK(scaled.isOk());
  if (scaled.isOk() && scaled.value().has_value()) {
    CHECK_NEAR(scaled.value()->deltaLiftCoefficient, -cl, 1.0e-12, 1.0e-12);
    CHECK_NEAR(scaled.value()->deltaMomentCoefficient, -cm, 1.0e-12, 1.0e-12);
  } else {
    CHECK(false);
  }
  const auto invalid = workspace.scaleStagedAddition(
      std::numeric_limits<double>::quiet_NaN());
  CHECK(invalid.isErr());
  if (invalid.isErr()) {
    CHECK_EQ(invalid.error().code,
             std::string("camberDesign.nonFiniteParameter"));
  }
}

TEST(unit, CamberDesignWorkspaceScaleCamberOnlyHasNoLoadingSummary) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  const std::vector<xfoil::AddedCamberPoint> input = {
      {0.2, 0.01}, {0.8, 0.02}};
  CHECK(workspace.setAddedCamberFromPoints(input).isOk());
  const auto before = workspace.addedCamberPoints();
  const auto scaled = workspace.scaleStagedAddition(2.0);
  CHECK(scaled.isOk());
  CHECK(scaled.isOk() && !scaled.value().has_value());
  const auto after = workspace.addedCamberPoints();
  CHECK_EQ(after.size(), before.size());
  for (std::size_t index = 0; index < before.size(); ++index) {
    CHECK_NEAR(after[index].y, 2.0 * before[index].y, 1.0e-12, 1.0e-12);
  }
  CHECK_FALSE(workspace.addedLoadingSummary().has_value());
}

TEST(unit, CamberDesignWorkspaceClearAndCheckpoint) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  CHECK(workspace.clearStagedAddition().isOk());
  CHECK_FALSE(workspace.isDirty());

  CHECK(workspace.setAddedCamberFromCurrentCamberline().isOk());
  CHECK(workspace.isDirty());
  CHECK(workspace.clearStagedAddition().isOk());
  CHECK_FALSE(workspace.hasStagedAddition());
  CHECK_FALSE(workspace.isDirty());
  CHECK(workspace.addedCamberPoints().empty());
  CHECK(workspace.addedLoadingPoints().empty());

  const std::vector<xfoil::AddedLoadingPoint> loading = {
      {0.0, 0.0}, {0.5, 1.0}, {1.0, 0.0}};
  CHECK(workspace.setAddedLoadingFromPoints(loading).isOk());
  CHECK(workspace.isDirty());
  CHECK(workspace.markClean().isOk());
  CHECK_FALSE(workspace.isDirty());
  CHECK(workspace.clearStagedAddition().isOk());
  CHECK(workspace.isDirty());
  CHECK(workspace.resetToSource().isOk());
  CHECK_FALSE(workspace.isDirty());
  CHECK_FALSE(workspace.hasStagedAddition());
  CHECK(equalCoordinates(workspace.workingGeometry(), workspace.sourceGeometry()));
}

TEST(unit, CamberDesignWorkspaceInverseScaleReturnsToCheckpoint) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  const std::vector<xfoil::AddedLoadingPoint> loading = {
      {0.0, 0.1}, {0.3, 0.5}, {0.7, -0.2}, {1.0, 0.05}};
  CHECK(workspace.setAddedLoadingFromPoints(loading).isOk());
  CHECK(workspace.markClean().isOk());
  CHECK_FALSE(workspace.isDirty());
  CHECK(workspace.scaleStagedAddition(2.0).isOk());
  CHECK(workspace.isDirty());
  CHECK(workspace.scaleStagedAddition(0.5).isOk());
  CHECK_FALSE(workspace.isDirty());
}

TEST(unit, CamberDesignWorkspaceErrorsAreAtomic) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  const std::vector<xfoil::AddedLoadingPoint> valid = {
      {0.0, 0.0}, {0.5, -1.0}, {1.0, 0.0}};
  CHECK(workspace.setAddedLoadingFromPoints(valid).isOk());
  const auto beforeLoading = workspace.addedLoadingPoints();
  const auto beforeCamber = workspace.addedCamberPoints();
  const auto beforeSummary = workspace.addedLoadingSummary();
  const bool beforeDirty = workspace.isDirty();

  const std::vector<xfoil::AddedLoadingPoint> invalid = {
      {0.0, 0.0}, {0.5, 1.0}};
  CHECK(workspace.setAddedLoadingFromPoints(invalid).isErr());
  CHECK(workspace.addedLoadingPoints().size() == beforeLoading.size());
  CHECK(workspace.addedCamberPoints().size() == beforeCamber.size());
  CHECK(workspace.addedLoadingSummary().has_value() ==
        beforeSummary.has_value());
  CHECK_EQ(workspace.isDirty(), beforeDirty);
  if (workspace.addedLoadingSummary().has_value() &&
      beforeSummary.has_value()) {
    CHECK_NEAR(workspace.addedLoadingSummary()->deltaLiftCoefficient,
               beforeSummary->deltaLiftCoefficient, 0.0, 0.0);
  }

  const std::vector<xfoil::AddedCamberPoint> invalidCamber = {
      {0.2, std::numeric_limits<double>::quiet_NaN()}, {0.8, 0.01}};
  CHECK(workspace.setAddedCamberFromPoints(invalidCamber).isErr());
  CHECK(workspace.addedLoadingPoints().size() == beforeLoading.size());
  CHECK(workspace.addedLoadingSummary().has_value() ==
        beforeSummary.has_value());
}

TEST(unit, CamberDesignWorkspaceLoadingOwnershipIsIndependent) {
  CamberDesignWorkspace first;
  CamberDesignWorkspace second;
  CHECK(first.adopt(makeNaca(2412)).isOk());
  CHECK(second.adopt(makeNaca(4412)).isOk());
  std::vector<xfoil::AddedLoadingPoint> input = {
      {0.0, 0.0}, {0.5, 1.0}, {1.0, 0.0}};
  CHECK(first.setAddedLoadingFromPoints(input).isOk());
  input[1].deltaCp = 99.0;
  const auto firstPoints = first.addedLoadingPoints();
  CHECK_NEAR(firstPoints[1].deltaCp, 1.0, 0.0, 0.0);
  auto copy = firstPoints;
  copy[1].deltaCp = -99.0;
  CHECK_NEAR(first.addedLoadingPoints()[1].deltaCp, 1.0, 0.0, 0.0);
  CHECK_FALSE(second.hasStagedAddition());
}

TEST(unit, CamberDesignWorkspaceEmptyStagingRejects) {
  CamberDesignWorkspace workspace;
  const std::vector<xfoil::AddedCamberPoint> camber = {
      {0.2, 0.01}, {0.8, 0.02}};
  const std::vector<xfoil::AddedLoadingPoint> loading = {
      {0.0, 0.0}, {1.0, 0.0}};
  CHECK(workspace.setAddedCamberFromCurrentCamberline().isErr());
  CHECK(workspace.setAddedCamberFromPoints(camber).isErr());
  CHECK(workspace.setAddedLoadingFromPoints(loading).isErr());
  CHECK(workspace.scaleStagedAddition(1.0).isErr());
  CHECK(workspace.clearStagedAddition().isErr());
  CHECK_FALSE(workspace.hasStagedAddition());
}

TEST(unit, CamberDesignWorkspaceCamberValidationAndCapacity) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());

  const std::vector<xfoil::AddedCamberPoint> tooFew = {{0.5, 0.01}};
  const auto few = workspace.setAddedCamberFromPoints(tooFew);
  CHECK(few.isErr());
  if (few.isErr()) {
    CHECK_EQ(few.error().code, std::string("camberDesign.invalidStations"));
  }

  const std::vector<xfoil::AddedCamberPoint> outside = {
      {0.2, 0.01}, {1.1, 0.02}};
  const auto range = workspace.setAddedCamberFromPoints(outside);
  CHECK(range.isErr());
  if (range.isErr()) {
    CHECK_EQ(range.error().code,
             std::string("camberDesign.invalidStations"));
  }

  std::vector<xfoil::AddedCamberPoint> tooMany;
  tooMany.reserve(xfoil::core::camberTableCapacity + 1);
  for (std::size_t index = 0;
       index < xfoil::core::camberTableCapacity + 1; ++index) {
    const double x = static_cast<double>(index) /
                     static_cast<double>(xfoil::core::camberTableCapacity);
    tooMany.push_back({x, 0.0});
  }
  const auto capacity = workspace.setAddedCamberFromPoints(tooMany);
  CHECK(capacity.isErr());
  if (capacity.isErr()) {
    CHECK_EQ(capacity.error().code,
             std::string("camberDesign.capacityExceeded"));
  }
  CHECK_FALSE(workspace.hasStagedAddition());
  CHECK_FALSE(workspace.isDirty());
}

TEST(unit, CamberDesignWorkspaceStagingKindsReplaceEachOther) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  const std::vector<xfoil::AddedLoadingPoint> loading = {
      {0.0, 0.0}, {0.5, 1.0}, {1.0, 0.0}};
  CHECK(workspace.setAddedLoadingFromPoints(loading).isOk());
  CHECK(!workspace.addedCamberPoints().empty());
  CHECK_EQ(workspace.addedLoadingPoints().size(), 3u);

  const std::vector<xfoil::AddedCamberPoint> camber = {
      {0.2, 0.01}, {0.8, 0.02}};
  CHECK(workspace.setAddedCamberFromPoints(camber).isOk());
  CHECK(workspace.addedLoadingPoints().empty());
  CHECK_FALSE(workspace.addedLoadingSummary().has_value());
  CHECK_EQ(workspace.addedCamberPoints().size(), 2u);

  CHECK(workspace.setAddedLoadingFromPoints(loading).isOk());
  CHECK_EQ(workspace.addedCamberPoints().size(), 201u);
  CHECK_EQ(workspace.addedLoadingPoints().size(), 3u);
  CHECK(workspace.addedLoadingSummary().has_value());
}

TEST(unit, CamberDesignWorkspaceNeutralAndOneScale) {
  CamberDesignWorkspace workspace;
  CHECK(workspace.adopt(makeNaca(2412)).isOk());
  const auto neutral = workspace.scaleStagedAddition(2.0);
  CHECK(neutral.isOk());
  CHECK(neutral.isOk() && !neutral.value().has_value());
  CHECK_FALSE(workspace.isDirty());

  const std::vector<xfoil::AddedLoadingPoint> loading = {
      {0.0, 0.0}, {0.5, 1.0}, {1.0, 0.0}};
  CHECK(workspace.setAddedLoadingFromPoints(loading).isOk());
  CHECK(workspace.markClean().isOk());
  const auto before = workspace.addedLoadingPoints();
  const auto beforeSummary = workspace.addedLoadingSummary();
  const auto one = workspace.scaleStagedAddition(1.0);
  CHECK(one.isOk());
  CHECK(one.isOk() && one.value().has_value());
  CHECK_FALSE(workspace.isDirty());
  const auto after = workspace.addedLoadingPoints();
  CHECK_EQ(after.size(), before.size());
  for (std::size_t index = 0; index < after.size(); ++index) {
    CHECK_NEAR(after[index].deltaCp, before[index].deltaCp, 0.0, 0.0);
  }
  CHECK(workspace.addedLoadingSummary().has_value());
  if (beforeSummary.has_value()) {
    CHECK_NEAR(workspace.addedLoadingSummary()->deltaLiftCoefficient,
               beforeSummary->deltaLiftCoefficient, 0.0, 0.0);
  }
}
