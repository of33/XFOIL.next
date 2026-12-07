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

// File: tests/unit/MixedInverseCpAdapterTests.cpp
// Mixed/QDES selected-region Cp adapter: region resolution, Cp snapshot,
// exact current Q outside the applied segment, atomic failure and stagnation
// rejection. Exercises the public workspace only; it runs no file I/O.

#include "TestSupport.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "xfoil/InverseCpConversion.h"
#include "xfoil/MixedInverseDesignWorkspace.h"
#include "xfoil/core/geometry/Naca.h"

namespace {

using xfoil::InverseCpConversionContext;
using xfoil::InverseCpPoint;
using xfoil::InverseCpRegion;
using xfoil::InverseCpSide;
using xfoil::InverseCpTarget;
using xfoil::InverseTargetDistribution;
using xfoil::MixedInverseDesignSetup;
using xfoil::MixedInverseDesignWorkspace;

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

MixedInverseDesignSetup makeSetup(int designation,
                                  std::size_t panelCount = 80,
                                  double alphaDegrees = 2.0) {
  MixedInverseDesignSetup setup;
  setup.geometry = makeNaca(designation);
  setup.paneling.panelCount = panelCount;
  setup.alphaDegrees = alphaDegrees;
  return setup;
}

InverseCpConversionContext makeContext(double mach) {
  InverseCpConversionContext context;
  context.machNumber = mach;
  return context;
}

void checkMonotoneSide(const std::vector<InverseCpPoint>& side) {
  CHECK(side.size() >= 2);
  for (std::size_t i = 1; i < side.size(); ++i) {
    CHECK(side[i].xOverChord > side[i - 1].xOverChord);
  }
  CHECK_NEAR(side.front().xOverChord, 0.0, 1.0e-12, 0.0);
  CHECK_NEAR(side.back().xOverChord, 1.0, 1.0e-12, 0.0);
}

InverseCpRegion upperRegion(double start, double end) {
  InverseCpRegion region;
  region.side = InverseCpSide::upper;
  region.startXOverChord = start;
  region.endXOverChord = end;
  return region;
}

}  // namespace

TEST(unit, MixedInverseCpEmptyContracts) {
  MixedInverseDesignWorkspace workspace;
  const InverseCpConversionContext context = makeContext(0.0);
  const InverseCpRegion region = upperRegion(0.3, 0.7);
  const InverseCpTarget target;

  CHECK_EQ(workspace.cpSnapshot(context).error().code,
           std::string("mixedInverse.noGeometry"));
  CHECK_EQ(workspace.cpRegionMapping(region).error().code,
           std::string("mixedInverse.noGeometry"));
  CHECK_EQ(workspace.setCpTargetRegion(target, region, context).error().code,
           std::string("mixedInverse.noGeometry"));
}

TEST(unit, MixedInverseCpRegionMappingRejectsInvalid) {
  MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(12)).isOk());

  CHECK_EQ(workspace.cpRegionMapping(upperRegion(-0.1, 0.5)).error().code,
           std::string("mixedInverse.invalidRegion"));
  CHECK_EQ(workspace.cpRegionMapping(upperRegion(0.3, 1.2)).error().code,
           std::string("mixedInverse.invalidRegion"));
  CHECK_EQ(workspace
               .cpRegionMapping(upperRegion(
                   std::numeric_limits<double>::quiet_NaN(), 0.5))
               .error()
               .code,
           std::string("mixedInverse.invalidRegion"));
  CHECK_EQ(
      workspace
          .cpRegionMapping(upperRegion(std::numeric_limits<double>::infinity(),
                                       0.5))
          .error()
          .code,
      std::string("mixedInverse.invalidRegion"));

  CHECK_EQ(workspace
               .cpRegionMapping(upperRegion(0.5, 0.5000001))
               .error()
               .code,
           std::string("mixedInverse.segmentTooShort"));

  const auto reversed = workspace.cpRegionMapping(upperRegion(0.7, 0.3));
  const auto canonical = workspace.cpRegionMapping(upperRegion(0.3, 0.7));
  CHECK(reversed.isOk());
  CHECK(canonical.isOk());
  CHECK_EQ(reversed.value().targetSegment.firstIndex,
           canonical.value().targetSegment.firstIndex);
  CHECK_EQ(reversed.value().targetSegment.lastIndex,
           canonical.value().targetSegment.lastIndex);
  CHECK_NEAR(reversed.value().resolvedStartXOverChord,
             canonical.value().resolvedStartXOverChord, 0.0, 0.0);
  CHECK_NEAR(reversed.value().resolvedEndXOverChord,
             canonical.value().resolvedEndXOverChord, 0.0, 0.0);
}

