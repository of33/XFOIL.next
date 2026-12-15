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
// Added-Camber or Added-Loading plot from an owning CamberStagingReport. Each
// view owns its full pan/zoom/fit state. The Added-Camber view additionally
// presents the local absolute spline draft and its node interaction.

#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <vector>

#include <QPoint>
#include <QString>
#include <QWidget>

#include "xfoil/CamberDesignWorkspace.h"

class QCPGraph;
class QCustomPlot;
class QEvent;
class QLabel;
class QShowEvent;

namespace xfoil::gui {

class InteractivePlotController;

class CamberStagingPlotView : public QWidget {
 public:
  enum class Kind { addedCamber, addedLoading };

  using XRangeCallback = std::function<void(double lower, double upper)>;
  using FitCallback = std::function<void()>;
  using DraftAddCallback = std::function<bool(double x, double y)>;
  using DraftDeleteCallback = std::function<bool(std::size_t index)>;
  using DraftDragStartCallback = std::function<bool(std::size_t index)>;
  using DraftDragMoveCallback =
      std::function<bool(std::size_t index, double x, double y)>;
  using DraftDragEndCallback = std::function<void()>;
  using DraftDragCancelCallback = std::function<void()>;
  using DraftEscapeCallback = std::function<bool()>;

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

  // Absolute Added-Camber draft presentation. baseline and edited are owning
  // public curve samples; controlPoints are the absolute draft nodes and
  // lockedX marks the preserve-only slope-break pair. The view never mutates a
  // workspace and contains no spline implementation.
  void setDraft(const std::vector<AddedCamberPoint>& baseline,
                const std::vector<AddedCamberPoint>& edited,
                const std::vector<AddedCamberPoint>& controlPoints,
                const std::vector<bool>& lockedX,
                std::optional<std::size_t> active, bool fit);
  void setLoadingDraft(
      const std::vector<AddedLoadingPoint>& baseline,
      const std::vector<AddedLoadingPoint>& editedCurve,
      const std::vector<AddedLoadingPoint>& controlPoints,
      const std::vector<bool>& lockedX,
      const std::vector<bool>& endpoint,
      std::optional<std::size_t> active,
      const AddedLoadingSummary& summary, bool fit);
  void setLoadingAppliedComparison(
      const std::vector<AddedLoadingPoint>& appliedCurve,
      const std::vector<AddedLoadingPoint>& previousBaseline,
      const std::vector<AddedLoadingPoint>& controlPoints,
      const AddedLoadingSummary& summary, bool fit);
  void setDerivedCamberDraft(const std::vector<AddedCamberPoint>& baseline,
                             const std::vector<AddedCamberPoint>& edited,
                             const QString& notice, bool fit);
  void clearDerivedCamberDraft();
  void clearLoadingDraft();
  void setLoadingDraftSummary(const AddedLoadingSummary& summary);
  void setAppliedComparison(
      const std::vector<AddedCamberPoint>& applied,
      const std::vector<AddedCamberPoint>& previousBaseline,
      const std::vector<AddedCamberPoint>& controlPoints, bool fit);
  void clearDraft();
  void clearAppliedComparison();
  void setDraftEditingEnabled(bool enabled);
  [[nodiscard]]
  bool draftActive() const noexcept {
    return draftActive_;
  }
  [[nodiscard]]
  bool draftEditingEnabled() const noexcept {
    return draftEditingEnabled_;
  }
  [[nodiscard]]
  bool draftDragActive() const noexcept {
    return draggingNode_;
  }
  void cancelDraftDrag();

  void setDraftAddCallback(DraftAddCallback callback);
  void setDraftDeleteCallback(DraftDeleteCallback callback);
  void setDraftDragStartCallback(DraftDragStartCallback callback);
  void setDraftDragMoveCallback(DraftDragMoveCallback callback);
  void setDraftDragEndCallback(DraftDragEndCallback callback);
  void setDraftDragCancelCallback(DraftDragCancelCallback callback);
  void setDraftEscapeCallback(DraftEscapeCallback callback);

  void setXRangeChangedCallback(XRangeCallback callback);
  void setFitCallback(FitCallback callback);

 protected:
  void showEvent(QShowEvent* event) override;
  bool eventFilter(QObject* watched, QEvent* event) override;

 private:
  void setupDraftGraphs();
  void updateEmptyHint();
  void updateSummary(const CamberStagingReport& report);
  void showSummary(const std::optional<AddedLoadingSummary>& summary);
  void applySampleMarkers();
  void applyDraftGraphs();
  void updateDraftLegend();
  [[nodiscard]] bool nearestNode(const QPoint& position,
                                 std::size_t& index,
                                 bool includeLocked) const;
  [[nodiscard]] bool nearestCurveHit(const QPoint& position) const;
  [[nodiscard]] double graphDistancePixels(QCPGraph* graph,
                                           const QPoint& position) const;
  [[nodiscard]] double curveYAt(double x) const;
  void finishDraftDrag(bool cancelled);
  [[nodiscard]] std::vector<QCPGraph*> visibleCurveGraphs() const;

  Kind kind_{Kind::addedCamber};
  QCustomPlot* plot_{};
  QLabel* emptyHint_{};
  QLabel* summaryLabel_{};
  QLabel* draftLegend_{};
  QCPGraph* graph_{};
  QCPGraph* baselineGraph_{};
  QCPGraph* editedGraph_{};
  QCPGraph* nodeGraph_{};
  QCPGraph* lockedNodeGraph_{};
  QCPGraph* activeNodeGraph_{};
  QCPGraph* appliedNodeGraph_{};
  QCPGraph* endpointNodeGraph_{};
  QCPGraph* comparisonGraph_{};
  InteractivePlotController* interaction_{};
  XRangeCallback xRangeChanged_;
  FitCallback fitCallback_;
  DraftAddCallback draftAddCallback_;
  DraftDeleteCallback draftDeleteCallback_;
  DraftDragStartCallback draftDragStartCallback_;
  DraftDragMoveCallback draftDragMoveCallback_;
  DraftDragEndCallback draftDragEndCallback_;
  DraftDragCancelCallback draftDragCancelCallback_;
  DraftEscapeCallback draftEscapeCallback_;
  std::vector<AddedCamberPoint> draftBaseline_;
  std::vector<AddedCamberPoint> draftEdited_;
  std::vector<AddedCamberPoint> draftControl_;
  std::vector<bool> draftLocked_;
  std::vector<bool> draftEndpoint_;
  std::optional<std::size_t> activeNode_;
  QString draftNotice_;
  bool hasData_{false};
  bool hasSummary_{false};
  bool sampleMarkersEnabled_{false};
  bool firstShow_{true};
  bool draftActive_{false};
  bool appliedComparisonActive_{false};
  bool draftEditingEnabled_{false};
  bool draggingNode_{false};
  std::size_t dragIndex_{0};
};

}  // namespace xfoil::gui

// End: src/gui/plots/CamberStagingPlotView.h
