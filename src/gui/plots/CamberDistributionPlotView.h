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

// File: src/gui/plots/CamberDistributionPlotView.h
// Read-only CDES half-thickness/camber plot. It consumes an owning public
// CamberThicknessReport and performs no aerodynamic or workspace mutation.

#pragma once

#include <cstddef>

#include <QWidget>

#include "xfoil/CamberDesignWorkspace.h"

class QCPGraph;
class QCustomPlot;
class QLabel;
class QShowEvent;

namespace xfoil::gui {

class InteractivePlotController;

class CamberDistributionPlotView : public QWidget {
 public:
  explicit CamberDistributionPlotView(QWidget* parent = nullptr);
  ~CamberDistributionPlotView() override;

  CamberDistributionPlotView(const CamberDistributionPlotView&) = delete;
  CamberDistributionPlotView& operator=(const CamberDistributionPlotView&) =
      delete;

  void setReport(const CamberThicknessReport& report, bool fit);
  void clear();
  void fitVisibleData();
  void setSampleMarkersEnabled(bool enabled);
  [[nodiscard]]
  bool sampleMarkersEnabled() const noexcept {
    return sampleMarkersEnabled_;
  }

  [[nodiscard]]
  bool hasData() const noexcept {
    return hasData_;
  }

  [[nodiscard]]
  std::size_t halfThicknessPointCount() const noexcept;
  [[nodiscard]]
  std::size_t camberPointCount() const noexcept;

 protected:
  void showEvent(QShowEvent* event) override;

 private:
  void updateEmptyHint();
  void applySampleMarkers();

  QCustomPlot* plot_{};
  QLabel* emptyHint_{};
  QCPGraph* halfThickness_{};
  QCPGraph* camber_{};
  QCPGraph* halfThicknessMaximum_{};
  QCPGraph* camberMaximum_{};
  InteractivePlotController* interaction_{};
  bool hasData_{false};
  bool sampleMarkersEnabled_{false};
  bool firstShow_{true};
};

}  // namespace xfoil::gui

// End: src/gui/plots/CamberDistributionPlotView.h
