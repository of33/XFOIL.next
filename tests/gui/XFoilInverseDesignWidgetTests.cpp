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

// File: tests/gui/XFoilInverseDesignWidgetTests.cpp
// INV-4 shell contracts: atomic setup, two independent modes, mode switch
// without transfer/reset, reset of the active mode only, view-only source
// overlay and a compact workspace bar.

#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QFrame>
#include <QGuiApplication>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSplitter>
#include <QTabWidget>
#include <QWidget>
#include <QtTest/QTest>

#include "xfoil/SessionOptions.h"
#include "xfoil/core/geometry/Naca.h"
#include "xfoil/geometry/AirfoilGeometry.h"
#include "xfoil/gui/XFoilInverseDesignWidget.h"
#include "plots/GeometryDesignPlotView.h"
#include "qcustomplot.h"
#include "plots/InverseCpPlotView.h"
#include "plots/InversePlotView.h"

namespace {

using xfoil::PanelingOptions;
using xfoil::Point2D;
using xfoil::geometry::AirfoilGeometry;
using xfoil::gui::InverseDesignMode;
using xfoil::gui::InverseDesignWorkflowSetup;
using xfoil::gui::XFoilInverseDesignWidget;

AirfoilGeometry makeNaca(int designation, bool sharpTrailingEdge = false) {
  const auto result =
      xfoil::core::geometry::nacaAirfoil(designation, sharpTrailingEdge, 123);
  if (result.isErr()) {
    throw std::runtime_error("NACA geometry creation failed");
  }
  const auto& buffer = result.value().buffer;
  std::vector<Point2D> points;
  points.reserve(buffer.x.size());
  for (std::size_t index = 0; index < buffer.x.size(); ++index) {
    points.push_back(Point2D{buffer.x[index], buffer.y[index]});
  }
  AirfoilGeometry geometry;
  if (!geometry.assign(buffer.name, points).success()) {
    throw std::runtime_error("AirfoilGeometry assignment failed");
  }
  return geometry;
}

InverseDesignWorkflowSetup setupFor(const AirfoilGeometry& geometry,
                                    double alphaDegrees = 4.0) {
  InverseDesignWorkflowSetup setup;
  setup.geometry = geometry;
  setup.paneling = PanelingOptions{};
  setup.mixedInverseAlphaDegrees = alphaDegrees;
  return setup;
}

}  // namespace

class XFoilInverseDesignWidgetTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void applySetupCreatesBothModes() {
    XFoilInverseDesignWidget widget;
    QVERIFY(!widget.hasGeometry());
    QCOMPARE(widget.currentMode(), InverseDesignMode::fullInverse);

    const AirfoilGeometry geometry = makeNaca(2412);
    const auto result = widget.applySetup(setupFor(geometry));
    QVERIFY(result.isOk());
    QVERIFY(widget.hasGeometry());
    QCOMPARE(widget.currentMode(), InverseDesignMode::fullInverse);
    QVERIFY(!widget.isDirty());
    QVERIFY(!widget.fullInverseDirty());
    QVERIFY(!widget.mixedInverseDirty());

    QTabWidget* tabs =
        widget.findChild<QTabWidget*>(QStringLiteral("inverseModeTabs"));
    QVERIFY(tabs != nullptr);
    QCOMPARE(tabs->count(), 2);
    QCOMPARE(tabs->tabText(0), QStringLiteral("Full cp-Distribution"));
    QCOMPARE(tabs->tabText(1), QStringLiteral("Selected cp-Region"));
    QCOMPARE(tabs->tabToolTip(0),
             QStringLiteral("Full cp-Distribution \u2014 MDES"));
    QCOMPARE(tabs->tabToolTip(1),
             QStringLiteral("Selected cp-Region \u2014 QDES"));
    QCOMPARE(tabs->currentIndex(), 0);

