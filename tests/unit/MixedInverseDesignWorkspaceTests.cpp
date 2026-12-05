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

// File: tests/unit/MixedInverseDesignWorkspaceTests.cpp
// Public Mixed Inverse design workspace: construction, adoption, state,
// operations, execute/non-convergence, restore, atomicity,
// dirty/checkpoint/reset and ownership. Exercises the public workspace only;
// it runs no file I/O.

#include "TestSupport.h"

#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "xfoil/MixedInverseDesignWorkspace.h"
#include "xfoil/core/geometry/Naca.h"

namespace {

using xfoil::InverseTargetDistribution;
using xfoil::InverseTargetPoint;
using xfoil::MixedInverseDesignSetup;
using xfoil::MixedInverseDesignWorkspace;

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

MixedInverseDesignSetup makeSetup(int designation, std::size_t panelCount = 80,
                                  double alphaDegrees = 2.0) {
  MixedInverseDesignSetup setup;
  setup.geometry = makeNaca(designation);
  setup.paneling.panelCount = panelCount;
  setup.alphaDegrees = alphaDegrees;
  return setup;
}

// First segment of at least 20 stations that contains no positive-to-negative
// Q transition (the canonical EXEC stagnation criterion).
std::optional<std::pair<std::size_t, std::size_t>> segmentAvoidingStagnation(
    const InverseTargetDistribution& distribution) {
  const std::size_t n = distribution.points.size();
  for (std::size_t first = 0; first + 1 < n; ++first) {
    std::size_t last = first;
    while (last + 1 < n) {
      const double a = distribution.points[last].incompressibleVelocityRatio;
      const double b = distribution.points[last + 1].incompressibleVelocityRatio;
      if (a >= 0.0 && b < 0.0) {
        break;
      }
      ++last;
      if (last - first >= 20) {
        return std::pair<std::size_t, std::size_t>{first, last};
      }
    }
  }
  return std::nullopt;
}

InverseTargetDistribution scaledTarget(
    const InverseTargetDistribution& source, std::size_t first,
    std::size_t last, double factor) {
  InverseTargetDistribution target = source;
  for (std::size_t i = first; i <= last && i < target.points.size(); ++i) {
    target.points[i].incompressibleVelocityRatio *= factor;
  }
  return target;
}

bool sameGeometry(const xfoil::geometry::AirfoilGeometry& left,
                  const xfoil::geometry::AirfoilGeometry& right) {
  if (left.pointCount() != right.pointCount()) {
    return false;
  }
  const auto a = left.coordinates();
  const auto b = right.coordinates();
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (a[i].x != b[i].x || a[i].y != b[i].y) {
      return false;
    }
  }
  return true;
}

}  // namespace

TEST(unit, MixedInverseWorkspaceEmptyContracts) {
  MixedInverseDesignWorkspace workspace;
  CHECK_FALSE(workspace.hasGeometry());
  CHECK_FALSE(workspace.isDirty());
  CHECK_FALSE(workspace.hasResult());
  CHECK_FALSE(workspace.canRestore());
  CHECK(workspace.sourceGeometry().empty());
  CHECK(workspace.workingGeometry().empty());
  CHECK(workspace.currentDistribution().points.empty());
  CHECK(workspace.targetDistribution().points.empty());
  CHECK_FALSE(workspace.targetSegment().has_value());
  CHECK(workspace.diagnostics().status ==
        xfoil::InverseConvergenceStatus::notRun);
  CHECK(workspace.execute(10).isErr());
  CHECK(workspace.execute(10).error().code == "mixedInverse.noGeometry");
}

TEST(unit, MixedInverseWorkspaceAdoptInitializesState) {
  MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412, 80, 2.0)).isOk());
  CHECK(workspace.hasGeometry());
  CHECK_FALSE(workspace.isDirty());
  CHECK_FALSE(workspace.hasResult());
  CHECK_FALSE(workspace.canRestore());
  CHECK_EQ(workspace.panelingOptions().panelCount, std::size_t{80});
  CHECK_EQ(workspace.alphaDegrees(), 2.0);
  const std::size_t girth = workspace.workingGeometry().pointCount();
  CHECK(girth >= 2);
  CHECK_EQ(workspace.currentDistribution().points.size(), girth);
  CHECK_EQ(workspace.targetDistribution().points.size(), girth);
  CHECK_FALSE(workspace.targetSegment().has_value());
  CHECK(workspace.diagnostics().status ==
        xfoil::InverseConvergenceStatus::notRun);
}

