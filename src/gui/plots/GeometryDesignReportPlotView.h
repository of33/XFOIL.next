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

// File: src/gui/plots/GeometryDesignReportPlotView.h
// Automatic corner-angle and curvature report curves for the GDES widget.

#pragma once

#include <cstddef>

#include <QVector>
#include <QWidget>

#include "xfoil/GeometryDesignWorkspace.h"

class QCPGraph;
class QCustomPlot;
class QLabel;

namespace xfoil::gui {

class InteractivePlotController;

class GeometryDesignReportPlotView : public QWidget {
 public:
  enum class Kind { cornerAngles, curvature };

  explicit GeometryDesignReportPlotView(Kind kind,
                                        QWidget* parent = nullptr);
  ~GeometryDesignReportPlotView() override;

  GeometryDesignReportPlotView(const GeometryDesignReportPlotView&) = delete;
  GeometryDesignReportPlotView& operator=(
      const GeometryDesignReportPlotView&) = delete;

  void setCornerAngles(const GeometryDesignCangReport& report);
  void setCurvature(const GeometryDesignCurvatureReport& report);
  void setSampleMarkersEnabled(bool enabled);
  void clear();
  void fitVisibleData();

  [[nodiscard]]
  std::size_t pointCount() const noexcept {
    return pointCount_;
  }

  [[nodiscard]]
  bool sampleMarkersEnabled() const noexcept {
    return sampleMarkersEnabled_;
  }

 private:
  void setData(const QVector<double>& x, const QVector<double>& y);
  void updateEmptyHint();
  void applySampleMarkers();

  Kind kind_{Kind::cornerAngles};
  QCustomPlot* plot_{};
  QLabel* emptyHint_{};
  QCPGraph* graph_{};
  InteractivePlotController* interaction_{};
  std::size_t pointCount_{0};
  bool sampleMarkersEnabled_{false};
};

}  // namespace xfoil::gui

// End: src/gui/plots/GeometryDesignReportPlotView.h
