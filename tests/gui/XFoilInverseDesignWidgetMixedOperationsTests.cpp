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

// File: tests/gui/XFoilInverseDesignWidgetMixedOperationsTests.cpp
// INV-6 Mixed controls: fixed-grid target editor, MARK, constraints,
// execute/cancel and one-step restore.

#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

#include <QApplication>
#include <QCheckBox>
#include <QCoreApplication>
#include <QFrame>
#include <QGuiApplication>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTabWidget>
#include <QTimer>
#include <QWidget>
#include <QtTest/QTest>

#include "InverseDesignDialogs.h"
#include "plots/InversePlotView.h"
#include "qcustomplot.h"
#include "xfoil/SessionOptions.h"
#include "xfoil/core/geometry/Naca.h"
#include "xfoil/geometry/AirfoilGeometry.h"
#include "xfoil/gui/XFoilInverseDesignWidget.h"

namespace {

using xfoil::PanelingOptions;
using xfoil::Point2D;
using xfoil::geometry::AirfoilGeometry;
using xfoil::gui::InverseDesignMode;
using xfoil::gui::InverseDesignWorkflowSetup;
using xfoil::gui::InverseMixedTargetDialog;
using xfoil::gui::InverseSegmentDialog;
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
    } else if (modal != nullptr) {
      modal->close();
    }
  });
  trigger->click();
  return acted;
}

void setNumericSegment(QWidget& widget) {
  QPushButton* setSegment =
      child<QPushButton>(widget, "mixedInverseSetSegmentButton");
  QVERIFY(setSegment != nullptr);
  const bool acted = runModalAction<InverseSegmentDialog>(
      setSegment, [](InverseSegmentDialog& dialog) {
        dialog.firstEdit()->setValue(0);
        dialog.lastEdit()->setValue(2);
        dialog.applyButton()->click();
      });
  QVERIFY(acted);
}

QCustomPlot* mixedDistributionPlot(QWidget& widget) {
  QWidget* view = child<QWidget>(widget, "mixedInverseDistributionView");
  if (view == nullptr) {
    return nullptr;
  }
  return view->findChild<QCustomPlot*>(QStringLiteral("inverseDistributionPlot"));
}

}  // namespace

