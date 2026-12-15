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

// File: src/gui/model/AddedLoadingSplineDraft.cpp
// GUI-local absolute Added-Loading draft state and validation. The library
// evaluator remains the only Loading/CPCAM/summary implementation.

#include "model/AddedLoadingSplineDraft.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace xfoil::gui {
namespace {

bool finite(double value) {
  return std::isfinite(value);
}

double clamp01(double value) {
  return std::min(1.0, std::max(0.0, value));
}

bool endpointX(double value) {
  return value == 0.0 || value == 1.0;
}

bool belowMinimumSpacing(double spacing) {
  constexpr double roundoff =
      64.0 * std::numeric_limits<double>::epsilon();
  return spacing < camberSplineDraftMinimumSpacing - roundoff;
}

bool pointLess(const AddedLoadingPoint& first,
               const AddedLoadingPoint& second) {
  return first.x < second.x;
}

std::size_t groupEnd(const std::vector<AddedLoadingPoint>& points,
                     std::size_t begin) {
  std::size_t end = begin + 1;
  while (end < points.size() && points[end].x == points[begin].x) {
    ++end;
  }
  return end;
}

}  // namespace

bool AddedLoadingSplineDraft::begin(std::vector<AddedLoadingPoint> baseline,
                                    CamberEvaluationGrid grid,
                                    std::string& error) {
  clear();
  std::stable_sort(baseline.begin(), baseline.end(), pointLess);
  if (!validateBaseline(baseline, error)) {
    clear();
    return false;
  }
  baseline_ = std::move(baseline);
  points_ = baseline_;
  grid_ = std::move(grid);
  preservedPairX_ = preservedPairXValues();
  rebuildAllowedCloseGaps();
  rebuildLockedX();
  active_ = true;
  activeNode_.reset();
  if (!evaluateBaseline(error) || !evaluateEdited(error)) {
    clear();
    return false;
  }
  return true;
}

bool AddedLoadingSplineDraft::beginSeedless(
    std::vector<AddedLoadingPoint> baseline, CamberEvaluationGrid grid,
    std::string& error) {
  clear();
  std::stable_sort(baseline.begin(), baseline.end(), pointLess);
  if (!validateBaseline(baseline, error)) {
    clear();
    return false;
  }
  baseline_ = std::move(baseline);
  points_.clear();
  grid_ = std::move(grid);
  preservedPairX_.clear();
  rebuildAllowedCloseGaps();
  lockedX_.clear();
  endpoint_.clear();
  active_ = true;
  seedless_ = true;
  activeNode_.reset();
  if (!evaluateBaseline(error)) {
    clear();
    return false;
  }
  evaluatedLoading_ = evaluatedBaselineLoadingCurve_;
  evaluatedLoadingCurve_ = evaluatedBaselineLoadingCurve_;
  evaluatedCamber_ = evaluatedBaselineCamber_;
  summary_ = baselineSummary_;
  return true;
}

bool AddedLoadingSplineDraft::beginNeutral(CamberEvaluationGrid grid,
                                           std::string& error) {
  return begin({AddedLoadingPoint{0.0, 0.0},
                AddedLoadingPoint{1.0, 0.0}},
               std::move(grid), error);
}

void AddedLoadingSplineDraft::clear() {
  active_ = false;
  seedless_ = false;
  baseline_.clear();
  points_.clear();
  evaluatedLoading_.clear();
  evaluatedBaselineLoading_.clear();
  evaluatedLoadingCurve_.clear();
  evaluatedBaselineLoadingCurve_.clear();
  evaluatedCamber_.clear();
  evaluatedBaselineCamber_.clear();
  summary_ = AddedLoadingSummary{};
  baselineSummary_ = AddedLoadingSummary{};
  grid_ = CamberEvaluationGrid{};
  preservedPairX_.clear();
  allowedCloseGaps_.clear();
  lockedX_.clear();
  endpoint_.clear();
  activeNode_.reset();
  dragging_ = false;
  dragIndex_ = 0;
  dragStartPoints_.clear();
  dragStartEvaluatedLoading_.clear();
  dragStartEvaluatedBaselineLoading_.clear();
  dragStartEvaluatedLoadingCurve_.clear();
  dragStartEvaluatedBaselineLoadingCurve_.clear();
  dragStartEvaluatedCamber_.clear();
  dragStartEvaluatedBaselineCamber_.clear();
  dragStartSummary_ = AddedLoadingSummary{};
  dragStartBaselineSummary_ = AddedLoadingSummary{};
  dragStartLockedX_.clear();
  dragStartEndpoint_.clear();
  clearDragUndo();
}

