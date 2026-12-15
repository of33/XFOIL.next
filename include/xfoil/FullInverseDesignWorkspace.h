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

// File: include/xfoil/FullInverseDesignWorkspace.h
// Public owning Full Inverse (MDES) design workspace. It contains the source
// geometry, explicit paneling options, an independent internal panel contour
// and the canonical MDES mapping state, the design definition, the optional
// result geometry and a clean checkpoint. It exposes the historical
// INIT/QSET/AQ-CQ/SYMM/TGAP/TANG/MARK/SMOO/FILT/SLOP/EXEC/PERT operations as
// atomic value operations and the Cn coefficient dump as an owning report; it
// exposes no raw circle arrays, mapping coefficients, session state, file I/O,
// console I/O or GUI state.
//
// The workspace is independent of XFoilSession, the Geometry Design and Camber
// Design workspaces and the optional Qt widgets. No Mixed Inverse (QDES) API,
// cancellation, widget or host transfer is part of this type.

#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "xfoil/Export.h"
#include "xfoil/InverseCpConversion.h"
#include "xfoil/InverseDesignData.h"
#include "xfoil/Result.h"
#include "xfoil/SessionOptions.h"
#include "xfoil/geometry/AirfoilGeometry.h"

namespace xfoil {

// Owning setup for a Full Inverse design workspace adoption. The geometry is
// unpaneled; the workspace creates its own independent panel contour with
// exactly these options. No analysis configuration, operating point, target
// distribution or file origin is part of the setup.
struct FullInverseDesignSetup {
  geometry::AirfoilGeometry geometry;
  PanelingOptions paneling;
  // Optional explicit operating alpha used only to initialize the inverse
  // operating state, so its current/target Cp reflects the adopted operating
  // point. When absent, the canonical default operating state is used.
  std::optional<double> operatingAlphaDegrees;
};

// Initial Full target choice for an Analysis-Cp transfer. The default keeps
// the workspace's own initialized source Qspec, so an unchanged Cp reproduces
// the source geometry exactly. `transferredCp` instead converts the supplied
// Cp target (e.g. an original viscous Cp) and uses it as the design target,
// leaving the current Qspec untouched.
enum class FullInverseInitialTarget { currentQspec, transferredCp };

// One row of the owning Cn/PIQ coefficient spectrum (historical DUMP report).
// mode is the Fortran index m (0-based, m = 0..mc for Cn and m = 1..nc for
// PIQ). Values are dimensionless mapping coefficients; no file text is
// included.
struct FullInverseCoefficientRow {
  std::size_t mode{};
  double cnReal{};
  double cnImag{};
  double piqReal{};
  double piqImag{};
};

// Owning Cp view of an initialized Full Inverse (MDES) workspace. current is
// the Cp of the captured current Q; effectiveTarget is the Cp of the
// effective target distribution (the active design Q, or the effective
// operating column while the design input is superseded). Both are
// compressible CPCALC-domain Cp curves with separate ascending upper/lower
// sides. stagnation is the canonical current-Q stagnation anchor. The value
// is computed for an explicit Mach context, owns all data and carries no
// circle/spline/panel reference, result, GUI or draft state.
struct FullInverseCpSnapshot {
  InverseCpTarget current;
  InverseCpTarget effectiveTarget;
  InverseCpStagnationAnchor stagnation;
  FullInverseDesignInputState designInputState{
      FullInverseDesignInputState::active};
};

class XFOIL_API FullInverseDesignWorkspace {
 public:
  FullInverseDesignWorkspace();
  ~FullInverseDesignWorkspace();

  FullInverseDesignWorkspace(FullInverseDesignWorkspace&&) noexcept;
  FullInverseDesignWorkspace& operator=(FullInverseDesignWorkspace&&) noexcept;

  FullInverseDesignWorkspace(const FullInverseDesignWorkspace&) = delete;
  FullInverseDesignWorkspace& operator=(const FullInverseDesignWorkspace&) =
      delete;

  // Adopts an owning source geometry and explicit paneling options. The
  // caller's values are copied; the workspace never retains a reference. On
  // success the source is stored, an independent panel contour is generated,
  // the canonical MDES state is initialized, the target distribution is
  // initialized to the current Q, no result exists and the workspace is clean.
  // On failure the previous workspace state is unchanged. The operation does
  // not normalize, reorient, close the trailing edge or run an analysis.
  [[nodiscard]]
  Result<void> adopt(FullInverseDesignSetup setup);

  [[nodiscard]]
  bool hasGeometry() const noexcept;

  // Const lifetime-bound view of the owning source geometry. Empty when no
  // geometry has been adopted.
  [[nodiscard]]
  const geometry::AirfoilGeometry& sourceGeometry() const noexcept;

