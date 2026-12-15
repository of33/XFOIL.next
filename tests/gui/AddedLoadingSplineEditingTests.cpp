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

// File: tests/gui/AddedLoadingSplineEditingTests.cpp
// CDES-SPL-3 graphical Added-Loading editing lifecycle and interaction.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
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

#include "CamberSplineControlPointDialog.h"
#include "plots/CamberStagingPlotView.h"
#include "qcustomplot.h"
#include "xfoil/CamberDesignConversion.h"
#include "xfoil/CamberSplineDraft.h"
#include "xfoil/core/geometry/Naca.h"
#include "xfoil/geometry/AirfoilGeometry.h"
#include "xfoil/gui/XFoilCamberDesignWidget.h"

namespace {

using xfoil::Point2D;
using xfoil::geometry::AirfoilGeometry;
using xfoil::gui::CamberStagingPlotView;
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

QStackedWidget* loadingStack(QWidget& widget) {
  auto* stack = widget.findChild<QStackedWidget*>(
      QStringLiteral("addedLoadingActionStack"));
  Q_ASSERT(stack != nullptr);
  return stack;
}

CamberStagingPlotView* loadingView(QWidget& widget) {
  auto* view = widget.findChild<QWidget*>(
      QStringLiteral("addedLoadingView"));
  Q_ASSERT(view != nullptr);
  return static_cast<CamberStagingPlotView*>(view);
}

void startEditing(XFoilCamberDesignWidget& widget) {
  button(widget, "addedLoadingEditButton")->click();
  QCoreApplication::processEvents();
  QCOMPARE(loadingStack(widget)->currentIndex(), 1);
}

void openDraft(XFoilCamberDesignWidget& widget,
               std::vector<xfoil::AddedLoadingPoint> points) {
  xfoil::AddedLoadingDraft draft;
  draft.points = std::move(points);
  QVERIFY(widget.openAddedLoadingDraft(draft, QStringLiteral("test draft"))
              .isOk());
  QCoreApplication::processEvents();
  QCOMPARE(loadingStack(widget)->currentIndex(), 1);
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

double graphYAt(QCPGraph* graph, double x) {
  double bestDistance = std::numeric_limits<double>::infinity();
  double value = 0.0;
  for (auto it = graph->data()->constBegin();
       it != graph->data()->constEnd(); ++it) {
    const double distance = std::abs(it->key - x);
    if (distance < bestDistance) {
      bestDistance = distance;
      value = it->value;
    }
  }
  return value;
}

double maximumGraphY(QCPGraph* graph) {
  double maximum = -std::numeric_limits<double>::infinity();
  for (auto it = graph->data()->constBegin();
       it != graph->data()->constEnd(); ++it) {
    maximum = std::max(maximum, it->value);
  }
  return maximum;
}

}  // namespace

class AddedLoadingSplineEditingTests : public QObject {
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
    auto* tabs =
        widget.findChild<QTabWidget*>(QStringLiteral("stagingTabs"));
    QVERIFY(tabs != nullptr);
    QCOMPARE(tabs->currentIndex(), 1);
    QVERIFY(loadingView(widget)->draftActive());
    QCustomPlot* plot = plotOf(widget, "addedLoadingPlot");
    QVERIFY(!graphOf(plot, "addedLoadingGraph")->visible());
    QVERIFY(graphOf(plot, "addedLoadingBaselineGraph")->visible());
    QVERIFY(graphOf(plot, "addedLoadingEditedGraph")->visible());
    QVERIFY(graphOf(plot, "addedLoadingEndpointGraph")->visible());
    QCOMPARE(graphOf(plot, "addedLoadingEndpointGraph")->dataCount(), 2);
    QCOMPARE(graphOf(plot, "addedLoadingNodeGraph")->dataCount(), 0);
    QVERIFY(!labelText(widget, "addedLoadingSummaryLabel").isEmpty());
    QVERIFY(labelText(widget, "addedLoadingDraftLegendLabel")
                .contains(QStringLiteral("LE/TE")));
    QLabel* derivedLegend =
        widget.findChild<QLabel*>(
            QStringLiteral("addedCamberDraftLegendLabel"));
    QVERIFY(derivedLegend != nullptr);
    QVERIFY(!derivedLegend->isHidden());
    QVERIFY(derivedLegend->text().contains(QStringLiteral("Live")));
    tabs->setCurrentIndex(0);
    QCoreApplication::processEvents();
    QVERIFY(derivedLegend->isVisible());
    tabs->setCurrentIndex(1);
    QCoreApplication::processEvents();
    QVERIFY(button(widget, "addedLoadingApplyButton")->isVisible());
    QCOMPARE(button(widget, "addedLoadingApplyButton")->text(),
             QStringLiteral("Finish editing"));
    QVERIFY(button(widget, "addedLoadingControlPointsButton")->isVisible());
    QVERIFY(button(widget, "addedLoadingCancelButton")->isVisible());