bool AddedLoadingSplineDraft::evaluateBaseline(std::string& error) {
  const Result<AddedLoadingDraftEvaluation> result =
      evaluateAddedLoadingSplineDraft(baseline_, grid_);
  if (result.isErr()) {
    error = result.error().message;
    return false;
  }
  evaluatedBaselineLoading_ = result.value().loading;
  evaluatedBaselineLoadingCurve_ = result.value().loadingCurve;
  evaluatedBaselineCamber_ = result.value().addedCamber;
  baselineSummary_ = result.value().summary;
  return true;
}

bool AddedLoadingSplineDraft::evaluateEdited(std::string& error) {
  if (seedless_) {
    return evaluateSeedlessEdited(error);
  }
  const Result<AddedLoadingDraftEvaluation> result =
      evaluateAddedLoadingSplineDraft(points_, grid_);
  if (result.isErr()) {
    error = result.error().message;
    return false;
  }
  evaluatedLoading_ = result.value().loading;
  evaluatedLoadingCurve_ = result.value().loadingCurve;
  evaluatedCamber_ = result.value().addedCamber;
  summary_ = result.value().summary;
  return true;
}

bool AddedLoadingSplineDraft::evaluateSeedlessEdited(
    std::string& error) {
  if (points_.empty()) {
    evaluatedLoading_ = evaluatedBaselineLoadingCurve_;
    evaluatedLoadingCurve_ = evaluatedBaselineLoadingCurve_;
    evaluatedCamber_ = evaluatedBaselineCamber_;
    summary_ = baselineSummary_;
    return true;
  }
  std::vector<AddedLoadingPoint> deltaControls{
      AddedLoadingPoint{0.0, 0.0}};
  deltaControls.reserve(points_.size() + 2);
  for (const AddedLoadingPoint& point : points_) {
    deltaControls.push_back(AddedLoadingPoint{
        point.x, point.deltaCp - baselineYAt(point.x)});
  }
  deltaControls.push_back(AddedLoadingPoint{1.0, 0.0});
  const Result<AddedLoadingDraftEvaluation> delta =
      evaluateAddedLoadingSplineDraft(deltaControls, grid_);
  if (delta.isErr()) {
    error = delta.error().message;
    return false;
  }
  if (delta.value().loadingCurve.size() !=
          evaluatedBaselineLoadingCurve_.size() ||
      delta.value().addedCamber.size() !=
          evaluatedBaselineCamber_.size()) {
    error = "The Added-Loading draft evaluation grids are inconsistent.";
    return false;
  }
  evaluatedLoadingCurve_.resize(evaluatedBaselineLoadingCurve_.size());
  for (std::size_t index = 0;
       index < evaluatedLoadingCurve_.size(); ++index) {
    if (delta.value().loadingCurve[index].x !=
        evaluatedBaselineLoadingCurve_[index].x) {
      error = "The Added-Loading draft evaluation grids are inconsistent.";
      return false;
    }
    evaluatedLoadingCurve_[index] = AddedLoadingPoint{
        evaluatedBaselineLoadingCurve_[index].x,
        evaluatedBaselineLoadingCurve_[index].deltaCp +
            delta.value().loadingCurve[index].deltaCp};
  }
  evaluatedCamber_.resize(evaluatedBaselineCamber_.size());
  for (std::size_t index = 0; index < evaluatedCamber_.size(); ++index) {
    if (delta.value().addedCamber[index].x !=
        evaluatedBaselineCamber_[index].x) {
      error = "The Added-Loading draft evaluation grids are inconsistent.";
      return false;
    }
    evaluatedCamber_[index] = AddedCamberPoint{
        evaluatedBaselineCamber_[index].x,
        evaluatedBaselineCamber_[index].y +
            delta.value().addedCamber[index].y};
  }
  evaluatedLoading_ = evaluatedLoadingCurve_;
  summary_ = AddedLoadingSummary{
      baselineSummary_.deltaLiftCoefficient +
          delta.value().summary.deltaLiftCoefficient,
      baselineSummary_.deltaMomentCoefficient +
          delta.value().summary.deltaMomentCoefficient};
  return true;
}