  // Owning copy of the explicit paneling options used by the workspace.
  [[nodiscard]]
  PanelingOptions panelingOptions() const;

  // Owning current Q distribution (the captured current velocity ratio on the
  // internal SSPEC grid). Empty for an empty workspace.
  [[nodiscard]]
  InverseTargetDistribution currentDistribution() const;

  // Owning canonical design definition: the authoritative user design
  // distribution on the internal SSPEC grid, the global operating kind and one
  // to five canonical operating values. The design distribution is the
  // CNCALC input, not a QSPCIR-derived operating column. Empty for an empty
  // workspace.
  [[nodiscard]]
  FullInverseDesignDefinition designDefinition() const;

  // Owning read-only snapshot of the Qspec columns derived by QSPCIR from the
  // compiled shape state and the operating values. These are operating-point
  // distributions, not design inputs.
  [[nodiscard]]
  FullInverseOperatingSnapshot derivedOperatingDistributions() const;

  // Status of the stored design distribution relative to the compiled state.
  [[nodiscard]]
  FullInverseDesignInputState designInputState() const noexcept;

  // Owning effective operating distribution: the first QSPCIR column for the
  // first operating value. Absent for an empty/uninitialized workspace. This is
  // operating-point dependent and never the design input.
  [[nodiscard]]
  std::optional<FullInverseOperatingDistribution>
  effectiveOperatingDistribution() const;

  // Owning Cp view of the current Q and the effective target for an explicit
  // Mach context. Read-only; it changes no dirty, result, CN or mapping state.
  // The internal sampling grid is built from the canonical SSPEC/XSPOC/current
  // Q/stagnation state; the shared geometric leading-edge node is represented
  // at x/c = 0 on both side curves.
  [[nodiscard]]
  Result<FullInverseCpSnapshot> cpSnapshot(
      const InverseCpConversionContext& context) const;

  // Sets a complete full-profile Cp target as the canonical design Q. The
  // current MDES sampling grid supplies SSPEC, x/c and the signed-Q sign
  // contract; the target is converted with the INV-Cp1 Cp -> Q contract and
  // compiled through the same atomic path as setDesignDefinition(). The
  // existing operating kind and values are preserved. It does not execute,
  // transfer or touch GUI/file state.
  [[nodiscard]]
  Result<void> setCpDesignTarget(
      const InverseCpTarget& target,
      const InverseCpConversionContext& context);

  // Seeds the initial Full target from one owning Analysis Cp. With
  // `currentQspec` the workspace's initialized source Qspec becomes the target
  // (Current == Target, exact reproduction); with `transferredCp` the supplied
  // Cp is converted and becomes the target while the current Q stays. The
  // clean checkpoint is updated so this is an initial state, not a user edit.
  // No execute, result or host transfer is performed.
  [[nodiscard]]
  Result<void> seedInitialCpTarget(
      const InverseCpTarget& target,
      const InverseCpConversionContext& context,
      FullInverseInitialTarget initialTarget =
          FullInverseInitialTarget::currentQspec);

  // Operating-only update: re-runs QSPCIR from the existing compiled CN state.
  // The design distribution, CN/PIQ, mapping and existing result are unchanged.
  [[nodiscard]]
  Result<void> setOperatingSpecification(
      InverseOperatingSpecificationKind kind,
      std::span<const double> values);

  // Explicitly adopts the current effective operating distribution as the new
  // design distribution and recompiles CN. This is never automatic.
  [[nodiscard]]
  Result<void> useEffectiveOperatingDistributionAsDesign();

  // Effective 0-based inclusive smoothing target segment on the internal
  // canonical grid. The default is the full range.
  [[nodiscard]]
  InverseTargetSegment targetSegment() const;

  [[nodiscard]]
  bool hasResult() const noexcept;

  // Owning copy of the current result (geometry plus diagnostics), if any. The
  // value remains valid after the workspace is destroyed or moved.
  [[nodiscard]]
  std::optional<FullInverseDesignResult> result() const;

  // Current diagnostics (notRun when no result exists).
  [[nodiscard]]
  FullInverseDiagnostics diagnostics() const;

  // True when the complete dirty-relevant workspace state differs from the
  // clean checkpoint. An empty workspace is clean.
  [[nodiscard]]
  bool isDirty() const;

  // Replaces the complete design definition atomically. The definition holds
  // one design distribution, one global operating kind and one to five
  // operating values; the core maps every operating value through the one
  // shared shape state. A previous result and its diagnostics are invalidated
  // on success.
  [[nodiscard]]
  Result<void> setDesignDefinition(
      const FullInverseDesignDefinition& definition);

