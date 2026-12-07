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

// File: tests/core/InverseCpDraftHeaderProbe.cpp
// Header-independence compile probe: only the public draft header is included
// before the test support.

#include "xfoil/InverseCpDraft.h"

#include <cstddef>
#include <string>
#include <vector>

#include "TestSupport.h"

TEST(unit, InverseCpDraftHeaderIsSelfSufficient) {
  xfoil::InverseCpCurveDraft curve;
  CHECK(curve.controlPoints.empty());

  xfoil::FullProfileInverseCpDraft full;
  CHECK(full.upper.controlPoints.empty());
  CHECK(full.lower.controlPoints.empty());

  xfoil::InverseCpDeltaPoint delta;
  CHECK_EQ(delta.xOverChord, 0.0);
  CHECK_EQ(delta.deltaPressureCoefficient, 0.0);

  xfoil::SelectedRegionInverseCpDraft region;
  CHECK(region.side == xfoil::InverseCpSide::upper);
  CHECK_EQ(region.startXOverChord, 0.0);
  CHECK_EQ(region.endXOverChord, 0.0);
  CHECK(region.controlPoints.empty());

  const std::vector<double> upperGrid{0.0, 1.0};
  const std::vector<double> lowerGrid{0.0, 1.0};
  const xfoil::Result<xfoil::InverseCpTarget> fullResult =
      xfoil::evaluateFullProfileCpDraft(full, upperGrid, lowerGrid);
  CHECK(fullResult.isErr());
  if (fullResult.isErr()) {
    CHECK_EQ(fullResult.error().code,
             std::string("inverseCp.tooFewControlPoints"));
  }

  xfoil::InverseCpTarget source;
  const xfoil::Result<xfoil::InverseCpTarget> regionResult =
      xfoil::applySelectedRegionCpDraft(source, region, upperGrid, lowerGrid);
  CHECK(regionResult.isErr());
  if (regionResult.isErr()) {
    CHECK_EQ(regionResult.error().code, std::string("inverseCp.missingSide"));
  }
}

// End: tests/core/InverseCpDraftHeaderProbe.cpp
