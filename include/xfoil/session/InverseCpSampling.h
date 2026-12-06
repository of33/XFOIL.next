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
// Internal session helper: build the canonical MDES Cp sampling grid from
// an initialized Full Inverse session state. The grid carries SSPEC, x/c,
// side and the signed-Q sign contract. It is internal adapter foundation,
// not part of the public library API and not a user-facing data model.

#pragma once

#include <string>
#include <vector>

#include "xfoil/InverseCpConversion.h"

namespace xfoil::session {

// The owning MDES Cp sampling grid. samples are ordered by strictly
// increasing normalized arc length. ok is false with a short diagnostic
// message when the current inverse state is not initialized or has no
// unique stagnation point.
struct MdesCpSamplingGrid {
  std::vector<InverseCpSampleLocation> samples;
  bool ok{false};
  std::string message;
};

// Builds the canonical MDES Cp sampling grid from the current signed Q
// distribution (QGAMM on SSPEC), XSPOC and SSPLE of the inverse state. The
// single stagnation point comes from the canonical STFIND sign change; if
// it lies between grid points it is inserted with its geometry-projected
// x/c. The shared geometric leading-edge node (SSPLE, x/c = 0) is inserted
// so that a full-profile Cp target can reach x/c = 0. Existing grid points
// keep their canonical SSPEC and XSPOC values. No workspace, file or GUI
// state is touched.
[[nodiscard]] MdesCpSamplingGrid buildMdesCpSamplingGrid(
    const struct SessionComposition& session);

}  // namespace xfoil::session

// End: include/xfoil/session/InverseCpSampling.h
