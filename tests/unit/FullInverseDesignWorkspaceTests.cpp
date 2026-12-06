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

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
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

double maxDistributionDifference(const xfoil::InverseTargetDistribution& left,
                                  const xfoil::InverseTargetDistribution& right) {
  CHECK_EQ(left.points.size(), right.points.size());
  double maximum = 0.0;
  for (std::size_t i = 0; i < left.points.size(); ++i) {
    maximum = std::max(
        maximum,
        std::abs(left.points[i].incompressibleVelocityRatio -
                 right.points[i].incompressibleVelocityRatio));
  }
  return maximum;
}

double maxGeometryDifference(
    const xfoil::FullInverseDesignResult& left,
    const xfoil::FullInverseDesignResult& right) {
  const auto leftPoints = left.geometry.coordinates();
  const auto rightPoints = right.geometry.coordinates();
  CHECK_EQ(leftPoints.size(), rightPoints.size());
  double maximum = 0.0;
  for (std::size_t i = 0; i < leftPoints.size(); ++i) {
    maximum = std::max(maximum,
                       std::hypot(leftPoints[i].x - rightPoints[i].x,
                                  leftPoints[i].y - rightPoints[i].y));
  }
  return maximum;
}

double maxSpectrumDifference(
    const std::vector<xfoil::FullInverseCoefficientRow>& left,
    const std::vector<xfoil::FullInverseCoefficientRow>& right) {
  CHECK_EQ(left.size(), right.size());
  double maximum = 0.0;
  for (std::size_t i = 0; i < left.size(); ++i) {
    maximum = std::max({maximum, std::abs(left[i].cnReal - right[i].cnReal),
                        std::abs(left[i].cnImag - right[i].cnImag),
                        std::abs(left[i].piqReal - right[i].piqReal),
                        std::abs(left[i].piqImag - right[i].piqImag)});
  }
  return maximum;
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

TEST(unit, FullInverseWorkspaceOperatingValuesKeepCompiledShape) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  FullInverseDesignDefinition definition =
      makeDefinition(workspace.currentDistribution());
  definition.operatingValues = {2.0};
  CHECK(workspace.setDesignDefinition(definition).isOk());
  const auto alpha2 = workspace.execute();
  CHECK(alpha2.isOk());
  const auto spectrum2 = workspace.coefficientSpectrum();
  CHECK(spectrum2.isOk());
  const auto design2 = workspace.designDefinition();
  const auto derived2 = workspace.derivedOperatingDistributions();

  CHECK(workspace
            .setOperatingSpecification(
                xfoil::InverseOperatingSpecificationKind::alpha,
                std::vector<double>{6.0})
            .isOk());
  CHECK(workspace.hasResult());
  const auto spectrum6 = workspace.coefficientSpectrum();
  CHECK(spectrum6.isOk());
  const auto design6 = workspace.designDefinition();
  const auto derived6 = workspace.derivedOperatingDistributions();

  CHECK_EQ(maxGeometryDifference(alpha2.value(), workspace.result().value()),
           0.0);
  CHECK_EQ(maxSpectrumDifference(spectrum2.value(), spectrum6.value()), 0.0);
  CHECK_EQ(maxDistributionDifference(design2.designDistribution,
                                     design6.designDistribution),
           0.0);
  CHECK_EQ(design6.operatingValues.size(), std::size_t{1});
  CHECK_EQ(derived2.distributions.size(), std::size_t{1});
  CHECK_EQ(derived6.distributions.size(), std::size_t{1});
  CHECK(derived2.distributions.front().operatingValue == 2.0);
  CHECK(derived6.distributions.front().operatingValue == 6.0);
  CHECK(maxDistributionDifference(derived2.distributions.front().distribution,
                                  derived6.distributions.front().distribution) >
        0.1);
}