TEST(unit, MixedInverseCpSnapshotMatchesCurrentTarget) {
  MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(12)).isOk());
  const InverseCpConversionContext context = makeContext(0.0);

  const auto snapshot = workspace.cpSnapshot(context);
  CHECK(snapshot.isOk());
  if (!snapshot.isOk()) {
    return;
  }
  checkMonotoneSide(snapshot.value().current.upper);
  checkMonotoneSide(snapshot.value().current.lower);
  checkMonotoneSide(snapshot.value().target.upper);
  checkMonotoneSide(snapshot.value().target.lower);
  CHECK_FALSE(snapshot.value().targetSegment.has_value());

  CHECK_NEAR(snapshot.value().stagnation.stagnationPressureCoefficient, 1.0,
             1.0e-9, 0.0);
  CHECK(snapshot.value().stagnation.normalizedArcLength > 0.0);
  CHECK(snapshot.value().stagnation.normalizedArcLength < 1.0);

  // After adoption the target is the current distribution.
  const auto& current = snapshot.value().current;
  const auto& target = snapshot.value().target;
  CHECK_EQ(current.upper.size(), target.upper.size());
  CHECK_EQ(current.lower.size(), target.lower.size());
  double maximum = 0.0;
  for (std::size_t i = 0; i < current.upper.size(); ++i) {
    maximum = std::max(maximum,
                       std::abs(current.upper[i].xOverChord -
                                target.upper[i].xOverChord));
    maximum = std::max(maximum,
                       std::abs(current.upper[i].pressureCoefficient -
                                target.upper[i].pressureCoefficient));
  }
  for (std::size_t i = 0; i < current.lower.size(); ++i) {
    maximum = std::max(maximum,
                       std::abs(current.lower[i].xOverChord -
                                target.lower[i].xOverChord));
    maximum = std::max(maximum,
                       std::abs(current.lower[i].pressureCoefficient -
                                target.lower[i].pressureCoefficient));
  }
  // The target snapshot uses the faithful stagnation Q while the
  // current snapshot forces the stagnation Q to zero by contract.
  CHECK_NEAR(maximum, 0.0, 1.0e-5, 0.0);
}

