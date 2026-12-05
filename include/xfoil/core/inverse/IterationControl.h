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

// File: include/xfoil/core/inverse/IterationControl.h
// Safe-boundary cancellation and iteration observation for the inverse core
// kernels MAPGEN and MIXED. The control is optional; a null control preserves
// the existing synchronous contract. Cancellation is checked only before the
// first iteration and between fully completed iterations. The iteration
// callback is invoked synchronously after a completed iteration.

#pragma once

#include <functional>

namespace xfoil::core::inverse {

// One completed inverse iteration observation. iteration is the 1-based
// completed iteration index. hasResidual is true only when the kernel has a
// canonical residual (MAPGEN dcnMax); MIXED has no comparable residual, so
// hasResidual is false and residual is unused. converged is true only for the
// iteration that reached the convergence criterion.
struct InverseIterationEvent {
  int iteration{0};
  bool hasResidual{false};
  double residual{0.0};
  bool converged{false};
};

using InverseCancellationCheck = std::function<bool()>;
using InverseIterationCallback =
    std::function<void(const InverseIterationEvent&)>;

// Optional execution control. Both members may be empty. The control does not
// own the cancellation source; the caller keeps it alive for the call.
struct InverseIterationControl {
  InverseCancellationCheck cancelled;
  InverseIterationCallback onIteration;
};

}  // namespace xfoil::core::inverse

// End: include/xfoil/core/inverse/IterationControl.h