TEST(unit, MixedInverseWorkspaceAdoptOwnsSource) {
  MixedInverseDesignWorkspace workspace;
  {
    MixedInverseDesignSetup setup = makeSetup(12);
    CHECK(workspace.adopt(setup).isOk());
    setup.geometry.setName("changed");
  }
  CHECK(workspace.hasGeometry());
  CHECK(std::string{workspace.sourceGeometry().name()} != std::string{"changed"});
}

TEST(unit, MixedInverseWorkspaceInvalidAdoptionIsAtomic) {
  MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412, 80, 2.0)).isOk());
  const std::size_t points = workspace.sourceGeometry().pointCount();
  const std::size_t panels = workspace.panelingOptions().panelCount;
  CHECK_EQ(workspace.alphaDegrees(), 2.0);

  MixedInverseDesignSetup badPaneling = makeSetup(12, 1);
  CHECK(workspace.adopt(badPaneling).isErr());
  MixedInverseDesignSetup badAlpha = makeSetup(12, 80, 0.0);
  badAlpha.alphaDegrees = std::numeric_limits<double>::quiet_NaN();
  CHECK(workspace.adopt(badAlpha).isErr());

  CHECK(workspace.hasGeometry());
  CHECK_EQ(workspace.sourceGeometry().pointCount(), points);
  CHECK_EQ(workspace.panelingOptions().panelCount, panels);
  CHECK_EQ(workspace.alphaDegrees(), 2.0);
}

TEST(unit, MixedInverseWorkspaceExecuteRequiresSegment) {
  MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  const auto executed = workspace.execute(10);
  CHECK(executed.isErr());
  CHECK(executed.error().code == "mixedInverse.targetNotMarked");
  CHECK_FALSE(workspace.hasResult());
  CHECK_FALSE(workspace.canRestore());
}

TEST(unit, MixedInverseWorkspaceSetTargetDistribution) {
  MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  const InverseTargetDistribution original = workspace.targetDistribution();
  CHECK_FALSE(original.points.empty());

  InverseTargetDistribution edited = original;
  edited.points[original.points.size() / 2].incompressibleVelocityRatio += 0.01;
  CHECK(workspace.setTargetDistribution(edited).isOk());
  const InverseTargetDistribution readBack = workspace.targetDistribution();
  CHECK_EQ(readBack.points.size(), original.points.size());
  CHECK(readBack.points[original.points.size() / 2]
            .incompressibleVelocityRatio !=
        original.points[original.points.size() / 2]
            .incompressibleVelocityRatio);

  InverseTargetDistribution shortTarget = original;
  shortTarget.points.pop_back();
  CHECK(workspace.setTargetDistribution(shortTarget).isErr());
  CHECK(workspace.setTargetDistribution(shortTarget).error().code ==
        "mixedInverse.invalidTarget");

  InverseTargetDistribution wrongGrid = original;
  wrongGrid.points[1].normalizedArcLength += 0.01;
  CHECK(workspace.setTargetDistribution(wrongGrid).isErr());
  CHECK(workspace.setTargetDistribution(wrongGrid).error().code ==
        "mixedInverse.invalidTarget");

  InverseTargetDistribution nonFinite = original;
  nonFinite.points[2].incompressibleVelocityRatio =
      std::numeric_limits<double>::quiet_NaN();
  CHECK(workspace.setTargetDistribution(nonFinite).isErr());
  CHECK(workspace.setTargetDistribution(nonFinite).error().code ==
        "mixedInverse.nonFiniteParameter");
}

TEST(unit, MixedInverseWorkspaceQsetRestoresCurrentTarget) {
  MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  const std::size_t middle = workspace.targetDistribution().points.size() / 2;
  InverseTargetDistribution edited = workspace.targetDistribution();
  edited.points[middle].incompressibleVelocityRatio += 0.1;
  CHECK(workspace.setTargetDistribution(edited).isOk());
  CHECK(workspace.resetTargetToCurrentDistribution().isOk());

  const InverseTargetDistribution target = workspace.targetDistribution();
  const InverseTargetDistribution current = workspace.currentDistribution();
  CHECK_EQ(target.points.size(), current.points.size());
  for (std::size_t i = 0; i < target.points.size(); ++i) {
    CHECK_EQ(target.points[i].incompressibleVelocityRatio,
             current.points[i].incompressibleVelocityRatio);
  }
}

