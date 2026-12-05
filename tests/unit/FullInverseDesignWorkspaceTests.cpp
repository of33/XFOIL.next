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

// File: tests/unit/FullInverseDesignWorkspaceTests.cpp
// Public Full Inverse design workspace: construction, adoption, state,
// operations, execute/non-convergence, atomicity, dirty/checkpoint/reset and
// ownership. Exercises the public workspace only; it runs no file I/O.

#include "TestSupport.h"

#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "xfoil/FullInverseDesignWorkspace.h"
#include "xfoil/core/geometry/Naca.h"

namespace {

using xfoil::FullInverseDesignDefinition;
using xfoil::FullInverseDesignSetup;
using xfoil::FullInverseDesignWorkspace;
using xfoil::InverseOperatingSpecificationKind;
using xfoil::InverseTargetDistribution;
using xfoil::InverseTargetPoint;

xfoil::geometry::AirfoilGeometry makeNaca(int designation,
                                          std::size_t nside = 123) {
  const auto naca = xfoil::core::geometry::nacaAirfoil(designation, false,
                                                       nside);
  CHECK(naca.isOk());
  const auto& buffer = naca.value().buffer;
  std::vector<xfoil::Point2D> points;
  points.reserve(buffer.x.size());
  for (std::size_t i = 0; i < buffer.x.size(); ++i) {
    points.push_back(xfoil::Point2D{buffer.x[i], buffer.y[i]});
  }
  xfoil::geometry::AirfoilGeometry geometry;
  CHECK(geometry.assign(buffer.name, points).success());
  return geometry;
}

FullInverseDesignSetup makeSetup(int designation,
                                 std::size_t panelCount = 80) {
  FullInverseDesignSetup setup;
  setup.geometry = makeNaca(designation);
  setup.paneling.panelCount = panelCount;
  return setup;
}

// Builds a design definition that reuses the canonical current-Q distribution
// (which contains the required stagnation sign change) with two operating
// values. This keeps the test focused on the workspace contract rather than on
// inventing a physical target distribution.
FullInverseDesignDefinition makeDefinition(
    const InverseTargetDistribution& distribution) {
  FullInverseDesignDefinition definition;
  definition.designDistribution = distribution;
  definition.operatingKind = InverseOperatingSpecificationKind::alpha;
  definition.operatingValues = {0.0, 2.0};
  return definition;
}

}  // namespace

TEST(unit, FullInverseWorkspaceEmptyContracts) {
  FullInverseDesignWorkspace workspace;
  CHECK_FALSE(workspace.hasGeometry());
  CHECK_FALSE(workspace.isDirty());
  CHECK_FALSE(workspace.hasResult());
  CHECK(workspace.sourceGeometry().empty());
  CHECK(workspace.currentDistribution().points.empty());
  CHECK(workspace.designDefinition().operatingValues.empty());
  CHECK_FALSE(workspace.result().has_value());
  CHECK(workspace.diagnostics().status ==
        xfoil::InverseConvergenceStatus::notRun);
  CHECK(workspace.execute().isErr());
  CHECK(workspace.execute().error().code == "fullInverse.noGeometry");
}

TEST(unit, FullInverseWorkspaceAdoptInitializesState) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412, 80)).isOk());
  CHECK(workspace.hasGeometry());
  CHECK_FALSE(workspace.isDirty());
  CHECK_FALSE(workspace.hasResult());
  CHECK_EQ(workspace.panelingOptions().panelCount, std::size_t{80});
  CHECK_EQ(workspace.currentDistribution().points.size(), std::size_t{257});
  const FullInverseDesignDefinition definition = workspace.designDefinition();
  CHECK_EQ(definition.operatingValues.size(), std::size_t{1});
  CHECK(definition.operatingKind ==
        InverseOperatingSpecificationKind::alpha);
  CHECK_EQ(definition.operatingValues.front(), 0.0);
  CHECK_EQ(definition.designDistribution.points.size(), std::size_t{257});
  CHECK_EQ(workspace.targetSegment().firstIndex, std::size_t{0});
  CHECK_EQ(workspace.targetSegment().lastIndex, std::size_t{256});
  CHECK(workspace.diagnostics().status ==
        xfoil::InverseConvergenceStatus::notRun);
}

TEST(unit, FullInverseWorkspaceAdoptOwnsSource) {
  FullInverseDesignWorkspace workspace;
  {
    FullInverseDesignSetup setup = makeSetup(12);
    CHECK(workspace.adopt(setup).isOk());
    // Mutate the input after adoption; the workspace keeps its own copy.
    setup.geometry.setName("changed");
  }
  CHECK(workspace.hasGeometry());
  CHECK(workspace.sourceGeometry().pointCount() > 0);
  CHECK(std::string{workspace.sourceGeometry().name()} != std::string{"changed"});
}