TEST(unit, FullInverseWorkspaceChangedDesignQRecompiles) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  FullInverseDesignDefinition definition =
      makeDefinition(workspace.currentDistribution());
  definition.operatingValues = {6.0};
  CHECK(workspace.setDesignDefinition(definition).isOk());
  const auto baseline = workspace.execute();
  CHECK(baseline.isOk());
  const auto baselineSpectrum = workspace.coefficientSpectrum();
  CHECK(baselineSpectrum.isOk());

  for (auto& point : definition.designDistribution.points) {
    point.incompressibleVelocityRatio *=
        (1.0 + 0.04 * std::sin(2.0 * std::numbers::pi *
                               point.normalizedArcLength));
  }
  CHECK(workspace.setDesignDefinition(definition).isOk());
  const auto readBack = workspace.designDefinition();
  CHECK_EQ(readBack.designDistribution.points.size(),
           definition.designDistribution.points.size());
  CHECK_EQ(maxDistributionDifference(readBack.designDistribution,
                                     definition.designDistribution),
           0.0);
  const auto changed = workspace.execute();
  CHECK(changed.isOk());
  const auto changedSpectrum = workspace.coefficientSpectrum();
  CHECK(changedSpectrum.isOk());
  CHECK(maxGeometryDifference(baseline.value(), changed.value()) > 0.001);
  CHECK(maxSpectrumDifference(baselineSpectrum.value(),
                              changedSpectrum.value()) > 1.0e-6);
}

TEST(unit, FullInverseWorkspaceDerivedOperatingDistributions) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  FullInverseDesignDefinition definition =
      makeDefinition(workspace.currentDistribution());
  definition.operatingKind = InverseOperatingSpecificationKind::liftCoefficient;
  definition.operatingValues = {0.2, 0.8};
  CHECK(workspace.setDesignDefinition(definition).isOk());
  const auto derived = workspace.derivedOperatingDistributions();
  CHECK(derived.kind == InverseOperatingSpecificationKind::liftCoefficient);
  CHECK_EQ(derived.distributions.size(), std::size_t{2});
  CHECK(derived.distributions[0].operatingValue == 0.2);
  CHECK(derived.distributions[1].operatingValue == 0.8);
  CHECK(maxDistributionDifference(derived.distributions[0].distribution,
                                  derived.distributions[1].distribution) >
        0.1);
  const auto design = workspace.designDefinition();
  CHECK_EQ(maxDistributionDifference(design.designDistribution,
                                     definition.designDistribution),
           0.0);
  CHECK(design.operatingKind ==
        InverseOperatingSpecificationKind::liftCoefficient);
  CHECK_EQ(design.operatingValues.size(), std::size_t{2});
}

TEST(unit, FullInverseWorkspaceInvalidDefinitionIsAtomicWithResult) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  FullInverseDesignDefinition definition =
      makeDefinition(workspace.currentDistribution());
  CHECK(workspace.setDesignDefinition(definition).isOk());
  CHECK(workspace.execute().isOk());
  CHECK(workspace.markClean().isOk());
  const auto designBefore = workspace.designDefinition();
  const auto derivedBefore = workspace.derivedOperatingDistributions();
  const auto spectrumBefore = workspace.coefficientSpectrum();
  const auto resultBefore = workspace.result();
  CHECK(resultBefore.has_value());
  CHECK_FALSE(workspace.isDirty());

  auto invalid = definition;
  for (auto& point : invalid.designDistribution.points) {
    point.incompressibleVelocityRatio = 1.0;
  }
  const auto failed = workspace.setDesignDefinition(invalid);
  CHECK(failed.isErr());
  CHECK(failed.error().code == "fullInverse.invalidDistribution");
  const auto designAfter = workspace.designDefinition();
  const auto derivedAfter = workspace.derivedOperatingDistributions();
  CHECK_EQ(maxDistributionDifference(designBefore.designDistribution,
                                     designAfter.designDistribution),
           0.0);
  CHECK_EQ(derivedBefore.distributions.size(), derivedAfter.distributions.size());
  for (std::size_t i = 0; i < derivedBefore.distributions.size(); ++i) {
    CHECK_EQ(maxDistributionDifference(
                 derivedBefore.distributions[i].distribution,
                 derivedAfter.distributions[i].distribution),
             0.0);
  }
  CHECK_EQ(maxSpectrumDifference(spectrumBefore.value(),
                                 workspace.coefficientSpectrum().value()),
           0.0);
  CHECK(workspace.hasResult());
  CHECK_EQ(maxGeometryDifference(resultBefore.value(),
                                 workspace.result().value()),
           0.0);
  CHECK_FALSE(workspace.isDirty());
}

