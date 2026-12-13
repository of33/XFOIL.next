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

// File: src/gui/worker/GuiInverseDesignWorker.h
// Internal worker owning the canonical Full and Mixed inverse workspaces.
// The GUI thread receives only owning snapshots and queued job results.

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include <QMetaType>
#include <QObject>

#include "xfoil/CancellationToken.h"
#include "xfoil/FullInverseDesignWorkspace.h"
#include "xfoil/InverseDesignData.h"
#include "xfoil/MixedInverseDesignWorkspace.h"
#include "xfoil/Result.h"
#include "xfoil/SessionOptions.h"
#include "xfoil/geometry/AirfoilGeometry.h"

namespace xfoil::gui {

struct InverseWorkerSetup {
  geometry::AirfoilGeometry geometry;
  PanelingOptions paneling;
  double mixedInverseAlphaDegrees{};
  std::optional<double> fullInverseOperatingAlphaDegrees;
  // Optional owning Analysis Cp used to seed the Full current and initial
  // target atomically during adoption.
  std::optional<InverseCpTarget> fullInitialCpTarget;
  FullInverseInitialTarget fullInitialTargetMode{
      FullInverseInitialTarget::currentQspec};
  double cpConversionMachNumber{};
};

// Owning presentation state for both independent inverse workspaces.
struct InverseWorkerSnapshot {
  bool hasGeometry{false};

  geometry::AirfoilGeometry fullSource;
  bool fullHasResult{false};
  geometry::AirfoilGeometry fullResult;
  FullInverseDesignDefinition fullDefinition;
  InverseTargetDistribution fullCurrent;
  InverseTargetSegment fullSegment{};
  bool fullHasSegment{false};
  FullInverseDiagnostics fullDiagnostics;
  bool fullDirty{false};
  FullInverseDesignInputState fullInputState{
      FullInverseDesignInputState::active};

  geometry::AirfoilGeometry mixedSource;
  geometry::AirfoilGeometry mixedWorking;
  InverseTargetDistribution mixedTarget;
  InverseTargetDistribution mixedCurrent;
  std::optional<InverseTargetSegment> mixedSegment;
  bool mixedHasResult{false};
  geometry::AirfoilGeometry mixedResult;
  MixedInverseDiagnostics mixedDiagnostics;
  bool mixedCanRestore{false};
  bool mixedSlopeMatching{false};
  bool mixedEndpointCurvature{false};
  bool mixedDirty{false};

  double cpMachNumber{};
  std::optional<FullInverseCpSnapshot> fullCpSnapshot;
  std::optional<MixedInverseCpSnapshot> mixedCpSnapshot;
  std::string cpSnapshotError;
};

struct InverseJobProgress {
  qulonglong jobId{};
  InverseIterationProgress progress;
};

class GuiInverseDesignWorker : public QObject {
  Q_OBJECT

 public:
  explicit GuiInverseDesignWorker(QObject* parent = nullptr);
  ~GuiInverseDesignWorker() override;

  GuiInverseDesignWorker(const GuiInverseDesignWorker&) = delete;
  GuiInverseDesignWorker& operator=(const GuiInverseDesignWorker&) = delete;

