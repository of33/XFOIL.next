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

// File: tests/unit/FullInverseCpAdapterTests.cpp
// Public contract tests for the full-profile Cp adapter of the Full Inverse
// (MDES) workspace, plus white-box checks of the canonical MDES Cp sampling
// grid.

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
#include "xfoil/InverseCpConversion.h"
#include "xfoil/core/geometry/Naca.h"
#include "xfoil/session/InverseCpSampling.h"
#include "xfoil/session/SessionOps.h"
#include "xfoil/session/SessionState.h"

namespace {

using xfoil::FullInverseCpSnapshot;
using xfoil::FullInverseDesignDefinition;
using xfoil::FullInverseDesignSetup;
using xfoil::FullInverseDesignWorkspace;
using xfoil::InverseCpConversionContext;
using xfoil::InverseCpPoint;
using xfoil::InverseCpSide;
using xfoil::InverseCpTarget;
using xfoil::InverseOperatingSpecificationKind;
using xfoil::InverseQSign;
using xfoil::InverseTargetDistribution;

constexpr double kPi = std::numbers::pi_v<double>;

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

FullInverseDesignSetup makeSetup(int designation,
                                 std::size_t panelCount = 80) {
  FullInverseDesignSetup setup;
  setup.geometry = makeNaca(designation);
  setup.paneling.panelCount = panelCount;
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

double maxGeometryDifference(
    const xfoil::geometry::AirfoilGeometry& left,
    const xfoil::geometry::AirfoilGeometry& right) {
  const auto a = left.coordinates();
  const auto b = right.coordinates();
  CHECK_EQ(a.size(), b.size());
  double maximum = 0.0;
  for (std::size_t i = 0; i < a.size(); ++i) {
    maximum = std::max(maximum,
                       std::hypot(a[i].x - b[i].x, a[i].y - b[i].y));
  }
  return maximum;
}

FullInverseDesignDefinition makeDefinition(
    const InverseTargetDistribution& distribution) {
  FullInverseDesignDefinition definition;
  definition.designDistribution = distribution;
  definition.operatingKind = InverseOperatingSpecificationKind::alpha;
  definition.operatingValues = {0.0, 2.0};
  return definition;
}

void setupAbcopyAirfoil(xfoil::session::SessionComposition& session,
                        int designation) {
  const auto naca =
      xfoil::core::geometry::nacaAirfoil(designation, false, 123);
  CHECK(naca.isOk());
  const auto set =
      xfoil::session::setBufferGeometry(session, naca.value().buffer);
  CHECK(set.success());
  const auto copy = xfoil::session::copyBufferToCurrent(session);
  CHECK(copy.ok);
  CHECK(session.paneling.panelingValid);
}

}  // namespace

TEST(unit, FullInverseCpSnapshotNaca0012) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(12)).isOk());
  const FullInverseDesignDefinition before = workspace.designDefinition();
  const bool dirtyBefore = workspace.isDirty();
  const auto spectrumBefore = workspace.coefficientSpectrum();
  CHECK(spectrumBefore.isOk());

  const auto snapshot = workspace.cpSnapshot(makeContext(0.0));
  CHECK(snapshot.isOk());
  if (snapshot.isErr()) {
    return;
  }
  const FullInverseCpSnapshot& value = snapshot.value();
  CHECK(value.designInputState ==
        xfoil::FullInverseDesignInputState::active);
  CHECK(value.current.upper.size() >= 2);
  CHECK(value.current.lower.size() >= 2);
  CHECK(value.effectiveTarget.upper.size() >= 2);
  CHECK(value.effectiveTarget.lower.size() >= 2);
  checkMonotoneSide(value.current.upper);
  checkMonotoneSide(value.current.lower);
  checkMonotoneSide(value.effectiveTarget.upper);
  checkMonotoneSide(value.effectiveTarget.lower);
  CHECK_EQ(value.current.upper.front().xOverChord, 0.0);
  CHECK_EQ(value.current.lower.front().xOverChord, 0.0);
  CHECK_EQ(value.current.upper.back().xOverChord, 1.0);
  CHECK_EQ(value.current.lower.back().xOverChord, 1.0);
  CHECK_NEAR(value.stagnation.stagnationPressureCoefficient, 1.0, 1.0e-9,
             1.0e-9);
  CHECK(value.stagnation.normalizedArcLength > 0.0);
  CHECK(value.stagnation.normalizedArcLength < 1.0);
  CHECK(value.stagnation.xOverChord >= 0.0);
  CHECK(value.stagnation.xOverChord <= 1.0);

  // Read-only: no dirty, result, design or CN change.
  CHECK_EQ(workspace.isDirty(), dirtyBefore);
  CHECK_FALSE(workspace.hasResult());
  const FullInverseDesignDefinition after = workspace.designDefinition();
  CHECK_EQ(after.designDistribution.points.size(),
           before.designDistribution.points.size());
  CHECK_EQ(after.operatingValues.size(), before.operatingValues.size());
  const auto spectrumAfter = workspace.coefficientSpectrum();
  CHECK(spectrumAfter.isOk());
  CHECK_EQ(maxSpectrumDifference(spectrumBefore.value(),
                                 spectrumAfter.value()),
           0.0);
}

