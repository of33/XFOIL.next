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
// reset, markClean and the empty state. CDES-1 exposes no CAMB operations.

#include "TestSupport.h"

#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "xfoil/CamberDesignWorkspace.h"
#include "xfoil/Limits.h"
#include "xfoil/Types.h"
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
