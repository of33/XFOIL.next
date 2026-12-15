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

// File: tests/gui/AddedCamberSplineDraftTests.cpp
// CDES-SPL-2 GUI-local absolute Added-Camber draft model contracts.

#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
#include <vector>

#include <QApplication>
#include <QGuiApplication>
#include <QtTest/QTest>

#include "model/AddedCamberSplineDraft.h"
#include "xfoil/CamberSplineDraft.h"

namespace {

using xfoil::AddedCamberPoint;
using xfoil::CamberEvaluationGrid;
using xfoil::evaluateAddedCamberSplineDraft;
using xfoil::gui::AddedCamberSplineDraft;

constexpr double kSpacing = xfoil::camberSplineDraftMinimumSpacing;

CamberEvaluationGrid grid() {
  CamberEvaluationGrid result;
  result.x = {0.0, 0.25, 0.5, 0.75, 1.0};
  result.xOrigin = 0.0;
  result.xChord = 1.0;
  result.momentReference = 0.25;
  return result;
}

bool samePoints(const std::vector<AddedCamberPoint>& first,
                const std::vector<AddedCamberPoint>& second) {
  if (first.size() != second.size()) {
    return false;
  }
  for (std::size_t index = 0; index < first.size(); ++index) {
    if (first[index].x != second[index].x ||
        first[index].y != second[index].y) {
      return false;
    }
  }
  return true;
}

}  // namespace

class AddedCamberSplineDraftTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void neutralBaselineUsesExplicitPointsAndEvaluates() {
    AddedCamberSplineDraft draft;
    std::string error;
    QVERIFY2(draft.beginNeutral(grid(), error), error.c_str());
    QVERIFY(draft.active());
    QCOMPARE(draft.baseline().size(), std::size_t{2});
    QCOMPARE(draft.points().size(), std::size_t{2});
    QCOMPARE(draft.points()[0].x, 0.0);
    QCOMPARE(draft.points()[0].y, 0.0);
    QCOMPARE(draft.points()[1].x, 1.0);
    QCOMPARE(draft.points()[1].y, 0.0);
    QCOMPARE(draft.evaluated().size(), std::size_t{5});
    QCOMPARE(draft.evaluatedBaseline().size(), std::size_t{5});
    for (const AddedCamberPoint& point : draft.evaluated()) {
      QCOMPARE(point.y, 0.0);
    }
    QVERIFY(!draft.slopeBreakLocked(0));
    QVERIFY(!draft.slopeBreakLocked(1));
  }

  void seedlessBaselineStartsWithoutUserNodes() {
    AddedCamberSplineDraft draft;
    std::string error;
    std::vector<AddedCamberPoint> baseline;
    for (int index = 0; index <= 20; ++index) {
      const double x = static_cast<double>(index) / 20.0;
      baseline.push_back(
          AddedCamberPoint{x,
                           std::sin(3.14159265358979323846 * x) * 0.02});
    }
    QVERIFY2(draft.beginSeedless(baseline, grid(), error), error.c_str());
    QVERIFY(draft.seedless());
    QVERIFY(draft.points().empty());
    QCOMPARE(draft.applyPoints().size(), draft.evaluated().size());
    QVERIFY(samePoints(draft.evaluated(),
                       draft.evaluatedBaseline()));
    QVERIFY(draft.addNode(0.5, 0.05, error));
    QCOMPARE(draft.points().size(), std::size_t{1});
    QVERIFY(!samePoints(draft.evaluated(),
                        draft.evaluatedBaseline()));
    QVERIFY(draft.moveNode(0, 0.4, 0.06, error));
    QCOMPARE(draft.points()[0].x, 0.4);
    QCOMPARE(draft.points()[0].y, 0.06);
    QVERIFY(draft.removeNode(0, error));
    QVERIFY(draft.points().empty());
    QVERIFY(samePoints(draft.evaluated(),
                       draft.evaluatedBaseline()));
  }

  void beginOwnsAndKeepsProvidedBaseline() {
    AddedCamberSplineDraft draft;
    std::string error;
    const std::vector<AddedCamberPoint> input = {
        {0.0, 0.0}, {0.5, 0.02}, {1.0, 0.0}};
    const std::vector<AddedCamberPoint> original = input;
    QVERIFY2(draft.begin(input, grid(), error), error.c_str());
    QVERIFY(samePoints(input, original));
    QCOMPARE(draft.baseline().size(), std::size_t{3});
    QVERIFY2(draft.moveNode(1, 0.5, 0.03, error), error.c_str());
    QCOMPARE(draft.points()[1].y, 0.03);
    QCOMPARE(draft.baseline()[1].y, 0.02);
    QVERIFY(samePoints(input, original));
  }

  void addNodeMinimumSpacingAndExactBoundary() {
    AddedCamberSplineDraft draft;
    std::string error;
    QVERIFY(draft.beginNeutral(grid(), error));
    QVERIFY2(draft.addNode(0.5, 0.0, error), error.c_str());
    QCOMPARE(draft.points().size(), std::size_t{3});
    QVERIFY(!draft.addNode(0.5, 0.01, error));
    QVERIFY(!draft.addNode(0.5 + 0.5 * kSpacing, 0.0, error));
    QVERIFY2(draft.addNode(0.5 + kSpacing, 0.0, error), error.c_str());
    QCOMPARE(draft.points().size(), std::size_t{4});
    QVERIFY(!draft.addNode(-0.1, 0.0, error));
    QVERIFY(!draft.addNode(1.1, 0.0, error));
  }

  void moveNodeClampsToNeighborsAndBoundary() {
    AddedCamberSplineDraft draft;
    std::string error;
    QVERIFY(draft.begin({{0.0, 0.0}, {0.5, 0.0}, {1.0, 0.0}},
                        grid(), error));
    QVERIFY2(draft.moveNode(1, 1.2, 0.01, error), error.c_str());
    QCOMPARE(draft.points()[1].x, 1.0 - kSpacing);
    QVERIFY2(draft.moveNode(1, -0.5, 0.01, error), error.c_str());
    QCOMPARE(draft.points()[1].x, 0.0 + kSpacing);

    AddedCamberSplineDraft endpoints;
    QVERIFY(endpoints.begin({{0.0, 0.0}, {0.5, 0.0}, {1.0, 0.0}},
                            grid(), error));
    QVERIFY2(endpoints.moveNode(0, 0.2, 0.0, error), error.c_str());
    QCOMPARE(endpoints.points()[0].x, 0.2);
    QVERIFY2(endpoints.moveNode(2, 1.2, 0.0, error), error.c_str());
    QCOMPARE(endpoints.points()[2].x, 1.0);
    QVERIFY2(endpoints.moveNode(0, -0.2, 0.0, error), error.c_str());
    QCOMPARE(endpoints.points()[0].x, 0.0);
  }

  void slopeBreakPairIsPreservedAndYOnly() {
    AddedCamberSplineDraft draft;
    std::string error;
    QVERIFY(draft.begin({{0.0, 0.0}, {0.4, 0.01}, {0.4, 0.02},
                         {1.0, 0.0}},
                        grid(), error));
    QVERIFY(!draft.slopeBreakLocked(0));
    QVERIFY(draft.slopeBreakLocked(1));
    QVERIFY(draft.slopeBreakLocked(2));
    QVERIFY(!draft.slopeBreakLocked(3));
    QVERIFY2(draft.moveNode(1, 0.8, 0.03, error), error.c_str());
    QCOMPARE(draft.points()[1].x, 0.4);
    QCOMPARE(draft.points()[1].y, 0.03);
    QVERIFY(!draft.removeNode(1, error));
    QVERIFY(!draft.addNode(0.4, 0.0, error));

    std::vector<AddedCamberPoint> broken = draft.points();
    broken.erase(broken.begin() + 1);
    QVERIFY(!draft.setControlPoints(broken, error));
    std::vector<AddedCamberPoint> valid = draft.points();
    valid[2].y = 0.05;
    QVERIFY2(draft.setControlPoints(valid, error), error.c_str());
    QCOMPARE(draft.points()[2].y, 0.05);
  }

  void controlPointSetterRejectsNewPairsAndSpacing() {
    AddedCamberSplineDraft draft;
    std::string error;
    QVERIFY(draft.beginNeutral(grid(), error));
    QVERIFY(!draft.setControlPoints(
        {{0.5, 0.0}, {0.2, 0.0}, {1.0, 0.0}}, error));
    QVERIFY(!draft.setControlPoints(
        {{0.0, 0.0}, {0.4, 0.0}, {0.4, 0.01}, {1.0, 0.0}}, error));
    QVERIFY(!draft.setControlPoints(
        {{0.0, 0.0}, {0.3, 0.0}, {0.3 + 1.0e-6, 0.0},
         {1.0, 0.0}},
        error));
    QVERIFY2(draft.setControlPoints(
                 {{0.0, 0.0}, {0.3, 0.0}, {0.3 + kSpacing, 0.0},
                  {1.0, 0.0}},
                 error),
             error.c_str());
    QCOMPARE(draft.points().size(), std::size_t{4});
  }

  void dragCancelRestoresExactAndEndDragAllowsOneStepUndo() {
    AddedCamberSplineDraft draft;
    std::string error;
    QVERIFY(draft.begin({{0.0, 0.0}, {0.5, 0.0}, {1.0, 0.0}},
                        grid(), error));
    QVERIFY(draft.beginDrag(1));
    QVERIFY(draft.dragging());
    QVERIFY2(draft.moveNode(1, 0.6, 0.02, error), error.c_str());
    QVERIFY(draft.points()[1].x != 0.5);
    QVERIFY(draft.cancelDrag());
    QCOMPARE(draft.points()[1].x, 0.5);
    QCOMPARE(draft.points()[1].y, 0.0);
    QVERIFY(!draft.dragging());

    QVERIFY(draft.beginDrag(1));
    QVERIFY2(draft.moveNode(1, 0.7, 0.03, error), error.c_str());
    draft.endDrag();
    QVERIFY(!draft.dragging());
    QVERIFY(draft.restoreLastDrag());
    QCOMPARE(draft.points()[1].x, 0.5);
    QCOMPARE(draft.points()[1].y, 0.0);
    QVERIFY(!draft.restoreLastDrag());

    QVERIFY(draft.beginDrag(1));
    QVERIFY2(draft.moveNode(1, 0.7, 0.03, error), error.c_str());
    draft.endDrag();
    QVERIFY2(draft.addNode(0.2, 0.0, error), error.c_str());
    QVERIFY(!draft.restoreLastDrag());
  }

  void liveEvaluationMatchesApplyEvaluator() {
    AddedCamberSplineDraft draft;
    std::string error;
    QVERIFY(draft.begin({{0.0, 0.0}, {0.5, 0.02}, {1.0, 0.0}},
                        grid(), error));
    QVERIFY2(draft.moveNode(1, 0.55, 0.03, error), error.c_str());
    const auto direct =
        evaluateAddedCamberSplineDraft(draft.points(), draft.grid());
    QVERIFY(direct.isOk());
    QCOMPARE(draft.evaluated().size(), direct.value().size());
    for (std::size_t index = 0; index < draft.evaluated().size();
         ++index) {
      QCOMPARE(draft.evaluated()[index].x, direct.value()[index].x);
      QCOMPARE(draft.evaluated()[index].y, direct.value()[index].y);
    }
  }

  void endpointNodesAreDeletableWithAtLeastTwo() {
    AddedCamberSplineDraft draft;
    std::string error;
    QVERIFY(draft.begin({{0.0, 0.0}, {0.5, 0.01}, {1.0, 0.0}},
                        grid(), error));
    QVERIFY2(draft.removeNode(0, error), error.c_str());
    QCOMPARE(draft.points().size(), std::size_t{2});
    QVERIFY(!draft.removeNode(0, error));
    QCOMPARE(draft.points().size(), std::size_t{2});
  }

  void invalidInputKeepsLastValidCurve() {
    AddedCamberSplineDraft draft;
    std::string error;
    QVERIFY(draft.begin({{0.0, 0.0}, {0.5, 0.01}, {1.0, 0.0}},
                        grid(), error));
    const std::vector<AddedCamberPoint> before = draft.points();
    const std::vector<AddedCamberPoint> curve = draft.evaluated();
    QVERIFY(!draft.addNode(1.2, 0.0, error));
    QVERIFY(!draft.moveNode(
        0, 0.0, std::numeric_limits<double>::quiet_NaN(), error));
    QVERIFY(!draft.setControlPoints({{0.0, 0.0}}, error));
    QVERIFY(samePoints(draft.points(), before));
    QCOMPARE(draft.evaluated().size(), curve.size());
    for (std::size_t index = 0; index < curve.size(); ++index) {
      QCOMPARE(draft.evaluated()[index].x, curve[index].x);
      QCOMPARE(draft.evaluated()[index].y, curve[index].y);
    }
  }

  void curveYAtUsesLiveEditedCurve() {
    AddedCamberSplineDraft draft;
    std::string error;
    QVERIFY(draft.begin({{0.0, 0.0}, {0.5, 0.02}, {1.0, 0.0}},
                        grid(), error));
    QVERIFY(std::abs(draft.curveYAt(0.5) - 0.02) < 1.0e-12);
    QVERIFY2(draft.moveNode(1, 0.5, 0.04, error), error.c_str());
    QVERIFY(std::abs(draft.curveYAt(0.5) - 0.04) < 1.0e-12);
  }
};

int runAddedCamberSplineDraftTests(int argc, char** argv) {
  AddedCamberSplineDraftTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "AddedCamberSplineDraftTests.moc"

// End: tests/gui/AddedCamberSplineDraftTests.cpp