TEST(unit, FullInverseWorkspaceInputStateAndEffectiveDistribution) {
  FullInverseDesignWorkspace empty;
  CHECK(empty.designInputState() ==
        xfoil::FullInverseDesignInputState::active);
  CHECK_FALSE(empty.effectiveOperatingDistribution().has_value());

  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  CHECK(workspace.designInputState() ==
        xfoil::FullInverseDesignInputState::active);
  const auto effective = workspace.effectiveOperatingDistribution();
  CHECK(effective.has_value());
  CHECK_EQ(effective->operatingValue, 0.0);
  CHECK(!effective->distribution.points.empty());
}

TEST(unit, FullInverseWorkspaceCnSpaceOperationsSupersedeDesignInput) {
  for (int operation = 0; operation < 3; ++operation) {
    FullInverseDesignWorkspace workspace;
    CHECK(workspace.adopt(makeSetup(2412)).isOk());
    FullInverseDesignDefinition definition =
        makeDefinition(workspace.currentDistribution());
    definition.operatingValues = {2.0};
    CHECK(workspace.setDesignDefinition(definition).isOk());
    const auto designBefore = workspace.designDefinition();
    const auto spectrumBefore = workspace.coefficientSpectrum();
    if (operation == 0) {
      CHECK(workspace.applyTargetFilter().isOk());
    } else if (operation == 1) {
      CHECK(workspace.setSymmetry(true).isOk());
    } else {
      CHECK(workspace.perturbAndExecute(0, 1.0e-8, 0.0).isOk());
    }
    CHECK(workspace.designInputState() ==
          xfoil::FullInverseDesignInputState::supersededByCompiledState);
    const auto designAfter = workspace.designDefinition();
    CHECK_EQ(maxDistributionDifference(designBefore.designDistribution,
                                       designAfter.designDistribution),
             0.0);
    const auto effective = workspace.effectiveOperatingDistribution();
    CHECK(effective.has_value());
    CHECK_EQ(effective->operatingValue, 2.0);
    CHECK(maxDistributionDifference(designAfter.designDistribution,
                                    effective->distribution) > 0.1);
    if (operation != 2) {
      CHECK_FALSE(workspace.hasResult());
    } else {
      CHECK(workspace.hasResult());
    }
    CHECK(workspace.coefficientSpectrum().isOk());
    CHECK(maxSpectrumDifference(spectrumBefore.value(),
                                workspace.coefficientSpectrum().value()) >
          0.0);
  }
}