class XFoilInverseDesignWidgetMixedOperationsTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void mixedControlsExistAndFullControlsRemain() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    QVERIFY(child<QWidget>(widget, "mixedInverseControls") != nullptr);
    QVERIFY(child<QWidget>(widget, "mixedInverseTargetPanel") != nullptr);
    QVERIFY(child<QWidget>(widget, "mixedInverseSegmentPanel") != nullptr);
    QVERIFY(child<QWidget>(widget, "mixedInverseConstraintsPanel") != nullptr);
    QVERIFY(child<QWidget>(widget, "mixedInverseExecutePanel") != nullptr);
    QVERIFY(child<QWidget>(widget, "fullInverseControls") != nullptr);
    QVERIFY(!widget.isDirty());
    QVERIFY(!widget.mixedInverseDirty());
  }

  void mixedTargetDialogApplyAndCancelAreLocal() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    widget.setCurrentMode(InverseDesignMode::mixedInverse);
    QPushButton* edit = child<QPushButton>(
        widget, "mixedInverseEditTargetButton");
    QVERIFY(edit != nullptr);

    const bool cancelled = runModalAction<InverseMixedTargetDialog>(
        edit, [](InverseMixedTargetDialog& dialog) {
          dialog.findChild<QPushButton*>(
                    QStringLiteral("inverseMixedTargetCancelButton"))
              ->click();
        });
    QVERIFY(cancelled);
    QVERIFY(!widget.mixedInverseDirty());

    const bool applied = runModalAction<InverseMixedTargetDialog>(
        edit, [](InverseMixedTargetDialog& dialog) {
          const int rows = dialog.table()->rowCount();
          for (int row = 0; row < rows; ++row) {
            const double q = (row == 0 || row == rows - 1) ? -1.0 : 1.0;
            dialog.table()->item(row, 1)->setText(QString::number(q));
          }
          dialog.applyButton()->click();
        });
    QVERIFY(applied);
    QVERIFY(widget.mixedInverseDirty());
  }

  void targetEditorShowsOnlyMarkedSegment() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    widget.setCurrentMode(InverseDesignMode::mixedInverse);
    setNumericSegment(widget);
    QPushButton* edit = child<QPushButton>(
        widget, "mixedInverseEditTargetButton");
    QVERIFY(edit != nullptr);
    int rows = 0;
    const bool acted = runModalAction<InverseMixedTargetDialog>(
        edit, [&rows](InverseMixedTargetDialog& dialog) {
          rows = dialog.table()->rowCount();
          dialog.findChild<QPushButton*>(
                    QStringLiteral("inverseMixedTargetCancelButton"))
              ->click();
        });
    QVERIFY(acted);
    QCOMPARE(rows, 3);
  }

  void numericSegmentClearSmoothAndConstraints() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    widget.setCurrentMode(InverseDesignMode::mixedInverse);
    setNumericSegment(widget);
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("mixedInverseStatusLabel")) == nullptr);

    child<QCheckBox>(widget, "mixedInverseSlopeMatchingCheck")
        ->setChecked(true);
    QVERIFY(widget.mixedInverseDirty());
    child<QCheckBox>(widget, "mixedInverseEndpointCurvatureCheck")
        ->setChecked(true);
    QVERIFY(widget.mixedInverseDirty());

    child<QPushButton>(widget, "mixedInverseSmoothButton")->click();
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("mixedInverseStatusLabel")) == nullptr);
    child<QPushButton>(widget, "mixedInverseClearSegmentButton")->click();
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("mixedInverseStatusLabel")) == nullptr);
    child<QPushButton>(widget, "mixedInverseResetButton")->click();
    QVERIFY(!widget.mixedInverseDirty());
  }

  void interactiveMarkSelectsTwoPointsAndShowsZone() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    widget.resize(1100, 800);
    widget.show();
    widget.setCurrentMode(InverseDesignMode::mixedInverse);
    QTabWidget* resultTabs =
        child<QTabWidget>(widget, "mixedInverseResultTabs");
    QVERIFY(resultTabs != nullptr);
    resultTabs->setCurrentIndex(1);
    QCoreApplication::processEvents();

    QPushButton* mark = child<QPushButton>(
        widget, "mixedInverseMarkSegmentButton");
    QVERIFY(mark != nullptr);
    mark->click();
    QVERIFY(mark->isChecked());

    QCustomPlot* plot = mixedDistributionPlot(widget);
    QVERIFY(plot != nullptr);
    QCPGraph* target =
        plot->findChild<QCPGraph*>(QStringLiteral("inverseTargetGraph"));
    QVERIFY(target != nullptr);
    QVERIFY(target->dataCount() > 2);
    const auto data = target->data();
    const int firstPixelX = static_cast<int>(
        plot->xAxis->coordToPixel(data->at(0)->key));
    const int firstPixelY = static_cast<int>(
        plot->yAxis->coordToPixel(data->at(0)->value));
    QTest::mouseClick(plot, Qt::LeftButton, Qt::NoModifier,
                      QPoint(firstPixelX, firstPixelY));
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("mixedInverseStatusLabel")) == nullptr);

    const int secondPixelX = static_cast<int>(
        plot->xAxis->coordToPixel(data->at(2)->key));
    const int secondPixelY = static_cast<int>(
        plot->yAxis->coordToPixel(data->at(2)->value));
    QTest::mouseClick(plot, Qt::LeftButton, Qt::NoModifier,
                      QPoint(secondPixelX, secondPixelY));
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("mixedInverseStatusLabel")) == nullptr);
    QVERIFY(!mark->isChecked());
    QCPItemRect* zone = plot->findChild<QCPItemRect*>(
        QStringLiteral("inverseTargetSegmentZone"));
    QVERIFY(zone != nullptr);
    QVERIFY(zone->visible());
  }

  void escapeCancelsMarking() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    widget.setCurrentMode(InverseDesignMode::mixedInverse);
    widget.show();
    QTabWidget* resultTabs =
        child<QTabWidget>(widget, "mixedInverseResultTabs");
    QVERIFY(resultTabs != nullptr);
    resultTabs->setCurrentIndex(1);
    QCoreApplication::processEvents();
    QPushButton* mark = child<QPushButton>(
        widget, "mixedInverseMarkSegmentButton");
    mark->click();
    QWidget* view = child<QWidget>(widget, "mixedInverseDistributionView");
    QVERIFY(view != nullptr);
    QTest::keyClick(view, Qt::Key_Escape);
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("mixedInverseStatusLabel")) == nullptr);
    QVERIFY(!mark->isChecked());
  }

  void maxIterationsDefaultsToSeven() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    widget.setCurrentMode(InverseDesignMode::mixedInverse);
    QLineEdit* iterations =
        child<QLineEdit>(widget, "mixedInverseMaxIterationsEdit");
    QVERIFY(iterations != nullptr);
    QCOMPARE(iterations->text(), QStringLiteral("7"));

    setNumericSegment(widget);
    iterations->setText(QStringLiteral("0"));
    QVERIFY(!child<QPushButton>(
                 widget, "mixedInverseExecuteButton")->isEnabled());
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("mixedInverseStatusLabel")) == nullptr);
  }

  void executeAndRestoreOneStep() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    widget.setCurrentMode(InverseDesignMode::mixedInverse);
    setNumericSegment(widget);
    auto* geometryView =
        child<QWidget>(widget, "mixedInverseGeometryView");
    QVERIFY(geometryView != nullptr);
    auto* geometryPlot = geometryView->findChild<QCustomPlot*>(
        QStringLiteral("geometryDesignPlot"));
    QVERIFY(geometryPlot != nullptr);
    auto* source = geometryPlot->findChild<QCPCurve*>(
        QStringLiteral("sourceGeometryContour"));
    auto* working = geometryPlot->findChild<QCPCurve*>(
        QStringLiteral("workingGeometryContour"));
    QVERIFY(source != nullptr);
    QVERIFY(working != nullptr);
    const int sourceCountBefore = source->dataCount();
    QVERIFY(sourceCountBefore > 0);
    const double sourceFirstKeyBefore =
        source->data()->constBegin()->key;
    const double sourceFirstValueBefore =
        source->data()->constBegin()->value;
    QCOMPARE(source->layer()->name(), QStringLiteral("sourceOverlay"));
    QCOMPARE(working->layer()->name(), QStringLiteral("main"));
    QVERIFY(source->layer()->index() > working->layer()->index());
    QVERIFY(source->visible());
    QVERIFY(!working->visible());
    child<QLineEdit>(widget, "mixedInverseMaxIterationsEdit")
        ->setText(QStringLiteral("50"));
    QPushButton* execute =
        child<QPushButton>(widget, "mixedInverseExecuteButton");
    QVERIFY(execute != nullptr);
    QVERIFY(execute->isEnabled());
    execute->click();
    QTRY_VERIFY_WITH_TIMEOUT(execute->isEnabled(), 120000);
    const QString state =
        child<QLabel>(widget, "mixedInverseStateLabel")->text();
    QVERIFY(state == QStringLiteral("Converged") ||
            state == QStringLiteral("Not converged"));
    QVERIFY(child<QLabel>(widget, "mixedInverseDiagnosticsLabel")
                ->text()
                .contains(QStringLiteral("Iterations")));
    QVERIFY(source->visible());
    QVERIFY(working->visible());
    QCOMPARE(source->dataCount(), sourceCountBefore);
    QCOMPARE(source->data()->constBegin()->key, sourceFirstKeyBefore);
    QCOMPARE(source->data()->constBegin()->value, sourceFirstValueBefore);
    QCOMPARE(source->layer()->name(), QStringLiteral("sourceOverlay"));
    QPushButton* restore =
        child<QPushButton>(widget, "mixedInverseRestoreButton");
    QVERIFY(restore->isEnabled());
    restore->click();
    QVERIFY(!restore->isEnabled());
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("mixedInverseStatusLabel")) == nullptr);
  }

  void cancelKeepsLastSnapshot() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    widget.setCurrentMode(InverseDesignMode::mixedInverse);
    setNumericSegment(widget);
    child<QLineEdit>(widget, "mixedInverseMaxIterationsEdit")
        ->setText(QStringLiteral("1000"));
    QPushButton* execute =
        child<QPushButton>(widget, "mixedInverseExecuteButton");
    QPushButton* cancel =
        child<QPushButton>(widget, "mixedInverseCancelButton");
    execute->click();
    cancel->click();
    QTRY_VERIFY_WITH_TIMEOUT(execute->isEnabled(), 120000);
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("mixedInverseStatusLabel")) == nullptr);
    QVERIFY(!child<QPushButton>(widget, "mixedInverseRestoreButton")
                 ->isEnabled());
  }

  void mixedOperationsDoNotChangeFull() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    widget.setCurrentMode(InverseDesignMode::mixedInverse);
    setNumericSegment(widget);
    QVERIFY(widget.mixedInverseDirty());
    QVERIFY(!widget.fullInverseDirty());
    widget.setCurrentMode(InverseDesignMode::fullInverse);
    QVERIFY(!widget.fullInverseDirty());
  }

  void mixedLayoutRemainsCompact() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    widget.resize(900, 700);
    widget.show();
    widget.setCurrentMode(InverseDesignMode::mixedInverse);
    QCoreApplication::processEvents();
    QTabWidget* tabs =
        widget.findChild<QTabWidget*>(QStringLiteral("inverseModeTabs"));
    QWidget* page = tabs->widget(1);
    QFrame* bar = page->findChild<QFrame*>(
        QStringLiteral("mixedInverseWorkspaceBar"));
    QWidget* controls =
        page->findChild<QWidget*>(QStringLiteral("mixedInverseControls"));
    QVERIFY(bar != nullptr);
    QVERIFY(controls != nullptr);
    QVERIFY((bar->height() + controls->height()) * 3 <= page->height());
  }
};

int runXFoilInverseDesignWidgetMixedOperationsTests(int argc,
                                                    char** argv) {
  XFoilInverseDesignWidgetMixedOperationsTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "XFoilInverseDesignWidgetMixedOperationsTests.moc"

// End: tests/gui/XFoilInverseDesignWidgetMixedOperationsTests.cpp