TEST(unit, FullInverseCpSnapshotIsOwningAfterDestruction) {
  std::optional<FullInverseCpSnapshot> owned;
  {
    FullInverseDesignWorkspace workspace;
    CHECK(workspace.adopt(makeSetup(2412)).isOk());
    const auto snapshot = workspace.cpSnapshot(makeContext(0.0));
    CHECK(snapshot.isOk());
    if (snapshot.isOk()) {
      owned = snapshot.value();
    }
  }
  CHECK(owned.has_value());
  if (owned.has_value()) {
    CHECK(owned->current.upper.size() >= 2);
    CHECK(owned->effectiveTarget.lower.size() >= 2);
    CHECK(owned->stagnation.normalizedArcLength > 0.0);
  }
}

TEST(unit, FullInverseCpSnapshotCamberedAndMach) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  const auto low = workspace.cpSnapshot(makeContext(0.0));
  const auto high = workspace.cpSnapshot(makeContext(0.3));
  CHECK(low.isOk());
  CHECK(high.isOk());
  if (low.isErr() || high.isErr()) {
    return;
  }
  CHECK_NEAR(low.value().stagnation.stagnationPressureCoefficient, 1.0,
             1.0e-9, 1.0e-9);
  CHECK(high.value().stagnation.stagnationPressureCoefficient > 1.0);
  CHECK_NEAR(high.value().stagnation.stagnationPressureCoefficient,
             1.0 / (std::sqrt(1.0 - 0.09) +
                    0.5 * 0.09 / (1.0 + std::sqrt(1.0 - 0.09))),
             1.0e-9, 1.0e-9);
  CHECK(std::abs(low.value().current.upper.back().pressureCoefficient -
                 high.value().current.upper.back().pressureCoefficient) >
        1.0e-6);
}

TEST(unit, FullInverseCpSnapshotSupersededStates) {
  for (int operation = 0; operation < 3; ++operation) {
    FullInverseDesignWorkspace workspace;
    CHECK(workspace.adopt(makeSetup(2412)).isOk());
    CHECK(workspace.setDesignDefinition(
                  makeDefinition(workspace.currentDistribution()))
              .isOk());
    if (operation == 0) {
      CHECK(workspace.applyTargetFilter().isOk());
    } else if (operation == 1) {
      CHECK(workspace.setSymmetry(true).isOk());
    } else {
      CHECK(workspace.perturbAndExecute(0, 1.0e-8, 0.0).isOk());
    }
    CHECK(workspace.designInputState() ==
          xfoil::FullInverseDesignInputState::supersededByCompiledState);
    const auto snapshot = workspace.cpSnapshot(makeContext(0.0));
    CHECK(snapshot.isOk());
    if (snapshot.isOk()) {
      CHECK(snapshot.value().designInputState ==
            xfoil::FullInverseDesignInputState::supersededByCompiledState);
      CHECK(snapshot.value().effectiveTarget.upper.size() >= 2);
      CHECK(snapshot.value().effectiveTarget.lower.size() >= 2);
    }
  }

  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(2412)).isOk());
  CHECK(workspace.applyTargetFilter().isOk());
  CHECK(workspace.useEffectiveOperatingDistributionAsDesign().isOk());
  const auto snapshot = workspace.cpSnapshot(makeContext(0.0));
  CHECK(snapshot.isOk());
  if (snapshot.isOk()) {
    CHECK(snapshot.value().designInputState ==
          xfoil::FullInverseDesignInputState::active);
  }
}

