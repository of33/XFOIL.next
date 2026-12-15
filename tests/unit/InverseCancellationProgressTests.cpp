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

// File: tests/unit/InverseCancellationProgressTests.cpp
// Safe cancellation and iteration progress of the Full and Mixed inverse
// workspaces. Cancellation is triggered deterministically through the progress
// callback, never through timing.

#include "TestSupport.h"

#include <cmath>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "xfoil/FullInverseDesignWorkspace.h"
#include "xfoil/MixedInverseDesignWorkspace.h"
#include "xfoil/core/geometry/Naca.h"

namespace {

using xfoil::InverseDesignPhase;
using xfoil::InverseExecutionControl;
using xfoil::InverseIterationProgress;
using xfoil::InverseTargetDistribution;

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

xfoil::FullInverseDesignSetup makeFullSetup(int designation) {
  xfoil::FullInverseDesignSetup setup;
  setup.geometry = makeNaca(designation);
  setup.paneling.panelCount = 80;
  return setup;
}

xfoil::MixedInverseDesignSetup makeMixedSetup(int designation,
                                              double alpha = 2.0) {
  xfoil::MixedInverseDesignSetup setup;
  setup.geometry = makeNaca(designation);
  setup.paneling.panelCount = 80;
  setup.alphaDegrees = alpha;
  return setup;
}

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

bool sameDistribution(const InverseTargetDistribution& left,
                      const InverseTargetDistribution& right) {
  if (left.points.size() != right.points.size()) {
    return false;
  }
  for (std::size_t i = 0; i < left.points.size(); ++i) {
    if (left.points[i].normalizedArcLength !=
            right.points[i].normalizedArcLength ||
        left.points[i].incompressibleVelocityRatio !=
            right.points[i].incompressibleVelocityRatio) {
      return false;
    }
  }
  return true;
}

bool isCancellationError(const xfoil::Error& error) {
  return error.category == xfoil::ErrorCategory::cancelled &&
         error.code == "analysis.cancelled" &&
         error.context == "inverse";
}

bool isCallbackFailure(const xfoil::Error& error) {
  return error.category == xfoil::ErrorCategory::invalidArgument &&
         error.code == "progress.callbackFailure";
}

bool monotonicIterations(
    const std::vector<InverseIterationProgress>& events) {
  for (std::size_t i = 1; i < events.size(); ++i) {
    if (events[i].iteration <= events[i - 1].iteration) {
      return false;
    }
  }
  return true;
}

}  // namespace

// --- Full Inverse ---------------------------------------------------------

TEST(unit, FullInverseCancellationBeforeStart) {
  xfoil::FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeFullSetup(2412)).isOk());
  const auto definitionBefore = workspace.designDefinition();
  const bool dirtyBefore = workspace.isDirty();

  xfoil::CancellationToken token;
  token.requestCancellation();
  InverseExecutionControl control;
  control.cancellation = &token;
  int events = 0;
  control.progress = [&events](const InverseIterationProgress&) { ++events; };

  const auto executed = workspace.execute(control);
  CHECK(executed.isErr());
  CHECK(isCancellationError(executed.error()));
  CHECK_EQ(events, 0);
  CHECK_FALSE(workspace.hasResult());
  CHECK_EQ(workspace.isDirty(), dirtyBefore);
  CHECK_EQ(workspace.designDefinition().operatingValues.size(),
           definitionBefore.operatingValues.size());
  CHECK(sameDistribution(workspace.designDefinition().designDistribution,
                         definitionBefore.designDistribution));
}

TEST(unit, FullInverseCancellationAfterFirstIteration) {
  xfoil::FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeFullSetup(2412)).isOk());
  const auto distributionBefore = workspace.designDefinition().designDistribution;

  xfoil::CancellationToken token;
  InverseExecutionControl control;
  control.cancellation = &token;
  std::vector<InverseIterationProgress> events;
  control.progress = [&token, &events](const InverseIterationProgress& event) {
    events.push_back(event);
    if (event.iteration >= 1) {
      token.requestCancellation();
    }
  };

  const auto executed = workspace.execute(control);
  CHECK(executed.isErr());
  CHECK(isCancellationError(executed.error()));
  CHECK_EQ(events.size(), std::size_t{1});
  CHECK_FALSE(workspace.hasResult());
  CHECK(sameDistribution(workspace.designDefinition().designDistribution,
                         distributionBefore));

  // A normal execute after cancellation succeeds.
  CHECK(workspace.execute().isOk());
  CHECK(workspace.hasResult());
}

