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

// File: tests/gui/CamberPlotViewTests.cpp
// CDES plot-view contracts: report data, maximum markers, empty states,
// independent y axes and linked x/c ranges for the two staging views.

#include <cmath>
#include <cstddef>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include <QApplication>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QLabel>
#include <QMouseEvent>
#include <QPoint>
#include <QWheelEvent>
#include <QWidget>
#include <QtTest/QTest>

#include "plots/CamberDistributionPlotView.h"
#include "plots/CamberStagingPlotView.h"
#include "qcustomplot.h"

namespace {

using xfoil::CamberDistributionPoint;
using xfoil::CamberExtremum;
using xfoil::CamberStagingKind;
using xfoil::CamberStagingReport;
using xfoil::CamberThicknessReport;
using xfoil::ThicknessDistributionPoint;
using xfoil::gui::CamberDistributionPlotView;
using xfoil::gui::CamberStagingPlotView;

CamberThicknessReport exampleReport() {
  CamberThicknessReport report;
  report.thickness = {
      ThicknessDistributionPoint{0.0, 0.0},
      ThicknessDistributionPoint{0.3, 0.055},
      ThicknessDistributionPoint{0.6, 0.045},
      ThicknessDistributionPoint{1.0, 0.0}};
  report.camber = {
      CamberDistributionPoint{0.0, 0.0},
      CamberDistributionPoint{0.35, -0.018},
      CamberDistributionPoint{0.7, 0.012},
      CamberDistributionPoint{1.0, 0.0}};
  report.maximumHalfThickness = CamberExtremum{0.055, 0.3};
  report.maximumCamber = CamberExtremum{-0.018, 0.35};
  return report;
}

CamberStagingReport camberReport() {
  CamberStagingReport report;
  report.kind = CamberStagingKind::addedCamber;
  report.addedCamber = {{0.0, 0.0}, {0.4, 0.018}, {0.8, -0.006},
                        {1.0, 0.0}};
  return report;
}

CamberStagingReport loadingReport() {
  CamberStagingReport report;
  report.kind = CamberStagingKind::addedLoading;
  report.addedCamber = {{0.0, 0.0}, {0.5, 0.01}, {1.0, 0.0}};
  report.addedLoading = {{0.0, 0.0}, {0.5, 0.8}, {1.0, -0.2}};
  report.loadingSummary = xfoil::AddedLoadingSummary{0.2, -0.05};
  return report;
}

QCustomPlot* plotOf(QWidget& widget, const char* name) {
  QCustomPlot* plot =
      widget.findChild<QCustomPlot*>(QString::fromLatin1(name));
  Q_ASSERT(plot != nullptr);
  return plot;
}

QCPGraph* graphOf(QCustomPlot* plot, const char* name) {
  QCPGraph* graph =
      plot->findChild<QCPGraph*>(QString::fromLatin1(name));
  Q_ASSERT(graph != nullptr);
  return graph;
}

QString labelText(QWidget& widget, const char* name) {
  QLabel* label =
      widget.findChild<QLabel*>(QString::fromLatin1(name));
  Q_ASSERT(label != nullptr);
  return label->text();
}

QPoint centerOf(QCustomPlot* plot) {
  return plot->axisRect()->rect().center();
}

void sendCtrlRight(QWidget* widget, const QPoint& position) {
  QMouseEvent press(QEvent::MouseButtonPress, QPointF(position),
                    QPointF(widget->mapToGlobal(position)),
                    Qt::RightButton, Qt::RightButton,
                    Qt::ControlModifier);
  QApplication::sendEvent(widget, &press);
  QMouseEvent release(QEvent::MouseButtonRelease, QPointF(position),
                      QPointF(widget->mapToGlobal(position)),
                      Qt::RightButton, Qt::NoButton,
                      Qt::ControlModifier);
  QApplication::sendEvent(widget, &release);
}

QPoint pixelOf(QCustomPlot* plot, double x, double y) {
  return QPoint(static_cast<int>(plot->xAxis->coordToPixel(x)),
                static_cast<int>(plot->yAxis->coordToPixel(y)));
}

void sendMouse(QWidget* target, QEvent::Type type, const QPoint& position,
               Qt::MouseButton button, Qt::MouseButtons buttons,
               Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
  QMouseEvent event(type, QPointF(position),
                    QPointF(target->mapToGlobal(position)), button,
                    buttons, modifiers);
  QApplication::sendEvent(target, &event);
}

void sendCtrlLeft(QWidget* target, const QPoint& position) {
  sendMouse(target, QEvent::MouseButtonPress, position, Qt::LeftButton,
            Qt::LeftButton, Qt::ControlModifier);
  sendMouse(target, QEvent::MouseButtonRelease, position, Qt::LeftButton,
            Qt::NoButton, Qt::ControlModifier);
}

void sendAltLeft(QWidget* target, const QPoint& position) {
  sendMouse(target, QEvent::MouseButtonPress, position, Qt::LeftButton,
            Qt::LeftButton, Qt::AltModifier);
  sendMouse(target, QEvent::MouseButtonRelease, position, Qt::LeftButton,
            Qt::NoButton, Qt::AltModifier);
}

}  // namespace

class CamberPlotViewTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void distributionUsesReportDataAndReadableSemantics() {
    CamberDistributionPlotView view;
    view.setReport(exampleReport(), true);

    QCustomPlot* plot = plotOf(view, "camberThicknessPlot");
    QCOMPARE(plot->xAxis->label(), QStringLiteral("x/c"));
    QCOMPARE(plot->yAxis->label(), QStringLiteral("y/c"));
    QVERIFY(!plot->legend->visible());

    QCPGraph* half =
        graphOf(plot, "halfThicknessGraph");
    QCPGraph* camber = graphOf(plot, "camberGraph");
    QCOMPARE(half->dataCount(), 4);
    QCOMPARE(camber->dataCount(), 4);
    QCOMPARE(half->name(), QStringLiteral("Half thickness"));
    QCOMPARE(camber->name(), QStringLiteral("Camber"));
    QVERIFY(half->pen().color().blue() > half->pen().color().red());
    QVERIFY(camber->pen().color().red() > camber->pen().color().blue());
    QCOMPARE(graphOf(plot, "halfThicknessMaximumMarker")->dataCount(), 1);
    QCOMPARE(graphOf(plot, "camberMaximumMarker")->dataCount(), 1);
    QCOMPARE(view.halfThicknessPointCount(), std::size_t{4});
    QCOMPARE(view.camberPointCount(), std::size_t{4});
    QVERIFY(view.hasData());
    QVERIFY(view.findChild<QLabel*>(
                    QStringLiteral("camberThicknessEmptyHint"))
                ->isHidden());

    QVERIFY(plot->xAxis->range().contains(0.0));
    QVERIFY(plot->xAxis->range().contains(1.0));
    QVERIFY(plot->yAxis->range().contains(-0.018));
    QVERIFY(plot->yAxis->range().contains(0.055));

