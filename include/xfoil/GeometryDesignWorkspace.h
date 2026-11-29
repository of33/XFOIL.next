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

// File: include/xfoil/GeometryDesignWorkspace.h
// Public owning geometry-design workspace. It contains the non-interactive
// GDES buffer transformations that do not require panels, files or GUI
// state. The source and working geometries are independent owning values;
// the internal spline and GDES state remain private.
//
// The workspace performs no file, console or GUI I/O and uses no global
// mutable state. Operations are atomic: a failed operation leaves the
// previous workspace unchanged.

#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "xfoil/Export.h"
#include "xfoil/Result.h"
#include "xfoil/geometry/AirfoilGeometry.h"

namespace xfoil {

// Historical GDES TSET confirmation policy. reject is the default library
// policy and reports a structured confirmationRequired error; accept applies
// the same operation after the host has obtained confirmation. The policy is
// not stored in the workspace and has no global effect.
enum class QuestionableInputPolicy { reject, accept };

// Historical GDES CADD spline-parameter mode. uniform selects the canonical
// ISPL=1 uniform parameterization; arcLength selects the canonical ISPL=2
// current arc-length parameterization.
enum class CaddSplineMode { uniform, arcLength };

// Owning flap-hinge coordinates in the current working-geometry coordinate
// system. The angle is intentionally absent: the historical kernel uses it
// only to generate the already-deflected contour and stores no reusable
// angle in the buffer state.
struct FlapHinge {
  double x{0.0};
  double y{0.0};
};

// Owning transfer-oriented snapshot of the current design geometry. It
// contains no panel, analysis, session, dirty or transfer state.
struct GeometryDesignOutput {
  geometry::AirfoilGeometry geometry;
  std::optional<FlapHinge> flapHinge;
};

// Read-only XCEN report. Coordinates use the current working-geometry units;
// the flags expose the historical found/converged behavior.
struct GeometryDesignCenterPointReport {
  bool topFound{true};
  bool topConverged{true};
  bool bottomFound{true};
  bool bottomConverged{true};
  double topX{0.0};
  double topY{0.0};
  double middleX{0.0};
  double middleY{0.0};
  double bottomX{0.0};
  double bottomY{0.0};
};

// Read-only BEND report. The field names and meanings follow the confirmed
// ijsect core; coordinates use working-geometry units.
struct GeometryDesignBendingReport {
  double area{0.0};
  double slen{0.0};
  double xmin{0.0};
  double xmax{0.0};
  double ymin{0.0};
  double ymax{0.0};
  double xc{0.0};
  double yc{0.0};
  double xct{0.0};
  double yct{0.0};
  double aixx{0.0};
  double aiyy{0.0};
  double aixxt{0.0};
  double aiyyt{0.0};
  double aj{0.0};
  double ajt{0.0};
};

// One CANG row. pointIndex is the 0-based contour vertex whose historical
// 1-based GDES listing index is pointIndex + 1; angleDegrees is the signed
// corner angle.
struct GeometryDesignCangRow {
  std::size_t pointIndex{0};
  double x{0.0};
  double y{0.0};
  double angleDegrees{0.0};
};

struct GeometryDesignCangReport {
  std::vector<GeometryDesignCangRow> rows;
  double maxAngleDegrees{0.0};
  std::size_t maxPointIndex{0};
};

// One CLIS row. All values belong to the same 0-based contour vertex; s is
// the current spline arc-length parameter, not a normalized index.
struct GeometryDesignCurvatureRow {
  std::size_t pointIndex{0};
  double x{0.0};
  double y{0.0};
  double s{0.0};
  double angleDegrees{0.0};
  double curvature{0.0};
};

struct GeometryDesignCurvatureReport {
  std::vector<GeometryDesignCurvatureRow> rows;
  double maxCurvature{0.0};
  std::size_t maxPointIndex{0};
};

class XFOIL_API GeometryDesignWorkspace {
 public:
  GeometryDesignWorkspace();
  ~GeometryDesignWorkspace();