TEST(unit, FullInverseCancellationSeveralIterations) {
  xfoil::FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeFullSetup(2412)).isOk());
  xfoil::FullInverseDesignDefinition scaled = workspace.designDefinition();
  for (auto& point : scaled.designDistribution.points) {
    point.incompressibleVelocityRatio *= 1.10;
  }
  CHECK(workspace.setDesignDefinition(scaled).isOk());
  const auto distributionBefore = workspace.designDefinition().designDistribution;

  xfoil::CancellationToken token;
  InverseExecutionControl control;
  control.cancellation = &token;
  std::vector<InverseIterationProgress> events;
  control.progress = [&token, &events](const InverseIterationProgress& event) {
    events.push_back(event);
    if (event.iteration >= 2) {
      token.requestCancellation();
    }
  };

  const auto executed = workspace.execute(control);
  if (!executed.isErr()) {
    // The specific target converged before a second iteration; skip the
    // several-iteration assertion rather than fail on a data-dependent path.
    CHECK(workspace.hasResult());
    return;
  }
  CHECK(isCancellationError(executed.error()));
  CHECK(events.size() >= 2);
  CHECK_FALSE(workspace.hasResult());
  CHECK(sameDistribution(workspace.designDefinition().designDistribution,
                         distributionBefore));
}

TEST(unit, FullInverseProgressEvents) {
  xfoil::FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeFullSetup(2412)).isOk());
  std::vector<InverseIterationProgress> events;
  InverseExecutionControl control;
  control.progress = [&events](const InverseIterationProgress& event) {
    events.push_back(event);
  };

  const auto executed = workspace.execute(control);
  CHECK(executed.isOk());
  CHECK(!events.empty());
  CHECK(monotonicIterations(events));
  CHECK_EQ(events.front().iteration, std::size_t{1});
  CHECK(events.front().phase == InverseDesignPhase::fullInverseIteration);
  CHECK_FALSE(events.front().iterationLimit.has_value());
  for (const auto& event : events) {
    CHECK(event.phase == InverseDesignPhase::fullInverseIteration);
    CHECK(event.residual.has_value());
    CHECK(std::isfinite(event.residual.value()));
    CHECK(event.status == xfoil::InverseConvergenceStatus::converged ||
          event.status == xfoil::InverseConvergenceStatus::notConverged);
  }
  CHECK(events.back().status == executed.value().diagnostics.status);
  CHECK_EQ(events.size(), executed.value().diagnostics.iterations);
  CHECK_EQ(events.back().residual.value(),
           executed.value().diagnostics.maxCoefficientIncrement);
}

TEST(unit, FullInverseProgressCallbackThrows) {
  xfoil::FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeFullSetup(2412)).isOk());
  InverseExecutionControl control;
  control.progress = [](const InverseIterationProgress&) {
    throw std::runtime_error("progress failure");
  };
  const auto executed = workspace.execute(control);
  CHECK(executed.isErr());
  CHECK(isCallbackFailure(executed.error()));
  CHECK_FALSE(workspace.hasResult());

  // The workspace remains usable; no further callback is stored.
  CHECK(workspace.execute().isOk());
  CHECK(workspace.hasResult());
}

TEST(unit, FullInversePerturbCancellation) {
  xfoil::FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeFullSetup(2412)).isOk());
  const auto distributionBefore =
      workspace.designDefinition().designDistribution;

  xfoil::CancellationToken token;
  InverseExecutionControl control;
  control.cancellation = &token;
  std::vector<InverseIterationProgress> events;
  control.progress = [&token, &events](const InverseIterationProgress& event) {
    events.push_back(event);
    token.requestCancellation();
  };

  const auto perturbed = workspace.perturbAndExecute(0, 1.0e-8, 0.0, control);
  CHECK(perturbed.isErr());
  CHECK(isCancellationError(perturbed.error()));
  CHECK_FALSE(workspace.hasResult());
  CHECK(sameDistribution(workspace.designDefinition().designDistribution,
                         distributionBefore));

  // A normal PERT after cancellation succeeds.
  CHECK(workspace.perturbAndExecute(0, 1.0e-8, 0.0).isOk());
  CHECK(workspace.hasResult());
}

