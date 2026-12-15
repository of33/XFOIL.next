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

// File: tests/gui/AddedLoadingSplineDraftTests.cpp
// CDES-SPL-3 absolute Added-Loading draft model contracts.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
#include <vector>

#include <QApplication>
#include <QGuiApplication>
#include <QtTest/QTest>

#include "model/AddedLoadingSplineDraft.h"
#include "xfoil/CamberSplineDraft.h"

namespace {

using xfoil::AddedCamberPoint;
using xfoil::AddedLoadingDraftEvaluation;
using xfoil::AddedLoadingPoint;
using xfoil::AddedLoadingSummary;
using xfoil::CamberEvaluationGrid;
using xfoil::camberSplineDraftMinimumSpacing;
using xfoil::evaluateAddedLoadingSplineDraft;
using xfoil::gui::AddedLoadingSplineDraft;

CamberEvaluationGrid grid() {
  CamberEvaluationGrid result;
  result.x = {0.0, 0.25, 0.5, 0.75, 1.0};
  result.xOrigin = 0.0;
  result.xChord = 1.0;
  result.momentReference = 0.25;
  return result;
}


bool sameLoading(const std::vector<AddedLoadingPoint>& first,
                 const std::vector<AddedLoadingPoint>& second) {
  if (first.size() != second.size()) {
    return false;
  }
  for (std::size_t index = 0; index < first.size(); ++index) {
    if (first[index].x != second[index].x ||
        first[index].deltaCp != second[index].deltaCp) {
      return false;
    }
  }
  return true;
}

bool sameCamber(const std::vector<AddedCamberPoint>& first,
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

bool sameSummary(const AddedLoadingSummary& first,
                 const AddedLoadingSummary& second) {
  return first.deltaLiftCoefficient == second.deltaLiftCoefficient &&
         first.deltaMomentCoefficient == second.deltaMomentCoefficient;
}

void verifyMatchesEvaluator(const AddedLoadingSplineDraft& draft) {
  const auto direct = evaluateAddedLoadingSplineDraft(
      draft.points(), draft.grid());
  QVERIFY(direct.isOk());
  QVERIFY(sameLoading(draft.evaluatedLoading(), direct.value().loading));
  QVERIFY(sameLoading(draft.evaluatedLoadingCurve(),
                      direct.value().loadingCurve));
  QCOMPARE(draft.evaluatedLoadingCurve().size(),
           direct.value().loadingCurve.size());
  QVERIFY(sameCamber(draft.evaluatedCamber(), direct.value().addedCamber));
  QVERIFY(sameSummary(draft.summary(), direct.value().summary));
}

}  // namespace

class AddedLoadingSplineDraftTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void neutralBaselineUsesFixedEndpointsAndLiveValues() {
    AddedLoadingSplineDraft draft;
    std::string error;
    QVERIFY(draft.beginNeutral(grid(), error));
    QVERIFY(draft.active());
    QCOMPARE(draft.points().size(), std::size_t{2});
    QCOMPARE(draft.points()[0].x, 0.0);
    QCOMPARE(draft.points()[1].x, 1.0);
    QVERIFY(draft.endpoint(0));
    QVERIFY(draft.endpoint(1));
    QVERIFY(!draft.slopeBreakLocked(0));
    QVERIFY(!draft.slopeBreakLocked(1));
    QVERIFY(!draft.evaluatedLoading().empty());
    QVERIFY(!draft.evaluatedLoadingCurve().empty());
    QCOMPARE(draft.evaluatedLoadingCurve().size(), grid().x.size());
    QCOMPARE(draft.evaluatedLoading().size(), std::size_t{2});
    QVERIFY(!draft.evaluatedCamber().empty());
    QVERIFY(std::isfinite(draft.summary().deltaLiftCoefficient));
    QVERIFY(std::isfinite(draft.summary().deltaMomentCoefficient));
    verifyMatchesEvaluator(draft);
  }

