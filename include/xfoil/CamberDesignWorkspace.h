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
// Public owning Camber Design workspace foundation. It contains the source
// geometry, an independent working geometry, the clean checkpoint and the
// private CAMB initialization state. It exposes no CAMB operations, no
// internal types, no file I/O, no console I/O and no GUI state.
//
// The workspace is independent of GeometryDesignWorkspace, XFoilSession and
// the optional Qt widgets. The CAMB point arrays, distributions, reports and
// operations are intentionally not part of this first public slice.

#pragma once

#include <memory>

#include "xfoil/Export.h"
#include "xfoil/Result.h"
#include "xfoil/geometry/AirfoilGeometry.h"

namespace xfoil {

// Owning transfer-oriented snapshot of the current Camber Design geometry.
// It contains no panels, analysis results, staged CAMB arrays or reports.
struct CamberDesignOutput {
  geometry::AirfoilGeometry geometry;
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

  // True when the complete dirty-relevant workspace state differs from the
  // clean checkpoint. An empty workspace is clean.
  [[nodiscard]]
  bool isDirty() const noexcept;

  // Host transfer commit. Records the current complete dirty-relevant
  // workspace state as the clean checkpoint. Source and working geometry
  // remain unchanged.
  [[nodiscard]]
  Result<void> markClean();

  // Rebuilds the working geometry and the private CAMB initialization state
  // from the source. The source is unchanged. This is a source reset, not an
  // undo or checkpoint reset.
  [[nodiscard]]
  Result<void> resetToSource();

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace xfoil

// End: include/xfoil/CamberDesignWorkspace.h
