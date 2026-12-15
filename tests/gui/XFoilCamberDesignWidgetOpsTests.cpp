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

// File: tests/gui/XFoilCamberDesignWidgetOpsTests.cpp
// CDES-5 worker ownership, drafts, operations, busy behavior and plot
// lifecycle.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QGroupBox>
#include <QGuiApplication>
#include <QLabel>
#include <QLocale>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTabWidget>
#include <QThread>
#include <QTimer>
#include <QWidget>
#include <QtTest/QTest>

#include "qcustomplot.h"
#include "xfoil/core/geometry/Naca.h"
#include "xfoil/geometry/AirfoilGeometry.h"
#include "xfoil/gui/XFoilCamberDesignWidget.h"

namespace {

using xfoil::Point2D;
using xfoil::geometry::AirfoilGeometry;
using xfoil::gui::XFoilCamberDesignWidget;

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

QPushButton* button(QWidget& widget, const char* name) {
  QPushButton* result =
      widget.findChild<QPushButton*>(QString::fromLatin1(name));
  Q_ASSERT(result != nullptr);
  return result;
}

QLineEdit* edit(QWidget& widget, const char* name) {
  QLineEdit* result =
      widget.findChild<QLineEdit*>(QString::fromLatin1(name));
  Q_ASSERT(result != nullptr);
  return result;
}

QComboBox* combo(QWidget& widget, const char* name) {
  QComboBox* result =
      widget.findChild<QComboBox*>(QString::fromLatin1(name));
  Q_ASSERT(result != nullptr);
  return result;
}

QString labelText(QWidget& widget, const char* name) {
  QLabel* label =
      widget.findChild<QLabel*>(QString::fromLatin1(name));
  Q_ASSERT(label != nullptr);
  return label->text();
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

bool equalCoordinates(const AirfoilGeometry& first,
                      const AirfoilGeometry& second) {
  const auto a = first.coordinates();
  const auto b = second.coordinates();
  if (a.size() != b.size()) {
    return false;
  }
  for (std::size_t index = 0; index < a.size(); ++index) {
    if (a[index].x != b[index].x || a[index].y != b[index].y) {
      return false;
    }
  }
  return true;
}


QStackedWidget* actionStack(QWidget& widget) {
  auto* stack = widget.findChild<QStackedWidget*>(
      QStringLiteral("addedCamberActionStack"));
  Q_ASSERT(stack != nullptr);
  return stack;
}

QString number(double value) {
  return QLocale().toString(value, 'g', 12);
}

void setCell(QTableWidget* table, int row, int column,
             const QString& text) {
  table->item(row, column)->setText(text);
}

void stageLoading(XFoilCamberDesignWidget& widget) {
  button(widget, "addedLoadingEditButton")->click();
  QCoreApplication::processEvents();
  auto* stack = widget.findChild<QStackedWidget*>(
      QStringLiteral("addedLoadingActionStack"));
  QVERIFY(stack != nullptr);
  QCOMPARE(stack->currentIndex(), 1);
  button(widget, "addedLoadingControlPointsButton")->click();
  QTRY_VERIFY_WITH_TIMEOUT(
      widget.findChild<QDialog*>(
          QStringLiteral("camberSplineControlPointDialog")) != nullptr,
      5000);
  auto* dialog = widget.findChild<QDialog*>(
      QStringLiteral("camberSplineControlPointDialog"));
  QVERIFY(dialog != nullptr);
  auto* table = dialog->findChild<QTableWidget*>(
      QStringLiteral("camberSplineControlPointTable"));
  QVERIFY(table != nullptr);
  auto* add = dialog->findChild<QPushButton*>(
      QStringLiteral("camberSplineControlPointAddButton"));
  QVERIFY(add != nullptr);
  add->click();
  const int row = table->currentRow();
  QVERIFY(row >= 0);
  setCell(table, row, 0, number(0.5));
  setCell(table, row, 1, number(0.8));
  auto* ok = dialog->findChild<QPushButton*>(
      QStringLiteral("camberSplineControlPointApplyButton"));
  QVERIFY(ok != nullptr);
  ok->click();
  QTRY_VERIFY_WITH_TIMEOUT(
      widget.findChild<QDialog*>(
          QStringLiteral("camberSplineControlPointDialog")) == nullptr,
      5000);
  button(widget, "addedLoadingApplyButton")->click();
  QTRY_VERIFY_WITH_TIMEOUT(!widget.isBusy(), 5000);
  QTRY_COMPARE(stack->currentIndex(), 0);
}

void clickNextMessageBox(QMessageBox::StandardButton choice,
                         QTimer& timer) {
  QObject::connect(&timer, &QTimer::timeout, [&timer, choice]() {
    auto* box = qobject_cast<QMessageBox*>(
        QApplication::activeModalWidget());
    if (box == nullptr) {
      return;
    }
    if (QAbstractButton* target = box->button(choice)) {
      target->click();
      timer.stop();
    }
  });
  timer.start(10);
}

}  // namespace

class XFoilCamberDesignWidgetOpsTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void ownsOneWorkerAndKeepsOperationsNonEmpty() {
    XFoilCamberDesignWidget widget;
    const QList<QThread*> threads = widget.findChildren<QThread*>();
    QCOMPARE(threads.size(), 1);
    QCOMPARE(threads.front()->objectName(),
             QStringLiteral("camberWorkerThread"));
    QVERIFY(threads.front()->isRunning());
    QCOMPARE(widget.findChildren<QGroupBox*>().size(), 4);
    QTabWidget* stagingTabs =
        widget.findChild<QTabWidget*>(QStringLiteral("stagingTabs"));
    QVERIFY(stagingTabs != nullptr);
    QCOMPARE(stagingTabs->count(), 2);
    QVERIFY(widget.findChild<QScrollArea*>() == nullptr);
    QVERIFY(!widget.isBusy());
    QVERIFY(!widget.hasGeometry());
    QVERIFY(button(widget, "addedCamberCurrentButton")->isEnabled() ==
            false);
    QVERIFY(!button(widget, "geometryApplyButton")->isEnabled());
    QVERIFY(!button(widget, "stagingScaleButton")->isEnabled());
    QCOMPARE(widget.statusMessage(),
             QStringLiteral("No airfoil"));
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("camberStatusLabel")) == nullptr);
  }

  void setcStagesCamberWithoutChangingGeometry() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    QSignalSpy statusSpy(
        &widget, &XFoilCamberDesignWidget::statusMessageChanged);
    const AirfoilGeometry before = *widget.geometry();
    button(widget, "addedCamberCurrentButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!widget.isBusy(), 5000);
    QVERIFY(statusSpy.count() >= 2);
    QCOMPARE(statusSpy.last().at(0).toString(),
             QStringLiteral("Applied"));
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("Camber"));
    QVERIFY(equalCoordinates(*widget.geometry(), before));
    QVERIFY(widget.isDirty());
    QVERIFY(graphOf(plotOf(widget, "addedCamberPlot"), "addedCamberGraph")
                ->dataCount() > 0);
    QCOMPARE(graphOf(plotOf(widget, "addedLoadingPlot"),
                     "addedLoadingGraph")
                 ->dataCount(),
             0);
    QVERIFY(plotOf(widget, "addedCamberPlot")->yAxis->range().upper >
            0.01);
    QCOMPARE(widget.statusMessage(),
             QStringLiteral("Applied"));
  }

  void camberDraftCancelDoesNotChangeWorkspaceOrDirty() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    QVERIFY(!widget.isDirty());
    const AirfoilGeometry before = *widget.geometry();
    button(widget, "addedCamberEditButton")->click();
    QCoreApplication::processEvents();
    QCOMPARE(actionStack(widget)->currentIndex(), 1);
    QVERIFY(!widget.isDirty());
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("None"));
    QVERIFY(equalCoordinates(*widget.geometry(), before));
    button(widget, "addedCamberCancelButton")->click();
    QCoreApplication::processEvents();
    QCOMPARE(actionStack(widget)->currentIndex(), 0);
    QVERIFY(!widget.isDirty());
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("None"));
    QVERIFY(equalCoordinates(*widget.geometry(), before));
  }

  void loadingDraftAppliesAndSummaryUpdates() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    const AirfoilGeometry before = *widget.geometry();
    stageLoading(widget);
    auto* stagingTabs =
        widget.findChild<QTabWidget*>(QStringLiteral("stagingTabs"));
    QVERIFY(stagingTabs != nullptr);
    QCOMPARE(stagingTabs->currentIndex(), 1);
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("Loading"));
    QCOMPARE(widget.statusMessage(),
             QStringLiteral("Loading applied"));
    QVERIFY(equalCoordinates(*widget.geometry(), before));
    QVERIFY(widget.isDirty());
    QVERIFY(graphOf(plotOf(widget, "addedLoadingPlot"),
                    "addedLoadingGraph")
                ->dataCount() > 0);
    QVERIFY(graphOf(plotOf(widget, "addedCamberPlot"),
                    "addedCamberGraph")
                ->dataCount() > 0);
    QVERIFY(plotOf(widget, "addedLoadingPlot")->yAxis->range().upper >
            0.5);
    QLabel* summary = widget.findChild<QLabel*>(
        QStringLiteral("addedLoadingSummaryLabel"));
    QVERIFY(summary != nullptr);
    QVERIFY(!summary->isHidden());
    QVERIFY(summary->text().contains(QStringLiteral("CL")));
  }

  void showValuesDialogsAreReadOnlyAndKeepWorkspace() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    stageLoading(widget);
    QVERIFY(widget.isDirty());
    const AirfoilGeometry before = *widget.geometry();

    button(widget, "addedLoadingShowValuesButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(
        widget.findChild<QDialog*>(
            QStringLiteral("loadingValuesDialog")) != nullptr,
        5000);
    auto* loadingDialog = widget.findChild<QDialog*>(
        QStringLiteral("loadingValuesDialog"));
    QVERIFY(loadingDialog != nullptr);
    auto* loadingTable = loadingDialog->findChild<QTableWidget*>(
        QStringLiteral("loadingValuesTable"));
    QVERIFY(loadingTable != nullptr);
    QCOMPARE(loadingTable->rowCount(), 3);
    QCOMPARE(loadingTable->editTriggers(),
             QAbstractItemView::NoEditTriggers);
    auto* summary = loadingDialog->findChild<QLabel*>(
        QStringLiteral("loadingValuesSummaryLabel"));
    QVERIFY(summary != nullptr);
    QVERIFY(!summary->isHidden());
    QVERIFY(equalCoordinates(*widget.geometry(), before));
    QVERIFY(widget.isDirty());
    loadingDialog->close();

    button(widget, "addedCamberShowValuesButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(
        widget.findChild<QDialog*>(
            QStringLiteral("camberValuesDialog")) != nullptr,
        5000);
    auto* camberDialog = widget.findChild<QDialog*>(
        QStringLiteral("camberValuesDialog"));
    QVERIFY(camberDialog != nullptr);
    auto* camberTable = camberDialog->findChild<QTableWidget*>(
        QStringLiteral("camberValuesTable"));
    QVERIFY(camberTable != nullptr);
    QVERIFY(camberTable->rowCount() > 0);
    QCOMPARE(camberTable->editTriggers(),
             QAbstractItemView::NoEditTriggers);
    QVERIFY(!widget.isBusy());
    QVERIFY(equalCoordinates(*widget.geometry(), before));
    QVERIFY(widget.isDirty());
    camberDialog->close();
  }

  void editActionsActivateMatchingTab() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    auto* stagingTabs =
        widget.findChild<QTabWidget*>(QStringLiteral("stagingTabs"));
    QVERIFY(stagingTabs != nullptr);
    QCOMPARE(stagingTabs->currentIndex(), 0);

    button(widget, "addedLoadingEditButton")->click();
    QCoreApplication::processEvents();
    QCOMPARE(stagingTabs->currentIndex(), 1);
    auto* loadingStack = widget.findChild<QStackedWidget*>(
        QStringLiteral("addedLoadingActionStack"));
    QVERIFY(loadingStack != nullptr);
    QCOMPARE(loadingStack->currentIndex(), 1);
    button(widget, "addedLoadingCancelButton")->click();
    QCoreApplication::processEvents();
    QCOMPARE(loadingStack->currentIndex(), 0);
    QVERIFY(!widget.isDirty());

    button(widget, "addedCamberEditButton")->click();
    QCoreApplication::processEvents();
    QCOMPARE(stagingTabs->currentIndex(), 0);
    QCOMPARE(actionStack(widget)->currentIndex(), 1);
    button(widget, "addedCamberCancelButton")->click();
    QCoreApplication::processEvents();
    QCOMPARE(actionStack(widget)->currentIndex(), 0);
    QVERIFY(!widget.isDirty());
  }

  void tabSwitchKeepsViewsAndWorkspaceState() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    stageLoading(widget);
    auto* stagingTabs =
        widget.findChild<QTabWidget*>(QStringLiteral("stagingTabs"));
    QVERIFY(stagingTabs != nullptr);
    QCOMPARE(stagingTabs->currentIndex(), 1);
    QCustomPlot* camberPlot = plotOf(widget, "addedCamberPlot");
    QCustomPlot* loadingPlot = plotOf(widget, "addedLoadingPlot");
    const QCPRange camberRange = camberPlot->xAxis->range();
    const QCPRange loadingRange = loadingPlot->xAxis->range();
    stagingTabs->setCurrentIndex(0);
    QCoreApplication::processEvents();
    QCOMPARE(stagingTabs->currentIndex(), 0);
    QCOMPARE(camberPlot->xAxis->range().lower, camberRange.lower);
    QCOMPARE(camberPlot->xAxis->range().upper, camberRange.upper);
    QCOMPARE(loadingPlot->xAxis->range().lower, loadingRange.lower);
    QCOMPARE(loadingPlot->xAxis->range().upper, loadingRange.upper);
    QVERIFY(widget.isDirty());
  }

  void scaleClearAndAddFollowStagingLifecycle() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    stageLoading(widget);
    const AirfoilGeometry stagedGeometry = *widget.geometry();
    const double loadingUpperBefore =
        plotOf(widget, "addedLoadingPlot")->yAxis->range().upper;
    edit(widget, "stagingScaleFactorEdit")->setText(number(2.0));
    button(widget, "stagingScaleButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!widget.isBusy(), 5000);
    QCOMPARE(widget.statusMessage(),
             QStringLiteral("Added loading scaled"));
    QVERIFY(plotOf(widget, "addedLoadingPlot")->yAxis->range().upper >
            loadingUpperBefore + 0.1);
    QVERIFY(equalCoordinates(*widget.geometry(), stagedGeometry));
    QVERIFY(!widget.findChild<QLabel*>(
                    QStringLiteral("addedLoadingSummaryLabel"))
                 ->isHidden());

    button(widget, "stagingClearButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!widget.isBusy(), 5000);
    QCOMPARE(widget.statusMessage(),
             QStringLiteral("Added loading cleared"));
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("None"));
    QCOMPARE(graphOf(plotOf(widget, "addedLoadingPlot"),
                     "addedLoadingGraph")
                 ->dataCount(),
             0);
    QVERIFY(widget.findChild<QLabel*>(
                    QStringLiteral("addedLoadingSummaryLabel"))
                ->isHidden());

    stageLoading(widget);
    const AirfoilGeometry beforeAdd = *widget.geometry();
    button(widget, "stagingAddButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!widget.isBusy(), 5000);
    QCOMPARE(widget.statusMessage(),
             QStringLiteral("Staged addition applied to working geometry"));
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("None"));
    QVERIFY(!equalCoordinates(*widget.geometry(), beforeAdd));
    QVERIFY(graphOf(plotOf(widget, "camberThicknessPlot"),
                    "halfThicknessGraph")
                ->dataCount() > 0);
  }

  void tfacTsetHighAndTsetConfirmation() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    stageLoading(widget);
    const AirfoilGeometry beforeTfac = *widget.geometry();
    const double geometryUpperBefore =
        plotOf(widget, "geometryDesignPlot")->yAxis->range().upper;
    const double distributionUpperBefore =
        plotOf(widget, "camberThicknessPlot")->yAxis->range().upper;
    QComboBox* operation = combo(widget, "geometryOperationCombo");
    operation->setCurrentIndex(0);
    edit(widget, "thicknessFactorEdit")->setText(number(1.1));
    edit(widget, "camberFactorEdit")->setText(number(0.9));
    button(widget, "geometryApplyButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!widget.isBusy(), 5000);
    QVERIFY(!equalCoordinates(*widget.geometry(), beforeTfac));
    QVERIFY(plotOf(widget, "geometryDesignPlot")->yAxis->range().upper >
            geometryUpperBefore);
    QVERIFY(plotOf(widget, "camberThicknessPlot")->yAxis->range().upper >
            distributionUpperBefore);
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("Loading"));

    QVERIFY(widget.resetToSource().isOk());
    const AirfoilGeometry clean = *widget.geometry();
    QTimer timer;
    clickNextMessageBox(QMessageBox::No, timer);
    operation->setCurrentIndex(1);
    edit(widget, "maximumFullThicknessEdit")->setText(number(30.0));
    edit(widget, "maximumCamberEdit")->setText(number(0.03));
    button(widget, "geometryApplyButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(
        widget.statusMessage() ==
            QStringLiteral("TSET cancelled"),
        5000);
    QVERIFY(!widget.isBusy());
    QVERIFY(equalCoordinates(*widget.geometry(), clean));

    QTimer yesTimer;
    clickNextMessageBox(QMessageBox::Yes, yesTimer);
    button(widget, "geometryApplyButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!widget.isBusy(), 5000);
    QTRY_COMPARE(widget.statusMessage(),
                 QStringLiteral("Applied"));
    QVERIFY(!equalCoordinates(*widget.geometry(), clean));

    QVERIFY(widget.resetToSource().isOk());
    operation->setCurrentIndex(2);
    edit(widget, "thicknessHighPointEdit")->setText(number(0.4));
    edit(widget, "camberHighPointEdit")->setText(number(0.35));
    const AirfoilGeometry beforeHigh = *widget.geometry();
    button(widget, "geometryApplyButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!widget.isBusy(), 5000);
    QVERIFY(!equalCoordinates(*widget.geometry(), beforeHigh));
  }

  void tsetSymmetricTargetDoesNotOpenConfirmation() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(12)).isOk());
    combo(widget, "geometryOperationCombo")->setCurrentIndex(1);
    edit(widget, "maximumFullThicknessEdit")->setText(number(0.15));
    edit(widget, "maximumCamberEdit")->setText(number(0.03));
    button(widget, "geometryApplyButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!widget.isBusy(), 5000);
    QVERIFY(widget.statusMessage()
                .contains(QStringLiteral("nonzero camber target")));
    QVERIFY(qobject_cast<QMessageBox*>(
                QApplication::activeModalWidget()) == nullptr);
  }

  void busyRejectsAdoptionAndReset() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    button(widget, "addedCamberCurrentButton")->click();
    QVERIFY(widget.isBusy());
    const auto adopted = widget.setGeometry(makeNaca(12));
    QVERIFY(adopted.isErr());
    QCOMPARE(adopted.error().code, std::string{"gui.busy"});
    const auto reset = widget.resetToSource();
    QVERIFY(reset.isErr());
    QCOMPARE(reset.error().code, std::string{"gui.busy"});
    QTRY_VERIFY_WITH_TIMEOUT(!widget.isBusy(), 5000);
    QVERIFY(widget.hasGeometry());
  }

  void destructionWhileBusyIsSafe() {
    QPointer<XFoilCamberDesignWidget> widget =
        new XFoilCamberDesignWidget;
    QVERIFY(widget->setGeometry(makeNaca(2412)).isOk());
    button(*widget, "addedCamberCurrentButton")->click();
    delete widget;
    QVERIFY(widget.isNull());
  }
};

int runXFoilCamberDesignWidgetOpsTests(int argc, char** argv) {
  XFoilCamberDesignWidgetOpsTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "XFoilCamberDesignWidgetOpsTests.moc"

// End: tests/gui/XFoilCamberDesignWidgetOpsTests.cpp