bool AddedLoadingSplineDraft::validateBaseline(
    const std::vector<AddedLoadingPoint>& points,
    std::string& error) const {
  if (points.size() < 2) {
    error = "At least two Added-Loading control points are required.";
    return false;
  }
  for (const AddedLoadingPoint& point : points) {
    if (!finite(point.x) || !finite(point.deltaCp)) {
      error = "Control-point values must be finite.";
      return false;
    }
    if (point.x < 0.0 || point.x > 1.0) {
      error = "Control-point x/c must lie within [0,1].";
      return false;
    }
  }
  for (std::size_t index = 1; index < points.size(); ++index) {
    if (points[index].x < points[index - 1].x) {
      error = "Control-point x/c rows must be sorted.";
      return false;
    }
  }

  std::size_t leadingEdgeCount = 0;
  std::size_t trailingEdgeCount = 0;
  for (std::size_t index = 0; index < points.size();) {
    const std::size_t end = groupEnd(points, index);
    const std::size_t count = end - index;
    const double x = points[index].x;
    if (x == 0.0) {
      leadingEdgeCount += count;
    } else if (x == 1.0) {
      trailingEdgeCount += count;
    } else if (count > 2) {
      error = "At most two identical inner x/c values are allowed.";
      return false;
    }
    index = end;
  }
  if (leadingEdgeCount != 1 || trailingEdgeCount != 1) {
    error = "Added Loading requires exactly one x/c = 0 and one x/c = 1.";
    return false;
  }
  return true;
}

bool AddedLoadingSplineDraft::validateEdited(
    const std::vector<AddedLoadingPoint>& points,
    std::string& error) const {
  if (!validateBaseline(points, error)) {
    return false;
  }
  for (double pairX : preservedPairX_) {
    std::size_t count = 0;
    for (const AddedLoadingPoint& point : points) {
      if (point.x == pairX) {
        ++count;
      }
    }
    if (count != 2) {
      error = "Existing slope-break pairs must be preserved.";
      return false;
    }
  }
  for (std::size_t index = 0; index < points.size();) {
    const std::size_t end = groupEnd(points, index);
    if (end - index == 2 && !isPreservedPairX(points[index].x)) {
      error = "New slope-break pairs cannot be created in the draft editor.";
      return false;
    }
    index = end;
  }
  std::size_t lastGroupStart = 0;
  for (std::size_t index = 0; index < points.size();) {
    const std::size_t end = groupEnd(points, index);
    if (index > 0) {
      const double right = points[index].x;
      const double left = points[lastGroupStart].x;
      if (right > left && belowMinimumSpacing(right - left) &&
          !allowedBaselineGap(left, right)) {
        error = "Control-point x/c spacing is below the draft minimum.";
        return false;
      }
    }
    lastGroupStart = index;
    index = end;
  }
  return true;
}

bool AddedLoadingSplineDraft::validateSeedlessPoints(
    const std::vector<AddedLoadingPoint>& points,
    std::string& error) const {
  for (std::size_t index = 0; index < points.size(); ++index) {
    const AddedLoadingPoint& point = points[index];
    if (!finite(point.x) || !finite(point.deltaCp)) {
      error = "Control-point values must be finite.";
      return false;
    }
    if (!(point.x > 0.0 && point.x < 1.0)) {
      error = "Draft control-point x/c must lie strictly inside (0,1).";
      return false;
    }
    if (point.x < camberSplineDraftMinimumSpacing ||
        1.0 - point.x < camberSplineDraftMinimumSpacing) {
      error = "Draft control-point x/c is too close to an endpoint.";
      return false;
    }
    if (index > 0) {
      const double spacing = point.x - points[index - 1].x;
      if (spacing < 0.0) {
        error = "Control-point x/c rows must be sorted.";
        return false;
      }
      if (belowMinimumSpacing(spacing)) {
        error = "Control-point x/c spacing is below the draft minimum.";
        return false;
      }
    }
  }
  return true;
}