TEST(unit, FullInverseWorkspaceOperatingOnlyPreservesCompiledState) {
  for (int operation = 0; operation < 3; ++operation) {
    FullInverseDesignWorkspace workspace;
    CHECK(workspace.adopt(makeSetup(2412)).isOk());
    FullInverseDesignDefinition definition =
        makeDefinition(workspace.currentDistribution());
    definition.operatingValues = {2.0};
    CHECK(workspace.setDesignDefinition(definition).isOk());
    if (operation == 0) {
      CHECK(workspace.applyTargetFilter().isOk());
    } else if (operation == 1) {
      CHECK(workspace.setSymmetry(true).isOk());
    } else {
      CHECK(workspace.perturbAndExecute(0, 1.0e-8, 0.0).isOk());
    }
    CHECK(workspace.execute().isOk());
    const auto designBefore = workspace.designDefinition();
    const auto spectrumBefore = workspace.coefficientSpectrum();
    const auto geometryBefore = workspace.result();
    const auto derivedBefore = workspace.derivedOperatingDistributions();
    CHECK(derivedBefore.distributions.front().operatingValue == 2.0);

    const std::vector<double> alpha6{6.0};
    CHECK(workspace
              .setOperatingSpecification(
                  xfoil::InverseOperatingSpecificationKind::alpha, alpha6)
              .isOk());
    CHECK(workspace.hasResult());
    CHECK(workspace.designInputState() ==
          xfoil::FullInverseDesignInputState::supersededByCompiledState);
    const auto designAfter = workspace.designDefinition();
    CHECK_EQ(maxDistributionDifference(designBefore.designDistribution,
                                       designAfter.designDistribution),
             0.0);
    CHECK_EQ(maxSpectrumDifference(spectrumBefore.value(),
                                   workspace.coefficientSpectrum().value()),
             0.0);
    CHECK_EQ(maxGeometryDifference(geometryBefore.value(),
                                   workspace.result().value()),
             0.0);
    const auto derivedAfter = workspace.derivedOperatingDistributions();
    CHECK_EQ(derivedAfter.distributions.size(), std::size_t{1});
    CHECK(derivedAfter.distributions.front().operatingValue == 6.0);
    CHECK(maxDistributionDifference(
              derivedBefore.distributions.front().distribution,
              derivedAfter.distributions.front().distribution) > 0.1);
    const auto effective = workspace.effectiveOperatingDistribution();
    CHECK(effective.has_value());
    CHECK_EQ(effective->operatingValue, 6.0);
    CHECK(workspace.isDirty());
  }
}

TEST(unit, FullInverseWorkspaceSupersededSetterDoesNotReactivate) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  FullInverseDesignDefinition definition =
      makeDefinition(workspace.currentDistribution());
  definition.operatingValues = {2.0};
  CHECK(workspace.setDesignDefinition(definition).isOk());
  CHECK(workspace.applyTargetFilter().isOk());
  CHECK(workspace.execute().isOk());
  const auto before = workspace.result();
  CHECK(workspace.setDesignDefinition(definition).isOk());
  CHECK(workspace.designInputState() ==
        xfoil::FullInverseDesignInputState::supersededByCompiledState);
  CHECK(workspace.hasResult());
  CHECK_EQ(maxGeometryDifference(before.value(), workspace.result().value()),
           0.0);
  FullInverseDesignDefinition alpha6 = definition;
  alpha6.operatingValues = {6.0};
  CHECK(workspace.setDesignDefinition(alpha6).isOk());
  CHECK(workspace.designInputState() ==
        xfoil::FullInverseDesignInputState::supersededByCompiledState);
  CHECK(workspace.hasResult());
}

TEST(unit, FullInverseWorkspaceUseEffectiveAsDesign) {
  for (const auto kind : {xfoil::InverseOperatingSpecificationKind::alpha,
                          xfoil::InverseOperatingSpecificationKind::liftCoefficient}) {
    FullInverseDesignWorkspace workspace;
    CHECK(workspace.adopt(makeSetup(2412)).isOk());
    FullInverseDesignDefinition definition =
        makeDefinition(workspace.currentDistribution());
    definition.operatingKind = kind;
    definition.operatingValues = {kind == xfoil::InverseOperatingSpecificationKind::alpha
                                      ? 2.0
                                      : 0.4};
    CHECK(workspace.setDesignDefinition(definition).isOk());
    CHECK(workspace.applyTargetFilter().isOk());
    CHECK(workspace.execute().isOk());
    const auto effective = workspace.effectiveOperatingDistribution();
    CHECK(effective.has_value());
    const auto spectrumBefore = workspace.coefficientSpectrum();
    CHECK(workspace.useEffectiveOperatingDistributionAsDesign().isOk());
    CHECK(workspace.designInputState() ==
          xfoil::FullInverseDesignInputState::active);
    CHECK_FALSE(workspace.hasResult());
    const auto design = workspace.designDefinition();
    CHECK_EQ(maxDistributionDifference(design.designDistribution,
                                       effective->distribution),
             0.0);
    CHECK(design.operatingKind == kind);
    CHECK_EQ(design.operatingValues.size(), std::size_t{1});
    CHECK(design.operatingValues.front() == effective->operatingValue);
    CHECK(workspace.execute().isOk());
    CHECK(maxSpectrumDifference(spectrumBefore.value(),
                                workspace.coefficientSpectrum().value()) <
          1.0e-2);
  }
}

