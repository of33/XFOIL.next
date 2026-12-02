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

// File: tests/core/CamberDesignConversionHeaderProbe.cpp
// Header-independence compile probe: only the public conversion header is
// included before the test support.

#include "xfoil/CamberDesignConversion.h"

#include <string>

#include "TestSupport.h"

TEST(unit, CamberDesignConversionHeaderIsSelfSufficient) {
  xfoil::SurfaceDistribution distribution;
  const xfoil::Result<xfoil::AddedLoadingDraft> result =
      xfoil::addedLoadingFromSurfaceDistribution(distribution);
  CHECK(result.isErr());
  if (result.isErr()) {
    CHECK_EQ(result.error().code,
             std::string("camberConversion.invalidDistribution"));
  }
  xfoil::AddedLoadingDraft draft;
  CHECK(draft.points.empty());
}

// End: tests/core/CamberDesignConversionHeaderProbe.cpp