    button(widget, "addedLoadingCancelButton")->click();
    QCoreApplication::processEvents();
    QCOMPARE(loadingStack(widget)->currentIndex(), 0);
    QVERIFY(!loadingView(widget)->draftActive());
    QVERIFY(!widget.isDirty());
    QVERIFY(equalCoordinates(*widget.geometry(), before));
    QVERIFY(graphOf(plot, "addedLoadingGraph")->visible());
    QVERIFY(!graphOf(plot, "addedLoadingBaselineGraph")->visible());
  }

  void addDeleteEndpointsAndVerticalEndpointDrag() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    startEditing(widget);
    QCustomPlot* plot = plotOf(widget, "addedLoadingPlot");
    QCPGraph* nodes = graphOf(plot, "addedLoadingNodeGraph");
    QCPGraph* endpoints = graphOf(plot, "addedLoadingEndpointGraph");
    ctrlClick(plot, pixelOf(plot, 0.5, 0.0));
    QCoreApplication::processEvents();
    QCOMPARE(nodes->dataCount(), 1);
    altClick(plot, pixelOf(plot, 0.5, 0.0));
    QCoreApplication::processEvents();
    QCOMPARE(nodes->dataCount(), 0);
    altClick(plot, pixelOf(plot, 0.0, 0.0));
    QCoreApplication::processEvents();
    QCOMPARE(endpoints->dataCount(), 2);

    const QPoint from = pixelOf(plot, 0.0, 0.0);
    const QPoint to = pixelOf(plot, 0.2, 0.05);
    sendMouse(plot, QEvent::MouseButtonPress, from, Qt::LeftButton,
              Qt::LeftButton);
    sendMouse(plot, QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
    sendMouse(plot, QEvent::MouseButtonRelease, to, Qt::LeftButton,
              Qt::NoButton);
    QCoreApplication::processEvents();
    QCOMPARE(endpoints->dataCount(), 2);
    QVERIFY(hasNode(endpoints, 0.0, 0.05));
    QVERIFY(!widget.isDirty());
  }

  void dragUpdatesLiveLoadingCamberAndSummary() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    startEditing(widget);
    QCustomPlot* plot = plotOf(widget, "addedLoadingPlot");
    QCPGraph* nodes = graphOf(plot, "addedLoadingNodeGraph");
    ctrlClick(plot, pixelOf(plot, 0.5, 0.0));
    QCoreApplication::processEvents();
    QCOMPARE(nodes->dataCount(), 1);
    const QPoint from = pixelOf(plot, 0.5, 0.0);
    const QPoint to = pixelOf(plot, 0.5, 0.8);
    sendMouse(plot, QEvent::MouseButtonPress, from, Qt::LeftButton,
              Qt::LeftButton);
    sendMouse(plot, QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
    sendMouse(plot, QEvent::MouseButtonRelease, to, Qt::LeftButton,
              Qt::NoButton);
    QCoreApplication::processEvents();
    QVERIFY(hasNode(nodes, 0.5, 0.8));
    QVERIFY(maximumGraphY(graphOf(plot, "addedLoadingEditedGraph")) > 0.7);
    QVERIFY(maximumGraphY(graphOf(plotOf(widget, "addedCamberPlot"),
                                  "addedCamberEditedGraph")) > 0.0);
    QVERIFY(labelText(widget, "addedLoadingSummaryLabel")
                .contains(QStringLiteral("CL")));

    button(widget, "addedLoadingShowValuesButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(
        widget.findChild<QDialog*>(
            QStringLiteral("loadingValuesDialog")) != nullptr,
        5000);
    auto* valuesDialog = widget.findChild<QDialog*>(
        QStringLiteral("loadingValuesDialog"));
    auto* table = valuesDialog->findChild<QTableWidget*>(
        QStringLiteral("loadingValuesTable"));
    QVERIFY(table != nullptr);
    QCOMPARE(table->rowCount(), 3);
    QCOMPARE(valuesDialog->findChild<QLabel*>(
                 QStringLiteral("loadingValuesStatusLabel"))
                 ->text(),
             QStringLiteral("Draft values \u2014 not yet applied"));
    QCOMPARE(table->editTriggers(), QAbstractItemView::NoEditTriggers);
    valuesDialog->close();

    button(widget, "addedCamberShowValuesButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(
        widget.findChild<QDialog*>(
            QStringLiteral("camberValuesDialog")) != nullptr,
        5000);
    auto* camberDialog = widget.findChild<QDialog*>(
        QStringLiteral("camberValuesDialog"));
    auto* camberTable = camberDialog->findChild<QTableWidget*>(
        QStringLiteral("camberValuesTable"));
    QVERIFY(camberTable != nullptr);
    QVERIFY(camberTable->rowCount() > 3);
    QCOMPARE(camberDialog->findChild<QLabel*>(
                 QStringLiteral("camberValuesStatusLabel"))
                 ->text(),
             QStringLiteral("Draft values \u2014 not yet applied"));
    camberDialog->close();
    QVERIFY(!widget.isDirty());
  }

