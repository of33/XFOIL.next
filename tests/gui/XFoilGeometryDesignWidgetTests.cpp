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

// File: tests/gui/XFoilGeometryDesignWidgetTests.cpp
// GDES-4 shell, adoption, reset, layout, plot and interaction contracts.

#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#include <QApplication>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDir>
#include <QFrame>
#include <QGroupBox>
#include <QGuiApplication>
#include <QLabel>
#include <QMainWindow>
#include <QMouseEvent>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QStringList>
#include <QTabWidget>
#include <QThread>
#include <QWheelEvent>
#include <QWidget>
#include <QtTest/QTest>

#include "plots/GeometryDesignPlotView.h"
#include "qcustomplot.h"
#include "xfoil/gui/XFoilGeometryDesignWidget.h"
#include "xfoil/geometry/AirfoilGeometry.h"

namespace {

using xfoil::FlapHinge;
using xfoil::gui::GeometryDesignPlotView;
using xfoil::gui::XFoilGeometryDesignWidget;
using xfoil::geometry::AirfoilGeometry;

AirfoilGeometry makeGeometry(std::string name,
                             std::vector<xfoil::Point2D> points) {
  AirfoilGeometry geometry;
  const auto assigned = geometry.assign(name, points);
  Q_ASSERT(assigned.success());
  (void)assigned;
  return geometry;
}

AirfoilGeometry diamond() {
  return makeGeometry(
      "Diamond", {{1.0, 0.0}, {0.5, 0.08}, {0.0, 0.0},
                  {0.5, -0.08}, {1.0, 0.0}});
}

AirfoilGeometry openTrailingEdge() {
  return makeGeometry(
      "Open TE", {{0.95, 0.0}, {0.5, 0.08}, {0.0, 0.0},
                  {0.5, -0.08}, {0.9, -0.02}});
}

AirfoilGeometry outsideUnitBox() {
  return makeGeometry(
      "Outside", {{1.2, 0.30}, {0.5, 0.35}, {-0.2, 0.0},
                  {0.5, -0.35}, {1.2, -0.10}});
}

QCustomPlot* plotOf(QWidget& widget) {
  QCustomPlot* plot =
      widget.findChild<QCustomPlot*>(QStringLiteral("geometryDesignPlot"));
  Q_ASSERT(plot != nullptr);
  return plot;
}

QCPCurve* curveOf(QCustomPlot* plot, const QString& name) {
  QCPCurve* curve = plot->findChild<QCPCurve*>(name);
  Q_ASSERT(curve != nullptr);
  return curve;
}

QCPGraph* graphOf(QCustomPlot* plot, const QString& name) {
  QCPGraph* graph = plot->findChild<QCPGraph*>(name);
  Q_ASSERT(graph != nullptr);
  return graph;
}

QString labelText(QWidget& widget, const char* name) {
  QLabel* label =
      widget.findChild<QLabel*>(QString::fromLatin1(name));
  Q_ASSERT(label != nullptr);
  return label->text();
}

QString nameText(QWidget& widget) {
  QLabel* label = widget.findChild<QLabel*>(
      QStringLiteral("airfoilNameLabel"));
  Q_ASSERT(label != nullptr);
  return label->text();
}

QPushButton* resetButton(QWidget& widget) {
  QPushButton* button = widget.findChild<QPushButton*>(
      QStringLiteral("resetToSourceButton"));
  Q_ASSERT(button != nullptr);
  return button;
}

QCheckBox* sourceCheckBox(QWidget& widget) {
  QCheckBox* checkBox = widget.findChild<QCheckBox*>(
      QStringLiteral("showSourceAirfoilCheckBox"));
  Q_ASSERT(checkBox != nullptr);
  return checkBox;
}

QPoint centerOf(QCustomPlot* plot) {
  return plot->axisRect()->rect().center();
}

void sendMouse(QWidget* widget, QEvent::Type type, const QPoint& position,
               Qt::MouseButton button, Qt::MouseButtons buttons,
               Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
  QMouseEvent event(type, QPointF(position),
                    QPointF(widget->mapToGlobal(position)), button,
                    buttons, modifiers);
  QApplication::sendEvent(widget, &event);
}

void sendWheel(QWidget* widget, const QPoint& position, int delta) {
  QWheelEvent event(QPointF(position),
                    QPointF(widget->mapToGlobal(position)), QPoint(0, 0),
                    QPoint(0, delta), Qt::NoButton, Qt::NoModifier,
                    Qt::NoScrollPhase, false);
  QApplication::sendEvent(widget, &event);
}

QStringList directoryEntries(const QString& directory) {
  return QDir(directory).entryList(
      QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System |
          QDir::Hidden,
      QDir::Name);
}

}  // namespace

class XFoilGeometryDesignWidgetTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void constructsWithoutShowAndIsEmbeddable() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(&widget != nullptr);
    QVERIFY(widget.isWidgetType());
    QVERIFY(!widget.hasGeometry());
    QVERIFY(widget.findChild<QMainWindow*>() == nullptr);
    QVERIFY(widget.findChild<QThread*>() != nullptr);
    const QList<QGroupBox*> operationFrames =
        widget.findChildren<QGroupBox*>();
    QCOMPARE(operationFrames.size(), 5);
    QTabWidget* reports =
        widget.findChild<QTabWidget*>(QStringLiteral("reportTabs"));
    QVERIFY(reports != nullptr);
    QCOMPARE(reports->count(), 2);
    QVERIFY(widget.findChild<QWidget*>(
                QStringLiteral("operationsRow")) != nullptr);
    QCOMPARE(nameText(widget), QStringLiteral("none"));
    QCOMPARE(labelText(widget, "pointsValueLabel"),
             QStringLiteral("0"));
    QCOMPARE(labelText(widget, "stateValueLabel"),
             QStringLiteral("No airfoil"));
    QVERIFY(!resetButton(widget)->isEnabled());
    QVERIFY(!sourceCheckBox(widget)->isEnabled());
    QVERIFY(sourceCheckBox(widget)->isChecked());
    QVERIFY(widget.showSourceAirfoil());
    QVERIFY(!widget.geometry().has_value());
    QCOMPARE(widget.output().geometry.pointCount(), std::size_t{0});
    QVERIFY(!widget.output().flapHinge.has_value());
  }

  void adoptionIsOwningCleanAndPlotVisible() {
    XFoilGeometryDesignWidget widget;
    AirfoilGeometry input = diamond();
    const QString originalName = QString::fromStdString(
        std::string{input.name()});
    QVERIFY(widget.setGeometry(input).isOk());
    input.setName(QStringLiteral("mutated").toStdString());

    QVERIFY(widget.hasGeometry());
    QVERIFY(!widget.isDirty());
    const auto geometry = widget.geometry();
    QVERIFY(geometry.has_value());
    QCOMPARE(QString::fromStdString(std::string{geometry->name()}),
             originalName);
    QCOMPARE(geometry->pointCount(), std::size_t{5});
    const auto output = widget.output();
    QCOMPARE(output.geometry.pointCount(), std::size_t{5});
    QVERIFY(!output.flapHinge.has_value());
    QCOMPARE(nameText(widget), originalName);
    QCOMPARE(labelText(widget, "pointsValueLabel"),
             QStringLiteral("5"));
    QCOMPARE(labelText(widget, "stateValueLabel"),
             QStringLiteral("Clean"));
    QVERIFY(!resetButton(widget)->isEnabled());
    QVERIFY(sourceCheckBox(widget)->isEnabled());

    QCustomPlot* plot = plotOf(widget);
    QCPCurve* source =
        curveOf(plot, QStringLiteral("sourceGeometryContour"));
    QCPCurve* working =
        curveOf(plot, QStringLiteral("workingGeometryContour"));
    QCOMPARE(source->dataCount(), 5);
    QCOMPARE(working->dataCount(), 5);
    QVERIFY(source->visible());
    QVERIFY(working->visible());
    QVERIFY(plot->plottable(0) == source);
    QVERIFY(plot->plottable(1) == working);
    QCOMPARE(source->pen().style(), Qt::CustomDashLine);
    QCOMPARE(working->pen().style(), Qt::SolidLine);
    QVERIFY(source->pen().widthF() < working->pen().widthF());
    QVERIFY(source->pen().color().red() < 130);
    QVERIFY(source->pen().color().red() >
            working->pen().color().red());
    QVERIFY(source->pen().dashPattern().size() >= 2);
    QVERIFY(source->pen().dashPattern().at(0) >= 6.0);
    QVERIFY(source->pen().dashPattern().at(1) >= 4.0);
    QVERIFY(working->pen().color().blue() >
            working->pen().color().red());
    QVERIFY(source->scatterStyle().shape() ==
            QCPScatterStyle::ssNone);
    QVERIFY(working->scatterStyle().shape() ==
            QCPScatterStyle::ssNone);
    QVERIFY(plot->xAxis->range().contains(0.0));
    QVERIFY(plot->xAxis->range().contains(1.0));
    QVERIFY(plot->yAxis->range().contains(-0.08));
    QVERIFY(plot->yAxis->range().contains(0.08));
  }

  void repeatedAdoptionAndInvalidAdoptionAreAtomic() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.setGeometry(diamond()).isOk());
    QVERIFY(widget.setGeometry(openTrailingEdge()).isOk());
    QCOMPARE(nameText(widget),
             QStringLiteral("Open TE"));
    QCOMPARE(labelText(widget, "pointsValueLabel"),
             QStringLiteral("5"));
    const QByteArray beforeName = nameText(widget).toUtf8();
    const int beforeData = curveOf(plotOf(widget),
                                   QStringLiteral("workingGeometryContour"))
                               ->dataCount();

    AirfoilGeometry invalid;
    QVERIFY(widget.setGeometry(invalid).isErr());
    QCOMPARE(nameText(widget).toUtf8(), beforeName);
    QCOMPARE(curveOf(plotOf(widget),
                     QStringLiteral("workingGeometryContour"))
                 ->dataCount(),
             beforeData);
    QVERIFY(widget.hasGeometry());
    QVERIFY(!widget.isDirty());
  }

  void resetWithoutGeometryAndCleanReset() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.resetToSource().isErr());
    QVERIFY(widget.setName(std::string{"name"}).isErr());
    QVERIFY(!resetButton(widget)->isEnabled());

    QVERIFY(widget.setGeometry(diamond()).isOk());
    QVERIFY(!widget.isDirty());
    QVERIFY(!resetButton(widget)->isEnabled());
    QVERIFY(widget.resetToSource().isOk());
    QVERIFY(!widget.isDirty());
    QCOMPARE(labelText(widget, "stateValueLabel"),
             QStringLiteral("Clean"));
    QVERIFY(sourceCheckBox(widget)->isChecked());
    QVERIFY(widget.showSourceAirfoil());
  }

  void dirtyNameChangeResetsAndKeepsSourceViewDecision() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.setGeometry(diamond()).isOk());
    widget.setShowSourceAirfoil(false);
    QVERIFY(!sourceCheckBox(widget)->isChecked());
    QVERIFY(widget.setName(std::string{"Renamed"}).isOk());
    QVERIFY(widget.isDirty());
    QCOMPARE(nameText(widget),
             QStringLiteral("Renamed"));
    QCOMPARE(labelText(widget, "stateValueLabel"),
             QStringLiteral("Modified"));
    QVERIFY(resetButton(widget)->isEnabled());
    QCOMPARE(QString::fromStdString(
                 std::string{widget.output().geometry.name()}),
             QStringLiteral("Renamed"));
    QVERIFY(widget.output().geometry.name() !=
            std::string("Diamond"));
    QVERIFY(!sourceCheckBox(widget)->isChecked());
    QVERIFY(!widget.showSourceAirfoil());

    resetButton(widget)->click();
    QVERIFY(!widget.isDirty());
    QCOMPARE(nameText(widget),
             QStringLiteral("Diamond"));
    QCOMPARE(labelText(widget, "stateValueLabel"),
             QStringLiteral("Clean"));
    QVERIFY(!resetButton(widget)->isEnabled());
    QVERIFY(!sourceCheckBox(widget)->isChecked());
    QVERIFY(!widget.showSourceAirfoil());
    QCOMPARE(widget.geometry()->pointCount(), std::size_t{5});
  }

  void layoutIsVerticalOneToTwoWithoutFutureTabs() {
    XFoilGeometryDesignWidget widget;
    widget.resize(900, 640);
    widget.show();
    QCoreApplication::processEvents();

    QSplitter* splitter =
        widget.findChild<QSplitter*>(QStringLiteral("mainSplitter"));
    QVERIFY(splitter != nullptr);
    QCOMPARE(splitter->orientation(), Qt::Vertical);
    QCOMPARE(splitter->count(), 2);
    QVERIFY(!splitter->childrenCollapsible());
    const QList<int> sizes = splitter->sizes();
    QCOMPARE(sizes.size(), 2);
    QVERIFY(sizes.at(0) > 0);
    QVERIFY(sizes.at(1) > sizes.at(0));
    const QList<QGroupBox*> operationFrames =
        widget.findChildren<QGroupBox*>();
    QCOMPARE(operationFrames.size(), 5);
    for (QGroupBox* frame : operationFrames) {
      QCOMPARE(frame->height(), operationFrames.first()->height());
      QVERIFY(frame->height() <= 160);
    }
    QWidget* operationsRow = widget.findChild<QWidget*>(
        QStringLiteral("operationsRow"));
    QVERIFY(operationsRow != nullptr);
    for (QGroupBox* frame : operationFrames) {
      QVERIFY(frame->isVisible());
      QVERIFY(frame->geometry().right() <= operationsRow->width());
    }
    QTabWidget* reports =
        widget.findChild<QTabWidget*>(QStringLiteral("reportTabs"));
    QVERIFY(reports != nullptr);
    QCOMPARE(reports->count(), 2);
    QTabWidget* resultTabs =
        widget.findChild<QTabWidget*>(QStringLiteral("resultTabs"));
    QVERIFY(resultTabs != nullptr);
    QCOMPARE(resultTabs->count(), 3);
    QSplitter* resultSplitter =
        widget.findChild<QSplitter*>(QStringLiteral("resultSplitter"));
    QVERIFY(resultSplitter != nullptr);
    QCOMPARE(resultSplitter->count(), 2);
    QVERIFY(resultSplitter->sizes().at(1) > 0);
    QVERIFY(widget.findChild<QWidget*>(
                QStringLiteral("operationsRow")) != nullptr);
    QFrame* workspacePanel = widget.findChild<QFrame*>(
        QStringLiteral("workspacePanel"));
    QVERIFY(workspacePanel != nullptr);
    QVERIFY(workspacePanel->height() >=
            workspacePanel->minimumSizeHint().height());
    for (const QLabel* label : widget.findChildren<QLabel*>()) {
      QVERIFY(!label->text().contains(QStringLiteral("CAMB")));
      QVERIFY(!label->text().contains(QStringLiteral("MDES")));
      QVERIFY(!label->text().contains(QStringLiteral("QDES")));
      QVERIFY(!label->text().contains(QStringLiteral("Coming soon")));
    }
    QVERIFY(plotOf(widget)->isVisible());
    QVERIFY(plotOf(widget)->height() > 0);
    QVERIFY(plotOf(widget)->width() > 0);
    QVERIFY(resetButton(widget)->isVisible());
    QVERIFY(sourceCheckBox(widget)->isVisible());
    QVERIFY(widget.setGeometry(diamond()).isOk());
    QCoreApplication::processEvents();
    QCOMPARE(labelText(widget, "pointsValueLabel"),
             QStringLiteral("5"));
    QVERIFY(plotOf(widget)->isVisible());

    widget.close();
  }

  void emptyPlotHasNeutralHintAndNoDummyGeometry() {
    XFoilGeometryDesignWidget widget;
    widget.resize(640, 480);
    widget.show();
    QCoreApplication::processEvents();
    QCustomPlot* plot = plotOf(widget);
    QCOMPARE(plot->plottableCount(), 3);
    QCOMPARE(curveOf(plot, QStringLiteral("sourceGeometryContour"))
                 ->dataCount(),
             0);
    QCOMPARE(curveOf(plot, QStringLiteral("workingGeometryContour"))
                 ->dataCount(),
             0);
    QCOMPARE(graphOf(plot, QStringLiteral("flapHingeMarker"))
                 ->dataCount(),
             0);
    const QLabel* hint = widget.findChild<QLabel*>(
        QStringLiteral("emptyGeometryHint"));
    QVERIFY(hint != nullptr);
    QVERIFY(hint->isVisible());
    QCOMPARE(hint->text(), QStringLiteral("No airfoil loaded"));
    QCOMPARE(plot->xAxis->range().lower, 0.0);
    QCOMPARE(plot->xAxis->range().upper, 1.0);
    QCOMPARE(plot->yAxis->range().lower, -0.01);
    QCOMPARE(plot->yAxis->range().upper, 0.01);
    widget.close();
  }

  void sourceCheckboxIsViewOnlyAndDefaultsVisible() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.setGeometry(diamond()).isOk());
    QVERIFY(sourceCheckBox(widget)->isChecked());
    QVERIFY(widget.showSourceAirfoil());
    QCustomPlot* plot = plotOf(widget);
    QCPCurve* source =
        curveOf(plot, QStringLiteral("sourceGeometryContour"));
    QVERIFY(source->visible());
    const bool dirty = widget.isDirty();
    const QCPRange xRange = plot->xAxis->range();
    const QCPRange yRange = plot->yAxis->range();
    sourceCheckBox(widget)->setChecked(false);
    QVERIFY(!widget.showSourceAirfoil());
    QVERIFY(!source->visible());
    QCOMPARE(widget.isDirty(), dirty);
    QCOMPARE(plot->xAxis->range().lower, xRange.lower);
    QCOMPARE(plot->xAxis->range().upper, xRange.upper);
    QCOMPARE(plot->yAxis->range().lower, yRange.lower);
    QCOMPARE(plot->yAxis->range().upper, yRange.upper);
    sourceCheckBox(widget)->setChecked(true);
    QVERIFY(widget.showSourceAirfoil());
    QVERIFY(source->visible());
    QCOMPARE(widget.isDirty(), dirty);
    QCOMPARE(plot->xAxis->range().lower, xRange.lower);
    QCOMPARE(plot->xAxis->range().upper, xRange.upper);

    widget.setShowSourceAirfoil(false);
    QVERIFY(widget.setGeometry(openTrailingEdge()).isOk());
    QVERIFY(!widget.showSourceAirfoil());
    QVERIFY(!source->visible());
  }

  void openTrailingEdgeIsNotClosed() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.setGeometry(openTrailingEdge()).isOk());
    QCPCurve* working = curveOf(
        plotOf(widget), QStringLiteral("workingGeometryContour"));
    QCOMPARE(working->dataCount(), 5);
    const auto data = working->data();
    const auto first = data->constBegin();
    auto last = data->constEnd();
    --last;
    QVERIFY(first->key != last->key || first->value != last->value);
    QCOMPARE(first->key, 0.95);
    QCOMPARE(last->key, 0.9);
  }

  void fitIncludesOutsideGeometryAndRespectsSourceVisibility() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.setGeometry(outsideUnitBox()).isOk());
    QCustomPlot* plot = plotOf(widget);
    QVERIFY(plot->xAxis->range().lower < -0.2);
    QVERIFY(plot->xAxis->range().upper > 1.2);
    QVERIFY(plot->yAxis->range().lower < -0.35);
    QVERIFY(plot->yAxis->range().upper > 0.35);

    GeometryDesignPlotView view;
    view.resize(640, 480);
    view.show();
    QCoreApplication::processEvents();
    const AirfoilGeometry source = outsideUnitBox();
    const AirfoilGeometry working = diamond();
    view.setGeometryData(source, working, std::nullopt, true);
    view.setShowSourceAirfoil(false);
    view.fitVisibleData();
    QVERIFY(view.findChild<QCustomPlot*>()->xAxis->range().lower >= 0.0);
    QVERIFY(view.findChild<QCustomPlot*>()->xAxis->range().upper <= 1.0);
    view.setShowSourceAirfoil(true);
    QVERIFY(view.findChild<QCustomPlot*>()->xAxis->range().lower < -0.2);
    QVERIFY(sourceCheckBox(widget)->isChecked());
  }

  void hingeMarkerIsOptionalAndNotAPublicWidgetSetter() {
    GeometryDesignPlotView view;
    view.resize(480, 320);
    view.show();
    QCoreApplication::processEvents();
    const AirfoilGeometry geometry = diamond();
    view.setGeometryData(geometry, geometry, std::nullopt, true);
    QVERIFY(!view.hingeVisible());
    QCPGraph* marker = graphOf(
        view.findChild<QCustomPlot*>(), QStringLiteral("flapHingeMarker"));
    QCOMPARE(marker->dataCount(), 0);
    QVERIFY(!marker->visible());

    view.setGeometryData(geometry, geometry,
                         FlapHinge{0.72, 0.06}, true);
    QVERIFY(view.hingeVisible());
    QCOMPARE(marker->dataCount(), 1);
    QVERIFY(marker->visible());
    QVERIFY(view.findChild<QCustomPlot*>()->xAxis->range().contains(0.72));
    QVERIFY(view.findChild<QCustomPlot*>()->yAxis->range().contains(0.06));
  }

  void interactionsPanZoomAndRightClickFit() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.setGeometry(diamond()).isOk());
    widget.resize(640, 480);
    widget.show();
    QCoreApplication::processEvents();
    QCustomPlot* plot = plotOf(widget);
    QCPCurve* working = curveOf(
        plot, QStringLiteral("workingGeometryContour"));
    QCOMPARE(working->scatterStyle().shape(), QCPScatterStyle::ssNone);
    const QPoint sampleCenter = centerOf(plot);
    sendMouse(plot, QEvent::MouseButtonPress, sampleCenter, Qt::RightButton,
              Qt::RightButton, Qt::ControlModifier);
    sendMouse(plot, QEvent::MouseButtonRelease, sampleCenter,
              Qt::RightButton, Qt::NoButton, Qt::ControlModifier);
    QVERIFY(working->scatterStyle().shape() != QCPScatterStyle::ssNone);
    sendMouse(plot, QEvent::MouseButtonPress, sampleCenter, Qt::RightButton,
              Qt::RightButton, Qt::ControlModifier);
    sendMouse(plot, QEvent::MouseButtonRelease, sampleCenter,
              Qt::RightButton, Qt::NoButton, Qt::ControlModifier);
    QCOMPARE(working->scatterStyle().shape(), QCPScatterStyle::ssNone);
    const QCPRange beforeX = plot->xAxis->range();
    const QCPRange beforeY = plot->yAxis->range();
    const QPoint center = centerOf(plot);
    sendMouse(plot, QEvent::MouseButtonPress, center, Qt::LeftButton,
              Qt::LeftButton);
    sendMouse(plot, QEvent::MouseMove, center + QPoint(45, 25),
              Qt::NoButton, Qt::LeftButton);
    sendMouse(plot, QEvent::MouseButtonRelease, center + QPoint(45, 25),
              Qt::LeftButton, Qt::NoButton);
    QVERIFY(plot->xAxis->range().lower < beforeX.lower ||
            plot->xAxis->range().upper > beforeX.upper);
    QVERIFY(plot->yAxis->range().lower < beforeY.lower ||
            plot->yAxis->range().upper > beforeY.upper);

    const double xSpanBefore = plot->xAxis->range().size();
    const double ySpanBefore = plot->yAxis->range().size();
    sendWheel(plot, center, 120);
    QVERIFY(plot->xAxis->range().size() < xSpanBefore);
    QVERIFY(plot->yAxis->range().size() < ySpanBefore);
    sendWheel(plot, center, -120);
    QVERIFY(plot->xAxis->range().size() > xSpanBefore * 0.9);

    plot->xAxis->setRange(4.0, 5.0);
    plot->yAxis->setRange(4.0, 5.0);
    sendMouse(plot, QEvent::MouseButtonPress, center, Qt::RightButton,
              Qt::RightButton);
    sendMouse(plot, QEvent::MouseButtonRelease, center, Qt::RightButton,
              Qt::NoButton);
    QVERIFY(plot->xAxis->range().contains(0.0));
    QVERIFY(plot->xAxis->range().contains(1.0));
    widget.close();
  }

  void twoWidgetsHaveIndependentWorkspaceAndGeometry() {
    XFoilGeometryDesignWidget first;
    XFoilGeometryDesignWidget second;
    QVERIFY(first.setGeometry(diamond()).isOk());
    QVERIFY(second.setGeometry(openTrailingEdge()).isOk());
    QVERIFY(first.hasGeometry());
    QVERIFY(second.hasGeometry());
    QCOMPARE(QString::fromStdString(std::string{first.geometry()->name()}),
             QStringLiteral("Diamond"));
    QCOMPARE(QString::fromStdString(std::string{second.geometry()->name()}),
             QStringLiteral("Open TE"));
    QCOMPARE(first.output().geometry.name(), std::string("Diamond"));
    QCOMPARE(second.output().geometry.name(), std::string("Open TE"));
    QVERIFY(first.findChild<QCustomPlot*>() !=
            second.findChild<QCustomPlot*>());
  }

  void destructionIsSafeAndDoesNotCreateApplication() {
    QCoreApplication* application = QCoreApplication::instance();
    const QString before = QDir::currentPath();
    const QStringList entries = directoryEntries(before);
    {
      auto* widget = new XFoilGeometryDesignWidget;
      QPointer<XFoilGeometryDesignWidget> guard(widget);
      QVERIFY(widget->setGeometry(diamond()).isOk());
      delete widget;
      QVERIFY(guard.isNull());
    }
    QCOMPARE(QCoreApplication::instance(), application);
    QCOMPARE(QDir::currentPath(), before);
    QCOMPARE(directoryEntries(before), entries);
  }
};

int runXFoilGeometryDesignWidgetTests(int argc, char** argv) {
  XFoilGeometryDesignWidgetTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "XFoilGeometryDesignWidgetTests.moc"

// End: tests/gui/XFoilGeometryDesignWidgetTests.cpp