// --- Mixed Inverse --------------------------------------------------------

TEST(unit, MixedInverseCancellationBeforeStart) {
  xfoil::MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeMixedSetup(2412)).isOk());
  const auto segment =
      segmentAvoidingStagnation(workspace.currentDistribution());
  CHECK(segment.has_value());
  if (!segment.has_value()) {
    return;
  }
  CHECK(workspace.setTargetSegment(segment->first, segment->second).isOk());
  const auto workingBefore = workspace.workingGeometry();
  const auto targetBefore = workspace.targetDistribution();
  const bool dirtyBefore = workspace.isDirty();

  xfoil::CancellationToken token;
  token.requestCancellation();
  InverseExecutionControl control;
  control.cancellation = &token;
  int events = 0;
  control.progress = [&events](const InverseIterationProgress&) { ++events; };

  const auto executed = workspace.execute(20, control);
  CHECK(executed.isErr());
  CHECK(isCancellationError(executed.error()));
  CHECK_EQ(events, 0);
  CHECK_FALSE(workspace.hasResult());
  CHECK_FALSE(workspace.canRestore());
  CHECK(sameGeometry(workspace.workingGeometry(), workingBefore));
  CHECK(sameDistribution(workspace.targetDistribution(), targetBefore));
  CHECK_EQ(workspace.isDirty(), dirtyBefore);
}

TEST(unit, MixedInverseCancellationAfterFirstIteration) {
  xfoil::MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeMixedSetup(2412)).isOk());
  const auto segment =
      segmentAvoidingStagnation(workspace.currentDistribution());
  CHECK(segment.has_value());
  if (!segment.has_value()) {
    return;
  }
  CHECK(workspace.setTargetSegment(segment->first, segment->second).isOk());
  const auto workingBefore = workspace.workingGeometry();

  xfoil::CancellationToken token;
  InverseExecutionControl control;
  control.cancellation = &token;
  std::vector<InverseIterationProgress> events;
  control.progress = [&token, &events](const InverseIterationProgress& event) {
    events.push_back(event);
    if (event.iteration >= 1) {
      token.requestCancellation();
    }
  };

  const auto executed = workspace.execute(20, control);
  CHECK(executed.isErr());
  CHECK(isCancellationError(executed.error()));
  CHECK_EQ(events.size(), std::size_t{1});
  CHECK_FALSE(workspace.hasResult());
  CHECK_FALSE(workspace.canRestore());
  CHECK(sameGeometry(workspace.workingGeometry(), workingBefore));

  CHECK(workspace.execute(50).isOk());
  CHECK(workspace.hasResult());
  CHECK(workspace.canRestore());
}

TEST(unit, MixedInverseProgressEvents) {
  xfoil::MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeMixedSetup(2412)).isOk());
  const auto segment =
      segmentAvoidingStagnation(workspace.currentDistribution());
  CHECK(segment.has_value());
  if (!segment.has_value()) {
    return;
  }
  CHECK(workspace.setTargetSegment(segment->first, segment->second).isOk());
  std::vector<InverseIterationProgress> events;
  InverseExecutionControl control;
  control.progress = [&events](const InverseIterationProgress& event) {
    events.push_back(event);
  };

  const auto executed = workspace.execute(50, control);
  CHECK(executed.isOk());
  CHECK(!events.empty());
  CHECK(monotonicIterations(events));
  CHECK_EQ(events.front().iteration, std::size_t{1});
  for (const auto& event : events) {
    CHECK(event.phase == InverseDesignPhase::mixedInverseIteration);
    CHECK(event.iterationLimit.has_value());
    CHECK_EQ(event.iterationLimit.value(), std::size_t{50});
    CHECK_FALSE(event.residual.has_value());
  }
  CHECK(events.back().status == executed.value().diagnostics.status);
  CHECK_EQ(events.size(), executed.value().diagnostics.iterations);
  CHECK(executed.value().diagnostics.iterations > 0);
}