TEST(unit, FullInverseWorkspaceQsetSmoothAndTrailingEdgeInputState) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  FullInverseDesignDefinition definition =
      makeDefinition(workspace.currentDistribution());
  CHECK(workspace.setDesignDefinition(definition).isOk());
  CHECK(workspace.designInputState() ==
        xfoil::FullInverseDesignInputState::active);
  CHECK(workspace.smoothTargetSegment().isOk());
  CHECK(workspace.designInputState() ==
        xfoil::FullInverseDesignInputState::active);
  CHECK(workspace.resetDesignDistributionToCurrent().isOk());
  CHECK(workspace.designInputState() ==
        xfoil::FullInverseDesignInputState::active);
  CHECK(workspace.setTrailingEdgeGap(0.0, 0.0).isOk());
  CHECK(workspace.designInputState() ==
        xfoil::FullInverseDesignInputState::active);
  CHECK(workspace.setTrailingEdgeAngle(10.0).isOk());
  CHECK(workspace.designInputState() ==
        xfoil::FullInverseDesignInputState::active);
  CHECK(workspace.applyTargetFilter().isOk());
  CHECK(workspace.designInputState() ==
        xfoil::FullInverseDesignInputState::supersededByCompiledState);
  const auto beforeTgap = workspace.designDefinition();
  CHECK(workspace.setTrailingEdgeGap(0.0, 0.0025).isOk());
  CHECK(workspace.designInputState() ==
        xfoil::FullInverseDesignInputState::supersededByCompiledState);
  CHECK_EQ(maxDistributionDifference(
               beforeTgap.designDistribution,
               workspace.designDefinition().designDistribution),
           0.0);
  CHECK(workspace.resetToSource().isOk());
  CHECK(workspace.designInputState() ==
        xfoil::FullInverseDesignInputState::active);
  CHECK(workspace.setOperatingSpecification(
                 xfoil::InverseOperatingSpecificationKind::alpha,
                 std::vector<double>{3.0})
            .isOk());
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

TEST(unit, FullInverseWorkspaceQsetStoresCurrentQAsDesign) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  FullInverseDesignDefinition definition =
      makeDefinition(workspace.currentDistribution());
  definition.operatingValues = {2.0};
  CHECK(workspace.setDesignDefinition(definition).isOk());
  CHECK(workspace.execute().isOk());
  CHECK(workspace.resetDesignDistributionToCurrent().isOk());
  const auto design = workspace.designDefinition();
  CHECK_EQ(maxDistributionDifference(design.designDistribution,
                                     workspace.currentDistribution()),
           0.0);
  CHECK_EQ(design.operatingValues.size(), std::size_t{1});
  CHECK(design.operatingKind ==
        InverseOperatingSpecificationKind::alpha);
  CHECK_FALSE(workspace.hasResult());
  CHECK(!workspace.derivedOperatingDistributions().distributions.empty());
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
  const auto beforeSmooth = workspace.designDefinition();
  CHECK(workspace.smoothTargetSegment().isOk());
  const auto afterSmooth = workspace.designDefinition();
  CHECK_EQ(afterSmooth.designDistribution.points.size(),
           beforeSmooth.designDistribution.points.size());
  CHECK(maxDistributionDifference(afterSmooth.designDistribution,
                                  beforeSmooth.designDistribution) > 0.0);
  CHECK(!workspace.derivedOperatingDistributions().distributions.empty());
  CHECK(workspace.applyTargetFilter().isOk());
  CHECK(!workspace.designDefinition().designDistribution.points.empty());
  CHECK(!workspace.derivedOperatingDistributions().distributions.empty());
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
  CHECK(!workspace.designDefinition().designDistribution.points.empty());
  CHECK(!workspace.derivedOperatingDistributions().distributions.empty());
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

  FullInverseDesignDefinition changed = definition;
  changed.operatingValues = {0.0, 3.0};
  CHECK(workspace.setDesignDefinition(changed).isOk());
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