TEST(unit, FullInverseWorkspaceInvalidAdoptionIsAtomic) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412, 80)).isOk());
  const std::size_t points = workspace.sourceGeometry().pointCount();
  const std::size_t panels = workspace.panelingOptions().panelCount;

  FullInverseDesignSetup invalid = makeSetup(12, 1);
  CHECK(workspace.adopt(invalid).isErr());
  CHECK(workspace.hasGeometry());
  CHECK_EQ(workspace.sourceGeometry().pointCount(), points);
  CHECK_EQ(workspace.panelingOptions().panelCount, panels);
}

TEST(unit, FullInverseWorkspaceSetDesignDefinition) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  CHECK_FALSE(workspace.isDirty());
  const FullInverseDesignDefinition definition =
      makeDefinition(workspace.currentDistribution());
  CHECK(workspace.setDesignDefinition(definition).isOk());
  const FullInverseDesignDefinition readBack = workspace.designDefinition();
  CHECK_EQ(readBack.operatingValues.size(), std::size_t{2});
  CHECK(readBack.operatingKind ==
        InverseOperatingSpecificationKind::alpha);
  CHECK(!readBack.designDistribution.points.empty());
  CHECK(workspace.isDirty());
  CHECK_FALSE(workspace.hasResult());
}

TEST(unit, FullInverseWorkspaceSetDesignDefinitionValidation) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  const FullInverseDesignDefinition baseline =
      makeDefinition(workspace.currentDistribution());
  const std::size_t initialValueCount =
      workspace.designDefinition().operatingValues.size();

  auto expectUnchanged = [&workspace, initialValueCount]() {
    CHECK_EQ(workspace.designDefinition().operatingValues.size(),
             initialValueCount);
  };

  FullInverseDesignDefinition tooMany = baseline;
  tooMany.operatingValues = {0.0, 1.0, 2.0, 3.0, 4.0, 5.0};
  CHECK(workspace.setDesignDefinition(tooMany).isErr());
  CHECK(workspace.setDesignDefinition(tooMany).error().code ==
        "fullInverse.invalidDefinition");
  expectUnchanged();

  FullInverseDesignDefinition none = baseline;
  none.operatingValues.clear();
  CHECK(workspace.setDesignDefinition(none).isErr());
  expectUnchanged();

  FullInverseDesignDefinition nonFinite = baseline;
  nonFinite.operatingValues = {0.0, std::numeric_limits<double>::quiet_NaN()};
  CHECK(workspace.setDesignDefinition(nonFinite).isErr());
  CHECK(workspace.setDesignDefinition(nonFinite).error().code ==
        "fullInverse.nonFiniteParameter");
  expectUnchanged();

  FullInverseDesignDefinition shortDistribution = baseline;
  shortDistribution.designDistribution.points = {InverseTargetPoint{0.0, 1.0}};
  CHECK(workspace.setDesignDefinition(shortDistribution).isErr());
  CHECK(workspace.setDesignDefinition(shortDistribution).error().code ==
        "fullInverse.invalidDistribution");
  expectUnchanged();

  FullInverseDesignDefinition outOfRange = baseline;
  outOfRange.designDistribution.points.front().normalizedArcLength = -0.1;
  CHECK(workspace.setDesignDefinition(outOfRange).isErr());
  expectUnchanged();

  FullInverseDesignDefinition unsorted = baseline;
  unsorted.designDistribution.points[1].normalizedArcLength = -0.5;
  CHECK(workspace.setDesignDefinition(unsorted).isErr());
  expectUnchanged();
}

TEST(unit, FullInverseWorkspaceQsetSymmetryAndTrailingEdge) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  CHECK(workspace.setDesignDefinition(
                 makeDefinition(workspace.currentDistribution()))
            .isOk());
  CHECK(workspace.resetDesignDistributionToCurrent().isOk());
  CHECK(workspace.setSymmetry(true).isOk());
  CHECK(workspace.setSymmetry(false).isOk());
  CHECK(workspace.setTrailingEdgeGap(0.0, 0.0025).isOk());
  CHECK(workspace.setTrailingEdgeAngle(10.0).isOk());
  CHECK(workspace.setTrailingEdgeGap(
                 std::numeric_limits<double>::quiet_NaN(), 0.0)
            .isErr());
  CHECK(workspace.setTrailingEdgeAngle(
                 std::numeric_limits<double>::quiet_NaN())
            .isErr());
}

