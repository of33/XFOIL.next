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

// File: include/xfoil/CamberSplineDraft.h
// GUI-independent, owning evaluation of absolute Added-Camber and
// Added-Loading spline drafts on the canonical CAMB evaluation grid. The
// functions are pure value operations: they read no workspace, session, GUI,
// file or global state and return no mutable references.

#pragma once

#include <span>
#include <vector>

#include "xfoil/CamberDesignWorkspace.h"
#include "xfoil/Export.h"
#include "xfoil/Result.h"

namespace xfoil {

// Minimum public x/c spacing between interactive Camber spline-draft control
// nodes. It is dimensionless and structurally independent of
// inverseCpDraftMinimumSpacing, even though both use the same numerical value.
// It applies to future node insertion, horizontal dragging and the numeric
// control-point editor. It is not a slope-break merge rule, a workspace/XCAM
// grid tolerance, a grid-comparison tolerance or a pixel radius. It exists to
// keep interactive node conditioning stable.
inline constexpr double camberSplineDraftMinimumSpacing = 1.0e-5;

// Owning evaluation of an absolute Added-Loading draft. loading is the
// canonical sorted/FIXDUP control-point definition in public x/c,deltaCp
// order. addedCamber is the derived CAMB Added Camber sampled on the supplied
// evaluation grid, in public x/c,y/c coordinates. summary is the canonical
// Delta CL / Delta CM integral of the sampled loading.
struct AddedLoadingDraftEvaluation {
  std::vector<AddedLoadingPoint> loading;
  std::vector<AddedLoadingPoint> loadingCurve;
  std::vector<AddedCamberPoint> addedCamber;
  AddedLoadingSummary summary;
};

// Evaluates absolute Added-Camber control points on the supplied canonical
// CAMB evaluation grid. The control points use the public Added-Camber
// contract (finite, x/c in [0,1], at least two points). The canonical INPC
// preprocessing (ascending sort, FIXDUP, SEGSPL) is applied; duplicate inner
// x/c values are preserved as slope breaks within the canonical two-inner-
// duplicate limit. The result is owning and contains public x/c,y/c points.
// It performs no workspace mutation, no file I/O and no automatic reduction.
[[nodiscard]]
XFOIL_API Result<std::vector<AddedCamberPoint>>
evaluateAddedCamberSplineDraft(
    std::span<const AddedCamberPoint> controlPoints,
    const CamberEvaluationGrid& grid);

// Evaluates absolute Added-Loading control points on the supplied canonical
// CAMB evaluation grid. The control points use the public Added-Loading
// contract (finite, x/c in [0,1], exactly one x/c = 0 and one x/c = 1, at most
// two identical inner x/c values). The canonical INPP preprocessing
// (ascending sort, FIXDUP, SEGSPL), the shared camberFromLoading kernel and
// the shared trapezoidal Delta CL / Delta CM integral are used. The result is
// owning; no workspace mutation, file I/O or second numerical path occurs.
[[nodiscard]]
XFOIL_API Result<AddedLoadingDraftEvaluation>
evaluateAddedLoadingSplineDraft(
    std::span<const AddedLoadingPoint> controlPoints,
    const CamberEvaluationGrid& grid);

}  // namespace xfoil

// End: include/xfoil/CamberSplineDraft.h