TEST(unit, MixedInverseZeroIterationDiagnostics) {
  xfoil::MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeMixedSetup(2412)).isOk());
  const auto segment =
      segmentAvoidingStagnation(workspace.currentDistribution());
  CHECK(segment.has_value());
  if (!segment.has_value()) {
    return;
  }
  CHECK(workspace.setTargetSegment(segment->first, segment->second).isOk());
  std::vector<InverseIterationProgress> events;
  InverseExecutionControl control;
  control.progress = [&events](const InverseIterationProgress& event) {
    events.push_back(event);
  };
  const auto executed = workspace.execute(0, control);
  CHECK(executed.isOk());
  CHECK(events.empty());
  CHECK_EQ(executed.value().diagnostics.iterations, std::size_t{0});
  CHECK(executed.value().diagnostics.status ==
        xfoil::InverseConvergenceStatus::notConverged);
}

TEST(unit, MixedInverseProgressCallbackThrows) {
  xfoil::MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeMixedSetup(2412)).isOk());
  const auto segment =
      segmentAvoidingStagnation(workspace.currentDistribution());
  CHECK(segment.has_value());
  if (!segment.has_value()) {
    return;
  }
  CHECK(workspace.setTargetSegment(segment->first, segment->second).isOk());
  const auto workingBefore = workspace.workingGeometry();
  InverseExecutionControl control;
  control.progress = [](const InverseIterationProgress&) {
    throw std::runtime_error("progress failure");
  };
  const auto executed = workspace.execute(20, control);
  CHECK(executed.isErr());
  CHECK(isCallbackFailure(executed.error()));
  CHECK_FALSE(workspace.hasResult());
  CHECK_FALSE(workspace.canRestore());
  CHECK(sameGeometry(workspace.workingGeometry(), workingBefore));

  CHECK(workspace.execute(50).isOk());
  CHECK(workspace.hasResult());
}

TEST(unit, MixedInverseCancellationPreservesExistingRestore) {
  xfoil::MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeMixedSetup(2412)).isOk());
  const auto segment =
      segmentAvoidingStagnation(workspace.currentDistribution());
  CHECK(segment.has_value());
  if (!segment.has_value()) {
    return;
  }
  CHECK(workspace.setTargetSegment(segment->first, segment->second).isOk());
  CHECK(workspace.execute(50).isOk());
  CHECK(workspace.hasResult());
  CHECK(workspace.canRestore());
  const auto resultBefore = workspace.result();
  const auto workingBefore = workspace.workingGeometry();

  xfoil::CancellationToken token;
  InverseExecutionControl control;
  control.cancellation = &token;
  control.progress = [&token](const InverseIterationProgress&) {
    token.requestCancellation();
  };
  const auto cancelled = workspace.execute(50, control);
  CHECK(cancelled.isErr());
  CHECK(isCancellationError(cancelled.error()));

  CHECK(workspace.hasResult());
  CHECK(workspace.canRestore());
  CHECK(workspace.result().has_value());
  CHECK_EQ(workspace.result()->geometry.pointCount(),
           resultBefore->geometry.pointCount());
  CHECK(sameGeometry(workspace.workingGeometry(), workingBefore));
}

TEST(unit, MixedInverseCancellationSeveralIterations) {
  xfoil::MixedInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeMixedSetup(2412)).isOk());
  const auto segment =
      segmentAvoidingStagnation(workspace.currentDistribution());
  CHECK(segment.has_value());
  if (!segment.has_value()) {
    return;
  }
  CHECK(workspace.setTargetSegment(segment->first, segment->second).isOk());
  const auto base = workspace.targetDistribution();
  CHECK(workspace
            .setTargetDistribution(
                scaledTarget(base, segment->first, segment->second, 1.10))
            .isOk());
  const auto targetBefore = workspace.targetDistribution();
  const auto workingBefore = workspace.workingGeometry();

  xfoil::CancellationToken token;
  InverseExecutionControl control;
  control.cancellation = &token;
  std::vector<InverseIterationProgress> events;
  control.progress = [&token, &events](const InverseIterationProgress& event) {
    events.push_back(event);
    if (event.iteration >= 2) {
      token.requestCancellation();
    }
  };
  const auto executed = workspace.execute(50, control);
  if (!executed.isErr()) {
    CHECK(workspace.hasResult());
    return;
  }
  CHECK(isCancellationError(executed.error()));
  CHECK(events.size() >= 2);
  CHECK_FALSE(workspace.hasResult());
  CHECK_FALSE(workspace.canRestore());
  CHECK(sameGeometry(workspace.workingGeometry(), workingBefore));
  CHECK(sameDistribution(workspace.targetDistribution(), targetBefore));
}

// End: tests/unit/InverseCancellationProgressTests.cpp
