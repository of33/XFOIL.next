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

// File: include/xfoil/QuestionableInputPolicy.h
// Shared public confirmation policy for the historical GDES/CAMB TSET
// questionable-scaling path. The policy is an input value only; it is never
// stored in a workspace and has no global effect.

#pragma once

namespace xfoil {

// reject is the default library policy and returns a structured
// confirmationRequired error. accept retries the same operation after the
// host has obtained confirmation.
enum class QuestionableInputPolicy { reject, accept };

}  // namespace xfoil

// End: include/xfoil/QuestionableInputPolicy.h
