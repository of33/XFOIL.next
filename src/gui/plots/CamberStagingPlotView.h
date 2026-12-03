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

// File: src/gui/plots/CamberStagingPlotView.h
// Added-Camber or Added-Loading plot from an owning CamberStagingReport.
// The axis link keeps only the x/c ranges of the two staging plots together.

#pragma once

#include <cstddef>
#include <functional>

#include <QWidget>

#include "xfoil/CamberDesignWorkspace.h"

class QCPGraph;
class QCustomPlot;
class QLabel;
class QShowEvent;

namespace xfoil::gui {

class InteractivePlotController;
class CamberStagingPlotView;

class CamberStagingPlotView : public QWidget {
 public:
  enum class Kind { addedCamber, addedLoading };

  using XRangeCallback = std::function<void(double lower, double upper)>;
  using FitCallback = std::function<void()>;

  explicit CamberStagingPlotView(Kind kind, QWidget* parent = nullptr);
  ~CamberStagingPlotView() override;

  CamberStagingPlotView(const CamberStagingPlotView&) = delete;
  CamberStagingPlotView& operator=(const CamberStagingPlotView&) = delete;

  void setReport(const CamberStagingReport& report, bool fit);
  void clear();
  void fitVisibleData();
  void fitWithXRange(double lower, double upper);
  void setXRange(double lower, double upper);
  void setSampleMarkersEnabled(bool enabled);
  [[nodiscard]]
  bool sampleMarkersEnabled() const noexcept {
    return sampleMarkersEnabled_;
  }

  [[nodiscard]]
  bool dataXBounds(double& lower, double& upper) const noexcept;

  [[nodiscard]]
  bool hasData() const noexcept {
    return hasData_;
  }

  [[nodiscard]]
  std::size_t pointCount() const noexcept;
  [[nodiscard]]
  bool hasLoadingSummary() const noexcept {
    return hasSummary_;
  }

  [[nodiscard]]
  double xRangeLower() const;
  [[nodiscard]]
  double xRangeUpper() const;
  [[nodiscard]]
  double yRangeLower() const;
  [[nodiscard]]
  double yRangeUpper() const;

  [[nodiscard]]
  Kind kind() const noexcept {
    return kind_;
  }

  void setXRangeChangedCallback(XRangeCallback callback);
  void setFitCallback(FitCallback callback);

 protected:
  void showEvent(QShowEvent* event) override;

 private:
  void updateEmptyHint();
  void updateSummary(const CamberStagingReport& report);
  void applySampleMarkers();

  Kind kind_{Kind::addedCamber};
  QCustomPlot* plot_{};
  QLabel* emptyHint_{};
  QLabel* summaryLabel_{};
  QCPGraph* graph_{};
  InteractivePlotController* interaction_{};
  XRangeCallback xRangeChanged_;
  FitCallback fitCallback_;
  bool hasData_{false};
  bool hasSummary_{false};
  bool sampleMarkersEnabled_{false};
  bool firstShow_{true};
};

class CamberStagingAxisLink {
 public:
  CamberStagingAxisLink(CamberStagingPlotView* first,
                        CamberStagingPlotView* second);
  ~CamberStagingAxisLink();

  CamberStagingAxisLink(const CamberStagingAxisLink&) = delete;
  CamberStagingAxisLink& operator=(const CamberStagingAxisLink&) = delete;

  void fitBoth();

 private:
  void propagate(CamberStagingPlotView* target, double lower,
                 double upper);

  CamberStagingPlotView* first_{};
  CamberStagingPlotView* second_{};
  bool syncing_{false};
};

}  // namespace xfoil::gui

// End: src/gui/plots/CamberStagingPlotView.h