TEST(unit, MixedInverseWorkspaceSegment) {
  MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  const auto segment =
      segmentAvoidingStagnation(workspace.currentDistribution());
  CHECK(segment.has_value());
  if (!segment.has_value()) {
    return;
  }
  const std::size_t first = segment->first;
  const std::size_t last = segment->second;

  CHECK(workspace.setTargetSegment(first, last).isOk());
  CHECK(workspace.targetSegment().has_value());
  CHECK_EQ(workspace.targetSegment()->firstIndex, first);
  CHECK_EQ(workspace.targetSegment()->lastIndex, last);

  CHECK(workspace.setTargetSegment(last, last).isErr());
  CHECK(workspace.setTargetSegment(0, 100000).isErr());

  // A segment that contains a positive-to-negative transition is rejected.
  bool foundStagnation = false;
  const auto current = workspace.currentDistribution();
  for (std::size_t i = 0; i + 2 < current.points.size(); ++i) {
    if (current.points[i].incompressibleVelocityRatio >= 0.0 &&
        current.points[i + 1].incompressibleVelocityRatio < 0.0) {
      CHECK(workspace.setTargetSegment(i, i + 2).isErr());
      CHECK(workspace.setTargetSegment(i, i + 2).error().code ==
            "mixedInverse.stagnationInTarget");
      foundStagnation = true;
      break;
    }
  }
  CHECK(foundStagnation);

  CHECK(workspace.clearTargetSegment().isOk());
  CHECK_FALSE(workspace.targetSegment().has_value());
  CHECK(workspace.execute(10).isErr());
}

TEST(unit, MixedInverseWorkspaceSmoothSlopeCurvature) {
  MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  const auto segment =
      segmentAvoidingStagnation(workspace.currentDistribution());
  CHECK(segment.has_value());
  if (!segment.has_value()) {
    return;
  }
  CHECK(workspace.setTargetSegment(segment->first, segment->second).isOk());
  CHECK(workspace.smoothTargetSegment().isOk());
  CHECK(workspace.setSlopeMatching(false).isOk());
  CHECK(workspace.setSlopeMatching(true).isOk());
  CHECK(workspace.setEndpointCurvatureConstraint(true).isOk());
  CHECK(workspace.setEndpointCurvatureConstraint(false).isOk());
}

TEST(unit, MixedInverseWorkspaceExecuteConverged) {
  MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  const auto segment =
      segmentAvoidingStagnation(workspace.currentDistribution());
  CHECK(segment.has_value());
  if (!segment.has_value()) {
    return;
  }
  CHECK(workspace.setTargetSegment(segment->first, segment->second).isOk());
  const std::size_t sourcePoints = workspace.sourceGeometry().pointCount();

  const auto executed = workspace.execute(50);
  CHECK(executed.isOk());
  CHECK(workspace.hasResult());
  CHECK(workspace.result().has_value());
  CHECK(workspace.canRestore());
  CHECK(executed.value().geometry.pointCount() >= 2);
  CHECK_EQ(workspace.sourceGeometry().pointCount(), sourcePoints);
  CHECK(executed.value().diagnostics.status ==
        xfoil::InverseConvergenceStatus::converged);
  CHECK(workspace.diagnostics().status ==
        executed.value().diagnostics.status);
  CHECK_EQ(workspace.diagnostics().iterations,
           executed.value().diagnostics.iterations);
}

TEST(unit, MixedInverseWorkspaceExecuteNotConverged) {
  MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  const auto segment =
      segmentAvoidingStagnation(workspace.currentDistribution());
  CHECK(segment.has_value());
  if (!segment.has_value()) {
    return;
  }
  CHECK(workspace.setTargetSegment(segment->first, segment->second).isOk());
  const auto executed = workspace.execute(0);
  CHECK(executed.isOk());
  CHECK(workspace.hasResult());
  CHECK(workspace.canRestore());
  CHECK(executed.value().diagnostics.status ==
        xfoil::InverseConvergenceStatus::notConverged);
  CHECK(workspace.workingGeometry().pointCount() >= 2);
}

