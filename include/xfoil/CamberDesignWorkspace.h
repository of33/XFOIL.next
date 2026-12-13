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

// File: include/xfoil/CamberDesignWorkspace.h
// Public owning Camber Design workspace. It contains the source geometry, an
// independent working geometry, the private CAMB staging state and the clean
// checkpoint. It exposes the CAMB SETC/INPC/INPP/SCAL/CLR/ADD contract,
// owning thickness/camber and staging reports, the canonical read-only CAMB
// evaluation grid, and the shared TFAC/TSET/HIGH geometry operations as
// ordinary value operations; it exposes no mutable raw CAMB arrays, active-
// prefix lengths, internal spline state, file I/O, console I/O or GUI state.
//
// The workspace is independent of GeometryDesignWorkspace, XFoilSession and
// the optional Qt widgets.

#pragma once

#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "xfoil/Export.h"
#include "xfoil/QuestionableInputPolicy.h"
#include "xfoil/Result.h"
#include "xfoil/geometry/AirfoilGeometry.h"

namespace xfoil {

// Owning transfer-oriented snapshot of the current Camber Design geometry.
// It contains no panels, analysis results, staged CAMB arrays or reports.
struct CamberDesignOutput {
  geometry::AirfoilGeometry geometry;
};

// One explicit Added-Camber input point. x and y are dimensionless
// normalized chord coordinates (x/c and y/c). The public contract requires
// finite values and x in [0,1]; the core maps x/c into the CAMB chordline
// coordinate system without silently normalizing the geometry.
struct AddedCamberPoint {
  double x{};
  double y{};
};

// One explicit Added-Loading input point. x is x/c and deltaCp is the
// historical loading definition Cp_lower - Cp_upper. Both are dimensionless;
// finite values and x in [0,1] are required. This type is not a complete Cp
// distribution and contains no upper/lower surface data.
struct AddedLoadingPoint {
  double x{};
  double deltaCp{};
};

// Delta CL and delta CM produced by the existing CAMB XCAM-grid integration.
// The moment reference is the CAMB session value, currently x/c = 0.25.
struct AddedLoadingSummary {
  double deltaLiftCoefficient{};
  double deltaMomentCoefficient{};
};

// One point of the canonical camber distribution. x is the x/c station and
// y is the camber-line ordinate y/c after the canonical LE re-origination.
struct CamberDistributionPoint {
  double x{};
  double y{};
};

// One point of the canonical thickness distribution. x is the x/c station and
// halfThickness is the historical GETCAM half-thickness
// |y_upper - y_lower| / 2 in chord units, not the full thickness.
struct ThicknessDistributionPoint {
  double x{};
  double halfThickness{};
};

// One canonical maximum. value uses the same units as the distribution.
struct CamberExtremum {
  double value{};
  double x{};
};

// Owning read-only thickness/camber report of the current working geometry.
// The thickness and camber distributions have independent canonical x grids
// (the core may reduce each grid independently). maximumHalfThickness uses the
// same half-thickness unit as ThicknessDistributionPoint; it is not the full
// maximum thickness accepted by setThicknessCamberTargets(). No spline or
// derivative arrays are exposed.
struct CamberThicknessReport {
  std::vector<ThicknessDistributionPoint> thickness;
  std::vector<CamberDistributionPoint> camber;
  CamberExtremum maximumHalfThickness;
  CamberExtremum maximumCamber;
};

// Owning read-only evaluation grid of the canonical CAMB Added-Camber
// sampling. x is the private XCAM grid in CAMB coordinates. xOrigin and
// xChord are the CAMB affine mapping used to convert public normalized x/c,
// y/c values into that coordinate system; momentReference is the CAMB XCMREF
// value used by the canonical Added-Loading integrals. The struct contains no
// spline or derivative arrays and never exposes mutable internal state.
struct CamberEvaluationGrid {
  std::vector<double> x;
  double xOrigin{};
  double xChord{};
  double momentReference{0.25};
};

// Active public staging identity.
enum class CamberStagingKind { none, addedCamber, addedLoading };

// Owning snapshot of the active staged CAMB definition. addedCamber contains
// the active camber-point definition for addedCamber and the generated Added
// Camber for addedLoading, matching addedCamberPoints(). loadingSummary is
// present only for addedLoading.
struct CamberStagingReport {
  CamberStagingKind kind{CamberStagingKind::none};
  std::vector<AddedCamberPoint> addedCamber;
  std::vector<AddedLoadingPoint> addedLoading;
  std::optional<AddedLoadingSummary> loadingSummary;
};

class XFOIL_API CamberDesignWorkspace {
 public:
  CamberDesignWorkspace();
  ~CamberDesignWorkspace();

