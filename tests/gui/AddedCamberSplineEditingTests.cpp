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

// File: tests/gui/AddedCamberSplineEditingTests.cpp
// CDES-SPL-2 graphical Added-Camber editing lifecycle and interaction.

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
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPoint>
#include <QPushButton>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTabWidget>
#include <QTimer>
#include <QWidget>
#include <QtTest/QTest>

#include "CamberDraftDialog.h"
#include "CamberSplineControlPointDialog.h"
#include "qcustomplot.h"
#include "xfoil/CamberDesignConversion.h"
#include "xfoil/core/geometry/Naca.h"
#include "xfoil/geometry/AirfoilGeometry.h"
#include "xfoil/gui/XFoilCamberDesignWidget.h"

namespace {

using xfoil::Point2D;
using xfoil::geometry::AirfoilGeometry;
using xfoil::gui::CamberDraftDialog;
using xfoil::gui::CamberSplineControlPointDialog;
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

QStackedWidget* actionStack(QWidget& widget) {
  auto* stack = widget.findChild<QStackedWidget*>(
      QStringLiteral("addedCamberActionStack"));
  Q_ASSERT(stack != nullptr);
  return stack;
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

QString number(double value) {
  return QLocale().toString(value, 'g', 12);
}

void setCell(QTableWidget* table, int row, int column,
             const QString& text) {
  table->item(row, column)->setText(text);
}

CamberDraftDialog* openDialog(XFoilCamberDesignWidget& widget,
                              const char* name) {
  QDialog* dialog =
      widget.findChild<QDialog*>(QString::fromLatin1(name));
  return static_cast<CamberDraftDialog*>(dialog);
}

void stageLoading(XFoilCamberDesignWidget& widget) {
  button(widget, "addedLoadingEditButton")->click();
  QTRY_VERIFY_WITH_TIMEOUT(
      openDialog(widget, "loadingDraftDialog") != nullptr, 5000);
  CamberDraftDialog* dialog =
      openDialog(widget, "loadingDraftDialog");
  QVERIFY(dialog != nullptr);
  QTableWidget* table = dialog->table();
  dialog->addButton()->click();
  setCell(table, 2, 0, number(0.5));
  setCell(table, 2, 1, number(0.8));
  button(*dialog, "draftApplyButton")->click();
  QTRY_VERIFY_WITH_TIMEOUT(!widget.isBusy(), 5000);
  QTRY_VERIFY_WITH_TIMEOUT(
      openDialog(widget, "loadingDraftDialog") == nullptr, 5000);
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

void ctrlClick(QWidget* target, const QPoint& position) {
  sendMouse(target, QEvent::MouseButtonPress, position, Qt::LeftButton,
            Qt::LeftButton, Qt::ControlModifier);
  sendMouse(target, QEvent::MouseButtonRelease, position, Qt::LeftButton,
            Qt::NoButton, Qt::ControlModifier);
}

void altClick(QWidget* target, const QPoint& position) {
  sendMouse(target, QEvent::MouseButtonPress, position, Qt::LeftButton,
            Qt::LeftButton, Qt::AltModifier);
  sendMouse(target, QEvent::MouseButtonRelease, position, Qt::LeftButton,
            Qt::NoButton, Qt::AltModifier);
}

void sendCtrlRight(QWidget* target, const QPoint& position) {
  sendMouse(target, QEvent::MouseButtonPress, position, Qt::RightButton,
            Qt::RightButton, Qt::ControlModifier);
  sendMouse(target, QEvent::MouseButtonRelease, position, Qt::RightButton,
            Qt::NoButton, Qt::ControlModifier);
}

bool hasNode(QCPGraph* graph, double x, double y,
             double tolerance = 1.0e-2) {
  const auto data = graph->data();
  for (auto it = data->constBegin(); it != data->constEnd(); ++it) {
    if (std::abs(it->key - x) <= tolerance &&
        std::abs(it->value - y) <= tolerance) {
      return true;
    }
  }
  return false;
}

void startEditing(XFoilCamberDesignWidget& widget) {
  button(widget, "addedCamberEditButton")->click();
  QCoreApplication::processEvents();
  QCOMPARE(actionStack(widget)->currentIndex(), 1);
}

}  // namespace

class AddedCamberSplineEditingTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void editStartsGraphicalDraftAndCancelRestores() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    const AirfoilGeometry before = *widget.geometry();
    startEditing(widget);
    QVERIFY(!widget.isDirty());
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("None"));
    QCustomPlot* plot = plotOf(widget, "addedCamberPlot");
    QVERIFY(!graphOf(plot, "addedCamberGraph")->visible());
    QVERIFY(graphOf(plot, "addedCamberBaselineGraph")->visible());
    QVERIFY(graphOf(plot, "addedCamberEditedGraph")->visible());
    QVERIFY(graphOf(plot, "addedCamberNodeGraph")->visible());
    QCOMPARE(graphOf(plot, "addedCamberNodeGraph")->dataCount(), 2);
    QLabel* legend =
        widget.findChild<QLabel*>(
            QStringLiteral("addedCamberDraftLegendLabel"));
    QVERIFY(legend != nullptr);
    QVERIFY(legend->isVisible());
    QVERIFY(legend->text().contains(QStringLiteral("Baseline")));
    QVERIFY(legend->text().contains(QStringLiteral("Edited")));
    QVERIFY(!button(widget, "addedCamberEditButton")->isVisible());
    QVERIFY(!button(widget, "addedCamberCurrentButton")->isVisible());
    QVERIFY(button(widget, "addedCamberControlPointsButton")->isVisible());
    QVERIFY(button(widget, "addedCamberApplyButton")->isVisible());
    QCOMPARE(button(widget, "addedCamberApplyButton")->text(),
             QStringLiteral("Finish editing"));
    QVERIFY(button(widget, "addedCamberCancelButton")->isVisible());
    QVERIFY(button(widget, "addedCamberShowValuesButton")->isVisible());