TEST(unit, MixedInverseWorkspaceRestore) {
  MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  const InverseTargetDistribution base = workspace.targetDistribution();
  const auto segment = segmentAvoidingStagnation(base);
  CHECK(segment.has_value());
  if (!segment.has_value()) {
    return;
  }
  CHECK(workspace.setTargetSegment(segment->first, segment->second).isOk());
  const InverseTargetDistribution edited =
      scaledTarget(base, segment->first, segment->second, 1.05);
  CHECK(workspace.setTargetDistribution(edited).isOk());
  const InverseTargetDistribution targetBefore = workspace.targetDistribution();
  const xfoil::geometry::AirfoilGeometry workingBefore =
      workspace.workingGeometry();

  const auto executed = workspace.execute(50);
  CHECK(executed.isOk());
  CHECK(workspace.canRestore());
  CHECK_FALSE(sameGeometry(workspace.workingGeometry(), workingBefore));

  CHECK(workspace.restoreBeforeLastExecute().isOk());
  CHECK(sameGeometry(workspace.workingGeometry(), workingBefore));
  CHECK_FALSE(workspace.canRestore());
  CHECK_FALSE(workspace.hasResult());
  CHECK(workspace.diagnostics().status ==
        xfoil::InverseConvergenceStatus::notRun);
  CHECK(workspace.targetSegment().has_value());
  const InverseTargetDistribution targetAfter = workspace.targetDistribution();
  CHECK_EQ(targetAfter.points.size(), targetBefore.points.size());
  for (std::size_t i = 0; i < targetAfter.points.size(); ++i) {
    CHECK_EQ(targetAfter.points[i].incompressibleVelocityRatio,
             targetBefore.points[i].incompressibleVelocityRatio);
  }

  CHECK(workspace.restoreBeforeLastExecute().isErr());
  CHECK(workspace.restoreBeforeLastExecute().error().code ==
        "mixedInverse.noRestorePoint");
}

TEST(unit, MixedInverseWorkspaceRepeatedExecuteReplacesRestore) {
  MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  const auto segment =
      segmentAvoidingStagnation(workspace.currentDistribution());
  CHECK(segment.has_value());
  if (!segment.has_value()) {
    return;
  }
  CHECK(workspace.setTargetSegment(segment->first, segment->second).isOk());
  CHECK(workspace.execute(50).isOk());
  const xfoil::geometry::AirfoilGeometry firstResult =
      workspace.workingGeometry();
  CHECK(workspace.execute(50).isOk());
  CHECK(workspace.canRestore());
  CHECK(workspace.restoreBeforeLastExecute().isOk());
  CHECK(sameGeometry(workspace.workingGeometry(), firstResult));
}

TEST(unit, MixedInverseWorkspaceDirtyCheckpointReset) {
  MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  CHECK_FALSE(workspace.isDirty());

  const auto segment =
      segmentAvoidingStagnation(workspace.currentDistribution());
  CHECK(segment.has_value());
  if (!segment.has_value()) {
    return;
  }
  CHECK(workspace.setTargetSegment(segment->first, segment->second).isOk());
  CHECK(workspace.isDirty());
  CHECK(workspace.markClean().isOk());
  CHECK_FALSE(workspace.isDirty());

  CHECK(workspace.execute(50).isOk());
  CHECK(workspace.isDirty());
  CHECK(workspace.markClean().isOk());
  CHECK_FALSE(workspace.isDirty());

  CHECK(workspace.restoreBeforeLastExecute().isOk());
  CHECK(workspace.isDirty());

  CHECK(workspace.resetToSource().isOk());
  CHECK_FALSE(workspace.isDirty());
  CHECK_FALSE(workspace.hasResult());
  CHECK_FALSE(workspace.canRestore());
  CHECK_FALSE(workspace.targetSegment().has_value());
}

TEST(unit, MixedInverseWorkspaceResultSurvivesDestruction) {
  std::optional<xfoil::MixedInverseDesignResult> saved;
  {
    MixedInverseDesignWorkspace workspace;
    CHECK(workspace.adopt(makeSetup(2412)).isOk());
    const auto segment =
        segmentAvoidingStagnation(workspace.currentDistribution());
    CHECK(segment.has_value());
    if (!segment.has_value()) {
      return;
    }
    CHECK(workspace.setTargetSegment(segment->first, segment->second).isOk());
    const auto executed = workspace.execute(50);
    CHECK(executed.isOk());
    saved = executed.value();
  }
  CHECK(saved.has_value());
  CHECK(saved->geometry.pointCount() >= 2);
}

TEST(unit, MixedInverseWorkspaceSessionsAreIndependent) {
  MixedInverseDesignWorkspace first;
  MixedInverseDesignWorkspace second;
  CHECK(first.adopt(makeSetup(2412)).isOk());
  CHECK(second.adopt(makeSetup(0012)).isOk());
  const std::size_t secondPanels = second.panelingOptions().panelCount;

  const auto segment =
      segmentAvoidingStagnation(first.currentDistribution());
  CHECK(segment.has_value());
  if (!segment.has_value()) {
    return;
  }
  CHECK(first.setTargetSegment(segment->first, segment->second).isOk());
  CHECK(second.panelingOptions().panelCount == secondPanels);
  CHECK_FALSE(second.targetSegment().has_value());
  CHECK_FALSE(second.isDirty());
  CHECK(first.isDirty());
}

// End: tests/unit/MixedInverseDesignWorkspaceTests.cpp
