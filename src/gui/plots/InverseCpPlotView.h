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

// File: src/gui/plots/InverseCpPlotView.h
// Read-only Cp and Target-minus-Current Cp plots for one inverse design mode.
// The main plot shows -Cp on the visible axis while the owned Cp values remain
// unchanged; the difference plot keeps the mathematical Cp_target - Cp_current
// sign. The view owns only plot presentation data derived from owning
// snapshots and never touches a workspace or a session.

#pragma once

#include <cstddef>
#include <functional>

#include <QWidget>

#include "xfoil/InverseCpConversion.h"

class QCPGraph;
class QCPItemRect;
class QCustomPlot;
class QLabel;
class QShowEvent;

namespace xfoil::gui {

class InteractivePlotController;
class InverseCpPlotView;

// Keeps only the x ranges of two Cp plots together.
class InverseCpPlotAxisLink {
 public:
  InverseCpPlotAxisLink(InverseCpPlotView* first,
                        InverseCpPlotView* second);
  ~InverseCpPlotAxisLink();

  InverseCpPlotAxisLink(const InverseCpPlotAxisLink&) = delete;
  InverseCpPlotAxisLink& operator=(const InverseCpPlotAxisLink&) = delete;

  void fitBoth();

 private:
  void propagate(InverseCpPlotView* target, double lower, double upper);

  InverseCpPlotView* first_{};
  InverseCpPlotView* second_{};
  bool updating_{false};
};

class InverseCpPlotView : public QWidget {
 public:
  enum class Kind { distribution, difference };

  using XRangeCallback = std::function<void(double lower, double upper)>;
  using FitCallback = std::function<void()>;

  explicit InverseCpPlotView(Kind kind, QWidget* parent = nullptr);
  ~InverseCpPlotView() override;

  InverseCpPlotView(const InverseCpPlotView&) = delete;
  InverseCpPlotView& operator=(const InverseCpPlotView&) = delete;

  // The main plot uses current/target as separate upper/lower curves on the
  // -Cp axis. The difference plot uses Cp_target - Cp_current on the stated
  // x/c union or on the directly matching snapshot grid. hasSegment marks a
  // QDES target segment over the closed x/c range [segmentLowerX,
  // segmentUpperX]; it is ignored when the range is not finite/ordered.
  void setSnapshot(const InverseCpTarget& current,
                   const InverseCpTarget& target, bool hasSegment,
                   double segmentLowerX, double segmentUpperX, bool fit);
  void clear();
  void fitVisibleData();
  void fitYVisibleData();
  void setXRange(double lower, double upper);

  [[nodiscard]]
  bool dataXBounds(double& lower, double& upper) const noexcept;

  [[nodiscard]]
  bool hasData() const noexcept {
    return hasData_;
  }

  [[nodiscard]]
  bool hasTargetData() const noexcept {
    return hasTargetData_;
  }

  [[nodiscard]]
  bool hasDifferenceData() const noexcept {
    return hasDifferenceData_;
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
  void setSampleMarkersEnabled(bool enabled);
  [[nodiscard]]
  bool sampleMarkersEnabled() const noexcept {
    return sampleMarkersEnabled_;
  }

 protected:
  void showEvent(QShowEvent* event) override;

 private:
  void applySampleMarkers();
  void applySegmentX(bool valid, double lower, double upper);
  void updateEmptyHint();
  bool computeDifference(const InverseCpTarget& current,
                         const InverseCpTarget& target);

  Kind kind_{Kind::distribution};
  QCustomPlot* plot_{};
  QLabel* emptyHint_{};
  QCPGraph* currentUpper_{};
  QCPGraph* currentLower_{};
  QCPGraph* targetUpper_{};
  QCPGraph* targetLower_{};
  QCPGraph* differenceUpper_{};
  QCPGraph* differenceLower_{};
  QCPItemRect* segmentZone_{};
  InteractivePlotController* interaction_{};
  XRangeCallback xRangeChanged_;
  FitCallback fitCallback_;
  bool sampleMarkersEnabled_{false};
  bool hasData_{false};
  bool hasTargetData_{false};
  bool hasDifferenceData_{false};
  bool gridMismatch_{false};
  bool segmentVisible_{false};
  std::size_t currentPointCount_{0};
  std::size_t targetPointCount_{0};
  bool firstShow_{true};
};

}  // namespace xfoil::gui

// End: src/gui/plots/InverseCpPlotView.h