TEST(unit, FullInverseSetCpDesignTarget) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(12)).isOk());
  CHECK(workspace.setDesignDefinition(
                makeDefinition(workspace.currentDistribution()))
            .isOk());
  CHECK(workspace.execute().isOk());
  CHECK(workspace.hasResult());
  const auto resultBefore = workspace.result();
  CHECK(resultBefore.has_value());
  const auto spectrumBefore = workspace.coefficientSpectrum();
  CHECK(spectrumBefore.isOk());

  const InverseCpConversionContext context = makeContext(0.0);
  const auto snapshot = workspace.cpSnapshot(context);
  CHECK(snapshot.isOk());
  if (snapshot.isErr() || !resultBefore.has_value()) {
    return;
  }
  InverseCpTarget target = snapshot.value().current;
  // Change an upper interior station while keeping the shared leading edge
  // and the lower-side stagnation anchor untouched.
  bool changed = false;
  for (InverseCpPoint& point : target.upper) {
    if (point.xOverChord > 0.2 && point.xOverChord < 0.8) {
      point.pressureCoefficient -= 0.05;
      changed = true;
      break;
    }
  }
  CHECK(changed);

  CHECK(workspace.setCpDesignTarget(target, context).isOk());
  CHECK(workspace.designInputState() ==
        xfoil::FullInverseDesignInputState::active);
  CHECK_FALSE(workspace.hasResult());
  CHECK(workspace.isDirty());
  const FullInverseDesignDefinition definition = workspace.designDefinition();
  CHECK(definition.operatingKind ==
        InverseOperatingSpecificationKind::alpha);
  CHECK_EQ(definition.operatingValues.size(), std::size_t{2});
  CHECK_EQ(definition.operatingValues[0], 0.0);
  CHECK_EQ(definition.operatingValues[1], 2.0);
  const auto spectrumAfter = workspace.coefficientSpectrum();
  CHECK(spectrumAfter.isOk());
  CHECK(maxSpectrumDifference(spectrumBefore.value(),
                              spectrumAfter.value()) > 0.0);

  const auto executed = workspace.execute();
  CHECK(executed.isOk());
  if (executed.isOk()) {
    CHECK(executed.value().geometry.pointCount() >= 2);
    CHECK(maxGeometryDifference(resultBefore->geometry,
                                executed.value().geometry) > 0.0);
  }
}

TEST(unit, FullInverseSetCpDesignTargetUnchangedIsStable) {
  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(12)).isOk());
  CHECK(workspace.execute().isOk());
  const auto baseline = workspace.result();
  CHECK(baseline.has_value());
  const InverseCpConversionContext context = makeContext(0.0);
  const auto snapshot = workspace.cpSnapshot(context);
  CHECK(snapshot.isOk());
  if (snapshot.isErr() || !baseline.has_value()) {
    return;
  }
  CHECK(workspace.setCpDesignTarget(snapshot.value().current, context).isOk());
  CHECK(workspace.execute().isOk());
  CHECK(workspace.result().has_value());
  if (workspace.result().has_value()) {
    CHECK_NEAR(maxGeometryDifference(baseline->geometry,
                                     workspace.result()->geometry),
               0.0, 2.0e-3, 2.0e-3);
  }
}

