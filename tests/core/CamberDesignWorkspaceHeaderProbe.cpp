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

// File: tests/core/CamberDesignWorkspaceHeaderProbe.cpp
// Header-independence compile probe: only the public workspace header is
// included before the test support. No session, core or GUI header is needed.

#include "xfoil/CamberDesignWorkspace.h"

#include "TestSupport.h"

TEST(unit, CamberDesignWorkspaceHeaderIsSelfSufficient) {
  xfoil::CamberDesignWorkspace workspace;
  CHECK_FALSE(workspace.hasGeometry());
  CHECK_FALSE(workspace.isDirty());
  CHECK_FALSE(workspace.hasStagedAddition());
  CHECK(workspace.sourceGeometry().empty());
  CHECK(workspace.workingGeometry().empty());
  CHECK(workspace.output().geometry.empty());
  CHECK(workspace.addedCamberPoints().empty());
  CHECK(workspace.addedLoadingPoints().empty());
  CHECK_FALSE(workspace.addedLoadingSummary().has_value());
  CHECK(workspace.markClean().isErr());
  CHECK(workspace.resetToSource().isErr());
  CHECK(workspace.setAddedCamberFromCurrentCamberline().isErr());
  CHECK(workspace.scaleStagedAddition(1.0).isErr());
  CHECK(workspace.clearStagedAddition().isErr());

  const xfoil::AddedCamberPoint camber{0.25, 0.01};
  const xfoil::AddedLoadingPoint loading{0.25, 0.5};
  const xfoil::AddedLoadingSummary summary{0.5, -0.1};
  CHECK(camber.x == 0.25);
  CHECK(loading.deltaCp == 0.5);
  CHECK(summary.deltaLiftCoefficient == 0.5);
}

// End: tests/core/CamberDesignWorkspaceHeaderProbe.cpp