    button(widget, "addedCamberCancelButton")->click();
    QCoreApplication::processEvents();
    QCOMPARE(actionStack(widget)->currentIndex(), 0);
    QVERIFY(!widget.isDirty());
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("None"));
    QVERIFY(equalCoordinates(*widget.geometry(), before));
    QVERIFY(graphOf(plot, "addedCamberGraph")->visible());
    QVERIFY(!graphOf(plot, "addedCamberBaselineGraph")->visible());
  }

  void ctrlAddAltDeleteAndWorkspaceUnchanged() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    startEditing(widget);
    QCustomPlot* plot = plotOf(widget, "addedCamberPlot");
    QCPGraph* nodes = graphOf(plot, "addedCamberNodeGraph");
    QCOMPARE(nodes->dataCount(), 2);
    ctrlClick(plot, pixelOf(plot, 0.5, 0.0));
    QCoreApplication::processEvents();
    QCOMPARE(nodes->dataCount(), 3);
    QVERIFY(hasNode(nodes, 0.5, 0.0));
    QVERIFY(!widget.isDirty());
    altClick(plot, pixelOf(plot, 0.5, 0.0));
    QCoreApplication::processEvents();
    QCOMPARE(nodes->dataCount(), 2);
    QVERIFY(!widget.isDirty());
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("None"));
  }

  void dragMovesNodeAndEscapeRestores() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    startEditing(widget);
    QCustomPlot* plot = plotOf(widget, "addedCamberPlot");
    QCPGraph* nodes = graphOf(plot, "addedCamberNodeGraph");
    ctrlClick(plot, pixelOf(plot, 0.5, 0.0));
    QCoreApplication::processEvents();
    QVERIFY(hasNode(nodes, 0.5, 0.0));

    const QPoint from = pixelOf(plot, 0.5, 0.0);
    const QPoint to = pixelOf(plot, 0.6, 0.01);
    sendMouse(plot, QEvent::MouseButtonPress, from, Qt::LeftButton,
              Qt::LeftButton);
    sendMouse(plot, QEvent::MouseMove, to, Qt::NoButton,
              Qt::LeftButton);
    sendMouse(plot, QEvent::MouseButtonRelease, to, Qt::LeftButton,
              Qt::NoButton);
    QCoreApplication::processEvents();
    QVERIFY(hasNode(nodes, 0.6, 0.01));

    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(plot, &escape);
    QCoreApplication::processEvents();
    QVERIFY(hasNode(nodes, 0.5, 0.0));
    QVERIFY(!widget.isDirty());

    sendMouse(plot, QEvent::MouseButtonPress, from, Qt::LeftButton,
              Qt::LeftButton);
    sendMouse(plot, QEvent::MouseMove, to, Qt::NoButton,
              Qt::LeftButton);
    QApplication::sendEvent(plot, &escape);
    QCoreApplication::processEvents();
    QVERIFY(hasNode(nodes, 0.5, 0.0));
    sendMouse(plot, QEvent::MouseButtonRelease, to, Qt::LeftButton,
              Qt::NoButton);
    QVERIFY(!widget.isDirty());
  }

  void applyCommitsAndShowsReadonlyValues() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    startEditing(widget);
    QCustomPlot* plot = plotOf(widget, "addedCamberPlot");
    ctrlClick(plot, pixelOf(plot, 0.5, 0.0));
    QCoreApplication::processEvents();
    const QPoint from = pixelOf(plot, 0.5, 0.0);
    const QPoint to = pixelOf(plot, 0.55, 0.01);
    sendMouse(plot, QEvent::MouseButtonPress, from, Qt::LeftButton,
              Qt::LeftButton);
    sendMouse(plot, QEvent::MouseMove, to, Qt::NoButton,
              Qt::LeftButton);
    sendMouse(plot, QEvent::MouseButtonRelease, to, Qt::LeftButton,
              Qt::NoButton);
    QCoreApplication::processEvents();

    button(widget, "addedCamberShowValuesButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(
        widget.findChild<QDialog*>(
            QStringLiteral("camberValuesDialog")) != nullptr,
        5000);
    auto* valuesDialog = widget.findChild<QDialog*>(
        QStringLiteral("camberValuesDialog"));
    auto* valuesTable = valuesDialog->findChild<QTableWidget*>(
        QStringLiteral("camberValuesTable"));
    auto* valuesStatus = valuesDialog->findChild<QLabel*>(
        QStringLiteral("camberValuesStatusLabel"));
    QVERIFY(valuesTable != nullptr);
    QVERIFY(valuesStatus != nullptr);
    QCOMPARE(valuesTable->rowCount(), 3);
    QCOMPARE(valuesStatus->text(),
             QStringLiteral("Draft values \u2014 not yet applied"));
    QCOMPARE(valuesTable->editTriggers(),
             QAbstractItemView::NoEditTriggers);

    const AirfoilGeometry before = *widget.geometry();
    button(widget, "addedCamberApplyButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!widget.isBusy(), 5000);
    QTRY_COMPARE(labelText(widget, "stagingValueLabel"),
                 QStringLiteral("Camber"));
    QVERIFY(widget.isDirty());
    QVERIFY(equalCoordinates(*widget.geometry(), before));
    QCOMPARE(actionStack(widget)->currentIndex(), 0);
    QCOMPARE(widget.statusMessage(),
             QStringLiteral("Added camber applied"));
    QVERIFY(graphOf(plot, "addedCamberComparisonGraph")->visible());
    QVERIFY(graphOf(plot, "addedCamberAppliedNodeGraph")->visible());
    QVERIFY(!graphOf(plot, "addedCamberGraph")->visible());
    QCOMPARE(valuesStatus->text(),
             QStringLiteral("Current workspace values"));
    QCOMPARE(valuesTable->rowCount(), 3);

    button(widget, "stagingClearButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!widget.isBusy(), 5000);
    QVERIFY(!graphOf(plot, "addedCamberComparisonGraph")->visible());
    QVERIFY(graphOf(plot, "addedCamberGraph")->visible());
  }

  void loadingBaselineConfirmationNoAndYes() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    stageLoading(widget);
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("Loading"));
    const AirfoilGeometry before = *widget.geometry();
    const bool dirtyBefore = widget.isDirty();

    QTimer noTimer;
    clickNextMessageBox(QMessageBox::No, noTimer);
    button(widget, "addedCamberEditButton")->click();
    QCoreApplication::processEvents();
    QCOMPARE(actionStack(widget)->currentIndex(), 0);
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("Loading"));
    QCOMPARE(widget.isDirty(), dirtyBefore);
    QVERIFY(equalCoordinates(*widget.geometry(), before));

    QTimer yesTimer;
    clickNextMessageBox(QMessageBox::Yes, yesTimer);
    button(widget, "addedCamberEditButton")->click();
    QCoreApplication::processEvents();
    QCOMPARE(actionStack(widget)->currentIndex(), 1);
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("Loading"));
    QCOMPARE(widget.isDirty(), dirtyBefore);
    button(widget, "addedCamberCancelButton")->click();
    QCoreApplication::processEvents();
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("Loading"));
    QCOMPARE(widget.isDirty(), dirtyBefore);
    QVERIFY(equalCoordinates(*widget.geometry(), before));

    QTimer applyTimer;
    clickNextMessageBox(QMessageBox::Yes, applyTimer);
    button(widget, "addedCamberEditButton")->click();
    QCoreApplication::processEvents();
    QCOMPARE(actionStack(widget)->currentIndex(), 1);
    button(widget, "addedCamberApplyButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!widget.isBusy(), 5000);
    QTRY_COMPARE(labelText(widget, "stagingValueLabel"),
                 QStringLiteral("Camber"));
    QVERIFY(widget.isDirty());
    QVERIFY(equalCoordinates(*widget.geometry(), before));
    QCOMPARE(graphOf(plotOf(widget, "addedLoadingPlot"),
                     "addedLoadingGraph")
                 ->dataCount(),
             0);
  }

  void blockedOperationsAndHostCallsDuringDraft() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    stageLoading(widget);
    QTimer timer;
    clickNextMessageBox(QMessageBox::Yes, timer);
    button(widget, "addedCamberEditButton")->click();
    QCoreApplication::processEvents();
    QCOMPARE(actionStack(widget)->currentIndex(), 1);

    QVERIFY(!button(widget, "addedLoadingEditButton")->isEnabled());
    QVERIFY(!button(widget, "createLoadingFromAnalysisButton")
                 ->isEnabled());
    QVERIFY(!button(widget, "stagingScaleButton")->isEnabled());
    QVERIFY(!button(widget, "stagingClearButton")->isEnabled());
    QVERIFY(!button(widget, "stagingAddButton")->isEnabled());
    QVERIFY(!button(widget, "geometryApplyButton")->isEnabled());
    QVERIFY(!combo(widget, "geometryOperationCombo")->isEnabled());
    QVERIFY(!button(widget, "resetToSourceButton")->isEnabled());
    QVERIFY(button(widget, "addedCamberApplyButton")->isEnabled());
    QVERIFY(button(widget, "addedCamberCancelButton")->isEnabled());
    QVERIFY(button(widget, "addedCamberControlPointsButton")->isEnabled());
    QVERIFY(button(widget, "addedCamberShowValuesButton")->isEnabled());

    const auto adopted = widget.setGeometry(makeNaca(12));
    QVERIFY(adopted.isErr());
    QCOMPARE(adopted.error().code, std::string{"gui.cdesDraftOpen"});
    const auto reset = widget.resetToSource();
    QVERIFY(reset.isErr());
    QCOMPARE(reset.error().code, std::string{"gui.cdesDraftOpen"});
    xfoil::AddedLoadingDraft emptyDraft;
    const auto opened = widget.openAddedLoadingDraft(emptyDraft);
    QVERIFY(opened.isErr());
    QCOMPARE(opened.error().code, std::string{"gui.cdesDraftOpen"});
  }

  void tabSwitchKeepsDraftAndCancelsDrag() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    startEditing(widget);
    QCustomPlot* plot = plotOf(widget, "addedCamberPlot");
    QCPGraph* nodes = graphOf(plot, "addedCamberNodeGraph");
    ctrlClick(plot, pixelOf(plot, 0.5, 0.0));
    QCoreApplication::processEvents();
    const QPoint from = pixelOf(plot, 0.5, 0.0);
    const QPoint to = pixelOf(plot, 0.6, 0.01);
    sendMouse(plot, QEvent::MouseButtonPress, from, Qt::LeftButton,
              Qt::LeftButton);
    sendMouse(plot, QEvent::MouseMove, to, Qt::NoButton,
              Qt::LeftButton);
    auto* tabs =
        widget.findChild<QTabWidget*>(QStringLiteral("stagingTabs"));
    QVERIFY(tabs != nullptr);
    tabs->setCurrentIndex(1);
    QCoreApplication::processEvents();
    QCOMPARE(tabs->currentIndex(), 1);
    QCOMPARE(actionStack(widget)->currentIndex(), 1);
    QVERIFY(hasNode(nodes, 0.5, 0.0));
    QVERIFY(!button(widget, "addedLoadingEditButton")->isEnabled());
    tabs->setCurrentIndex(0);
    QCoreApplication::processEvents();
    QCOMPARE(actionStack(widget)->currentIndex(), 1);
    QVERIFY(!widget.isDirty());
    button(widget, "addedCamberCancelButton")->click();
    QCoreApplication::processEvents();
    QCOMPARE(actionStack(widget)->currentIndex(), 0);
  }

  void controlPointDialogEditsTheSameDraft() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    startEditing(widget);
    QCustomPlot* plot = plotOf(widget, "addedCamberPlot");
    QCPGraph* nodes = graphOf(plot, "addedCamberNodeGraph");
    ctrlClick(plot, pixelOf(plot, 0.5, 0.0));
    QCoreApplication::processEvents();
    QCOMPARE(nodes->dataCount(), 3);

    button(widget, "addedCamberControlPointsButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(
        widget.findChild<QDialog*>(
            QStringLiteral("camberSplineControlPointDialog")) != nullptr,
        5000);
    auto* dialog = static_cast<CamberSplineControlPointDialog*>(
        widget.findChild<QDialog*>(
            QStringLiteral("camberSplineControlPointDialog")));
    QVERIFY(dialog != nullptr);
    QCOMPARE(dialog->table()->rowCount(), 3);
    dialog->addButton()->click();
    QCOMPARE(dialog->table()->rowCount(), 4);
    dialog->applyButton()->click();
    QTRY_VERIFY_WITH_TIMEOUT(
        widget.findChild<QDialog*>(
            QStringLiteral("camberSplineControlPointDialog")) == nullptr,
        5000);
    QCOMPARE(nodes->dataCount(), 4);
    QVERIFY(!widget.isDirty());
    button(widget, "addedCamberCancelButton")->click();
    QCoreApplication::processEvents();
    QCOMPARE(actionStack(widget)->currentIndex(), 0);
  }

  void sampleMarkerToggleKeepsDraftNodes() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    startEditing(widget);
    QCustomPlot* plot = plotOf(widget, "addedCamberPlot");
    QCPGraph* nodes = graphOf(plot, "addedCamberNodeGraph");
    ctrlClick(plot, pixelOf(plot, 0.5, 0.0));
    QCoreApplication::processEvents();
    QCOMPARE(nodes->dataCount(), 3);
    sendCtrlRight(plot, plot->axisRect()->rect().center());
    QCoreApplication::processEvents();
    QVERIFY(nodes->visible());
    QCOMPARE(nodes->dataCount(), 3);
    QVERIFY(!widget.isDirty());
    button(widget, "addedCamberCancelButton")->click();
  }
};

int runAddedCamberSplineEditingTests(int argc, char** argv) {
  AddedCamberSplineEditingTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "AddedCamberSplineEditingTests.moc"

// End: tests/gui/AddedCamberSplineEditingTests.cpp