  void seedlessBaselineStartsWithoutUserNodes() {
    AddedLoadingSplineDraft draft;
    std::string error;
    std::vector<AddedLoadingPoint> baseline;
    for (int index = 0; index <= 20; ++index) {
      const double x = static_cast<double>(index) / 20.0;
      baseline.push_back(
          AddedLoadingPoint{x,
                            std::sin(3.14159265358979323846 * x)});
    }
    QVERIFY2(draft.beginSeedless(baseline, grid(), error), error.c_str());
    QVERIFY(draft.seedless());
    QVERIFY(draft.points().empty());
    QCOMPARE(draft.applyPoints().size(),
             draft.evaluatedLoadingCurve().size());
    QVERIFY(sameLoading(draft.evaluatedLoadingCurve(),
                        draft.evaluatedBaselineLoadingCurve()));
    QVERIFY(draft.addNode(0.5, 1.1, error));
    QCOMPARE(draft.points().size(), std::size_t{1});
    QVERIFY(!sameLoading(draft.evaluatedLoadingCurve(),
                         draft.evaluatedBaselineLoadingCurve()));
    QVERIFY(draft.moveNode(0, 0.4, 1.2, error));
    QCOMPARE(draft.points()[0].x, 0.4);
    QCOMPARE(draft.points()[0].deltaCp, 1.2);
    QVERIFY(draft.removeNode(0, error));
    QVERIFY(draft.points().empty());
    QVERIFY(sameLoading(draft.evaluatedLoadingCurve(),
                        draft.evaluatedBaselineLoadingCurve()));
  }

  void endpointsMoveOnlyVertically() {
    AddedLoadingSplineDraft draft;
    std::string error;
    QVERIFY(draft.begin({{0.0, 0.05}, {0.5, 0.8}, {1.0, -0.02}},
                        grid(), error));
    QVERIFY(draft.moveNode(0, 0.2, 0.1, error));
    QCOMPARE(draft.points()[0].x, 0.0);
    QCOMPARE(draft.points()[0].deltaCp, 0.1);
    QVERIFY(draft.moveNode(2, 0.8, -0.2, error));
    QCOMPARE(draft.points()[2].x, 1.0);
    QCOMPARE(draft.points()[2].deltaCp, -0.2);
    QVERIFY(std::isfinite(draft.summary().deltaLiftCoefficient));
    verifyMatchesEvaluator(draft);
  }

  void addDeleteMinimumSpacingAndEndpointRules() {
    AddedLoadingSplineDraft draft;
    std::string error;
    QVERIFY(draft.beginNeutral(grid(), error));
    QVERIFY(!draft.addNode(0.0, 0.2, error));
    QVERIFY(!draft.addNode(1.0, 0.2, error));
    QVERIFY(!draft.addNode(camberSplineDraftMinimumSpacing * 0.5,
                           0.2, error));
    QVERIFY(draft.addNode(0.5, 0.8, error));
    QCOMPARE(draft.points().size(), std::size_t{3});
    QVERIFY(draft.canRemove(1));
    QVERIFY(!draft.canRemove(0));
    QVERIFY(!draft.canRemove(2));
    QVERIFY(!draft.removeNode(0, error));
    QVERIFY(!draft.removeNode(2, error));
    QVERIFY(draft.removeNode(1, error));
    QCOMPARE(draft.points().size(), std::size_t{2});
    verifyMatchesEvaluator(draft);
  }

  void slopeBreakPairsArePreservedAndYOnly() {
    AddedLoadingSplineDraft draft;
    std::string error;
    QVERIFY(draft.begin({{0.0, 0.0}, {0.4, 0.1}, {0.4, 0.2}, {1.0, 0.0}},
                        grid(), error));
    QVERIFY(draft.slopeBreakLocked(1));
    QVERIFY(draft.slopeBreakLocked(2));
    QVERIFY(!draft.canRemove(1));
    QVERIFY(!draft.canRemove(2));
    QVERIFY(!draft.addNode(0.4, 0.3, error));
    QVERIFY(draft.moveNode(1, 0.6, 0.15, error));
    QCOMPARE(draft.points()[1].x, 0.4);
    QCOMPARE(draft.points()[1].deltaCp, 0.15);
    QVERIFY(draft.moveNode(2, 0.7, 0.25, error));
    QCOMPARE(draft.points()[2].x, 0.4);
    QCOMPARE(draft.points()[2].deltaCp, 0.25);

    auto missingPair = draft.points();
    missingPair.erase(missingPair.begin() + 1);
    QVERIFY(!draft.setControlPoints(missingPair, error));
    auto newPair = draft.points();
    newPair.push_back(AddedLoadingPoint{0.6, 0.0});
    newPair.push_back(AddedLoadingPoint{0.6, 0.1});
    std::stable_sort(newPair.begin(), newPair.end(),
                     [](const AddedLoadingPoint& first,
                        const AddedLoadingPoint& second) {
                       return first.x < second.x;
                     });
    QVERIFY(!draft.setControlPoints(newPair, error));
    verifyMatchesEvaluator(draft);
  }