  CamberDesignWorkspace(CamberDesignWorkspace&&) noexcept;
  CamberDesignWorkspace& operator=(CamberDesignWorkspace&&) noexcept;

  CamberDesignWorkspace(const CamberDesignWorkspace&) = delete;
  CamberDesignWorkspace& operator=(const CamberDesignWorkspace&) = delete;

  // Adopts an owning source geometry. The caller's value is copied; the
  // workspace never retains a reference to it. The source and working
  // geometry are independent values. On failure the previous workspace
  // state is unchanged. The operation does not normalize, reorient, close
  // the trailing edge, panelize or version the name.
  [[nodiscard]]
  Result<void> adopt(const geometry::AirfoilGeometry& geometry);

  [[nodiscard]]
  bool hasGeometry() const noexcept;

  // Const lifetime-bound view of the owning source geometry. The returned
  // object is empty when no geometry has been adopted.
  [[nodiscard]]
  const geometry::AirfoilGeometry& sourceGeometry() const noexcept;

  // Owning copy of the current working geometry. The returned value is
  // independent of the workspace lifetime.
  [[nodiscard]]
  geometry::AirfoilGeometry workingGeometry() const;

  // Owning transfer-oriented snapshot. The caller may destroy or mutate the
  // workspace afterwards without invalidating this value.
  [[nodiscard]]
  CamberDesignOutput output() const;

  // Replaces the staged Added Camber with the current camber line of the
  // working geometry. The working geometry and source are unchanged. Any
  // previous Added-Loading definition is cleared because it is no longer the
  // active staged definition.
  [[nodiscard]]
  Result<void> setAddedCamberFromCurrentCamberline();

  // Replaces the staged Added Camber with explicit x/c,y/c points. The core
  // applies the canonical INPC preprocessing: sort ascending, FIXDUP
  // duplicate handling, SEGSPL and interpolation onto the private XCAM grid.
  // LE/TE points are not required and incomplete coverage retains the
  // historical spline/extrapolation behavior. The working geometry and source
  // are unchanged; any previous Added-Loading definition is cleared.
  [[nodiscard]]
  Result<void> setAddedCamberFromPoints(
      std::span<const AddedCamberPoint> points);

  // Replaces the staged Added Loading with explicit x/c,deltaCp points and
  // rebuilds the canonical Added Camber plus Delta CL/CM from the same CAMB
  // kernels. Exactly one point must have x == 0 and exactly one must have
  // x == 1; their values are used as given. Missing or duplicate endpoint
  // stations, more than two identical interior x values, non-finite values and
  // x outside [0,1] are rejected. The input is sorted; companion values are
  // permuted synchronously. The working geometry and source are unchanged; any
  // previous Added-Camber point definition is replaced by the derived camber.
  [[nodiscard]]
  Result<AddedLoadingSummary> setAddedLoadingFromPoints(
      std::span<const AddedLoadingPoint> points);

  // Scales every active staged Added-Camber point and every active staged
  // Added-Loading point, rebuilds the user splines and recomputes the summary
  // from the complete active loading prefix. This intentionally differs from
  // the legacy CLI SCAL quirk, which scales only up to NCADD. A factor of one
  // is a no-op. A factor of zero keeps the point definitions but makes their
  // numerical values neutral; hasStagedAddition() still reflects the presence
  // of the definition. If there is no staged addition, this is a successful
  // no-op and returns no summary.
  [[nodiscard]]
  Result<std::optional<AddedLoadingSummary>> scaleStagedAddition(
      double factor);

  // Resets Added Camber and Added Loading to the neutral state. Source and
  // working geometry are unchanged. The public getters become empty and the
  // loading summary is absent.
  [[nodiscard]]
  Result<void> clearStagedAddition();

