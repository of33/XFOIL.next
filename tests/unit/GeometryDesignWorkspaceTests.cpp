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

// File: tests/unit/GeometryDesignWorkspaceTests.cpp
// Public contract tests for xfoil::GeometryDesignWorkspace. The numeric
// reference setup uses the existing NACA geometry kernel; the assertions
// target the public ownership, dirty, reset, atomicity and transformation
// contract.

#include "TestSupport.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "xfoil/GeometryDesignWorkspace.h"
#include "xfoil/Types.h"
#include "xfoil/core/geometry/Naca.h"
#include "xfoil/geometry/AirfoilGeometry.h"

namespace {

using xfoil::Degrees;
using xfoil::FlapHinge;
using xfoil::GeometryDesignOutput;
using xfoil::GeometryDesignWorkspace;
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
  const auto assignment = geometry.assign(buffer.name, points);
  if (!assignment.success()) {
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
  const auto assignment = geometry.assign("circle", points);
  if (!assignment.success()) {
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

double trailingEdgeCoordinate(const AirfoilGeometry& geometry,
                              bool useX) {
  const auto points = geometry.coordinates();
  if (points.empty()) {
    return 0.0;
  }
  const double first = useX ? points.front().x : points.front().y;
  const double last = useX ? points.back().x : points.back().y;
  return 0.5 * (first + last);
}

double trailingEdgeGap(const AirfoilGeometry& geometry) {
  const auto points = geometry.coordinates();
  if (points.empty()) {
    return 0.0;
  }
  return std::hypot(points.front().x - points.back().x,
                    points.front().y - points.back().y);
}

double leadingEdgeX(const AirfoilGeometry& geometry) {
  const auto points = geometry.coordinates();
  double minimum = points.front().x;
  for (const Point2D point : points) {
    minimum = std::min(minimum, point.x);
  }
  return minimum;
}

void expectError(const Result<void>& result,
                 xfoil::ErrorCategory category) {
  CHECK(result.isErr());
  if (result.isErr()) {
    CHECK(result.error().category == category);
    CHECK(!result.error().code.empty());
    CHECK(!result.error().message.empty());
  }
}

}  // namespace

TEST(unit, GeometryDesignWorkspaceEmptyState) {
  GeometryDesignWorkspace workspace;
  CHECK_FALSE(workspace.hasGeometry());
  CHECK_FALSE(workspace.isDirty());
  CHECK_FALSE(workspace.symmetryEnabled());
  CHECK(workspace.workingGeometry().empty());
  CHECK(workspace.sourceGeometry().empty());
  expectError(workspace.resetToSource(),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.rotateDegrees(1.0),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.translate(0.0, 0.0),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.scale(1.0, 1.0),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.scaleTopBottomY(1.0, 1.0),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.linearYScale(0.0, 1.0, 1.0, 1.0),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.alignChordLine(),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.normalizeToUnitChord(),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.moveSurfaceNormals(0.0),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.setSymmetry(true),
              xfoil::ErrorCategory::invalidState);
}

TEST(unit, GeometryDesignWorkspaceAdoptionIsOwning) {
  AirfoilGeometry input = makeNaca(2412);
  const AirfoilGeometry original = input;
  GeometryDesignWorkspace workspace;
  const Result<void> adopted = workspace.adopt(input);
  CHECK(adopted.isOk());
  CHECK(workspace.hasGeometry());
  CHECK_FALSE(workspace.isDirty());
  CHECK_EQ(workspace.sourceGeometry().name(), original.name());
  CHECK(equalCoordinates(workspace.sourceGeometry(), original));
  CHECK(equalCoordinates(workspace.workingGeometry(), original));

  // The caller may destroy or replace its input after adoption.
  (void)input.assign("changed", std::vector<Point2D>{
                                    Point2D{0.0, 0.0}, Point2D{0.5, 0.1},
                                    Point2D{1.0, 0.0}});
  CHECK_EQ(std::string{workspace.sourceGeometry().name()},
           std::string{original.name()});
  CHECK(equalCoordinates(workspace.sourceGeometry(), original));
  CHECK(equalCoordinates(workspace.workingGeometry(), original));

  // The owning output is independent from the workspace.
  AirfoilGeometry copy = workspace.workingGeometry();
  (void)copy.assign("copy", std::vector<Point2D>{
                                Point2D{0.0, 0.0}, Point2D{0.5, 0.2},
                                Point2D{1.0, 0.0}});
  CHECK(equalCoordinates(workspace.workingGeometry(), original));
}

TEST(unit, GeometryDesignWorkspaceFailedAdoptionKeepsPreviousState) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(12);
  CHECK(workspace.adopt(source).isOk());
  const AirfoilGeometry before = workspace.workingGeometry();

  AirfoilGeometry invalid;
  expectError(workspace.adopt(invalid),
              xfoil::ErrorCategory::invalidArgument);
  CHECK(workspace.hasGeometry());
  CHECK(equalCoordinates(workspace.workingGeometry(), before));
  CHECK(equalCoordinates(workspace.sourceGeometry(), source));
  CHECK_FALSE(workspace.isDirty());
}

TEST(unit, GeometryDesignWorkspaceResetRestoresSourceAndIsReusable) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(2412);
  CHECK(workspace.adopt(source).isOk());
  CHECK(workspace.translate(0.1, 0.05).isOk());
  CHECK(workspace.isDirty());
  CHECK_FALSE(equalCoordinates(workspace.workingGeometry(), source));

  CHECK(workspace.resetToSource().isOk());
  CHECK_FALSE(workspace.isDirty());
  CHECK_FALSE(workspace.symmetryEnabled());
  CHECK(equalCoordinates(workspace.workingGeometry(), source));
  CHECK(equalCoordinates(workspace.sourceGeometry(), source));

  // The rebuilt private state remains fully usable.
  CHECK(workspace.rotateDegrees(2.0).isOk());
  CHECK(workspace.isDirty());
  CHECK(workspace.resetToSource().isOk());
  CHECK_FALSE(workspace.isDirty());
}

TEST(unit, GeometryDesignWorkspaceResetWithoutSourceFails) {
  GeometryDesignWorkspace workspace;
  expectError(workspace.resetToSource(),
              xfoil::ErrorCategory::invalidState);
  CHECK_FALSE(workspace.hasGeometry());
}

TEST(unit, GeometryDesignWorkspaceInstancesAreIndependent) {
  const AirfoilGeometry source = makeNaca(2412);
  GeometryDesignWorkspace first;
  GeometryDesignWorkspace second;
  CHECK(first.adopt(source).isOk());
  CHECK(second.adopt(source).isOk());

  CHECK(first.translate(0.1, 0.0).isOk());
  CHECK(first.isDirty());
  CHECK_FALSE(second.isDirty());
  CHECK(equalCoordinates(second.workingGeometry(), source));

  CHECK(second.rotateDegrees(4.0).isOk());
  CHECK(second.isDirty());
  CHECK_FALSE(equalCoordinates(first.workingGeometry(),
                               second.workingGeometry()));
}

TEST(unit, GeometryDesignWorkspaceDirtyTracksContentAndSymmetry) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(2412);
  CHECK(workspace.adopt(source).isOk());

  CHECK(workspace.translate(0.0, 0.0).isOk());
  CHECK_FALSE(workspace.isDirty());
  CHECK(workspace.setSymmetry(false).isOk());
  CHECK_FALSE(workspace.isDirty());

  CHECK(workspace.setSymmetry(true).isOk());
  CHECK(workspace.symmetryEnabled());
  CHECK(workspace.isDirty());

  CHECK(workspace.setSymmetry(false).isOk());
  CHECK_FALSE(workspace.symmetryEnabled());
  CHECK(workspace.isDirty());
  CHECK(workspace.resetToSource().isOk());
  CHECK_FALSE(workspace.isDirty());
}

