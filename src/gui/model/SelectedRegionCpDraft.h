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

// File: src/gui/model/SelectedRegionCpDraft.h
// Local GUI-only additive Selected-region Cp draft. The model owns the
// resolved region, fixed boundary anchors, user nodes and the evaluated
// baseline/edited targets. It is independent of pixels, zoom and the worker
// workspace; the canonical library additive-Cp path performs the spline
// evaluation.

#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "xfoil/InverseCpConversion.h"
#include "xfoil/InverseCpDraft.h"
#include "xfoil/MixedInverseDesignWorkspace.h"

namespace xfoil::gui {

struct SelectedRegionCpNode {
  double xOverChord{};
  double deltaCp{};
};

struct SelectedRegionCpMarker {
  InverseCpSide side{};
  std::size_t userIndex{0};
  double xOverChord{};
  double pressureCoefficient{};
  bool fixed{false};
};

class SelectedRegionCpDraft {
 public:
  SelectedRegionCpDraft() = default;

  // Starts one local round on a resolved Mixed/QDES region. The baseline is
  // the current target for a cumulative round or the current Cp for the first
  // round; the caller chooses it. No workspace is touched.
  bool begin(const InverseCpTarget& baseline,
             const InverseCpRegion& requestedRegion,
             const MixedInverseCpRegionMapping& mapping,
             std::string& error);

  [[nodiscard]]
  bool active() const noexcept {
    return active_;
  }

  void clear();

  [[nodiscard]]
  InverseCpSide side() const noexcept {
    return side_;
  }
  [[nodiscard]]
  double startXOverChord() const noexcept {
    return start_;
  }
  [[nodiscard]]
  double endXOverChord() const noexcept {
    return end_;
  }
  [[nodiscard]]
  const InverseCpRegion& requestedRegion() const noexcept {
    return requestedRegion_;
  }
  [[nodiscard]]
  const InverseTargetSegment& targetSegment() const noexcept {
    return targetSegment_;
  }
  [[nodiscard]]
  const InverseCpTarget& baselineTarget() const noexcept {
    return baseline_;
  }
  [[nodiscard]]
  const InverseCpTarget& baselineOnGrid() const noexcept {
    return baselineOnGrid_;
  }
  [[nodiscard]]
  const InverseCpTarget& editedTarget() const noexcept {
    return edited_;
  }
  [[nodiscard]]
  const InverseCpTarget& deltaTarget() const noexcept {
    return delta_;
  }
  [[nodiscard]]
  const std::vector<SelectedRegionCpNode>& userNodes() const noexcept {
    return userNodes_;
  }
  [[nodiscard]]
  std::vector<SelectedRegionCpMarker> markers() const;

  bool addNode(double xOverChord, std::string& error);
  bool removeNode(std::size_t index);
  // Horizontal x is clamped to the valid neighbour interval; deltaCp is
  // applied unchanged. On failure the last valid curves are retained.
  bool moveNode(std::size_t index, double xOverChord, double deltaCp,
                std::string& error);
  // Replaces the user nodes. Rows must already be sorted; no silent merge,
  // reorder or deletion is performed.
  bool setUserNodes(std::vector<SelectedRegionCpNode> nodes,
                    std::string& error);

  [[nodiscard]]
  double clampedNodeX(std::size_t index,
                      double xOverChord) const;
  [[nodiscard]]
  double nodeCp(std::size_t index) const;
  [[nodiscard]]
  double baselineCpAt(double xOverChord) const;
  bool reevaluate(std::string& error) {
    return evaluate(error);
  }

 private:
  bool evaluate(std::string& error);
  [[nodiscard]]
  std::vector<SelectedRegionCpNode> combinedNodes() const;
  [[nodiscard]]
  SelectedRegionInverseCpDraft makeDeltaDraft(
      bool zeroDelta) const;
  [[nodiscard]]
  bool validateUserNodes(
      const std::vector<SelectedRegionCpNode>& nodes,
      std::string& error) const;

  bool active_{false};
  InverseCpSide side_{InverseCpSide::upper};
  double start_{};
  double end_{};
  InverseCpRegion requestedRegion_;
  InverseTargetSegment targetSegment_;
  InverseCpTarget baseline_;
  InverseCpTarget baselineOnGrid_;
  InverseCpTarget edited_;
  InverseCpTarget delta_;
  std::vector<SelectedRegionCpNode> userNodes_;
};

}  // namespace xfoil::gui

// End: src/gui/model/SelectedRegionCpDraft.h
