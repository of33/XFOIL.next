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

// File: src/gui/app/AnalysisCpPointPicker.h
// Shared internal Analysis operating-point picker for the Inverse and Camber
// Cp-transfer workflows. It holds no long-lived Analysis, workspace or dialog
// state and returns an owning OperatingPointData value.

#pragma once

#include <optional>
#include <vector>

#include <QString>

#include "xfoil/AnalysisData.h"

class QWidget;

namespace xfoil::gui::app {

struct AnalysisCpPointPickerOptions {
  QString title;
  QString prompt;
  QString dialogObjectName;
  QString comboObjectName;
};

[[nodiscard]]
QString analysisOperatingPointLabel(const xfoil::OperatingPointData& point);

[[nodiscard]]
std::optional<xfoil::OperatingPointData> chooseAnalysisCpPoint(
    QWidget* parent, const std::vector<xfoil::OperatingPointData>& points,
    const std::optional<xfoil::OperatingPointData>& preferred,
    const AnalysisCpPointPickerOptions& options);

}  // namespace xfoil::gui::app

// End: src/gui/app/AnalysisCpPointPicker.h