TEST(unit, GeometryDesignWorkspaceSymmetryDoesNotUndoOnDisable) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(2412);
  CHECK(workspace.adopt(source).isOk());
  CHECK(workspace.setSymmetry(true).isOk());
  CHECK(workspace.symmetryEnabled());
  const AirfoilGeometry afterEnable = workspace.workingGeometry();
  CHECK_FALSE(equalCoordinates(afterEnable, source));

  CHECK(workspace.setSymmetry(false).isOk());
  CHECK_FALSE(workspace.symmetryEnabled());
  CHECK(equalCoordinates(workspace.workingGeometry(), afterEnable));
  CHECK(workspace.isDirty());
}

TEST(unit, GeometryDesignWorkspaceRotationDegreesAndRadiansAgree) {
  const AirfoilGeometry source = makeNaca(2412);
  GeometryDesignWorkspace degreesWorkspace;
  GeometryDesignWorkspace radiansWorkspace;
  CHECK(degreesWorkspace.adopt(source).isOk());
  CHECK(radiansWorkspace.adopt(source).isOk());

  const double degrees = 5.0;
  const double radians = xfoil::toRadians(Degrees{degrees}).value;
  CHECK(degreesWorkspace.rotateDegrees(degrees).isOk());
  CHECK(radiansWorkspace.rotateRadians(radians).isOk());

  const AirfoilGeometry a = degreesWorkspace.workingGeometry();
  const AirfoilGeometry b = radiansWorkspace.workingGeometry();
  CHECK_EQ(a.pointCount(), source.pointCount());
  CHECK_EQ(a.name(), source.name());
  CHECK_EQ(a.pointCount(), b.pointCount());
  const auto ac = a.coordinates();
  const auto bc = b.coordinates();
  for (std::size_t index = 0; index < ac.size(); ++index) {
    CHECK_NEAR(ac[index].x, bc[index].x, 0.0, 0.0);
    CHECK_NEAR(ac[index].y, bc[index].y, 0.0, 0.0);
  }
}

TEST(unit, GeometryDesignWorkspaceTranslationPreservesNameAndCount) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(2412);
  CHECK(workspace.adopt(source).isOk());
  CHECK(workspace.translate(0.1, 0.05).isOk());
  const AirfoilGeometry translated = workspace.workingGeometry();
  CHECK_EQ(translated.name(), source.name());
  CHECK_EQ(translated.pointCount(), source.pointCount());
  const auto before = source.coordinates();
  const auto after = translated.coordinates();
  for (std::size_t index = 0; index < before.size(); ++index) {
    CHECK_NEAR(after[index].x, before[index].x + 0.1, 1.0e-15, 0.0);
    CHECK_NEAR(after[index].y, before[index].y + 0.05, 1.0e-15, 0.0);
  }
  CHECK(equalCoordinates(workspace.sourceGeometry(), source));
}

TEST(unit, GeometryDesignWorkspaceScaleHandlesNegativeOrder) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(2412);
  CHECK(workspace.adopt(source).isOk());
  CHECK(workspace.scale(2.0, -1.0).isOk());
  const AirfoilGeometry scaled = workspace.workingGeometry();
  CHECK_EQ(scaled.pointCount(), source.pointCount());
  CHECK_EQ(scaled.name(), source.name());
  const auto sourcePoints = source.coordinates();
  const auto scaledPoints = scaled.coordinates();
  CHECK_NEAR(scaledPoints.front().x, 2.0 * sourcePoints.back().x, 1.0e-15,
             0.0);
  CHECK_NEAR(scaledPoints.front().y, -sourcePoints.back().y, 1.0e-15, 0.0);
  CHECK_NEAR(scaledPoints.back().x, 2.0 * sourcePoints.front().x, 1.0e-15,
             0.0);
  CHECK_NEAR(scaledPoints.back().y, -sourcePoints.front().y, 1.0e-15, 0.0);
  CHECK(workspace.isDirty());
}

TEST(unit, GeometryDesignWorkspaceTopBottomScaleMatchesCoreContract) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(12);
  CHECK(workspace.adopt(source).isOk());
  CHECK(workspace.scaleTopBottomY(1.2, 0.8).isOk());
  const AirfoilGeometry scaled = workspace.workingGeometry();
  CHECK_EQ(scaled.pointCount(), source.pointCount());
  CHECK_EQ(scaled.name(), source.name());
  CHECK_NEAR(scaled.coordinates().front().y, 1.512e-3, 1.0e-12, 0.0);
  CHECK_NEAR(scaled.coordinates().back().y, -1.008e-3, 1.0e-12, 0.0);
  CHECK(workspace.isDirty());
}

TEST(unit, GeometryDesignWorkspaceLinearScaleAndStationValidation) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(12);
  CHECK(workspace.adopt(source).isOk());
  const auto sourcePoints = source.coordinates();

  CHECK(workspace.linearYScale(0.0, 1.0, 1.0, 0.5).isOk());
  const AirfoilGeometry scaledGeometry = workspace.workingGeometry();
  const auto scaled = scaledGeometry.coordinates();
  CHECK_NEAR(scaled.front().y, 0.5 * sourcePoints.front().y, 1.0e-15, 0.0);
  CHECK_NEAR(scaled.back().y, 0.5 * sourcePoints.back().y, 1.0e-15, 0.0);

  const AirfoilGeometry before = workspace.workingGeometry();
  expectError(workspace.linearYScale(0.5, 1.0, 0.5 + 1.0e-6, 1.0),
              xfoil::ErrorCategory::invalidArgument);
  CHECK(equalCoordinates(workspace.workingGeometry(), before));
  CHECK(workspace.isDirty());
}

TEST(unit, GeometryDesignWorkspaceAlignsChordLine) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(2412);
  CHECK(workspace.adopt(source).isOk());
  CHECK(workspace.rotateDegrees(5.0).isOk());
  CHECK(workspace.alignChordLine().isOk());
  const AirfoilGeometry aligned = workspace.workingGeometry();
  const double teY = trailingEdgeCoordinate(aligned, false);
  const double leY = [&aligned]() {
    const auto points = aligned.coordinates();
    double minimumX = points.front().x;
    double y = points.front().y;
    for (const Point2D point : points) {
      if (point.x < minimumX) {
        minimumX = point.x;
        y = point.y;
      }
    }
    return y;
  }();
  CHECK_NEAR(teY, leY, 1.0e-4, 1.0e-4);
  CHECK_EQ(aligned.pointCount(), source.pointCount());
  CHECK_EQ(aligned.name(), source.name());
  CHECK(workspace.isDirty());
}

TEST(unit, GeometryDesignWorkspaceNormalizesToUnitChord) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(2412);
  CHECK(workspace.adopt(source).isOk());
  CHECK(workspace.scale(2.0, 2.0).isOk());
  CHECK(workspace.normalizeToUnitChord().isOk());
  const AirfoilGeometry normalized = workspace.workingGeometry();
  const double teX = trailingEdgeCoordinate(normalized, true);
  const double leX = leadingEdgeX(normalized);
  CHECK_NEAR(std::abs(teX - leX), 1.0, 1.0e-12, 0.0);
  CHECK_EQ(normalized.pointCount(), source.pointCount());
  CHECK_EQ(normalized.name(), source.name());
  CHECK(workspace.isDirty());
}

