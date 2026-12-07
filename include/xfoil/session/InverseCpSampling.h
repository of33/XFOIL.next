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

// File: include/xfoil/session/InverseCpSampling.h
// Internal session helpers: canonical Cp sampling grid from an initialized
// inverse current-Q distribution (MDES circle grid or QDES panel grid), plus
// the shared pure Q resampling / Cp-side endpoint helpers. These are
// internal adapter foundations, not part of the public library API.

#pragma once

#include <string>
#include <vector>

#include "xfoil/InverseCpConversion.h"
#include "xfoil/InverseDesignData.h"
#include "xfoil/Result.h"

namespace xfoil::session {

// The owning Cp sampling grid. samples are ordered by strictly increasing
// normalized arc length. sourceIndex holds the original current-grid index
// for each sample, or -1 when the sample was inserted (stagnation or shared
// geometric leading edge). ok is false with a short diagnostic message when
// the current inverse state is not initialized or has no unique stagnation
// point.
struct InverseCpSamplingGrid {
  std::vector<InverseCpSampleLocation> samples;
  std::vector<int> sourceIndex;
  bool ok{false};
  std::string message;
};

// Builds the canonical Cp sampling grid from the current signed Q
// distribution (QGAMM on SSPEC), XSPOC and SSPLE of the inverse state. The
// single stagnation point comes from the canonical STFIND sign change; if it
// lies between grid points it is inserted with its geometry-projected x/c.
// The shared geometric leading-edge node (SSPLE, x/c = 0) is inserted so that
// a full-profile Cp target can reach x/c = 0. Existing grid points keep their
// canonical SSPEC and XSPOC values (the contour TE endpoints are represented
// at x/c = 1). Works for both the MDES circle grid and the QDES panel grid.
[[nodiscard]] InverseCpSamplingGrid buildInverseCpSamplingGrid(
    const struct SessionComposition& session);

// Resamples a signed Q distribution onto a Cp sampling grid with the
// canonical SPLIND/SPLINA + SEVAL path. forceStagnationZero sets the single
// stagnation sample to Q = 0. Pure; no workspace/file state.
[[nodiscard]] Result<std::vector<double>> resampleQToCpGrid(
    const std::vector<double>& q, const std::vector<double>& s,
    const std::vector<InverseCpSampleLocation>& grid,
    bool forceStagnationZero);

// Builds an owning target distribution on the grid SSPEC stations from a Q
// vector aligned with the grid.
[[nodiscard]] InverseTargetDistribution distributionOnCpGrid(
    const std::vector<InverseCpSampleLocation>& grid,
    const std::vector<double>& q);

// Presents the shared geometric leading-edge Cp at x/c = 0 on both side
// curves. Returns false when neither curve contains the leading-edge point.
[[nodiscard]] bool addSharedLeadingEdgePoint(InverseCpTarget& target);

}  // namespace xfoil::session

// End: include/xfoil/session/InverseCpSampling.h