  [[nodiscard]]
  Result<InverseWorkerSnapshot> adoptSetup(InverseWorkerSetup setup);
  [[nodiscard]]
  Result<InverseWorkerSnapshot> snapshot();
  [[nodiscard]]
  Result<InverseWorkerSnapshot> resetMode(int mode);
  [[nodiscard]]
  Result<InverseWorkerSnapshot> markCleanMode(int mode);
  [[nodiscard]]
  Result<InverseWorkerSnapshot> setFullDesignDefinition(
      const FullInverseDesignDefinition& definition);
  [[nodiscard]]
  Result<InverseWorkerSnapshot> setFullCpDesignTarget(
      const InverseCpTarget& target);
  [[nodiscard]]
  Result<InverseWorkerSnapshot> setFullOperatingSpecification(
      InverseOperatingSpecificationKind kind,
      const std::vector<double>& values);
  [[nodiscard]]
  Result<InverseWorkerSnapshot> resetFullTargetToCurrent();
  [[nodiscard]]
  Result<InverseWorkerSnapshot> setFullSymmetry(bool enabled);
  [[nodiscard]]
  Result<InverseWorkerSnapshot> setFullTrailingEdgeGap(double dx,
                                                       double dy);
  [[nodiscard]]
  Result<InverseWorkerSnapshot> setFullTrailingEdgeAngle(double degrees);
  [[nodiscard]]
  Result<InverseWorkerSnapshot> setFullSlopeMatching(bool enabled);
  [[nodiscard]]
  Result<InverseWorkerSnapshot> setFullTargetSegment(
      std::size_t firstIndex, std::size_t lastIndex);
  [[nodiscard]]
  Result<InverseWorkerSnapshot> clearFullTargetSegment();
  [[nodiscard]]
  Result<InverseWorkerSnapshot> smoothFullTargetSegment();
  [[nodiscard]]
  Result<InverseWorkerSnapshot> applyFullTargetFilter();
  [[nodiscard]]
  Result<std::vector<FullInverseCoefficientRow>>
  coefficientSpectrum() const;

  [[nodiscard]]
  Result<MixedInverseCpRegionMapping> mixedCpRegionMapping(
      const InverseCpRegion& region) const;
  [[nodiscard]]
  Result<InverseWorkerSnapshot> setMixedCpTargetRegion(
      const InverseCpTarget& target, const InverseCpRegion& region);
  [[nodiscard]]
  Result<InverseWorkerSnapshot> extendMixedCpTargetRegion(
      const InverseCpTarget& target, const InverseCpRegion& region);
  [[nodiscard]]
  Result<InverseWorkerSnapshot> resetMixedCpTargetToCurrent();
  [[nodiscard]]
  Result<InverseWorkerSnapshot> setMixedTargetDistribution(
      const InverseTargetDistribution& target);
  [[nodiscard]]
  Result<InverseWorkerSnapshot> resetMixedTargetToCurrent();
  [[nodiscard]]
  Result<InverseWorkerSnapshot> setMixedTargetSegment(
      std::size_t firstIndex, std::size_t lastIndex);
  [[nodiscard]]
  Result<InverseWorkerSnapshot> clearMixedTargetSegment();
  [[nodiscard]]
  Result<InverseWorkerSnapshot> smoothMixedTargetSegment();
  [[nodiscard]]
  Result<InverseWorkerSnapshot> setMixedSlopeMatching(bool enabled);
  [[nodiscard]]
  Result<InverseWorkerSnapshot> setMixedEndpointCurvatureConstraint(
      bool enabled);
  [[nodiscard]]
  Result<InverseWorkerSnapshot> restoreMixedBeforeLastExecute();

  void requestCancellation() noexcept;

 public slots:
  void runFullExecute(qulonglong jobId);
  void runFullPerturbAndExecute(qulonglong jobId, std::size_t modeIndex,
                                double realIncrement,
                                double imaginaryIncrement);
  void runMixedExecute(qulonglong jobId, std::size_t maxIterations);

 signals:
  void jobFinished(qulonglong jobId, bool success, xfoil::Error error,
                   xfoil::gui::InverseWorkerSnapshot snapshot);
  void jobProgress(qulonglong jobId,
                   xfoil::gui::InverseJobProgress progress);

 private:
  [[nodiscard]]
  bool jobActive() const noexcept {
    return jobActive_;
  }
  FullInverseDesignWorkspace full_;
  MixedInverseDesignWorkspace mixed_;
  CancellationToken cancellation_;
  bool jobActive_{false};
  bool mixedSlopeMatching_{false};
  bool mixedEndpointCurvature_{false};
  double cpMachNumber_{};
  std::optional<FullInverseCpSnapshot> lastFullCpSnapshot_;
  std::optional<MixedInverseCpSnapshot> lastMixedCpSnapshot_;
};

}  // namespace xfoil::gui

Q_DECLARE_METATYPE(xfoil::gui::InverseWorkerSnapshot)
Q_DECLARE_METATYPE(xfoil::gui::InverseJobProgress)

// End: src/gui/worker/GuiInverseDesignWorker.h