TEST(unit, GeometryDesignWorkspaceMovesSurfaceNormals) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(2412);
  CHECK(workspace.adopt(source).isOk());
  CHECK(workspace.moveSurfaceNormals(0.0).isOk());
  CHECK_FALSE(workspace.isDirty());
  CHECK(equalCoordinates(workspace.workingGeometry(), source));

  CHECK(workspace.moveSurfaceNormals(0.01).isOk());
  const AirfoilGeometry moved = workspace.workingGeometry();
  CHECK_EQ(moved.pointCount(), source.pointCount());
  CHECK_EQ(moved.name(), source.name());
  CHECK_FALSE(equalCoordinates(moved, source));
  CHECK(workspace.isDirty());
}

TEST(unit, GeometryDesignWorkspaceRejectsNonFiniteParameters) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(2412);
  CHECK(workspace.adopt(source).isOk());
  const AirfoilGeometry before = workspace.workingGeometry();
  const double nan = std::numeric_limits<double>::quiet_NaN();

  expectError(workspace.rotateDegrees(nan),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.rotateRadians(nan),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.translate(nan, 0.0),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.translate(0.0, nan),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.scale(nan, 1.0),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.scale(1.0, nan),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.scaleTopBottomY(nan, 1.0),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.scaleTopBottomY(1.0, nan),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.linearYScale(nan, 1.0, 1.0, 1.0),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.linearYScale(0.0, 1.0, 1.0, nan),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.moveSurfaceNormals(nan),
              xfoil::ErrorCategory::invalidArgument);

  CHECK(equalCoordinates(workspace.workingGeometry(), before));
  CHECK_FALSE(workspace.isDirty());
}

TEST(unit, GeometryDesignWorkspaceRejectsNonFiniteGdes2Parameters) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(2412);
  CHECK(workspace.adopt(source).isOk());
  const AirfoilGeometry before = workspace.workingGeometry();
  const double nan = std::numeric_limits<double>::quiet_NaN();

  expectError(workspace.setTrailingEdgeGap(nan, 0.3, 0.0),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.setTrailingEdgeGap(0.01, nan, 0.0),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.setTrailingEdgeGap(0.01, 0.3, nan),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.scaleLeadingEdgeRadius(nan, 0.3),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.scaleLeadingEdgeRadius(1.1, nan),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.scaleThicknessCamber(nan, 1.0),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.scaleThicknessCamber(1.0, nan),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.setThicknessCamberTargets(
                  nan, 0.03, xfoil::QuestionableInputPolicy::reject),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.setThicknessCamberTargets(
                  0.15, nan, xfoil::QuestionableInputPolicy::reject),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.moveHighPoints(nan, 0.4),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.moveHighPoints(0.3, nan),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.addCornerPoints(
                  nan, xfoil::CaddSplineMode::uniform, -0.2, 1.2),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.addCornerPoints(
                  0.5, xfoil::CaddSplineMode::uniform, nan, 1.2),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.addCornerPoints(
                  0.5, xfoil::CaddSplineMode::uniform, -0.2, nan),
              xfoil::ErrorCategory::invalidArgument);
  CHECK(equalCoordinates(workspace.workingGeometry(), before));
  CHECK_FALSE(workspace.isDirty());
}

TEST(unit, GeometryDesignWorkspacePreservesOpenTrailingEdge) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(2412);
  const auto sourcePoints = source.coordinates();
  const double sourceGap = std::hypot(
      sourcePoints.front().x - sourcePoints.back().x,
      sourcePoints.front().y - sourcePoints.back().y);
  CHECK(sourceGap > 0.0);

  CHECK(workspace.adopt(source).isOk());
  CHECK(workspace.translate(0.2, -0.1).isOk());
  CHECK(workspace.rotateDegrees(3.0).isOk());
  const AirfoilGeometry changed = workspace.workingGeometry();
  const auto changedPoints = changed.coordinates();
  const double changedGap = std::hypot(
      changedPoints.front().x - changedPoints.back().x,
      changedPoints.front().y - changedPoints.back().y);
  CHECK(changedGap > 0.0);
  CHECK_NE(changedPoints.front().x, changedPoints.back().x);
  CHECK_EQ(changed.pointCount(), source.pointCount());
}

TEST(unit, GeometryDesignWorkspaceRejectsDegenerateScaleAtomically) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(2412);
  CHECK(workspace.adopt(source).isOk());
  const AirfoilGeometry before = workspace.workingGeometry();
  const auto beforeSource = workspace.sourceGeometry();

  // The canonical SCAL kernel cannot turn this contour into a valid
  // degenerate geometry; the public workspace rejects the result atomically.
  expectError(workspace.scale(0.0, 0.0),
              xfoil::ErrorCategory::invalidState);
  CHECK(equalCoordinates(workspace.workingGeometry(), before));
  CHECK(equalCoordinates(workspace.sourceGeometry(), beforeSource));
  CHECK_FALSE(workspace.isDirty());
}

TEST(unit, GeometryDesignWorkspaceAtomicFailureKeepsWorkingGeometry) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(2412);
  CHECK(workspace.adopt(source).isOk());
  CHECK(workspace.translate(0.1, 0.0).isOk());
  const AirfoilGeometry before = workspace.workingGeometry();
  const auto beforeSource = workspace.sourceGeometry();

  expectError(workspace.linearYScale(0.25, 1.0, 0.25, 1.0),
              xfoil::ErrorCategory::invalidArgument);
  CHECK(equalCoordinates(workspace.workingGeometry(), before));
  CHECK(equalCoordinates(workspace.sourceGeometry(), beforeSource));
  CHECK(workspace.isDirty());

  // A successful reset restores the source and clears all state.
  CHECK(workspace.resetToSource().isOk());
  CHECK_FALSE(workspace.isDirty());
  CHECK(equalCoordinates(workspace.workingGeometry(), source));
}

TEST(unit, GeometryDesignWorkspaceNewOperationsRequireGeometry) {
  GeometryDesignWorkspace workspace;
  expectError(workspace.deflectFlap(0.7, 0.0, 10.0),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.setName("name"),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.incrementNameVersion(),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.decrementNameVersion(),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.setTrailingEdgeGap(0.01, 0.3, 0.0),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.scaleLeadingEdgeRadius(1.1, 0.3),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.squareTrailingEdge(),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.addTrailingEdgeCircle(3),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.scaleThicknessCamber(1.1, 0.9),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.setThicknessCamberTargets(
                  0.15, 0.03, xfoil::QuestionableInputPolicy::reject),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.moveHighPoints(0.3, 0.4),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.addCornerPoints(
                  1.0, xfoil::CaddSplineMode::uniform, -0.1, 1.1),
              xfoil::ErrorCategory::invalidState);
  expectError(workspace.resplineArcLength(),
              xfoil::ErrorCategory::invalidState);
}

TEST(unit, GeometryDesignWorkspaceTgapUsesGapDocAndFtb) {
  const AirfoilGeometry source = makeNaca(2412);
  GeometryDesignWorkspace first;
  GeometryDesignWorkspace second;
  CHECK(first.adopt(source).isOk());
  CHECK(second.adopt(source).isOk());

  CHECK(first.setTrailingEdgeGap(0.02, 0.3, 0.5).isOk());
  CHECK(second.setTrailingEdgeGap(0.02, 0.3, -0.5).isOk());
  const AirfoilGeometry a = first.workingGeometry();
  const AirfoilGeometry b = second.workingGeometry();
  CHECK_NEAR(trailingEdgeGap(a), 0.02, 1.0e-12, 1.0e-12);
  CHECK_NEAR(trailingEdgeGap(b), 0.02, 1.0e-12, 1.0e-12);
  CHECK_NE(a.coordinates().front().y, b.coordinates().front().y);
  CHECK_EQ(a.pointCount(), source.pointCount());
  CHECK_EQ(a.name(), source.name());
  CHECK(first.isDirty());
  CHECK(equalCoordinates(first.sourceGeometry(), source));
}

