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

// File: tests/core/MixedInverseDesignWorkspaceHeaderProbe.cpp
// Header-independence compile probe: only the public workspace header is
// included before the test support. No session, core or GUI header is needed.

#include "xfoil/MixedInverseDesignWorkspace.h"

#include "TestSupport.h"

#include <type_traits>

static_assert(
    std::is_move_constructible_v<xfoil::MixedInverseDesignWorkspace>);
static_assert(
    std::is_move_assignable_v<xfoil::MixedInverseDesignWorkspace>);
static_assert(
    !std::is_copy_constructible_v<xfoil::MixedInverseDesignWorkspace>);
static_assert(!std::is_copy_assignable_v<xfoil::MixedInverseDesignWorkspace>);

TEST(unit, MixedInverseDesignWorkspaceHeaderIsSelfSufficient) {
  xfoil::MixedInverseDesignWorkspace workspace;
  CHECK_FALSE(workspace.hasGeometry());
  CHECK_FALSE(workspace.isDirty());
  CHECK_FALSE(workspace.hasResult());
  CHECK_FALSE(workspace.canRestore());
  CHECK(workspace.sourceGeometry().empty());
  CHECK(workspace.workingGeometry().empty());
  CHECK(workspace.currentDistribution().points.empty());
  CHECK(workspace.targetDistribution().points.empty());
  CHECK_FALSE(workspace.targetSegment().has_value());
  CHECK_FALSE(workspace.result().has_value());
  CHECK(workspace.diagnostics().status ==
        xfoil::InverseConvergenceStatus::notRun);
  CHECK(workspace.execute(10).isErr());
}

// End: tests/core/MixedInverseDesignWorkspaceHeaderProbe.cpp
