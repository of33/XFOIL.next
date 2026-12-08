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

// File: include/xfoil/InverseCpDraft.h
// Pure, GUI-independent inverse Cp drafts. A draft owns control points and is
// evaluated only through an explicit evaluation grid; it carries no Mach
// number, no workspace/session reference, no stagnation knowledge, no GUI
// selection and no origin information. No file or host I/O.

#pragma once

#include <span>
#include <vector>

#include "xfoil/Export.h"
#include "xfoil/InverseCpConversion.h"
#include "xfoil/Result.h"

namespace xfoil {

// One upper or lower full-profile Cp control-point curve. Control points are
// the actual interpolated curve points, in strictly increasing x/c order with
// explicit x/c = 0 and x/c = 1 endpoints. The draft does not reduce, generate,
// clamp or otherwise modify the caller's points.
struct InverseCpCurveDraft {
  std::vector<InverseCpPoint> controlPoints;
};

// Owning full-profile Cp draft. Upper and lower sides are independent and
// may use different point counts and x/c distributions.
struct FullProfileInverseCpDraft {
  InverseCpCurveDraft upper;
  InverseCpCurveDraft lower;
};

// One additive ΔCp control point inside a selected region.
struct InverseCpDeltaPoint {
  double xOverChord{};
  double deltaPressureCoefficient{};
};

// Minimum x/c spacing between editable Cp draft control points. It is derived
// from the canonical inverse x/arc-length inversion tolerance (1.0e-5 x/c),
// not from a pixel radius or a sampling-grid contract. Fixed and user draft
// controls, including LE/TE/stagnation anchors, must be at least this far
// apart; exact equality is valid. It is not a Cp-sample merge tolerance, a
// grid-comparison tolerance, a selection radius or a spacing requirement for
// analysis/workspace sampling grids.
inline constexpr double inverseCpDraftMinimumSpacing = 1.0e-5;

// One selected upper or lower x/c region with an additive ΔCp draft:
// Cp_target(x) = Cp_source(x) + ΔCp(x) inside [start,end], and
// Cp_target(x) = Cp_source(x) outside. Start/end may be given in either order
// and are canonicalized to min/max. The first and last control points sit
// exactly on the boundaries and carry ΔCp = 0; the canonical SPLIND path is
// built with zero first derivatives at both boundaries (C1 attachment).
struct SelectedRegionInverseCpDraft {
  InverseCpSide side{InverseCpSide::upper};
  double startXOverChord{};
  double endXOverChord{};
  std::vector<InverseCpDeltaPoint> controlPoints;
};

// Evaluates a full-profile control-point draft on the explicitly supplied
// upper/lower x/c grids with the canonical SPLIND/SEVAL path and neutral
// (-999.0) end conditions. The grids must be strictly increasing, finite, in
// [0,1], start at 0, end at 1 and contain at least two points; no sampling on
// an MDES/QDES grid occurs. Control points are interpolated exactly and no
// stagnation-Cp correction is applied. The result is owning and no workspace
// is touched.
[[nodiscard]]
XFOIL_API Result<InverseCpTarget> evaluateFullProfileCpDraft(
    const FullProfileInverseCpDraft& draft,
    std::span<const double> upperEvaluationGrid,
    std::span<const double> lowerEvaluationGrid);

// Evaluates the source Cp on the explicit upper/lower evaluation grids and
// adds the selected-region ΔCp draft on the chosen side only. Inside the
// closed region the canonical SPLIND path with explicit zero end slopes is
// used; outside the region the result is exactly the evaluated source Cp.
// The other side is the evaluated source Cp. The function performs no Q
// conversion, no QDES segment mapping and no workspace mutation.
[[nodiscard]]
XFOIL_API Result<InverseCpTarget> applySelectedRegionCpDraft(
    const InverseCpTarget& source,
    const SelectedRegionInverseCpDraft& draft,
    std::span<const double> upperEvaluationGrid,
    std::span<const double> lowerEvaluationGrid);

}  // namespace xfoil

// End: include/xfoil/InverseCpDraft.h
