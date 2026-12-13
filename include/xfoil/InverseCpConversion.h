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

// File: include/xfoil/InverseCpConversion.h
// Public owning Cp-target data models and the pure Karman-Tsien Cp <-> Q
// conversion of inverse design. Cp is the compressible CPCALC-domain
// pressure coefficient; Q is the signed incompressible surface velocity
// ratio used by the inverse target distribution (QINF = 1). The conversion
// is pure: it reads no session, workspace, GUI or file state and mutates no
// input. It does not apply a target to a Full or Mixed Inverse workspace.
//
// The Cp sign is not part of Cp. The Q sign is defined by an explicit
// sampling grid derived from an initialized inverse current-Q distribution:
// positive before the stagnation point, zero at it, negative after it. The
// conversion never guesses the sign from Cp or from the geometric leading
// edge.

#pragma once

#include <cstddef>
#include <span>
#include <vector>

#include "xfoil/AnalysisData.h"
#include "xfoil/Export.h"
#include "xfoil/InverseDesignData.h"
#include "xfoil/Result.h"

namespace xfoil {

// The two physical surface sides. Upper and lower are independent Cp
// curves; the value is not a contour order.
enum class InverseCpSide {
  upper,
  lower
};

// One station of a Cp target curve. xOverChord is the dimensionless chord
// coordinate in [0,1]. pressureCoefficient is the compressible CPCALC Cp
// (not -Cp). The value is owning and carries no side, Mach or geometry.
struct InverseCpPoint {
  double xOverChord{};
  double pressureCoefficient{};
};

// Owning separate upper/lower Cp target curves. Each side is represented in
// ascending x/c order and has no wrap-around contour order. The target holds
// no Mach number, geometry, workspace reference, control points or spline
// state.
struct InverseCpTarget {
  std::vector<InverseCpPoint> upper;
  std::vector<InverseCpPoint> lower;
};

// Pure conversion of an owning Analysis surface distribution (TE-upper ->
// LE -> TE-lower contour order) to an owning upper/lower Cp target with
// ascending x/c on both sides. The leading-edge x/c is canonicalized to 0;
// Cp values are otherwise copied unchanged; no Mach conversion, stagnation
// correction, workspace application, GUI or file state is involved. The
// upper and lower TE points remain explicit; no interpolation or other point
// creation is performed.
[[nodiscard]]
XFOIL_API Result<InverseCpTarget> inverseCpTargetFromSurfaceDistribution(
    const SurfaceDistribution& distribution);

// One selected upper or lower x/c region of a Cp target. Exactly one side;
// both endpoints are finite and in [0,1]. The caller may give the endpoints
// in either order; the library canonicalizes to
// [min(start,end), max(start,end)]. The region carries no Cp values.
struct InverseCpRegion {
  InverseCpSide side{InverseCpSide::upper};
  double startXOverChord{};
  double endXOverChord{};
};

// Explicit Karman-Tsien conversion context. QINF stays at the canonical
// internal value 1. There is no hidden Mach default and no analysis
// configuration, Reynolds number, Ncrit, transition or viscous flag.
struct InverseCpConversionContext {
  double machNumber{};
};

// Sign of the incompressible target velocity at one sampling location.
// stagnation means Q = 0 exactly.
enum class InverseQSign {
  positive,
  negative,
  stagnation
};

// One owning sampling location for the Cp <-> Q adapters. normalizedArcLength
// is SSPEC = S/S(N); xOverChord is the chord coordinate used to evaluate the
// Cp curve. side selects the upper or lower Cp curve. qSign is derived from
// an initialized inverse current-Q distribution, never from Cp.
struct InverseCpSampleLocation {
  double normalizedArcLength{};
  double xOverChord{};
  InverseCpSide side{InverseCpSide::upper};
  InverseQSign qSign{InverseQSign::positive};
};

// Owning stagnation anchor of a sampling grid. It records the normalized arc
// length, the chord coordinate, the side and the Mach-dependent stagnation
// Cp. The anchor is produced by validateInverseCpSamplingGrid from a grid
// that contains exactly one stagnation location; no workspace is touched.
struct InverseCpStagnationAnchor {
  double normalizedArcLength{};
  double xOverChord{};
  InverseCpSide side{InverseCpSide::upper};
  double stagnationPressureCoefficient{};
};

// Returns an owning copy of target with the stagnation anchor inserted or
// replaced on the anchor side and the anchor-side leading-edge point set to
// the anchor stagnation Cp. All other Cp values are unchanged. Used to make a
// panel-based external Cp distribution compatible with the inverse sampling
// stagnation station; no workspace, GUI, file or Mach conversion is involved.
[[nodiscard]]
XFOIL_API Result<InverseCpTarget> inverseCpTargetWithStagnationAnchor(
    const InverseCpTarget& target,
    const InverseCpStagnationAnchor& anchor);

// Canonical SPLINE/SPLIND point boundary (Fortran NMAX = 2500). A Cp target
// side with at most this many points is interpolated with the neutral
// splind; a larger side uses the canonical non-oscillating splina fallback.
// This is a switch point, not an artificial per-side product cap.
inline constexpr std::size_t inverseCpSplineBoundary = 2500;

// Sampling-grid/output capacity. The conversion output is an
// InverseTargetDistribution, and the canonical inverse target spline
// (SPLIND) supports at most this many points. The sampling grid is therefore
// validated independently against this target-distribution capacity. It is
// not a cap on the Cp target side point counts.
inline constexpr std::size_t maxInverseCpSamplingPoints = 2500;

// Cp -> |Q| via the inverse CPCALC Karman-Tsien relation. The result is the
// magnitude only; the caller assigns the sign through the sampling contract.
// A Cp above the Mach-dependent stagnation Cp is rejected. The result is
// finite and pure.
[[nodiscard]]
XFOIL_API Result<double> incompressibleQMagnitudeFromCp(
    double pressureCoefficient, const InverseCpConversionContext& context);

// Signed Q -> Cp via CPCALC. The sign is ignored mathematically through Q^2.
// The result is finite and pure. A Q outside the valid Karman-Tsien range is
// rejected.
[[nodiscard]]
XFOIL_API Result<double> pressureCoefficientFromIncompressibleQ(
    double signedIncompressibleQ, const InverseCpConversionContext& context);

// Validates one complete Cp target and the conversion context. Both sides
// must be present with at least two strictly increasing x/c stations spanning
// the full [0,1] chord, finite values, and Cp not above the Mach-dependent
// stagnation Cp. The input is unchanged.
[[nodiscard]]
XFOIL_API Result<void> validateInverseCpTarget(
    const InverseCpTarget& target, const InverseCpConversionContext& context);

// Validates an owning sampling grid and returns its exactly-one stagnation
// anchor. The grid must be finite, strictly increasing in SSPEC, inside
// [0,1], and carry one stagnation with positive signs before it and negative
// signs after it. No workspace is touched.
[[nodiscard]]
XFOIL_API Result<InverseCpStagnationAnchor>
validateInverseCpSamplingGrid(
    std::span<const InverseCpSampleLocation> samplingGrid,
    const InverseCpConversionContext& context);

// Pure Cp target -> signed incompressible Q distribution on the sampling
// grid. Upper/lower Cp are evaluated at each sample x/c with the canonical
// spline and converted to |Q|; the sign is taken exclusively from the
// sampling grid. At the stagnation sample the Cp on that side must equal the
// Mach-dependent stagnation Cp within the canonical inverse tolerance; a
// mismatch fails with inverseCp.stagnationMismatch. The output is on the
// given SSPEC stations and is owned by the caller. No extrapolation, no
// workspace mutation, no automatic MDES/QDES application and no execute.
[[nodiscard]]
XFOIL_API Result<InverseTargetDistribution> inverseCpTargetToQ(
    const InverseCpTarget& target,
    std::span<const InverseCpSampleLocation> samplingGrid,
    const InverseCpConversionContext& context);

// Pure Cp target resampling: evaluates each side spline at every sampling
// grid x/c station and returns one Cp per grid sample (the side is taken from
// the sample). The target must be a full valid target (both sides span x/c
// 0..1). The stagnation Cp anchor is not applied here; use inverseCpTargetToQ
// for the strict conversion contract. No extrapolation, no workspace
// mutation.
[[nodiscard]]
XFOIL_API Result<std::vector<double>> resampleInverseCpTargetCp(
    const InverseCpTarget& target,
    std::span<const InverseCpSampleLocation> samplingGrid,
    const InverseCpConversionContext& context);

// Structural target validation without a Mach/stagnation context: both sides
// present, at least two points per side, finite values, x/c in [0,1],
// strictly increasing per side and spanning x/c 0..1. No
// Cp <= stagnation-Cp bound is applied. Pure; no workspace mutation.
[[nodiscard]]
XFOIL_API Result<void> validateInverseCpTargetStructure(
    const InverseCpTarget& target);

// Pure signed Q distribution -> owning upper/lower Cp target. Each
// distribution point corresponds index-wise to the sampling grid (same SSPEC
// values). Cp is produced by CPCALC and x/c taken from the sampling
// location; each side is sorted by ascending x/c. No extrapolation, no
// workspace mutation and no GUI -Cp negation.
[[nodiscard]]
XFOIL_API Result<InverseCpTarget> inverseQToCpTarget(
    const InverseTargetDistribution& distribution,
    std::span<const InverseCpSampleLocation> samplingGrid,
    const InverseCpConversionContext& context);

}  // namespace xfoil

// End: include/xfoil/InverseCpConversion.h
