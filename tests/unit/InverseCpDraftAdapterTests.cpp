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

// File: tests/unit/InverseCpDraftAdapterTests.cpp
// Focused chaining tests: full-profile draft -> setCpDesignTarget and
// selected-region ΔCp draft -> setCpTargetRegion. No GUI and no execute.

#include "TestSupport.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#include "xfoil/FullInverseDesignWorkspace.h"
#include "xfoil/InverseCpDraft.h"
#include "xfoil/MixedInverseDesignWorkspace.h"
#include "xfoil/core/geometry/Naca.h"

namespace {

using xfoil::FullInverseDesignSetup;
using xfoil::FullInverseDesignWorkspace;
using xfoil::FullProfileInverseCpDraft;
using xfoil::InverseCpConversionContext;
using xfoil::InverseCpDeltaPoint;
using xfoil::InverseCpPoint;
using xfoil::InverseCpRegion;
using xfoil::InverseCpSide;
using xfoil::MixedInverseDesignSetup;
using xfoil::MixedInverseDesignWorkspace;
using xfoil::SelectedRegionInverseCpDraft;

xfoil::geometry::AirfoilGeometry makeNaca(int designation,
                                          std::size_t nside = 123) {
  const auto naca =
      xfoil::core::geometry::nacaAirfoil(designation, false, nside);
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

FullInverseDesignSetup makeFullSetup(int designation) {
  FullInverseDesignSetup setup;
  setup.geometry = makeNaca(designation);
  setup.paneling.panelCount = 80;
  return setup;
}

MixedInverseDesignSetup makeMixedSetup(int designation) {
  MixedInverseDesignSetup setup;
  setup.geometry = makeNaca(designation);
  setup.paneling.panelCount = 80;
  setup.alphaDegrees = 2.0;
  return setup;
}

InverseCpConversionContext makeContext(double mach) {
  InverseCpConversionContext context;
  context.machNumber = mach;
  return context;
}

std::vector<xfoil::InverseCpPoint> draftCurve(
    const std::vector<xfoil::InverseCpPoint>& side, double firstCp) {
  std::vector<xfoil::InverseCpPoint> result;
  result.push_back(xfoil::InverseCpPoint{0.0, firstCp});
  for (const xfoil::InverseCpPoint& point : side) {
    if (point.xOverChord >= xfoil::inverseCpDraftMinimumSpacing &&
        point.xOverChord <= 1.0 - xfoil::inverseCpDraftMinimumSpacing) {
      result.push_back(point);
    }
  }
  result.push_back(
      xfoil::InverseCpPoint{1.0, side.back().pressureCoefficient});
  return result;
}

std::vector<double> upperGrid(const xfoil::InverseCpTarget& target) {
  std::vector<double> grid;
  grid.reserve(target.upper.size());
  for (const InverseCpPoint& point : target.upper) {
    grid.push_back(point.xOverChord);
  }
  return grid;
}

std::vector<double> lowerGrid(const xfoil::InverseCpTarget& target) {
  std::vector<double> grid;
  grid.reserve(target.lower.size());
  for (const InverseCpPoint& point : target.lower) {
    grid.push_back(point.xOverChord);
  }
  return grid;
}

}  // namespace

TEST(unit, InverseCpDraftChainsToFullInverse) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeFullSetup(12)).isOk());
  const InverseCpConversionContext context = makeContext(0.0);
  const auto snapshot = workspace.cpSnapshot(context);
  CHECK(snapshot.isOk());
  if (!snapshot.isOk()) {
    return;
  }
  const xfoil::FullInverseDesignDefinition before = workspace.designDefinition();

  const double cpStagnation =
      snapshot.value().stagnation.stagnationPressureCoefficient;
  const bool stagnationUpper =
      snapshot.value().stagnation.side == xfoil::InverseCpSide::upper;
  FullProfileInverseCpDraft draft;
  draft.upper.controlPoints = draftCurve(
      snapshot.value().current.upper,
      stagnationUpper ? cpStagnation
                      : snapshot.value().current.upper.front()
                            .pressureCoefficient);
  draft.lower.controlPoints = draftCurve(
      snapshot.value().current.lower,
      stagnationUpper ? snapshot.value().current.lower.front()
                            .pressureCoefficient
                      : cpStagnation);
  std::vector<double> upper;
  upper.reserve(draft.upper.controlPoints.size());
  for (const xfoil::InverseCpPoint& point : draft.upper.controlPoints) {
    upper.push_back(point.xOverChord);
  }
  std::vector<double> lower;
  lower.reserve(draft.lower.controlPoints.size());
  for (const xfoil::InverseCpPoint& point : draft.lower.controlPoints) {
    lower.push_back(point.xOverChord);
  }

  const auto evaluated =
      xfoil::evaluateFullProfileCpDraft(draft, upper, lower);
  CHECK(evaluated.isOk());
  if (!evaluated.isOk()) {
    return;
  }

  const auto applied =
      workspace.setCpDesignTarget(evaluated.value(), context);
  CHECK(applied.isOk());
  CHECK(workspace.designInputState() ==
        xfoil::FullInverseDesignInputState::active);
  CHECK_FALSE(workspace.hasResult());

  const xfoil::FullInverseDesignDefinition after = workspace.designDefinition();
  CHECK(after.operatingKind == before.operatingKind);
  CHECK_EQ(after.operatingValues.size(), before.operatingValues.size());
  for (std::size_t index = 0;
       index < after.operatingValues.size() &&
       index < before.operatingValues.size();
       ++index) {
    CHECK_EQ(after.operatingValues[index], before.operatingValues[index]);
  }
}

