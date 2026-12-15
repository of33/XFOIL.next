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

// File: src/gui/model/AddedLoadingSplineDraft.h
// GUI-local absolute Added-Loading draft. It owns the baseline, the current
// x/c,deltaCp control points, the last valid live Loading curve, the derived
// Added Camber and the canonical Delta CL/CM summary. It contains no
// workspace, session or Qt object pointers and delegates every numerical
// evaluation to evaluateAddedLoadingSplineDraft().

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "xfoil/CamberDesignWorkspace.h"
#include "xfoil/CamberSplineDraft.h"

namespace xfoil::gui {

class AddedLoadingSplineDraft {
 public:
  AddedLoadingSplineDraft() = default;

  [[nodiscard]] bool begin(std::vector<AddedLoadingPoint> baseline,
                           CamberEvaluationGrid grid,
                           std::string& error);
  [[nodiscard]] bool beginSeedless(
      std::vector<AddedLoadingPoint> baseline,
      CamberEvaluationGrid grid, std::string& error);
  [[nodiscard]] bool beginNeutral(CamberEvaluationGrid grid,
                                  std::string& error);
  void clear();

  [[nodiscard]]
  bool seedless() const noexcept {
    return seedless_;
  }
  [[nodiscard]]
  const std::vector<AddedLoadingPoint>& applyPoints() const noexcept {
    return seedless_ ? evaluatedLoadingCurve_ : points_;
  }

  [[nodiscard]]
  bool active() const noexcept {
    return active_;
  }
  [[nodiscard]]
  const std::vector<AddedLoadingPoint>& baseline() const noexcept {
    return baseline_;
  }
  [[nodiscard]]
  const std::vector<AddedLoadingPoint>& points() const noexcept {
    return points_;
  }
  [[nodiscard]]
  const std::vector<AddedLoadingPoint>& evaluatedLoading() const noexcept {
    return evaluatedLoading_;
  }
  [[nodiscard]]
  const std::vector<AddedLoadingPoint>&
  evaluatedBaselineLoading() const noexcept {
    return evaluatedBaselineLoading_;
  }
  [[nodiscard]]
  const std::vector<AddedLoadingPoint>& evaluatedLoadingCurve() const noexcept {
    return evaluatedLoadingCurve_;
  }
  [[nodiscard]]
  const std::vector<AddedLoadingPoint>&
  evaluatedBaselineLoadingCurve() const noexcept {
    return evaluatedBaselineLoadingCurve_;
  }
  [[nodiscard]]
  const std::vector<AddedCamberPoint>& evaluatedCamber() const noexcept {
    return evaluatedCamber_;
  }
  [[nodiscard]]
  const std::vector<AddedCamberPoint>&
  evaluatedBaselineCamber() const noexcept {
    return evaluatedBaselineCamber_;
  }
  [[nodiscard]]
  const AddedLoadingSummary& summary() const noexcept {
    return summary_;
  }
  [[nodiscard]]
  const AddedLoadingSummary& baselineSummary() const noexcept {
    return baselineSummary_;
  }
  [[nodiscard]]
  const CamberEvaluationGrid& grid() const noexcept {
    return grid_;
  }

  [[nodiscard]] bool addNode(double x, double y, std::string& error);
  [[nodiscard]] bool removeNode(std::size_t index, std::string& error);
  [[nodiscard]] bool moveNode(std::size_t index, double x, double y,
                              std::string& error);
  [[nodiscard]] bool setControlPoints(
      std::vector<AddedLoadingPoint> points, std::string& error);
  [[nodiscard]] bool revalidate(std::string& error);

  [[nodiscard]] bool slopeBreakLocked(std::size_t index) const noexcept;
  [[nodiscard]] bool endpoint(std::size_t index) const noexcept;
  [[nodiscard]] bool canRemove(std::size_t index) const noexcept;
  [[nodiscard]] double clampedNodeX(std::size_t index,
                                    double x) const noexcept;
  [[nodiscard]] double curveYAt(double x) const noexcept;

