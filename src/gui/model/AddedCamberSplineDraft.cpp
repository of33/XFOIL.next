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

// File: src/gui/model/AddedCamberSplineDraft.cpp
// GUI-local absolute Added-Camber draft state and validation. The library
// evaluator remains the only spline implementation.

#include "model/AddedCamberSplineDraft.h"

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

bool belowMinimumSpacing(double spacing) {
  constexpr double roundoff =
      64.0 * std::numeric_limits<double>::epsilon();
  return spacing < camberSplineDraftMinimumSpacing - roundoff;
}

bool pointLess(const AddedCamberPoint& first,
               const AddedCamberPoint& second) {
  return first.x < second.x;
}

std::size_t groupEnd(const std::vector<AddedCamberPoint>& points,
                     std::size_t begin) {
  std::size_t end = begin + 1;
  while (end < points.size() && points[end].x == points[begin].x) {
    ++end;
  }
  return end;
}

}  // namespace

bool AddedCamberSplineDraft::begin(std::vector<AddedCamberPoint> baseline,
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
  rebuildLockedX();
  active_ = true;
  activeNode_.reset();
  if (!evaluateBaseline(error) || !evaluateEdited(error)) {
    clear();
    return false;
  }
  return true;
}

bool AddedCamberSplineDraft::beginSeedless(
    std::vector<AddedCamberPoint> baseline, CamberEvaluationGrid grid,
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
  lockedX_.clear();
  active_ = true;
  seedless_ = true;
  activeNode_.reset();
  if (!evaluateBaseline(error)) {
    clear();
    return false;
  }
  evaluated_ = evaluatedBaseline_;
  return true;
}

bool AddedCamberSplineDraft::beginNeutral(CamberEvaluationGrid grid,
                                          std::string& error) {
  return begin({AddedCamberPoint{0.0, 0.0}, AddedCamberPoint{1.0, 0.0}},
               std::move(grid), error);
}

void AddedCamberSplineDraft::clear() {
  active_ = false;
  seedless_ = false;
  baseline_.clear();
  points_.clear();
  evaluated_.clear();
  evaluatedBaseline_.clear();
  grid_ = CamberEvaluationGrid{};
  preservedPairX_.clear();
  lockedX_.clear();
  activeNode_.reset();
  dragging_ = false;
  dragIndex_ = 0;
  dragStartPoints_.clear();
  dragStartEvaluated_.clear();
  dragStartLockedX_.clear();
  clearDragUndo();
}

bool AddedCamberSplineDraft::evaluateBaseline(std::string& error) {
  const Result<std::vector<AddedCamberPoint>> result =
      evaluateAddedCamberSplineDraft(baseline_, grid_);
  if (result.isErr()) {
    error = result.error().message;
    return false;
  }
  evaluatedBaseline_ = result.value();
  return true;
}

bool AddedCamberSplineDraft::evaluateEdited(std::string& error) {
  if (seedless_) {
    return evaluateSeedlessEdited(error);
  }
  const Result<std::vector<AddedCamberPoint>> result =
      evaluateAddedCamberSplineDraft(points_, grid_);
  if (result.isErr()) {
    error = result.error().message;
    return false;
  }
  evaluated_ = result.value();
  return true;
}

bool AddedCamberSplineDraft::evaluateSeedlessEdited(
    std::string& error) {
  if (points_.empty()) {
    evaluated_ = evaluatedBaseline_;
    return true;
  }
  std::vector<AddedCamberPoint> deltaControls{
      AddedCamberPoint{0.0, 0.0}};
  deltaControls.reserve(points_.size() + 2);
  for (const AddedCamberPoint& point : points_) {
    deltaControls.push_back(AddedCamberPoint{
        point.x, point.y - baselineYAt(point.x)});
  }
  deltaControls.push_back(AddedCamberPoint{1.0, 0.0});
  const Result<std::vector<AddedCamberPoint>> delta =
      evaluateAddedCamberSplineDraft(deltaControls, grid_);
  if (delta.isErr()) {
    error = delta.error().message;
    return false;
  }
  if (delta.value().size() != evaluatedBaseline_.size()) {
    error = "The Added-Camber draft evaluation grids are inconsistent.";
    return false;
  }
  evaluated_.resize(evaluatedBaseline_.size());
  for (std::size_t index = 0; index < evaluated_.size(); ++index) {
    if (delta.value()[index].x != evaluatedBaseline_[index].x) {
      error = "The Added-Camber draft evaluation grids are inconsistent.";
      return false;
    }
    evaluated_[index] = AddedCamberPoint{
        evaluatedBaseline_[index].x,
        evaluatedBaseline_[index].y + delta.value()[index].y};
  }
  return true;
}

