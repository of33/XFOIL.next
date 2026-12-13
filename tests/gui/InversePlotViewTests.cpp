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

// File: tests/gui/InversePlotViewTests.cpp
// Inverse Q/difference plot contracts: semantics, exact grid matching,
// segment zone, empty states and linked x ranges.

#include <cmath>
#include <cstddef>
#include <vector>

#include <QApplication>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QLabel>
#include <QPoint>
#include <QWidget>
#include <QtTest/QTest>

#include "plots/InversePlotView.h"
#include "qcustomplot.h"

namespace {

using xfoil::InverseDistributionSnapshot;
using xfoil::InverseTargetDistribution;
using xfoil::InverseTargetPoint;
using xfoil::InverseTargetSegment;
using xfoil::gui::InversePlotAxisLink;
using xfoil::gui::InversePlotView;

InverseTargetDistribution distribution(
    const std::vector<double>& x, const std::vector<double>& q) {
  InverseTargetDistribution result;
  result.points.reserve(x.size());
  for (std::size_t index = 0; index < x.size(); ++index) {
    result.points.push_back(InverseTargetPoint{x[index], q[index]});
  }
  return result;
}

InverseDistributionSnapshot exampleSnapshot() {
  InverseDistributionSnapshot snapshot;
  snapshot.current = distribution({0.0, 0.25, 0.5, 1.0},
                                  {0.0, 0.9, 0.7, 0.1});
  snapshot.target = distribution({0.0, 0.25, 0.5, 1.0},
                                 {0.0, 1.0, 0.8, 0.2});
  return snapshot;
}

QCustomPlot* plotOf(QWidget& view, const QString& name) {
  QCustomPlot* plot = view.findChild<QCustomPlot*>(name);
  return plot;
}

QCPGraph* graphOf(QCustomPlot* plot, const QString& name) {
  return plot->findChild<QCPGraph*>(name);
}

QCPItemRect* segmentOf(QCustomPlot* plot) {
  return plot->findChild<QCPItemRect*>(
      QStringLiteral("inverseTargetSegmentZone"));
}

}  // namespace

class InversePlotViewTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void distributionUsesNormalizedArcLengthAndQ() {
    InversePlotView view(InversePlotView::Kind::distribution);
    view.setSnapshot(exampleSnapshot(), false, InverseTargetSegment{},
                     true);

    QCustomPlot* plot = plotOf(view, QStringLiteral("inverseDistributionPlot"));
    QVERIFY(plot != nullptr);
    QCOMPARE(plot->xAxis->label(),
             QStringLiteral("Normalized arc length S/S(N)"));
    QCOMPARE(plot->yAxis->label(), QStringLiteral("Incompr. velocity ratio (Q)"));
    QVERIFY(!plot->legend->visible());

    QCPGraph* current = graphOf(plot, QStringLiteral("inverseCurrentGraph"));
    QCPGraph* target = graphOf(plot, QStringLiteral("inverseTargetGraph"));
    QVERIFY(current != nullptr);
    QVERIFY(target != nullptr);
    QCOMPARE(current->dataCount(), 4);
    QCOMPARE(target->dataCount(), 4);
    QVERIFY(current->visible());
    QVERIFY(target->visible());
    QVERIFY(current->pen().color().blue() > current->pen().color().red());
    QVERIFY(target->pen().color().red() > target->pen().color().blue());

    const auto data = current->data();
    QCOMPARE(data->at(1)->key, 0.25);
    QCOMPARE(data->at(1)->value, 0.9);