  [[nodiscard]] bool beginDrag(std::size_t index) noexcept;
  [[nodiscard]]
  bool dragging() const noexcept {
    return dragging_;
  }
  [[nodiscard]]
  std::size_t dragIndex() const noexcept {
    return dragIndex_;
  }
  void endDrag() noexcept;
  [[nodiscard]] bool cancelDrag();
  [[nodiscard]] bool restoreLastDrag();
  void clearDragUndo() noexcept;

  [[nodiscard]]
  std::optional<std::size_t> activeNode() const noexcept {
    return activeNode_;
  }
  void setActiveNode(std::optional<std::size_t> index) noexcept;

 private:
  [[nodiscard]] bool evaluateBaseline(std::string& error);
  [[nodiscard]] bool evaluateEdited(std::string& error);
  [[nodiscard]] bool evaluateSeedlessEdited(std::string& error);
  [[nodiscard]] bool validateBaseline(
      const std::vector<AddedLoadingPoint>& points,
      std::string& error) const;
  [[nodiscard]] bool validateEdited(
      const std::vector<AddedLoadingPoint>& points,
      std::string& error) const;
  [[nodiscard]] bool validateSeedlessPoints(
      const std::vector<AddedLoadingPoint>& points,
      std::string& error) const;
  [[nodiscard]] double baselineYAt(double x) const noexcept;
  void rebuildLockedX();
  void rebuildAllowedCloseGaps();
  [[nodiscard]] bool allowedBaselineGap(double left,
                                        double right) const noexcept;
  [[nodiscard]] bool isPreservedPairX(double x) const noexcept;
  [[nodiscard]] std::vector<double> preservedPairXValues() const;

  bool active_{false};
  bool seedless_{false};
  std::vector<AddedLoadingPoint> baseline_;
  std::vector<AddedLoadingPoint> points_;
  std::vector<AddedLoadingPoint> evaluatedLoading_;
  std::vector<AddedLoadingPoint> evaluatedBaselineLoading_;
  std::vector<AddedLoadingPoint> evaluatedLoadingCurve_;
  std::vector<AddedLoadingPoint> evaluatedBaselineLoadingCurve_;
  std::vector<AddedCamberPoint> evaluatedCamber_;
  std::vector<AddedCamberPoint> evaluatedBaselineCamber_;
  AddedLoadingSummary summary_;
  AddedLoadingSummary baselineSummary_;
  CamberEvaluationGrid grid_;
  std::vector<double> preservedPairX_;
  std::vector<std::pair<double, double>> allowedCloseGaps_;
  std::vector<bool> lockedX_;
  std::vector<bool> endpoint_;
  std::optional<std::size_t> activeNode_;

  bool dragging_{false};
  std::size_t dragIndex_{0};
  std::vector<AddedLoadingPoint> dragStartPoints_;
  std::vector<AddedLoadingPoint> dragStartEvaluatedLoading_;
  std::vector<AddedLoadingPoint> dragStartEvaluatedBaselineLoading_;
  std::vector<AddedLoadingPoint> dragStartEvaluatedLoadingCurve_;
  std::vector<AddedLoadingPoint> dragStartEvaluatedBaselineLoadingCurve_;
  std::vector<AddedCamberPoint> dragStartEvaluatedCamber_;
  std::vector<AddedCamberPoint> dragStartEvaluatedBaselineCamber_;
  AddedLoadingSummary dragStartSummary_;
  AddedLoadingSummary dragStartBaselineSummary_;
  std::vector<bool> dragStartLockedX_;
  std::vector<bool> dragStartEndpoint_;

  bool lastDragUndoValid_{false};
  std::vector<AddedLoadingPoint> lastDragUndoPoints_;
  std::vector<AddedLoadingPoint> lastDragUndoEvaluatedLoading_;
  std::vector<AddedLoadingPoint> lastDragUndoEvaluatedLoadingCurve_;
  std::vector<AddedCamberPoint> lastDragUndoEvaluatedCamber_;
  AddedLoadingSummary lastDragUndoSummary_;
  std::vector<bool> lastDragUndoLockedX_;
  std::vector<bool> lastDragUndoEndpoint_;
  std::size_t lastDragUndoActive_{0};
};

}  // namespace xfoil::gui

// End: src/gui/model/AddedLoadingSplineDraft.h