double AddedLoadingSplineDraft::baselineYAt(double x) const noexcept {
  if (evaluatedBaselineLoadingCurve_.empty() || !finite(x)) {
    return 0.0;
  }
  if (x <= evaluatedBaselineLoadingCurve_.front().x) {
    return evaluatedBaselineLoadingCurve_.front().deltaCp;
  }
  if (x >= evaluatedBaselineLoadingCurve_.back().x) {
    return evaluatedBaselineLoadingCurve_.back().deltaCp;
  }
  const auto upper = std::lower_bound(
      evaluatedBaselineLoadingCurve_.begin(),
      evaluatedBaselineLoadingCurve_.end(), x,
      [](const AddedLoadingPoint& point, double value) {
        return point.x < value;
      });
  const AddedLoadingPoint& high = *upper;
  const AddedLoadingPoint& low = *(upper - 1);
  const double span = high.x - low.x;
  if (!(span > 0.0)) {
    return high.deltaCp;
  }
  return low.deltaCp +
         (x - low.x) / span * (high.deltaCp - low.deltaCp);
}

std::vector<double> AddedLoadingSplineDraft::preservedPairXValues() const {
  std::vector<double> result;
  for (std::size_t index = 0; index < baseline_.size();) {
    const std::size_t end = groupEnd(baseline_, index);
    if (end - index == 2) {
      const double x = baseline_[index].x;
      if (x > 0.0 && x < 1.0) {
        result.push_back(x);
      }
    }
    index = end;
  }
  return result;
}

void AddedLoadingSplineDraft::rebuildAllowedCloseGaps() {
  allowedCloseGaps_.clear();
  std::size_t lastGroupStart = 0;
  for (std::size_t index = 0; index < baseline_.size();) {
    const std::size_t end = groupEnd(baseline_, index);
    if (index > 0) {
      const double right = baseline_[index].x;
      const double left = baseline_[lastGroupStart].x;
      if (right > left && belowMinimumSpacing(right - left)) {
        allowedCloseGaps_.push_back({left, right});
      }
    }
    lastGroupStart = index;
    index = end;
  }
}

bool AddedLoadingSplineDraft::allowedBaselineGap(
    double left, double right) const noexcept {
  return std::find(allowedCloseGaps_.begin(), allowedCloseGaps_.end(),
                   std::pair<double, double>{left, right}) !=
         allowedCloseGaps_.end();
}

bool AddedLoadingSplineDraft::isPreservedPairX(double x) const noexcept {
  return std::find(preservedPairX_.begin(), preservedPairX_.end(), x) !=
         preservedPairX_.end();
}

void AddedLoadingSplineDraft::rebuildLockedX() {
  lockedX_.assign(points_.size(), false);
  endpoint_.assign(points_.size(), false);
  if (seedless_) {
    return;
  }
  for (std::size_t index = 0; index < points_.size(); ++index) {
    endpoint_[index] = endpointX(points_[index].x);
    lockedX_[index] = isPreservedPairX(points_[index].x);
  }
}

bool AddedLoadingSplineDraft::addNode(double x, double y,
                                      std::string& error) {
  if (!active_) {
    error = "No Added-Loading draft is active.";
    return false;
  }
  if (!finite(x) || !finite(y) || x <= 0.0 || x >= 1.0) {
    error = "The new control point must be finite with x/c in (0,1).";
    return false;
  }
  if (seedless_ && (x < camberSplineDraftMinimumSpacing ||
                    1.0 - x < camberSplineDraftMinimumSpacing)) {
    error = "There is no valid interval for a new control point.";
    return false;
  }
  std::size_t position = 0;
  while (position < points_.size() && points_[position].x < x) {
    ++position;
  }
  if (position < points_.size() && points_[position].x == x) {
    error = "A control point already exists at this x/c.";
    return false;
  }
  if (position > 0 &&
      belowMinimumSpacing(x - points_[position - 1].x)) {
    error = "There is no valid interval for a new control point.";
    return false;
  }
  if (position < points_.size() &&
      belowMinimumSpacing(points_[position].x - x)) {
    error = "There is no valid interval for a new control point.";
    return false;
  }

  const std::vector<AddedLoadingPoint> previousPoints = points_;
  const std::vector<bool> previousLocked = lockedX_;
  const std::vector<bool> previousEndpoint = endpoint_;
  points_.insert(points_.begin() + static_cast<std::ptrdiff_t>(position),
                 AddedLoadingPoint{x, y});
  rebuildLockedX();
  if (!evaluateEdited(error)) {
    points_ = previousPoints;
    lockedX_ = previousLocked;
    endpoint_ = previousEndpoint;
    return false;
  }
  activeNode_ = position;
  clearDragUndo();
  return true;
}

