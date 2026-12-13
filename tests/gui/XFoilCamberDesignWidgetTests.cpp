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

// File: tests/gui/XFoilCamberDesignWidgetTests.cpp
// CDES-4 shell, adoption, reset, compact layout and read-only plot contracts.

#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QTabWidget>
#include <QThread>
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

QCustomPlot* plotOf(QWidget& widget, const char* name) {
  QCustomPlot* plot =
      widget.findChild<QCustomPlot*>(QString::fromLatin1(name));
  Q_ASSERT(plot != nullptr);
  return plot;
}

QCPCurve* curveOf(QCustomPlot* plot, const char* name) {
  QCPCurve* curve =
      plot->findChild<QCPCurve*>(QString::fromLatin1(name));
  Q_ASSERT(curve != nullptr);
  return curve;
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

QPushButton* addedCamberButton(QWidget& widget, const char* name) {
  return widget.findChild<QPushButton*>(QString::fromLatin1(name));
}

QString nameText(XFoilCamberDesignWidget& widget) {
  return labelText(widget, "airfoilNameLabel");
}

}  // namespace

class XFoilCamberDesignWidgetTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void constructsWithoutShowAndIsEmbeddable() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.isWidgetType());
    QVERIFY(!widget.hasGeometry());
    QVERIFY(!widget.isDirty());
    QVERIFY(widget.showSourceAirfoil());
    QVERIFY(widget.findChild<QMainWindow*>() == nullptr);
    QCOMPARE(widget.findChildren<QThread*>().size(), 1);
    QTabWidget* stagingTabs =
        widget.findChild<QTabWidget*>(QStringLiteral("stagingTabs"));
    QVERIFY(stagingTabs != nullptr);
    QCOMPARE(stagingTabs->count(), 2);
    QVERIFY(widget.findChild<QScrollArea*>() == nullptr);
    QCOMPARE(widget.findChildren<QGroupBox*>().size(), 4);
    QCOMPARE(resetButton(widget)->text(),
             QStringLiteral("Reset to source"));
    QVERIFY(addedCamberButton(widget, "addedCamberCurrentButton") !=
            nullptr);
    QVERIFY(addedCamberButton(widget, "addedCamberEditButton") !=
            nullptr);
    QVERIFY(addedCamberButton(widget, "addedLoadingEditButton") !=
            nullptr);
    QVERIFY(addedCamberButton(widget, "geometryApplyButton") !=
            nullptr);
    QVERIFY(addedCamberButton(widget, "stagingScaleButton") !=
            nullptr);
    QVERIFY(addedCamberButton(widget, "stagingClearButton") !=
            nullptr);
    QVERIFY(addedCamberButton(widget, "stagingAddButton") !=
            nullptr);
    QVERIFY(sourceCheckBox(widget)->isChecked());
    QVERIFY(!sourceCheckBox(widget)->isEnabled());
    QVERIFY(!resetButton(widget)->isEnabled());

    QCOMPARE(nameText(widget), QStringLiteral("none"));
    QCOMPARE(labelText(widget, "pointsValueLabel"),
             QStringLiteral("0"));
    QCOMPARE(labelText(widget, "stateValueLabel"),
             QStringLiteral("No airfoil"));
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("None"));
    QVERIFY(!widget.geometry().has_value());
    QCOMPARE(widget.output().geometry.pointCount(), std::size_t{0});

    QCOMPARE(curveOf(plotOf(widget, "geometryDesignPlot"),
                     "sourceGeometryContour")
                 ->dataCount(),
             0);
    QCOMPARE(curveOf(plotOf(widget, "geometryDesignPlot"),
                     "workingGeometryContour")
                 ->dataCount(),
             0);
    QCOMPARE(graphOf(plotOf(widget, "camberThicknessPlot"),
                     "halfThicknessGraph")
                 ->dataCount(),
             0);
    QCOMPARE(graphOf(plotOf(widget, "addedCamberPlot"),
                     "addedCamberGraph")
                 ->dataCount(),
             0);
    QCOMPARE(graphOf(plotOf(widget, "addedLoadingPlot"),
                     "addedLoadingGraph")
                 ->dataCount(),
             0);
    QCOMPARE(labelText(widget, "camberThicknessEmptyHint"),
             QStringLiteral("No airfoil loaded"));
    QCOMPARE(labelText(widget, "addedCamberEmptyHint"),
             QStringLiteral("No added camber"));
    QCOMPARE(labelText(widget, "addedLoadingEmptyHint"),
             QStringLiteral("No added loading"));
    const QLabel* legend =
        widget.findChild<QLabel*>(QStringLiteral("camberLegendLabel"));
    QVERIFY(legend != nullptr);
    QVERIFY(legend->text().contains(QStringLiteral("Half thickness")));
    QVERIFY(legend->text().contains(QStringLiteral("Camber")));
  }

  void adoptionIsOwningCleanAndRefreshesAllViews() {
    XFoilCamberDesignWidget widget;
    AirfoilGeometry input = makeNaca(2412);
    const QString originalName = QString::fromStdString(
        std::string{input.name()});
    const std::size_t pointCount = input.pointCount();
    QVERIFY(widget.setGeometry(input).isOk());
    input.setName(QStringLiteral("mutated").toStdString());

    QVERIFY(widget.hasGeometry());
    QVERIFY(!widget.isDirty());
    const auto geometry = widget.geometry();
    QVERIFY(geometry.has_value());
    QCOMPARE(QString::fromStdString(std::string{geometry->name()}),
             originalName);
    QCOMPARE(geometry->pointCount(), pointCount);
    QCOMPARE(widget.output().geometry.pointCount(), pointCount);
    QCOMPARE(nameText(widget), originalName);
    QCOMPARE(labelText(widget, "pointsValueLabel"),
             QString::number(static_cast<qulonglong>(pointCount)));
    QCOMPARE(labelText(widget, "stateValueLabel"),
             QStringLiteral("Clean"));
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("None"));
    QVERIFY(!resetButton(widget)->isEnabled());
    QVERIFY(sourceCheckBox(widget)->isEnabled());

    QCustomPlot* geometryPlot = plotOf(widget, "geometryDesignPlot");
    QCOMPARE(curveOf(geometryPlot, "sourceGeometryContour")->dataCount(),
             static_cast<int>(pointCount));
    QCOMPARE(curveOf(geometryPlot, "workingGeometryContour")->dataCount(),
             static_cast<int>(pointCount));
    QVERIFY(curveOf(geometryPlot, "sourceGeometryContour")->visible());
    QVERIFY(curveOf(geometryPlot, "workingGeometryContour")->visible());
    QVERIFY(!graphOf(geometryPlot, "flapHingeMarker")->visible());

    QCustomPlot* distribution = plotOf(widget, "camberThicknessPlot");
    QVERIFY(graphOf(distribution, "halfThicknessGraph")->dataCount() > 0);
    QVERIFY(graphOf(distribution, "camberGraph")->dataCount() > 0);
    QCOMPARE(graphOf(distribution, "halfThicknessMaximumMarker")
                 ->dataCount(),
             1);
    QCOMPARE(graphOf(distribution, "camberMaximumMarker")->dataCount(),
             1);
    QVERIFY(distribution->xAxis->range().contains(0.0));
    QVERIFY(distribution->xAxis->range().contains(1.0));
    QVERIFY(distribution->yAxis->range().contains(0.0));

    QCOMPARE(graphOf(plotOf(widget, "addedCamberPlot"),
                     "addedCamberGraph")
                 ->dataCount(),
             0);
    QCOMPARE(graphOf(plotOf(widget, "addedLoadingPlot"),
                     "addedLoadingGraph")
                 ->dataCount(),
             0);
    QVERIFY(!widget.findChild<QLabel*>(
                    QStringLiteral("addedCamberEmptyHint"))
                 ->isHidden());
    QVERIFY(!widget.findChild<QLabel*>(
                    QStringLiteral("addedLoadingEmptyHint"))
                 ->isHidden());
    QVERIFY(widget.findChild<QLabel*>(
                    QStringLiteral("addedLoadingSummaryLabel"))
                ->isHidden());
  }

  void repeatedAdoptionAndInvalidAdoptionAreAtomic() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    QVERIFY(widget.setGeometry(makeNaca(12)).isOk());
    QCOMPARE(nameText(widget), QStringLiteral("NACA 0012"));
    const int beforeData = curveOf(plotOf(widget, "geometryDesignPlot"),
                                   "workingGeometryContour")
                               ->dataCount();

    AirfoilGeometry invalid;
    QVERIFY(widget.setGeometry(invalid).isErr());
    QCOMPARE(nameText(widget), QStringLiteral("NACA 0012"));
    QCOMPARE(curveOf(plotOf(widget, "geometryDesignPlot"),
                     "workingGeometryContour")
                 ->dataCount(),
             beforeData);
    QVERIFY(widget.hasGeometry());
    QVERIFY(!widget.isDirty());
  }

  void scaleModeIsViewOnlyAndDefaultsToProportional() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();

    auto* mode = widget.findChild<QComboBox*>(
        QStringLiteral("scaleModeCombo"));
    QVERIFY(mode != nullptr);
    QCOMPARE(mode->count(), 2);
    QCOMPARE(mode->currentIndex(), 0);
    QCOMPARE(mode->currentText(), QStringLiteral("Proportional"));
    QCOMPARE(mode->itemText(1), QStringLiteral("Maximum Y scale"));

    QCustomPlot* plot = plotOf(widget, "geometryDesignPlot");
    const QCPRange proportionalX = plot->xAxis->range();
    const QCPRange proportionalY = plot->yAxis->range();
    const AirfoilGeometry before = *widget.geometry();

    mode->setCurrentIndex(1);
    QCoreApplication::processEvents();
    QVERIFY(!widget.isDirty());
    QCOMPARE(widget.geometry()->coordinates().front().x,
             before.coordinates().front().x);
    QVERIFY(plot->xAxis->range().lower != proportionalX.lower ||
            plot->xAxis->range().upper != proportionalX.upper ||
            plot->yAxis->range().lower != proportionalY.lower ||
            plot->yAxis->range().upper != proportionalY.upper);

    mode->setCurrentIndex(0);
    QCoreApplication::processEvents();
    QVERIFY(!widget.isDirty());
    QCOMPARE(plot->xAxis->range().lower, proportionalX.lower);
    QCOMPARE(plot->xAxis->range().upper, proportionalX.upper);
    QCOMPARE(plot->yAxis->range().lower, proportionalY.lower);
    QCOMPARE(plot->yAxis->range().upper, proportionalY.upper);
  }

  void sourceViewAndResetPreserveViewState() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.resetToSource().isErr());

    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.setShowSourceAirfoil(false);
    QVERIFY(!widget.showSourceAirfoil());
    QVERIFY(!sourceCheckBox(widget)->isChecked());
    QVERIFY(!curveOf(plotOf(widget, "geometryDesignPlot"),
                     "sourceGeometryContour")
                 ->visible());
    QVERIFY(!widget.isDirty());

    QVERIFY(widget.resetToSource().isOk());
    QVERIFY(!widget.isDirty());
    QVERIFY(!sourceCheckBox(widget)->isChecked());
    QVERIFY(!curveOf(plotOf(widget, "geometryDesignPlot"),
                     "sourceGeometryContour")
                 ->visible());
    QCOMPARE(labelText(widget, "stateValueLabel"),
             QStringLiteral("Clean"));
    QCOMPARE(labelText(widget, "stagingValueLabel"),
             QStringLiteral("None"));
    QVERIFY(graphOf(plotOf(widget, "camberThicknessPlot"),
                    "halfThicknessGraph")
                ->dataCount() > 0);

    widget.setShowSourceAirfoil(true);
    QVERIFY(sourceCheckBox(widget)->isChecked());
    QVERIFY(curveOf(plotOf(widget, "geometryDesignPlot"),
                    "sourceGeometryContour")
                ->visible());
    QVERIFY(!widget.isDirty());
  }

  void layoutIsCompactAndKeepsAllFourViewsVisible() {
    XFoilCamberDesignWidget widget;
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();

    QSplitter* mainSplitter =
        widget.findChild<QSplitter*>(QStringLiteral("mainSplitter"));
    QVERIFY(mainSplitter != nullptr);
    QCOMPARE(mainSplitter->orientation(), Qt::Vertical);
    QCOMPARE(mainSplitter->count(), 2);
    QVERIFY(!mainSplitter->childrenCollapsible());
    const QList<int> mainSizes = mainSplitter->sizes();
    QCOMPARE(mainSizes.size(), 2);
    QVERIFY(mainSizes.at(0) > 0);
    QVERIFY(mainSizes.at(0) <= widget.height() / 3 + 8);
    QVERIFY(mainSizes.at(1) > mainSizes.at(0));

    QWidget* workspace =
        widget.findChild<QWidget*>(QStringLiteral("workspacePanel"));
    QVERIFY(workspace != nullptr);
    QVERIFY(workspace->height() <= workspace->sizeHint().height() + 8);

    QSplitter* resultSplitter =
        widget.findChild<QSplitter*>(QStringLiteral("resultSplitter"));
    QVERIFY(resultSplitter != nullptr);
    QCOMPARE(resultSplitter->orientation(), Qt::Horizontal);
    QCOMPARE(resultSplitter->count(), 2);
    const QList<int> resultSizes = resultSplitter->sizes();
    QVERIFY(resultSizes.at(0) < resultSizes.at(1));
    QVERIFY(std::abs(resultSizes.at(0) * 100 / widget.width() - 40) <= 6);

    QSplitter* distributionsSplitter = widget.findChild<QSplitter*>(
        QStringLiteral("distributionsSplitter"));
    QVERIFY(distributionsSplitter != nullptr);
    QCOMPARE(distributionsSplitter->orientation(), Qt::Vertical);
    QCOMPARE(distributionsSplitter->count(), 2);
    QVERIFY(distributionsSplitter->sizes().at(0) > 0);
    QVERIFY(distributionsSplitter->sizes().at(1) > 0);

    QVERIFY(widget.findChild<QSplitter*>(
                QStringLiteral("stagedSplitter")) == nullptr);

    QTabWidget* stagingTabs =
        widget.findChild<QTabWidget*>(QStringLiteral("stagingTabs"));
    QVERIFY(stagingTabs != nullptr);
    QCOMPARE(stagingTabs->count(), 2);
    QCOMPARE(stagingTabs->tabText(0), QStringLiteral("Added Camber"));
    QCOMPARE(stagingTabs->tabText(1), QStringLiteral("Added Loading"));
    QCOMPARE(stagingTabs->currentIndex(), 0);
    QVERIFY(stagingTabs->height() > 0);

    QVERIFY(widget.findChild<QWidget*>(
                QStringLiteral("geometryPanel"))->isVisible());
    QVERIFY(widget.findChild<QWidget*>(
                QStringLiteral("thicknessCamberPanel"))->isVisible());
    QVERIFY(plotOf(widget, "geometryDesignPlot")->isVisible());
    QVERIFY(plotOf(widget, "camberThicknessPlot")->isVisible());
    QVERIFY(plotOf(widget, "addedCamberPlot")->isVisible());
    QVERIFY(!plotOf(widget, "addedLoadingPlot")->isVisible());
    QVERIFY(widget.findChild<QScrollArea*>() == nullptr);

    widget.close();
  }

  void headerCentersPointsAndStateBetweenNameAndReset() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    widget.resize(1200, 800);
    widget.show();
    QCoreApplication::processEvents();

    QWidget* header =
        widget.findChild<QWidget*>(QStringLiteral("camberHeader"));
    QVERIFY(header != nullptr);
    auto* row = qobject_cast<QHBoxLayout*>(header->layout());
    QVERIFY(row != nullptr);

    int nameIndex = -1;
    int pointsIndex = -1;
    int stateIndex = -1;
    int resetIndex = -1;
    for (int index = 0; index < row->count(); ++index) {
      QWidget* item = row->itemAt(index)->widget();
      if (item == nullptr) {
        continue;
      }
      if (item->objectName() == QStringLiteral("airfoilNameLabel")) {
        nameIndex = index;
      } else if (item->objectName() ==
                 QStringLiteral("pointsValueLabel")) {
        pointsIndex = index;
      } else if (item->objectName() ==
                 QStringLiteral("stateValueLabel")) {
        stateIndex = index;
      } else if (item->objectName() ==
                 QStringLiteral("resetToSourceButton")) {
        resetIndex = index;
      }
    }

    QVERIFY(nameIndex >= 0);
    QVERIFY(pointsIndex > nameIndex);
    QVERIFY(stateIndex > pointsIndex);
    QVERIFY(resetIndex > stateIndex);
    QVERIFY(row->itemAt(nameIndex + 1)->spacerItem() != nullptr);
    QVERIFY(row->itemAt(stateIndex + 1)->spacerItem() != nullptr);

    widget.close();
  }

  void adoptionWorksBeforeAndAfterShow() {
    XFoilCamberDesignWidget widget;
    QVERIFY(widget.setGeometry(makeNaca(12)).isOk());
    widget.resize(1000, 700);
    widget.show();
    QCoreApplication::processEvents();
    QVERIFY(widget.setGeometry(makeNaca(2412)).isOk());
    QCoreApplication::processEvents();
    QCOMPARE(nameText(widget), QStringLiteral("NACA 2412"));
    QVERIFY(graphOf(plotOf(widget, "camberThicknessPlot"),
                    "halfThicknessGraph")
                ->dataCount() > 0);
    widget.close();
  }

  void twoWidgetsOwnIndependentWorkspaces() {
    XFoilCamberDesignWidget first;
    XFoilCamberDesignWidget second;
    QVERIFY(first.setGeometry(makeNaca(2412)).isOk());
    QVERIFY(second.setGeometry(makeNaca(12)).isOk());
    QCOMPARE(nameText(first), QStringLiteral("NACA 2412"));
    QCOMPARE(nameText(second), QStringLiteral("NACA 0012"));
    QVERIFY(plotOf(first, "geometryDesignPlot") !=
            plotOf(second, "geometryDesignPlot"));
    QVERIFY(first.setGeometry(makeNaca(4415)).isOk());
    QCOMPARE(nameText(second), QStringLiteral("NACA 0012"));
  }

  void destructionIsSafeAndDoesNotCreateApplication() {
    QCoreApplication* application = QCoreApplication::instance();
    {
      auto* widget = new XFoilCamberDesignWidget;
      QPointer<XFoilCamberDesignWidget> guard(widget);
      QVERIFY(widget->setGeometry(makeNaca(2412)).isOk());
      delete widget;
      QVERIFY(guard.isNull());
    }
    QCOMPARE(QCoreApplication::instance(), application);
  }
};

int runXFoilCamberDesignWidgetTests(int argc, char** argv) {
  XFoilCamberDesignWidgetTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "XFoilCamberDesignWidgetTests.moc"

// End: tests/gui/XFoilCamberDesignWidgetTests.cpp
