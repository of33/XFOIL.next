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

// File: src/gui/plots/GeometryDesignPlotView.h
// GDES source/working geometry plot. It accepts owning public geometry and
// hinge values, uses the shared QCustomPlot interaction controller, and
// contains no analysis, paneling or solver semantics.

#pragma once

#include <cstddef>
#include <optional>

#include <QWidget>

#include "xfoil/GeometryDesignWorkspace.h"
#include "xfoil/geometry/AirfoilGeometry.h"

class QCPCurve;
class QCPGraph;
class QCustomPlot;
class QShowEvent;
class QLabel;

namespace xfoil::gui {

class InteractivePlotController;

class GeometryDesignPlotView : public QWidget {
 public:
  enum class ScaleMode { maximizeY, proportional };

  explicit GeometryDesignPlotView(QWidget* parent = nullptr);
  ~GeometryDesignPlotView() override;

  GeometryDesignPlotView(const GeometryDesignPlotView&) = delete;
  GeometryDesignPlotView& operator=(const GeometryDesignPlotView&) = delete;

  void setGeometryData(
      const geometry::AirfoilGeometry& source,
      const geometry::AirfoilGeometry& working,
      std::optional<FlapHinge> hinge, bool fit);
  void clear();
  void setShowSourceAirfoil(bool visible);
  void setSampleMarkersEnabled(bool enabled);
  void setScaleMode(ScaleMode mode);
  void fitVisibleData();
  void setFirstShowFitEnabled(bool enabled);
  void setAxisRanges(double xLower, double xUpper,
                     double yLower, double yUpper);

  [[nodiscard]]
  double axisAspectRatio() const noexcept;

  [[nodiscard]]
  bool dataBounds(double& xLower, double& xUpper,
                  double& yLower, double& yUpper) const noexcept;

  [[nodiscard]]
  double xRangeLower() const;
  [[nodiscard]]
  double xRangeUpper() const;
  [[nodiscard]]
  double yRangeLower() const;
  [[nodiscard]]
  double yRangeUpper() const;

  [[nodiscard]]
  bool showSourceAirfoil() const noexcept {
    return showSourceAirfoil_;
  }

  [[nodiscard]]
  bool hasSourceGeometry() const noexcept {
    return hasSourceGeometry_;
  }

  [[nodiscard]]
  bool hasWorkingGeometry() const noexcept {
    return hasWorkingGeometry_;
  }

  [[nodiscard]]
  std::size_t sourcePointCount() const noexcept {
    return sourcePointCount_;
  }

  [[nodiscard]]
  std::size_t workingPointCount() const noexcept {
    return workingPointCount_;
  }

  [[nodiscard]]
  bool hingeVisible() const noexcept {
    return hingeVisible_;
  }

  [[nodiscard]]
  bool sampleMarkersEnabled() const noexcept {
    return sampleMarkersEnabled_;
  }

  [[nodiscard]]
  ScaleMode scaleMode() const noexcept { return scaleMode_; }

 protected:
  void showEvent(QShowEvent* event) override;

 private:
  void updateVisibility();
  void updateEmptyHint();
  void applySampleMarkers();
  bool sourceOutsideCurrentRange() const;
  void setPlotData(QCPCurve* curve, const geometry::AirfoilGeometry& geometry);
  void setHingeData(const std::optional<FlapHinge>& hinge);

  QCustomPlot* plot_{};
  QLabel* emptyHint_{};
  QCPCurve* sourceContour_{};
  QCPCurve* workingContour_{};
  QCPGraph* hingeMarker_{};
  InteractivePlotController* interaction_{};
  std::optional<FlapHinge> hinge_;
  std::size_t sourcePointCount_{0};
  std::size_t workingPointCount_{0};
  bool hasSourceGeometry_{false};
  bool hasWorkingGeometry_{false};
  bool hingeVisible_{false};
  bool showSourceAirfoil_{true};
  bool sampleMarkersEnabled_{false};
  ScaleMode scaleMode_{ScaleMode::proportional};
  bool firstShow_{true};
  bool firstShowFitEnabled_{true};
};

}  // namespace xfoil::gui

// End: src/gui/plots/GeometryDesignPlotView.h