TEST(unit, GeometryDesignWorkspaceLeraScalesRelativeRadius) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(2412);
  CHECK(workspace.adopt(source).isOk());
  const AirfoilGeometry before = workspace.workingGeometry();
  expectError(workspace.scaleLeadingEdgeRadius(
                  std::numeric_limits<double>::quiet_NaN(), 0.3),
              xfoil::ErrorCategory::invalidArgument);
  CHECK(equalCoordinates(workspace.workingGeometry(), before));
  CHECK_FALSE(workspace.isDirty());

  CHECK(workspace.scaleLeadingEdgeRadius(1.2, 0.3).isOk());
  const AirfoilGeometry changed = workspace.workingGeometry();
  CHECK_EQ(changed.pointCount(), source.pointCount());
  CHECK_EQ(changed.name(), source.name());
  CHECK_FALSE(equalCoordinates(changed, source));
  CHECK(workspace.isDirty());
  CHECK(equalCoordinates(workspace.sourceGeometry(), source));
}

TEST(unit, GeometryDesignWorkspaceSqteKeepsPointCount) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(2412);
  CHECK(trailingEdgeGap(source) > 0.0);
  CHECK(workspace.adopt(source).isOk());
  CHECK(workspace.squareTrailingEdge().isOk());
  const AirfoilGeometry squared = workspace.workingGeometry();
  CHECK_EQ(squared.pointCount(), source.pointCount());
  CHECK_EQ(squared.name(), source.name());
  CHECK(trailingEdgeGap(squared) > 0.0);
  CHECK(workspace.isDirty());
  CHECK(equalCoordinates(workspace.sourceGeometry(), source));
}

TEST(unit, GeometryDesignWorkspaceCircUsesExplicitPointCount) {
  const AirfoilGeometry source = makeNaca(2412);
  GeometryDesignWorkspace zero;
  GeometryDesignWorkspace three;
  GeometryDesignWorkspace seven;
  CHECK(zero.adopt(source).isOk());
  CHECK(three.adopt(source).isOk());
  CHECK(seven.adopt(source).isOk());

  CHECK(zero.addTrailingEdgeCircle(0).isOk());
  CHECK(three.addTrailingEdgeCircle(3).isOk());
  CHECK(seven.addTrailingEdgeCircle(7).isOk());
  CHECK_EQ(zero.workingGeometry().pointCount(), source.pointCount());
  CHECK_EQ(three.workingGeometry().pointCount(), source.pointCount() + 6);
  CHECK_EQ(seven.workingGeometry().pointCount(), source.pointCount() + 14);
  CHECK_EQ(three.workingGeometry().name(), source.name());
  CHECK(three.isDirty());

  const AirfoilGeometry before = three.workingGeometry();
  expectError(three.addTrailingEdgeCircle(-1),
              xfoil::ErrorCategory::invalidArgument);
  CHECK(equalCoordinates(three.workingGeometry(), before));
  expectError(three.addTrailingEdgeCircle(1100),
              xfoil::ErrorCategory::capacityExceeded);
  CHECK(equalCoordinates(three.workingGeometry(), before));
  CHECK(equalCoordinates(three.sourceGeometry(), source));

  const AirfoilGeometry sharp = makeNaca(2412, true);
  GeometryDesignWorkspace closed;
  CHECK(closed.adopt(sharp).isOk());
  const AirfoilGeometry sharpBefore = closed.workingGeometry();
  expectError(closed.addTrailingEdgeCircle(3),
              xfoil::ErrorCategory::invalidState);
  CHECK(equalCoordinates(closed.workingGeometry(), sharpBefore));
  CHECK_FALSE(closed.isDirty());
}

TEST(unit, GeometryDesignWorkspaceTfacScalesThicknessAndCamber) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(2412);
  CHECK(workspace.adopt(source).isOk());
  const AirfoilGeometry before = workspace.workingGeometry();
  expectError(workspace.scaleThicknessCamber(
                  std::numeric_limits<double>::quiet_NaN(), 1.0),
              xfoil::ErrorCategory::invalidArgument);
  CHECK(equalCoordinates(workspace.workingGeometry(), before));
  CHECK_FALSE(workspace.isDirty());

  CHECK(workspace.scaleThicknessCamber(1.1, 0.9).isOk());
  const AirfoilGeometry scaled = workspace.workingGeometry();
  CHECK_EQ(scaled.pointCount(), source.pointCount());
  CHECK_EQ(scaled.name(), source.name());
  CHECK_FALSE(equalCoordinates(scaled, source));
  CHECK(workspace.isDirty());
}

TEST(unit, GeometryDesignWorkspaceTsetRejectsCamberTargetOnSymmetric) {
  const AirfoilGeometry source = makeNaca(12);
  GeometryDesignWorkspace workspace;
  CHECK(workspace.adopt(source).isOk());
  const AirfoilGeometry before = workspace.workingGeometry();
  const Result<void> result = workspace.setThicknessCamberTargets(
      0.15, 0.03, xfoil::QuestionableInputPolicy::accept);
  CHECK(result.isErr());
  if (result.isErr()) {
    CHECK_EQ(result.error().code,
             std::string{"geometryDesign.symmetricCamberTarget"});
    CHECK(result.error().category == xfoil::ErrorCategory::invalidState);
  }
  CHECK(equalCoordinates(workspace.workingGeometry(), before));
  CHECK_FALSE(workspace.isDirty());
}

TEST(unit, GeometryDesignWorkspaceMarkCleanCheckpointTracksExactState) {
  GeometryDesignWorkspace empty;
  const Result<void> noGeometry = empty.markClean();
  CHECK(noGeometry.isErr());
  if (noGeometry.isErr()) {
    CHECK_EQ(noGeometry.error().code,
             std::string{"geometryDesign.noGeometry"});
  }

  const AirfoilGeometry source = makeNaca(2412);
  GeometryDesignWorkspace workspace;
  CHECK(workspace.adopt(source).isOk());
  CHECK_FALSE(workspace.isDirty());

  CHECK(workspace.translate(0.25, 0.0).isOk());
  CHECK(workspace.isDirty());
  const AirfoilGeometry sourceBefore = workspace.sourceGeometry();
  const AirfoilGeometry workingBefore = workspace.workingGeometry();
  CHECK(workspace.markClean().isOk());
  CHECK_FALSE(workspace.isDirty());
  CHECK(equalCoordinates(workspace.sourceGeometry(), sourceBefore));
  CHECK(equalCoordinates(workspace.workingGeometry(), workingBefore));
  CHECK(equalCoordinates(workspace.sourceGeometry(), source));

  // No-op and value-preserving operations stay clean.
  CHECK(workspace.translate(0.0, 0.0).isOk());
  CHECK_FALSE(workspace.isDirty());
  const std::string currentName{workspace.workingGeometry().name()};
  CHECK(workspace.setName(currentName).isOk());
  CHECK_FALSE(workspace.isDirty());
  CHECK(workspace.setName("Checkpoint name change").isOk());
  CHECK(workspace.isDirty());
  CHECK(workspace.setName(currentName).isOk());
  CHECK_FALSE(workspace.isDirty());

  // A real change becomes clean again only after an exact inverse.
  CHECK(workspace.translate(0.25, 0.0).isOk());
  CHECK(workspace.isDirty());
  CHECK(workspace.translate(-0.25, 0.0).isOk());
  CHECK_FALSE(workspace.isDirty());

  // A later markClean() moves the checkpoint to the new state.
  CHECK(workspace.translate(0.25, 0.0).isOk());
  CHECK(workspace.isDirty());
  CHECK(workspace.markClean().isOk());
  CHECK_FALSE(workspace.isDirty());
  CHECK(workspace.translate(-0.25, 0.0).isOk());
  CHECK(workspace.isDirty());
  CHECK(workspace.translate(0.25, 0.0).isOk());
  CHECK_FALSE(workspace.isDirty());

  // A failed operation does not replace the checkpoint.
  CHECK(workspace.translate(std::numeric_limits<double>::quiet_NaN(), 0.0)
            .isErr());
  CHECK_FALSE(workspace.isDirty());
  CHECK(equalCoordinates(workspace.sourceGeometry(), source));
}

