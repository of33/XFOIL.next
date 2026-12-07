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

// File: tests/gui/InverseCpPlotViewTests.cpp
// Cp plot contracts: four current/target curves with -Cp on the visible axis,
// Cp_target - Cp_current difference without negation, exact-grid and union-grid
// comparison, segment zone, empty state and linked x ranges.

#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>
#include <vector>

#include <QApplication>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QLabel>
#include <QWidget>
#include <QtTest/QTest>

#include "plots/InverseCpPlotView.h"
#include "qcustomplot.h"

namespace {

using xfoil::InverseCpPoint;
using xfoil::InverseCpTarget;
using xfoil::gui::InverseCpPlotAxisLink;
using xfoil::gui::InverseCpPlotView;

std::vector<InverseCpPoint> curve(
    std::initializer_list<std::pair<double, double>> values) {
  std::vector<InverseCpPoint> points;
  points.reserve(values.size());
  for (const auto& value : values) {
    points.push_back(InverseCpPoint{value.first, value.second});
  }
  return points;
}

InverseCpTarget target(
    std::initializer_list<std::pair<double, double>> upper,
    std::initializer_list<std::pair<double, double>> lower) {
  InverseCpTarget value;
  value.upper = curve(upper);
  value.lower = curve(lower);
  return value;
}

QCustomPlot* plotOf(QWidget& view, const QString& name) {
  return view.findChild<QCustomPlot*>(name);
}

QCPGraph* graphOf(QCustomPlot* plot, const QString& name) {
  return plot->findChild<QCPGraph*>(name);
}

QCPItemRect* segmentOf(QCustomPlot* plot) {
  return plot->findChild<QCPItemRect*>(
      QStringLiteral("inverseCpTargetSegmentZone"));
}

}  // namespace

class InverseCpPlotViewTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void distributionUsesXAndNegatedCpOnlyOnTheAxis() {
    const InverseCpTarget current = target(
        {{0.0, -0.5}, {0.5, -1.0}, {1.0, 0.0}},
        {{0.0, -0.2}, {0.5, 0.3}, {1.0, 0.1}});
    const InverseCpTarget desired = target(
        {{0.0, -0.4}, {0.5, -0.9}, {1.0, 0.1}},
        {{0.0, -0.1}, {0.5, 0.4}, {1.0, 0.2}});

    InverseCpPlotView view(InverseCpPlotView::Kind::distribution);
    view.setSnapshot(current, desired, false, 0.0, 0.0, true);

    QCustomPlot* plot =
        plotOf(view, QStringLiteral("inverseCpDistributionPlot"));
    QVERIFY(plot != nullptr);
    QCOMPARE(plot->xAxis->label(), QStringLiteral("x/c"));
    QCOMPARE(plot->yAxis->label(), QStringLiteral("-Cp"));
    QVERIFY(!plot->legend->visible());

    QCPGraph* currentUpper =
        graphOf(plot, QStringLiteral("inverseCpCurrentUpperGraph"));
    QCPGraph* currentLower =
        graphOf(plot, QStringLiteral("inverseCpCurrentLowerGraph"));
    QCPGraph* targetUpper =
        graphOf(plot, QStringLiteral("inverseCpTargetUpperGraph"));
    QCPGraph* targetLower =
        graphOf(plot, QStringLiteral("inverseCpTargetLowerGraph"));
    QVERIFY(currentUpper != nullptr);
    QVERIFY(currentLower != nullptr);
    QVERIFY(targetUpper != nullptr);
    QVERIFY(targetLower != nullptr);
    QCOMPARE(currentUpper->dataCount(), 3);
    QCOMPARE(targetLower->dataCount(), 3);
    QVERIFY(currentUpper->visible());
    QVERIFY(targetUpper->visible());

    // The visible y axis negates Cp; the stored Cp is not changed.
    const auto upperData = currentUpper->data();
    QCOMPARE(upperData->at(0)->key, 0.0);
    QCOMPARE(upperData->at(0)->value, 0.5);
    QCOMPARE(upperData->at(1)->value, 1.0);
    QCOMPARE(targetUpper->data()->at(1)->value, 0.9);
    QCOMPARE(currentLower->data()->at(1)->value, -0.3);

    QCOMPARE(currentUpper->pen().style(), Qt::SolidLine);
    QCOMPARE(targetUpper->pen().style(), Qt::DashLine);
    QVERIFY(currentUpper->pen().color().blue() >
            currentUpper->pen().color().red());
    QVERIFY(currentLower->pen().color().red() >
            currentLower->pen().color().blue());

