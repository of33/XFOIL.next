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

// File: src/gui/model/FullCpDraft.cpp
// Local additive Full-profile Cp draft. The library's canonical selected-
// region additive-Cp path performs the spline evaluation; this file only owns
// the fixed/user control list, neighbour spacing and live comparison state.

#include "model/FullCpDraft.h"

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

double clamp01(double value) {
  return std::min(1.0, std::max(0.0, value));
}

std::vector<FullCpDraftNode>& nodesFor(
    std::vector<FullCpDraftNode>& upper,
    std::vector<FullCpDraftNode>& lower, InverseCpSide side) {
  return side == InverseCpSide::upper ? upper : lower;
}

const std::vector<FullCpDraftNode>& nodesFor(
    const std::vector<FullCpDraftNode>& upper,
    const std::vector<FullCpDraftNode>& lower, InverseCpSide side) {
  return side == InverseCpSide::upper ? upper : lower;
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
  double bestDistance = std::numeric_limits<double>::infinity();
  bool found = false;
  for (const InverseCpPoint& point : side) {
    const double distance = std::abs(point.xOverChord - x);
    if (distance < bestDistance) {
      bestDistance = distance;
      cp = point.pressureCoefficient;
      found = true;
    }
  }
  return found && bestDistance <= 1.0e-12;
}

SelectedRegionInverseCpDraft makeDeltaDraft(
    InverseCpSide side, const std::vector<FullCpDraftNode>& controls) {
  SelectedRegionInverseCpDraft draft;
  draft.side = side;
  draft.startXOverChord = 0.0;
  draft.endXOverChord = 1.0;
  draft.controlPoints.reserve(controls.size());
  for (const FullCpDraftNode& control : controls) {
    draft.controlPoints.push_back(
        InverseCpDeltaPoint{control.xOverChord, control.deltaCp});
  }
  return draft;
}

SelectedRegionInverseCpDraft makeZeroDraft(InverseCpSide side) {
  SelectedRegionInverseCpDraft draft;
  draft.side = side;
  draft.startXOverChord = 0.0;
  draft.endXOverChord = 1.0;
  draft.controlPoints = {InverseCpDeltaPoint{0.0, 0.0},
                         InverseCpDeltaPoint{1.0, 0.0}};
  return draft;
}

std::vector<double> uniqueSorted(std::vector<double> values) {
  std::sort(values.begin(), values.end());
  values.erase(std::unique(values.begin(), values.end()), values.end());
  return values;
}

}  // namespace

const std::vector<FullCpDraftNode>& FullCpDraft::userNodes(
    InverseCpSide side) const noexcept {
  return nodesFor(upperNodes_, lowerNodes_, side);
}

std::vector<FullCpDraftAnchor> FullCpDraft::sideAnchors(
    InverseCpSide side) const {
  std::vector<FullCpDraftAnchor> result;
  for (const FullCpDraftAnchor& anchor : anchors_) {
    if (anchor.side == side) {
      result.push_back(anchor);
    }
  }
  return result;
}

std::vector<FullCpDraftNode> FullCpDraft::combinedNodes(
    InverseCpSide side) const {
  std::vector<FullCpDraftNode> result;
  for (const FullCpDraftAnchor& anchor : anchors_) {
    if (anchor.side == side) {
      result.push_back(
          FullCpDraftNode{anchor.xOverChord, 0.0});
    }
  }
  for (const FullCpDraftNode& node : userNodes(side)) {
    result.push_back(node);
  }
  std::sort(result.begin(), result.end(),
            [](const FullCpDraftNode& first,
               const FullCpDraftNode& second) {
              return first.xOverChord < second.xOverChord;
            });
  return result;
}