TEST(unit, GeometryDesignWorkspaceMarkCleanCheckpointIncludesHingeAndSint) {
  const AirfoilGeometry source = makeNaca(2412);
  GeometryDesignWorkspace workspace;
  CHECK(workspace.adopt(source).isOk());
  CHECK(workspace.deflectFlap(0.7, 0.0, 10.0).isOk());
  CHECK(workspace.isDirty());
  const AirfoilGeometry sourceBefore = workspace.sourceGeometry();
  const AirfoilGeometry workingBefore = workspace.workingGeometry();
  const FlapHinge hingeBefore = *workspace.flapHinge();

  CHECK(workspace.markClean().isOk());
  CHECK_FALSE(workspace.isDirty());
  CHECK(equalCoordinates(workspace.sourceGeometry(), sourceBefore));
  CHECK(equalCoordinates(workspace.workingGeometry(), workingBefore));
  CHECK(workspace.flapHinge().has_value());
  CHECK_EQ(workspace.flapHinge()->x, hingeBefore.x);
  CHECK_EQ(workspace.flapHinge()->y, hingeBefore.y);

  CHECK(workspace.translate(0.0, 0.0).isOk());
  CHECK_FALSE(workspace.isDirty());

  // SINT changes the private parameterization and therefore the checkpoint
  // comparison, even when the public coordinates are unchanged.
  CHECK(workspace.resplineArcLength().isOk());
  CHECK(workspace.isDirty());

  // Reset uses the still-unchanged source, not the transferred checkpoint.
  CHECK(workspace.resetToSource().isOk());
  CHECK_FALSE(workspace.isDirty());
  CHECK(equalCoordinates(workspace.workingGeometry(), source));
  CHECK(equalCoordinates(workspace.sourceGeometry(), source));
  CHECK_FALSE(workspace.flapHinge().has_value());
  CHECK(workspace.translate(0.25, 0.0).isOk());
  CHECK(workspace.isDirty());
  CHECK(workspace.resetToSource().isOk());
  CHECK_FALSE(workspace.isDirty());
  CHECK(equalCoordinates(workspace.workingGeometry(), source));
}

TEST(unit, GeometryDesignWorkspaceFailedOperationKeepsCleanCheckpoint) {
  const AirfoilGeometry source = makeNaca(12);
  GeometryDesignWorkspace workspace;
  CHECK(workspace.adopt(source).isOk());
  CHECK(workspace.markClean().isOk());
  CHECK_FALSE(workspace.isDirty());

  const Result<void> failed = workspace.setThicknessCamberTargets(
      0.15, 0.03, xfoil::QuestionableInputPolicy::accept);
  CHECK(failed.isErr());
  CHECK_FALSE(workspace.isDirty());
  CHECK(equalCoordinates(workspace.workingGeometry(), source));
  CHECK(equalCoordinates(workspace.sourceGeometry(), source));
}

TEST(unit, GeometryDesignWorkspaceTsetPolicyIsExplicitAndStateless) {
  const AirfoilGeometry source = makeNaca(2412);
  GeometryDesignWorkspace workspace;
  CHECK(workspace.adopt(source).isOk());
  const AirfoilGeometry before = workspace.workingGeometry();

  const Result<void> rejected = workspace.setThicknessCamberTargets(
      30.0, 0.03, xfoil::QuestionableInputPolicy::reject);
  CHECK(rejected.isErr());
  if (rejected.isErr()) {
    CHECK_EQ(rejected.error().code,
             std::string{"geometryDesign.confirmationRequired"});
    CHECK(rejected.error().category == xfoil::ErrorCategory::invalidState);
  }
  CHECK(equalCoordinates(workspace.workingGeometry(), before));
  CHECK(equalCoordinates(workspace.sourceGeometry(), source));
  CHECK_FALSE(workspace.isDirty());

  // No pending confirmation is stored: a normal input still succeeds.
  CHECK(workspace.setThicknessCamberTargets(
            0.15, 0.03, xfoil::QuestionableInputPolicy::reject)
            .isOk());
  CHECK(workspace.isDirty());
  CHECK(workspace.resetToSource().isOk());

  // The same questionable input succeeds only with the explicit accept policy.
  CHECK(workspace.setThicknessCamberTargets(
            30.0, 0.03, xfoil::QuestionableInputPolicy::accept)
            .isOk());
  CHECK(workspace.isDirty());
  CHECK(equalCoordinates(workspace.sourceGeometry(), source));
}

TEST(unit, GeometryDesignWorkspaceHighMovesMaximumLocations) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(2412);
  CHECK(workspace.adopt(source).isOk());
  const AirfoilGeometry before = workspace.workingGeometry();
  expectError(workspace.moveHighPoints(
                  std::numeric_limits<double>::quiet_NaN(), 0.4),
              xfoil::ErrorCategory::invalidArgument);
  CHECK(equalCoordinates(workspace.workingGeometry(), before));
  CHECK_FALSE(workspace.isDirty());

  CHECK(workspace.moveHighPoints(0.3, 0.4).isOk());
  const AirfoilGeometry changed = workspace.workingGeometry();
  CHECK_EQ(changed.pointCount(), source.pointCount());
  CHECK_EQ(changed.name(), source.name());
  CHECK_FALSE(equalCoordinates(changed, source));
  CHECK(workspace.isDirty());
  CHECK(equalCoordinates(workspace.sourceGeometry(), source));
}

TEST(unit, GeometryDesignWorkspaceCaddModesAndErrors) {
  const AirfoilGeometry source = makeNaca(2412);
  GeometryDesignWorkspace uniform;
  GeometryDesignWorkspace arcLength;
  GeometryDesignWorkspace windowed;
  CHECK(uniform.adopt(source).isOk());
  CHECK(arcLength.adopt(source).isOk());
  CHECK(windowed.adopt(source).isOk());

  CHECK(uniform.addCornerPoints(0.5, xfoil::CaddSplineMode::uniform,
                                -0.2, 1.2)
            .isOk());
  CHECK(arcLength.addCornerPoints(0.5, xfoil::CaddSplineMode::arcLength,
                                  -0.2, 1.2)
            .isOk());
  CHECK(windowed.addCornerPoints(0.5, xfoil::CaddSplineMode::arcLength,
                                 0.0, 1.0)
            .isOk());
  CHECK(uniform.workingGeometry().pointCount() > source.pointCount());
  CHECK(arcLength.workingGeometry().pointCount() > source.pointCount());
  CHECK(windowed.workingGeometry().pointCount() >= source.pointCount());
  CHECK_EQ(uniform.workingGeometry().name(), source.name());
  CHECK(trailingEdgeGap(uniform.workingGeometry()) > 0.0);
  CHECK(uniform.isDirty());

  const AirfoilGeometry before = uniform.workingGeometry();
  expectError(uniform.addCornerPoints(
                  std::numeric_limits<double>::quiet_NaN(),
                  xfoil::CaddSplineMode::uniform, -0.2, 1.2),
              xfoil::ErrorCategory::invalidArgument);
  expectError(uniform.addCornerPoints(
                  -1.0, xfoil::CaddSplineMode::uniform, -0.2, 1.2),
              xfoil::ErrorCategory::invalidArgument);
  expectError(uniform.addCornerPoints(
                  0.5, xfoil::CaddSplineMode::uniform, 1.2, -0.2),
              xfoil::ErrorCategory::invalidArgument);
  CHECK(equalCoordinates(uniform.workingGeometry(), before));
  CHECK(uniform.isDirty());

  // Repeated success remains an independent atomic operation.
  const std::size_t count = uniform.workingGeometry().pointCount();
  CHECK(uniform.addCornerPoints(0.5, xfoil::CaddSplineMode::arcLength,
                                -0.2, 1.2)
            .isOk());
  CHECK(uniform.workingGeometry().pointCount() >= count);
}