TEST(unit, MixedInverseCpSetRegionKeepsOutsideExact) {
  MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(12)).isOk());
  const InverseCpConversionContext context = makeContext(0.0);

  const auto currentBefore = workspace.currentDistribution();
  const auto targetBefore = workspace.targetDistribution();
  const auto snapshot = workspace.cpSnapshot(context);
  CHECK(snapshot.isOk());
  if (!snapshot.isOk()) {
    return;
  }

  const InverseCpRegion region = upperRegion(0.3, 0.7);
  const auto mapping = workspace.cpRegionMapping(region);
  CHECK(mapping.isOk());
  if (!mapping.isOk()) {
    return;
  }
  const std::size_t first = mapping.value().targetSegment.firstIndex;
  const std::size_t last = mapping.value().targetSegment.lastIndex;
  CHECK(first < last);

  InverseCpTarget edited = snapshot.value().current;
  std::size_t editedCount = 0;
  for (InverseCpPoint& point : edited.upper) {
    if (point.xOverChord >= mapping.value().resolvedStartXOverChord &&
        point.xOverChord <= mapping.value().resolvedEndXOverChord) {
      point.pressureCoefficient += 0.1;
      ++editedCount;
    }
  }
  CHECK(editedCount >= 2);

  const auto applied = workspace.setCpTargetRegion(edited, region, context);
  CHECK(applied.isOk());
  if (!applied.isOk()) {
    return;
  }
  CHECK_EQ(applied.value().targetSegment.firstIndex, first);
  CHECK_EQ(applied.value().targetSegment.lastIndex, last);
  CHECK(workspace.targetSegment().has_value());
  CHECK_EQ(workspace.targetSegment()->firstIndex, first);
  CHECK_EQ(workspace.targetSegment()->lastIndex, last);
  CHECK(workspace.isDirty());
  CHECK_FALSE(workspace.hasResult());

  // The current QDES state is not invalidated by a target edit.
  const auto currentAfter = workspace.currentDistribution();
  CHECK_EQ(currentAfter.points.size(), currentBefore.points.size());
  double currentDifference = 0.0;
  for (std::size_t i = 0; i < currentAfter.points.size(); ++i) {
    currentDifference = std::max(
        currentDifference,
        std::abs(currentAfter.points[i].incompressibleVelocityRatio -
                 currentBefore.points[i].incompressibleVelocityRatio));
  }
  CHECK_NEAR(currentDifference, 0.0, 0.0, 0.0);

  // Outside the applied segment the target Q is the exact current Q.
  const auto targetAfter = workspace.targetDistribution();
  CHECK_EQ(targetAfter.points.size(), targetBefore.points.size());
  bool insideChanged = false;
  for (std::size_t i = 0; i < targetAfter.points.size(); ++i) {
    if (i < first || i > last) {
      CHECK_EQ(targetAfter.points[i].incompressibleVelocityRatio,
               currentBefore.points[i].incompressibleVelocityRatio);
    } else if (targetAfter.points[i].incompressibleVelocityRatio !=
               targetBefore.points[i].incompressibleVelocityRatio) {
      insideChanged = true;
    }
  }
  CHECK(insideChanged);

  // The refreshed snapshot echoes the applied segment and only differs inside
  // the region.
  const auto refreshed = workspace.cpSnapshot(context);
  CHECK(refreshed.isOk());
  if (!refreshed.isOk()) {
    return;
  }
  CHECK(refreshed.value().targetSegment.has_value());
  CHECK_EQ(refreshed.value().targetSegment->firstIndex, first);
  CHECK_EQ(refreshed.value().targetSegment->lastIndex, last);
  const auto& beforeTarget = snapshot.value().current;
  bool snapshotInsideChanged = false;
  for (std::size_t i = 0; i < beforeTarget.upper.size(); ++i) {
    const double difference =
        std::abs(refreshed.value().target.upper[i].pressureCoefficient -
                 beforeTarget.upper[i].pressureCoefficient);
    if (refreshed.value().target.upper[i].xOverChord >=
            mapping.value().resolvedStartXOverChord &&
        refreshed.value().target.upper[i].xOverChord <=
            mapping.value().resolvedEndXOverChord) {
      if (difference > 1.0e-12) {
        snapshotInsideChanged = true;
      }
    } else {
      CHECK_NEAR(difference, 0.0, 1.0e-12, 0.0);
    }
  }
  CHECK(snapshotInsideChanged);
}

TEST(unit, MixedInverseCpSetRegionIsAtomic) {
  MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(12)).isOk());
  const InverseCpConversionContext context = makeContext(0.0);
  const auto snapshot = workspace.cpSnapshot(context);
  CHECK(snapshot.isOk());
  if (!snapshot.isOk()) {
    return;
  }
  const auto targetBefore = workspace.targetDistribution();
  const bool dirtyBefore = workspace.isDirty();

  const InverseCpRegion region = upperRegion(0.3, 0.7);
  InverseCpTarget invalid = snapshot.value().current;
  invalid.lower.clear();

  const auto result = workspace.setCpTargetRegion(invalid, region, context);
  CHECK(result.isErr());
  CHECK_EQ(result.error().code, std::string("inverseCp.missingSide"));
  CHECK_FALSE(workspace.targetSegment().has_value());
  CHECK_EQ(workspace.isDirty(), dirtyBefore);
  const auto targetAfter = workspace.targetDistribution();
  CHECK_EQ(targetAfter.points.size(), targetBefore.points.size());
  for (std::size_t i = 0; i < targetAfter.points.size(); ++i) {
    CHECK_EQ(targetAfter.points[i].incompressibleVelocityRatio,
             targetBefore.points[i].incompressibleVelocityRatio);
  }
}
