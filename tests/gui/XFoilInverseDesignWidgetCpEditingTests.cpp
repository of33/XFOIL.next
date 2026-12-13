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

// File: tests/gui/XFoilInverseDesignWidgetCpEditingTests.cpp
// Interactive Full Cp target editing: start/cancel/apply, Ctrl/Alt click,
// drag and Escape, fixed-anchor protection, live comparison and the numeric
// control-point dialog.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include <QApplication>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QLabel>
#include <QLocale>
#include <QPoint>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QWidget>
#include <QtTest/QTest>

#include "FullCpDraftDialog.h"
#include "InverseDesignDialogs.h"
#include "plots/InverseCpPlotView.h"
#include "qcustomplot.h"
#include "xfoil/AnalysisData.h"
#include "xfoil/InverseCpConversion.h"
#include "xfoil/core/geometry/Naca.h"
#include "xfoil/gui/XFoilInverseDesignWidget.h"

namespace {

using xfoil::geometry::AirfoilGeometry;
using xfoil::gui::FullCpDraftDialog;
using xfoil::gui::InverseOperatingDialog;
using xfoil::gui::InverseTargetDialog;
using xfoil::gui::InverseCpPlotView;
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

InverseDesignWorkflowSetup setupFor(const AirfoilGeometry& geometry) {
  InverseDesignWorkflowSetup setup;
  setup.geometry = geometry;
  setup.paneling = xfoil::PanelingOptions{};
  setup.mixedInverseAlphaDegrees = 4.0;
  setup.cpConversionMachNumber = 0.0;
  return setup;
}

template <typename T>
T* child(QWidget& widget, const char* name) {
  return widget.findChild<T*>(QString::fromLatin1(name));
}

QCustomPlot* cpPlot(QWidget& widget) {
  QWidget* view = child<QWidget>(widget, "fullInverseCpView");
  if (view == nullptr) {
    return nullptr;
  }
  return view->findChild<QCustomPlot*>(
      QStringLiteral("inverseCpDistributionPlot"));
}

QCPGraph* graphOf(QCustomPlot* plot, const char* name) {
  return plot != nullptr
             ? plot->findChild<QCPGraph*>(QString::fromLatin1(name))
             : nullptr;
}

bool curvePointPixel(QCPGraph* graph, QPoint& position) {
  if (graph == nullptr || graph->dataCount() < 3) {
    return false;
  }
  const auto data = graph->data();
  const int index = graph->dataCount() / 2;
  QCustomPlot* plot = graph->parentPlot();
  if (plot == nullptr) {
    return false;
  }
  position = QPoint(
      static_cast<int>(plot->xAxis->coordToPixel(data->at(index)->key)),
      static_cast<int>(plot->yAxis->coordToPixel(data->at(index)->value)));
  return true;
}

bool markerPointPixel(QCPGraph* graph, QPoint& position) {
  if (graph == nullptr || graph->dataCount() < 1) {
    return false;
  }
  QCustomPlot* plot = graph->parentPlot();
  if (plot == nullptr) {
    return false;
  }
  const auto data = graph->data();
  position = QPoint(
      static_cast<int>(plot->xAxis->coordToPixel(data->at(0)->key)),
      static_cast<int>(plot->yAxis->coordToPixel(data->at(0)->value)));
  return true;
}

void startEditing(QWidget& widget) {
  QPushButton* edit = child<QPushButton>(
      widget, "fullInverseEditCpTargetButton");
  QVERIFY(edit != nullptr);
  QVERIFY(edit->isEnabled());
  edit->click();
  QCoreApplication::processEvents();
}

void beginSetup(XFoilInverseDesignWidget& widget) {
  QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
  widget.resize(1200, 860);
  widget.show();
  QCoreApplication::processEvents();
}

}  // namespace

class XFoilInverseDesignWidgetCpEditingTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void startShowsBaselineAndZeroDelta() {
    XFoilInverseDesignWidget widget;
    beginSetup(widget);
    startEditing(widget);

