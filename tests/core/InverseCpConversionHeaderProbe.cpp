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

// File: tests/core/InverseCpConversionHeaderProbe.cpp
// Header-independence compile probe: only the public conversion header is
// included before the test support.

#include "xfoil/InverseCpConversion.h"

#include <cstddef>
#include <string>

#include "TestSupport.h"

TEST(unit, InverseCpConversionHeaderIsSelfSufficient) {
  xfoil::InverseCpPoint point;
  CHECK_EQ(point.xOverChord, 0.0);
  CHECK_EQ(point.pressureCoefficient, 0.0);

  xfoil::InverseCpTarget target;
  CHECK(target.upper.empty());
  CHECK(target.lower.empty());

  xfoil::InverseCpConversionContext context;
  CHECK_EQ(context.machNumber, 0.0);

  xfoil::InverseCpSampleLocation sample;
  CHECK(sample.side == xfoil::InverseCpSide::upper);
  CHECK(sample.qSign == xfoil::InverseQSign::positive);

  xfoil::InverseCpStagnationAnchor anchor;
  CHECK_EQ(anchor.stagnationPressureCoefficient, 0.0);

  CHECK_EQ(xfoil::inverseCpSplineBoundary, std::size_t{2500});
  CHECK_EQ(xfoil::maxInverseCpSamplingPoints, std::size_t{2500});

  const xfoil::Result<void> validation =
      xfoil::validateInverseCpTarget(target, context);
  CHECK(validation.isErr());
  if (validation.isErr()) {
    CHECK_EQ(validation.error().code, std::string("inverseCp.missingSide"));
  }
}

// End: tests/core/InverseCpConversionHeaderProbe.cpp
