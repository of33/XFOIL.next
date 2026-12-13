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

// File: src/gui/worker/GuiInverseDesignWorker.cpp
// Canonical owner of both inverse workspaces. All mutations and executions
// happen on the worker thread; the GUI receives owning snapshots.

#include "worker/GuiInverseDesignWorker.h"

#include <cmath>
#include <exception>
#include <utility>

#include "xfoil/InverseCpConversion.h"

namespace xfoil::gui {
namespace {

Error busyError() {
  return Error::make(ErrorCategory::invalidState, "gui.busy",
                     "Another inverse design job is active.", "inverse");
}

Error exceptionError() {
  return Error::make(ErrorCategory::internal, "gui.inverseWorkerException",
                     "The inverse design worker caught an unexpected "
                     "exception.",
                     "inverse.worker");
}

}  // namespace

GuiInverseDesignWorker::GuiInverseDesignWorker(QObject* parent)
    : QObject(parent) {}

GuiInverseDesignWorker::~GuiInverseDesignWorker() = default;


Result<InverseWorkerSnapshot> GuiInverseDesignWorker::snapshot() {
  InverseWorkerSnapshot result;
  result.hasGeometry =
      full_.hasGeometry() && mixed_.hasGeometry();
  if (!result.hasGeometry) {
    result.cpMachNumber = cpMachNumber_;
    result.fullCpSnapshot = lastFullCpSnapshot_;
    result.mixedCpSnapshot = lastMixedCpSnapshot_;
    return Result<InverseWorkerSnapshot>::ok(std::move(result));
  }

  result.fullSource = full_.sourceGeometry();
  result.fullHasResult = full_.hasResult();
  if (result.fullHasResult) {
    const std::optional<FullInverseDesignResult> fullResult =
        full_.result();
    if (fullResult.has_value()) {
      result.fullResult = fullResult->geometry;
    }
  }
  result.fullDefinition = full_.designDefinition();
  result.fullCurrent = full_.currentDistribution();
  result.fullSegment = full_.targetSegment();
  const std::size_t fullPointCount =
      result.fullDefinition.designDistribution.points.size();
  result.fullHasSegment =
      fullPointCount > 0 &&
      (result.fullSegment.firstIndex != 0 ||
       result.fullSegment.lastIndex + 1 != fullPointCount);
  result.fullDiagnostics = full_.diagnostics();
  result.fullDirty = full_.isDirty();
  result.fullInputState = full_.designInputState();

  result.mixedSource = mixed_.sourceGeometry();
  result.mixedWorking = mixed_.workingGeometry();
  result.mixedTarget = mixed_.targetDistribution();
  result.mixedCurrent = mixed_.currentDistribution();
  result.mixedSegment = mixed_.targetSegment();
  result.mixedHasResult = mixed_.hasResult();
  if (result.mixedHasResult) {
    const std::optional<MixedInverseDesignResult> mixedResult =
        mixed_.result();
    if (mixedResult.has_value()) {
      result.mixedResult = mixedResult->geometry;
    }
  }
  result.mixedDiagnostics = mixed_.diagnostics();
  result.mixedCanRestore = mixed_.canRestore();
  result.mixedSlopeMatching = mixedSlopeMatching_;
  result.mixedEndpointCurvature = mixedEndpointCurvature_;
  result.mixedDirty = mixed_.isDirty();

  result.cpMachNumber = cpMachNumber_;
  InverseCpConversionContext context;
  context.machNumber = cpMachNumber_;
  const Result<FullInverseCpSnapshot> fullCp = full_.cpSnapshot(context);
  if (fullCp.isOk()) {
    lastFullCpSnapshot_ = fullCp.value();
  } else {
    result.cpSnapshotError = fullCp.error().message;
  }
  const Result<MixedInverseCpSnapshot> mixedCp = mixed_.cpSnapshot(context);
  if (mixedCp.isOk()) {
    lastMixedCpSnapshot_ = mixedCp.value();
  } else if (result.cpSnapshotError.empty()) {
    result.cpSnapshotError = mixedCp.error().message;
  }
  result.fullCpSnapshot = lastFullCpSnapshot_;
  result.mixedCpSnapshot = lastMixedCpSnapshot_;

  return Result<InverseWorkerSnapshot>::ok(std::move(result));
}

Result<InverseWorkerSnapshot> GuiInverseDesignWorker::adoptSetup(
    InverseWorkerSetup setup) {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }

  InverseCpConversionContext context;
  context.machNumber = setup.cpConversionMachNumber;
  const Result<double> machCheck =
      incompressibleQMagnitudeFromCp(0.0, context);
  if (machCheck.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(machCheck.error());
  }

  FullInverseDesignWorkspace fullCandidate;
  const Result<void> fullAdopted = fullCandidate.adopt(
      FullInverseDesignSetup{setup.geometry, setup.paneling,
                             setup.fullInverseOperatingAlphaDegrees});
  if (fullAdopted.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(fullAdopted.error());
  }

