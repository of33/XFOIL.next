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

// File: tests/unit/InverseDesignDataTests.cpp
// Value-semantic, ownership and capacity contracts of the public
// inverse-design data models. These tests exercise the public values only; no
// workspace, numeric inverse algorithm or session state is involved.

#include "TestSupport.h"

#include <cstddef>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "xfoil/InverseDesignData.h"
#include "xfoil/Types.h"
#include "xfoil/core/Limits.h"
#include "xfoil/core/inverse/MixedInverseKernels.h"

// The public capacity constants must mirror the canonical core limits even
// though the public header does not include the internal headers.
static_assert(xfoil::maxFullInverseOperatingValues ==
              xfoil::core::qspecDistributionCapacity);
static_assert(xfoil::maxMixedInversePanels ==
              static_cast<std::size_t>(xfoil::core::inverse::kMixedMaxN));
static_assert(static_cast<std::size_t>(xfoil::core::inverse::kMixedMaxN) + 5 ==
              xfoil::core::surfaceSystemCapacity);

namespace {

xfoil::InverseTargetDistribution makeDistribution(std::size_t count) {
  xfoil::InverseTargetDistribution distribution;
  distribution.points.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    const double s = count <= 1
                         ? 0.0
                         : static_cast<double>(i) /
                               static_cast<double>(count - 1);
    distribution.points.push_back(xfoil::InverseTargetPoint{s, 1.0 + s});
  }
  return distribution;
}

}  // namespace

TEST(unit, InverseDesignDataPublicCapacitiesMatchCore) {
  CHECK_EQ(xfoil::maxFullInverseOperatingValues, std::size_t{5});
  CHECK_EQ(xfoil::maxMixedInversePanels, std::size_t{596});
}

TEST(unit, InverseTargetDistributionIsOwningAndIndependent) {
  const xfoil::InverseTargetDistribution original = makeDistribution(4);
  CHECK_EQ(original.points.size(), std::size_t{4});
  CHECK_EQ(original.points.front().normalizedArcLength, 0.0);
  CHECK_EQ(original.points.back().normalizedArcLength, 1.0);

  xfoil::InverseTargetDistribution copy = original;
  CHECK_EQ(copy.points.size(), original.points.size());
  copy.points.front().incompressibleVelocityRatio = 42.0;
  copy.points.push_back(xfoil::InverseTargetPoint{0.5, 7.0});

  CHECK_EQ(original.points.size(), std::size_t{4});
  CHECK_EQ(original.points.front().incompressibleVelocityRatio, 1.0);
  CHECK_EQ(copy.points.size(), std::size_t{5});
}

TEST(unit, InverseTargetDistributionMoveTransfersOwnership) {
  xfoil::InverseTargetDistribution source = makeDistribution(3);
  xfoil::InverseTargetDistribution moved = std::move(source);
  CHECK_EQ(moved.points.size(), std::size_t{3});
  CHECK_EQ(moved.points.back().normalizedArcLength, 1.0);
}

TEST(unit, InverseTargetSegmentIsZeroBasedInclusive) {
  xfoil::InverseTargetSegment segment;
  segment.firstIndex = 40;
  segment.lastIndex = 60;
  CHECK(segment.firstIndex <= segment.lastIndex);
  CHECK_EQ(segment.firstIndex, std::size_t{40});
  CHECK_EQ(segment.lastIndex, std::size_t{60});
}

TEST(unit, FullInverseDesignDefinitionIsTyped) {
  xfoil::FullInverseDesignDefinition definition;
  definition.designDistribution = makeDistribution(3);
  definition.operatingKind =
      xfoil::InverseOperatingSpecificationKind::liftCoefficient;
  definition.operatingValues = {0.4, 0.8};

  CHECK_EQ(definition.designDistribution.points.size(), std::size_t{3});
  CHECK(definition.operatingKind ==
        xfoil::InverseOperatingSpecificationKind::liftCoefficient);
  CHECK_EQ(definition.operatingValues.size(), std::size_t{2});
  CHECK_EQ(definition.operatingValues.front(), 0.4);
}