    QLabel* airfoil = widget.findChild<QLabel*>(
        QStringLiteral("fullInverseAirfoilLabel"));
    QLabel* points = widget.findChild<QLabel*>(
        QStringLiteral("fullInversePointsLabel"));
    QPushButton* reset = widget.findChild<QPushButton*>(
        QStringLiteral("fullInverseResetButton"));
    QCheckBox* showSource = widget.findChild<QCheckBox*>(
        QStringLiteral("fullInverseShowSourceCheck"));
    QComboBox* scaleMode = widget.findChild<QComboBox*>(
        QStringLiteral("fullInverseScaleModeCombo"));
    QVERIFY(airfoil != nullptr);
    QVERIFY(points != nullptr);
    QVERIFY(reset != nullptr);
    QVERIFY(showSource != nullptr);
    QVERIFY(scaleMode != nullptr);
    QVERIFY(!airfoil->text().isEmpty());
    QCOMPARE(points->text(),
             QString::number(geometry.pointCount()));
    QCOMPARE(reset->text(), QStringLiteral("Reset to source"));
    QVERIFY(!reset->isEnabled());
    QCOMPARE(scaleMode->count(), 2);
    QCOMPARE(scaleMode->itemText(0), QStringLiteral("Proportional"));
    QCOMPARE(scaleMode->itemText(1), QStringLiteral("Maximum Y scale"));
    QCOMPARE(scaleMode->currentIndex(), 0);

    QFrame* bar = widget.findChild<QFrame*>(
        QStringLiteral("fullInverseWorkspaceBar"));
    QVERIFY(bar != nullptr);
    auto* barLayout = qobject_cast<QHBoxLayout*>(bar->layout());
    QVERIFY(barLayout != nullptr);
    QVERIFY(barLayout->indexOf(reset) < barLayout->indexOf(showSource));
    QVERIFY(barLayout->indexOf(showSource) <
            barLayout->indexOf(scaleMode));

    QLabel* resultHint = widget.findChild<QLabel*>(
        QStringLiteral("fullInverseGeometryHint"));
    QVERIFY(resultHint != nullptr);
    QVERIFY(!resultHint->isHidden());
    QCOMPARE(resultHint->text(), QStringLiteral("No inverse result"));

