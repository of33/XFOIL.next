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

// File: tests/gui/XFoilInverseDesignWidgetCpTests.cpp
// Cp-primary inverse design widget: visible mode names, Cp Design/Expert Q
// result tabs, current/target Cp and Cp difference views, selected-region
// segment zone, explicit setup Mach and active/superseded presentation.

#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

#include <QApplication>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTabWidget>
#include <QTimer>
#include <QWidget>
#include <QtTest/QTest>

#include "InverseDesignDialogs.h"
#include "plots/InverseCpPlotView.h"
#include "qcustomplot.h"
#include "xfoil/core/geometry/Naca.h"
#include "xfoil/gui/XFoilInverseDesignWidget.h"

namespace {

using xfoil::geometry::AirfoilGeometry;
using xfoil::gui::InverseCpPlotView;
using xfoil::gui::InverseDesignMode;
using xfoil::gui::InverseDesignWorkflowSetup;
using xfoil::gui::XFoilInverseDesignWidget;

AirfoilGeometry makeNaca(int designation, std::size_t nside = 123) {
  const auto naca =
      xfoil::core::geometry::nacaAirfoil(designation, false, nside);
  if (!naca.isOk()) {
    throw std::runtime_error("NACA generation failed");
  }
  const auto& buffer = naca.value().buffer;
  std::vector<xfoil::Point2D> points;
  points.reserve(buffer.x.size());
  for (std::size_t index = 0; index < buffer.x.size(); ++index) {
    points.push_back(xfoil::Point2D{buffer.x[index], buffer.y[index]});
  }
  AirfoilGeometry geometry;
  if (!geometry.assign(buffer.name, points).success()) {
    throw std::runtime_error("AirfoilGeometry assignment failed");
  }
  return geometry;
}

InverseDesignWorkflowSetup setupFor(const AirfoilGeometry& geometry,
                                    double mach = 0.2,
                                    double alphaDegrees = 4.0) {
  InverseDesignWorkflowSetup setup;
  setup.geometry = geometry;
  setup.paneling = xfoil::PanelingOptions{};
  setup.mixedInverseAlphaDegrees = alphaDegrees;
  setup.cpConversionMachNumber = mach;
  return setup;
}

template <typename T>
T* child(QWidget& widget, const char* name) {
  return widget.findChild<T*>(QString::fromLatin1(name));
}

template <typename Dialog, typename Action>
bool runModalAction(QPushButton* trigger, Action action) {
  bool acted = false;
  QTimer::singleShot(0, [&acted, action]() {
    QWidget* modal = QApplication::activeModalWidget();
    auto* dialog = dynamic_cast<Dialog*>(modal);
    if (dialog != nullptr) {
      action(*dialog);
      acted = true;
    }
  });
  trigger->click();
  return acted;
}

void setNumericSegment(QWidget& widget) {
  QPushButton* setSegment =
      child<QPushButton>(widget, "mixedInverseSetSegmentButton");
  QVERIFY(setSegment != nullptr);
  const bool acted = runModalAction<xfoil::gui::InverseSegmentDialog>(
      setSegment, [](xfoil::gui::InverseSegmentDialog& dialog) {
        dialog.firstEdit()->setValue(0);
        dialog.lastEdit()->setValue(2);
        dialog.applyButton()->click();
      });
  QVERIFY(acted);
}

QCustomPlot* cpPlot(QWidget& widget, const char* viewName) {
  QWidget* view = child<QWidget>(widget, viewName);
  if (view == nullptr) {
    return nullptr;
  }
  auto* cpView = dynamic_cast<InverseCpPlotView*>(view);
  if (cpView == nullptr) {
    return nullptr;
  }
  return cpView->findChild<QCustomPlot*>(
      cpView->kind() == InverseCpPlotView::Kind::distribution
          ? QStringLiteral("inverseCpDistributionPlot")
          : QStringLiteral("inverseCpDifferencePlot"));
}

}  // namespace

class XFoilInverseDesignWidgetCpTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void modeLabelsAndCpPrimaryLayout() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    widget.resize(1100, 800);
    widget.show();
    QCoreApplication::processEvents();

    QTabWidget* modes = child<QTabWidget>(widget, "inverseModeTabs");
    QVERIFY(modes != nullptr);
    QCOMPARE(modes->tabText(0), QStringLiteral("Full cp-Distribution"));
    QCOMPARE(modes->tabText(1), QStringLiteral("Selected cp-Region"));
    QCOMPARE(modes->tabToolTip(0),
             QStringLiteral("Full cp-Distribution \u2014 MDES"));
    QCOMPARE(modes->tabToolTip(1),
             QStringLiteral("Selected cp-Region \u2014 QDES"));
    QCOMPARE(modes->currentIndex(), 0);

    QTabWidget* results = child<QTabWidget>(widget, "fullInverseResultTabs");
    QVERIFY(results != nullptr);
    QCOMPARE(results->count(), 2);
    QCOMPARE(results->tabText(0), QStringLiteral("Cp Design"));
    QCOMPARE(results->tabText(1), QStringLiteral("Expert Q"));
    QCOMPARE(results->currentIndex(), 0);

    QSplitter* resultSplitter =
        child<QSplitter>(widget, "fullInverseResultSplitter");
    QVERIFY(resultSplitter != nullptr);
    QVERIFY(resultSplitter->widget(0) != nullptr);
    QCOMPARE(resultSplitter->widget(0)->objectName(),
             QStringLiteral("fullInverseGeometryPanel"));
    QCOMPARE(resultSplitter->widget(1), results);

    QWidget* cpPage = results->widget(0);
    QVERIFY(cpPage != nullptr);
    QSplitter* cpSplitter =
        child<QSplitter>(*cpPage, "fullInverseCpDesignSplitter");
    QVERIFY(cpSplitter != nullptr);
    const QList<int> sizes = cpSplitter->sizes();
    QCOMPARE(sizes.size(), 2);
    const double ratio = static_cast<double>(sizes.at(0)) /
                         (sizes.at(0) + sizes.at(1));
    QVERIFY(ratio > 0.62);
    QVERIFY(ratio < 0.72);

    QVERIFY(child<QWidget>(widget, "fullInverseCpView") != nullptr);
    QVERIFY(child<QWidget>(widget, "fullInverseCpDifferenceView") != nullptr);
    QVERIFY(child<QWidget>(widget, "fullInverseDistributionView") != nullptr);
    QVERIFY(child<QWidget>(widget, "fullInverseDifferenceView") != nullptr);
  }

  void cpViewsHaveCurrentTargetAndDifferenceAfterSetup() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    widget.show();
    QCoreApplication::processEvents();

    QCustomPlot* mainPlot = cpPlot(widget, "fullInverseCpView");
    QVERIFY(mainPlot != nullptr);
    QCOMPARE(mainPlot->yAxis->label(), QStringLiteral("-Cp"));
    for (const char* name :
         {"inverseCpCurrentUpperGraph", "inverseCpCurrentLowerGraph",
          "inverseCpTargetUpperGraph", "inverseCpTargetLowerGraph"}) {
      QCPGraph* graph = mainPlot->findChild<QCPGraph*>(
          QString::fromLatin1(name));
      QVERIFY2(graph != nullptr, name);
      QVERIFY2(graph->dataCount() > 1, name);
      QVERIFY2(graph->visible(), name);
    }

    QCustomPlot* differencePlot =
        cpPlot(widget, "fullInverseCpDifferenceView");
    QVERIFY(differencePlot != nullptr);
    QCOMPARE(differencePlot->yAxis->label(),
             QStringLiteral("Target Cp - Current Cp"));
    QCPGraph* upper = differencePlot->findChild<QCPGraph*>(
        QStringLiteral("inverseCpDifferenceUpperGraph"));
    QCPGraph* lower = differencePlot->findChild<QCPGraph*>(
        QStringLiteral("inverseCpDifferenceLowerGraph"));
    QVERIFY(upper != nullptr);
    QVERIFY(lower != nullptr);
    QVERIFY(upper->dataCount() > 1);
    QVERIFY(lower->dataCount() > 1);

    auto* cpView = dynamic_cast<InverseCpPlotView*>(
        child<QWidget>(widget, "fullInverseCpView"));
    QVERIFY(cpView != nullptr);
    QVERIFY(cpView->hasData());
    QVERIFY(cpView->hasTargetData());
    auto* differenceView = dynamic_cast<InverseCpPlotView*>(
        child<QWidget>(widget, "fullInverseCpDifferenceView"));
    QVERIFY(differenceView != nullptr);
    QVERIFY(differenceView->hasDifferenceData());
    QVERIFY(!differenceView->hasGridMismatch());
  }

  void segmentMarksBothCpViewsInSelectedRegion() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    widget.show();
    widget.setCurrentMode(InverseDesignMode::mixedInverse);
    QCoreApplication::processEvents();
    setNumericSegment(widget);
    QCoreApplication::processEvents();

    QCustomPlot* mainPlot = cpPlot(widget, "mixedInverseCpView");
    QCustomPlot* differencePlot =
        cpPlot(widget, "mixedInverseCpDifferenceView");
    QVERIFY(mainPlot != nullptr);
    QVERIFY(differencePlot != nullptr);
    QCPItemRect* mainZone = mainPlot->findChild<QCPItemRect*>(
        QStringLiteral("inverseCpTargetSegmentZone"));
    QCPItemRect* differenceZone = differencePlot->findChild<QCPItemRect*>(
        QStringLiteral("inverseCpTargetSegmentZone"));
    QVERIFY(mainZone != nullptr);
    QVERIFY(differenceZone != nullptr);
    QVERIFY(mainZone->visible());
    QVERIFY(differenceZone->visible());
  }

  void filterShowsSupersededNoticeAndKeepsCpData() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    widget.show();
    QCoreApplication::processEvents();

    QLabel* notice = child<QLabel>(widget, "fullInverseCpNotice");
    QLabel* inputState =
        child<QLabel>(widget, "fullInverseExpertInputState");
    QVERIFY(notice != nullptr);
    QVERIFY(inputState != nullptr);
    QVERIFY(notice->isHidden());
    QCOMPARE(inputState->text(), QStringLiteral("Design input: active"));

    QPushButton* filter =
        child<QPushButton>(widget, "fullInverseFilterButton");
    QVERIFY(filter != nullptr);
    filter->click();
    QCoreApplication::processEvents();

    QVERIFY(!notice->isHidden());
    QCOMPARE(notice->text(),
             QStringLiteral(
                 "Compiled target differs from the last design input"));
    QCOMPARE(inputState->text(),
             QStringLiteral("Design input: superseded (compiled state)"));
    auto* cpView = dynamic_cast<InverseCpPlotView*>(
        child<QWidget>(widget, "fullInverseCpView"));
    QVERIFY(cpView != nullptr);
    QVERIFY(cpView->hasData());
    QVERIFY(cpView->hasTargetData());

    child<QPushButton>(widget, "fullInverseResetButton")->click();
    QCoreApplication::processEvents();
    QVERIFY(notice->isHidden());
    QCOMPARE(inputState->text(), QStringLiteral("Design input: active"));
  }

  void expertQTabRetainsQPlotsAndInputStatus() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    widget.show();
    QCoreApplication::processEvents();

    QTabWidget* results = child<QTabWidget>(widget, "fullInverseResultTabs");
    QVERIFY(results != nullptr);
    results->setCurrentIndex(1);
    QCoreApplication::processEvents();
    QCOMPARE(results->currentIndex(), 1);

    QCustomPlot* qPlot = widget.findChild<QCustomPlot*>(
        QStringLiteral("inverseDistributionPlot"));
    QVERIFY(qPlot != nullptr);
    QCPGraph* qCurrent = qPlot->findChild<QCPGraph*>(
        QStringLiteral("inverseCurrentGraph"));
    QVERIFY(qCurrent != nullptr);
    QVERIFY(qCurrent->dataCount() > 1);

    QLabel* inputState =
        child<QLabel>(widget, "fullInverseExpertInputState");
    QVERIFY(inputState != nullptr);
    QCOMPARE(inputState->text(), QStringLiteral("Design input: active"));
    QVERIFY(child<QPushButton>(widget, "fullInverseSpectrumButton") != nullptr);
    QVERIFY(child<QLabel>(widget, "fullInverseDiagnosticsLabel") != nullptr);
  }

  void repeatedSetupKeepsModeAndRefreshesCp() {
    XFoilInverseDesignWidget widget;
    const AirfoilGeometry geometry = makeNaca(2412);
    QVERIFY(widget.applySetup(setupFor(geometry, 0.2)).isOk());
    widget.setCurrentMode(InverseDesignMode::mixedInverse);
    QCOMPARE(widget.currentMode(), InverseDesignMode::mixedInverse);

    QVERIFY(widget.applySetup(setupFor(geometry, 0.4)).isOk());
    QCOMPARE(widget.currentMode(), InverseDesignMode::mixedInverse);
    QTabWidget* modes = child<QTabWidget>(widget, "inverseModeTabs");
    QVERIFY(modes != nullptr);
    QCOMPARE(modes->currentIndex(), 1);
    auto* cpView = dynamic_cast<InverseCpPlotView*>(
        child<QWidget>(widget, "mixedInverseCpView"));
    QVERIFY(cpView != nullptr);
    QVERIFY(cpView->hasData());
    auto* fullCpView = dynamic_cast<InverseCpPlotView*>(
        child<QWidget>(widget, "fullInverseCpView"));
    QVERIFY(fullCpView != nullptr);
    QVERIFY(fullCpView->hasData());
    QVERIFY(!widget.isDirty());
  }

  void invalidMachIsAtomicAndKeepsPreviousView() {
    XFoilInverseDesignWidget widget;
    const AirfoilGeometry geometry = makeNaca(2412);
    QVERIFY(widget.applySetup(setupFor(geometry, 0.3)).isOk());
    widget.show();
    QCoreApplication::processEvents();

    const auto result = widget.applySetup(setupFor(geometry, 1.0));
    QVERIFY(result.isErr());
    QVERIFY(widget.hasGeometry());
    QVERIFY(!widget.isDirty());
    auto* cpView = dynamic_cast<InverseCpPlotView*>(
        child<QWidget>(widget, "fullInverseCpView"));
    QVERIFY(cpView != nullptr);
    QVERIFY(cpView->hasData());
  }
};

int runXFoilInverseDesignWidgetCpTests(int argc, char** argv) {
  XFoilInverseDesignWidgetCpTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "XFoilInverseDesignWidgetCpTests.moc"

// End: tests/gui/XFoilInverseDesignWidgetCpTests.cpp
