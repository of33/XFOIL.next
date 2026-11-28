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
// Public owning geometry-design workspace. The first release contains the
// GDES buffer transformations that do not require panels, files or GUI
// state. The source and working geometries are independent owning values;
// the internal spline and GDES state remain private.
//
// The workspace performs no file, console or GUI I/O and uses no global
// mutable state. Operations are atomic: a failed operation leaves the
// previous workspace unchanged.

#pragma once

#include <memory>

#include "xfoil/Export.h"
#include "xfoil/Result.h"
#include "xfoil/geometry/AirfoilGeometry.h"

namespace xfoil {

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

  [[nodiscard]]
  bool isDirty() const noexcept;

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

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace xfoil

// End: include/xfoil/GeometryDesignWorkspace.h