  // True when an Added-Camber or Added-Loading definition is staged. The
  // neutral CAMB baseline is not reported as a staged addition.
  [[nodiscard]]
  bool hasStagedAddition() const noexcept;

  // Owning canonical Added-Camber points. After SETC/INPC this is the active
  // x/c,y/c point definition in canonical sorted/FIXDUP order. After INPP it is
  // the generated CAMB Added Camber sampled on the private uniform XCAM grid,
  // returned as x/c,y/c points. Neutral state returns an empty vector.
  [[nodiscard]]
  std::vector<AddedCamberPoint> addedCamberPoints() const;

  // Owning canonical active Added-Loading input points in ascending x order.
  // Neutral or camber-only state returns an empty vector.
  [[nodiscard]]
  std::vector<AddedLoadingPoint> addedLoadingPoints() const;

  // Summary from the active Added-Loading definition, if one is staged.
  // Camber-only and neutral states return no value.
  [[nodiscard]]
  std::optional<AddedLoadingSummary> addedLoadingSummary() const;

  // Owning thickness/camber distribution and maxima report of the current
  // working geometry. The operation is read-only and does not change dirty
  // or checkpoint state. The returned value remains valid after the
  // workspace is destroyed or moved.
  [[nodiscard]]
  Result<CamberThicknessReport> camberThicknessReport() const;

  // Owning read-only evaluation grid of the canonical CAMB Added-Camber
  // sampling and the affine mapping that relates it to public normalized
  // x/c,y/c values. It is empty when no geometry has been adopted. The
  // operation does not change dirty or checkpoint state and returns no
  // spline or derivative arrays.
  [[nodiscard]]
  CamberEvaluationGrid camberEvaluationGrid() const;

  // Owning atomic snapshot of the active staging identity and definitions.
  [[nodiscard]]
  CamberStagingReport camberStagingReport() const;

  // Historical CAMB ADD. Applies the active staged Added Camber to the
  // camber line of the working geometry, leaves the source and name
  // unchanged, preserves the point count and does not close an open trailing
  // edge. On success the complete staging state is cleared. A workspace with
  // no effective staged definition returns camberDesign.noStagedAddition.
  [[nodiscard]]
  Result<void> applyStagedAddition();

  // Historical GDES/CAMB TFAC. Both values are relative factors, not
  // percentages. The same core kernel as GeometryDesignWorkspace is used.
  // A staged definition is preserved and refreshed against the new geometry
  // reference and XCAM grid.
  [[nodiscard]]
  Result<void> scaleThicknessCamber(double thicknessFactor,
                                    double camberFactor);

  // Historical GDES/CAMB TSET. maximumFullThickness is the requested full
  // maximum thickness (twice the report half-thickness); maximumCamber is the
  // maximum camber-line ordinate. With reject, a questionable factor returns
  // camberDesign.confirmationRequired and leaves the workspace unchanged.
  // With accept, the same operation is attempted after host confirmation. A
  // nonzero camber target on a near-symmetric geometry returns
  // camberDesign.symmetricCamberTarget.
  [[nodiscard]]
  Result<void> setThicknessCamberTargets(
      double maximumFullThickness, double maximumCamber,
      QuestionableInputPolicy policy);

  // Historical GDES/CAMB HIGH. The values are x positions in the current
  // working-geometry chord coordinate. Non-positive values preserve the
  // canonical keep-current-maximum behavior.
  [[nodiscard]]
  Result<void> moveHighPoints(double thicknessHighPoint,
                              double camberHighPoint);

  // True when the complete dirty-relevant workspace state differs from the
  // clean checkpoint. An empty workspace is clean.
  [[nodiscard]]
  bool isDirty() const noexcept;

  // Host transfer commit. Records the current complete dirty-relevant
  // workspace state, including staged Added Camber/Loading and the active
  // staging identity, as the clean checkpoint. Source and working geometry
  // remain unchanged.
  [[nodiscard]]
  Result<void> markClean();

  // Rebuilds the working geometry and the private CAMB initialization state
  // from the source, clears Added Camber/Loading and establishes a clean
  // checkpoint. The source is unchanged. This is a source reset, not an undo
  // or checkpoint reset.
  [[nodiscard]]
  Result<void> resetToSource();

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace xfoil

// End: include/xfoil/CamberDesignWorkspace.h
