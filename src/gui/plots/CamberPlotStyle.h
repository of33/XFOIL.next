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

// File: src/gui/plots/CamberPlotStyle.h
// Shared CDES plot colours, widths and fit padding.

#pragma once

#include <QColor>

namespace xfoil::gui {

inline QColor camberHalfThicknessColor() {
  return QColor(32, 78, 121);
}

inline QColor camberCurveColor() {
  return QColor(213, 94, 0);
}

inline QColor addedLoadingColor() {
  return QColor(0, 114, 178);
}

inline constexpr double kCamberPrimaryLineWidth = 1.35;
inline constexpr double kCamberMarkerSize = 5.0;
inline constexpr double kCamberMinimumFitPadding = 0.01;

}  // namespace xfoil::gui

// End: src/gui/plots/CamberPlotStyle.h