    QCustomPlot* plot = cpPlot(widget);
    QVERIFY(plot != nullptr);
    QCPGraph* baseline = graphOf(plot, "inverseCpBaselineUpperGraph");
    QCPGraph* edited = graphOf(plot, "inverseCpTargetUpperGraph");
    QCPGraph* user = graphOf(plot, "inverseCpUserUpperGraph");
    QVERIFY(baseline != nullptr);
    QVERIFY(edited != nullptr);
    QVERIFY(user != nullptr);
    QVERIFY(baseline->visible());
    QVERIFY(edited->visible());
    QCOMPARE(user->dataCount(), 0);
    QVERIFY(edited->pen().style() == Qt::SolidLine);
    QVERIFY(baseline->pen().style() == Qt::DashLine);
    QVERIFY(!child<QPushButton>(
                 widget, "fullInverseEditCpTargetButton")->isVisible());
    QVERIFY(child<QPushButton>(
                widget, "fullInverseEditCpControlPointsButton")->isVisible());
    QVERIFY(child<QPushButton>(
                widget, "fullInverseApplyCpTargetButton")->isVisible());
    QVERIFY(child<QPushButton>(
                widget, "fullInverseCancelCpEditingButton")->isVisible());

    auto* differenceView = dynamic_cast<InverseCpPlotView*>(
        child<QWidget>(widget, "fullInverseCpDifferenceView"));
    QVERIFY(differenceView != nullptr);
    QCustomPlot* differencePlot = differenceView->findChild<QCustomPlot*>(
        QStringLiteral("inverseCpDifferencePlot"));
    QVERIFY(differencePlot != nullptr);
    QCOMPARE(differencePlot->yAxis->label(),
             QStringLiteral("\u0394Cp"));
    QVERIFY(child<QPushButton>(
                widget, "fullInverseApplyCpTargetButton")->isEnabled());
    QVERIFY(child<QPushButton>(
                widget, "fullInverseCancelCpEditingButton")->isEnabled());
  }

  void ctrlClickAddsUpperAndLowerNodes() {
    XFoilInverseDesignWidget widget;
    beginSetup(widget);
    startEditing(widget);

    QCustomPlot* plot = cpPlot(widget);
    QVERIFY(plot != nullptr);
    QPoint position;
    QVERIFY(curvePointPixel(
        graphOf(plot, "inverseCpTargetUpperGraph"), position));
    QTest::mouseClick(plot, Qt::LeftButton, Qt::ControlModifier, position);
    QCoreApplication::processEvents();
    QCPGraph* upper = graphOf(plot, "inverseCpUserUpperGraph");
    QVERIFY(upper != nullptr);
    QCOMPARE(upper->dataCount(), 1);

    QVERIFY(curvePointPixel(
        graphOf(plot, "inverseCpTargetLowerGraph"), position));
    QTest::mouseClick(plot, Qt::LeftButton, Qt::ControlModifier, position);
    QCoreApplication::processEvents();
    QCPGraph* lower = graphOf(plot, "inverseCpUserLowerGraph");
    QVERIFY(lower != nullptr);
    QCOMPARE(lower->dataCount(), 1);
  }

  void altClickRemovesUserNodeButNotFixedAnchor() {
    XFoilInverseDesignWidget widget;
    beginSetup(widget);
    startEditing(widget);
    QCustomPlot* plot = cpPlot(widget);
    QVERIFY(plot != nullptr);

    QPoint position;
    QVERIFY(curvePointPixel(
        graphOf(plot, "inverseCpTargetUpperGraph"), position));
    QTest::mouseClick(plot, Qt::LeftButton, Qt::ControlModifier, position);
    QCoreApplication::processEvents();
    QCPGraph* upper = graphOf(plot, "inverseCpUserUpperGraph");
    QVERIFY(upper != nullptr);
    QCOMPARE(upper->dataCount(), 1);

    QVERIFY(markerPointPixel(upper, position));
    QTest::mouseClick(plot, Qt::LeftButton, Qt::AltModifier, position);
    QCoreApplication::processEvents();
    QCOMPARE(upper->dataCount(), 0);

    QCPGraph* fixed = graphOf(plot, "inverseCpFixedUpperGraph");
    QVERIFY(fixed != nullptr);
    QVERIFY(fixed->dataCount() > 0);
    QVERIFY(markerPointPixel(fixed, position));
    QTest::mouseClick(plot, Qt::LeftButton, Qt::AltModifier, position);
    QCoreApplication::processEvents();
    QCOMPARE(upper->dataCount(), 0);
  }

  void dragMovesNodeAndEscapeRestoresIt() {
    XFoilInverseDesignWidget widget;
    beginSetup(widget);
    startEditing(widget);
    QCustomPlot* plot = cpPlot(widget);
    QVERIFY(plot != nullptr);
    QPoint position;
    QVERIFY(curvePointPixel(
        graphOf(plot, "inverseCpTargetUpperGraph"), position));
    QTest::mouseClick(plot, Qt::LeftButton, Qt::ControlModifier, position);
    QCoreApplication::processEvents();
    QCPGraph* upper = graphOf(plot, "inverseCpUserUpperGraph");
    QVERIFY(upper != nullptr);
    QCOMPARE(upper->dataCount(), 1);

    QVERIFY(markerPointPixel(upper, position));
    const double originalX = upper->data()->at(0)->key;
    const QPoint start = position;
    const QPoint end(position.x() + 40, position.y() - 20);
    QTest::mousePress(plot, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(plot, end, 10);
    QTest::mouseRelease(plot, Qt::LeftButton, Qt::NoModifier, end);
    QCoreApplication::processEvents();
    QVERIFY(upper->dataCount() == 1);
    QVERIFY(std::abs(upper->data()->at(0)->key - originalX) > 1.0e-9);

    const double movedX = upper->data()->at(0)->key;
    QVERIFY(markerPointPixel(upper, position));
    const QPoint secondStart = position;
    const QPoint secondEnd(position.x() + 30, position.y());
    QTest::mousePress(plot, Qt::LeftButton, Qt::NoModifier, secondStart);
    QTest::mouseMove(plot, secondEnd, 10);
    QTest::keyClick(plot, Qt::Key_Escape);
    QCoreApplication::processEvents();
    QVERIFY(upper->dataCount() == 1);
    QVERIFY(std::abs(upper->data()->at(0)->key - movedX) < 1.0e-9);
  }

  void escapeAfterReleaseUndoesLastDrag() {
    XFoilInverseDesignWidget widget;
    beginSetup(widget);
    startEditing(widget);
    QCustomPlot* plot = cpPlot(widget);
    QVERIFY(plot != nullptr);
    QPoint position;
    QVERIFY(curvePointPixel(
        graphOf(plot, "inverseCpTargetUpperGraph"), position));
    QTest::mouseClick(plot, Qt::LeftButton, Qt::ControlModifier, position);
    QCoreApplication::processEvents();
    QCPGraph* upper = graphOf(plot, "inverseCpUserUpperGraph");
    QVERIFY(upper != nullptr);
    QVERIFY(markerPointPixel(upper, position));
    const double originalX = upper->data()->at(0)->key;
    const QPoint start = position;
    const QPoint end(position.x() + 40, position.y() - 20);
    QTest::mousePress(plot, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(plot, end, 10);
    QTest::mouseRelease(plot, Qt::LeftButton, Qt::NoModifier, end);
    QCoreApplication::processEvents();
    QVERIFY(std::abs(upper->data()->at(0)->key - originalX) > 1.0e-9);

    QTest::keyClick(plot, Qt::Key_Escape);
    QCoreApplication::processEvents();
    QCOMPARE(upper->dataCount(), 1);
    QVERIFY(std::abs(upper->data()->at(0)->key - originalX) < 1.0e-9);
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("fullInverseStatusLabel")) == nullptr);
  }

  void differencePlotFollowsMovedNode() {
    XFoilInverseDesignWidget widget;
    beginSetup(widget);
    startEditing(widget);
    QCustomPlot* plot = cpPlot(widget);
    QVERIFY(plot != nullptr);
    auto* differenceView = dynamic_cast<InverseCpPlotView*>(
        child<QWidget>(widget, "fullInverseCpDifferenceView"));
    QVERIFY(differenceView != nullptr);
    QCustomPlot* differencePlot = differenceView->findChild<QCustomPlot*>(
        QStringLiteral("inverseCpDifferencePlot"));
    QVERIFY(differencePlot != nullptr);
    const double initialUpper = differencePlot->yAxis->range().upper;
    const double initialLower = differencePlot->yAxis->range().lower;

    QPoint position;
    QVERIFY(curvePointPixel(
        graphOf(plot, "inverseCpTargetUpperGraph"), position));
    QTest::mouseClick(plot, Qt::LeftButton, Qt::ControlModifier, position);
    QCoreApplication::processEvents();
    QCPGraph* marker = graphOf(plot, "inverseCpUserUpperGraph");
    QVERIFY(marker != nullptr);
    QVERIFY(markerPointPixel(marker, position));
    const QPoint start = position;
    const QPoint end(position.x(), position.y() - 80);
    QTest::mousePress(plot, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(plot, end, 10);
    QTest::mouseRelease(plot, Qt::LeftButton, Qt::NoModifier, end);
    QCoreApplication::processEvents();

    QCPGraph* difference =
        graphOf(differencePlot, "inverseCpDifferenceUpperGraph");
    QVERIFY(difference != nullptr);
    QVERIFY(difference->dataCount() > 0);
    double minimum = std::numeric_limits<double>::infinity();
    double maximum = -std::numeric_limits<double>::infinity();
    for (int index = 0; index < difference->dataCount(); ++index) {
      const double value = difference->data()->at(index)->value;
      minimum = std::min(minimum, value);
      maximum = std::max(maximum, value);
    }
    const double magnitude = std::max(std::abs(minimum), std::abs(maximum));
    QVERIFY(magnitude > 0.05);
    QVERIFY(differencePlot->yAxis->range().upper >= maximum - 1.0e-9);
    QVERIFY(differencePlot->yAxis->range().lower <= minimum + 1.0e-9);
    QVERIFY(differencePlot->yAxis->range().upper > initialUpper + 0.02 ||
            differencePlot->yAxis->range().lower < initialLower - 0.02);
  }

  void operatingSpecificationIsAvailableFromCpDesign() {
    XFoilInverseDesignWidget widget;
    beginSetup(widget);
    QPushButton* operating = child<QPushButton>(
        widget, "fullInverseOperatingSpecButton");
    QVERIFY(operating != nullptr);
    QVERIFY(operating->isVisible());
    QVERIFY(operating->isEnabled());

    bool applied = false;
    QTimer::singleShot(0, [&applied]() {
      QWidget* modal = QApplication::activeModalWidget();
      auto* dialog = dynamic_cast<InverseOperatingDialog*>(modal);
      if (dialog == nullptr) {
        return;
      }
      dialog->kindCombo()->setCurrentIndex(1);
      dialog->valuesTable()->item(0, 0)->setText(QStringLiteral("1.25"));
      dialog->applyButton()->click();
      applied = true;
    });
    operating->click();
    QCoreApplication::processEvents();
    QVERIFY(applied);
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("fullInverseStatusLabel")) == nullptr);

    auto* tabs = child<QTabWidget>(widget, "fullInverseResultTabs");
    QVERIFY(tabs != nullptr);
    tabs->setCurrentIndex(1);
    QCoreApplication::processEvents();
    QPushButton* editTarget =
        child<QPushButton>(widget, "fullInverseEditTargetButton");
    QVERIFY(editTarget != nullptr);
    QVERIFY(editTarget->isVisible());
    QVERIFY(editTarget->isEnabled());

    bool checked = false;
    QTimer::singleShot(0, [&checked]() {
      QWidget* modal = QApplication::activeModalWidget();
      auto* dialog = dynamic_cast<InverseTargetDialog*>(modal);
      if (dialog == nullptr) {
        return;
      }
      const bool kindMatches =
          dialog->specCombo()->currentData().toInt() ==
          static_cast<int>(
              xfoil::InverseOperatingSpecificationKind::liftCoefficient);
      bool valueMatches = false;
      if (dialog->valuesTable()->rowCount() == 1 &&
          dialog->valuesTable()->item(0, 0) != nullptr) {
        bool ok = false;
        const double value = QLocale().toDouble(
            dialog->valuesTable()->item(0, 0)->text(), &ok);
        valueMatches = ok && std::abs(value - 1.25) < 1.0e-9;
      }
      checked = kindMatches && valueMatches;
      dialog->reject();
    });
    editTarget->click();
    QCoreApplication::processEvents();
    QVERIFY(checked);
  }

  void operatingSpecificationKeepsActiveCpDraft() {
    XFoilInverseDesignWidget widget;
    beginSetup(widget);
    startEditing(widget);
    QCustomPlot* plot = cpPlot(widget);
    QVERIFY(plot != nullptr);
    QPoint position;
    QVERIFY(curvePointPixel(
        graphOf(plot, "inverseCpTargetUpperGraph"), position));
    QTest::mouseClick(plot, Qt::LeftButton, Qt::ControlModifier, position);
    QCoreApplication::processEvents();
    QCPGraph* user = graphOf(plot, "inverseCpUserUpperGraph");
    QVERIFY(user != nullptr);
    QCOMPARE(user->dataCount(), 1);

    QPushButton* operating = child<QPushButton>(
        widget, "fullInverseOperatingSpecButton");
    QVERIFY(operating != nullptr);
    QVERIFY(operating->isVisible());
    QVERIFY(operating->isEnabled());
    bool applied = false;
    QTimer::singleShot(0, [&applied]() {
      QWidget* modal = QApplication::activeModalWidget();
      auto* dialog = dynamic_cast<InverseOperatingDialog*>(modal);
      if (dialog == nullptr) {
        return;
      }
      dialog->kindCombo()->setCurrentIndex(1);
      dialog->valuesTable()->item(0, 0)->setText(QStringLiteral("1.25"));
      dialog->applyButton()->click();
      applied = true;
    });
    operating->click();
    QCoreApplication::processEvents();
    QVERIFY(applied);
    QCOMPARE(user->dataCount(), 1);
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("fullInverseStatusLabel")) == nullptr);
    QVERIFY(child<QPushButton>(
                widget, "fullInverseApplyCpTargetButton")->isVisible());
  }

  void applyPublishesTargetAndKeepsComparison() {
    XFoilInverseDesignWidget widget;
    beginSetup(widget);
    startEditing(widget);
    QCustomPlot* plot = cpPlot(widget);
    QVERIFY(plot != nullptr);
    QPoint position;
    QVERIFY(curvePointPixel(
        graphOf(plot, "inverseCpTargetUpperGraph"), position));
    QTest::mouseClick(plot, Qt::LeftButton, Qt::ControlModifier, position);
    QCoreApplication::processEvents();
    QCPGraph* upper = graphOf(plot, "inverseCpUserUpperGraph");
    QVERIFY(upper != nullptr);
    QVERIFY(markerPointPixel(upper, position));
    const QPoint start = position;
    const QPoint end(position.x(), position.y() - 25);
    QTest::mousePress(plot, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(plot, end, 10);
    QTest::mouseRelease(plot, Qt::LeftButton, Qt::NoModifier, end);
    QCoreApplication::processEvents();

    QPushButton* apply =
        child<QPushButton>(widget, "fullInverseApplyCpTargetButton");
    QVERIFY(apply != nullptr);
    QVERIFY(apply->isEnabled());
    apply->click();
    QCoreApplication::processEvents();

    QVERIFY(widget.isDirty());
    QLabel* geometryHint =
        child<QLabel>(widget, "fullInverseGeometryHint");
    QVERIFY(geometryHint != nullptr);
    QVERIFY(geometryHint->isVisible());
    QVERIFY(upper->dataCount() > 0);
    auto* differenceView = dynamic_cast<InverseCpPlotView*>(
        child<QWidget>(widget, "fullInverseCpDifferenceView"));
    QVERIFY(differenceView != nullptr);
    QCustomPlot* differencePlot = differenceView->findChild<QCustomPlot*>(
        QStringLiteral("inverseCpDifferencePlot"));
    QVERIFY(differencePlot != nullptr);
    QCOMPARE(differencePlot->yAxis->label(),
             QStringLiteral("\u0394Cp"));
    QVERIFY(!apply->isEnabled());
    QVERIFY(!apply->isVisible());
    QVERIFY(child<QPushButton>(
                widget, "fullInverseEditCpTargetButton")->isVisible());
    QVERIFY(child<QPushButton>(
                widget, "fullInverseEditCpTargetButton")->isEnabled());

    QPushButton* edit = child<QPushButton>(
        widget, "fullInverseEditCpTargetButton");
    edit->click();
    QCoreApplication::processEvents();
    QCOMPARE(upper->dataCount(), 0);
    QCOMPARE(differencePlot->yAxis->label(),
             QStringLiteral("\u0394Cp"));
  }

  void applyOutOfRangeKeepsDraftEditable() {
    XFoilInverseDesignWidget widget;
    beginSetup(widget);
    startEditing(widget);
    QCustomPlot* plot = cpPlot(widget);
    QVERIFY(plot != nullptr);

    bool arranged = false;
    QTimer::singleShot(0, [&arranged]() {
      QWidget* modal = QApplication::activeModalWidget();
      auto* dialog = dynamic_cast<FullCpDraftDialog*>(modal);
      if (dialog == nullptr) {
        return;
      }
      dialog->addButton()->click();
      for (int row = dialog->upperTable()->rowCount() - 1; row >= 0; --row) {
        QTableWidgetItem* type = dialog->upperTable()->item(row, 2);
        if (type != nullptr && type->text() == QStringLiteral("User")) {
          QTableWidgetItem* delta = dialog->upperTable()->item(row, 1);
          if (delta != nullptr) {
            delta->setText(QStringLiteral("10.0"));
            arranged = true;
          }
          break;
        }
      }
      dialog->applyButton()->click();
    });
    child<QPushButton>(
        widget, "fullInverseEditCpControlPointsButton")->click();
    QCoreApplication::processEvents();
    QVERIFY(arranged);

    QCPGraph* upper = graphOf(plot, "inverseCpUserUpperGraph");
    QVERIFY(upper != nullptr);
    QVERIFY(upper->dataCount() > 0);

    QPushButton* apply =
        child<QPushButton>(widget, "fullInverseApplyCpTargetButton");
    QVERIFY(apply != nullptr);
    QVERIFY(apply->isEnabled());
    apply->click();
    QCoreApplication::processEvents();

    QVERIFY(!widget.isDirty());
    QLabel* geometryHint =
        child<QLabel>(widget, "fullInverseGeometryHint");
    QVERIFY(geometryHint != nullptr);
    QVERIFY(geometryHint->isVisible());
    QVERIFY(apply->isEnabled());
    QVERIFY(upper->dataCount() > 0);
    QVERIFY(child<QPushButton>(
                widget, "fullInverseCancelCpEditingButton")->isEnabled());
    QVERIFY(apply->isVisible());
    QVERIFY(!child<QPushButton>(
                 widget, "fullInverseEditCpTargetButton")->isVisible());
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("fullInverseStatusLabel")) == nullptr);
  }

  void cancelLeavesWorkspaceUntouched() {
    XFoilInverseDesignWidget widget;
    beginSetup(widget);
    startEditing(widget);
    QCustomPlot* plot = cpPlot(widget);
    QVERIFY(plot != nullptr);
    QPoint position;
    QVERIFY(curvePointPixel(
        graphOf(plot, "inverseCpTargetUpperGraph"), position));
    QTest::mouseClick(plot, Qt::LeftButton, Qt::ControlModifier, position);
    QCoreApplication::processEvents();
    child<QPushButton>(widget, "fullInverseCancelCpEditingButton")->click();
    QCoreApplication::processEvents();

    QVERIFY(!widget.isDirty());
    QLabel* geometryHint =
        child<QLabel>(widget, "fullInverseGeometryHint");
    QVERIFY(geometryHint != nullptr);
    QVERIFY(geometryHint->isVisible());
    QCPGraph* upper = graphOf(plot, "inverseCpUserUpperGraph");
    QVERIFY(upper != nullptr);
    QCOMPARE(upper->dataCount(), 0);
    auto* differenceView = dynamic_cast<InverseCpPlotView*>(
        child<QWidget>(widget, "fullInverseCpDifferenceView"));
    QVERIFY(differenceView != nullptr);
    QCustomPlot* differencePlot = differenceView->findChild<QCustomPlot*>(
        QStringLiteral("inverseCpDifferencePlot"));
    QVERIFY(differencePlot != nullptr);
    QCOMPARE(differencePlot->yAxis->label(),
             QStringLiteral("\u0394Cp"));
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("fullInverseStatusLabel")) == nullptr);
    QVERIFY(child<QPushButton>(
                widget, "fullInverseEditCpTargetButton")->isVisible());
    QVERIFY(!child<QPushButton>(
                 widget, "fullInverseApplyCpTargetButton")->isVisible());
  }

  void externalFullTargetOpensWithoutDirtyAndClears() {
    XFoilInverseDesignWidget widget;
    beginSetup(widget);
    xfoil::InverseCpTarget target;
    xfoil::InverseCpConversionContext context;
    context.machNumber = 0.0;
    const auto stagnation =
        xfoil::pressureCoefficientFromIncompressibleQ(0.0, context);
    QVERIFY(stagnation.isOk());
    const double cp0 = stagnation.value() - 1.0e-9;
    target.upper = {{0.0, cp0}, {0.001, cp0}, {0.005, cp0},
                    {0.010, cp0}, {0.5, -1.0}, {1.0, -0.2}};
    target.lower = {{0.0, cp0}, {0.001, cp0}, {0.005, cp0},
                    {0.010, cp0}, {0.5, 0.5}, {1.0, -0.1}};
    QVERIFY(widget.openFullCpDraftFromExternalTarget(
                target, context, QStringLiteral("from Analysis"))
                .isOk());
    QVERIFY(widget.hasLocalCpDraft());
    QVERIFY(!widget.isDirty());
    QVERIFY(child<QPushButton>(
                widget, "fullInverseApplyCpTargetButton")->isVisible());
    QVERIFY(child<QPushButton>(
                widget, "fullInverseCreateCpFromAnalysisButton")->isVisible());

    widget.clearExternalCpDrafts();
    QVERIFY(!widget.hasLocalCpDraft());
    QVERIFY(!widget.isDirty());

    QVERIFY(widget.openFullCpDraftFromExternalTarget(
                target, context, QStringLiteral("from Analysis"))
                .isOk());
    child<QPushButton>(
        widget, "fullInverseApplyCpTargetButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(widget.isDirty(), 5000);
    QVERIFY(widget.fullInverseDirty());
    QVERIFY(widget.hasLocalCpDraft());
  }

  void externalFullBaselineShowsLoadedTarget() {
    XFoilInverseDesignWidget widget;
    beginSetup(widget);
    xfoil::InverseCpTarget target;
    xfoil::InverseCpConversionContext context;
    context.machNumber = 0.0;
    target.upper = {{0.0, 1.0},   {0.1, -1.5}, {0.3, -3.0},
                    {0.6, -4.0},  {0.8, -2.0}, {1.0, -0.2}};
    target.lower = {{0.0, 1.0},   {0.1, 0.8},  {0.3, 0.4},
                    {0.6, 0.1},   {0.8, 0.0},  {1.0, -0.1}};
    QVERIFY(widget.openFullCpDraftFromExternalTarget(target, context).isOk());
    QCustomPlot* plot = cpPlot(widget);
    QCPGraph* baseline = graphOf(plot, "inverseCpBaselineUpperGraph");
    QVERIFY(baseline != nullptr);
    QVERIFY(baseline->dataCount() >= 2);
    bool found = false;
    double value = 0.0;
    const auto data = baseline->data();
    for (int index = 0; index < baseline->dataCount(); ++index) {
      if (std::abs(data->at(index)->key - 0.6) < 1.0e-9) {
        found = true;
        value = data->at(index)->value;
        break;
      }
    }
    QVERIFY(found);
    // The visible y axis negates Cp, so the external Cp = -4.0 must appear
    // as +4.0 on the baseline curve.
    QVERIFY(std::abs(value - 4.0) < 1.0e-6);
  }

  void externalFullBaselineShowsConvertedAnalysisSurface() {
    XFoilInverseDesignWidget widget;
    beginSetup(widget);
    constexpr double kPi = 3.14159265358979323846;
    const int n = 160;
    xfoil::SurfaceDistribution surface;
    surface.kind = xfoil::SurfaceDistributionKind::inviscid;
    for (int index = 0; index <= n; ++index) {
      const double theta = kPi * index / n;
      const double x = 0.5 * (1.0 + std::cos(theta));  // TE upper -> LE
      surface.x.push_back(x);
      surface.y.push_back(0.0);
      surface.cp.push_back(-2.0 - x);
    }
    surface.cp[n] = 1.0;  // leading-edge stagnation, Mach 0
    for (int index = 1; index <= n; ++index) {
      const double theta = kPi * index / n;
      const double x = 0.5 * (1.0 - std::cos(theta));  // LE -> TE lower
      surface.x.push_back(x);
      surface.y.push_back(0.0);
      surface.cp.push_back(0.3 - x);
    }
    const auto converted =
        xfoil::inverseCpTargetFromSurfaceDistribution(surface);
    QVERIFY(converted.isOk());
    xfoil::InverseCpConversionContext context;
    context.machNumber = 0.0;
    QVERIFY(widget.openFullCpDraftFromExternalTarget(converted.value(),
                                                     context)
                .isOk());
    QCustomPlot* plot = cpPlot(widget);
    QCPGraph* baseline = graphOf(plot, "inverseCpBaselineUpperGraph");
    QVERIFY(baseline != nullptr);
    // x/c = 0.5 is an exact panel node; external upper Cp = -2.5, so the
    // negated visible baseline value must be 2.5 (not the inverse current Cp).
    bool found = false;
    double value = 0.0;
    const auto data = baseline->data();
    for (int index = 0; index < baseline->dataCount(); ++index) {
      if (std::abs(data->at(index)->key - 0.5) < 1.0e-9) {
        found = true;
        value = data->at(index)->value;
        break;
      }
    }
    QVERIFY(found);
    QVERIFY(std::abs(value - 2.5) < 1.0e-6);
  }

  void externalInvalidTargetKeepsActiveDraft() {
    XFoilInverseDesignWidget widget;
    beginSetup(widget);
    startEditing(widget);
    QVERIFY(widget.hasLocalCpDraft());
    xfoil::InverseCpTarget invalid;
    invalid.upper = {{0.0, 1.0}};
    invalid.lower = {{0.0, 1.0}, {1.0, -0.1}};
    xfoil::InverseCpConversionContext context;
    context.machNumber = 0.0;
    QVERIFY(widget.openFullCpDraftFromExternalTarget(invalid, context)
                .isErr());
    QVERIFY(widget.hasLocalCpDraft());
    QVERIFY(!widget.isDirty());
    child<QPushButton>(
        widget, "fullInverseCancelCpEditingButton")->click();
    QVERIFY(!widget.hasLocalCpDraft());
    QVERIFY(!widget.isDirty());
  }

  void externalFullTargetRejectsMachMismatchAndWrongMode() {
    XFoilInverseDesignWidget widget;
    beginSetup(widget);
    xfoil::InverseCpTarget target;
    target.upper = {{0.0, 1.0}, {0.5, 1.0}, {1.0, 1.0}};
    target.lower = {{0.0, 1.0}, {0.5, 1.0}, {1.0, 1.0}};
    xfoil::InverseCpConversionContext context;
    context.machNumber = 0.2;
    QVERIFY(widget.openFullCpDraftFromExternalTarget(target, context).isErr());
    QVERIFY(!widget.hasLocalCpDraft());
    QVERIFY(!widget.isDirty());
    context.machNumber = 0.0;
    QVERIFY(widget.setSelectedCpEditingBasis(target, context).isErr());
    QVERIFY(!widget.hasLocalCpDraft());
    QVERIFY(!widget.isDirty());
  }

  void controlPointDialogAppliesToSameDraft() {
    XFoilInverseDesignWidget widget;
    beginSetup(widget);
    startEditing(widget);
    QCustomPlot* plot = cpPlot(widget);
    QVERIFY(plot != nullptr);

    bool acted = false;
    QTimer::singleShot(0, [&acted]() {
      QWidget* modal = QApplication::activeModalWidget();
      auto* dialog = dynamic_cast<FullCpDraftDialog*>(modal);
      if (dialog == nullptr) {
        return;
      }
      if (dialog->upperTable() == nullptr ||
          dialog->lowerTable() == nullptr) {
        dialog->reject();
        return;
      }
      bool fixedRow = false;
      for (int row = 0; row < dialog->upperTable()->rowCount(); ++row) {
        QTableWidgetItem* type = dialog->upperTable()->item(row, 2);
        if (type != nullptr && type->text() == QStringLiteral("Fixed")) {
          fixedRow = true;
          QVERIFY(!(type->flags() & Qt::ItemIsEditable));
        }
      }
      if (!fixedRow) {
        dialog->reject();
        return;
      }
      dialog->addButton()->click();
      dialog->applyButton()->click();
      acted = true;
    });
    QPushButton* edit = child<QPushButton>(
        widget, "fullInverseEditCpControlPointsButton");
    QVERIFY(edit != nullptr);
    QVERIFY(edit->isEnabled());
    edit->click();
    QCoreApplication::processEvents();
    QVERIFY(acted);
    QCPGraph* user = graphOf(plot, "inverseCpUserUpperGraph");
    QVERIFY(user != nullptr);
    QVERIFY(user->dataCount() > 0);
  }
};

int runXFoilInverseDesignWidgetCpEditingTests(int argc, char** argv) {
  XFoilInverseDesignWidgetCpEditingTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "XFoilInverseDesignWidgetCpEditingTests.moc"

// End: tests/gui/XFoilInverseDesignWidgetCpEditingTests.cpp
