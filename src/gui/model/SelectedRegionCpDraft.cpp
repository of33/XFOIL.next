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

// File: src/gui/model/SelectedRegionCpDraft.cpp
// Local additive Selected-region Cp draft. The library's canonical selected-
// region additive-Cp path performs the spline evaluation; this file only owns
// the fixed/user control list, neighbour spacing and live comparison state.

#include "model/SelectedRegionCpDraft.h"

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

bool belowMinimumSpacing(double spacing) {
  constexpr double roundoff =
      64.0 * std::numeric_limits<double>::epsilon();
  return spacing < inverseCpDraftMinimumSpacing - roundoff;
}

const std::vector<InverseCpPoint>& sideFor(const InverseCpTarget& target,
                                           InverseCpSide side) {
  return side == InverseCpSide::upper ? target.upper : target.lower;
}

bool findCp(const std::vector<InverseCpPoint>& side, double x,
            double& cp) {
  for (const InverseCpPoint& point : side) {
    if (point.xOverChord == x) {
      cp = point.pressureCoefficient;
      return true;
    }
  }
  return false;
}

std::vector<double> uniqueSorted(std::vector<double> values) {
  std::sort(values.begin(), values.end());
  values.erase(std::unique(values.begin(), values.end()), values.end());
  return values;
}

}  // namespace

void SelectedRegionCpDraft::clear() {
  active_ = false;
  side_ = InverseCpSide::upper;
  start_ = 0.0;
  end_ = 0.0;
  requestedRegion_ = InverseCpRegion{};
  targetSegment_ = InverseTargetSegment{};
  baseline_ = InverseCpTarget{};
  baselineOnGrid_ = InverseCpTarget{};
  edited_ = InverseCpTarget{};
  delta_ = InverseCpTarget{};
  userNodes_.clear();
}

bool SelectedRegionCpDraft::begin(
    const InverseCpTarget& baseline,
    const InverseCpRegion& requestedRegion,
    const MixedInverseCpRegionMapping& mapping,
    std::string& error) {
  const Result<void> structure =
      validateInverseCpTargetStructure(baseline);
  if (structure.isErr()) {
    error = structure.error().message;
    return false;
  }
  if (!finite(requestedRegion.startXOverChord) ||
      !finite(requestedRegion.endXOverChord) ||
      requestedRegion.startXOverChord < 0.0 ||
      requestedRegion.startXOverChord > 1.0 ||
      requestedRegion.endXOverChord < 0.0 ||
      requestedRegion.endXOverChord > 1.0) {
    error = "The selected Cp region is invalid.";
    return false;
  }
  const double start =
      std::min(mapping.resolvedStartXOverChord,
               mapping.resolvedEndXOverChord);
  const double end =
      std::max(mapping.resolvedStartXOverChord,
               mapping.resolvedEndXOverChord);
  if (!finite(start) || !finite(end) || !(start < end) ||
      start < 0.0 || end > 1.0) {
    error = "The resolved Cp region is invalid.";
    return false;
  }
  if (mapping.targetSegment.firstIndex >=
      mapping.targetSegment.lastIndex) {
    error = "The resolved Cp region needs at least two panel points.";
    return false;
  }
  if (baseline.upper.size() < 2 || baseline.lower.size() < 2 ||
      baseline.upper.front().xOverChord != 0.0 ||
      baseline.upper.back().xOverChord != 1.0 ||
      baseline.lower.front().xOverChord != 0.0 ||
      baseline.lower.back().xOverChord != 1.0) {
    error = "The Cp baseline does not cover both surfaces.";
    return false;
  }

  baseline_ = baseline;
  requestedRegion_ = requestedRegion;
  side_ = requestedRegion.side;
  start_ = start;
  end_ = end;
  targetSegment_ = mapping.targetSegment;
  userNodes_.clear();
  baselineOnGrid_ = InverseCpTarget{};
  edited_ = InverseCpTarget{};
  delta_ = InverseCpTarget{};
  active_ = true;
  if (!evaluate(error)) {
    active_ = false;
    return false;
  }
  return true;
}