  void escapeRestoresAfterDrag() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    startEditing(widget);
    QCustomPlot* plot = plotOf(widget, "addedLoadingPlot");
    QCPGraph* nodes = graphOf(plot, "addedLoadingNodeGraph");
    ctrlClick(plot, pixelOf(plot, 0.5, 0.0));
    QCoreApplication::processEvents();
    const QPoint from = pixelOf(plot, 0.5, 0.0);
    const QPoint to = pixelOf(plot, 0.5, 0.8);
    sendMouse(plot, QEvent::MouseButtonPress, from, Qt::LeftButton,
              Qt::LeftButton);
    sendMouse(plot, QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
    sendMouse(plot, QEvent::MouseButtonRelease, to, Qt::LeftButton,
              Qt::NoButton);
    QCoreApplication::processEvents();
    QVERIFY(hasNode(nodes, 0.5, 0.8));
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(plot, &escape);
    QCoreApplication::processEvents();
    QVERIFY(hasNode(nodes, 0.5, 0.0));
    QVERIFY(!widget.isDirty());
    button(widget, "addedLoadingCancelButton")->click();
  }

  void slopeBreakPairIsVisibleAndXLocked() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    openDraft(widget, {{0.0, 0.0}, {0.4, 0.1}, {0.4, 0.2}, {1.0, 0.0}});
    QCustomPlot* plot = plotOf(widget, "addedLoadingPlot");
    QCPGraph* slope = graphOf(plot, "addedLoadingSlopeBreakGraph");
    QCOMPARE(slope->dataCount(), 2);
    QCOMPARE(graphOf(plot, "addedLoadingEndpointGraph")->dataCount(), 2);
    QCOMPARE(graphOf(plot, "addedLoadingNodeGraph")->dataCount(), 0);

    const QPoint from = pixelOf(plot, 0.4, 0.1);
    const QPoint to = pixelOf(plot, 0.6, 0.15);
    sendMouse(plot, QEvent::MouseButtonPress, from, Qt::LeftButton,
              Qt::LeftButton);
    sendMouse(plot, QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
    sendMouse(plot, QEvent::MouseButtonRelease, to, Qt::LeftButton,
              Qt::NoButton);
    QCoreApplication::processEvents();
    QCOMPARE(slope->dataCount(), 2);
    QVERIFY(hasNode(slope, 0.4, 0.15));
    QVERIFY(!hasNode(slope, 0.6, 0.15));
    altClick(plot, pixelOf(plot, 0.4, 0.15));
    QCoreApplication::processEvents();
    QCOMPARE(slope->dataCount(), 2);

    button(widget, "addedLoadingControlPointsButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(
        widget.findChild<QDialog*>(
            QStringLiteral("camberSplineControlPointDialog")) != nullptr,
        5000);
    auto* dialog = static_cast<xfoil::gui::CamberSplineControlPointDialog*>(
        widget.findChild<QDialog*>(
            QStringLiteral("camberSplineControlPointDialog")));
    QVERIFY(dialog != nullptr);
    QCOMPARE(dialog->table()->rowCount(), 4);
    QCOMPARE(dialog->table()->item(1, 2)->text(),
             QStringLiteral("Slope break"));
    QCOMPARE(dialog->table()->item(2, 2)->text(),
             QStringLiteral("Slope break"));
    QVERIFY(!(dialog->table()->item(1, 0)->flags() & Qt::ItemIsEditable));
    QVERIFY(!(dialog->table()->item(2, 0)->flags() & Qt::ItemIsEditable));
    dialog->cancelButton()->click();
    button(widget, "addedLoadingCancelButton")->click();
  }