bool AddedLoadingSplineDraft::removeNode(std::size_t index,
                                         std::string& error) {
  if (!active_) {
    error = "No Added-Loading draft is active.";
    return false;
  }
  if (index >= points_.size()) {
    error = "The selected control point no longer exists.";
    return false;
  }
  if (seedless_) {
    const std::vector<AddedLoadingPoint> previousPoints = points_;
    points_.erase(points_.begin() + static_cast<std::ptrdiff_t>(index));
    lockedX_.assign(points_.size(), false);
    endpoint_.assign(points_.size(), false);
    if (!evaluateEdited(error)) {
      points_ = previousPoints;
      lockedX_.assign(points_.size(), false);
      endpoint_.assign(points_.size(), false);
      return false;
    }
    if (activeNode_.has_value()) {
      if (*activeNode_ == index) {
        activeNode_ = points_.empty()
                          ? std::nullopt
                          : std::optional<std::size_t>(
                                std::min(index, points_.size() - 1));
      } else if (*activeNode_ > index) {
        *activeNode_ = *activeNode_ - 1;
      }
    }
    clearDragUndo();
    return true;
  }
  if (endpoint_[index]) {
    error = "LE/TE control points cannot be removed.";
    return false;
  }
  if (lockedX_[index]) {
    error = "Slope-break control points cannot be removed individually.";
    return false;
  }
  if (points_.size() <= 2) {
    error = "At least two control points must remain.";
    return false;
  }

  const std::vector<AddedLoadingPoint> previousPoints = points_;
  const std::vector<bool> previousLocked = lockedX_;
  const std::vector<bool> previousEndpoint = endpoint_;
  points_.erase(points_.begin() + static_cast<std::ptrdiff_t>(index));
  rebuildLockedX();
  if (!evaluateEdited(error)) {
    points_ = previousPoints;
    lockedX_ = previousLocked;
    endpoint_ = previousEndpoint;
    return false;
  }
  if (activeNode_.has_value()) {
    if (*activeNode_ == index) {
      activeNode_ = points_.empty()
                        ? std::nullopt
                        : std::optional<std::size_t>(
                              std::min(index, points_.size() - 1));
    } else if (*activeNode_ > index) {
      *activeNode_ = *activeNode_ - 1;
    }
  }
  clearDragUndo();
  return true;
}

double AddedLoadingSplineDraft::clampedNodeX(std::size_t index,
                                             double x) const noexcept {
  if (index >= points_.size()) {
    return clamp01(x);
  }
  if (endpoint_[index] || lockedX_[index]) {
    return points_[index].x;
  }
  const double lower =
      index > 0
          ? points_[index - 1].x + camberSplineDraftMinimumSpacing
          : (seedless_ ? camberSplineDraftMinimumSpacing : 0.0);
  const double upper =
      index + 1 < points_.size()
          ? points_[index + 1].x - camberSplineDraftMinimumSpacing
          : (seedless_ ? 1.0 - camberSplineDraftMinimumSpacing : 1.0);
  if (!(lower <= upper)) {
    return points_[index].x;
  }
  return std::min(upper, std::max(lower, clamp01(x)));
}