  void liveEvaluationDragAndUndoMatchTheEvaluator() {
    AddedLoadingSplineDraft draft;
    std::string error;
    QVERIFY(draft.beginNeutral(grid(), error));
    QVERIFY(draft.addNode(0.5, 0.8, error));
    verifyMatchesEvaluator(draft);

    QVERIFY(draft.beginDrag(1));
    QVERIFY(draft.moveNode(1, 0.6, 0.4, error));
    verifyMatchesEvaluator(draft);
    draft.endDrag();
    QVERIFY(draft.dragging() == false);
    QVERIFY(draft.restoreLastDrag());
    QCOMPARE(draft.points()[1].x, 0.5);
    QCOMPARE(draft.points()[1].deltaCp, 0.8);
    verifyMatchesEvaluator(draft);

    QVERIFY(draft.beginDrag(1));
    QVERIFY(draft.moveNode(1, 0.7, 0.2, error));
    QVERIFY(draft.cancelDrag());
    QCOMPARE(draft.points()[1].x, 0.5);
    QCOMPARE(draft.points()[1].deltaCp, 0.8);
    verifyMatchesEvaluator(draft);
  }

  void closeBaselineSpacingIsPreservedButNewCloseGapsAreRejected() {
    AddedLoadingSplineDraft draft;
    std::string error;
    const double x = 0.5;
    const double close = x + camberSplineDraftMinimumSpacing * 0.1;
    QVERIFY(draft.begin({{0.0, 0.0}, {x, 0.1}, {close, 0.2}, {1.0, 0.0}},
                        grid(), error));
    auto points = draft.points();
    QVERIFY(draft.setControlPoints(points, error));

    auto newGap = points;
    newGap[2].x = x + camberSplineDraftMinimumSpacing * 0.05;
    QVERIFY(!draft.setControlPoints(newGap, error));
    verifyMatchesEvaluator(draft);
  }

  void positiveAndNegativeLoadingProduceFiniteSummary() {
    AddedLoadingSplineDraft positive;
    AddedLoadingSplineDraft negative;
    std::string error;
    QVERIFY(positive.begin({{0.0, 0.0}, {0.5, 0.8}, {1.0, 0.0}},
                           grid(), error));
    QVERIFY(negative.begin({{0.0, 0.0}, {0.5, -0.8}, {1.0, 0.0}},
                           grid(), error));
    QVERIFY(std::isfinite(positive.summary().deltaLiftCoefficient));
    QVERIFY(std::isfinite(negative.summary().deltaLiftCoefficient));
    QVERIFY(positive.summary().deltaLiftCoefficient >
            negative.summary().deltaLiftCoefficient);
    verifyMatchesEvaluator(positive);
    verifyMatchesEvaluator(negative);
  }

  void invalidMoveKeepsLastValidEvaluation() {
    AddedLoadingSplineDraft draft;
    std::string error;
    QVERIFY(draft.beginNeutral(grid(), error));
    QVERIFY(draft.addNode(0.5, 0.8, error));
    const auto before = draft.evaluatedLoading();
    const auto beforeSummary = draft.summary();
    QVERIFY(!draft.moveNode(1, 0.5,
                            std::numeric_limits<double>::quiet_NaN(),
                            error));
    QVERIFY(sameLoading(before, draft.evaluatedLoading()));
    QVERIFY(sameSummary(beforeSummary, draft.summary()));
    QCOMPARE(draft.points()[1].deltaCp, 0.8);
  }

  void invalidBaselinesAreRejected() {
    AddedLoadingSplineDraft draft;
    std::string error;
    QVERIFY(!draft.begin({{0.0, 0.0}, {0.5, 0.1}}, grid(), error));
    QVERIFY(!draft.active());
    QVERIFY(!draft.begin({{0.0, 0.0}, {0.0, 0.1}, {1.0, 0.0}},
                         grid(), error));
    QVERIFY(!draft.active());
    QVERIFY(!draft.begin({{0.0, 0.0}, {0.4, 0.1}, {0.4, 0.2},
                          {0.4, 0.3}, {1.0, 0.0}},
                         grid(), error));
    QVERIFY(!draft.active());
  }
};

int runAddedLoadingSplineDraftTests(int argc, char** argv) {
  AddedLoadingSplineDraftTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "AddedLoadingSplineDraftTests.moc"

// End: tests/gui/AddedLoadingSplineDraftTests.cpp