    view.clear();
    QVERIFY(!view.hasData());
    QCOMPARE(half->dataCount(), 0);
    QCOMPARE(camber->dataCount(), 0);
    QVERIFY(plot->xAxis->range().contains(0.0));
    QVERIFY(plot->xAxis->range().contains(1.0));
    QVERIFY(plot->yAxis->range().contains(-0.01));
    QVERIFY(plot->yAxis->range().contains(0.01));
    QVERIFY(!view.findChild<QLabel*>(
                    QStringLiteral("camberThicknessEmptyHint"))
                 ->isHidden());
  }

  void distributionUsesIndependentCanonicalGrids() {
    CamberDistributionPlotView view;
    CamberThicknessReport report = exampleReport();
    report.thickness.pop_back();
    report.camber = {{0.0, 0.0}, {0.5, 0.02}, {1.0, 0.0}};
    report.maximumHalfThickness = CamberExtremum{0.055, 0.3};
    report.maximumCamber = CamberExtremum{0.02, 0.5};
    view.setReport(report, false);
    QCOMPARE(view.halfThicknessPointCount(), std::size_t{3});
    QCOMPARE(view.camberPointCount(), std::size_t{3});
  }

  void addedCamberAndLoadingViewsUseOwningReports() {
    CamberStagingPlotView camber(
        CamberStagingPlotView::Kind::addedCamber);
    CamberStagingPlotView loading(
        CamberStagingPlotView::Kind::addedLoading);

    camber.setReport(camberReport(), true);
    loading.setReport(camberReport(), true);
    QCOMPARE(camber.pointCount(), std::size_t{4});
    QCOMPARE(loading.pointCount(), std::size_t{0});
    QVERIFY(camber.hasData());
    QVERIFY(!loading.hasData());
    QVERIFY(!camber.hasLoadingSummary());
    QVERIFY(!loading.hasLoadingSummary());
    QVERIFY(camber.findChild<QLabel*>(
                    QStringLiteral("addedCamberEmptyHint"))
                ->isHidden());
    QVERIFY(!loading.findChild<QLabel*>(
                    QStringLiteral("addedLoadingEmptyHint"))
                 ->isHidden());
    QCOMPARE(labelText(loading, "addedLoadingEmptyHint"),
             QStringLiteral("No added loading"));

    loading.setReport(loadingReport(), true);
    QCOMPARE(loading.pointCount(), std::size_t{3});
    QVERIFY(loading.hasData());
    QVERIFY(loading.hasLoadingSummary());
    const QString summary =
        labelText(loading, "addedLoadingSummaryLabel");
    QVERIFY(summary.contains(QStringLiteral("CL")));
    QVERIFY(summary.contains(QStringLiteral("CM")));
    QVERIFY(summary.contains(QChar(0x0394)));
    QCOMPARE(loading.findChild<QCustomPlot*>(
                     QStringLiteral("addedLoadingPlot"))
                 ->yAxis->label(),
             QStringLiteral("\u0394Cp"));

    camber.setReport(loadingReport(), true);
    QCOMPARE(camber.pointCount(), std::size_t{3});
    QCOMPARE(camber.findChild<QCustomPlot*>(
                     QStringLiteral("addedCamberPlot"))
                 ->yAxis->label(),
             QStringLiteral("Added camber y/c"));

    loading.clear();
    QVERIFY(!loading.hasData());
    QVERIFY(!loading.hasLoadingSummary());
    QVERIFY(!loading.findChild<QLabel*>(
                    QStringLiteral("addedLoadingEmptyHint"))
                 ->isHidden());
  }

  void ctrlRightTogglesSampleMarkersOnRightPlots() {
    CamberDistributionPlotView distribution;
    distribution.resize(640, 320);
    distribution.setReport(exampleReport(), true);
    distribution.show();
    QCoreApplication::processEvents();

    QCustomPlot* distributionPlot =
        plotOf(distribution, "camberThicknessPlot");
    QCPGraph* half =
        graphOf(distributionPlot, "halfThicknessGraph");
    QCPGraph* camber = graphOf(distributionPlot, "camberGraph");
    QCOMPARE(half->scatterStyle().shape(), QCPScatterStyle::ssNone);
    QCOMPARE(camber->scatterStyle().shape(), QCPScatterStyle::ssNone);
    const QCPRange xBefore = distributionPlot->xAxis->range();
    sendCtrlRight(distributionPlot, centerOf(distributionPlot));
    QCOMPARE(half->scatterStyle().shape(), QCPScatterStyle::ssCircle);
    QCOMPARE(camber->scatterStyle().shape(), QCPScatterStyle::ssCircle);
    QCOMPARE(half->scatterStyle().pen().color(),
             half->pen().color());
    QCOMPARE(camber->scatterStyle().pen().color(),
             camber->pen().color());
    QCOMPARE(distributionPlot->xAxis->range().lower, xBefore.lower);
    QCOMPARE(distributionPlot->xAxis->range().upper, xBefore.upper);
    sendCtrlRight(distributionPlot, centerOf(distributionPlot));
    QCOMPARE(half->scatterStyle().shape(), QCPScatterStyle::ssNone);
    QCOMPARE(camber->scatterStyle().shape(), QCPScatterStyle::ssNone);

    CamberStagingPlotView staging(
        CamberStagingPlotView::Kind::addedCamber);
    staging.resize(640, 320);
    staging.setReport(camberReport(), true);
    staging.show();
    QCoreApplication::processEvents();
    QCustomPlot* stagingPlot =
        plotOf(staging, "addedCamberPlot");
    QCPGraph* graph = graphOf(stagingPlot, "addedCamberGraph");
    QCOMPARE(graph->scatterStyle().shape(), QCPScatterStyle::ssNone);
    sendCtrlRight(stagingPlot, centerOf(stagingPlot));
    QCOMPARE(graph->scatterStyle().shape(), QCPScatterStyle::ssCircle);
    QCOMPARE(graph->scatterStyle().pen().color(),
             graph->pen().color());
    sendCtrlRight(stagingPlot, centerOf(stagingPlot));
    QCOMPARE(graph->scatterStyle().shape(), QCPScatterStyle::ssNone);

    CamberStagingPlotView loading(
        CamberStagingPlotView::Kind::addedLoading);
    loading.resize(640, 320);
    loading.setReport(loadingReport(), true);
    loading.show();
    QCoreApplication::processEvents();
    QCustomPlot* loadingPlot =
        plotOf(loading, "addedLoadingPlot");
    QCPGraph* loadingGraph =
        graphOf(loadingPlot, "addedLoadingGraph");
    QCOMPARE(loadingGraph->scatterStyle().shape(),
             QCPScatterStyle::ssNone);
    sendCtrlRight(loadingPlot, centerOf(loadingPlot));
    QCOMPARE(loadingGraph->scatterStyle().shape(),
             QCPScatterStyle::ssCircle);
    sendCtrlRight(loadingPlot, centerOf(loadingPlot));
    QCOMPARE(loadingGraph->scatterStyle().shape(),
             QCPScatterStyle::ssNone);
  }

  void stagingViewsKeepIndependentXRange() {
    CamberStagingPlotView camber(
        CamberStagingPlotView::Kind::addedCamber);
    CamberStagingPlotView loading(
        CamberStagingPlotView::Kind::addedLoading);
    camber.setReport(camberReport(), false);
    loading.setReport(loadingReport(), false);
    camber.setXRange(0.2, 0.8);
    QCoreApplication::processEvents();
    QCOMPARE(camber.xRangeLower(), 0.2);
    QCOMPARE(camber.xRangeUpper(), 0.8);
    QVERIFY(loading.xRangeLower() != 0.2 ||
            loading.xRangeUpper() != 0.8);
    loading.setXRange(0.1, 0.6);
    QCoreApplication::processEvents();
    QCOMPARE(camber.xRangeLower(), 0.2);
    QCOMPARE(camber.xRangeUpper(), 0.8);
    QCOMPARE(loading.xRangeLower(), 0.1);
    QCOMPARE(loading.xRangeUpper(), 0.6);
  }

  void draftViewShowsBaselineEditedAndLockedNodes() {
    CamberStagingPlotView view(
        CamberStagingPlotView::Kind::addedCamber);
    view.resize(640, 320);
    view.show();
    QCoreApplication::processEvents();
    view.setDraft({{0.0, 0.0}, {0.5, 0.01}, {1.0, 0.0}},
                  {{0.0, 0.0}, {0.5, 0.02}, {1.0, 0.0}},
                  {{0.0, 0.0}, {0.4, 0.01}, {0.4, 0.02}, {1.0, 0.0}},
                  {false, true, true, false}, 1, true);
    QCustomPlot* plot = plotOf(view, "addedCamberPlot");
    QVERIFY(!graphOf(plot, "addedCamberGraph")->visible());
    QVERIFY(graphOf(plot, "addedCamberBaselineGraph")->visible());
    QVERIFY(graphOf(plot, "addedCamberEditedGraph")->visible());
    QCOMPARE(graphOf(plot, "addedCamberBaselineGraph")->dataCount(), 3);
    QCOMPARE(graphOf(plot, "addedCamberEditedGraph")->dataCount(), 3);
    QCOMPARE(graphOf(plot, "addedCamberNodeGraph")->dataCount(), 2);
    QCOMPARE(graphOf(plot, "addedCamberSlopeBreakGraph")->dataCount(), 2);
    QCOMPARE(graphOf(plot, "addedCamberActiveNodeGraph")->dataCount(), 1);
    QLabel* legend =
        view.findChild<QLabel*>(
            QStringLiteral("addedCamberDraftLegendLabel"));
    QVERIFY(legend != nullptr);
    QVERIFY(legend->isVisible());
    QVERIFY(legend->text().contains(QStringLiteral("Baseline")));
    QVERIFY(legend->text().contains(QStringLiteral("Slope break")));
    view.clearDraft();
    QVERIFY(graphOf(plot, "addedCamberGraph")->visible());
    QVERIFY(!graphOf(plot, "addedCamberBaselineGraph")->visible());
  }

  void draftViewCtrlAddAltDeleteAndAppliedComparison() {
    CamberStagingPlotView view(
        CamberStagingPlotView::Kind::addedCamber);
    view.resize(640, 320);
    view.show();
    QCoreApplication::processEvents();
    std::optional<double> addedX;
    std::optional<double> addedY;
    std::optional<std::size_t> deleted;
    view.setDraftAddCallback(
        [&addedX, &addedY](double x, double y) {
          addedX = x;
          addedY = y;
          return true;
        });
    view.setDraftDeleteCallback([&deleted](std::size_t index) {
      deleted = index;
      return true;
    });
    view.setDraftEditingEnabled(true);
    view.setDraft({{0.0, 0.0}, {0.5, 0.01}, {1.0, 0.0}},
                  {{0.0, 0.0}, {0.5, 0.01}, {0.6, 0.02}, {1.0, 0.0}},
                  {{0.0, 0.0}, {0.2, 0.005}, {0.5, 0.01}, {0.8, 0.005},
                   {1.0, 0.0}},
                  {false, false, false, false, false}, std::nullopt, true);
    QCustomPlot* plot = plotOf(view, "addedCamberPlot");
    sendCtrlLeft(plot, pixelOf(plot, 0.6, 0.02));
    QVERIFY(addedX.has_value());
    QVERIFY(addedY.has_value());
    QVERIFY(std::abs(*addedX - 0.6) < 1.0e-2);
    QVERIFY(std::abs(*addedY - 0.02) < 1.0e-2);
    sendAltLeft(plot, pixelOf(plot, 0.2, 0.005));
    QVERIFY(deleted.has_value());
    QCOMPARE(*deleted, std::size_t{1});

    view.setAppliedComparison(
        {{0.0, 0.0}, {0.5, 0.02}, {1.0, 0.0}},
        {{0.0, 0.0}, {0.5, 0.01}, {1.0, 0.0}},
        {{0.0, 0.0}, {0.5, 0.02}, {1.0, 0.0}}, true);
    QVERIFY(!graphOf(plot, "addedCamberGraph")->visible());
    QVERIFY(graphOf(plot, "addedCamberEditedGraph")->visible());
    QVERIFY(graphOf(plot, "addedCamberComparisonGraph")->visible());
    QVERIFY(graphOf(plot, "addedCamberAppliedNodeGraph")->visible());
    view.clearAppliedComparison();
    QVERIFY(graphOf(plot, "addedCamberGraph")->visible());
    QVERIFY(!graphOf(plot, "addedCamberComparisonGraph")->visible());
  }
};

int runCamberPlotViewTests(int argc, char** argv) {
  CamberPlotViewTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "CamberPlotViewTests.moc"

// End: tests/gui/CamberPlotViewTests.cpp
