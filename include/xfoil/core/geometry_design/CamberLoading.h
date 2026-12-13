// XFOIL.next
//
// Copyright (C) 2026 Olaf Frommann
// https://github.com/of33/XFOIL.next
//
// XFOIL.next is based on XFOIL 6.99 by Mark Drela and
// Harold Youngren.
//
// This file contains a C++ implementation derived from XFOIL 6.99.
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

// File: include/xfoil/core/geometry_design/CamberLoading.h
// Shared pure Added-Loading integrals used by the CAMB session kernel and the
// GUI-independent spline-draft evaluator. The helper keeps a single
// trapezoidal integration contract instead of duplicating it.

#pragma once

#include <cstddef>
#include <span>

namespace xfoil::core::geometry_design {

// Integrals of the added loading (CAMB 514-522: CLX, CMX via XCMREF).
struct LoadingIntegrals {
  double clx{0.0};
  double cmx{0.0};
};

// Fortran: CAMB 514-522 / 623-632. Trapezoidal integration of the sampled
// Added Loading on the canonical XCAM grid. Requires equal-length finite
// spans of at least two points and a finite moment reference. No state is
// read or written beyond the supplied values.
[[nodiscard]]
LoadingIntegrals loadingIntegrals(std::span<const double> xcam,
                                  std::span<const double> pcam,
                                  double xcmref);

}  // namespace xfoil::core::geometry_design

// End: include/xfoil/core/geometry_design/CamberLoading.h
