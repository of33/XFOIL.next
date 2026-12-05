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

// File: tests/core/InverseDesignDataHeaderProbe.cpp
// Header-independence compile probe: only the public inverse-design data
// header is included before the test support. No session, core or GUI header
// is needed.

#include "xfoil/InverseDesignData.h"

#include "TestSupport.h"

#include <cstddef>
#include <type_traits>

static_assert(std::is_copy_constructible_v<xfoil::InverseTargetPoint>);
static_assert(std::is_copy_assignable_v<xfoil::InverseTargetPoint>);
static_assert(std::is_copy_constructible_v<xfoil::InverseTargetDistribution>);
static_assert(std::is_copy_assignable_v<xfoil::InverseTargetDistribution>);
static_assert(std::is_copy_constructible_v<xfoil::FullInverseDesignDefinition>);
static_assert(std::is_copy_constructible_v<xfoil::InverseTargetSegment>);
static_assert(
    std::is_copy_constructible_v<xfoil::InverseDistributionSnapshot>);
static_assert(std::is_copy_constructible_v<xfoil::FullInverseDesignResult>);
static_assert(std::is_copy_constructible_v<xfoil::MixedInverseDesignResult>);
static_assert(std::is_move_constructible_v<xfoil::FullInverseDesignResult>);
static_assert(std::is_move_constructible_v<xfoil::MixedInverseDesignResult>);

TEST(unit, InverseDesignDataHeaderIsSelfSufficient) {
  xfoil::InverseTargetPoint point;
  CHECK_EQ(point.normalizedArcLength, 0.0);
  CHECK_EQ(point.incompressibleVelocityRatio, 0.0);

  xfoil::InverseTargetDistribution distribution;
  CHECK(distribution.points.empty());

  xfoil::FullInverseDesignDefinition definition;
  CHECK(definition.designDistribution.points.empty());
  CHECK(definition.operatingKind ==
        xfoil::InverseOperatingSpecificationKind::alpha);
  CHECK(definition.operatingValues.empty());

  xfoil::InverseTargetSegment segment;
  CHECK_EQ(segment.firstIndex, std::size_t{0});
  CHECK_EQ(segment.lastIndex, std::size_t{0});

  xfoil::InverseDistributionSnapshot snapshot;
  CHECK(snapshot.target.points.empty());
  CHECK(snapshot.current.points.empty());

  xfoil::FullInverseDesignResult fullResult;
  CHECK(fullResult.geometry.empty());
  CHECK_EQ(fullResult.diagnostics.iterations, std::size_t{0});
  CHECK_EQ(fullResult.diagnostics.maxCoefficientIncrement, 0.0);
  CHECK(fullResult.diagnostics.status ==
        xfoil::InverseConvergenceStatus::notRun);

  xfoil::MixedInverseDesignResult mixedResult;
  CHECK(mixedResult.geometry.empty());
  CHECK(mixedResult.diagnostics.status ==
        xfoil::InverseConvergenceStatus::notRun);

  CHECK_EQ(xfoil::maxFullInverseOperatingValues, std::size_t{5});
  CHECK_EQ(xfoil::maxMixedInversePanels, std::size_t{596});
}

// End: tests/core/InverseDesignDataHeaderProbe.cpp
