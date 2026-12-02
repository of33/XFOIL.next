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

// File: include/xfoil/CamberDesignConversion.h
// Pure public conversion from an owning Analysis surface Cp distribution
// to an owning editable Added-Loading draft. It does not read or modify
// session, workspace, GUI or file state.

#pragma once

#include <vector>

#include "xfoil/AnalysisData.h"
#include "xfoil/CamberDesignWorkspace.h"
#include "xfoil/Export.h"
#include "xfoil/Result.h"

namespace xfoil {

// Owning editable loading draft. The points use the public Added-Loading
// contract: x is x/c and deltaCp is Cp_lower - Cp_upper. The value carries
// no analysis selection, convergence, geometry or workspace state.
struct AddedLoadingDraft {
  std::vector<AddedLoadingPoint> points;
};

// Converts a SurfaceDistribution into explicit x/c,deltaCp points on the
// exact sorted union of the upper/lower x/c stations. The shared LE station is
// represented by the explicit endpoint x/c = 0 with deltaCp = 0. The TE is one
// endpoint at x/c = 1 with Cp_lower_TE - Cp_upper_TE. Interior Cp values are
// evaluated with the historical XFOIL Cp-along-contour spline and separate
// upper/lower SINVRT inversion; no extrapolation is performed. The input is
// unchanged and all returned data is owned by the caller.
[[nodiscard]]
XFOIL_API Result<AddedLoadingDraft> addedLoadingFromSurfaceDistribution(
    const SurfaceDistribution& distribution);

}  // namespace xfoil

// End: include/xfoil/CamberDesignConversion.h