bool AddedLoadingSplineDraft::moveNode(std::size_t index, double x,
                                       double y, std::string& error) {
  if (!active_) {
    error = "No Added-Loading draft is active.";
    return false;
  }
  if (index >= points_.size()) {
    error = "The selected control point no longer exists.";
    return false;
  }
  if (!finite(y)) {
    error = "The control-point deltaCp must be finite.";
    return false;
  }
  const AddedLoadingPoint previous = points_[index];
  if (endpoint_[index] || lockedX_[index]) {
    points_[index].deltaCp = y;
  } else {
    if (!finite(x)) {
      error = "The control-point x/c must be finite.";
      return false;
    }
    points_[index] = AddedLoadingPoint{clampedNodeX(index, x), y};
  }
  if (!evaluateEdited(error)) {
    points_[index] = previous;
    return false;
  }
  if (!dragging_) {
    clearDragUndo();
  }
  activeNode_ = index;
  return true;
}

bool AddedLoadingSplineDraft::setControlPoints(
    std::vector<AddedLoadingPoint> points, std::string& error) {
  if (!active_) {
    error = "No Added-Loading draft is active.";
    return false;
  }
  if (seedless_) {
    std::stable_sort(points.begin(), points.end(), pointLess);
    if (!validateSeedlessPoints(points, error)) {
      return false;
    }
    const std::vector<AddedLoadingPoint> previousPoints = points_;
    points_ = std::move(points);
    lockedX_.assign(points_.size(), false);
    endpoint_.assign(points_.size(), false);
    if (!evaluateEdited(error)) {
      points_ = previousPoints;
      lockedX_.assign(points_.size(), false);
      endpoint_.assign(points_.size(), false);
      return false;
    }
    activeNode_.reset();
    clearDragUndo();
    return true;
  }
  if (!validateEdited(points, error)) {
    return false;
  }
  const std::vector<AddedLoadingPoint> previousPoints = points_;
  const std::vector<bool> previousLocked = lockedX_;
  const std::vector<bool> previousEndpoint = endpoint_;
  points_ = std::move(points);
  rebuildLockedX();
  if (!evaluateEdited(error)) {
    points_ = previousPoints;
    lockedX_ = previousLocked;
    endpoint_ = previousEndpoint;
    return false;
  }
  activeNode_.reset();
  clearDragUndo();
  return true;
}

bool AddedLoadingSplineDraft::revalidate(std::string& error) {
  if (!active_) {
    error = "No Added-Loading draft is active.";
    return false;
  }
  return evaluateEdited(error);
}

bool AddedLoadingSplineDraft::slopeBreakLocked(
    std::size_t index) const noexcept {
  return index < lockedX_.size() && lockedX_[index];
}

bool AddedLoadingSplineDraft::endpoint(std::size_t index) const noexcept {
  return index < endpoint_.size() && endpoint_[index];
}

bool AddedLoadingSplineDraft::canRemove(std::size_t index) const noexcept {
  if (index >= points_.size()) {
    return false;
  }
  if (seedless_) {
    return true;
  }
  return !endpoint_[index] && !lockedX_[index] && points_.size() > 2;
}

double AddedLoadingSplineDraft::curveYAt(double x) const noexcept {
  if (evaluatedLoadingCurve_.empty() || !finite(x)) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  if (x <= evaluatedLoadingCurve_.front().x) {
    return evaluatedLoadingCurve_.front().deltaCp;
  }
  if (x >= evaluatedLoadingCurve_.back().x) {
    return evaluatedLoadingCurve_.back().deltaCp;
  }
  const auto upper = std::lower_bound(
      evaluatedLoadingCurve_.begin(), evaluatedLoadingCurve_.end(), x,
      [](const AddedLoadingPoint& point, double value) {
        return point.x < value;
      });
  const AddedLoadingPoint& high = *upper;
  const AddedLoadingPoint& low = *(upper - 1);
  const double span = high.x - low.x;
  if (!(span > 0.0)) {
    return high.deltaCp;
  }
  return low.deltaCp +
         (x - low.x) / span * (high.deltaCp - low.deltaCp);
}