    const auto* fullCp = dynamic_cast<const xfoil::gui::InverseCpPlotView*>(
        widget.findChild<QWidget*>(QStringLiteral("fullInverseCpView")));
    const auto* mixedCp = dynamic_cast<const xfoil::gui::InverseCpPlotView*>(
        widget.findChild<QWidget*>(QStringLiteral("mixedInverseCpView")));
    QVERIFY(fullCp != nullptr);
    QVERIFY(mixedCp != nullptr);
    QCOMPARE(fullCp->yRangeLower(), mixedCp->yRangeLower());
    QCOMPARE(fullCp->yRangeUpper(), mixedCp->yRangeUpper());
    const auto* fullQ = dynamic_cast<const xfoil::gui::InversePlotView*>(
        widget.findChild<QWidget*>(
            QStringLiteral("fullInverseDistributionView")));
    const auto* mixedQ = dynamic_cast<const xfoil::gui::InversePlotView*>(
        widget.findChild<QWidget*>(
            QStringLiteral("mixedInverseDistributionView")));
    QVERIFY(fullQ != nullptr);
    QVERIFY(mixedQ != nullptr);
    QCOMPARE(fullQ->yRangeLower(), mixedQ->yRangeLower());
    QCOMPARE(fullQ->yRangeUpper(), mixedQ->yRangeUpper());
  }

  void applySetupIsAtomic() {
    XFoilInverseDesignWidget widget;
    const AirfoilGeometry geometry = makeNaca(2412);
    QVERIFY(widget.applySetup(setupFor(geometry)).isOk());
    const std::size_t count = geometry.pointCount();

    PanelingOptions invalid;
    invalid.panelCount = 0;
    InverseDesignWorkflowSetup invalidSetup = setupFor(geometry);
    invalidSetup.paneling = invalid;
    const auto result = widget.applySetup(invalidSetup);
    QVERIFY(result.isErr());
    QVERIFY(widget.hasGeometry());
    const auto output = widget.activeOutputGeometry();
    QVERIFY(output.has_value());
    QCOMPARE(output->pointCount(), count);
    QVERIFY(!widget.isDirty());
  }

  void modeSwitchDoesNotTransferOrReset() {
    XFoilInverseDesignWidget widget;
    const AirfoilGeometry geometry = makeNaca(2412);
    QVERIFY(widget.applySetup(setupFor(geometry)).isOk());

    widget.setCurrentMode(InverseDesignMode::mixedInverse);
    QCOMPARE(widget.currentMode(), InverseDesignMode::mixedInverse);
    QTabWidget* tabs =
        widget.findChild<QTabWidget*>(QStringLiteral("inverseModeTabs"));
    QCOMPARE(tabs->currentIndex(), 1);
    QVERIFY(!widget.fullInverseDirty());
    QVERIFY(!widget.mixedInverseDirty());
    const auto mixedOutput = widget.activeOutputGeometry();
    QVERIFY(mixedOutput.has_value());
    QVERIFY(!mixedOutput->empty());

    widget.setCurrentMode(InverseDesignMode::fullInverse);
    QCOMPARE(tabs->currentIndex(), 0);
    QVERIFY(!widget.fullInverseDirty());
    QVERIFY(!widget.mixedInverseDirty());
  }

  void showSourceAirfoilIsViewOnly() {
    XFoilInverseDesignWidget widget;
    const AirfoilGeometry geometry = makeNaca(2412);
    QVERIFY(widget.applySetup(setupFor(geometry)).isOk());
    QVERIFY(widget.showSourceAirfoil());

    widget.setShowSourceAirfoil(false);
    QVERIFY(!widget.showSourceAirfoil());
    QCheckBox* fullCheck = widget.findChild<QCheckBox*>(
        QStringLiteral("fullInverseShowSourceCheck"));
    QCheckBox* mixedCheck = widget.findChild<QCheckBox*>(
        QStringLiteral("mixedInverseShowSourceCheck"));
    QVERIFY(fullCheck != nullptr);
    QVERIFY(mixedCheck != nullptr);
    QVERIFY(!fullCheck->isChecked());
    QVERIFY(!mixedCheck->isChecked());
    QVERIFY(!widget.fullInverseDirty());
    QVERIFY(!widget.mixedInverseDirty());

    const auto output = widget.activeOutputGeometry();
    QVERIFY(output.has_value());
    QCOMPARE(output->pointCount(), geometry.pointCount());
  }

  void scaleModeComboChangesOnlyTheGeometryView() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());

    QComboBox* scaleMode = widget.findChild<QComboBox*>(
        QStringLiteral("fullInverseScaleModeCombo"));
    QWidget* geometryWidget = widget.findChild<QWidget*>(
        QStringLiteral("fullInverseGeometryView"));
    auto* geometry =
        dynamic_cast<xfoil::gui::GeometryDesignPlotView*>(geometryWidget);
    QVERIFY(scaleMode != nullptr);
    QVERIFY(geometry != nullptr);
    QCOMPARE(geometry->scaleMode(),
             xfoil::gui::GeometryDesignPlotView::ScaleMode::proportional);

    scaleMode->setCurrentIndex(1);
    QCoreApplication::processEvents();
    QCOMPARE(geometry->scaleMode(),
             xfoil::gui::GeometryDesignPlotView::ScaleMode::maximizeY);
    QVERIFY(!widget.isDirty());

    scaleMode->setCurrentIndex(0);
    QCoreApplication::processEvents();
    QCOMPARE(geometry->scaleMode(),
             xfoil::gui::GeometryDesignPlotView::ScaleMode::proportional);

    widget.resize(1280, 792);
    widget.show();
    QCoreApplication::processEvents();
    auto* mixedScaleMode = widget.findChild<QComboBox*>(
        QStringLiteral("mixedInverseScaleModeCombo"));
    auto* mixedGeometry = dynamic_cast<xfoil::gui::GeometryDesignPlotView*>(
        widget.findChild<QWidget*>(
            QStringLiteral("mixedInverseGeometryView")));
    QVERIFY(mixedScaleMode != nullptr);
    QVERIFY(mixedGeometry != nullptr);
    mixedScaleMode->setCurrentIndex(1);
    QCoreApplication::processEvents();
    QCOMPARE(mixedGeometry->scaleMode(),
             xfoil::gui::GeometryDesignPlotView::ScaleMode::maximizeY);
    const double mixedSpan = mixedGeometry->yRangeUpper() -
                             mixedGeometry->yRangeLower();
    widget.setCurrentMode(InverseDesignMode::mixedInverse);
    QCoreApplication::processEvents();
    widget.setCurrentMode(InverseDesignMode::fullInverse);
    QCoreApplication::processEvents();
    QCOMPARE(mixedScaleMode->currentIndex(), 1);
    QCOMPARE(mixedGeometry->scaleMode(),
             xfoil::gui::GeometryDesignPlotView::ScaleMode::maximizeY);
    QCOMPARE(mixedGeometry->yRangeUpper() - mixedGeometry->yRangeLower(),
             mixedSpan);
  }

  void resetActiveModeOnlyOnCleanStateIsNoOp() {
    XFoilInverseDesignWidget widget;
    const AirfoilGeometry geometry = makeNaca(2412);
    QVERIFY(widget.applySetup(setupFor(geometry)).isOk());

    QVERIFY(widget.resetActiveModeToSource().isOk());
    QVERIFY(!widget.fullInverseDirty());
    widget.setCurrentMode(InverseDesignMode::mixedInverse);
    QVERIFY(widget.resetActiveModeToSource().isOk());
    QVERIFY(!widget.mixedInverseDirty());
    QVERIFY(!widget.fullInverseDirty());
  }

  void emptyWidgetState() {
    XFoilInverseDesignWidget widget;
    QVERIFY(!widget.hasGeometry());
    QVERIFY(!widget.activeOutputGeometry().has_value());
    QVERIFY(widget.showSourceAirfoil());
    QLabel* airfoil = widget.findChild<QLabel*>(
        QStringLiteral("fullInverseAirfoilLabel"));
    QLabel* points = widget.findChild<QLabel*>(
        QStringLiteral("fullInversePointsLabel"));
    QPushButton* reset = widget.findChild<QPushButton*>(
        QStringLiteral("fullInverseResetButton"));
    QVERIFY(airfoil != nullptr);
    QVERIFY(points != nullptr);
    QVERIFY(reset != nullptr);
    QCOMPARE(airfoil->text(), QStringLiteral("\u2014"));
    QCOMPARE(points->text(), QStringLiteral("\u2014"));
    QVERIFY(!reset->isEnabled());
  }

  void layoutKeepsWorkspaceCompactAndSplitsResult() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    widget.resize(1280, 792);
    widget.show();
    QCoreApplication::processEvents();

    QTabWidget* tabs =
        widget.findChild<QTabWidget*>(QStringLiteral("inverseModeTabs"));
    QVERIFY(tabs != nullptr);
    QWidget* page = tabs->widget(0);
    QVERIFY(page != nullptr);
    const auto* visibleFullCp =
        dynamic_cast<const xfoil::gui::InverseCpPlotView*>(
            page->findChild<QWidget*>(
                QStringLiteral("fullInverseCpView")));
    const auto* visibleMixedCp =
        dynamic_cast<const xfoil::gui::InverseCpPlotView*>(
            tabs->widget(1)->findChild<QWidget*>(
                QStringLiteral("mixedInverseCpView")));
    QVERIFY(visibleFullCp != nullptr);
    QVERIFY(visibleMixedCp != nullptr);
    QCOMPARE(visibleFullCp->yRangeLower(), visibleMixedCp->yRangeLower());
    QCOMPARE(visibleFullCp->yRangeUpper(), visibleMixedCp->yRangeUpper());
    const auto* visibleFullQ =
        dynamic_cast<const xfoil::gui::InversePlotView*>(
            page->findChild<QWidget*>(
                QStringLiteral("fullInverseDistributionView")));
    const auto* visibleMixedQ =
        dynamic_cast<const xfoil::gui::InversePlotView*>(
            tabs->widget(1)->findChild<QWidget*>(
                QStringLiteral("mixedInverseDistributionView")));
    QVERIFY(visibleFullQ != nullptr);
    QVERIFY(visibleMixedQ != nullptr);
    QCOMPARE(visibleFullQ->yRangeLower(), visibleMixedQ->yRangeLower());
    QCOMPARE(visibleFullQ->yRangeUpper(), visibleMixedQ->yRangeUpper());
    const auto* visibleFullGeometry =
        dynamic_cast<const xfoil::gui::GeometryDesignPlotView*>(
            page->findChild<QWidget*>(
                QStringLiteral("fullInverseGeometryView")));
    const auto* visibleMixedGeometry =
        dynamic_cast<const xfoil::gui::GeometryDesignPlotView*>(
            tabs->widget(1)->findChild<QWidget*>(
                QStringLiteral("mixedInverseGeometryView")));
    QVERIFY(visibleFullGeometry != nullptr);
    QVERIFY(visibleMixedGeometry != nullptr);
    QCOMPARE(visibleFullGeometry->xRangeLower(),
             visibleMixedGeometry->xRangeLower());
    QCOMPARE(visibleFullGeometry->xRangeUpper(),
             visibleMixedGeometry->xRangeUpper());
    QCOMPARE(visibleFullGeometry->yRangeLower(),
             visibleMixedGeometry->yRangeLower());
    QCOMPARE(visibleFullGeometry->yRangeUpper(),
             visibleMixedGeometry->yRangeUpper());
    auto* fullGeometryPlot = visibleFullGeometry->findChild<QCustomPlot*>(
        QStringLiteral("geometryDesignPlot"));
    QVERIFY(fullGeometryPlot != nullptr);
    const QRect axisRect = fullGeometryPlot->axisRect()->rect();
    QVERIFY(axisRect.width() > 0);
    QVERIFY(axisRect.height() > 0);
    const double pixelAspect = static_cast<double>(axisRect.width()) /
                               static_cast<double>(axisRect.height());
    const double dataAspect =
        (visibleFullGeometry->xRangeUpper() -
         visibleFullGeometry->xRangeLower()) /
        (visibleFullGeometry->yRangeUpper() -
         visibleFullGeometry->yRangeLower());
    QVERIFY(std::abs(dataAspect - pixelAspect) < 0.02);

    QFrame* bar = page->findChild<QFrame*>(
        QStringLiteral("fullInverseWorkspaceBar"));
    QVERIFY(bar != nullptr);
    QVERIFY(bar->height() * 3 <= page->height());

    QSplitter* result = page->findChild<QSplitter*>(
        QStringLiteral("fullInverseResultSplitter"));
    QVERIFY(result != nullptr);
    const QList<int> resultSizes = result->sizes();
    QCOMPARE(resultSizes.size(), 2);
    const double resultRatio = static_cast<double>(resultSizes.at(0)) /
                               (resultSizes.at(0) + resultSizes.at(1));
    QVERIFY(resultRatio > 0.35);
    QVERIFY(resultRatio < 0.45);

    widget.setCurrentMode(InverseDesignMode::mixedInverse);
    QCoreApplication::processEvents();
    QWidget* mixedPage = tabs->widget(1);
    QVERIFY(mixedPage != nullptr);
    auto* mixedResult = mixedPage->findChild<QSplitter*>(
        QStringLiteral("mixedInverseResultSplitter"));
    QVERIFY(mixedResult != nullptr);
    const QList<int> mixedSizes = mixedResult->sizes();
    QCOMPARE(mixedSizes.size(), 2);
    const double mixedRatio =
        static_cast<double>(mixedSizes.at(0)) /
        (mixedSizes.at(0) + mixedSizes.at(1));
    QVERIFY(mixedRatio > 0.35);
    QVERIFY(mixedRatio < 0.45);
    widget.setCurrentMode(InverseDesignMode::fullInverse);
    QCoreApplication::processEvents();

    auto* fullOperations = page->findChild<QSplitter*>(
        QStringLiteral("fullInverseOperationsPlotSplitter"));
    auto* mixedOperations = mixedPage->findChild<QSplitter*>(
        QStringLiteral("mixedInverseOperationsPlotSplitter"));
    QVERIFY(fullOperations != nullptr);
    QVERIFY(mixedOperations != nullptr);
    QCOMPARE(fullOperations->sizes(), mixedOperations->sizes());

    QSplitter* cpSplitter = page->findChild<QSplitter*>(
        QStringLiteral("fullInverseCpDesignSplitter"));
    QVERIFY(cpSplitter != nullptr);
    const QList<int> cpSizes = cpSplitter->sizes();
    QCOMPARE(cpSizes.size(), 2);
    const double cpRatio = static_cast<double>(cpSizes.at(0)) /
                           (cpSizes.at(0) + cpSizes.at(1));
    QVERIFY(cpRatio > 0.62);
    QVERIFY(cpRatio < 0.72);

    QTabWidget* resultTabs = page->findChild<QTabWidget*>(
        QStringLiteral("fullInverseResultTabs"));
    QVERIFY(resultTabs != nullptr);
    QCOMPARE(resultTabs->tabText(0), QStringLiteral("Cp Design"));
    QCOMPARE(resultTabs->tabText(1), QStringLiteral("Expert"));
    QCOMPARE(resultTabs->currentIndex(), 0);
    resultTabs->setCurrentIndex(1);
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();

    QSplitter* distributions = page->findChild<QSplitter*>(
        QStringLiteral("fullInverseDistributionsSplitter"));
    QVERIFY(distributions != nullptr);
    const QList<int> distributionSizes = distributions->sizes();
    QCOMPARE(distributionSizes.size(), 2);
    const double distributionRatio =
        static_cast<double>(distributionSizes.at(0)) /
        (distributionSizes.at(0) + distributionSizes.at(1));
    QVERIFY(distributionRatio > 0.5);
    QVERIFY(distributionRatio < 0.7);
  }

  void executePanelMovesToLeftTopInCpMode() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    widget.resize(1280, 792);
    widget.show();
    QCoreApplication::processEvents();

    auto* modeTabs =
        widget.findChild<QTabWidget*>(QStringLiteral("inverseModeTabs"));
    QVERIFY(modeTabs != nullptr);
    auto* page = modeTabs->widget(0);
    auto* panel = page->findChild<QFrame*>(
        QStringLiteral("fullInverseExecutePanel"));
    QVERIFY(panel != nullptr);
    auto* grid = qobject_cast<QGridLayout*>(
        panel->parentWidget()->layout());
    QVERIFY(grid != nullptr);
    const auto expectPosition =
        [grid, panel](int row, int column, int rowSpan, int columnSpan) {
          const int index = grid->indexOf(panel);
          QVERIFY(index >= 0);
          int actualRow = -1;
          int actualColumn = -1;
          int actualRowSpan = -1;
          int actualColumnSpan = -1;
          grid->getItemPosition(index, &actualRow, &actualColumn,
                                &actualRowSpan, &actualColumnSpan);
          QCOMPARE(actualRow, row);
          QCOMPARE(actualColumn, column);
          QCOMPARE(actualRowSpan, rowSpan);
          QCOMPARE(actualColumnSpan, columnSpan);
        };
    auto* spacer = page->findChild<QWidget*>(
        QStringLiteral("fullInverseExecuteSpacer"));
    QVERIFY(spacer != nullptr);
    expectPosition(0, 0, 1, 1);
    QVERIFY(spacer->isVisible());
    QVERIFY(panel->width() <= page->width() / 2 + 2);

    auto* resultTabs = page->findChild<QTabWidget*>(
        QStringLiteral("fullInverseResultTabs"));
    QVERIFY(resultTabs != nullptr);
    resultTabs->setCurrentIndex(1);
    QCoreApplication::processEvents();
    expectPosition(1, 1, 1, 1);
    QVERIFY(spacer->isHidden());
    resultTabs->setCurrentIndex(0);
    QCoreApplication::processEvents();
    expectPosition(0, 0, 1, 1);
    QVERIFY(spacer->isVisible());

    modeTabs->setCurrentIndex(1);
    QCoreApplication::processEvents();
    auto* mixedPage = modeTabs->widget(1);
    QVERIFY(mixedPage != nullptr);
    auto* mixedPanel = mixedPage->findChild<QFrame*>(
        QStringLiteral("mixedInverseExecutePanel"));
    QVERIFY(mixedPanel != nullptr);
    auto* mixedGrid = qobject_cast<QGridLayout*>(
        mixedPanel->parentWidget()->layout());
    QVERIFY(mixedGrid != nullptr);
    auto* mixedSpacer = mixedPage->findChild<QWidget*>(
        QStringLiteral("mixedInverseExecuteSpacer"));
    QVERIFY(mixedSpacer != nullptr);
    const int mixedIndex = mixedGrid->indexOf(mixedPanel);
    QVERIFY(mixedIndex >= 0);
    int mixedRow = -1;
    int mixedColumn = -1;
    int mixedRowSpan = -1;
    int mixedColumnSpan = -1;
    mixedGrid->getItemPosition(mixedIndex, &mixedRow, &mixedColumn,
                               &mixedRowSpan, &mixedColumnSpan);
    QCOMPARE(mixedRow, 0);
    QCOMPARE(mixedColumn, 0);
    QCOMPARE(mixedRowSpan, 1);
    QCOMPARE(mixedColumnSpan, 1);
    QVERIFY(mixedSpacer->isVisible());
    QVERIFY(mixedPanel->width() <= mixedPage->width() / 2 + 2);
  }
};

int runXFoilInverseDesignWidgetTests(int argc, char** argv) {
  XFoilInverseDesignWidgetTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "XFoilInverseDesignWidgetTests.moc"

// End: tests/gui/XFoilInverseDesignWidgetTests.cpp