  // Historical QSET: resets the design distribution to the current Q and keeps
  // the operating kind and values. Invalidates the previous result.
  [[nodiscard]]
  Result<void> resetDesignDistributionToCurrent();

  // Historical SYMM: enables or disables symmetry forcing. Invalidates the
  // previous result on a change.
  [[nodiscard]]
  Result<void> setSymmetry(bool enabled);

  // Historical TGAP: sets the complex trailing-edge gap components (dx, dy) in
  // chord units. Invalidates the previous result on success.
  [[nodiscard]]
  Result<void> setTrailingEdgeGap(double dx, double dy);

  // Historical TANG: sets the trailing-edge angle in degrees. Invalidates the
  // previous result on success.
  [[nodiscard]]
  Result<void> setTrailingEdgeAngle(double degrees);

  // Historical MARK: sets the 0-based inclusive smoothing target segment on
  // the internal canonical grid. Distinct bounds within 0..nsp-1 are required.
  [[nodiscard]]
  Result<void> setTargetSegment(std::size_t firstIndex,
                                std::size_t lastIndex);

  // Restores the full-range default smoothing segment (0..nsp-1).
  [[nodiscard]]
  Result<void> clearTargetSegment();

  // Historical SMOO: smooths the first target column inside the target segment
  // with the canonical kernel. Invalidates the previous result on success.
  [[nodiscard]]
  Result<void> smoothTargetSegment();

  // Historical FILT: applies the canonical fixed Hanning filter to the Cn
  // coefficients. Invalidates the previous result on success.
  [[nodiscard]]
  Result<void> applyTargetFilter();

  // Historical SLOP: enables or disables tangent endpoint matching for a later
  // modified target segment. Does not change the current result. The setting is
  // dirty-relevant.
  [[nodiscard]]
  Result<void> setSlopeMatching(bool enabled);

  // Historical DUMP as an owning read-only report. The operation changes no
  // workspace state and does not affect dirty.
  [[nodiscard]]
  Result<std::vector<FullInverseCoefficientRow>> coefficientSpectrum() const;

  // Historical PERT followed by the canonical Full Inverse execution. The
  // perturbation is applied to a candidate state only; on any failure the
  // coefficient state, result and workspace are unchanged. modeIndex is the
  // public 0-based coefficient index (0..mc-1); it is converted to the internal
  // 1-based mode. On success the result is stored and returned.
  [[nodiscard]]
  Result<FullInverseDesignResult> perturbAndExecute(
      std::size_t modeIndex, double realIncrement, double imaginaryIncrement);

  // Cancellable PERT + execution. Cancellation is checked before the first
  // iteration, between completed iterations and before the final commit; a
  // cancelled call leaves the complete workspace unchanged and returns the
  // structured cancellation error. Cancellation error contract:
  // ErrorCategory::cancelled, code "analysis.cancelled", context "inverse".
  // Progress is reported after each completed MAPGEN iteration.
  [[nodiscard]]
  Result<FullInverseDesignResult> perturbAndExecute(
      std::size_t modeIndex, double realIncrement, double imaginaryIncrement,
      const InverseExecutionControl& control);

  // Historical EXEC: runs MAPGEN on a candidate state, owns the generated
  // buffer geometry as the result and stores it. A converged and a complete
  // not-converged run both produce a result; the status is carried in the
  // diagnostics. No PANE, re-paneling, analysis start or host transfer occurs.
  [[nodiscard]]
  Result<FullInverseDesignResult> execute();

  // Cancellable EXEC. Cancellation is checked before the first iteration,
  // between completed MAPGEN iterations and before the final commit; a
  // cancelled call leaves the complete workspace unchanged and returns the
  // structured cancellation error. Cancellation error contract:
  // ErrorCategory::cancelled, code "analysis.cancelled", context "inverse".
  // Progress is reported after each completed MAPGEN iteration (iteration,
  // dcnMax residual, convergence state); the fixed MAPGEN limit is not
  // reported as a caller limit.
  [[nodiscard]]
  Result<FullInverseDesignResult> execute(
      const InverseExecutionControl& control);

  // Records the complete current dirty-relevant state as the clean checkpoint.
  // Source, design definition and result are unchanged.
  [[nodiscard]]
  Result<void> markClean();

  // Rebuilds the panel contour, MDES state and initial target from the
  // unchanged source and stored paneling options, removes the result and
  // establishes a clean checkpoint. This is a source reset, not an undo.
  [[nodiscard]]
  Result<void> resetToSource();

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace xfoil

// End: include/xfoil/FullInverseDesignWorkspace.h