std::vector<SelectedRegionCpNode>
SelectedRegionCpDraft::combinedNodes() const {
  std::vector<SelectedRegionCpNode> result;
  result.push_back(SelectedRegionCpNode{start_, 0.0});
  result.push_back(SelectedRegionCpNode{end_, 0.0});
  for (const SelectedRegionCpNode& node : userNodes_) {
    result.push_back(node);
  }
  std::sort(result.begin(), result.end(),
            [](const SelectedRegionCpNode& first,
               const SelectedRegionCpNode& second) {
              return first.xOverChord < second.xOverChord;
            });
  return result;
}

SelectedRegionInverseCpDraft SelectedRegionCpDraft::makeDeltaDraft(
    bool zeroDelta) const {
  SelectedRegionInverseCpDraft draft;
  draft.side = side_;
  draft.startXOverChord = start_;
  draft.endXOverChord = end_;
  draft.controlPoints.push_back(InverseCpDeltaPoint{start_, 0.0});
  if (!zeroDelta) {
    for (const SelectedRegionCpNode& node : userNodes_) {
      draft.controlPoints.push_back(
          InverseCpDeltaPoint{node.xOverChord, node.deltaCp});
    }
  }
  draft.controlPoints.push_back(InverseCpDeltaPoint{end_, 0.0});
  return draft;
}

bool SelectedRegionCpDraft::evaluate(std::string& error) {
  if (!active_) {
    error = "No Selected Cp region draft is active.";
    return false;
  }
  std::vector<double> upperGrid;
  std::vector<double> lowerGrid;
  for (const InverseCpPoint& point : baseline_.upper) {
    upperGrid.push_back(point.xOverChord);
  }
  for (const InverseCpPoint& point : baseline_.lower) {
    lowerGrid.push_back(point.xOverChord);
  }
  std::vector<double>& selectedGrid =
      side_ == InverseCpSide::upper ? upperGrid : lowerGrid;
  selectedGrid.push_back(start_);
  selectedGrid.push_back(end_);
  for (const SelectedRegionCpNode& node : userNodes_) {
    selectedGrid.push_back(node.xOverChord);
  }
  upperGrid = uniqueSorted(std::move(upperGrid));
  lowerGrid = uniqueSorted(std::move(lowerGrid));
  if (upperGrid.size() < 2 || lowerGrid.size() < 2 ||
      upperGrid.front() != 0.0 || upperGrid.back() != 1.0 ||
      lowerGrid.front() != 0.0 || lowerGrid.back() != 1.0) {
    error = "The Cp draft evaluation grid is invalid.";
    return false;
  }

  const Result<InverseCpTarget> edited =
      applySelectedRegionCpDraft(baseline_, makeDeltaDraft(false),
                                 upperGrid, lowerGrid);
  if (edited.isErr()) {
    error = edited.error().message;
    return false;
  }
  const Result<InverseCpTarget> baselineOnGrid =
      applySelectedRegionCpDraft(baseline_, makeDeltaDraft(true),
                                 upperGrid, lowerGrid);
  if (baselineOnGrid.isErr()) {
    error = baselineOnGrid.error().message;
    return false;
  }
  if (edited.value().upper.size() != baselineOnGrid.value().upper.size() ||
      edited.value().lower.size() != baselineOnGrid.value().lower.size()) {
    error = "The Cp draft comparison grids are inconsistent.";
    return false;
  }
  InverseCpTarget delta;
  delta.upper.reserve(edited.value().upper.size());
  for (std::size_t index = 0; index < edited.value().upper.size(); ++index) {
    if (edited.value().upper[index].xOverChord !=
        baselineOnGrid.value().upper[index].xOverChord) {
      error = "The Cp draft comparison grids are inconsistent.";
      return false;
    }
    delta.upper.push_back(InverseCpPoint{
        edited.value().upper[index].xOverChord,
        edited.value().upper[index].pressureCoefficient -
            baselineOnGrid.value().upper[index].pressureCoefficient});
  }
  delta.lower.reserve(edited.value().lower.size());
  for (std::size_t index = 0; index < edited.value().lower.size(); ++index) {
    if (edited.value().lower[index].xOverChord !=
        baselineOnGrid.value().lower[index].xOverChord) {
      error = "The Cp draft comparison grids are inconsistent.";
      return false;
    }
    delta.lower.push_back(InverseCpPoint{
        edited.value().lower[index].xOverChord,
        edited.value().lower[index].pressureCoefficient -
            baselineOnGrid.value().lower[index].pressureCoefficient});
  }
  edited_ = edited.value();
  baselineOnGrid_ = baselineOnGrid.value();
  delta_ = std::move(delta);
  return true;
}