  GeometryDesignWorkspace(GeometryDesignWorkspace&&) noexcept;
  GeometryDesignWorkspace& operator=(GeometryDesignWorkspace&&) noexcept;

  GeometryDesignWorkspace(const GeometryDesignWorkspace&) = delete;
  GeometryDesignWorkspace& operator=(const GeometryDesignWorkspace&) = delete;

  // Adopts an owning source geometry. The caller's value is copied; the
  // workspace never retains a reference to it. On failure the previous
  // workspace state is unchanged. The operation does not normalize,
  // reorient, close the trailing edge, panelize or version the name.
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
  GeometryDesignOutput output() const;

  // Owning copy of the current optional hinge metadata. Never exposes
  // private storage.
  [[nodiscard]]
  std::optional<FlapHinge> flapHinge() const;

  [[nodiscard]]
  bool isDirty() const noexcept;

  // Host transfer commit. Clears only the dirty flag after an external
  // consumer has accepted the current working geometry. Geometry, source,
  // name, hinge metadata and reports remain unchanged; the next mutation
  // re-evaluates dirty state normally.
  [[nodiscard]]
  Result<void> markClean();

  [[nodiscard]]
  bool symmetryEnabled() const noexcept;

  // Rebuilds the working geometry and all private spline/metric state from
  // the source. Symmetry and all later design metadata return to their
  // adoption defaults. This is a source reset, not an undo operation.
  [[nodiscard]]
  Result<void> resetToSource();

  // Historical GDES SYMM semantics. Enabling applies the canonical
  // zero-camber/symmetrization operation; disabling only clears the flag and
  // does not undo the geometry change.
  [[nodiscard]]
  Result<void> setSymmetry(bool enabled);

  // Historical GDES ADEG/ARAD rotation about the origin.
  [[nodiscard]]
  Result<void> rotateDegrees(double degrees);
  [[nodiscard]]
  Result<void> rotateRadians(double radians);

  // Historical GDES TRAN translation.
  [[nodiscard]]
  Result<void> translate(double deltaX, double deltaY);

  // Historical GDES SCAL scaling about the origin. A negative product of
  // the two factors reverses the point order, as in the canonical kernel.
  [[nodiscard]]
  Result<void> scale(double xFactor, double yFactor);

  // Historical GDES SYTB top/bottom Y scaling.
  [[nodiscard]]
  Result<void> scaleTopBottomY(double topFactor, double bottomFactor);

  // Historical GDES LINS linear Y scaling between two x/c stations.
  [[nodiscard]]
  Result<void> linearYScale(double xc1, double scale1, double xc2,
                            double scale2);

  // Historical GDES DERO chord-line alignment.
  [[nodiscard]]
  Result<void> alignChordLine();

  // Historical GDES UNIT normalization to unit chord.
  [[nodiscard]]
  Result<void> normalizeToUnitChord();

  // Historical GDES NMOV displacement along the current surface normals.
  [[nodiscard]]
  Result<void> moveSurfaceNormals(double distance);

  // Historical GDES TGAP. gap is the desired trailing-edge gap in the
  // current geometry length units; doc is the blending distance in chord
  // fractions and is clamped by the core to [0,1]; ftb splits the gap
  // between top and bottom (0 is the canonical 6.99 split). All three values
  // are explicit and must be finite.
  [[nodiscard]]
  Result<void> setTrailingEdgeGap(double gap, double doc, double ftb);

  // Historical GDES LERA. radiusFactor is a relative new/old leading-edge
  // radius factor, not an absolute radius; doc is the blending distance in
  // chord fractions from the leading edge and is clamped by the core to at
  // least 0.001. Both values must be finite.
  [[nodiscard]]
  Result<void> scaleLeadingEdgeRadius(double radiusFactor, double doc);