TEST(unit, GeometryDesignWorkspaceCaddOverflowIsAtomic) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeCircle(1000);
  CHECK(workspace.adopt(source).isOk());
  const AirfoilGeometry before = workspace.workingGeometry();
  const auto sourceBefore = workspace.sourceGeometry();

  expectError(workspace.addCornerPoints(0.0, xfoil::CaddSplineMode::uniform,
                                        -2.0, 2.0),
              xfoil::ErrorCategory::capacityExceeded);
  CHECK(equalCoordinates(workspace.workingGeometry(), before));
  CHECK(equalCoordinates(workspace.sourceGeometry(), sourceBefore));
  CHECK_FALSE(workspace.isDirty());
}

TEST(unit, GeometryDesignWorkspaceSintChangesOnlyPrivateStateButMakesDirty) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(2412);
  CHECK(workspace.adopt(source).isOk());
  const AirfoilGeometry before = workspace.workingGeometry();
  CHECK_FALSE(workspace.isDirty());

  CHECK(workspace.resplineArcLength().isOk());
  CHECK(equalCoordinates(workspace.workingGeometry(), before));
  CHECK(equalCoordinates(workspace.sourceGeometry(), source));
  CHECK(workspace.isDirty());

  // A value-preserving operation does not clear the private SINT change.
  CHECK(workspace.translate(0.0, 0.0).isOk());
  CHECK(workspace.isDirty());

  CHECK(workspace.resetToSource().isOk());
  CHECK_FALSE(workspace.isDirty());
  CHECK(equalCoordinates(workspace.workingGeometry(), source));

  // A new adoption also resets both visible and private state.
  CHECK(workspace.resplineArcLength().isOk());
  CHECK(workspace.isDirty());
  CHECK(workspace.adopt(source).isOk());
  CHECK_FALSE(workspace.isDirty());
  CHECK(equalCoordinates(workspace.workingGeometry(), source));
}

TEST(unit, GeometryDesignWorkspaceFlapCreatesOwningHingeAndOutput) {
  const AirfoilGeometry source = makeNaca(2412);
  GeometryDesignWorkspace workspace;
  CHECK(workspace.adopt(source).isOk());
  CHECK_FALSE(workspace.flapHinge().has_value());
  CHECK(workspace.deflectFlap(0.7, 0.0, 10.0).isOk());

  const AirfoilGeometry flapped = workspace.workingGeometry();
  CHECK(flapped.pointCount() > source.pointCount());
  CHECK_EQ(flapped.pointCount(), std::size_t{248});
  CHECK_EQ(flapped.name(), source.name());
  CHECK(workspace.flapHinge().has_value());
  CHECK_NEAR(workspace.flapHinge()->x, 0.7, 0.0, 0.0);
  CHECK_NEAR(workspace.flapHinge()->y, 0.0, 0.0, 0.0);
  CHECK(workspace.isDirty());
  CHECK(equalCoordinates(workspace.sourceGeometry(), source));
  CHECK_FALSE(equalCoordinates(workspace.workingGeometry(), source));

  const auto hingeBeforeZero = workspace.flapHinge();
  const AirfoilGeometry flappedBeforeZero = workspace.workingGeometry();
  CHECK(workspace.deflectFlap(0.7, 0.0, 0.0).isOk());
  CHECK(equalCoordinates(workspace.workingGeometry(), flappedBeforeZero));
  CHECK(workspace.flapHinge().has_value());
  CHECK_NEAR(workspace.flapHinge()->x, hingeBeforeZero->x, 0.0, 0.0);
  CHECK_NEAR(workspace.flapHinge()->y, hingeBeforeZero->y, 0.0, 0.0);
  CHECK(workspace.isDirty());

  GeometryDesignOutput output;
  {
    GeometryDesignWorkspace local;
    CHECK(local.adopt(source).isOk());
    CHECK(local.deflectFlap(0.7, 0.0, 10.0).isOk());
    output = local.output();
  }
  CHECK(output.flapHinge.has_value());
  CHECK_NEAR(output.flapHinge->x, 0.7, 0.0, 0.0);
  CHECK_NEAR(output.flapHinge->y, 0.0, 0.0, 0.0);
  CHECK_EQ(output.geometry.pointCount(), flapped.pointCount());
  CHECK(equalCoordinates(output.geometry, flapped));

  // A zero deflection is the canonical no-op and does not synthesize a hinge.
  GeometryDesignWorkspace noop;
  CHECK(noop.adopt(source).isOk());
  const AirfoilGeometry before = noop.workingGeometry();
  CHECK(noop.deflectFlap(0.7, 0.0, 0.0).isOk());
  CHECK(equalCoordinates(noop.workingGeometry(), before));
  CHECK_FALSE(noop.flapHinge().has_value());
  CHECK_FALSE(noop.isDirty());
}

TEST(unit, GeometryDesignWorkspaceFlapSignsRepeatsAndSymmetry) {
  const AirfoilGeometry source = makeNaca(2412);
  GeometryDesignWorkspace positive;
  GeometryDesignWorkspace negative;
  CHECK(positive.adopt(source).isOk());
  CHECK(negative.adopt(source).isOk());
  CHECK(positive.deflectFlap(0.7, 0.0, 10.0).isOk());
  CHECK(negative.deflectFlap(0.7, 0.0, -10.0).isOk());
  CHECK(positive.flapHinge().has_value());
  CHECK(negative.flapHinge().has_value());
  CHECK_FALSE(equalCoordinates(positive.workingGeometry(),
                               negative.workingGeometry()));
  CHECK(equalCoordinates(positive.sourceGeometry(), source));

  const std::size_t count = positive.workingGeometry().pointCount();
  CHECK(positive.deflectFlap(0.7, 0.0, 5.0).isOk());
  CHECK(positive.workingGeometry().pointCount() >= count);
  CHECK(positive.flapHinge().has_value());
  CHECK(positive.isDirty());

  GeometryDesignWorkspace symmetric;
  CHECK(symmetric.adopt(source).isOk());
  CHECK(symmetric.setSymmetry(true).isOk());
  CHECK(symmetric.symmetryEnabled());
  CHECK(symmetric.deflectFlap(0.7, 0.0, 10.0).isOk());
  CHECK_FALSE(symmetric.symmetryEnabled());
}

