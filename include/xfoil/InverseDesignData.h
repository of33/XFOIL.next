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
#include <vector>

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

// Inverse convergence state. Cancellation is introduced with the later
// cancellation slice and is intentionally not modelled here; no progress or
// percentage semantics are part of the status.
enum class InverseConvergenceStatus {
  notRun,
  converged,
  notConverged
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

// Mixed Inverse (QDES) diagnostics. Only the convergence result is modelled
// because the current mixed-inverse kernel returns convergence without an
// executed-iteration count or a comparable residual. No placeholder value is
// invented.
struct MixedInverseDiagnostics {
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