bool FullCpDraft::begin(const InverseCpTarget& baseline,
                        const InverseCpStagnationAnchor& stagnation,
                        std::string& error) {
  const Result<void> structure = validateInverseCpTargetStructure(baseline);
  if (structure.isErr()) {
    error = structure.error().message;
    return false;
  }
  if (!finite(stagnation.xOverChord) || stagnation.xOverChord < 0.0 ||
      stagnation.xOverChord > 1.0) {
    error = "The canonical stagnation anchor is invalid.";
    return false;
  }

  baseline_ = baseline;
  stagnation_ = stagnation;
  anchors_.clear();
  anchors_.push_back(
      FullCpDraftAnchor{InverseCpSide::upper, 0.0,
                        FullCpAnchorKind::leadingEdge});
  anchors_.push_back(
      FullCpDraftAnchor{InverseCpSide::upper, 1.0,
                        FullCpAnchorKind::trailingEdge});
  anchors_.push_back(
      FullCpDraftAnchor{InverseCpSide::lower, 0.0,
                        FullCpAnchorKind::leadingEdge});
  anchors_.push_back(
      FullCpDraftAnchor{InverseCpSide::lower, 1.0,
                        FullCpAnchorKind::trailingEdge});
  const double xStagnation = stagnation.xOverChord;
  if (xStagnation > inverseCpDraftMinimumSpacing &&
      xStagnation < 1.0 - inverseCpDraftMinimumSpacing) {
    anchors_.push_back(FullCpDraftAnchor{stagnation.side, xStagnation,
                                         FullCpAnchorKind::stagnation});
  }
  upperNodes_.clear();
  lowerNodes_.clear();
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

void FullCpDraft::clear() {
  active_ = false;
  baseline_ = InverseCpTarget{};
  baselineOnGrid_ = InverseCpTarget{};
  edited_ = InverseCpTarget{};
  delta_ = InverseCpTarget{};
  stagnation_ = InverseCpStagnationAnchor{};
  anchors_.clear();
  upperNodes_.clear();
  lowerNodes_.clear();
}

bool FullCpDraft::validateUserNodes(
    InverseCpSide side, const std::vector<FullCpDraftNode>& nodes,
    std::string& error) const {
  for (std::size_t index = 0; index < nodes.size(); ++index) {
    if (!finite(nodes[index].xOverChord) ||
        !finite(nodes[index].deltaCp)) {
      error = "Control-point values must be finite.";
      return false;
    }
    if (nodes[index].xOverChord < 0.0 ||
        nodes[index].xOverChord > 1.0) {
      error = "Control-point x/c must be in [0,1].";
      return false;
    }
    if (index > 0) {
      const double spacing =
          nodes[index].xOverChord - nodes[index - 1].xOverChord;
      if (!(spacing > 0.0)) {
        error = "Control-point x/c rows must be strictly increasing.";
        return false;
      }
      if (belowMinimumSpacing(spacing)) {
        error = "Control-point x/c spacing is below the draft minimum.";
        return false;
      }
    }
  }
  std::vector<FullCpDraftNode> combined;
  for (const FullCpDraftAnchor& anchor : anchors_) {
    if (anchor.side == side) {
      combined.push_back(FullCpDraftNode{anchor.xOverChord, 0.0});
    }
  }
  for (const FullCpDraftNode& node : nodes) {
    combined.push_back(node);
  }
  std::sort(combined.begin(), combined.end(),
            [](const FullCpDraftNode& first,
               const FullCpDraftNode& second) {
              return first.xOverChord < second.xOverChord;
            });
  for (std::size_t index = 1; index < combined.size(); ++index) {
    const double spacing = combined[index].xOverChord -
                           combined[index - 1].xOverChord;
    if (!(spacing > 0.0)) {
      error = "A control point already exists at this x/c.";
      return false;
    }
    if (belowMinimumSpacing(spacing)) {
      error = "Control-point x/c spacing is below the draft minimum.";
      return false;
    }
  }
  return true;
}

bool FullCpDraft::evaluate(std::string& error) {
  if (!active_) {
    error = "No Full Cp draft is active.";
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
  const std::vector<FullCpDraftNode> upperControls =
      combinedNodes(InverseCpSide::upper);
  const std::vector<FullCpDraftNode> lowerControls =
      combinedNodes(InverseCpSide::lower);
  for (const FullCpDraftNode& node : upperControls) {
    upperGrid.push_back(node.xOverChord);
  }
  for (const FullCpDraftNode& node : lowerControls) {
    lowerGrid.push_back(node.xOverChord);
  }
  upperGrid = uniqueSorted(std::move(upperGrid));
  lowerGrid = uniqueSorted(std::move(lowerGrid));
  if (upperGrid.size() < 2 || lowerGrid.size() < 2 ||
      upperGrid.front() != 0.0 || upperGrid.back() != 1.0 ||
      lowerGrid.front() != 0.0 || lowerGrid.back() != 1.0) {
    error = "The Cp draft evaluation grid is invalid.";
    return false;
  }

  const SelectedRegionInverseCpDraft upperDraft =
      makeDeltaDraft(InverseCpSide::upper, upperControls);
  const SelectedRegionInverseCpDraft lowerDraft =
      makeDeltaDraft(InverseCpSide::lower, lowerControls);
  const Result<InverseCpTarget> upperStage =
      applySelectedRegionCpDraft(baseline_, upperDraft, upperGrid,
                                 lowerGrid);
  if (upperStage.isErr()) {
    error = upperStage.error().message;
    return false;
  }
  const Result<InverseCpTarget> edited =
      applySelectedRegionCpDraft(upperStage.value(), lowerDraft,
                                 upperGrid, lowerGrid);
  if (edited.isErr()) {
    error = edited.error().message;
    return false;
  }
  const Result<InverseCpTarget> baseUpper =
      applySelectedRegionCpDraft(baseline_,
                                 makeZeroDraft(InverseCpSide::upper),
                                 upperGrid, lowerGrid);
  if (baseUpper.isErr()) {
    error = baseUpper.error().message;
    return false;
  }
  const Result<InverseCpTarget> base =
      applySelectedRegionCpDraft(baseUpper.value(),
                                 makeZeroDraft(InverseCpSide::lower),
                                 upperGrid, lowerGrid);
  if (base.isErr()) {
    error = base.error().message;
    return false;
  }

  edited_ = edited.value();
  baselineOnGrid_ = base.value();
  // The canonical stagnation station is a fixed anchor. Q-to-Cp reconstruction
  // and the additive draft spline can leave it a few 1e-5 away from the
  // canonical stagnation value; restore it exactly before exposing the target.
  forceStagnationAnchor(edited_);
  forceStagnationAnchor(baselineOnGrid_);
  delta_ = InverseCpTarget{};
  if (edited_.upper.size() != baselineOnGrid_.upper.size() ||
      edited_.lower.size() != baselineOnGrid_.lower.size()) {
    error = "The Cp draft comparison grids are inconsistent.";
    return false;
  }
  delta_.upper.reserve(edited_.upper.size());
  for (std::size_t index = 0; index < edited_.upper.size(); ++index) {
    if (edited_.upper[index].xOverChord !=
        baselineOnGrid_.upper[index].xOverChord) {
      error = "The Cp draft comparison grids are inconsistent.";
      return false;
    }
    delta_.upper.push_back(InverseCpPoint{
        edited_.upper[index].xOverChord,
        edited_.upper[index].pressureCoefficient -
            baselineOnGrid_.upper[index].pressureCoefficient});
  }
  delta_.lower.reserve(edited_.lower.size());
  for (std::size_t index = 0; index < edited_.lower.size(); ++index) {
    if (edited_.lower[index].xOverChord !=
        baselineOnGrid_.lower[index].xOverChord) {
      error = "The Cp draft comparison grids are inconsistent.";
      return false;
    }
    delta_.lower.push_back(InverseCpPoint{
        edited_.lower[index].xOverChord,
        edited_.lower[index].pressureCoefficient -
            baselineOnGrid_.lower[index].pressureCoefficient});
  }
  return true;
}

void FullCpDraft::forceStagnationAnchor(InverseCpTarget& target) const {
  std::vector<InverseCpPoint>& side =
      stagnation_.side == InverseCpSide::upper ? target.upper : target.lower;
  const auto position = std::lower_bound(
      side.begin(), side.end(), stagnation_.xOverChord,
      [](const InverseCpPoint& point, double x) {
        return point.xOverChord < x;
      });
  if (position != side.end() &&
      position->xOverChord == stagnation_.xOverChord) {
    position->pressureCoefficient =
        stagnation_.stagnationPressureCoefficient;
  } else {
    side.insert(position, InverseCpPoint{
                              stagnation_.xOverChord,
                              stagnation_.stagnationPressureCoefficient});
  }
  if (!side.empty() && side.front().xOverChord == 0.0) {
    side.front().pressureCoefficient =
        stagnation_.stagnationPressureCoefficient;
  }
}

bool FullCpDraft::addNode(InverseCpSide side, double xOverChord,
                          std::string& error) {
  if (!finite(xOverChord) || xOverChord < 0.0 || xOverChord > 1.0) {
    error = "The new control-point x/c is outside [0,1].";
    return false;
  }
  const std::vector<FullCpDraftNode> combined = combinedNodes(side);
  double previous = 0.0;
  double next = 1.0;
  bool hasPrevious = false;
  for (const FullCpDraftNode& node : combined) {
    if (node.xOverChord < xOverChord) {
      previous = node.xOverChord;
      hasPrevious = true;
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
    (void)hasPrevious;
    error = "There is no valid interval for a new control point.";
    return false;
  }
  std::vector<FullCpDraftNode>& nodes =
      nodesFor(upperNodes_, lowerNodes_, side);
  nodes.push_back(FullCpDraftNode{xOverChord, 0.0});
  std::sort(nodes.begin(), nodes.end(),
            [](const FullCpDraftNode& first,
               const FullCpDraftNode& second) {
              return first.xOverChord < second.xOverChord;
            });
  if (!evaluate(error)) {
    nodes.erase(std::remove_if(nodes.begin(), nodes.end(),
                               [xOverChord](const FullCpDraftNode& node) {
                                 return node.xOverChord == xOverChord &&
                                        node.deltaCp == 0.0;
                               }),
                nodes.end());
    std::string ignored;
    (void)evaluate(ignored);
    return false;
  }
  return true;
}

bool FullCpDraft::removeNode(InverseCpSide side, std::size_t index) {
  std::vector<FullCpDraftNode>& nodes =
      nodesFor(upperNodes_, lowerNodes_, side);
  if (index >= nodes.size()) {
    return false;
  }
  const FullCpDraftNode removed = nodes[index];
  nodes.erase(nodes.begin() + static_cast<std::ptrdiff_t>(index));
  std::string error;
  if (!evaluate(error)) {
    nodes.insert(nodes.begin() + static_cast<std::ptrdiff_t>(index),
                 removed);
    (void)evaluate(error);
    return false;
  }
  return true;
}

double FullCpDraft::clampedNodeX(InverseCpSide side, std::size_t index,
                                 double xOverChord) const {
  const std::vector<FullCpDraftNode>& nodes = userNodes(side);
  if (index >= nodes.size()) {
    return clamp01(xOverChord);
  }
  const std::vector<FullCpDraftNode> combined = combinedNodes(side);
  double previous = 0.0;
  double next = 1.0;
  bool found = false;
  for (std::size_t position = 0; position < combined.size(); ++position) {
    if (combined[position].xOverChord == nodes[index].xOverChord) {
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
    return clamp01(xOverChord);
  }
  const double lower = previous + inverseCpDraftMinimumSpacing;
  const double upper = next - inverseCpDraftMinimumSpacing;
  if (!(lower <= upper)) {
    return nodes[index].xOverChord;
  }
  return std::min(upper, std::max(lower, clamp01(xOverChord)));
}

bool FullCpDraft::moveNode(InverseCpSide side, std::size_t index,
                           double xOverChord, double deltaCp,
                           std::string& error) {
  std::vector<FullCpDraftNode>& nodes =
      nodesFor(upperNodes_, lowerNodes_, side);
  if (index >= nodes.size()) {
    error = "The selected control point no longer exists.";
    return false;
  }
  if (!finite(deltaCp)) {
    error = "The control-point ΔCp must be finite.";
    return false;
  }
  const FullCpDraftNode previous = nodes[index];
  nodes[index].xOverChord = clampedNodeX(side, index, xOverChord);
  nodes[index].deltaCp = deltaCp;
  if (!evaluate(error)) {
    nodes[index] = previous;
    std::string ignored;
    (void)evaluate(ignored);
    return false;
  }
  return true;
}

bool FullCpDraft::setUserNodes(InverseCpSide side,
                               std::vector<FullCpDraftNode> nodes,
                               std::string& error) {
  if (!validateUserNodes(side, nodes, error)) {
    return false;
  }
  std::vector<FullCpDraftNode>& destination =
      nodesFor(upperNodes_, lowerNodes_, side);
  const std::vector<FullCpDraftNode> previous = destination;
  destination = std::move(nodes);
  if (!evaluate(error)) {
    destination = previous;
    std::string ignored;
    (void)evaluate(ignored);
    return false;
  }
  return true;
}

bool FullCpDraft::setUserNodes(std::vector<FullCpDraftNode> upper,
                               std::vector<FullCpDraftNode> lower,
                               std::string& error) {
  if (!validateUserNodes(InverseCpSide::upper, upper, error) ||
      !validateUserNodes(InverseCpSide::lower, lower, error)) {
    return false;
  }
  const std::vector<FullCpDraftNode> previousUpper = upperNodes_;
  const std::vector<FullCpDraftNode> previousLower = lowerNodes_;
  upperNodes_ = std::move(upper);
  lowerNodes_ = std::move(lower);
  if (!evaluate(error)) {
    upperNodes_ = previousUpper;
    lowerNodes_ = previousLower;
    std::string ignored;
    (void)evaluate(ignored);
    return false;
  }
  return true;
}

double FullCpDraft::baselineCpAt(InverseCpSide side,
                                 double xOverChord) const {
  if (!active_ || !finite(xOverChord) || xOverChord < 0.0 ||
      xOverChord > 1.0) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  std::vector<double> upperGrid{0.0, 1.0};
  std::vector<double> lowerGrid{0.0, 1.0};
  std::vector<double>& grid =
      side == InverseCpSide::upper ? upperGrid : lowerGrid;
  grid.insert(grid.begin() + 1, xOverChord);
  upperGrid = uniqueSorted(std::move(upperGrid));
  lowerGrid = uniqueSorted(std::move(lowerGrid));
  const Result<InverseCpTarget> upperBase =
      applySelectedRegionCpDraft(baseline_,
                                 makeZeroDraft(InverseCpSide::upper),
                                 upperGrid, lowerGrid);
  if (upperBase.isErr()) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  const Result<InverseCpTarget> base =
      applySelectedRegionCpDraft(upperBase.value(),
                                 makeZeroDraft(InverseCpSide::lower),
                                 upperGrid, lowerGrid);
  if (base.isErr()) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  double cp = 0.0;
  if (!findCp(sideFor(base.value(), side), xOverChord, cp)) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  return cp;
}

double FullCpDraft::nodeCp(InverseCpSide side, std::size_t index) const {
  const std::vector<FullCpDraftNode>& nodes = userNodes(side);
  if (index >= nodes.size()) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  double cp = 0.0;
  if (!findCp(sideFor(edited_, side), nodes[index].xOverChord, cp)) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  return cp;
}

std::vector<FullCpDraftMarker> FullCpDraft::markers() const {
  std::vector<FullCpDraftMarker> result;
  for (const FullCpDraftAnchor& anchor : anchors_) {
    double cp = 0.0;
    if (!findCp(sideFor(baselineOnGrid_, anchor.side),
                anchor.xOverChord, cp)) {
      continue;
    }
    result.push_back(FullCpDraftMarker{
        anchor.side, 0, anchor.xOverChord, cp, true,
        anchor.kind});
  }
  for (const InverseCpSide side :
       {InverseCpSide::upper, InverseCpSide::lower}) {
    const std::vector<FullCpDraftNode>& nodes = userNodes(side);
    for (std::size_t index = 0; index < nodes.size(); ++index) {
      double cp = 0.0;
      if (!findCp(sideFor(edited_, side), nodes[index].xOverChord, cp)) {
        continue;
      }
      result.push_back(FullCpDraftMarker{
          side, index, nodes[index].xOverChord, cp, false,
          FullCpAnchorKind::leadingEdge});
    }
  }
  return result;
}

}  // namespace xfoil::gui

// End: src/gui/model/FullCpDraft.cpp