    QCOMPARE(view.currentPointCount(), std::size_t{3});
    QCOMPARE(view.targetPointCount(), std::size_t{3});
    QVERIFY(view.hasData());
    QVERIFY(view.hasTargetData());
    QVERIFY(!view.hasDifferenceData());
    QVERIFY(!view.hasGridMismatch());
    QVERIFY(!view.segmentVisible());
  }

  void differenceIsTargetMinusCurrentWithoutNegation() {
    const InverseCpTarget current = target(
        {{0.0, -0.5}, {0.5, -1.0}, {1.0, 0.0}},
        {{0.0, -0.2}, {0.5, 0.3}, {1.0, 0.1}});
    const InverseCpTarget desired = target(
        {{0.0, -0.4}, {0.5, -0.9}, {1.0, 0.1}},
        {{0.0, -0.3}, {0.5, 0.2}, {1.0, 0.0}});

    InverseCpPlotView view(InverseCpPlotView::Kind::difference);
    view.setSnapshot(current, desired, false, 0.0, 0.0, true);

    QCustomPlot* plot =
        plotOf(view, QStringLiteral("inverseCpDifferencePlot"));
    QVERIFY(plot != nullptr);
    QCOMPARE(plot->yAxis->label(),
             QStringLiteral("Target Cp - Current Cp"));
    QCPGraph* upper =
        graphOf(plot, QStringLiteral("inverseCpDifferenceUpperGraph"));
    QCPGraph* lower =
        graphOf(plot, QStringLiteral("inverseCpDifferenceLowerGraph"));
    QVERIFY(upper != nullptr);
    QVERIFY(lower != nullptr);
    QCOMPARE(upper->dataCount(), 3);
    QCOMPARE(lower->dataCount(), 3);
    QCOMPARE(upper->data()->at(0)->value, 0.1);
    QCOMPARE(upper->data()->at(1)->value, 0.1);
    QCOMPARE(lower->data()->at(0)->value, -0.1);
    QCOMPARE(lower->data()->at(1)->value, -0.1);
    QVERIFY(view.hasData());
    QVERIFY(view.hasDifferenceData());
    QVERIFY(!view.hasGridMismatch());
  }

  void differenceUsesTheExactXUnionForDifferentGrids() {
    InverseCpTarget current;
    current.upper = curve({{0.0, 0.5}, {0.5, 0.5}, {1.0, 0.5}});
    current.lower = curve({{0.0, 0.2}, {0.5, 0.2}, {1.0, 0.2}});
    InverseCpTarget desired;
    desired.upper = curve(
        {{0.0, -0.5}, {0.25, 0.0}, {0.75, 1.0}, {1.0, -0.5}});
    desired.lower = curve(
        {{0.0, 0.0}, {0.25, 0.3}, {0.75, 0.4}, {1.0, 0.0}});

    InverseCpPlotView view(InverseCpPlotView::Kind::difference);
    view.setSnapshot(current, desired, false, 0.0, 0.0, true);

    QCustomPlot* plot =
        plotOf(view, QStringLiteral("inverseCpDifferencePlot"));
    QVERIFY(plot != nullptr);
    QCPGraph* upper =
        graphOf(plot, QStringLiteral("inverseCpDifferenceUpperGraph"));
    QCPGraph* lower =
        graphOf(plot, QStringLiteral("inverseCpDifferenceLowerGraph"));
    QVERIFY(upper != nullptr);
    QVERIFY(lower != nullptr);
    QCOMPARE(upper->dataCount(), 5);
    QCOMPARE(lower->dataCount(), 5);
    const auto upperData = upper->data();
    const auto lowerData = lower->data();
    // x = 0.25: target 0.0 - current 0.5 = -0.5
    QCOMPARE(upperData->at(1)->key, 0.25);
    QCOMPARE(upperData->at(1)->value, -0.5);
    // x = 0.75: target 1.0 - current 0.5 = +0.5 (no -Cp negation)
    QCOMPARE(upperData->at(3)->key, 0.75);
    QCOMPARE(upperData->at(3)->value, 0.5);
    // x = 0.25: target 0.3 - current 0.2 = 0.1
    QCOMPARE(lowerData->at(1)->value, 0.1);
    QVERIFY(!view.hasGridMismatch());
    QVERIFY(view.hasDifferenceData());
  }

  void incompatibleGridsShowNeutralHint() {
    InverseCpTarget current = target({{0.0, -0.5}, {1.0, 0.0}},
                                     {{0.0, -0.2}, {1.0, 0.1}});
    InverseCpTarget desired = target({{0.0, -0.4}, {0.5, -0.9}, {1.0, 0.1}},
                                     {});
    InverseCpPlotView view(InverseCpPlotView::Kind::difference);
    view.setSnapshot(current, desired, false, 0.0, 0.0, true);

    QVERIFY(!view.hasData());
    QVERIFY(view.hasGridMismatch());
    QLabel* hint = view.findChild<QLabel*>(
        QStringLiteral("inverseCpDifferenceEmptyHint"));
    QVERIFY(hint != nullptr);
    QCOMPARE(hint->text(),
             QStringLiteral("Current and target Cp grids are incompatible"));
  }

  void segmentZoneUsesTheClosedXRange() {
    const InverseCpTarget current = target(
        {{0.0, -0.5}, {0.5, -1.0}, {1.0, 0.0}},
        {{0.0, -0.2}, {0.5, 0.3}, {1.0, 0.1}});
    InverseCpPlotView view(InverseCpPlotView::Kind::distribution);
    view.setSnapshot(current, current, true, 0.3, 0.7, true);
    QVERIFY(view.segmentVisible());

    QCustomPlot* plot =
        plotOf(view, QStringLiteral("inverseCpDistributionPlot"));
    QVERIFY(plot != nullptr);
    QCPItemRect* zone = segmentOf(plot);
    QVERIFY(zone != nullptr);
    QVERIFY(zone->visible());
    QCOMPARE(zone->topLeft->coords().x(), 0.3);
    QCOMPARE(zone->bottomRight->coords().x(), 0.7);

    view.setSnapshot(current, current, true, 0.4,
                     std::numeric_limits<double>::quiet_NaN(), true);
    QVERIFY(!view.segmentVisible());
  }

  void emptyStateHasNoDataAndNoDummyCurves() {
    InverseCpPlotView view(InverseCpPlotView::Kind::distribution);
    QVERIFY(!view.hasData());
    QVERIFY(!view.hasTargetData());
    QVERIFY(!view.segmentVisible());
    QCustomPlot* plot =
        plotOf(view, QStringLiteral("inverseCpDistributionPlot"));
    QVERIFY(plot != nullptr);
    QLabel* hint = view.findChild<QLabel*>(
        QStringLiteral("inverseCpDistributionEmptyHint"));
    QVERIFY(hint != nullptr);
    QCOMPARE(hint->text(), QStringLiteral("No Cp data"));
    QCOMPARE(view.xRangeLower(), 0.0);
    QCOMPARE(view.xRangeUpper(), 1.0);

    view.clear();
    QVERIFY(!view.hasData());
  }

  void sampleMarkersToggleChangesAllCurves() {
    const InverseCpTarget current = target(
        {{0.0, -0.5}, {0.5, -1.0}, {1.0, 0.0}},
        {{0.0, -0.2}, {0.5, 0.3}, {1.0, 0.1}});
    InverseCpPlotView view(InverseCpPlotView::Kind::distribution);
    view.setSnapshot(current, current, false, 0.0, 0.0, true);
    QVERIFY(!view.sampleMarkersEnabled());
    view.setSampleMarkersEnabled(true);
    QVERIFY(view.sampleMarkersEnabled());
    QCustomPlot* plot =
        plotOf(view, QStringLiteral("inverseCpDistributionPlot"));
    QVERIFY(plot != nullptr);
    QCPGraph* graph =
        graphOf(plot, QStringLiteral("inverseCpCurrentUpperGraph"));
    QVERIFY(graph != nullptr);
    QVERIFY(graph->scatterStyle().shape() != QCPScatterStyle::ssNone);
    view.setSampleMarkersEnabled(false);
    QVERIFY(graph->scatterStyle().shape() == QCPScatterStyle::ssNone);
  }

  void fitUsesZeroToOneXAndCoversAllCurves() {
    const InverseCpTarget current = target(
        {{0.0, -0.5}, {0.5, -1.0}, {1.0, 0.0}},
        {{0.0, -0.2}, {0.5, 0.3}, {1.0, 0.1}});
    InverseCpPlotView view(InverseCpPlotView::Kind::distribution);
    view.setSnapshot(current, current, false, 0.0, 0.0, true);
    QCOMPARE(view.xRangeLower(), 0.0);
    QCOMPARE(view.xRangeUpper(), 1.0);
    QVERIFY(view.yRangeLower() < -0.3);
    QVERIFY(view.yRangeUpper() > 1.0);
  }

  void axisLinkPropagatesXRange() {
    const InverseCpTarget current = target(
        {{0.0, -0.5}, {0.5, -1.0}, {1.0, 0.0}},
        {{0.0, -0.2}, {0.5, 0.3}, {1.0, 0.1}});
    InverseCpPlotView first(InverseCpPlotView::Kind::distribution);
    InverseCpPlotView second(InverseCpPlotView::Kind::difference);
    first.setSnapshot(current, current, false, 0.0, 0.0, true);
    second.setSnapshot(current, current, false, 0.0, 0.0, true);
    InverseCpPlotAxisLink link(&first, &second);
    first.setXRange(0.2, 0.8);
    QCOMPARE(second.xRangeLower(), 0.2);
    QCOMPARE(second.xRangeUpper(), 0.8);
    link.fitBoth();
    QCOMPARE(first.xRangeLower(), 0.0);
    QCOMPARE(first.xRangeUpper(), 1.0);
    QCOMPARE(second.xRangeLower(), 0.0);
    QCOMPARE(second.xRangeUpper(), 1.0);
  }
};

int runInverseCpPlotViewTests(int argc, char** argv) {
  InverseCpPlotViewTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "InverseCpPlotViewTests.moc"

// End: tests/gui/InverseCpPlotViewTests.cpp