    QCOMPARE(view.currentPointCount(), std::size_t{4});
    QCOMPARE(view.targetPointCount(), std::size_t{4});
    QVERIFY(view.hasData());
    QVERIFY(!view.hasGridMismatch());
    QVERIFY(!view.segmentVisible());
  }

  void differenceIsTargetMinusCurrentOnMatchingGrid() {
    InverseDistributionSnapshot snapshot;
    snapshot.current = distribution({0.0, 0.5, 1.0}, {0.0, 0.5, 0.1});
    snapshot.target = distribution({0.0, 0.5, 1.0}, {0.0, 0.8, 0.2});

    InversePlotView view(InversePlotView::Kind::difference);
    view.setSnapshot(snapshot, false, InverseTargetSegment{}, true);

    QCustomPlot* plot = plotOf(view, QStringLiteral("inverseDifferencePlot"));
    QVERIFY(plot != nullptr);
    QCOMPARE(plot->yAxis->label(),
             QStringLiteral("\u0394 velocity ratio (Q)"));
    QCPGraph* difference =
        graphOf(plot, QStringLiteral("inverseDifferenceGraph"));
    QVERIFY(difference != nullptr);
    QCOMPARE(difference->dataCount(), 3);
    const auto data = difference->data();
    QCOMPARE(data->at(0)->value, 0.0);
    QVERIFY(std::abs(data->at(1)->value - 0.3) < 1e-12);
    QVERIFY(std::abs(data->at(2)->value - 0.1) < 1e-12);
    QVERIFY(view.hasData());
    QVERIFY(!view.hasGridMismatch());
  }

  void differenceReportsExactGridMismatch() {
    InverseDistributionSnapshot snapshot;
    snapshot.current = distribution({0.0, 0.4, 1.0}, {0.0, 0.5, 0.1});
    snapshot.target = distribution({0.0, 0.5, 1.0}, {0.0, 0.8, 0.2});

    InversePlotView view(InversePlotView::Kind::difference);
    view.setSnapshot(snapshot, false, InverseTargetSegment{}, true);

    QVERIFY(view.hasGridMismatch());
    QVERIFY(!view.hasData());
    QCustomPlot* plot = plotOf(view, QStringLiteral("inverseDifferencePlot"));
    QCPGraph* difference =
        graphOf(plot, QStringLiteral("inverseDifferenceGraph"));
    QCOMPARE(difference->dataCount(), 0);
    QLabel* hint = view.findChild<QLabel*>(
        QStringLiteral("inverseDifferenceEmptyHint"));
    QVERIFY(hint != nullptr);
    QVERIFY(!hint->isHidden());
    QCOMPARE(hint->text(),
             QStringLiteral("Target and current grids differ"));
  }

  void segmentZoneUsesTargetIndicesAndHonoursBounds() {
    InversePlotView view(InversePlotView::Kind::distribution);
    view.setSnapshot(exampleSnapshot(), true,
                     InverseTargetSegment{1, 2}, true);
    QVERIFY(view.segmentVisible());

    QCustomPlot* plot = plotOf(view, QStringLiteral("inverseDistributionPlot"));
    QCPItemRect* zone = segmentOf(plot);
    QVERIFY(zone != nullptr);
    QVERIFY(zone->visible());
    QCOMPARE(zone->topLeft->key(), 0.25);
    QCOMPARE(zone->bottomRight->key(), 0.5);

    view.setSnapshot(exampleSnapshot(), true,
                     InverseTargetSegment{2, 1}, true);
    QVERIFY(!view.segmentVisible());
    QVERIFY(!zone->visible());

    view.setSnapshot(exampleSnapshot(), true,
                     InverseTargetSegment{0, 9}, true);
    QVERIFY(!view.segmentVisible());

    view.setSnapshot(exampleSnapshot(), false, InverseTargetSegment{},
                     true);
    QVERIFY(!view.segmentVisible());
  }

  void axisLinkKeepsXRangeTogether() {
    InversePlotView distributionView(InversePlotView::Kind::distribution);
    InversePlotView differenceView(InversePlotView::Kind::difference);
    InversePlotAxisLink link(&distributionView, &differenceView);

    const InverseDistributionSnapshot snapshot = exampleSnapshot();
    distributionView.setSnapshot(snapshot, false, InverseTargetSegment{},
                                 true);
    differenceView.setSnapshot(snapshot, false, InverseTargetSegment{},
                               true);
    link.fitBoth();

    QCOMPARE(distributionView.xRangeLower(),
             differenceView.xRangeLower());
    QCOMPARE(distributionView.xRangeUpper(),
             differenceView.xRangeUpper());

    distributionView.setXRange(0.2, 0.8);
    QCOMPARE(differenceView.xRangeLower(), 0.2);
    QCOMPARE(differenceView.xRangeUpper(), 0.8);
  }

  void ctrlRightTogglesSupportMarkers() {
    InversePlotView view(InversePlotView::Kind::distribution);
    view.resize(500, 400);
    view.show();
    view.setSnapshot(exampleSnapshot(), false, InverseTargetSegment{},
                     true);
    QCoreApplication::processEvents();
    QCustomPlot* plot = plotOf(view, QStringLiteral("inverseDistributionPlot"));
    QCPGraph* current = graphOf(plot, QStringLiteral("inverseCurrentGraph"));
    QCPGraph* target = graphOf(plot, QStringLiteral("inverseTargetGraph"));
    QVERIFY(current != nullptr);
    QVERIFY(target != nullptr);
    QCOMPARE(current->scatterStyle().shape(), QCPScatterStyle::ssNone);
    QCOMPARE(target->scatterStyle().shape(), QCPScatterStyle::ssNone);

    const QPoint center(plot->width() / 2, plot->height() / 2);
    QTest::mouseClick(plot, Qt::RightButton, Qt::ControlModifier, center);
    QVERIFY(view.sampleMarkersEnabled());
    QVERIFY(current->scatterStyle().shape() != QCPScatterStyle::ssNone);
    QVERIFY(target->scatterStyle().shape() != QCPScatterStyle::ssNone);

    QTest::mouseClick(plot, Qt::RightButton, Qt::ControlModifier, center);
    QVERIFY(!view.sampleMarkersEnabled());
    QCOMPARE(current->scatterStyle().shape(), QCPScatterStyle::ssNone);
    QCOMPARE(target->scatterStyle().shape(), QCPScatterStyle::ssNone);
  }

  void emptyViewShowsNoInverseData() {
    InversePlotView view(InversePlotView::Kind::distribution);
    QVERIFY(!view.hasData());
    QLabel* hint = view.findChild<QLabel*>(
        QStringLiteral("inverseDistributionEmptyHint"));
    QVERIFY(hint != nullptr);
    QVERIFY(!hint->isHidden());
    QCOMPARE(hint->text(), QStringLiteral("No inverse data"));
  }
};

int runInversePlotViewTests(int argc, char** argv) {
  InversePlotViewTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "InversePlotViewTests.moc"

// End: tests/gui/InversePlotViewTests.cpp
