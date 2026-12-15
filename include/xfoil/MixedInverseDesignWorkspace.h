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

// File: include/xfoil/MixedInverseDesignWorkspace.h
// Public owning Mixed Inverse (QDES) design workspace. It contains the source
// geometry, explicit paneling options and alpha, an independent internal panel
// contour and the canonical QDES/SPECAL state, one target Q distribution, the
// working geometry, a one-step execute-restore checkpoint and a clean
// checkpoint. It exposes the historical QSET/MARK/SMOO/SLOP/CPXX/EXEC/REST
// operations as atomic value operations; it exposes no raw Jacobian/matrix
// arrays, qdof/psio, session state, file I/O, console I/O or GUI state.
//
// The workspace is independent of XFoilSession, the Geometry Design, Camber
// Design and Full Inverse workspaces and the optional Qt widgets. No
// cancellation, progress, widget or host transfer is part of this type.

#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <vector>

#include "xfoil/Export.h"
#include "xfoil/InverseCpConversion.h"
#include "xfoil/InverseDesignData.h"
#include "xfoil/Result.h"
#include "xfoil/SessionOptions.h"
#include "xfoil/geometry/AirfoilGeometry.h"

namespace xfoil {

// Owning setup for a Mixed Inverse design workspace adoption. The geometry is
// unpaneled; the workspace creates its own independent panel contour with
// exactly these options and runs the canonical inviscid SPECAL point at the
// explicit alpha. No analysis configuration, Reynolds number, Ncrit,
// transition setting or target distribution is part of the setup.
struct MixedInverseDesignSetup {
  geometry::AirfoilGeometry geometry;
  PanelingOptions paneling;
  double alphaDegrees{};
};

// One resolved selected-region Cp edit on the Mixed/QDES panel grid. The
// requested region is echoed unchanged; the target segment uses 0-based
// inclusive current panel-contour indices. resolvedStartXOverChord /
// resolvedEndXOverChord are the canonical min/max x/c of the selected panel
// points, in [0,1].
struct MixedInverseCpRegionMapping {
  InverseCpRegion requestedRegion;
  InverseTargetSegment targetSegment;
  double resolvedStartXOverChord{};
  double resolvedEndXOverChord{};
};

// Owning Cp view of the current QDES state and the active target region.
// current is the current signed Q presented on the canonical Cp sampling
// grid; target is the user target inside the selected region with the
// current Cp outside. stagnation carries the canonical stagnation anchor.
// targetSegment is present exactly when a target segment is marked.
struct MixedInverseCpSnapshot {
  InverseCpTarget current;
  InverseCpTarget target;
  InverseCpStagnationAnchor stagnation;
  std::optional<InverseTargetSegment> targetSegment;
  // Side of the existing target segment, derived from the canonical panel
  // sampling state. Absent when no segment exists or when the segment side is
  // not unambiguous; the latter is rejected by cumulative edits.
  std::optional<InverseCpSide> targetSegmentSide;
};

class XFOIL_API MixedInverseDesignWorkspace {
 public:
  MixedInverseDesignWorkspace();
  ~MixedInverseDesignWorkspace();

  MixedInverseDesignWorkspace(MixedInverseDesignWorkspace&&) noexcept;
  MixedInverseDesignWorkspace& operator=(MixedInverseDesignWorkspace&&) noexcept;

  MixedInverseDesignWorkspace(const MixedInverseDesignWorkspace&) = delete;
  MixedInverseDesignWorkspace& operator=(const MixedInverseDesignWorkspace&) =
      delete;

  // Adopts an owning source geometry, explicit paneling options and alpha.
  // The internal panel contour is generated with exactly these options, alpha
  // is set and the canonical inviscid SPECAL/QDES state is initialized. The
  // target distribution is initialized to the current Q, no segment and no
  // result exist, no restore point exists, and the workspace is clean. On
  // failure the previous workspace state is unchanged.
  [[nodiscard]]
  Result<void> adopt(MixedInverseDesignSetup setup);

  [[nodiscard]]
  bool hasGeometry() const noexcept;

  [[nodiscard]]
  const geometry::AirfoilGeometry& sourceGeometry() const noexcept;

  // Owning copy of the current working geometry (the current panel contour).
  [[nodiscard]]
  geometry::AirfoilGeometry workingGeometry() const;

  [[nodiscard]]
  PanelingOptions panelingOptions() const;

  [[nodiscard]]
  double alphaDegrees() const noexcept;

  // Owning current Q distribution on the current panel grid.
  [[nodiscard]]
  InverseTargetDistribution currentDistribution() const;

  // Owning target Q distribution. After adoption it equals the current
  // distribution; after edits, execute and restore it keeps its own grid.
  [[nodiscard]]
  InverseTargetDistribution targetDistribution() const;

  // Present only while a target segment is marked.
  [[nodiscard]]
  std::optional<InverseTargetSegment> targetSegment() const;

  // Owning Cp view on the canonical mixed sampling grid. Pure; no mutation.
  [[nodiscard]]
  Result<MixedInverseCpSnapshot> cpSnapshot(
      const InverseCpConversionContext& context) const;

  // Resolves one selected upper/lower x/c region against the current panel
  // grid, without mutation: the existing panel points whose x/c falls in the
  // canonical region and their 0-based inclusive segment.
  [[nodiscard]]
  Result<MixedInverseCpRegionMapping> cpRegionMapping(
      const InverseCpRegion& region) const;

