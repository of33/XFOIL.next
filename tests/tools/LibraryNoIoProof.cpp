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

// File: tests/tools/LibraryNoIoProof.cpp
// L7 armed no-I/O proof consumer. Library calls are made only while the
// test shim is armed. PASS is printed after disarm.

#include <cmath>
#include <cstddef>
#include <cmath>
#include <iostream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <unistd.h>

#include "LibraryNoIoShim.h"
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
#include "xfoil/Session.h"
#include "xfoil/SkinFriction.h"
#include "xfoil/SessionOptions.h"
#include "xfoil/geometry/AirfoilGeometry.h"

namespace {

std::string currentDirectory() {
  char buffer[4096] = {};
  if (getcwd(buffer, sizeof(buffer)) == nullptr) {
    return {};
  }
  return buffer;
}

std::string environmentValue(const char* name) {
  const char* value = std::getenv(name);
  return value == nullptr ? std::string{} : std::string(value);
}

xfoil::AnalysisConfig inviscidConfig() {
  xfoil::AnalysisConfig config;
  config.viscous = false;
  config.reynoldsNumber = 1.0e6;
  config.maximumIterations = 60;
  return config;
}

xfoil::AnalysisConfig viscousConfig() {
  xfoil::AnalysisConfig config;
  config.viscous = true;
  config.reynoldsNumber = 1.0e6;
  config.maximumIterations = 50;
  return config;
}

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

bool runApiWorkflow(const xfoil::geometry::AirfoilGeometry& memoryGeometry) {
  using xfoil::AlphaSequence;
  using xfoil::AnalysisRequest;
  using xfoil::ConvergenceStatus;
  using xfoil::Degrees;
  using xfoil::PanelingOptions;
  using xfoil::ProgressCallback;
  using xfoil::ProgressEvent;
  using xfoil::Session;

  int progressEvents = 0;
  const ProgressCallback progress = [&progressEvents](
                                        const ProgressEvent&) {
    ++progressEvents;
  };

  // Construct and copy the public inverse-design data models while the
  // no-I/O shim is armed. These are pure header-only values; no call may
  // reach a forbidden I/O symbol.
  {
    xfoil::InverseTargetDistribution target;
    target.points.push_back(xfoil::InverseTargetPoint{0.0, 1.0});
    target.points.push_back(xfoil::InverseTargetPoint{1.0, 1.1});
    xfoil::FullInverseDesignDefinition definition;
    definition.designDistribution = target;
    definition.operatingKind =
        xfoil::InverseOperatingSpecificationKind::alpha;
    definition.operatingValues = {0.0, 2.0};
    xfoil::InverseDistributionSnapshot snapshot;
    snapshot.target = target;
    snapshot.current = target;
    xfoil::FullInverseDesignResult fullResult;
    fullResult.geometry = memoryGeometry;
    xfoil::MixedInverseDesignResult mixedResult;
    const xfoil::InverseTargetSegment segment{1, 3};
    if (target.points.size() != 2 ||
        definition.designDistribution.points.size() != 2 ||
        definition.operatingValues.size() != 2 ||
        snapshot.target.points.size() != 2 ||
        fullResult.geometry.pointCount() != memoryGeometry.pointCount() ||
        mixedResult.diagnostics.status !=
            xfoil::InverseConvergenceStatus::notRun ||
        segment.firstIndex > segment.lastIndex ||
        xfoil::maxFullInverseOperatingValues != 5 ||
        xfoil::maxMixedInversePanels != 596) {
      return false;
    }
  }

  Session first;
  const auto nacaGeometry = first.setNaca("2412", progress);
  if (nacaGeometry.isErr()) {
    return false;
  }

  {
    xfoil::FullInverseDesignSetup setup;
    setup.geometry = nacaGeometry.value();
    setup.paneling.panelCount = 80;
    xfoil::FullInverseDesignWorkspace inverse;
    if (inverse.adopt(setup).isErr()) {
      return false;
    }
    xfoil::FullInverseDesignDefinition definition;
    definition.designDistribution = inverse.currentDistribution();
    definition.operatingKind =
        xfoil::InverseOperatingSpecificationKind::alpha;
    definition.operatingValues = {0.0, 2.0};
    if (inverse.setDesignDefinition(definition).isErr() ||
        inverse.smoothTargetSegment().isErr() ||
        inverse.coefficientSpectrum().isErr()) {
      return false;
    }
    xfoil::InverseCpConversionContext cpContext;
    cpContext.machNumber = 0.0;
    const xfoil::Result<xfoil::FullInverseCpSnapshot> cpSnapshot =
        inverse.cpSnapshot(cpContext);
    if (cpSnapshot.isErr() ||
        cpSnapshot.value().current.upper.size() < 2 ||
        cpSnapshot.value().effectiveTarget.lower.empty()) {
      return false;
    }
    if (inverse
            .setCpDesignTarget(cpSnapshot.value().current, cpContext)
            .isErr()) {
      return false;
    }
    const auto executed = inverse.execute();
    if (executed.isErr() || executed.value().geometry.pointCount() < 2 ||
        !inverse.hasResult()) {
      return false;
    }
  }
  {
    xfoil::MixedInverseDesignSetup setup;
    setup.geometry = nacaGeometry.value();
    setup.paneling.panelCount = 80;
    setup.alphaDegrees = 2.0;
    xfoil::MixedInverseDesignWorkspace mixed;
    if (mixed.adopt(setup).isErr()) {
      return false;
    }
    if (mixed.setTargetDistribution(mixed.currentDistribution()).isErr() ||
        mixed.resetTargetToCurrentDistribution().isErr()) {
      return false;
    }
    const auto segment = stagnationFreeSegment(mixed.currentDistribution());
    if (!segment.has_value()) {
      return false;
    }
    if (mixed.setTargetSegment(segment->first, segment->second).isErr()) {
      return false;
    }
    const auto executed = mixed.execute(10);
    if (executed.isErr() || !mixed.hasResult() || !mixed.canRestore()) {
      return false;
    }
    if (mixed.restoreBeforeLastExecute().isErr() || mixed.canRestore()) {
      return false;
    }
  }
  PanelingOptions options;
  options.panelCount = 180;
  if (first.generatePanel(options, progress).isErr()) {
    return false;
  }
  if (first.configure(inviscidConfig()).isErr()) {
    return false;
  }
  if (!first.solveAlpha(Degrees{2.0}, nullptr, progress).isOk()) {
    return false;
  }
  if (!first.solveCl(0.4, nullptr, progress).isOk()) {
    return false;
  }
  AlphaSequence sequence;
  sequence.start = Degrees{-1.0};
  sequence.endExclusive = Degrees{2.0};
  sequence.step = Degrees{1.0};
  if (first.solveAlphaSequence(sequence, nullptr, progress).isErr()) {
    return false;
  }
  const auto detailed = first.solveDetailedAlphaSequence(sequence, nullptr,
                                                          progress);
  if (detailed.isErr() || detailed.value().points.empty() ||
      !detailed.value().points.front().operatingPoint.has_value() ||
      !detailed.value().points.front().operatingPoint->surface.has_value()) {
    return false;
  }
  const xfoil::LiftSequence liftSequence{0.0, 1.0, 0.5};
  const auto liftCompact =
      first.solveClSequence(liftSequence, nullptr, progress);
  if (liftCompact.isErr() || liftCompact.value().points.empty()) {
    return false;
  }
  const auto liftDetailed =
      first.solveDetailedClSequence(liftSequence, nullptr, progress);
  if (liftDetailed.isErr() || liftDetailed.value().points.empty() ||
      !liftDetailed.value().points.front().operatingPoint.has_value() ||
      !liftDetailed.value().points.front().operatingPoint->surface.has_value()) {
    return false;
  }
  if (first.currentPanel().isErr() ||
      first.currentSurfaceDistribution().isErr() ||
      first.lastOperatingPoint().isErr()) {
    return false;
  }
  (void)first.activePolar();

  AnalysisRequest request;
  request.geometry = memoryGeometry;
  request.paneling = options;
  request.configuration = inviscidConfig();
  request.target = xfoil::AlphaTarget{Degrees{1.0}};
  const auto analyzed = xfoil::analyze(request, nullptr, progress);
  if (analyzed.isErr() ||
      analyzed.value().convergence != ConvergenceStatus::converged) {
    return false;
  }

  AnalysisRequest invalid;
  if (!xfoil::analyze(invalid).isErr()) {
    return false;
  }

  Session second;
  if (second.setNaca("0012", progress).isErr() ||
      second.generatePanel(PanelingOptions{}, progress).isErr() ||
      second.configure(inviscidConfig()).isErr()) {
    return false;
  }
  if (!second.solveAlpha(Degrees{1.0}, nullptr, progress).isOk()) {
    return false;
  }
  xfoil::CancellationToken callbackToken;
  const ProgressCallback cancelFromCallback = [&callbackToken](
                                                  const ProgressEvent& event) {
    if (event.phase == xfoil::ProgressPhase::inviscidSolve &&
        event.completed == 0) {
      callbackToken.requestCancellation();
    }
  };
  const auto callbackCancelled =
      second.solveAlpha(Degrees{0.0}, &callbackToken, cancelFromCallback);
  if (callbackCancelled.isErr() &&
      callbackCancelled.error().code == "analysis.cancelled") {
    callbackToken.reset();
  } else {
    return false;
  }

  Session errors;
  if (!errors.solveAlpha(Degrees{1.0}).isErr()) {
    return false;
  }
  if (errors.setNaca("0012").isErr()) {
    return false;
  }
  PanelingOptions invalidPanel;
  invalidPanel.panelCount = 1;
  if (!errors.generatePanel(invalidPanel).isErr()) {
    return false;
  }
  xfoil::AnalysisConfig invalidConfig = inviscidConfig();
  invalidConfig.reynoldsNumber = -1.0;
  if (!errors.configure(invalidConfig).isErr()) {
    return false;
  }
  if (errors.configure(inviscidConfig()).isErr()) {
    return false;
  }
  const ProgressCallback throwing = [](const ProgressEvent& event) {
    if (event.phase == xfoil::ProgressPhase::geometry) {
      throw 1;
    }
  };
  const auto callbackFailure = errors.setGeometry(memoryGeometry, throwing);
  if (!callbackFailure.isErr() ||
      callbackFailure.error().code != "progress.callbackFailure") {
    return false;
  }
  if (!errors.solveAlpha(Degrees{std::nan("")}).isErr()) {
    return false;
  }
  if (!errors.solveCl(std::nan("")).isErr()) {
    return false;
  }
  const ProgressCallback clThrowing = [](const ProgressEvent& event) {
    if (event.phase == xfoil::ProgressPhase::sequence) {
      throw 1;
    }
  };
  const auto clCallbackFailure = errors.solveClSequence(
      xfoil::LiftSequence{0.0, 1.0, 0.5}, nullptr, clThrowing);
  if (!clCallbackFailure.isErr() ||
      clCallbackFailure.error().code != "progress.callbackFailure") {
    return false;
  }
  AlphaSequence zeroStep;
  zeroStep.start = Degrees{0.0};
  zeroStep.endExclusive = Degrees{2.0};
  zeroStep.step = Degrees{0.0};
  if (!errors.solveAlphaSequence(zeroStep).isErr()) {
    return false;
  }

  Session cfSession;
  if (cfSession.setNaca("0012", progress).isErr()) {
    return false;
  }
  PanelingOptions cfPanels;
  cfPanels.panelCount = 140;
  if (cfSession.generatePanel(cfPanels, progress).isErr() ||
      cfSession.configure(viscousConfig()).isErr()) {
    return false;
  }
  const auto cfPoint = cfSession.solveAlpha(Degrees{4.0}, nullptr, progress);
  if (cfPoint.isErr() ||
      !cfPoint.value().dragCoefficientFriction.has_value() ||
      !cfPoint.value().skinFriction.has_value()) {
    return false;
  }
  const auto skinFriction = cfSession.currentSkinFriction();
  if (skinFriction.isErr() ||
      skinFriction.value().upper.cf.empty() ||
      skinFriction.value().lower.cf.empty() ||
      skinFriction.value().upper.cf.size() !=
          skinFriction.value().upper.s.size() ||
      skinFriction.value().lower.cf.size() !=
          skinFriction.value().lower.s.size() ||
      skinFriction.value().upper.side != xfoil::SurfaceSide::upper ||
      skinFriction.value().lower.side != xfoil::SurfaceSide::lower ||
      cfPoint.value().skinFriction->upper.cf.size() !=
          skinFriction.value().upper.cf.size() ||
      cfPoint.value().skinFriction->lower.cf.size() !=
          skinFriction.value().lower.cf.size()) {
    return false;
  }

  AlphaSequence cfSequence;
  cfSequence.start = Degrees{0.0};
  cfSequence.endExclusive = Degrees{2.0};
  cfSequence.step = Degrees{1.0};
  const auto cfSequenceResult =
      cfSession.solveAlphaSequence(cfSequence, nullptr, progress);
  if (cfSequenceResult.isErr() || cfSequenceResult.value().points.empty()) {
    return false;
  }
  const auto detailedCf =
      cfSession.solveDetailedAlphaSequence(cfSequence, nullptr, progress);
  if (detailedCf.isErr() || detailedCf.value().points.empty()) {
    return false;
  }
  for (const auto& detailedPoint : detailedCf.value().points) {
    if (!detailedPoint.operatingPoint.has_value() ||
        !detailedPoint.operatingPoint->surface.has_value() ||
        !detailedPoint.operatingPoint->skinFriction.has_value() ||
        !detailedPoint.operatingPoint->dragCoefficientFriction.has_value()) {
      return false;
    }
  }
  for (const auto& sequencePoint : cfSequenceResult.value().points) {
    if (!sequencePoint.dragCoefficientPressure.has_value() ||
        !sequencePoint.dragCoefficientFriction.has_value() ||
        !sequencePoint.dragCoefficientViscous.has_value() ||
        !sequencePoint.iterations.has_value()) {
      return false;
    }
  }
  const auto cfLiftSequence = cfSession.solveDetailedClSequence(
      xfoil::LiftSequence{0.4, 0.6, 0.2}, nullptr, progress);
  if (cfLiftSequence.isErr() || cfLiftSequence.value().points.empty()) {
    return false;
  }
  for (const auto& point : cfLiftSequence.value().points) {
    if (!point.operatingPoint.has_value() ||
        !point.operatingPoint->surface.has_value() ||
        !point.operatingPoint->skinFriction.has_value() ||
        !point.operatingPoint->dragCoefficientFriction.has_value()) {
      return false;
    }
  }

  xfoil::CancellationToken token;
  token.requestCancellation();
  const auto cancelled = first.solveAlphaSequence(sequence, &token);
  if (cancelled.isErr() ||
      cancelled.value().stopReason !=
          xfoil::SequenceStopReason::cancelled) {
    return false;
  }
  const auto cancelledCl = first.solveClSequence(
      xfoil::LiftSequence{0.0, 1.0, 0.5}, &token);
  if (cancelledCl.isErr() ||
      cancelledCl.value().stopReason !=
          xfoil::SequenceStopReason::cancelled) {
    return false;
  }

  if (progressEvents <= 0) {
    return false;
  }

  xfoil::CamberDesignWorkspace camber;
  if (camber.adopt(memoryGeometry).isErr() || !camber.hasGeometry() ||
      camber.isDirty()) {
    return false;
  }
  const xfoil::CamberDesignOutput camberOutput = camber.output();
  if (camberOutput.geometry.pointCount() != memoryGeometry.pointCount()) {
    return false;
  }
  const std::vector<xfoil::AddedLoadingPoint> loading = {
      {0.0, 0.0}, {0.5, 0.2}, {1.0, 0.0}};
  const xfoil::Result<xfoil::AddedLoadingSummary> summary =
      camber.setAddedLoadingFromPoints(loading);
  if (summary.isErr() || !camber.hasStagedAddition() ||
      camber.addedLoadingPoints().size() != loading.size() ||
      camber.addedCamberPoints().empty() ||
      !camber.addedLoadingSummary().has_value()) {
    return false;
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
    return false;
  }
  const auto sourceReport = camber.camberThicknessReport();
  if (sourceReport.isErr() ||
      camber.setThicknessCamberTargets(
               2.0 * sourceReport.value().maximumHalfThickness.value,
               sourceReport.value().maximumCamber.value,
               xfoil::QuestionableInputPolicy::reject)
            .isErr() ||
      camber.moveHighPoints(0.3, 0.4).isErr()) {
    return false;
  }
  const std::vector<xfoil::AddedCamberPoint> camberPoints = {
      {0.0, 0.0}, {0.5, 0.01}, {1.0, 0.0}};
  if (camber.setAddedCamberFromPoints(camberPoints).isErr() ||
      camber.applyStagedAddition().isErr() ||
      camber.hasStagedAddition() || !camber.isDirty() ||
      camber.markClean().isErr() || camber.resetToSource().isErr()) {
    return false;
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
    return false;
  }

  {
    xfoil::InverseCpConversionContext cpContext;
    cpContext.machNumber = 0.3;
    const xfoil::Result<double> cp =
        xfoil::pressureCoefficientFromIncompressibleQ(0.5, cpContext);
    if (cp.isErr()) {
      return false;
    }
    const xfoil::Result<double> magnitude =
        xfoil::incompressibleQMagnitudeFromCp(cp.value(), cpContext);
    if (magnitude.isErr() ||
        std::abs(magnitude.value() - 0.5) > 1.0e-10) {
      return false;
    }
    const xfoil::Result<double> stagnation =
        xfoil::pressureCoefficientFromIncompressibleQ(0.0, cpContext);
    if (stagnation.isErr()) {
      return false;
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
      return false;
    }
    if (xfoil::inverseQToCpTarget(converted.value(), grid, cpContext)
            .isErr()) {
      return false;
    }
  }

  first.reset();
  Session destroyed;
  if (destroyed.setNaca("0012").isErr() ||
      destroyed.configure(inviscidConfig()).isErr() ||
      destroyed.solveAlpha(Degrees{0.0}).isErr()) {
    return false;
  }
  return true;
}

}  // namespace

