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

// File: tests/consumer/LibraryConsumer.cpp
// External consumer smoke: public headers only, memory-only inputs,
// one-shot and stateful Session analysis, no file output.

#include <cmath>
#include <iostream>
#include <optional>
#include <utility>
#include <vector>

#include "xfoil/AnalysisConfig.h"
#include "xfoil/CamberDesignConversion.h"
#include "xfoil/InverseCpConversion.h"
#include "xfoil/CamberDesignWorkspace.h"
#include "xfoil/AnalysisRequest.h"
#include "xfoil/Analyze.h"
#include "xfoil/Progress.h"
#include "xfoil/InverseDesignData.h"
#include "xfoil/FullInverseDesignWorkspace.h"
#include "xfoil/MixedInverseDesignWorkspace.h"
#include "xfoil/SequenceResult.h"
#include "xfoil/Session.h"
#include "xfoil/SkinFriction.h"
#include "xfoil/geometry/AirfoilGeometry.h"

namespace {

std::optional<std::pair<std::size_t, std::size_t>> stagnationFreeSegment(
    const xfoil::InverseTargetDistribution& distribution) {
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

}  // namespace

int main() {
  std::vector<xfoil::Point2D> points = {
      {1.0, 0.0},   {0.5, 0.08}, {0.0, 0.0},
      {0.5, -0.08}, {1.0, 0.0}};
  xfoil::geometry::AirfoilGeometry geometry;
  if (!geometry.assign("consumer", points).success()) {
    return 1;
  }

  xfoil::CamberDesignWorkspace camber;
  if (camber.adopt(geometry).isErr() || !camber.hasGeometry() ||
      camber.isDirty()) {
    return 1;
  }
  const xfoil::CamberDesignOutput camberOutput = camber.output();
  if (camberOutput.geometry.pointCount() != geometry.pointCount()) {
    return 1;
  }
  const std::vector<xfoil::AddedLoadingPoint> loading = {
      {0.0, 0.0}, {0.5, 0.2}, {1.0, 0.0}};
  const xfoil::Result<xfoil::AddedLoadingSummary> summary =
      camber.setAddedLoadingFromPoints(loading);
  if (summary.isErr() || !camber.hasStagedAddition() ||
      camber.addedLoadingPoints().size() != loading.size() ||
      camber.addedCamberPoints().empty() ||
      !camber.addedLoadingSummary().has_value()) {
    return 1;
  }
  const auto scaled = camber.scaleStagedAddition(2.0);
  const auto report = camber.camberThicknessReport();
  const auto staging = camber.camberStagingReport();
  if (scaled.isErr() || !scaled.value().has_value() ||
      report.isErr() || report.value().thickness.empty() ||
      report.value().camber.empty() ||
      staging.kind != xfoil::CamberStagingKind::addedLoading ||
      staging.addedLoading.empty() ||
      !staging.loadingSummary.has_value() ||
      camber.scaleThicknessCamber(1.01, 0.99).isErr() ||
      camber.clearStagedAddition().isErr() ||
      camber.hasStagedAddition() || camber.markClean().isErr() ||
      camber.resetToSource().isErr()) {
    return 1;
  }
  const auto sourceReport = camber.camberThicknessReport();
  if (sourceReport.isErr() ||
      camber.setThicknessCamberTargets(
               2.0 * sourceReport.value().maximumHalfThickness.value,
               sourceReport.value().maximumCamber.value,
               xfoil::QuestionableInputPolicy::reject)
            .isErr() ||
      camber.moveHighPoints(0.3, 0.4).isErr()) {
    return 1;
  }
  const std::vector<xfoil::AddedCamberPoint> camberPoints = {
      {0.0, 0.0}, {0.5, 0.01}, {1.0, 0.0}};
  if (camber.setAddedCamberFromPoints(camberPoints).isErr() ||
      camber.applyStagedAddition().isErr() ||
      camber.hasStagedAddition() || !camber.isDirty() ||
      camber.markClean().isErr() || camber.resetToSource().isErr()) {
    return 1;
  }

  xfoil::SurfaceDistribution conversionInput;
  conversionInput.kind = xfoil::SurfaceDistributionKind::inviscid;
  conversionInput.x = {1.0, 0.5, 0.0, 0.5, 1.0};
  conversionInput.y = {0.02, 0.05, 0.0, -0.05, -0.02};
  conversionInput.cp = {-1.0, -2.0, -2.0, -1.0, -1.0};
  const xfoil::Result<xfoil::AddedLoadingDraft> draft =
      xfoil::addedLoadingFromSurfaceDistribution(conversionInput);
  if (draft.isErr() || draft.value().points.size() != 3u ||
      draft.value().points.front().x != 0.0 ||
      draft.value().points.back().x != 1.0) {
    return 1;
  }

  {
    xfoil::InverseCpConversionContext cpContext;
    cpContext.machNumber = 0.3;
    const xfoil::Result<double> cp =
        xfoil::pressureCoefficientFromIncompressibleQ(0.5, cpContext);
    if (cp.isErr()) {
      return 1;
    }
    const xfoil::Result<double> magnitude =
        xfoil::incompressibleQMagnitudeFromCp(cp.value(), cpContext);
    if (magnitude.isErr() ||
        std::abs(magnitude.value() - 0.5) > 1.0e-10) {
      return 1;
    }
    const xfoil::Result<double> stagnation =
        xfoil::pressureCoefficientFromIncompressibleQ(0.0, cpContext);
    if (stagnation.isErr()) {
      return 1;
    }
    xfoil::InverseCpTarget target;
    target.upper = {{0.0, stagnation.value()}, {0.5, 0.0}, {1.0, -0.8}};
    target.lower = {{0.0, stagnation.value()}, {0.5, 0.0}, {1.0, -0.8}};
    const std::vector<xfoil::InverseCpSampleLocation> grid{
        {0.0, 1.0, xfoil::InverseCpSide::upper,
         xfoil::InverseQSign::positive},
        {0.5, 0.0, xfoil::InverseCpSide::upper,
         xfoil::InverseQSign::stagnation},
        {1.0, 1.0, xfoil::InverseCpSide::lower,
         xfoil::InverseQSign::negative}};
    const xfoil::Result<xfoil::InverseTargetDistribution> converted =
        xfoil::inverseCpTargetToQ(target, grid, cpContext);
    if (converted.isErr() || converted.value().points.size() != 3u) {
      return 1;
    }
    if (xfoil::inverseQToCpTarget(converted.value(), grid, cpContext)
            .isErr()) {
      return 1;
    }
  }

  xfoil::AnalysisConfig configuration;
  configuration.reynoldsNumber = 0.0;
  configuration.machNumber = 0.0;
  configuration.viscous = false;
  configuration.maximumIterations = 20;

  xfoil::AnalysisRequest request;
  request.geometry = geometry;
  request.paneling = xfoil::PanelingOptions{};
  request.configuration = configuration;
  request.target = xfoil::AlphaTarget{xfoil::Degrees{4.0}};

  int progressEvents = 0;
  const xfoil::ProgressCallback progress =
      [&progressEvents](const xfoil::ProgressEvent&) { ++progressEvents; };

  const xfoil::Result<xfoil::OperatingPointData> oneShot =
      xfoil::analyze(request, nullptr, progress);
  if (oneShot.isErr()) {
    return 1;
  }
  const xfoil::OperatingPointData& point = oneShot.value();
  if (point.convergence != xfoil::ConvergenceStatus::converged) {
    return 1;
  }
  if (point.dragCoefficientFriction.has_value() ||
      point.skinFriction.has_value() ||
      !point.surface.has_value() ||
      point.surface->cp.size() == 0 ||
      point.surface->cp.size() != point.surface->x.size() ||
      point.surface->cp.size() != point.surface->y.size()) {
    return 1;
  }

  xfoil::Session session;
  if (session.setGeometry(geometry, progress).isErr() ||
      session.generatePanel(xfoil::PanelingOptions{}, progress).isErr() ||
      session.configure(configuration).isErr()) {
    return 1;
  }
  const xfoil::Result<xfoil::OperatingPointData> sessionPoint =
      session.solveAlpha(xfoil::Degrees{4.0}, nullptr, progress);
  if (sessionPoint.isErr() ||
      sessionPoint.value().liftCoefficient != point.liftCoefficient) {
    return 1;
  }

  if (progressEvents <= 0) {
    return 1;
  }

  xfoil::Session cfSession;
  xfoil::AnalysisConfig cfConfig;
  cfConfig.viscous = true;
  cfConfig.reynoldsNumber = 1.0e6;
  cfConfig.maximumIterations = 50;
  xfoil::PanelingOptions cfPanels;
  cfPanels.panelCount = 140;
  if (cfSession.setNaca("0012", progress).isErr() ||
      cfSession.generatePanel(cfPanels, progress).isErr() ||
      cfSession.configure(cfConfig).isErr() ||
      cfSession.solveAlpha(xfoil::Degrees{4.0}, nullptr, progress).isErr()) {
    return 1;
  }
  const xfoil::Result<xfoil::SkinFrictionDistribution> skinFriction =
      cfSession.currentSkinFriction();
  if (skinFriction.isErr()) {
    return 1;
  }
  const xfoil::SkinFrictionDistribution& cf = skinFriction.value();
  if (cf.upper.cf.empty() || cf.lower.cf.empty() ||
      cf.upper.side != xfoil::SurfaceSide::upper ||
      cf.lower.side != xfoil::SurfaceSide::lower ||
      cf.upper.x.size() != cf.upper.cf.size() ||
      cf.upper.y.size() != cf.upper.cf.size() ||
      cf.upper.s.size() != cf.upper.cf.size() ||
      cf.lower.x.size() != cf.lower.cf.size() ||
      cf.lower.y.size() != cf.lower.cf.size() ||
      cf.lower.s.size() != cf.lower.cf.size()) {
    return 1;
  }

  xfoil::AlphaSequence cfSequence;
  cfSequence.start = xfoil::Degrees{0.0};
  cfSequence.endExclusive = xfoil::Degrees{2.0};
  cfSequence.step = xfoil::Degrees{1.0};
  const xfoil::Result<xfoil::SequenceResult> sequence =
      cfSession.solveAlphaSequence(cfSequence, nullptr, progress);
  if (sequence.isErr() || sequence.value().points.empty()) {
    return 1;
  }
  for (const xfoil::PolarPoint& sequencePoint : sequence.value().points) {
    if (!sequencePoint.dragCoefficientPressure.has_value() ||
        !sequencePoint.dragCoefficientFriction.has_value() ||
        !sequencePoint.dragCoefficientViscous.has_value() ||
        !sequencePoint.iterations.has_value() ||
        *sequencePoint.dragCoefficientFriction < 0.0 ||
        *sequencePoint.dragCoefficientViscous != sequencePoint.dragCoefficient) {
      return 1;
    }
  }

  const xfoil::Result<xfoil::DetailedSequenceResult> detailed =
      cfSession.solveDetailedAlphaSequence(cfSequence, nullptr, progress);
  if (detailed.isErr() || detailed.value().points.empty()) {
    return 1;
  }
  for (const xfoil::DetailedSequencePoint& detailedPoint :
       detailed.value().points) {
    if (!detailedPoint.operatingPoint.has_value() ||
        !detailedPoint.operatingPoint->surface.has_value() ||
        !detailedPoint.operatingPoint->skinFriction.has_value() ||
        !detailedPoint.operatingPoint->dragCoefficientFriction.has_value()) {
      return 1;
    }
  }

  const xfoil::LiftSequence liftSequence{0.4, 0.8, 0.2};
  const xfoil::Result<xfoil::SequenceResult> liftCompact =
      cfSession.solveClSequence(liftSequence, nullptr, progress);
  if (liftCompact.isErr() || liftCompact.value().points.empty()) {
    return 1;
  }
  for (const xfoil::PolarPoint& point : liftCompact.value().points) {
    if (!point.dragCoefficientFriction.has_value() ||
        !point.iterations.has_value()) {
      return 1;
    }
  }
  const xfoil::Result<xfoil::DetailedSequenceResult> liftDetailed =
      cfSession.solveDetailedClSequence(liftSequence, nullptr, progress);
  if (liftDetailed.isErr() || liftDetailed.value().points.empty()) {
    return 1;
  }
  for (const xfoil::DetailedSequencePoint& point :
       liftDetailed.value().points) {
    if (!point.operatingPoint.has_value() ||
        !point.operatingPoint->surface.has_value() ||
        !point.operatingPoint->skinFriction.has_value()) {
      return 1;
    }
  }
  xfoil::CancellationToken liftToken;
  liftToken.requestCancellation();
  const xfoil::Result<xfoil::SequenceResult> liftCancelled =
      cfSession.solveClSequence(liftSequence, &liftToken);
  if (liftCancelled.isErr() ||
      liftCancelled.value().stopReason !=
          xfoil::SequenceStopReason::cancelled) {
    return 1;
  }

  {
    xfoil::InverseTargetDistribution target;
    target.points.push_back(xfoil::InverseTargetPoint{0.0, 1.0});
    target.points.push_back(xfoil::InverseTargetPoint{1.0, 1.1});
    xfoil::FullInverseDesignDefinition definition;
    definition.designDistribution = target;
    definition.operatingKind =
        xfoil::InverseOperatingSpecificationKind::liftCoefficient;
    definition.operatingValues = {0.4, 0.8};
    xfoil::InverseDistributionSnapshot snapshot;
    snapshot.target = target;
    snapshot.current = target;
    xfoil::FullInverseDesignResult fullResult;
    fullResult.geometry = geometry;
    fullResult.diagnostics.status = xfoil::InverseConvergenceStatus::converged;
    xfoil::MixedInverseDesignResult mixedResult;
    const xfoil::InverseTargetSegment segment{1, 3};
    if (target.points.size() != 2 ||
        definition.designDistribution.points.size() != 2 ||
        definition.operatingValues.size() != 2 ||
        snapshot.current.points.size() != 2 ||
        fullResult.geometry.pointCount() != geometry.pointCount() ||
        mixedResult.diagnostics.status !=
            xfoil::InverseConvergenceStatus::notRun ||
        segment.firstIndex > segment.lastIndex ||
        xfoil::maxFullInverseOperatingValues != 5 ||
        xfoil::maxMixedInversePanels != 596) {
      return 1;
    }
  }

  {
    xfoil::Session inverseSource;
    const auto inverseNaca = inverseSource.setNaca("2412");
    if (inverseNaca.isErr()) {
      return 1;
    }
    xfoil::FullInverseDesignSetup inverseSetup;
    inverseSetup.geometry = inverseNaca.value();
    inverseSetup.paneling.panelCount = 80;
    xfoil::FullInverseDesignWorkspace inverse;
    if (inverse.adopt(std::move(inverseSetup)).isErr()) {
      return 1;
    }
    xfoil::FullInverseDesignDefinition definition;
    definition.designDistribution = inverse.currentDistribution();
    definition.operatingKind =
        xfoil::InverseOperatingSpecificationKind::alpha;
    definition.operatingValues = {0.0, 2.0};
    if (inverse.setDesignDefinition(definition).isErr() ||
        inverse.resetDesignDistributionToCurrent().isErr() ||
        inverse.coefficientSpectrum().isErr()) {
      return 1;
    }
    xfoil::InverseCpConversionContext cpContext;
    cpContext.machNumber = 0.0;
    const xfoil::Result<xfoil::FullInverseCpSnapshot> cpSnapshot =
        inverse.cpSnapshot(cpContext);
    if (cpSnapshot.isErr() ||
        cpSnapshot.value().current.upper.size() < 2 ||
        cpSnapshot.value().effectiveTarget.lower.empty()) {
      return 1;
    }
    if (inverse
            .setCpDesignTarget(cpSnapshot.value().current, cpContext)
            .isErr()) {
      return 1;
    }
    const auto executed = inverse.execute();
    if (executed.isErr() || executed.value().geometry.pointCount() < 2 ||
        !inverse.hasResult() || !inverse.isDirty()) {
      return 1;
    }
  }

  {
    xfoil::Session mixedSource;
    const auto mixedNaca = mixedSource.setNaca("2412");
    if (mixedNaca.isErr()) {
      return 1;
    }
    xfoil::MixedInverseDesignSetup mixedSetup;
    mixedSetup.geometry = mixedNaca.value();
    mixedSetup.paneling.panelCount = 80;
    mixedSetup.alphaDegrees = 2.0;
    xfoil::MixedInverseDesignWorkspace mixed;
    if (mixed.adopt(mixedSetup).isErr()) {
      return 1;
    }
    if (mixed.setTargetDistribution(mixed.currentDistribution()).isErr() ||
        mixed.resetTargetToCurrentDistribution().isErr()) {
      return 1;
    }
    const auto segment = stagnationFreeSegment(mixed.currentDistribution());
    if (!segment.has_value()) {
      return 1;
    }
    if (mixed.setTargetSegment(segment->first, segment->second).isErr()) {
      return 1;
    }
    const auto mixedExecuted = mixed.execute(10);
    if (mixedExecuted.isErr() || !mixed.hasResult() ||
        !mixed.canRestore()) {
      return 1;
    }
    if (mixed.restoreBeforeLastExecute().isErr() || mixed.canRestore()) {
      return 1;
    }
  }

  std::cout << "LibraryConsumer PASS\n";
  return 0;
}