  // Converts the user target inside the selected region to Q, keeps the
  // current Q exactly outside the resolved segment and atomically applies the
  // target distribution and target segment. On any error nothing changes.
  [[nodiscard]]
  Result<MixedInverseCpRegionMapping> setCpTargetRegion(
      const InverseCpTarget& target, const InverseCpRegion& region,
      const InverseCpConversionContext& context);

  // Cumulative selected-region edit. Without an existing target segment it
  // behaves like setCpTargetRegion(). With an existing segment on the same
  // side, keeps the existing target outside the new region, applies the new
  // target inside it, and extends the segment to the union of both index
  // ranges. A segment on the other side or an ambiguous segment side is an
  // error and leaves the workspace completely unchanged. No execute, geometry
  // transfer, or automatic reset is performed.
  [[nodiscard]]
  Result<MixedInverseCpRegionMapping> extendCpTargetRegion(
      const InverseCpTarget& target, const InverseCpRegion& region,
      const InverseCpConversionContext& context);

  [[nodiscard]]
  bool hasResult() const noexcept;

  [[nodiscard]]
  std::optional<MixedInverseDesignResult> result() const;

  [[nodiscard]]
  MixedInverseDiagnostics diagnostics() const;

  // True after a successful execute until a one-step restore (or a
  // design-state change) consumes the checkpoint.
  [[nodiscard]]
  bool canRestore() const noexcept;

  [[nodiscard]]
  bool isDirty() const;

  // Replaces the complete target Q distribution atomically. The target must
  // use exactly the workspace's current target grid (the point count and
  // normalized-arc-length values obtained from targetDistribution()), with
  // finite incompressible velocity-ratio values. It is not resampled and no
  // Analysis-Cp conversion is applied. A successful change invalidates the
  // previous result and the restore checkpoint.
  [[nodiscard]]
  Result<void> setTargetDistribution(
      const InverseTargetDistribution& target);

  // Historical QSET: resets the target distribution to the current Q. The
  // target segment is retained according to the historical contract. Invalid
  // result and restore checkpoint are discarded. The operation is atomic.
  [[nodiscard]]
  Result<void> resetTargetToCurrentDistribution();

  // Cp Workflow reset: sets the target to the current Q and removes the
  // QDES target segment. Invalidates the result and restore checkpoint. This
  // is the explicit reset that releases the selected-region side lock; the
  // historical reset above keeps the segment.
  [[nodiscard]]
  Result<void> resetCpTargetToCurrentDistribution();

  // Historical MARK: sets the 0-based inclusive target segment on the current
  // QDES/panel grid. Distinct bounds within 0..n-1 are required, and the
  // canonical stagnation point must not lie inside the segment. Execute is
  // rejected while no segment is marked. Invalidates result and restore.
  [[nodiscard]]
  Result<void> setTargetSegment(std::size_t firstIndex,
                                std::size_t lastIndex);

  // Removes the marked target segment; the target distribution and working
  // geometry are unchanged. Invalidates result and restore.
  [[nodiscard]]
  Result<void> clearTargetSegment();

  // Historical SMOO: smooths the target distribution inside the marked
  // segment, or the full distribution when no segment is marked. Invalidates
  // result and restore.
  [[nodiscard]]
  Result<void> smoothTargetSegment();

  // Historical SLOP: enables or disables tangent endpoint matching for a later
  // modified target segment. Does not change the target distribution; the
  // setting is dirty-relevant.
  [[nodiscard]]
  Result<void> setSlopeMatching(bool enabled);

  // Historical CPXX: enables or disables the second-difference (curvature)
  // endpoint constraint of the target segment in the mixed-inverse solve.
  // Invalidates result and restore on a change.
  [[nodiscard]]
  Result<void> setEndpointCurvatureConstraint(bool enabled);

  // Historical EXEC: runs the canonical MIXED solve for at most maxIterations
  // iterations on a candidate state, owns the generated working geometry as
  // the result and stores it. A converged and a complete not-converged run
  // both produce a result; the convergence status is carried in the
  // diagnostics. A restore checkpoint of the geometry directly before this
  // execute is recorded. No PANE, re-paneling, analysis start or host transfer
  // occurs. Requires a marked target segment.
  [[nodiscard]]
  Result<MixedInverseDesignResult> execute(std::size_t maxIterations);

  // Cancellable EXEC. Cancellation is checked before the first iteration,
  // between completed MIXED iterations and before the final commit; a
  // cancelled call leaves the complete workspace unchanged (no result, no
  // restore checkpoint) and returns the structured cancellation error.
  // Cancellation error contract: ErrorCategory::cancelled, code
  // "analysis.cancelled", context "inverse". Progress is reported after each
  // completed iteration with the explicit maxIterations limit and no residual
  // (MIXED has no comparable residual).
  [[nodiscard]]
  Result<MixedInverseDesignResult> execute(
      std::size_t maxIterations, const InverseExecutionControl& control);

  // Historical REST: restores the working geometry to the state directly
  // before the last successful execute. The target distribution and segment
  // are retained; the result and diagnostics are removed and the restore
  // checkpoint is consumed. A second restore without a new execute fails.
  [[nodiscard]]
  Result<void> restoreBeforeLastExecute();

  // Records the complete current dirty-relevant state as the clean checkpoint.
  [[nodiscard]]
  Result<void> markClean();

  // Rebuilds the panel contour, QDES state and initial target from the
  // unchanged source, paneling options and alpha. Clears the segment, result,
  // diagnostics and restore checkpoint and establishes a clean checkpoint.
  [[nodiscard]]
  Result<void> resetToSource();

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace xfoil

// End: include/xfoil/MixedInverseDesignWorkspace.h