  // Historical GDES SQTE. Squares the open trailing edge against the
  // canonical TE bisector. The point count is unchanged.
  [[nodiscard]]
  Result<void> squareTrailingEdge();

  // Historical GDES CIRC/TECIRC. pointsPerSide is the number of circle
  // points inserted on each side; 0 is the SQTE-only limit. Negative values
  // and capacity overflow are rejected before mutation.
  [[nodiscard]]
  Result<void> addTrailingEdgeCircle(int pointsPerSide);

  // Historical GDES TFAC. thicknessFactor and camberFactor are relative
  // thickness/camber factors, not percentages.
  [[nodiscard]]
  Result<void> scaleThicknessCamber(double thicknessFactor,
                                    double camberFactor);

  // Historical GDES TSET. Sets new maximum thickness and camber. The
  // canonical questionable-input threshold is unchanged. With reject, a
  // questionable input returns geometryDesign.confirmationRequired and
  // leaves the workspace unchanged. With accept, the same operation is
  // attempted after host confirmation; numeric or geometry failures still
  // leave the workspace unchanged.
  [[nodiscard]]
  Result<void> setThicknessCamberTargets(
      double maxThickness, double maxCamber,
      QuestionableInputPolicy policy);

  // Historical GDES HIGH. The two values are x positions in the current
  // geometry's chord coordinate (normally x/c for normalized geometry; the
  // workspace does not normalize implicitly). Non-finite values are rejected;
  // the core's <= 0 "keep current maximum" behavior is preserved explicitly.
  [[nodiscard]]
  Result<void> moveHighPoints(double thicknessHighPoint,
                              double camberHighPoint);

  // Historical GDES CADD. angleToleranceDegrees is the corner-angle
  // threshold in degrees; xrf1 and xrf2 are the x-coordinate refinement
  // window bounds. splineMode selects the canonical uniform or arc-length
  // parameterization. Capacity overflow returns a structured
  // geometryDesign.capacityExceeded error without changing the workspace.
  [[nodiscard]]
  Result<void> addCornerPoints(double angleToleranceDegrees,
                               CaddSplineMode splineMode, double xrf1,
                               double xrf2);

  // Historical GDES SINT. Rebuilds the private arc-length spline state
  // without immediately changing the public working coordinates. Because
  // later operations may use the new parameterization, a successful call
  // marks the workspace dirty until resetToSource() or a new adoption.
  [[nodiscard]]
  Result<void> resplineArcLength();

  // Historical GDES FLAP. hingeX/hingeY use the current working-geometry
  // units; deflectionDegrees follows the canonical GDES sign convention.
  // A non-zero deflection updates the owning hinge metadata. A zero
  // deflection is the canonical no-op and leaves existing metadata alone.
  [[nodiscard]]
  Result<void> deflectFlap(double hingeX, double hingeY,
                           double deflectionDegrees);

  // Historical GDES NAME. Only the working name changes; the source name,
  // coordinates, hinge and private spline state are unchanged.
  [[nodiscard]]
  Result<void> setName(std::string_view name);

  // Historical NINC/NDEC bracket-version semantics. Only the working name
  // changes; no coordinates, hinge or spline state are affected.
  [[nodiscard]]
  Result<void> incrementNameVersion();
  [[nodiscard]]
  Result<void> decrementNameVersion();

  // Structured, owning, read-only reports. All coordinates use the current
  // working-geometry units. The methods do not mutate the workspace.
  [[nodiscard]]
  Result<GeometryDesignCenterPointReport> centerPointReport(
      double xoc, double yot) const;
  [[nodiscard]]
  Result<GeometryDesignBendingReport> bendingReport() const;
  [[nodiscard]]
  Result<GeometryDesignCangReport> cornerAngleReport() const;
  [[nodiscard]]
  Result<GeometryDesignCurvatureReport> curvatureReport() const;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace xfoil

// End: include/xfoil/GeometryDesignWorkspace.h