  void cancelLoadingThenCurrentCamberlineHasNoDraftNodes() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    openDraft(widget, {{0.0, 0.0}, {0.2, 0.8}, {0.5, 0.2},
                       {0.75, 0.5}, {1.0, 0.0}});
    QCustomPlot* loadingPlot = plotOf(widget, "addedLoadingPlot");
    sendCtrlRight(loadingPlot, loadingPlot->axisRect()->rect().center());
    QCoreApplication::processEvents();
    button(widget, "addedLoadingCancelButton")->click();
    QCoreApplication::processEvents();
    button(widget, "addedCamberCurrentButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!widget.isBusy(), 5000);
    auto* tabs =
        widget.findChild<QTabWidget*>(QStringLiteral("stagingTabs"));
    QVERIFY(tabs != nullptr);
    QCOMPARE(tabs->currentIndex(), 0);
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("Camber"));
    QCustomPlot* camberPlot = plotOf(widget, "addedCamberPlot");
    QVERIFY(!graphOf(camberPlot, "addedCamberNodeGraph")->visible());
    QVERIFY(!graphOf(camberPlot, "addedCamberSlopeBreakGraph")->visible());
    QVERIFY(!graphOf(camberPlot, "addedCamberActiveNodeGraph")->visible());
    QVERIFY(graphOf(camberPlot, "addedCamberGraph")->visible());
    QCOMPARE(graphOf(camberPlot, "addedCamberGraph")
                 ->scatterStyle()
                 .shape(),
             QCPScatterStyle::ssNone);
  }

  void loadingDraftFitsYRangeToMaximum() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    openDraft(widget, {{0.0, 0.0}, {0.5, 0.8}, {1.0, 0.0}});
    QCustomPlot* plot = plotOf(widget, "addedLoadingPlot");
    QVERIFY(plot->yAxis->range().upper > 0.8);
    QVERIFY(plot->yAxis->range().lower <= 0.0);
    button(widget, "addedLoadingCancelButton")->click();
  }

  void loadingPlotShowsDenseSplineCurve() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    openDraft(widget, {{0.0, 0.0}, {0.2, 0.8}, {0.5, 0.2},
                       {0.75, 0.5}, {1.0, 0.0}});
    QCustomPlot* plot = plotOf(widget, "addedLoadingPlot");
    QCPGraph* edited = graphOf(plot, "addedLoadingEditedGraph");
    QVERIFY(edited->dataCount() > 5);
    button(widget, "addedLoadingCancelButton")->click();
  }

  void loadingSampleMarkerToggleKeepsDraftNodes() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    openDraft(widget, {{0.0, 0.0}, {0.5, 0.8}, {1.0, 0.0}});
    QCustomPlot* plot = plotOf(widget, "addedLoadingPlot");
    QCPGraph* edited = graphOf(plot, "addedLoadingEditedGraph");
    QCPGraph* nodes = graphOf(plot, "addedLoadingNodeGraph");
    QCOMPARE(edited->scatterStyle().shape(), QCPScatterStyle::ssNone);
    QCOMPARE(nodes->dataCount(), 1);
    sendCtrlRight(plot, plot->axisRect()->rect().center());
    QCoreApplication::processEvents();
    QCOMPARE(edited->scatterStyle().shape(), QCPScatterStyle::ssCircle);
    QVERIFY(nodes->visible());
    QCOMPARE(nodes->dataCount(), 1);
    sendCtrlRight(plot, plot->axisRect()->rect().center());
    QCoreApplication::processEvents();
    QCOMPARE(edited->scatterStyle().shape(), QCPScatterStyle::ssNone);
    button(widget, "addedLoadingCancelButton")->click();
  }

  void cancelLoadingRefitsRestoredCamberPlot() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    QCustomPlot* camberPlot = plotOf(widget, "addedCamberPlot");
    const QCPRange before = camberPlot->yAxis->range();
    std::vector<xfoil::AddedLoadingPoint> points;
    points.reserve(101);
    for (int index = 0; index <= 100; ++index) {
      const double x = static_cast<double>(index) / 100.0;
      points.push_back({x, std::sin(3.14159265358979323846 * x) * 0.9});
    }
    openDraft(widget, points);
    const QCPRange during = camberPlot->yAxis->range();
    QVERIFY(during.lower != before.lower || during.upper != before.upper);
    button(widget, "addedLoadingCancelButton")->click();
    QCoreApplication::processEvents();
    auto* tabs =
        widget.findChild<QTabWidget*>(QStringLiteral("stagingTabs"));
    QVERIFY(tabs != nullptr);
    tabs->setCurrentIndex(0);
    QCoreApplication::processEvents();
    const QCPRange after = camberPlot->yAxis->range();
    QCOMPARE(after.lower, before.lower);
    QCOMPARE(after.upper, before.upper);
  }

  void analysisStyleDraftCanAddNodeOnSpline() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    openDraft(widget, {{0.0, 0.0}, {0.2, 0.8}, {0.5, 0.2},
                       {0.75, 0.5}, {1.0, 0.0}});
    QCustomPlot* plot = plotOf(widget, "addedLoadingPlot");
    QCPGraph* nodes = graphOf(plot, "addedLoadingNodeGraph");
    QCOMPARE(nodes->dataCount(), 3);
    const double y = graphYAt(
        graphOf(plot, "addedLoadingEditedGraph"), 0.6);
    ctrlClick(plot, pixelOf(plot, 0.6, y));
    QCoreApplication::processEvents();
    QCOMPARE(nodes->dataCount(), 4);
    QVERIFY(!widget.isDirty());
    button(widget, "addedLoadingCancelButton")->click();
  }

  void denseDraftStartsSeedlessAndAcceptsNode() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    std::vector<xfoil::AddedLoadingPoint> points;
    points.reserve(101);
    for (int index = 0; index <= 100; ++index) {
      const double x = static_cast<double>(index) / 100.0;
      points.push_back({x, std::sin(3.14159265358979323846 * x) * 0.9});
    }
    openDraft(widget, points);
    QCustomPlot* plot = plotOf(widget, "addedLoadingPlot");
    QCPGraph* nodes = graphOf(plot, "addedLoadingNodeGraph");
    QCPGraph* edited = graphOf(plot, "addedLoadingEditedGraph");
    QCPGraph* baseline = graphOf(plot, "addedLoadingBaselineGraph");
    QCOMPARE(nodes->dataCount(), 0);
    QVERIFY(!nodes->visible());
    QCOMPARE(edited->scatterStyle().shape(), QCPScatterStyle::ssNone);
    QCOMPARE(baseline->scatterStyle().shape(), QCPScatterStyle::ssNone);
    QVERIFY(edited->dataCount() > 1);
    QCOMPARE(edited->dataCount(), baseline->dataCount());

    const double target = 0.5;
    const double y = graphYAt(edited, target);
    ctrlClick(plot, pixelOf(plot, target, y));
    QCoreApplication::processEvents();
    QCOMPARE(nodes->dataCount(), 1);
    QVERIFY(hasNode(nodes, target, y, 2.0e-2));
    const QPoint from = pixelOf(plot, target, y);
    const QPoint to = pixelOf(plot, target, y + 0.10);
    sendMouse(plot, QEvent::MouseButtonPress, from, Qt::LeftButton,
              Qt::LeftButton);
    sendMouse(plot, QEvent::MouseMove, to, Qt::NoButton,
              Qt::LeftButton);
    sendMouse(plot, QEvent::MouseButtonRelease, to, Qt::LeftButton,
              Qt::NoButton);
    QCoreApplication::processEvents();
    QVERIFY(hasNode(nodes, target, y + 0.10, 5.0e-2));
    QVERIFY(!widget.isDirty());
    button(widget, "addedLoadingCancelButton")->click();
  }

  void controlPointDialogEditsSameDraftAndFinishApplies() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    const AirfoilGeometry before = *widget.geometry();
    startEditing(widget);
    QCustomPlot* plot = plotOf(widget, "addedLoadingPlot");
    QCPGraph* nodes = graphOf(plot, "addedLoadingNodeGraph");
    button(widget, "addedLoadingControlPointsButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(
        widget.findChild<QDialog*>(
            QStringLiteral("camberSplineControlPointDialog")) != nullptr,
        5000);
    auto* dialog = static_cast<xfoil::gui::CamberSplineControlPointDialog*>(
        widget.findChild<QDialog*>(
            QStringLiteral("camberSplineControlPointDialog")));
    QVERIFY(dialog != nullptr);
    QCOMPARE(dialog->kind(),
             xfoil::gui::CamberSplineControlPointDialog::Kind::addedLoading);
    QCOMPARE(dialog->table()->rowCount(), 2);
    QCOMPARE(dialog->table()->item(0, 2)->text(), QStringLiteral("LE/TE"));
    dialog->addButton()->click();
    const int row = dialog->table()->currentRow();
    QVERIFY(row >= 0);
    setCell(dialog->table(), row, 0, number(0.5));
    setCell(dialog->table(), row, 1, number(0.8));
    dialog->applyButton()->click();
    QTRY_VERIFY_WITH_TIMEOUT(
        widget.findChild<QDialog*>(
            QStringLiteral("camberSplineControlPointDialog")) == nullptr,
        5000);
    QCOMPARE(nodes->dataCount(), 1);
    QVERIFY(hasNode(nodes, 0.5, 0.8));

    button(widget, "addedLoadingApplyButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!widget.isBusy(), 5000);
    QTRY_COMPARE(loadingStack(widget)->currentIndex(), 0);
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("Loading"));
    QVERIFY(widget.isDirty());
    QVERIFY(equalCoordinates(*widget.geometry(), before));
    QVERIFY(graphOf(plot, "addedLoadingComparisonGraph")->visible());
    QVERIFY(graphOf(plot, "addedLoadingAppliedNodeGraph")->visible());
    QVERIFY(!graphOf(plot, "addedLoadingGraph")->visible());
    QVERIFY(!labelText(widget, "addedLoadingSummaryLabel").isEmpty());
    auto* stagingGroup = widget.findChild<QGroupBox*>(
        QStringLiteral("stagingGroup"));
    QVERIFY(stagingGroup != nullptr);
    QCOMPARE(stagingGroup->title(), QStringLiteral("Apply Added Loading"));
    QCOMPARE(button(widget, "stagingScaleButton")->text(),
             QStringLiteral("Scale Added Loading"));
    QCOMPARE(button(widget, "stagingClearButton")->text(),
             QStringLiteral("Clear Added Loading"));
    QCOMPARE(button(widget, "stagingAddButton")->text(),
             QStringLiteral("Apply Added Loading to Geometry"));

    button(widget, "addedLoadingShowValuesButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(
        widget.findChild<QDialog*>(
            QStringLiteral("loadingValuesDialog")) != nullptr,
        5000);
    auto* valuesDialog = widget.findChild<QDialog*>(
        QStringLiteral("loadingValuesDialog"));
    QCOMPARE(valuesDialog->findChild<QTableWidget*>(
                 QStringLiteral("loadingValuesTable"))
                 ->rowCount(),
             3);
    QCOMPARE(valuesDialog->findChild<QLabel*>(
                 QStringLiteral("loadingValuesStatusLabel"))
                 ->text(),
             QStringLiteral("Current workspace values"));
    valuesDialog->close();
  }

  void camberToLoadingConfirmationNoAndYes() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    button(widget, "addedCamberCurrentButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!widget.isBusy(), 5000);
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("Camber"));

    QTimer noTimer;
    clickNextMessageBox(QMessageBox::No, noTimer);
    button(widget, "addedLoadingEditButton")->click();
    QCoreApplication::processEvents();
    QCOMPARE(loadingStack(widget)->currentIndex(), 0);
    QVERIFY(!loadingView(widget)->draftActive());
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("Camber"));

    QTimer yesTimer;
    clickNextMessageBox(QMessageBox::Yes, yesTimer);
    button(widget, "addedLoadingEditButton")->click();
    QCoreApplication::processEvents();
    QCOMPARE(loadingStack(widget)->currentIndex(), 1);
    QVERIFY(loadingView(widget)->draftActive());
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("Camber"));
    button(widget, "addedLoadingCancelButton")->click();
    QCoreApplication::processEvents();
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("Camber"));
  }

  void tabSwitchKeepsDraftAndCancelsDrag() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    startEditing(widget);
    QCustomPlot* plot = plotOf(widget, "addedLoadingPlot");
    QCPGraph* nodes = graphOf(plot, "addedLoadingNodeGraph");
    ctrlClick(plot, pixelOf(plot, 0.5, 0.0));
    QCoreApplication::processEvents();
    const QPoint from = pixelOf(plot, 0.5, 0.0);
    const QPoint to = pixelOf(plot, 0.5, 0.8);
    sendMouse(plot, QEvent::MouseButtonPress, from, Qt::LeftButton,
              Qt::LeftButton);
    sendMouse(plot, QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
    auto* tabs =
        widget.findChild<QTabWidget*>(QStringLiteral("stagingTabs"));
    QVERIFY(tabs != nullptr);
    tabs->setCurrentIndex(0);
    QCoreApplication::processEvents();
    QCOMPARE(tabs->currentIndex(), 0);
    QCOMPARE(loadingStack(widget)->currentIndex(), 1);
    QVERIFY(loadingView(widget)->draftActive());
    QVERIFY(hasNode(nodes, 0.5, 0.0));
    tabs->setCurrentIndex(1);
    QCoreApplication::processEvents();
    QCOMPARE(loadingStack(widget)->currentIndex(), 1);
    QVERIFY(!widget.isDirty());
    button(widget, "addedLoadingCancelButton")->click();
  }

  void blockedOperationsDuringLoadingDraft() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    startEditing(widget);
    QVERIFY(!button(widget, "addedCamberEditButton")->isEnabled());
    QVERIFY(!button(widget, "addedCamberCurrentButton")->isEnabled());
    QVERIFY(!button(widget, "createLoadingFromAnalysisButton")
                 ->isEnabled());
    QVERIFY(!button(widget, "stagingScaleButton")->isEnabled());
    QVERIFY(!button(widget, "stagingClearButton")->isEnabled());
    QVERIFY(!button(widget, "stagingAddButton")->isEnabled());
    QVERIFY(!button(widget, "geometryApplyButton")->isEnabled());
    QVERIFY(!button(widget, "resetToSourceButton")->isEnabled());
    QVERIFY(button(widget, "addedLoadingApplyButton")->isEnabled());
    QVERIFY(button(widget, "addedLoadingCancelButton")->isEnabled());
    QVERIFY(button(widget, "addedLoadingShowValuesButton")->isEnabled());

    const auto adopted = widget.setGeometry(makeNaca(12));
    QVERIFY(adopted.isErr());
    QCOMPARE(adopted.error().code, std::string{"gui.cdesDraftOpen"});
    const auto reset = widget.resetToSource();
    QVERIFY(reset.isErr());
    QCOMPARE(reset.error().code, std::string{"gui.cdesDraftOpen"});
    xfoil::AddedLoadingDraft other;
    other.points = {{0.0, 0.0}, {1.0, 0.0}};
    const auto opened = widget.openAddedLoadingDraft(other);
    QVERIFY(opened.isErr());
    QCOMPARE(opened.error().code, std::string{"gui.cdesDraftOpen"});
  }

  void openAnalysisStyleDraftStartsDirectlyAndFinishes() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();
    const AirfoilGeometry before = *widget.geometry();
    openDraft(widget, {{0.0, 0.0}, {0.5, 0.8}, {1.0, 0.0}});
    QVERIFY(widget.findChild<QDialog*>(
                QStringLiteral("loadingDraftDialog")) == nullptr);
    QVERIFY(widget.statusMessage().contains(QStringLiteral("test draft")));
    QVERIFY(!widget.isDirty());
    QCustomPlot* plot = plotOf(widget, "addedLoadingPlot");
    QCOMPARE(graphOf(plot, "addedLoadingNodeGraph")->dataCount(), 1);
    button(widget, "addedLoadingApplyButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!widget.isBusy(), 5000);
    QTRY_COMPARE(loadingStack(widget)->currentIndex(), 0);
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("Loading"));
    QVERIFY(widget.isDirty());
    QVERIFY(equalCoordinates(*widget.geometry(), before));
  }
};

int runAddedLoadingSplineEditingTests(int argc, char** argv) {
  AddedLoadingSplineEditingTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "AddedLoadingSplineEditingTests.moc"

// End: tests/gui/AddedLoadingSplineEditingTests.cpp
