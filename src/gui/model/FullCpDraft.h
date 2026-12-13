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

// File: src/gui/model/FullCpDraft.h
// Local GUI-only additive Full-profile Cp draft. The model owns the baseline,
// fixed LE/TE/stagnation anchors, user nodes and the evaluated edited/delta
// targets. It is independent of pixels, zoom and the worker workspace; the
// canonical library additive-Cp path performs the spline evaluation.

#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "xfoil/InverseCpConversion.h"
#include "xfoil/InverseCpDraft.h"

namespace xfoil::gui {

struct FullCpDraftNode {
  double xOverChord{};
  double deltaCp{};
};

enum class FullCpAnchorKind { leadingEdge, trailingEdge, stagnation };

struct FullCpDraftAnchor {
  InverseCpSide side{};
  double xOverChord{};
  FullCpAnchorKind kind{};
};

struct FullCpDraftMarker {
  InverseCpSide side{};
  std::size_t userIndex{0};
  double xOverChord{};
  double pressureCoefficient{};
  bool fixed{false};
  FullCpAnchorKind anchorKind{};
};

class FullCpDraft {
 public:
  FullCpDraft() = default;

  // Starts a new round from the effective baseline target and the canonical
  // stagnation anchor. User nodes are cleared and delta is zero everywhere.
  bool begin(const InverseCpTarget& baseline,
             const InverseCpStagnationAnchor& stagnation,
             std::string& error);

  [[nodiscard]]
  bool active() const noexcept {
    return active_;
  }

  void clear();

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
  const InverseCpStagnationAnchor& stagnation() const noexcept {
    return stagnation_;
  }
  [[nodiscard]]
  const std::vector<FullCpDraftAnchor>& anchors() const noexcept {
    return anchors_;
  }
  [[nodiscard]]
  const std::vector<FullCpDraftNode>& userNodes(
      InverseCpSide side) const noexcept;
  [[nodiscard]]
  std::vector<FullCpDraftMarker> markers() const;

  // Add a new user node with zero delta. The x/c must leave at least
  // inverseCpDraftMinimumSpacing to both neighbouring fixed/user controls.
  bool addNode(InverseCpSide side, double xOverChord, std::string& error);
  bool removeNode(InverseCpSide side, std::size_t index);
  // Horizontal x is clamped to the valid neighbour interval; deltaCp is
  // applied unchanged. On failure the last valid curves are retained.
  bool moveNode(InverseCpSide side, std::size_t index, double xOverChord,
                double deltaCp, std::string& error);
  // Replaces one side's user nodes. Rows must already be sorted; no silent
  // merge, reorder or deletion is performed.
  bool setUserNodes(InverseCpSide side,
                    std::vector<FullCpDraftNode> nodes,
                    std::string& error);
  bool setUserNodes(std::vector<FullCpDraftNode> upper,
                    std::vector<FullCpDraftNode> lower,
                    std::string& error);

  [[nodiscard]]
  double clampedNodeX(InverseCpSide side, std::size_t index,
                      double xOverChord) const;
  [[nodiscard]]
  double nodeCp(InverseCpSide side, std::size_t index) const;
  [[nodiscard]]
  double baselineCpAt(InverseCpSide side, double xOverChord) const;
  bool reevaluate(std::string& error) {
    return evaluate(error);
  }

 private:
  bool evaluate(std::string& error);
  bool buildControlPoints(std::string& error) const;
  [[nodiscard]]
  std::vector<FullCpDraftAnchor> sideAnchors(InverseCpSide side) const;
  [[nodiscard]]
  std::vector<FullCpDraftNode> combinedNodes(InverseCpSide side) const;
  [[nodiscard]]
  bool validateUserNodes(InverseCpSide side,
                         const std::vector<FullCpDraftNode>& nodes,
                         std::string& error) const;
  void forceStagnationAnchor(InverseCpTarget& target) const;

  bool active_{false};
  InverseCpTarget baseline_;
  InverseCpTarget baselineOnGrid_;
  InverseCpTarget edited_;
  InverseCpTarget delta_;
  InverseCpStagnationAnchor stagnation_;
  std::vector<FullCpDraftAnchor> anchors_;
  std::vector<FullCpDraftNode> upperNodes_;
  std::vector<FullCpDraftNode> lowerNodes_;
};

}  // namespace xfoil::gui

// End: src/gui/model/FullCpDraft.h