TEST(unit, GeometryDesignWorkspaceFlapErrorsAreAtomic) {
  GeometryDesignWorkspace workspace;
  const AirfoilGeometry source = makeNaca(2412);
  CHECK(workspace.adopt(source).isOk());
  CHECK(workspace.deflectFlap(0.7, 0.0, 10.0).isOk());
  const AirfoilGeometry before = workspace.workingGeometry();
  const auto beforeHinge = workspace.flapHinge();
  const auto beforeSource = workspace.sourceGeometry();

  const double nan = std::numeric_limits<double>::quiet_NaN();
  expectError(workspace.deflectFlap(nan, 0.0, 10.0),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.deflectFlap(0.7, nan, 10.0),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.deflectFlap(0.7, 0.0, nan),
              xfoil::ErrorCategory::invalidArgument);
  expectError(workspace.deflectFlap(
                  std::numeric_limits<double>::max(), 0.0, 10.0),
              xfoil::ErrorCategory::invalidState);
  CHECK(equalCoordinates(workspace.workingGeometry(), before));
  CHECK(equalCoordinates(workspace.sourceGeometry(), beforeSource));
  CHECK(workspace.flapHinge().has_value());
  CHECK_NEAR(workspace.flapHinge()->x, beforeHinge->x, 0.0, 0.0);
  CHECK_NEAR(workspace.flapHinge()->y, beforeHinge->y, 0.0, 0.0);
  CHECK(workspace.isDirty());

  // A near-capacity contour rejects flap growth without partial mutation.
  GeometryDesignWorkspace full;
  const AirfoilGeometry large = makeCircle(2404);
  CHECK(full.adopt(large).isOk());
  const AirfoilGeometry fullBefore = full.workingGeometry();
  expectError(full.deflectFlap(0.0, 0.0, 10.0),
              xfoil::ErrorCategory::capacityExceeded);
  CHECK(equalCoordinates(full.workingGeometry(), fullBefore));
  CHECK_FALSE(full.flapHinge().has_value());
  CHECK_FALSE(full.isDirty());
}

TEST(unit, GeometryDesignWorkspaceHingeLifecycleAndAffineTransforms) {
  const AirfoilGeometry source = makeNaca(2412);
  GeometryDesignWorkspace workspace;
  CHECK(workspace.adopt(source).isOk());
  CHECK(workspace.deflectFlap(0.7, 0.0, 10.0).isOk());
  const FlapHinge original = *workspace.flapHinge();

  CHECK(workspace.rotateDegrees(30.0).isOk());
  const double radians = xfoil::toRadians(Degrees{30.0}).value;
  const double ca = std::cos(radians);
  const double sa = std::sin(radians);
  const double rotatedX = ca * original.x + sa * original.y;
  const double rotatedY = ca * original.y - sa * original.x;
  CHECK_NEAR(workspace.flapHinge()->x, rotatedX, 1.0e-12, 1.0e-12);
  CHECK_NEAR(workspace.flapHinge()->y, rotatedY, 1.0e-12, 1.0e-12);

  const double beforeX = workspace.flapHinge()->x;
  const double beforeY = workspace.flapHinge()->y;
  CHECK(workspace.translate(0.1, -0.2).isOk());
  CHECK_NEAR(workspace.flapHinge()->x, beforeX + 0.1, 1.0e-12, 1.0e-12);
  CHECK_NEAR(workspace.flapHinge()->y, beforeY - 0.2, 1.0e-12, 1.0e-12);

  const double scaleX = workspace.flapHinge()->x;
  const double scaleY = workspace.flapHinge()->y;
  CHECK(workspace.scale(1.5, 0.5).isOk());
  CHECK_NEAR(workspace.flapHinge()->x, 1.5 * scaleX, 1.0e-12, 1.0e-12);
  CHECK_NEAR(workspace.flapHinge()->y, 0.5 * scaleY, 1.0e-12, 1.0e-12);

  CHECK(workspace.alignChordLine().isOk());
  CHECK(workspace.flapHinge().has_value());
  CHECK(std::isfinite(workspace.flapHinge()->x));
  CHECK(std::isfinite(workspace.flapHinge()->y));
  CHECK(workspace.normalizeToUnitChord().isOk());
  CHECK(workspace.flapHinge().has_value());
  CHECK(std::isfinite(workspace.flapHinge()->x));
  CHECK(std::isfinite(workspace.flapHinge()->y));

  CHECK(workspace.resplineArcLength().isOk());
  CHECK(workspace.flapHinge().has_value());
  CHECK_NEAR(workspace.flapHinge()->x, 0.0, 100.0, 100.0);
  CHECK_NEAR(workspace.flapHinge()->y, 0.0, 100.0, 100.0);

  CHECK(workspace.setName("renamed").isOk());
  CHECK(workspace.flapHinge().has_value());
  CHECK(workspace.incrementNameVersion().isOk());
  CHECK(workspace.flapHinge().has_value());

  CHECK(workspace.setSymmetry(false).isOk());
  CHECK(workspace.flapHinge().has_value());
  CHECK(workspace.setSymmetry(true).isOk());
  CHECK_FALSE(workspace.flapHinge().has_value());

  CHECK(workspace.resetToSource().isOk());
  CHECK_FALSE(workspace.flapHinge().has_value());
  CHECK_FALSE(workspace.isDirty());
  CHECK(equalCoordinates(workspace.workingGeometry(), source));
}

TEST(unit, GeometryDesignWorkspaceShapeOpsInvalidateHinge) {
  const AirfoilGeometry source = makeNaca(2412);

  auto flap = [&source](GeometryDesignWorkspace& workspace) {
    CHECK(workspace.adopt(source).isOk());
    CHECK(workspace.deflectFlap(0.7, 0.0, 10.0).isOk());
    CHECK(workspace.flapHinge().has_value());
  };

  GeometryDesignWorkspace gap;
  flap(gap);
  CHECK(gap.setTrailingEdgeGap(0.02, 0.3, 0.0).isOk());
  CHECK_FALSE(gap.flapHinge().has_value());

  GeometryDesignWorkspace lera;
  flap(lera);
  CHECK(lera.scaleLeadingEdgeRadius(1.1, 0.3).isOk());
  CHECK_FALSE(lera.flapHinge().has_value());

  GeometryDesignWorkspace sqte;
  flap(sqte);
  CHECK(sqte.squareTrailingEdge().isOk());
  CHECK_FALSE(sqte.flapHinge().has_value());

  GeometryDesignWorkspace circ;
  flap(circ);
  CHECK(circ.addTrailingEdgeCircle(3).isOk());
  CHECK_FALSE(circ.flapHinge().has_value());

  GeometryDesignWorkspace tfac;
  flap(tfac);
  CHECK(tfac.scaleThicknessCamber(1.1, 0.9).isOk());
  CHECK_FALSE(tfac.flapHinge().has_value());

  GeometryDesignWorkspace tset;
  flap(tset);
  CHECK(tset.setThicknessCamberTargets(
             0.15, 0.03, xfoil::QuestionableInputPolicy::reject)
            .isOk());
  CHECK_FALSE(tset.flapHinge().has_value());

  GeometryDesignWorkspace high;
  flap(high);
  CHECK(high.moveHighPoints(0.3, 0.4).isOk());
  CHECK_FALSE(high.flapHinge().has_value());

  GeometryDesignWorkspace cadd;
  flap(cadd);
  CHECK(cadd.addCornerPoints(0.5, xfoil::CaddSplineMode::uniform, -0.2,
                             1.2)
            .isOk());
  CHECK_FALSE(cadd.flapHinge().has_value());

  GeometryDesignWorkspace sytb;
  flap(sytb);
  CHECK(sytb.scaleTopBottomY(1.1, 0.9).isOk());
  CHECK_FALSE(sytb.flapHinge().has_value());

  GeometryDesignWorkspace lins;
  flap(lins);
  CHECK(lins.linearYScale(0.0, 1.0, 1.0, 0.9).isOk());
  CHECK_FALSE(lins.flapHinge().has_value());

  GeometryDesignWorkspace nmov;
  flap(nmov);
  CHECK(nmov.moveSurfaceNormals(0.01).isOk());
  CHECK_FALSE(nmov.flapHinge().has_value());
}

