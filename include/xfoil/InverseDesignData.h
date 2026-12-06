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

// File: include/xfoil/InverseDesignData.h
// Public owning, shared value types for inverse design (Full Inverse and
// Mixed Inverse). This header introduces data models only: target Q
// distributions, the Full Inverse design definition, the mixed-inverse target
// segment, a target/current snapshot, diagnostics and result values.
//
// No workspace, numeric inverse algorithm, cursor operation, file I/O,
// workspace state or session state is exposed here. The Full Inverse and
// Mixed Inverse point grids and their distinct semantics are deliberately
// kept separate. Every container owns its data.

#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <vector>

#include "xfoil/CancellationToken.h"
#include "xfoil/geometry/AirfoilGeometry.h"

namespace xfoil {

// Public capacities that callers may check before a later workspace call.
// Values mirror the canonical Fortran limits but are intentionally defined
// here without including internal headers:
//   maxFullInverseOperatingValues = IPX (operating values / QSPEC columns)
//   maxMixedInversePanels = IQX - 5 (mixed-inverse Newton system)
inline constexpr std::size_t maxFullInverseOperatingValues = 5;
inline constexpr std::size_t maxMixedInversePanels = 596;

// One station of a target Q distribution.
//
// normalizedArcLength is the normalized arc length S/S(N) along the contour
// (Fortran SSPEC), in the range [0,1]. incompressibleVelocityRatio is the
// dimensionless incompressible target surface velocity Q on that normalized
// coordinate; it is not raw V/Vinf, not Cp, and does not require a separate
// compressibility conversion. The historical plot coordinate 1 - SSPEC is a
// view transform and is not a public data value.
struct InverseTargetPoint {
  double normalizedArcLength{};
  double incompressibleVelocityRatio{};
};

// Owning target Q distribution. Order follows normalizedArcLength. The point
// count is points.size(); there is no separate active-length field. No
// internal spline values, no mapping coefficients and no file-origin metadata
// are part of this value.
struct InverseTargetDistribution {
  std::vector<InverseTargetPoint> points;
};

// Which operating quantity a Full Inverse design specifies.
enum class InverseOperatingSpecificationKind {
  alpha,
  liftCoefficient
};

// Public status of the stored design distribution relative to the compiled
// inverse state. active means CNCALC was last compiled from the stored design
// input. supersededByCompiledState means a CN-space operation (FILT/SYMM/PERT)
// changed the effective state; the stored design is retained as user history,
// not as the current effective target.
enum class FullInverseDesignInputState {
  active,
  supersededByCompiledState
};

// A complete Full Inverse design definition.
//
// MDES has exactly one design distribution (one shared Cn shape state) and one
// global operating-specification kind with one to maxFullInverseOperatingValues
// numeric operating values. Every value uses the same kind; mixing alpha and
// lift coefficient in one definition is not representable. For
// InverseOperatingSpecificationKind::alpha, each operating value is the angle
// of attack in degrees (the public convention). For
// InverseOperatingSpecificationKind::liftCoefficient, each value is the
// dimensionless lift coefficient. The internal core keeps angles in radians;
// that boundary is not part of this public value.
//
// Smoothing/filter settings, circle-plane data and per-column independent
// target distributions are not part of this value: the core maps every
// operating value through the one shared shape state.
struct FullInverseDesignDefinition {
  InverseTargetDistribution designDistribution;
  InverseOperatingSpecificationKind operatingKind{
      InverseOperatingSpecificationKind::alpha};
  std::vector<double> operatingValues;
};

// One derived operating-point Qspec distribution, owned by the caller.
// operatingValue uses the same public convention as FullInverseDesignDefinition
// (degrees for alpha, dimensionless for lift coefficient). distribution is the
// QSPCIR result for this operating value and is never the design input.
struct FullInverseOperatingDistribution {
  double operatingValue{};
  InverseTargetDistribution distribution;
};

// Owning read-only snapshot of all Qspec columns derived from one compiled
// Full Inverse shape state. The order matches the workspace operating values.
// No internal Qspec/spline arrays are exposed.
struct FullInverseOperatingSnapshot {
  InverseOperatingSpecificationKind kind{
      InverseOperatingSpecificationKind::alpha};
  std::vector<FullInverseOperatingDistribution> distributions;
};

// Mixed Inverse (QDES) target segment. Indices are 0-based and both bounds
// are inclusive (the canonical numerical core uses 0-based inclusive bounds).
// They refer to the Mixed Inverse target distribution / panel contour. The
// stagnation-point exclusion is a later Mixed Inverse workspace validation and
// is not modelled here. No pointers, iterators or second coordinate form.
struct InverseTargetSegment {
  std::size_t firstIndex{};
  std::size_t lastIndex{};
};

// Owning target/current distribution snapshot for plots and reports. Both
// distributions use the same coordinate and Q semantics (normalized arc
// length and incompressible velocity ratio). The value contains no workspace
// or session reference, no plot colors and no view state, and stays valid
// after the producing workspace is destroyed.
struct InverseDistributionSnapshot {
  InverseTargetDistribution target;
  InverseTargetDistribution current;
};

// Inverse convergence state. Cancellation is reported as a structured
// cancellation error, not as an enum value; there is no cancelled state here.
// No progress or percentage semantics are part of the status.
enum class InverseConvergenceStatus {
  notRun,
  converged,
  notConverged
};

// Which inverse solver produced an iteration observation.
enum class InverseDesignPhase {
  fullInverseIteration,
  mixedInverseIteration
};

// One owning iteration observation of a running inverse solve.
//
// iteration is the 1-based index of the fully completed iteration.
// iterationLimit is present only when the caller explicitly supplied a limit
// (the Mixed Inverse maxIterations); the Full Inverse MAPGEN limit is fixed and
// is not reported as a caller limit. residual is present only when the kernel
// has a canonical residual (Full Inverse dcnMax); it is absent for the Mixed
// Inverse, which has no comparable residual. status is converged only for the
// iteration that reached the convergence criterion. There is no percentage and
// no global total-progress promise.
struct InverseIterationProgress {
  InverseDesignPhase phase{InverseDesignPhase::fullInverseIteration};
  std::size_t iteration{};
  std::optional<std::size_t> iterationLimit;
  std::optional<double> residual;
  InverseConvergenceStatus status{InverseConvergenceStatus::notRun};
};

// Optional synchronous inverse progress callback. It runs on the executing
// thread and must not re-enter the workspace.
using InverseProgressCallback =
    std::function<void(const InverseIterationProgress&)>;

// Optional execution control for the cancellable inverse calls. The
// cancellation token is non-owning and must stay alive for the synchronous
// call. Both members may be empty, which preserves the existing synchronous
// behavior.
struct InverseExecutionControl {
  const CancellationToken* cancellation{nullptr};
  InverseProgressCallback progress;
};

// Full Inverse (MDES) diagnostics. iterations is the number of executed
// MAPGEN iterations; maxCoefficientIncrement is the last recorded maximum
// coefficient increment (Fortran DCNMAX of the final recorded iteration).
// MDES and QDES do not share a comparable residual, so the diagnostics are
// separate: the Mixed Inverse kernel exposes convergence but neither an
// executed-iteration count nor a comparable residual.
struct FullInverseDiagnostics {
  std::size_t iterations{};
  double maxCoefficientIncrement{};
  InverseConvergenceStatus status{InverseConvergenceStatus::notRun};
};

// Mixed Inverse (QDES) diagnostics. iterations is the number of fully
// completed MIXED iterations (zero when cancelled before the first completed
// iteration). There is no comparable residual, so no residual field exists and
// no placeholder value is invented.
struct MixedInverseDiagnostics {
  std::size_t iterations{};
  InverseConvergenceStatus status{InverseConvergenceStatus::notRun};
};

// Owning Full Inverse result value. The geometry is owned and remains valid
// after any source value is destroyed. A result may exist for a
// not-converged run; the status is carried in the diagnostics. No panel
// geometry, analysis configuration, comparison polars, workspace/session
// reference or file I/O is part of the result.
struct FullInverseDesignResult {
  geometry::AirfoilGeometry geometry;
  FullInverseDiagnostics diagnostics;
};

// Owning Mixed Inverse result value with the same field structure as the Full
// Inverse result and Mixed Inverse diagnostics.
struct MixedInverseDesignResult {
  geometry::AirfoilGeometry geometry;
  MixedInverseDiagnostics diagnostics;
};

}  // namespace xfoil

// End: include/xfoil/InverseDesignData.h
