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

// File: tests/core/CamberSplineDraftHeaderProbe.cpp
// Header-independence compile probe: only the public spline-draft header is
// included before the test support.

#include "xfoil/CamberSplineDraft.h"

#include <string>
#include <vector>

#include "TestSupport.h"

TEST(unit, CamberSplineDraftHeaderIsSelfSufficient) {
  const std::vector<xfoil::AddedCamberPoint> camber = {{0.0, 0.0}, {1.0, 0.0}};
  const xfoil::CamberEvaluationGrid grid{{0.0, 0.5, 1.0}, 0.0, 1.0, 0.25};
  const xfoil::Result<std::vector<xfoil::AddedCamberPoint>> result =
      xfoil::evaluateAddedCamberSplineDraft(camber, grid);
  CHECK(result.isOk());
  if (result.isOk()) {
    CHECK_EQ(result.value().size(), std::size_t{3});
  }
  CHECK_NEAR(xfoil::camberSplineDraftMinimumSpacing, 1.0e-5, 0.0, 0.0);
}

// End: tests/core/CamberSplineDraftHeaderProbe.cpp