TEST(unit, GeometryDesignWorkspaceNamesFollowGdesSemantics) {
  const AirfoilGeometry source = makeNaca(2412);
  CHECK_EQ(source.name(), std::string_view{"NACA 2412"});
  GeometryDesignWorkspace workspace;
  CHECK(workspace.adopt(source).isOk());
  CHECK(workspace.setName("NACA 2412 renamed").isOk());
  CHECK_EQ(workspace.workingGeometry().name(),
           std::string_view{"NACA 2412 renamed"});
  CHECK_EQ(workspace.sourceGeometry().name(), source.name());
  CHECK(workspace.isDirty());
  CHECK(equalCoordinates(workspace.workingGeometry(), source));
  CHECK(workspace.setName("NACA 2412").isOk());
  CHECK_FALSE(workspace.isDirty());

  CHECK(workspace.incrementNameVersion().isOk());
  CHECK_EQ(workspace.workingGeometry().name(),
           std::string_view{"NACA 2412 [1]"});
  CHECK(workspace.decrementNameVersion().isOk());
  // NAMMOD leaves NAMDEF unchanged when MOD(KMOD+KDEL,100) == 0.
  CHECK_EQ(workspace.workingGeometry().name(),
           std::string_view{"NACA 2412 [1]"});
  CHECK(workspace.setName("A [9]").isOk());
  CHECK(workspace.incrementNameVersion().isOk());
  CHECK_EQ(workspace.workingGeometry().name(), std::string_view{"A [10]"});
  CHECK(workspace.decrementNameVersion().isOk());
  CHECK_EQ(workspace.workingGeometry().name(), std::string_view{"A [9]"});

  CHECK(workspace.setName("A [x]").isOk());
  CHECK(workspace.incrementNameVersion().isOk());
  CHECK_EQ(workspace.workingGeometry().name(), std::string_view{"A [x]"});
  CHECK(workspace.setName("").isOk());
  CHECK(workspace.incrementNameVersion().isOk());
  CHECK_EQ(workspace.workingGeometry().name(), std::string_view{"[1]"});
  CHECK(workspace.setName("NACA 2412").isOk());
  CHECK(workspace.deflectFlap(0.7, 0.0, 10.0).isOk());
  const auto hinge = workspace.flapHinge();
  CHECK(workspace.setName("with hinge").isOk());
  CHECK(workspace.flapHinge().has_value());
  CHECK_NEAR(workspace.flapHinge()->x, hinge->x, 0.0, 0.0);
  CHECK_NEAR(workspace.flapHinge()->y, hinge->y, 0.0, 0.0);
}

TEST(unit, GeometryDesignWorkspaceReportsAreOwningAndReadOnly) {
  const AirfoilGeometry source = makeNaca(2412);
  GeometryDesignWorkspace workspace;
  CHECK(workspace.adopt(source).isOk());
  const AirfoilGeometry before = workspace.workingGeometry();
  const auto sourceBefore = workspace.sourceGeometry();

  const auto center = workspace.centerPointReport(0.5, 0.5);
  CHECK(center.isOk());
  if (center.isOk()) {
    CHECK(center.value().topFound);
    CHECK(center.value().topConverged);
    CHECK(center.value().bottomFound);
    CHECK(center.value().bottomConverged);
    CHECK(std::isfinite(center.value().topX));
    CHECK(std::isfinite(center.value().topY));
    CHECK(std::isfinite(center.value().bottomX));
    CHECK(std::isfinite(center.value().bottomY));
    CHECK(std::isfinite(center.value().middleX));
    CHECK(std::isfinite(center.value().middleY));
    CHECK_NEAR(center.value().middleX,
               center.value().topX * 0.5 +
                   center.value().bottomX * 0.5,
               1.0e-12, 1.0e-12);
    CHECK_NEAR(center.value().middleY,
               center.value().topY * 0.5 +
                   center.value().bottomY * 0.5,
               1.0e-12, 1.0e-12);
  }

  const auto bending = workspace.bendingReport();
  CHECK(bending.isOk());
  if (bending.isOk()) {
    CHECK(bending.value().area > 0.0);
    CHECK(bending.value().slen > 0.0);
    CHECK(std::isfinite(bending.value().aj));
    CHECK(std::isfinite(bending.value().ajt));
  }

  const auto corners = workspace.cornerAngleReport();
  CHECK(corners.isOk());
  if (corners.isOk()) {
    CHECK_EQ(corners.value().rows.size(), source.pointCount() - 2);
    CHECK_EQ(corners.value().rows.front().pointIndex, std::size_t{1});
    CHECK_EQ(corners.value().rows.back().pointIndex,
             source.pointCount() - 2);
    CHECK(corners.value().maxPointIndex < source.pointCount());
  }

  const auto curvature = workspace.curvatureReport();
  CHECK(curvature.isOk());
  if (curvature.isOk()) {
    CHECK_EQ(curvature.value().rows.size(), source.pointCount());
    CHECK_EQ(curvature.value().rows.front().pointIndex, std::size_t{0});
    CHECK_EQ(curvature.value().rows.back().pointIndex,
             source.pointCount() - 1);
    CHECK_NEAR(curvature.value().rows.front().s, 0.0, 0.0, 0.0);
    CHECK(curvature.value().maxPointIndex < source.pointCount());
  }

  CHECK(equalCoordinates(workspace.workingGeometry(), before));
  CHECK(equalCoordinates(workspace.sourceGeometry(), sourceBefore));
  CHECK_FALSE(workspace.isDirty());
  CHECK_FALSE(workspace.flapHinge().has_value());

  // Repeating a report yields the same owning values and no state change.
  const auto cornersAgain = workspace.cornerAngleReport();
  CHECK(cornersAgain.isOk());
  if (corners.isOk() && cornersAgain.isOk()) {
    CHECK_EQ(corners.value().rows.size(), cornersAgain.value().rows.size());
    CHECK_NEAR(corners.value().maxAngleDegrees,
               cornersAgain.value().maxAngleDegrees, 0.0, 0.0);
  }

  const AirfoilGeometry sourceAfter = workspace.workingGeometry();
  CHECK(workspace.deflectFlap(0.7, 0.0, 10.0).isOk());
  const auto hingeBefore = workspace.flapHinge();
  const auto cornerAfterFlap = workspace.cornerAngleReport();
  CHECK(cornerAfterFlap.isOk());
  CHECK(workspace.flapHinge().has_value());
  CHECK_NEAR(workspace.flapHinge()->x, hingeBefore->x, 0.0, 0.0);
  CHECK_NEAR(workspace.flapHinge()->y, hingeBefore->y, 0.0, 0.0);
  CHECK_FALSE(equalCoordinates(workspace.workingGeometry(), sourceAfter));
}

TEST(unit, GeometryDesignWorkspaceReportsRejectInvalidState) {
  GeometryDesignWorkspace empty;
  CHECK(empty.centerPointReport(0.5, 0.5).isErr());
  CHECK(empty.bendingReport().isErr());
  CHECK(empty.cornerAngleReport().isErr());
  CHECK(empty.curvatureReport().isErr());

  const AirfoilGeometry source = makeNaca(2412);
  GeometryDesignWorkspace workspace;
  CHECK(workspace.adopt(source).isOk());
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const auto bad = workspace.centerPointReport(nan, 0.5);
  CHECK(bad.isErr());
  if (bad.isErr()) {
    CHECK(bad.error().category == xfoil::ErrorCategory::invalidArgument);
  }
  CHECK_FALSE(workspace.isDirty());
}

// End: tests/unit/GeometryDesignWorkspaceTests.cpp