TEST(unit, OperatingValuesHoldThePublicCapacityConceptually) {
  xfoil::FullInverseDesignDefinition definition;
  definition.designDistribution = makeDistribution(2);
  definition.operatingKind =
      xfoil::InverseOperatingSpecificationKind::alpha;
  definition.operatingValues.reserve(xfoil::maxFullInverseOperatingValues);
  for (std::size_t i = 0; i < xfoil::maxFullInverseOperatingValues; ++i) {
    definition.operatingValues.push_back(static_cast<double>(i));
  }
  CHECK_EQ(definition.operatingValues.size(),
           xfoil::maxFullInverseOperatingValues);
  CHECK_EQ(definition.operatingValues.front(), 0.0);
  CHECK_EQ(definition.operatingValues.back(), 4.0);
}

TEST(unit, InverseDistributionSnapshotIsOwning) {
  xfoil::InverseDistributionSnapshot snapshot;
  snapshot.target = makeDistribution(3);
  snapshot.current = makeDistribution(5);

  xfoil::InverseDistributionSnapshot copy = snapshot;
  copy.current.points.clear();

  CHECK_EQ(snapshot.target.points.size(), std::size_t{3});
  CHECK_EQ(snapshot.current.points.size(), std::size_t{5});
  CHECK(copy.current.points.empty());
}

TEST(unit, InverseDesignResultOwnsGeometryAfterSourceDestroyed) {
  std::vector<xfoil::Point2D> points = {
      {1.0, 0.0}, {0.5, 0.08}, {0.0, 0.0}, {0.5, -0.08}, {1.0, 0.0}};
  xfoil::geometry::AirfoilGeometry geometry;
  CHECK(geometry.assign("inverse", points).success());

  xfoil::FullInverseDesignResult result;
  result.geometry = geometry;
  result.diagnostics.iterations = 7;
  result.diagnostics.maxCoefficientIncrement = 4.2e-6;
  result.diagnostics.status = xfoil::InverseConvergenceStatus::converged;

  // Overwrite the source value; the result must keep its own copy.
  geometry = xfoil::geometry::AirfoilGeometry{};
  CHECK(geometry.empty());

  CHECK_EQ(result.geometry.pointCount(), std::size_t{5});
  CHECK_EQ(std::string{result.geometry.name()}, std::string{"inverse"});
  const std::span<const xfoil::Point2D> coordinates =
      result.geometry.coordinates();
  CHECK_EQ(coordinates.size(), std::size_t{5});
  CHECK_EQ(coordinates[1].y, 0.08);
}

TEST(unit, InverseDesignResultMayCarryNotConvergedStatus) {
  xfoil::MixedInverseDesignResult result;
  result.diagnostics.status = xfoil::InverseConvergenceStatus::notConverged;
  CHECK(result.diagnostics.status ==
        xfoil::InverseConvergenceStatus::notConverged);
  // A result value exists even when the run did not converge; it may carry an
  // empty geometry until a later workspace fills it.
  CHECK(result.geometry.empty());
}

TEST(unit, InverseDiagnosticsCarryModeSpecificFields) {
  xfoil::FullInverseDiagnostics full;
  full.iterations = 3;
  full.maxCoefficientIncrement = 1.5e-5;
  full.status = xfoil::InverseConvergenceStatus::converged;
  CHECK_EQ(full.iterations, std::size_t{3});
  CHECK_EQ(full.maxCoefficientIncrement, 1.5e-5);

  xfoil::MixedInverseDiagnostics mixed;
  CHECK_EQ(mixed.iterations, std::size_t{0});
  mixed.iterations = 4;
  mixed.status = xfoil::InverseConvergenceStatus::notRun;
  CHECK_EQ(mixed.iterations, std::size_t{4});
  CHECK(mixed.status == xfoil::InverseConvergenceStatus::notRun);
}

// End: tests/unit/InverseDesignDataTests.cpp
