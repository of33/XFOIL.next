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
using xfoil::GeometryDesignWorkspace;
using xfoil::Point2D;
using xfoil::Result;
using xfoil::geometry::AirfoilGeometry;


AirfoilGeometry makeNaca(int designation) {
  const auto result =
      xfoil::core::geometry::nacaAirfoil(designation, false, 123);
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

// End: tests/unit/GeometryDesignWorkspaceTests.cpp