bool AddedCamberSplineDraft::validateBaseline(
    const std::vector<AddedCamberPoint>& points,
    std::string& error) const {
  if (points.size() < 2) {
    error = "At least two Added-Camber control points are required.";
    return false;
  }
  for (const AddedCamberPoint& point : points) {
    if (!finite(point.x) || !finite(point.y)) {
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
  for (std::size_t index = 0; index < points.size();) {
    const std::size_t end = groupEnd(points, index);
    const std::size_t count = end - index;
    const double x = points[index].x;
    if (count > 2) {
      error = "At most two identical inner x/c values are allowed.";
      return false;
    }
    if (count == 2 && !(x > 0.0 && x < 1.0)) {
      error = "Duplicate x/c values are only allowed at inner slope breaks.";
      return false;
    }
    if (index > 0 && belowMinimumSpacing(x - points[index - 1].x)) {
      error = "Control-point x/c spacing is below the draft minimum.";
      return false;
    }
    index = end;
  }
  return true;
}

bool AddedCamberSplineDraft::validateEdited(
    const std::vector<AddedCamberPoint>& points,
    std::string& error) const {
  if (!validateBaseline(points, error)) {
    return false;
  }
  for (double pairX : preservedPairX_) {
    std::size_t count = 0;
    for (const AddedCamberPoint& point : points) {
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
  return true;
}

bool AddedCamberSplineDraft::validateSeedlessPoints(
    const std::vector<AddedCamberPoint>& points,
    std::string& error) const {
  for (std::size_t index = 0; index < points.size(); ++index) {
    const AddedCamberPoint& point = points[index];
    if (!finite(point.x) || !finite(point.y)) {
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

double AddedCamberSplineDraft::baselineYAt(double x) const noexcept {
  if (evaluatedBaseline_.empty() || !finite(x)) {
    return 0.0;
  }
  if (x <= evaluatedBaseline_.front().x) {
    return evaluatedBaseline_.front().y;
  }
  if (x >= evaluatedBaseline_.back().x) {
    return evaluatedBaseline_.back().y;
  }
  const auto upper = std::lower_bound(
      evaluatedBaseline_.begin(), evaluatedBaseline_.end(), x,
      [](const AddedCamberPoint& point, double value) {
        return point.x < value;
      });
  const AddedCamberPoint& high = *upper;
  const AddedCamberPoint& low = *(upper - 1);
  const double span = high.x - low.x;
  if (!(span > 0.0)) {
    return high.y;
  }
  return low.y + (x - low.x) / span * (high.y - low.y);
}

std::vector<double> AddedCamberSplineDraft::preservedPairXValues() const {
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

bool AddedCamberSplineDraft::isPreservedPairX(double x) const noexcept {
  return std::find(preservedPairX_.begin(), preservedPairX_.end(), x) !=
         preservedPairX_.end();
}

void AddedCamberSplineDraft::rebuildLockedX() {
  lockedX_.assign(points_.size(), false);
  if (seedless_) {
    return;
  }
  for (std::size_t index = 0; index < points_.size(); ++index) {
    lockedX_[index] = isPreservedPairX(points_[index].x);
  }
}

bool AddedCamberSplineDraft::addNode(double x, double y,
                                     std::string& error) {
  if (!active_) {
    error = "No Added-Camber draft is active.";
    return false;
  }
  if (seedless_) {
    if (!finite(x) || !finite(y) || !(x > 0.0 && x < 1.0)) {
      error = "The new control point must be finite with x/c in (0,1).";
      return false;
    }
    std::size_t seedlessPosition = 0;
    while (seedlessPosition < points_.size() &&
           points_[seedlessPosition].x < x) {
      ++seedlessPosition;
    }
    if (seedlessPosition < points_.size() &&
        points_[seedlessPosition].x == x) {
      error = "A control point already exists at this x/c.";
      return false;
    }
    if (x < camberSplineDraftMinimumSpacing ||
        1.0 - x < camberSplineDraftMinimumSpacing) {
      error = "There is no valid interval for a new control point.";
      return false;
    }
    if (seedlessPosition > 0 &&
        belowMinimumSpacing(x - points_[seedlessPosition - 1].x)) {
      error = "There is no valid interval for a new control point.";
      return false;
    }
    if (seedlessPosition < points_.size() &&
        belowMinimumSpacing(points_[seedlessPosition].x - x)) {
      error = "There is no valid interval for a new control point.";
      return false;
    }
    const std::vector<AddedCamberPoint> previousPoints = points_;
    points_.insert(
        points_.begin() + static_cast<std::ptrdiff_t>(seedlessPosition),
        AddedCamberPoint{x, y});
    rebuildLockedX();
    if (!evaluateEdited(error)) {
      points_ = previousPoints;
      lockedX_.assign(points_.size(), false);
      return false;
    }
    activeNode_ = seedlessPosition;
    clearDragUndo();
    return true;
  }
  if (!finite(x) || !finite(y) || x < 0.0 || x > 1.0) {
    error = "The new control point must be finite with x/c in [0,1].";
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

  const std::vector<AddedCamberPoint> previousPoints = points_;
  const std::vector<bool> previousLocked = lockedX_;
  points_.insert(points_.begin() + static_cast<std::ptrdiff_t>(position),
                 AddedCamberPoint{x, y});
  rebuildLockedX();
  if (!evaluateEdited(error)) {
    points_ = previousPoints;
    lockedX_ = previousLocked;
    return false;
  }
  activeNode_ = position;
  clearDragUndo();
  return true;
}

bool AddedCamberSplineDraft::removeNode(std::size_t index,
                                        std::string& error) {
  if (!active_) {
    error = "No Added-Camber draft is active.";
    return false;
  }
  if (index >= points_.size()) {
    error = "The selected control point no longer exists.";
    return false;
  }
  if (seedless_) {
    const std::vector<AddedCamberPoint> previousPoints = points_;
    points_.erase(points_.begin() + static_cast<std::ptrdiff_t>(index));
    lockedX_.assign(points_.size(), false);
    if (!evaluateEdited(error)) {
      points_ = previousPoints;
      lockedX_.assign(points_.size(), false);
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
  if (lockedX_[index]) {
    error = "Slope-break control points cannot be removed individually.";
    return false;
  }
  if (points_.size() <= 2) {
    error = "At least two control points must remain.";
    return false;
  }

  const std::vector<AddedCamberPoint> previousPoints = points_;
  const std::vector<bool> previousLocked = lockedX_;
  points_.erase(points_.begin() + static_cast<std::ptrdiff_t>(index));
  rebuildLockedX();
  if (!evaluateEdited(error)) {
    points_ = previousPoints;
    lockedX_ = previousLocked;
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

double AddedCamberSplineDraft::clampedNodeX(std::size_t index,
                                            double x) const noexcept {
  if (index >= points_.size()) {
    return clamp01(x);
  }
  if (lockedX_[index]) {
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

bool AddedCamberSplineDraft::moveNode(std::size_t index, double x,
                                      double y, std::string& error) {
  if (!active_) {
    error = "No Added-Camber draft is active.";
    return false;
  }
  if (index >= points_.size()) {
    error = "The selected control point no longer exists.";
    return false;
  }
  if (!finite(y)) {
    error = "The control-point y/c must be finite.";
    return false;
  }
  const AddedCamberPoint previous = points_[index];
  if (lockedX_[index]) {
    points_[index].y = y;
  } else {
    if (!finite(x)) {
      error = "The control-point x/c must be finite.";
      return false;
    }
    points_[index] = AddedCamberPoint{clampedNodeX(index, x), y};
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

bool AddedCamberSplineDraft::setControlPoints(
    std::vector<AddedCamberPoint> points, std::string& error) {
  if (!active_) {
    error = "No Added-Camber draft is active.";
    return false;
  }
  if (seedless_) {
    std::stable_sort(points.begin(), points.end(), pointLess);
    if (!validateSeedlessPoints(points, error)) {
      return false;
    }
    const std::vector<AddedCamberPoint> previousPoints = points_;
    points_ = std::move(points);
    lockedX_.assign(points_.size(), false);
    if (!evaluateEdited(error)) {
      points_ = previousPoints;
      lockedX_.assign(points_.size(), false);
      return false;
    }
    activeNode_.reset();
    clearDragUndo();
    return true;
  }
  if (!validateEdited(points, error)) {
    return false;
  }
  const std::vector<AddedCamberPoint> previousPoints = points_;
  const std::vector<bool> previousLocked = lockedX_;
  points_ = std::move(points);
  rebuildLockedX();
  if (!evaluateEdited(error)) {
    points_ = previousPoints;
    lockedX_ = previousLocked;
    return false;
  }
  activeNode_.reset();
  clearDragUndo();
  return true;
}

bool AddedCamberSplineDraft::revalidate(std::string& error) {
  if (!active_) {
    error = "No Added-Camber draft is active.";
    return false;
  }
  return evaluateEdited(error);
}

bool AddedCamberSplineDraft::slopeBreakLocked(
    std::size_t index) const noexcept {
  return index < lockedX_.size() && lockedX_[index];
}

bool AddedCamberSplineDraft::canRemove(std::size_t index) const noexcept {
  if (index >= points_.size()) {
    return false;
  }
  if (seedless_) {
    return true;
  }
  return !lockedX_[index] && points_.size() > 2;
}

double AddedCamberSplineDraft::curveYAt(double x) const noexcept {
  if (evaluated_.empty() || !finite(x)) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  if (x <= evaluated_.front().x) {
    return evaluated_.front().y;
  }
  if (x >= evaluated_.back().x) {
    return evaluated_.back().y;
  }
  const auto upper = std::lower_bound(
      evaluated_.begin(), evaluated_.end(), x,
      [](const AddedCamberPoint& point, double value) {
        return point.x < value;
      });
  const AddedCamberPoint& high = *upper;
  const AddedCamberPoint& low = *(upper - 1);
  const double span = high.x - low.x;
  if (!(span > 0.0)) {
    return high.y;
  }
  return low.y + (x - low.x) / span * (high.y - low.y);
}

bool AddedCamberSplineDraft::beginDrag(std::size_t index) noexcept {
  if (!active_ || index >= points_.size()) {
    return false;
  }
  dragIndex_ = index;
  dragStartPoints_ = points_;
  dragStartEvaluated_ = evaluated_;
  dragStartLockedX_ = lockedX_;
  dragging_ = true;
  activeNode_ = index;
  clearDragUndo();
  return true;
}

void AddedCamberSplineDraft::endDrag() noexcept {
  if (!dragging_) {
    return;
  }
  dragging_ = false;
  lastDragUndoPoints_ = dragStartPoints_;
  lastDragUndoEvaluated_ = dragStartEvaluated_;
  lastDragUndoLockedX_ = dragStartLockedX_;
  lastDragUndoActive_ = dragIndex_;
  lastDragUndoValid_ = true;
}

bool AddedCamberSplineDraft::cancelDrag() {
  if (!dragging_) {
    return false;
  }
  points_ = dragStartPoints_;
  evaluated_ = dragStartEvaluated_;
  lockedX_ = dragStartLockedX_;
  std::string ignored;
  (void)evaluateEdited(ignored);
  dragging_ = false;
  lastDragUndoValid_ = false;
  activeNode_ = dragIndex_ < points_.size()
                    ? std::optional<std::size_t>(dragIndex_)
                    : std::nullopt;
  return true;
}

bool AddedCamberSplineDraft::restoreLastDrag() {
  if (!lastDragUndoValid_) {
    return false;
  }
  points_ = lastDragUndoPoints_;
  evaluated_ = lastDragUndoEvaluated_;
  lockedX_ = lastDragUndoLockedX_;
  activeNode_ = lastDragUndoActive_ < points_.size()
                    ? std::optional<std::size_t>(lastDragUndoActive_)
                    : std::nullopt;
  lastDragUndoValid_ = false;
  return true;
}

void AddedCamberSplineDraft::clearDragUndo() noexcept {
  lastDragUndoValid_ = false;
  lastDragUndoPoints_.clear();
  lastDragUndoEvaluated_.clear();
  lastDragUndoLockedX_.clear();
  lastDragUndoActive_ = 0;
}

void AddedCamberSplineDraft::setActiveNode(
    std::optional<std::size_t> index) noexcept {
  if (index.has_value() && *index < points_.size()) {
    activeNode_ = index;
  } else {
    activeNode_.reset();
  }
}

}  // namespace xfoil::gui

// End: src/gui/model/AddedCamberSplineDraft.cpp