bool SelectedRegionCpDraft::validateUserNodes(
    const std::vector<SelectedRegionCpNode>& nodes,
    std::string& error) const {
  double previous = start_;
  for (const SelectedRegionCpNode& node : nodes) {
    if (!finite(node.xOverChord) || !finite(node.deltaCp)) {
      error = "Control-point values must be finite.";
      return false;
    }
    if (node.xOverChord <= previous || node.xOverChord >= end_) {
      error = "Control-point x/c must lie strictly inside the region.";
      return false;
    }
    if (belowMinimumSpacing(node.xOverChord - previous)) {
      error = "Control-point x/c spacing is below the draft minimum.";
      return false;
    }
    previous = node.xOverChord;
  }
  if (belowMinimumSpacing(end_ - previous)) {
    error = "Control-point x/c spacing is below the draft minimum.";
    return false;
  }
  return true;
}

bool SelectedRegionCpDraft::addNode(double xOverChord,
                                    std::string& error) {
  if (!finite(xOverChord) || xOverChord <= start_ || xOverChord >= end_) {
    error = "The new control-point x/c is outside the selected region.";
    return false;
  }
  const std::vector<SelectedRegionCpNode> combined = combinedNodes();
  double previous = start_;
  double next = end_;
  for (const SelectedRegionCpNode& node : combined) {
    if (node.xOverChord < xOverChord) {
      previous = node.xOverChord;
    } else if (node.xOverChord > xOverChord) {
      next = node.xOverChord;
      break;
    } else {
      error = "A control point already exists at this x/c.";
      return false;
    }
  }
  if (belowMinimumSpacing(xOverChord - previous) ||
      belowMinimumSpacing(next - xOverChord)) {
    error = "There is no valid interval for a new control point.";
    return false;
  }
  userNodes_.push_back(SelectedRegionCpNode{xOverChord, 0.0});
  std::sort(userNodes_.begin(), userNodes_.end(),
            [](const SelectedRegionCpNode& first,
               const SelectedRegionCpNode& second) {
              return first.xOverChord < second.xOverChord;
            });
  if (!evaluate(error)) {
    userNodes_.erase(
        std::remove_if(userNodes_.begin(), userNodes_.end(),
                       [xOverChord](const SelectedRegionCpNode& node) {
                         return node.xOverChord == xOverChord &&
                                node.deltaCp == 0.0;
                       }),
        userNodes_.end());
    std::string ignored;
    (void)evaluate(ignored);
    return false;
  }
  return true;
}

bool SelectedRegionCpDraft::removeNode(std::size_t index) {
  if (index >= userNodes_.size()) {
    return false;
  }
  const SelectedRegionCpNode removed = userNodes_[index];
  userNodes_.erase(userNodes_.begin() + static_cast<std::ptrdiff_t>(index));
  std::string error;
  if (!evaluate(error)) {
    userNodes_.insert(
        userNodes_.begin() + static_cast<std::ptrdiff_t>(index), removed);
    std::string ignored;
    (void)evaluate(ignored);
    return false;
  }
  return true;
}

double SelectedRegionCpDraft::clampedNodeX(
    std::size_t index, double xOverChord) const {
  if (index >= userNodes_.size()) {
    return std::min(end_, std::max(start_, xOverChord));
  }
  const std::vector<SelectedRegionCpNode> combined = combinedNodes();
  double previous = start_;
  double next = end_;
  bool found = false;
  for (std::size_t position = 0; position < combined.size(); ++position) {
    if (combined[position].xOverChord == userNodes_[index].xOverChord) {
      if (position > 0) {
        previous = combined[position - 1].xOverChord;
      }
      if (position + 1 < combined.size()) {
        next = combined[position + 1].xOverChord;
      }
      found = true;
      break;
    }
  }
  if (!found) {
    return std::min(end_, std::max(start_, xOverChord));
  }
  const double lower = previous + inverseCpDraftMinimumSpacing;
  const double upper = next - inverseCpDraftMinimumSpacing;
  if (!(lower <= upper)) {
    return userNodes_[index].xOverChord;
  }
  return std::min(upper, std::max(lower, xOverChord));
}

