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

// File: tests/gui/FullCpDraftTests.cpp
// Local Full-profile Cp draft: fixed anchors, minimum x/c spacing, exact-limit
// acceptance, below-limit rejection, drag clamping and zoom/DPI independence.

#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#include <QApplication>
#include <QGuiApplication>
#include <QtTest/QTest>

#include "model/FullCpDraft.h"

namespace {

using xfoil::InverseCpPoint;
using xfoil::InverseCpSide;
using xfoil::InverseCpStagnationAnchor;
using xfoil::InverseCpTarget;
using xfoil::gui::FullCpAnchorKind;
using xfoil::gui::FullCpDraft;
using xfoil::gui::FullCpDraftMarker;
using xfoil::gui::FullCpDraftNode;

InverseCpTarget baseline(std::size_t count = 5) {
  InverseCpTarget target;
  for (std::size_t index = 0; index < count; ++index) {
    const double x =
        static_cast<double>(index) / static_cast<double>(count - 1);
    target.upper.push_back(InverseCpPoint{x, -0.5 - 0.4 * x});
    target.lower.push_back(InverseCpPoint{x, -0.2 + 0.2 * x});
  }
  return target;
}

InverseCpStagnationAnchor stagnation(double x = 0.1) {
  InverseCpStagnationAnchor anchor;
  anchor.xOverChord = x;
  anchor.side = InverseCpSide::upper;
  anchor.normalizedArcLength = 0.1;
  anchor.stagnationPressureCoefficient = 1.0;
  return anchor;
}

}  // namespace

class FullCpDraftTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void minimumSpacingConstant() {
    QVERIFY(std::abs(xfoil::inverseCpDraftMinimumSpacing - 1.0e-5) <
            1.0e-15);
  }

  void beginClearsNodesAndZeroDelta() {
    FullCpDraft draft;
    std::string error;
    QVERIFY(draft.begin(baseline(), stagnation(), error));
    QVERIFY(draft.active());
    QVERIFY(draft.userNodes(InverseCpSide::upper).empty());
    QVERIFY(draft.userNodes(InverseCpSide::lower).empty());
    for (const InverseCpPoint& point : draft.deltaTarget().upper) {
      QVERIFY(std::abs(point.pressureCoefficient) <= 1.0e-12);
    }
    for (const InverseCpPoint& point : draft.deltaTarget().lower) {
      QVERIFY(std::abs(point.pressureCoefficient) <= 1.0e-12);
    }
    for (std::size_t index = 0; index < draft.editedTarget().upper.size();
         ++index) {
      QVERIFY(std::abs(
                  draft.editedTarget().upper[index].pressureCoefficient -
                  draft.baselineOnGrid().upper[index].pressureCoefficient) <=
              1.0e-12);
    }
  }

  void exactLimitAccepted() {
    FullCpDraft draft;
    std::string error;
    QVERIFY(draft.begin(baseline(), stagnation(), error));
    const double dx = xfoil::inverseCpDraftMinimumSpacing;
    QVERIFY(draft.addNode(InverseCpSide::upper, 0.1 + dx, error));
    QVERIFY(draft.addNode(InverseCpSide::upper, 0.5 + dx, error));
    QVERIFY(draft.addNode(InverseCpSide::upper, 1.0 - dx, error));
    QVERIFY(draft.addNode(InverseCpSide::lower, dx, error));
    QVERIFY(draft.addNode(InverseCpSide::lower, 1.0 - dx, error));
  }

  void belowLimitRejected() {
    FullCpDraft draft;
    std::string error;
    QVERIFY(draft.begin(baseline(), stagnation(), error));
    QVERIFY(draft.addNode(InverseCpSide::upper, 0.5, error));
    const std::size_t count = draft.userNodes(InverseCpSide::upper).size();
    QVERIFY(!draft.addNode(
        InverseCpSide::upper,
        0.5 + 0.5 * xfoil::inverseCpDraftMinimumSpacing, error));
    QVERIFY(!draft.addNode(
        InverseCpSide::upper,
        0.5 - 0.5 * xfoil::inverseCpDraftMinimumSpacing, error));
    QCOMPARE(draft.userNodes(InverseCpSide::upper).size(), count);
  }

  void dragClampingUsesNeighbourSpacing() {
    FullCpDraft draft;
    std::string error;
    QVERIFY(draft.begin(baseline(), stagnation(), error));
    QVERIFY(draft.addNode(InverseCpSide::upper, 0.5, error));
    QVERIFY(draft.addNode(InverseCpSide::upper, 0.7, error));
    const double dx = xfoil::inverseCpDraftMinimumSpacing;
    QVERIFY(std::abs(draft.clampedNodeX(InverseCpSide::upper, 0, 0.0) -
                     (0.1 + dx)) <= 1.0e-15);
    QVERIFY(std::abs(draft.clampedNodeX(InverseCpSide::upper, 0, 0.7) -
                     (0.7 - dx)) <= 1.0e-15);
    QVERIFY(std::abs(draft.clampedNodeX(InverseCpSide::upper, 0, 0.4) -
                     0.4) <= 1.0e-15);
    QVERIFY(draft.moveNode(InverseCpSide::upper, 0, 0.0, 0.0, error));
    QVERIFY(std::abs(
                draft.userNodes(InverseCpSide::upper)[0].xOverChord -
                (0.1 + dx)) <= 1.0e-15);
  }

  void insertionRejectedInInsufficientInterval() {
    FullCpDraft draft;
    std::string error;
    QVERIFY(draft.begin(baseline(), stagnation(), error));
    const double dx = xfoil::inverseCpDraftMinimumSpacing;
    QVERIFY(draft.addNode(InverseCpSide::upper, 0.5, error));
    QVERIFY(draft.addNode(InverseCpSide::upper, 0.5 + 1.5 * dx, error));
    QVERIFY(!draft.addNode(InverseCpSide::upper, 0.5 + 0.75 * dx, error));
    QCOMPARE(draft.userNodes(InverseCpSide::upper).size(), std::size_t{2});
  }

  void tableNodesRejectBelowLimitWithoutChangingDraft() {
    FullCpDraft draft;
    std::string error;
    QVERIFY(draft.begin(baseline(), stagnation(), error));
    QVERIFY(draft.addNode(InverseCpSide::upper, 0.5, error));
    const std::vector<FullCpDraftNode> before =
        draft.userNodes(InverseCpSide::upper);
    QVERIFY(!draft.setUserNodes(
        InverseCpSide::upper,
        {FullCpDraftNode{0.5, 0.0},
         FullCpDraftNode{
             0.5 + 0.5 * xfoil::inverseCpDraftMinimumSpacing, 0.2}},
        error));
    QCOMPARE(draft.userNodes(InverseCpSide::upper).size(), before.size());
    QVERIFY(std::abs(
                draft.userNodes(InverseCpSide::upper)[0].xOverChord - 0.5) <=
            1.0e-15);
  }

  void nodesAreExactAndDeltaIsAdditive() {
    FullCpDraft draft;
    std::string error;
    QVERIFY(draft.begin(baseline(), stagnation(), error));
    QVERIFY(draft.addNode(InverseCpSide::upper, 0.5, error));
    QVERIFY(draft.moveNode(InverseCpSide::upper, 0, 0.5, -0.2, error));
    const double cp = draft.nodeCp(InverseCpSide::upper, 0);
    QVERIFY(std::isfinite(cp));
    bool found = false;
    for (const InverseCpPoint& point : draft.deltaTarget().upper) {
      if (point.xOverChord == 0.5) {
        found = true;
        QVERIFY(std::abs(point.pressureCoefficient + 0.2) <= 1.0e-12);
      }
    }
    QVERIFY(found);
    QVERIFY(std::abs(cp - draft.baselineCpAt(InverseCpSide::upper, 0.5) +
                     0.2) <= 1.0e-9);
  }

  void fixedAnchorsAreNotUserNodes() {
    FullCpDraft draft;
    std::string error;
    QVERIFY(draft.begin(baseline(), stagnation(), error));
    const std::vector<FullCpDraftMarker> markers = draft.markers();
    std::size_t fixed = 0;
    std::size_t user = 0;
    for (const FullCpDraftMarker& marker : markers) {
      if (marker.fixed) {
        ++fixed;
      } else {
        ++user;
      }
    }
    QCOMPARE(fixed, std::size_t{5});
    QCOMPARE(user, std::size_t{0});
    QVERIFY(!draft.removeNode(InverseCpSide::upper, 0));
    QVERIFY(!draft.addNode(InverseCpSide::upper, 0.0, error));
    QVERIFY(!draft.addNode(InverseCpSide::upper, 0.1, error));
  }

  void stagnationNearLeadingEdgeIsMerged() {
    FullCpDraft draft;
    std::string error;
    QVERIFY(draft.begin(
        baseline(),
        stagnation(0.5 * xfoil::inverseCpDraftMinimumSpacing), error));
    std::size_t stagnationCount = 0;
    for (const auto& marker : draft.markers()) {
      if (marker.fixed &&
          marker.anchorKind == FullCpAnchorKind::stagnation) {
        ++stagnationCount;
      }
    }
    QCOMPARE(stagnationCount, std::size_t{0});
    QVERIFY(draft.addNode(InverseCpSide::upper,
                          xfoil::inverseCpDraftMinimumSpacing, error));
  }

  void stagnationAnchorRestoredAfterDistantEdit() {
    InverseCpTarget base;
    base.upper = {{0.0, 1.0},
                  {0.001027, 0.99999},
                  {0.5, -0.5},
                  {1.0, -0.1}};
    base.lower = {{0.0, 1.0}, {0.5, -0.2}, {1.0, 0.0}};
    const InverseCpStagnationAnchor fixed = stagnation(0.001027);
    FullCpDraft draft;
    std::string error;
    QVERIFY(draft.begin(base, fixed, error));
    QVERIFY(draft.addNode(InverseCpSide::upper, 0.7, error));
    QVERIFY(draft.moveNode(InverseCpSide::upper, 0, 0.7, -0.2, error));
    bool found = false;
    for (const InverseCpPoint& point : draft.editedTarget().upper) {
      if (point.xOverChord == 0.001027) {
        found = true;
        QVERIFY(std::abs(point.pressureCoefficient - 1.0) <= 1.0e-15);
      }
    }
    QVERIFY(found);
  }

  void spacingIsIndependentOfBaselineResolution() {
    for (const std::size_t count : {std::size_t{5}, std::size_t{80},
                                    std::size_t{400}}) {
      FullCpDraft draft;
      std::string error;
      QVERIFY(draft.begin(baseline(count), stagnation(), error));
      QVERIFY(draft.addNode(InverseCpSide::upper, 0.5, error));
      QVERIFY(!draft.addNode(
          InverseCpSide::upper,
          0.5 + 0.5 * xfoil::inverseCpDraftMinimumSpacing, error));
      QVERIFY(draft.addNode(
          InverseCpSide::upper,
          0.5 + xfoil::inverseCpDraftMinimumSpacing, error));
    }
  }
};

int runFullCpDraftTests(int argc, char** argv) {
  FullCpDraftTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "FullCpDraftTests.moc"

// End: tests/gui/FullCpDraftTests.cpp