  MixedInverseDesignWorkspace mixedCandidate;
  const Result<void> mixedAdopted = mixedCandidate.adopt(
      MixedInverseDesignSetup{setup.geometry, setup.paneling,
                              setup.mixedInverseAlphaDegrees});
  if (mixedAdopted.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(mixedAdopted.error());
  }

  if (setup.fullInitialCpTarget.has_value()) {
    const Result<void> seeded = fullCandidate.seedInitialCpTarget(
        *setup.fullInitialCpTarget, context, setup.fullInitialTargetMode);
    if (seeded.isErr()) {
      return Result<InverseWorkerSnapshot>::fail(seeded.error());
    }
  }

  full_ = std::move(fullCandidate);
  mixed_ = std::move(mixedCandidate);
  mixedSlopeMatching_ = false;
  mixedEndpointCurvature_ = false;
  cpMachNumber_ = setup.cpConversionMachNumber;
  lastFullCpSnapshot_.reset();
  lastMixedCpSnapshot_.reset();
  return snapshot();
}

Result<InverseWorkerSnapshot> GuiInverseDesignWorker::resetMode(int mode) {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  Result<void> result = Result<void>::ok();
  if (mode == 0) {
    result = full_.resetToSource();
  } else {
    result = mixed_.resetToSource();
    if (result.isOk()) {
      mixedSlopeMatching_ = false;
      mixedEndpointCurvature_ = false;
    }
  }
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot>
GuiInverseDesignWorker::setFullDesignDefinition(
    const FullInverseDesignDefinition& definition) {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result = full_.setDesignDefinition(definition);
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot>
GuiInverseDesignWorker::setFullCpDesignTarget(
    const InverseCpTarget& target) {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  InverseCpConversionContext context;
  context.machNumber = cpMachNumber_;
  const Result<void> result = full_.setCpDesignTarget(target, context);
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot>
GuiInverseDesignWorker::setFullOperatingSpecification(
    InverseOperatingSpecificationKind kind,
    const std::vector<double>& values) {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result =
      full_.setOperatingSpecification(kind, values);
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot>
GuiInverseDesignWorker::resetFullTargetToCurrent() {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result = full_.resetDesignDistributionToCurrent();
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot> GuiInverseDesignWorker::setFullSymmetry(
    bool enabled) {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result = full_.setSymmetry(enabled);
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot> GuiInverseDesignWorker::setFullTrailingEdgeGap(
    double dx, double dy) {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result = full_.setTrailingEdgeGap(dx, dy);
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot>
GuiInverseDesignWorker::setFullTrailingEdgeAngle(double degrees) {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result = full_.setTrailingEdgeAngle(degrees);
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot> GuiInverseDesignWorker::setFullSlopeMatching(
    bool enabled) {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result = full_.setSlopeMatching(enabled);
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot> GuiInverseDesignWorker::setFullTargetSegment(
    std::size_t firstIndex, std::size_t lastIndex) {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result =
      full_.setTargetSegment(firstIndex, lastIndex);
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot>
GuiInverseDesignWorker::clearFullTargetSegment() {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result = full_.clearTargetSegment();
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot>
GuiInverseDesignWorker::smoothFullTargetSegment() {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result = full_.smoothTargetSegment();
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot>
GuiInverseDesignWorker::applyFullTargetFilter() {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result = full_.applyTargetFilter();
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<MixedInverseCpRegionMapping>
GuiInverseDesignWorker::mixedCpRegionMapping(
    const InverseCpRegion& region) const {
  return mixed_.cpRegionMapping(region);
}

Result<InverseWorkerSnapshot>
GuiInverseDesignWorker::setMixedCpTargetRegion(
    const InverseCpTarget& target, const InverseCpRegion& region) {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  InverseCpConversionContext context;
  context.machNumber = cpMachNumber_;
  const Result<MixedInverseCpRegionMapping> result =
      mixed_.setCpTargetRegion(target, region, context);
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot>
GuiInverseDesignWorker::extendMixedCpTargetRegion(
    const InverseCpTarget& target, const InverseCpRegion& region) {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  InverseCpConversionContext context;
  context.machNumber = cpMachNumber_;
  const Result<MixedInverseCpRegionMapping> result =
      mixed_.extendCpTargetRegion(target, region, context);
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot>
GuiInverseDesignWorker::resetMixedCpTargetToCurrent() {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result =
      mixed_.resetCpTargetToCurrentDistribution();
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot>
GuiInverseDesignWorker::markCleanMode(int mode) {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result =
      mode == 0 ? full_.markClean() : mixed_.markClean();
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot>
GuiInverseDesignWorker::setMixedTargetDistribution(
    const InverseTargetDistribution& target) {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result = mixed_.setTargetDistribution(target);
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot>
GuiInverseDesignWorker::resetMixedTargetToCurrent() {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result = mixed_.resetTargetToCurrentDistribution();
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot>
GuiInverseDesignWorker::setMixedTargetSegment(std::size_t firstIndex,
                                              std::size_t lastIndex) {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result =
      mixed_.setTargetSegment(firstIndex, lastIndex);
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot>
GuiInverseDesignWorker::clearMixedTargetSegment() {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result = mixed_.clearTargetSegment();
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot>
GuiInverseDesignWorker::smoothMixedTargetSegment() {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result = mixed_.smoothTargetSegment();
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<InverseWorkerSnapshot>
GuiInverseDesignWorker::setMixedSlopeMatching(bool enabled) {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result = mixed_.setSlopeMatching(enabled);
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  mixedSlopeMatching_ = enabled;
  return snapshot();
}

Result<InverseWorkerSnapshot>
GuiInverseDesignWorker::setMixedEndpointCurvatureConstraint(bool enabled) {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result =
      mixed_.setEndpointCurvatureConstraint(enabled);
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  mixedEndpointCurvature_ = enabled;
  return snapshot();
}

Result<InverseWorkerSnapshot>
GuiInverseDesignWorker::restoreMixedBeforeLastExecute() {
  if (jobActive()) {
    return Result<InverseWorkerSnapshot>::fail(busyError());
  }
  const Result<void> result = mixed_.restoreBeforeLastExecute();
  if (result.isErr()) {
    return Result<InverseWorkerSnapshot>::fail(result.error());
  }
  return snapshot();
}

Result<std::vector<FullInverseCoefficientRow>>
GuiInverseDesignWorker::coefficientSpectrum() const {
  if (jobActive()) {
    return Result<std::vector<FullInverseCoefficientRow>>::fail(
        busyError());
  }
  return full_.coefficientSpectrum();
}

void GuiInverseDesignWorker::requestCancellation() noexcept {
  cancellation_.requestCancellation();
}

void GuiInverseDesignWorker::runFullExecute(qulonglong jobId) {
  if (jobActive()) {
    Q_EMIT jobFinished(jobId, false, busyError(),
                       snapshot().value());
    return;
  }
  jobActive_ = true;
  InverseExecutionControl control;
  control.cancellation = &cancellation_;
  control.progress = [this, jobId](const InverseIterationProgress& p) {
    Q_EMIT jobProgress(jobId, InverseJobProgress{jobId, p});
  };
  try {
    const Result<FullInverseDesignResult> result =
        full_.execute(control);
    jobActive_ = false;
    cancellation_.reset();
    if (result.isErr()) {
      Q_EMIT jobFinished(jobId, false, result.error(),
                         snapshot().value());
      return;
    }
    Q_EMIT jobFinished(jobId, true, Error{}, snapshot().value());
  } catch (...) {
    jobActive_ = false;
    cancellation_.reset();
    Q_EMIT jobFinished(jobId, false, exceptionError(),
                       snapshot().value());
  }
}

void GuiInverseDesignWorker::runFullPerturbAndExecute(
    qulonglong jobId, std::size_t modeIndex, double realIncrement,
    double imaginaryIncrement) {
  if (jobActive()) {
    Q_EMIT jobFinished(jobId, false, busyError(),
                       snapshot().value());
    return;
  }
  jobActive_ = true;
  InverseExecutionControl control;
  control.cancellation = &cancellation_;
  control.progress = [this, jobId](const InverseIterationProgress& p) {
    Q_EMIT jobProgress(jobId, InverseJobProgress{jobId, p});
  };
  try {
    const Result<FullInverseDesignResult> result =
        full_.perturbAndExecute(modeIndex, realIncrement,
                                imaginaryIncrement, control);
    jobActive_ = false;
    cancellation_.reset();
    if (result.isErr()) {
      Q_EMIT jobFinished(jobId, false, result.error(),
                         snapshot().value());
      return;
    }
    Q_EMIT jobFinished(jobId, true, Error{}, snapshot().value());
  } catch (...) {
    jobActive_ = false;
    cancellation_.reset();
    Q_EMIT jobFinished(jobId, false, exceptionError(),
                       snapshot().value());
  }
}

void GuiInverseDesignWorker::runMixedExecute(qulonglong jobId,
                                            std::size_t maxIterations) {
  if (jobActive()) {
    Q_EMIT jobFinished(jobId, false, busyError(), snapshot().value());
    return;
  }
  jobActive_ = true;
  InverseExecutionControl control;
  control.cancellation = &cancellation_;
  control.progress = [this, jobId](const InverseIterationProgress& p) {
    Q_EMIT jobProgress(jobId, InverseJobProgress{jobId, p});
  };
  try {
    const Result<MixedInverseDesignResult> result =
        mixed_.execute(maxIterations, control);
    jobActive_ = false;
    cancellation_.reset();
    if (result.isErr()) {
      Q_EMIT jobFinished(jobId, false, result.error(),
                         snapshot().value());
      return;
    }
    Q_EMIT jobFinished(jobId, true, Error{}, snapshot().value());
  } catch (...) {
    jobActive_ = false;
    cancellation_.reset();
    Q_EMIT jobFinished(jobId, false, exceptionError(),
                       snapshot().value());
  }
}

}  // namespace xfoil::gui

// End: src/gui/worker/GuiInverseDesignWorker.cpp