TEST(unit, InverseCpDraftChainsToMixedInverse) {
  MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeMixedSetup(12)).isOk());
  const InverseCpConversionContext context = makeContext(0.0);
  const auto snapshot = workspace.cpSnapshot(context);
  CHECK(snapshot.isOk());
  if (!snapshot.isOk()) {
    return;
  }
  const auto currentBefore = workspace.currentDistribution();

  SelectedRegionInverseCpDraft draft;
  draft.side = InverseCpSide::upper;
  draft.startXOverChord = 0.3;
  draft.endXOverChord = 0.7;
  draft.controlPoints = {InverseCpDeltaPoint{0.3, 0.0},
                         InverseCpDeltaPoint{0.5, 0.2},
                         InverseCpDeltaPoint{0.7, 0.0}};
  const std::vector<double> upper = upperGrid(snapshot.value().current);
  const std::vector<double> lower = lowerGrid(snapshot.value().current);

  const auto evaluated = xfoil::applySelectedRegionCpDraft(
      snapshot.value().current, draft, upper, lower);
  CHECK(evaluated.isOk());
  if (!evaluated.isOk()) {
    return;
  }

  InverseCpRegion region;
  region.side = InverseCpSide::upper;
  region.startXOverChord = 0.3;
  region.endXOverChord = 0.7;
  const auto mapping = workspace.cpRegionMapping(region);
  CHECK(mapping.isOk());
  if (!mapping.isOk()) {
    return;
  }

  const auto applied =
      workspace.setCpTargetRegion(evaluated.value(), region, context);
  CHECK(applied.isOk());
  if (!applied.isOk()) {
    return;
  }
  CHECK(workspace.targetSegment().has_value());
  CHECK_EQ(workspace.targetSegment()->firstIndex,
           mapping.value().targetSegment.firstIndex);
  CHECK_EQ(workspace.targetSegment()->lastIndex,
           mapping.value().targetSegment.lastIndex);
  CHECK_FALSE(workspace.hasResult());

  const auto currentAfter = workspace.currentDistribution();
  CHECK_EQ(currentAfter.points.size(), currentBefore.points.size());
  double currentDifference = 0.0;
  for (std::size_t index = 0; index < currentAfter.points.size(); ++index) {
    currentDifference = std::max(
        currentDifference,
        std::abs(currentAfter.points[index].incompressibleVelocityRatio -
                 currentBefore.points[index].incompressibleVelocityRatio));
  }
  CHECK_NEAR(currentDifference, 0.0, 0.0, 0.0);

  const auto targetAfter = workspace.targetDistribution();
  const std::size_t first = mapping.value().targetSegment.firstIndex;
  const std::size_t last = mapping.value().targetSegment.lastIndex;
  bool insideChanged = false;
  for (std::size_t index = 0; index < targetAfter.points.size(); ++index) {
    if (index < first || index > last) {
      CHECK_EQ(targetAfter.points[index].incompressibleVelocityRatio,
               currentBefore.points[index].incompressibleVelocityRatio);
    } else if (targetAfter.points[index].incompressibleVelocityRatio !=
               currentBefore.points[index].incompressibleVelocityRatio) {
      insideChanged = true;
    }
  }
  CHECK(insideChanged);
}

// End: tests/unit/InverseCpDraftAdapterTests.cpp