bool AddedLoadingSplineDraft::beginDrag(std::size_t index) noexcept {
  if (!active_ || index >= points_.size()) {
    return false;
  }
  dragIndex_ = index;
  dragStartPoints_ = points_;
  dragStartEvaluatedLoading_ = evaluatedLoading_;
  dragStartEvaluatedBaselineLoading_ = evaluatedBaselineLoading_;
  dragStartEvaluatedLoadingCurve_ = evaluatedLoadingCurve_;
  dragStartEvaluatedBaselineLoadingCurve_ = evaluatedBaselineLoadingCurve_;
  dragStartEvaluatedCamber_ = evaluatedCamber_;
  dragStartEvaluatedBaselineCamber_ = evaluatedBaselineCamber_;
  dragStartSummary_ = summary_;
  dragStartBaselineSummary_ = baselineSummary_;
  dragStartLockedX_ = lockedX_;
  dragStartEndpoint_ = endpoint_;
  dragging_ = true;
  activeNode_ = index;
  clearDragUndo();
  return true;
}

void AddedLoadingSplineDraft::endDrag() noexcept {
  if (!dragging_) {
    return;
  }
  dragging_ = false;
  lastDragUndoPoints_ = dragStartPoints_;
  lastDragUndoEvaluatedLoading_ = dragStartEvaluatedLoading_;
  lastDragUndoEvaluatedLoadingCurve_ = dragStartEvaluatedLoadingCurve_;
  lastDragUndoEvaluatedCamber_ = dragStartEvaluatedCamber_;
  lastDragUndoSummary_ = dragStartSummary_;
  lastDragUndoLockedX_ = dragStartLockedX_;
  lastDragUndoEndpoint_ = dragStartEndpoint_;
  lastDragUndoActive_ = dragIndex_;
  lastDragUndoValid_ = true;
}

bool AddedLoadingSplineDraft::cancelDrag() {
  if (!dragging_) {
    return false;
  }
  points_ = dragStartPoints_;
  evaluatedLoading_ = dragStartEvaluatedLoading_;
  evaluatedBaselineLoading_ = dragStartEvaluatedBaselineLoading_;
  evaluatedLoadingCurve_ = dragStartEvaluatedLoadingCurve_;
  evaluatedBaselineLoadingCurve_ = dragStartEvaluatedBaselineLoadingCurve_;
  evaluatedCamber_ = dragStartEvaluatedCamber_;
  evaluatedBaselineCamber_ = dragStartEvaluatedBaselineCamber_;
  summary_ = dragStartSummary_;
  baselineSummary_ = dragStartBaselineSummary_;
  lockedX_ = dragStartLockedX_;
  endpoint_ = dragStartEndpoint_;
  dragging_ = false;
  lastDragUndoValid_ = false;
  activeNode_ = dragIndex_ < points_.size()
                    ? std::optional<std::size_t>(dragIndex_)
                    : std::nullopt;
  return true;
}

bool AddedLoadingSplineDraft::restoreLastDrag() {
  if (!lastDragUndoValid_) {
    return false;
  }
  points_ = lastDragUndoPoints_;
  evaluatedLoading_ = lastDragUndoEvaluatedLoading_;
  evaluatedLoadingCurve_ = lastDragUndoEvaluatedLoadingCurve_;
  evaluatedCamber_ = lastDragUndoEvaluatedCamber_;
  summary_ = lastDragUndoSummary_;
  lockedX_ = lastDragUndoLockedX_;
  endpoint_ = lastDragUndoEndpoint_;
  activeNode_ = lastDragUndoActive_ < points_.size()
                    ? std::optional<std::size_t>(lastDragUndoActive_)
                    : std::nullopt;
  lastDragUndoValid_ = false;
  return true;
}

void AddedLoadingSplineDraft::clearDragUndo() noexcept {
  lastDragUndoValid_ = false;
  lastDragUndoPoints_.clear();
  lastDragUndoEvaluatedLoading_.clear();
  lastDragUndoEvaluatedLoadingCurve_.clear();
  lastDragUndoEvaluatedCamber_.clear();
  lastDragUndoSummary_ = AddedLoadingSummary{};
  lastDragUndoLockedX_.clear();
  lastDragUndoEndpoint_.clear();
  lastDragUndoActive_ = 0;
}

void AddedLoadingSplineDraft::setActiveNode(
    std::optional<std::size_t> index) noexcept {
  if (index.has_value() && *index < points_.size()) {
    activeNode_ = index;
  } else {
    activeNode_.reset();
  }
}

}  // namespace xfoil::gui

// End: src/gui/model/AddedLoadingSplineDraft.cpp