int main() {
  const std::string beforeCwd = currentDirectory();
  const std::string beforePath = environmentValue("PATH");
  const std::string beforeHome = environmentValue("HOME");
  const std::string beforePwd = environmentValue("PWD");
  const std::string beforeTmp = environmentValue("TMPDIR");

  std::vector<xfoil::Point2D> points = {
      {1.0, 0.0}, {0.5, 0.08}, {0.0, 0.0},
      {0.5, -0.08}, {1.0, 0.0}};
  xfoil::geometry::AirfoilGeometry memoryGeometry;
  if (!memoryGeometry.assign("l7-memory", points).success()) {
    std::cout << "LibraryNoIoProof FAIL geometry setup\n";
    return 1;
  }

  xfoil_noio_reset();
  xfoil_noio_arm();
  const bool workflowOk = runApiWorkflow(memoryGeometry);
  xfoil_noio_disarm();

  const unsigned long long hits = xfoil_noio_hits();
  const std::string firstHit = xfoil_noio_first_hit();
  const std::string afterCwd = currentDirectory();
  const bool environmentUnchanged =
      beforePath == environmentValue("PATH") &&
      beforeHome == environmentValue("HOME") &&
      beforePwd == environmentValue("PWD") &&
      beforeTmp == environmentValue("TMPDIR");

  if (!workflowOk) {
    std::cout << "LibraryNoIoProof FAIL workflow\n";
    return 1;
  }
  if (hits != 0) {
    std::cout << "LibraryNoIoProof FAIL forbidden calls=" << hits
              << " first=" << firstHit << "\n";
    return 1;
  }
  if (beforeCwd != afterCwd || beforeCwd.empty()) {
    std::cout << "LibraryNoIoProof FAIL cwd changed\n";
    return 1;
  }
  if (!environmentUnchanged) {
    std::cout << "LibraryNoIoProof FAIL environment changed\n";
    return 1;
  }

  std::cout << "LibraryNoIoProof PASS\n";
  return 0;
}

// End: tests/tools/LibraryNoIoProof.cpp
