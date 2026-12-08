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

// File: tests/gui/SelectedRegionCpDraftTests.cpp
// Local Selected-region Cp draft: fixed resolved boundaries, minimum x/c
// spacing, exact-limit acceptance, drag clamping and marker ownership.

#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#include <QApplication>
#include <QGuiApplication>
#include <QtTest/QTest>

#include "model/SelectedRegionCpDraft.h"

namespace {

using xfoil::InverseCpPoint;
using xfoil::InverseCpRegion;
using xfoil::InverseCpSide;
using xfoil::InverseCpTarget;
using xfoil::MixedInverseCpRegionMapping;
using xfoil::gui::SelectedRegionCpDraft;

InverseCpTarget baseline(std::size_t count = 21) {
  InverseCpTarget target;
  for (std::size_t index = 0; index < count; ++index) {
    const double x =
        static_cast<double>(index) / static_cast<double>(count - 1);
    target.upper.push_back(InverseCpPoint{x, -0.5 - 0.4 * x});
    target.lower.push_back(InverseCpPoint{x, -0.2 + 0.2 * x});
  }
  return target;
}

MixedInverseCpRegionMapping mapping(InverseCpSide side = InverseCpSide::upper) {
  MixedInverseCpRegionMapping result;
  result.requestedRegion.side = side;
  result.requestedRegion.startXOverChord = 0.2;
  result.requestedRegion.endXOverChord = 0.8;
  result.resolvedStartXOverChord = 0.2;
  result.resolvedEndXOverChord = 0.8;
  result.targetSegment.firstIndex = 4;
  result.targetSegment.lastIndex = 16;
  return result;
}

}  // namespace

class SelectedRegionCpDraftTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void beginKeepsBaselineAndFixedMarkers() {
    SelectedRegionCpDraft draft;
    std::string error;
    QVERIFY(draft.begin(baseline(), mapping().requestedRegion, mapping(),
                        error));
    QVERIFY(draft.active());
    QCOMPARE(draft.side(), InverseCpSide::upper);
    QCOMPARE(draft.startXOverChord(), 0.2);
    QCOMPARE(draft.endXOverChord(), 0.8);
    QCOMPARE(draft.userNodes().size(), std::size_t{0});
    const auto markers = draft.markers();
    QCOMPARE(markers.size(), std::size_t{2});
    QVERIFY(markers[0].fixed);
    QVERIFY(markers[1].fixed);
    QCOMPARE(markers[0].xOverChord, 0.2);
    QCOMPARE(markers[1].xOverChord, 0.8);
  }

  void addAndRemoveNodeInsideRegion() {
    SelectedRegionCpDraft draft;
    std::string error;
    QVERIFY(draft.begin(baseline(), mapping().requestedRegion, mapping(),
                        error));
    const double before = draft.baselineCpAt(0.5);
    QVERIFY(draft.addNode(0.5, error));
    QCOMPARE(draft.userNodes().size(), std::size_t{1});
    QVERIFY(std::abs(draft.nodeCp(0) - before) < 1.0e-12);
    QVERIFY(!draft.addNode(0.1, error));
    QVERIFY(!draft.addNode(0.5 + 1.0e-8, error));
    QVERIFY(draft.removeNode(0));
    QCOMPARE(draft.userNodes().size(), std::size_t{0});
  }

  void exactMinimumSpacingAccepted() {
    SelectedRegionCpDraft draft;
    std::string error;
    QVERIFY(draft.begin(baseline(), mapping().requestedRegion, mapping(),
                        error));
    QVERIFY(draft.addNode(0.2 + xfoil::inverseCpDraftMinimumSpacing,
                         error));
    QVERIFY(!draft.addNode(
        0.2 + 0.5 * xfoil::inverseCpDraftMinimumSpacing, error));
  }

  void dragClampsToNeighboursAndRegion() {
    SelectedRegionCpDraft draft;
    std::string error;
    QVERIFY(draft.begin(baseline(), mapping().requestedRegion, mapping(),
                        error));
    QVERIFY(draft.addNode(0.5, error));
    QVERIFY(draft.moveNode(0, 0.99, 0.3, error));
    QVERIFY(draft.userNodes()[0].xOverChord < 0.8);
    QVERIFY(draft.userNodes()[0].xOverChord >
            0.8 - xfoil::inverseCpDraftMinimumSpacing - 1.0e-12);
    QVERIFY(draft.moveNode(0, -1.0, -0.2, error));
    QVERIFY(draft.userNodes()[0].xOverChord >
            0.2 + xfoil::inverseCpDraftMinimumSpacing - 1.0e-6);
  }

  void tableNodesStayInsideAndSorted() {
    SelectedRegionCpDraft draft;
    std::string error;
    QVERIFY(draft.begin(baseline(), mapping().requestedRegion, mapping(),
                        error));
    std::vector<xfoil::gui::SelectedRegionCpNode> nodes{
        {0.3, 0.1}, {0.6, -0.2}};
    QVERIFY(draft.setUserNodes(nodes, error));
    QCOMPARE(draft.userNodes().size(), std::size_t{2});
    QVERIFY(!draft.setUserNodes({{0.6, 0.1}, {0.3, 0.2}}, error));
    QVERIFY(!draft.setUserNodes({{0.1, 0.1}}, error));
    QVERIFY(!draft.setUserNodes({{0.3, 0.1}, {0.3, 0.2}}, error));
  }
};

int runSelectedRegionCpDraftTests(int argc, char** argv) {
  SelectedRegionCpDraftTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "SelectedRegionCpDraftTests.moc"

// End: tests/gui/SelectedRegionCpDraftTests.cpp
