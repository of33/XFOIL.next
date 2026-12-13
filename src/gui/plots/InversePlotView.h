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

// File: src/gui/plots/InversePlotView.h
// Read-only Q and Target-minus-Current plots for one inverse design mode.
// The view owns only plot presentation data derived from an owning snapshot;
// it does not touch a workspace or a session.

#pragma once

#include <cstddef>
#include <functional>
#include <optional>

#include <QWidget>

#include "xfoil/InverseDesignData.h"

class QCPGraph;
class QCPItemRect;
class QCustomPlot;
class QLabel;
class QKeyEvent;
class QPoint;
class QShowEvent;

namespace xfoil::gui {

class InteractivePlotController;
class InversePlotView;

// Keeps only the x ranges of two inverse plots together.
class InversePlotAxisLink {
 public:
  InversePlotAxisLink(InversePlotView* first, InversePlotView* second);
  ~InversePlotAxisLink();

  InversePlotAxisLink(const InversePlotAxisLink&) = delete;
  InversePlotAxisLink& operator=(const InversePlotAxisLink&) = delete;

  void fitBoth();

 private:
  void propagate(InversePlotView* target, double lower, double upper);

  InversePlotView* first_{};
  InversePlotView* second_{};
  bool updating_{false};
};

class InversePlotView : public QWidget {
 public:
  enum class Kind { distribution, difference };

  using XRangeCallback = std::function<void(double lower, double upper)>;
  using FitCallback = std::function<void()>;
  using PointSelectionCallback = std::function<void(std::size_t)>;

  explicit InversePlotView(Kind kind, QWidget* parent = nullptr);
  ~InversePlotView() override;

  InversePlotView(const InversePlotView&) = delete;
  InversePlotView& operator=(const InversePlotView&) = delete;

  void setSnapshot(const InverseDistributionSnapshot& snapshot,
                   bool hasSegment, InverseTargetSegment segment,
                   bool fit);
  void clear();
  void fitVisibleData();
  void fitYVisibleData();
  void setXRange(double lower, double upper);
  void setYRange(double lower, double upper);

  [[nodiscard]]
  bool dataXBounds(double& lower, double& upper) const noexcept;

  [[nodiscard]]
  bool dataYBounds(double& lower, double& upper) const noexcept;

  [[nodiscard]]
  bool hasData() const noexcept {
    return hasData_;
  }

  [[nodiscard]]
  bool hasGridMismatch() const noexcept {
    return gridMismatch_;
  }

  [[nodiscard]]
  bool segmentVisible() const noexcept {
    return segmentVisible_;
  }

  [[nodiscard]]
  Kind kind() const noexcept {
    return kind_;
  }

  [[nodiscard]]
  std::size_t currentPointCount() const noexcept {
    return currentPointCount_;
  }

  [[nodiscard]]
  std::size_t targetPointCount() const noexcept {
    return targetPointCount_;
  }

  [[nodiscard]]
  double xRangeLower() const;
  [[nodiscard]]
  double xRangeUpper() const;
  [[nodiscard]]
  double yRangeLower() const;
  [[nodiscard]]
  double yRangeUpper() const;

  void setXRangeChangedCallback(XRangeCallback callback);
  void setFitCallback(FitCallback callback);
  void setFirstShowFitEnabled(bool enabled);
  void setPointSelectionCallback(PointSelectionCallback callback);
  void setSelectionCancelledCallback(std::function<void()> callback);
  void setMarkerSelectionMode(bool enabled);
  [[nodiscard]]
  bool markerSelectionMode() const noexcept {
    return markerSelectionMode_;
  }
  void setTemporaryPoint(std::optional<std::size_t> index);
  void setSampleMarkersEnabled(bool enabled);
  [[nodiscard]]
  bool sampleMarkersEnabled() const noexcept {
    return sampleMarkersEnabled_;
  }

 protected:
  void showEvent(QShowEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;

 private:
  void handlePointSelection(const QPoint& position);
  void applySampleMarkers();
  void updateEmptyHint();
  void applySegmentX(bool valid, double lower, double upper);

  Kind kind_{Kind::distribution};
  QCustomPlot* plot_{};
  QLabel* emptyHint_{};
  QCPGraph* currentGraph_{};
  QCPGraph* targetGraph_{};
  QCPGraph* differenceGraph_{};
  QCPGraph* temporaryMarker_{};
  QCPItemRect* segmentZone_{};
  InteractivePlotController* interaction_{};
  XRangeCallback xRangeChanged_;
  FitCallback fitCallback_;
  PointSelectionCallback pointSelectionCallback_;
  std::function<void()> selectionCancelledCallback_;
  std::vector<InverseTargetPoint> targetPoints_;
  bool markerSelectionMode_{false};
  bool sampleMarkersEnabled_{false};
  bool hasData_{false};
  bool hasTargetData_{false};
  bool hasDifferenceData_{false};
  bool gridMismatch_{false};
  bool segmentVisible_{false};
  std::size_t currentPointCount_{0};
  std::size_t targetPointCount_{0};
  bool firstShow_{true};
  bool firstShowFitEnabled_{true};
};

}  // namespace xfoil::gui

// End: src/gui/plots/InversePlotView.h