TEST(unit, FullInverseSetCpDesignTargetErrorsAreAtomic) {
  FullInverseDesignWorkspace empty;
  const InverseCpConversionContext context = makeContext(0.0);
  InverseCpTarget emptyTarget;
  const auto noGeometry = empty.setCpDesignTarget(emptyTarget, context);
  CHECK(noGeometry.isErr());
  if (noGeometry.isErr()) {
    CHECK_EQ(noGeometry.error().code, std::string("fullInverse.noGeometry"));
  }

  FullInverseDesignWorkspace workspace;
  CHECK(workspace.adopt(makeSetup(12)).isOk());
  const auto snapshot = workspace.cpSnapshot(context);
  CHECK(snapshot.isOk());
  if (snapshot.isErr()) {
    return;
  }
  const FullInverseCpSnapshot base = snapshot.value();
  const FullInverseDesignDefinition designBefore = workspace.designDefinition();
  const auto stateBefore = workspace.designInputState();
  const bool dirtyBefore = workspace.isDirty();
  const bool resultBefore = workspace.hasResult();

  auto expectAtomicFailure = [&](const InverseCpTarget& target,
                                 const InverseCpConversionContext& ctx,
                                 const char* code) {
    const auto result = workspace.setCpDesignTarget(target, ctx);
    CHECK(result.isErr());
    if (result.isErr()) {
      CHECK_EQ(result.error().code, std::string(code));
    }
    CHECK(workspace.designInputState() == stateBefore);
    CHECK_EQ(workspace.isDirty(), dirtyBefore);
    CHECK_EQ(workspace.hasResult(), resultBefore);
    CHECK_EQ(workspace.designDefinition().designDistribution.points.size(),
             designBefore.designDistribution.points.size());
  };

  InverseCpTarget invalidMach = base.current;
  expectAtomicFailure(invalidMach, makeContext(1.0),
                      "inverseCp.invalidMach");

  InverseCpTarget outOfRange = base.current;
  for (InverseCpPoint& point : outOfRange.upper) {
    if (point.xOverChord > 0.2 && point.xOverChord < 0.8) {
      point.pressureCoefficient =
          base.stagnation.stagnationPressureCoefficient + 1.0;
      break;
    }
  }
  expectAtomicFailure(outOfRange, context, "inverseCp.cpOutOfRange");

  InverseCpTarget missingSide = base.current;
  missingSide.upper.clear();
  expectAtomicFailure(missingSide, context, "inverseCp.missingSide");

  InverseCpTarget incomplete = base.current;
  if (!incomplete.upper.empty()) {
    incomplete.upper.pop_back();
  }
  expectAtomicFailure(incomplete, context, "inverseCp.incompleteCoverage");

  InverseCpTarget stagnationMismatch = base.current;
  std::vector<InverseCpPoint>& mutableSide =
      base.stagnation.side == InverseCpSide::upper ? stagnationMismatch.upper
                                                   : stagnationMismatch.lower;
  bool found = false;
  for (InverseCpPoint& point : mutableSide) {
    if (point.xOverChord == base.stagnation.xOverChord) {
      point.pressureCoefficient =
          base.stagnation.stagnationPressureCoefficient - 1.0e-2;
      found = true;
      break;
    }
  }
  CHECK(found);
  expectAtomicFailure(stagnationMismatch, context,
                      "inverseCp.stagnationMismatch");
}

TEST(unit, MdesCpSamplingGridCanonical) {
  for (double alphaDegrees : {0.0, 4.0, -4.0}) {
    xfoil::session::SessionComposition session;
    setupAbcopyAirfoil(session, 12);
    session.viscous.viscals.alfa = alphaDegrees * kPi / 180.0;
    CHECK(xfoil::session::initializeMdesNumerics(session).isOk());
    const xfoil::session::InverseCpSamplingGrid grid =
        xfoil::session::buildInverseCpSamplingGrid(session);
    CHECK(grid.ok);
    if (!grid.ok) {
      continue;
    }
    CHECK(grid.samples.size() >
          static_cast<std::size_t>(session.inverse.shared.nsp));
    CHECK(grid.samples.size() <= xfoil::maxInverseCpSamplingPoints);
    std::size_t stagnationCount = 0;
    std::size_t stagnationIndex = 0;
    for (std::size_t i = 0; i < grid.samples.size(); ++i) {
      CHECK(grid.samples[i].normalizedArcLength >= 0.0);
      CHECK(grid.samples[i].normalizedArcLength <= 1.0);
      CHECK(grid.samples[i].xOverChord >= 0.0);
      CHECK(grid.samples[i].xOverChord <= 1.0);
      if (i > 0) {
        CHECK(grid.samples[i].normalizedArcLength >
              grid.samples[i - 1].normalizedArcLength);
      }
      if (grid.samples[i].qSign == InverseQSign::stagnation) {
        ++stagnationCount;
        stagnationIndex = i;
      }
    }
    CHECK_EQ(stagnationCount, std::size_t{1});
    for (std::size_t i = 0; i < stagnationIndex; ++i) {
      CHECK(grid.samples[i].qSign == InverseQSign::positive);
    }
    for (std::size_t i = stagnationIndex + 1; i < grid.samples.size(); ++i) {
      CHECK(grid.samples[i].qSign == InverseQSign::negative);
    }
    if (alphaDegrees < 0.0) {
      CHECK(grid.samples[stagnationIndex].side == InverseCpSide::upper);
    } else if (alphaDegrees > 0.0) {
      CHECK(grid.samples[stagnationIndex].side == InverseCpSide::lower);
    }
    CHECK_EQ(grid.samples.front().xOverChord, 1.0);
    CHECK_EQ(grid.samples.back().xOverChord, 1.0);
    bool hasLeadingEdge = false;
    for (const xfoil::InverseCpSampleLocation& sample : grid.samples) {
      if (sample.xOverChord == 0.0) {
        hasLeadingEdge = true;
      }
    }
    CHECK(hasLeadingEdge);
  }
}

// End: tests/unit/FullInverseCpAdapterTests.cpp
