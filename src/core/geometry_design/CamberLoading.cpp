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

// File: src/core/geometry_design/CamberLoading.cpp
// Shared pure Added-Loading integrals (CAMB 514-522 / 623-632).

#include "xfoil/core/geometry_design/CamberLoading.h"

#include <stdexcept>

namespace xfoil::core::geometry_design {

LoadingIntegrals loadingIntegrals(std::span<const double> xcam,
                                  std::span<const double> pcam,
                                  double xcmref) {
  if (xcam.size() < 2 || pcam.size() != xcam.size()) {
    throw std::invalid_argument(
        "loadingIntegrals: two equal-length arrays with at least two points "
        "are required");
  }
  LoadingIntegrals out;
  for (std::size_t k = 0; k + 1 < xcam.size(); ++k) {
    const double dx = xcam[k + 1] - xcam[k];
    const double xa = 0.5 * (xcam[k + 1] + xcam[k]);
    const double pa = 0.5 * (pcam[k + 1] + pcam[k]);
    out.clx = out.clx + pa * dx;
    out.cmx = out.cmx + pa * dx * (xcmref - xa);
  }
  return out;
}

}  // namespace xfoil::core::geometry_design

// End: src/core/geometry_design/CamberLoading.cpp