bool SelectedRegionCpDraft::moveNode(
    std::size_t index, double xOverChord, double deltaCp,
    std::string& error) {
  if (index >= userNodes_.size()) {
    error = "The selected control point no longer exists.";
    return false;
  }
  if (!finite(deltaCp)) {
    error = "The control-point ΔCp must be finite.";
    return false;
  }
  const SelectedRegionCpNode previous = userNodes_[index];
  userNodes_[index].xOverChord = clampedNodeX(index, xOverChord);
  userNodes_[index].deltaCp = deltaCp;
  if (!evaluate(error)) {
    userNodes_[index] = previous;
    std::string ignored;
    (void)evaluate(ignored);
    return false;
  }
  return true;
}

bool SelectedRegionCpDraft::setUserNodes(
    std::vector<SelectedRegionCpNode> nodes, std::string& error) {
  if (!validateUserNodes(nodes, error)) {
    return false;
  }
  const std::vector<SelectedRegionCpNode> previous = userNodes_;
  userNodes_ = std::move(nodes);
  if (!evaluate(error)) {
    userNodes_ = previous;
    std::string ignored;
    (void)evaluate(ignored);
    return false;
  }
  return true;
}

double SelectedRegionCpDraft::nodeCp(std::size_t index) const {
  if (index >= userNodes_.size()) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  double cp = 0.0;
  if (!findCp(sideFor(edited_, side_), userNodes_[index].xOverChord, cp)) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  return cp;
}

double SelectedRegionCpDraft::baselineCpAt(double xOverChord) const {
  if (!active_ || !finite(xOverChord) || xOverChord < 0.0 ||
      xOverChord > 1.0) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  std::vector<double> upperGrid;
  std::vector<double> lowerGrid;
  for (const InverseCpPoint& point : baseline_.upper) {
    upperGrid.push_back(point.xOverChord);
  }
  for (const InverseCpPoint& point : baseline_.lower) {
    lowerGrid.push_back(point.xOverChord);
  }
  std::vector<double>& grid =
      side_ == InverseCpSide::upper ? upperGrid : lowerGrid;
  grid.push_back(xOverChord);
  upperGrid = uniqueSorted(std::move(upperGrid));
  lowerGrid = uniqueSorted(std::move(lowerGrid));
  const Result<InverseCpTarget> base =
      applySelectedRegionCpDraft(baseline_, makeDeltaDraft(true),
                                 upperGrid, lowerGrid);
  if (base.isErr()) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  double cp = 0.0;
  if (!findCp(sideFor(base.value(), side_), xOverChord, cp)) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  return cp;
}

std::vector<SelectedRegionCpMarker>
SelectedRegionCpDraft::markers() const {
  std::vector<SelectedRegionCpMarker> result;
  double startCp = 0.0;
  double endCp = 0.0;
  if (findCp(sideFor(baselineOnGrid_, side_), start_, startCp) &&
      findCp(sideFor(baselineOnGrid_, side_), end_, endCp)) {
    result.push_back(SelectedRegionCpMarker{
        side_, 0, start_, startCp, true});
    result.push_back(SelectedRegionCpMarker{
        side_, 0, end_, endCp, true});
  }
  for (std::size_t index = 0; index < userNodes_.size(); ++index) {
    double cp = 0.0;
    if (!findCp(sideFor(edited_, side_), userNodes_[index].xOverChord, cp)) {
      continue;
    }
    result.push_back(SelectedRegionCpMarker{
        side_, index, userNodes_[index].xOverChord, cp, false});
  }
  return result;
}

}  // namespace xfoil::gui

// End: src/gui/model/SelectedRegionCpDraft.cpp