TEST(unit, FullInverseWorkspaceSegmentSmoothFilterSlope) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  CHECK(workspace.setDesignDefinition(
                 makeDefinition(workspace.currentDistribution()))
            .isOk());
  CHECK(workspace.setTargetSegment(1, 5).isOk());
  CHECK_EQ(workspace.targetSegment().firstIndex, std::size_t{1});
  CHECK_EQ(workspace.targetSegment().lastIndex, std::size_t{5});
  CHECK(workspace.setTargetSegment(5, 5).isErr());
  CHECK(workspace.setTargetSegment(0, 1000).isErr());
  CHECK(workspace.smoothTargetSegment().isOk());
  CHECK(workspace.applyTargetFilter().isOk());
  CHECK(workspace.setSlopeMatching(false).isOk());
  CHECK(workspace.setSlopeMatching(true).isOk());
  CHECK(workspace.clearTargetSegment().isOk());
  CHECK_EQ(workspace.targetSegment().firstIndex, std::size_t{0});
  CHECK_EQ(workspace.targetSegment().lastIndex, std::size_t{256});
}

TEST(unit, FullInverseWorkspaceCoefficientSpectrum) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  const auto spectrum = workspace.coefficientSpectrum();
  CHECK(spectrum.isOk());
  CHECK(!spectrum.value().empty());
  CHECK_EQ(spectrum.value().front().mode, std::size_t{0});
}

TEST(unit, FullInverseWorkspaceExecuteOwnsResult) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  const std::size_t sourcePoints = workspace.sourceGeometry().pointCount();
  const auto before = workspace.currentDistribution().points;

  const auto executed = workspace.execute();
  CHECK(executed.isOk());
  CHECK(workspace.hasResult());
  CHECK(workspace.result().has_value());
  CHECK(executed.value().geometry.pointCount() > 1);
  CHECK_EQ(workspace.sourceGeometry().pointCount(), sourcePoints);
  CHECK(workspace.diagnostics().status ==
        executed.value().diagnostics.status);
  CHECK(executed.value().diagnostics.status ==
            xfoil::InverseConvergenceStatus::converged ||
        executed.value().diagnostics.status ==
            xfoil::InverseConvergenceStatus::notConverged);
  // The current distribution (input reference) is not the source geometry.
  CHECK_EQ(workspace.currentDistribution().points.size(), before.size());
  // A second execute is deterministic and returns a result again.
  CHECK(workspace.execute().isOk());
}

TEST(unit, FullInverseWorkspacePerturbAndExecute) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  const auto perturbed = workspace.perturbAndExecute(0, 1.0e-8, 0.0);
  CHECK(perturbed.isOk());
  CHECK(workspace.hasResult());
  CHECK(workspace.perturbAndExecute(100000, 0.0, 0.0).isErr());
  CHECK(workspace.perturbAndExecute(
                 0, std::numeric_limits<double>::quiet_NaN(), 0.0)
            .isErr());
}

TEST(unit, FullInverseWorkspaceDirtyCheckpointReset) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  const FullInverseDesignDefinition definition =
      makeDefinition(workspace.currentDistribution());
  CHECK_FALSE(workspace.isDirty());
  CHECK(workspace.setDesignDefinition(definition).isOk());
  CHECK(workspace.isDirty());
  CHECK(workspace.markClean().isOk());
  CHECK_FALSE(workspace.isDirty());

  CHECK(workspace.execute().isOk());
  CHECK(workspace.isDirty());
  CHECK(workspace.markClean().isOk());
  CHECK_FALSE(workspace.isDirty());

  CHECK(workspace.setDesignDefinition(definition).isOk());
  CHECK(workspace.isDirty());
  CHECK(workspace.resetToSource().isOk());
  CHECK_FALSE(workspace.isDirty());
  CHECK_FALSE(workspace.hasResult());
  CHECK_EQ(workspace.designDefinition().operatingValues.size(),
           std::size_t{1});
}

TEST(unit, FullInverseWorkspaceResultSurvivesDestruction) {
  std::optional<xfoil::FullInverseDesignResult> saved;
  {
    FullInverseDesignWorkspace workspace;
    CHECK(workspace.adopt(makeSetup(2412)).isOk());
    const auto executed = workspace.execute();
    CHECK(executed.isOk());
    saved = executed.value();
  }
  CHECK(saved.has_value());
  CHECK(saved->geometry.pointCount() > 1);
}

TEST(unit, FullInverseWorkspaceSessionsAreIndependent) {
  FullInverseDesignWorkspace first;
  FullInverseDesignWorkspace second;
  CHECK(first.adopt(makeSetup(2412)).isOk());
  CHECK(second.adopt(makeSetup(0012)).isOk());
  const std::size_t secondPanels = second.panelingOptions().panelCount;

  CHECK(first.setDesignDefinition(makeDefinition(first.currentDistribution()))
            .isOk());
  CHECK(second.panelingOptions().panelCount == secondPanels);
  CHECK_EQ(second.designDefinition().operatingValues.size(), std::size_t{1});
  CHECK(first.isDirty());
  CHECK_FALSE(second.isDirty());
}

// End: tests/unit/FullInverseDesignWorkspaceTests.cpp
