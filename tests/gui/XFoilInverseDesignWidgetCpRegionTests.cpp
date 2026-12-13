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

// File: tests/gui/XFoilInverseDesignWidgetCpRegionTests.cpp
// Selected cp-Region GUI: two-click selection, numeric region dialog, draft
// controls, live nodes, cumulative apply, side lock and reset.

#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

#include <QApplication>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QLabel>
#include <QPoint>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QWidget>
#include <QtTest/QTest>

#include "InverseDesignDialogs.h"
#include "SelectedRegionCpDraftDialog.h"
#include "plots/InverseCpPlotView.h"
#include "qcustomplot.h"
#include "xfoil/core/geometry/Naca.h"
#include "xfoil/gui/XFoilInverseDesignWidget.h"

namespace {

using xfoil::geometry::AirfoilGeometry;
using xfoil::gui::InverseCpRegionDialog;
using xfoil::gui::InverseDesignMode;
using xfoil::gui::InverseDesignWorkflowSetup;
using xfoil::gui::SelectedRegionCpDraftDialog;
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
  QWidget* view = child<QWidget>(widget, "mixedInverseCpView");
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

bool curvePointPixel(QCPGraph* graph, int index, QPoint& position) {
  if (graph == nullptr || graph->dataCount() <= index || index < 0) {
    return false;
  }
  QCustomPlot* plot = graph->parentPlot();
  if (plot == nullptr) {
    return false;
  }
  const auto data = graph->data();
  position = QPoint(
      static_cast<int>(plot->xAxis->coordToPixel(data->at(index)->key)),
      static_cast<int>(plot->yAxis->coordToPixel(data->at(index)->value)));
  return true;
}

void beginMixed(XFoilInverseDesignWidget& widget) {
  QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
  widget.setCurrentMode(InverseDesignMode::mixedInverse);
  widget.resize(1200, 860);
  widget.show();
  QCoreApplication::processEvents();
}

}  // namespace

class XFoilInverseDesignWidgetCpRegionTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }
  void controlsShowOnlyRegionActionsOutsideEditing() {
    XFoilInverseDesignWidget widget;
    beginMixed(widget);
    QPushButton* select = child<QPushButton>(
        widget, "mixedInverseSelectCpRegionButton");
    QPushButton* set = child<QPushButton>(
        widget, "mixedInverseSetCpRegionButton");
    QPushButton* reset = child<QPushButton>(
        widget, "mixedInverseResetCpTargetButton");
    QVERIFY(select != nullptr);
    QVERIFY(set != nullptr);
    QVERIFY(reset != nullptr);
    QVERIFY(select->isVisible());
    QVERIFY(set->isVisible());
    QVERIFY(reset->isVisible());
    QCOMPARE(reset->text(), QStringLiteral("Reset target and release side"));
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("mixedInverseStatusLabel")) == nullptr);
    QVERIFY(!child<QPushButton>(
                 widget, "mixedInverseEditCpRegionPointsButton")->isVisible());
    QVERIFY(!child<QPushButton>(
                 widget, "mixedInverseApplyCpRegionButton")->isVisible());
  }

  void selectButtonShowsCancelWhilePicking() {
    XFoilInverseDesignWidget widget;
    beginMixed(widget);
    QPushButton* select = child<QPushButton>(
        widget, "mixedInverseSelectCpRegionButton");
    QVERIFY(select != nullptr);
    QCOMPARE(select->text(), QStringLiteral("Select Cp Region"));
    select->click();
    QCoreApplication::processEvents();
    QVERIFY(select->isChecked());
    QCOMPARE(select->text(), QStringLiteral("Cancel Selection"));
    select->click();
    QCoreApplication::processEvents();
    QVERIFY(!select->isChecked());
    QCOMPARE(select->text(), QStringLiteral("Select Cp Region"));
    QVERIFY(child<QPushButton>(
                widget, "mixedInverseSetCpRegionButton")->isEnabled());
    QVERIFY(!child<QPushButton>(
                 widget, "mixedInverseEditCpRegionPointsButton")->isVisible());
  }

  void escapeCancellingRegionPickReenablesSetButton() {
    XFoilInverseDesignWidget widget;
    beginMixed(widget);
    QPushButton* select = child<QPushButton>(
        widget, "mixedInverseSelectCpRegionButton");
    QPushButton* set = child<QPushButton>(
        widget, "mixedInverseSetCpRegionButton");
    QVERIFY(select != nullptr);
    QVERIFY(set != nullptr);
    select->click();
    QCoreApplication::processEvents();
    QVERIFY(select->isChecked());
    QVERIFY(!set->isEnabled());
    QCustomPlot* plot = cpPlot(widget);
    QVERIFY(plot != nullptr);
    plot->setFocus();
    QTest::keyClick(plot, Qt::Key_Escape);
    QCoreApplication::processEvents();
    QVERIFY(!select->isChecked());
    QCOMPARE(select->text(), QStringLiteral("Select Cp Region"));
    QVERIFY(set->isEnabled());
    QVERIFY(set->isVisible());
  }

  void externalSelectedBasisStaysLocalAndFeedsNextRegion() {
    XFoilInverseDesignWidget widget;
    beginMixed(widget);
    xfoil::InverseCpTarget target;
    target.upper = {{0.0, 1.0}, {0.25, -2.0}, {0.5, -2.0}, {0.75, -2.0},
                    {1.0, -2.0}};
    target.lower = {{0.0, 1.0}, {0.25, 0.5}, {0.5, 0.5}, {0.75, 0.5},
                    {1.0, 0.5}};
    xfoil::InverseCpConversionContext context;
    context.machNumber = 0.0;
    QVERIFY(widget.setSelectedCpEditingBasis(
                target, context, QStringLiteral("from Analysis"))
                .isOk());
    QVERIFY(!widget.isDirty());
    QVERIFY(!widget.hasLocalCpDraft());

    QPushButton* set = child<QPushButton>(
        widget, "mixedInverseSetCpRegionButton");
    QVERIFY(set != nullptr);
    bool applied = false;
    QTimer::singleShot(0, [&applied]() {
      QWidget* modal = QApplication::activeModalWidget();
      auto* dialog = dynamic_cast<InverseCpRegionDialog*>(modal);
      if (dialog == nullptr) {
        return;
      }
      dialog->startEdit()->setText(QStringLiteral("0.25"));
      dialog->endEdit()->setText(QStringLiteral("0.55"));
      dialog->applyButton()->click();
      applied = true;
    });
    set->click();
    QCoreApplication::processEvents();
    QVERIFY(applied);
    child<QPushButton>(widget, "mixedInverseApplyCpRegionButton")->click();
    QCoreApplication::processEvents();
    QVERIFY(widget.mixedInverseDirty());

    QCustomPlot* plot = cpPlot(widget);
    QVERIFY(plot != nullptr);
    QCPGraph* appliedTarget = graphOf(plot, "inverseCpTargetUpperGraph");
    QVERIFY(appliedTarget != nullptr);
    bool found = false;
    const auto data = appliedTarget->data();
    for (int index = 0; index < appliedTarget->dataCount(); ++index) {
      if (std::abs(data->at(index)->key - 0.5) < 0.03) {
        QVERIFY(std::abs(data->at(index)->value - 2.0) < 0.05);
        found = true;
        break;
      }
    }
    QVERIFY(found);
  }

  void numericRegionStartsDraftAndApplyCreatesSegment() {
    XFoilInverseDesignWidget widget;
    beginMixed(widget);
    QPushButton* set = child<QPushButton>(
        widget, "mixedInverseSetCpRegionButton");
    QVERIFY(set != nullptr);
    bool applied = false;
    QTimer::singleShot(0, [&applied]() {
      QWidget* modal = QApplication::activeModalWidget();
      auto* dialog = dynamic_cast<InverseCpRegionDialog*>(modal);
      if (dialog == nullptr) {
        return;
      }
      dialog->startEdit()->setText(QStringLiteral("0.25"));
      dialog->endEdit()->setText(QStringLiteral("0.55"));
      dialog->applyButton()->click();
      applied = true;
    });
    set->click();
    QCoreApplication::processEvents();
    QVERIFY(applied);
    QVERIFY(child<QPushButton>(
                widget, "mixedInverseEditCpRegionPointsButton")->isVisible());
    QVERIFY(child<QPushButton>(
                widget, "mixedInverseApplyCpRegionButton")->isVisible());
    QVERIFY(!child<QPushButton>(
                 widget, "mixedInverseSelectCpRegionButton")->isVisible());
    child<QPushButton>(widget, "mixedInverseApplyCpRegionButton")->click();
    QCoreApplication::processEvents();
    QVERIFY(widget.mixedInverseDirty());
    QVERIFY(child<QPushButton>(
                widget, "mixedInverseSelectCpRegionButton")->isVisible());
    QVERIFY(!child<QPushButton>(
                 widget, "mixedInverseApplyCpRegionButton")->isVisible());
  }

  void twoClickSelectionStartsDraft() {
    XFoilInverseDesignWidget widget;
    beginMixed(widget);
    QCustomPlot* plot = cpPlot(widget);
    QVERIFY(plot != nullptr);
    QCPGraph* target = graphOf(plot, "inverseCpTargetUpperGraph");
    QVERIFY(target != nullptr);
    QPoint first;
    QPoint second;
    QVERIFY(curvePointPixel(target, target->dataCount() / 4, first));
    QVERIFY(curvePointPixel(target, target->dataCount() / 2, second));
    child<QPushButton>(widget, "mixedInverseSelectCpRegionButton")->click();
    QCoreApplication::processEvents();
    QTest::mouseClick(plot, Qt::LeftButton, Qt::NoModifier, first);
    QCoreApplication::processEvents();
    QVERIFY(child<QPushButton>(
                widget, "mixedInverseSelectCpRegionButton")->isChecked());
    QTest::mouseClick(plot, Qt::LeftButton, Qt::NoModifier, second);
    QCoreApplication::processEvents();
    QVERIFY(child<QPushButton>(
                widget, "mixedInverseEditCpRegionPointsButton")->isVisible());
    QVERIFY(!child<QPushButton>(
                 widget, "mixedInverseSelectCpRegionButton")->isChecked());
  }

  void interactiveNodeAddAndDragUsesDraft() {
    XFoilInverseDesignWidget widget;
    beginMixed(widget);
    bool regionReady = false;
    QTimer::singleShot(0, [&regionReady]() {
      auto* dialog = dynamic_cast<InverseCpRegionDialog*>(
          QApplication::activeModalWidget());
      if (dialog == nullptr) {
        return;
      }
      dialog->startEdit()->setText(QStringLiteral("0.25"));
      dialog->endEdit()->setText(QStringLiteral("0.7"));
      dialog->applyButton()->click();
      regionReady = true;
    });
    child<QPushButton>(widget, "mixedInverseSetCpRegionButton")->click();
    QCoreApplication::processEvents();
    QVERIFY(regionReady);

    QCustomPlot* plot = cpPlot(widget);
    QVERIFY(plot != nullptr);
    QCPGraph* target = graphOf(plot, "inverseCpTargetUpperGraph");
    QVERIFY(target != nullptr);
    QPoint position;
    QVERIFY(curvePointPixel(target, target->dataCount() / 2, position));
    QTest::mouseClick(plot, Qt::LeftButton, Qt::ControlModifier, position);
    QCoreApplication::processEvents();
    QCPGraph* user = graphOf(plot, "inverseCpUserUpperGraph");
    QVERIFY(user != nullptr);
    QCOMPARE(user->dataCount(), 1);
    QVERIFY(curvePointPixel(user, 0, position));
    const double before = user->data()->at(0)->value;
    const QPoint end(position.x(), position.y() - 30);
    QTest::mousePress(plot, Qt::LeftButton, Qt::NoModifier, position);
    QTest::mouseMove(plot, end, 10);
    QTest::mouseRelease(plot, Qt::LeftButton, Qt::NoModifier, end);
    QCoreApplication::processEvents();
    QCOMPARE(user->dataCount(), 1);
    QVERIFY(std::abs(user->data()->at(0)->value - before) > 1.0e-9);
  }

  void firstBoundaryShowsSinglePointAndPreview() {
    XFoilInverseDesignWidget widget;
    beginMixed(widget);
    QCustomPlot* plot = cpPlot(widget);
    QVERIFY(plot != nullptr);
    QCPGraph* target = graphOf(plot, "inverseCpTargetUpperGraph");
    QVERIFY(target != nullptr);
    QPoint first;
    QPoint second;
    QVERIFY(curvePointPixel(target, target->dataCount() / 4, first));
    QVERIFY(curvePointPixel(target, target->dataCount() / 2, second));
    child<QPushButton>(widget, "mixedInverseSelectCpRegionButton")->click();
    QCoreApplication::processEvents();
    QTest::mouseClick(plot, Qt::LeftButton, Qt::NoModifier, first);
    QCoreApplication::processEvents();
    QCPGraph* point = plot->findChild<QCPGraph*>(
        QStringLiteral("inverseCpRegionPickPointGraph"));
    QVERIFY(point != nullptr);
    QVERIFY(point->visible());
    QCOMPARE(point->dataCount(), 1);
    QTest::mouseMove(plot, second);
    QCoreApplication::processEvents();
    auto* zone = plot->findChild<QCPItemRect*>(
        QStringLiteral("inverseCpPickRegionZone"));
    QVERIFY(zone != nullptr);
    QVERIFY(zone->visible());
    QTest::mouseClick(plot, Qt::LeftButton, Qt::NoModifier, second);
    QCoreApplication::processEvents();
    QVERIFY(child<QPushButton>(
                widget, "mixedInverseEditCpRegionPointsButton")->isVisible());
  }

  void firstBoundaryDragTracksUntilRelease() {
    XFoilInverseDesignWidget widget;
    beginMixed(widget);
    QCustomPlot* plot = cpPlot(widget);
    QVERIFY(plot != nullptr);
    QCPGraph* target = graphOf(plot, "inverseCpTargetUpperGraph");
    QVERIFY(target != nullptr);
    QPoint first;
    QPoint second;
    QVERIFY(curvePointPixel(target, target->dataCount() / 4, first));
    QVERIFY(curvePointPixel(target, target->dataCount() / 2, second));
    child<QPushButton>(widget, "mixedInverseSelectCpRegionButton")->click();
    QCoreApplication::processEvents();
    QTest::mousePress(plot, Qt::LeftButton, Qt::NoModifier, first);
    QTest::mouseMove(plot, second, 10);
    QTest::mouseRelease(plot, Qt::LeftButton, Qt::NoModifier, second);
    QCoreApplication::processEvents();
    QCPGraph* point = plot->findChild<QCPGraph*>(
        QStringLiteral("inverseCpRegionPickPointGraph"));
    QVERIFY(point != nullptr);
    QCOMPARE(point->dataCount(), 1);
    const double releaseX = plot->xAxis->pixelToCoord(second.x());
    QVERIFY(std::abs(point->data()->at(0)->key - releaseX) < 0.02);
    QVERIFY(child<QPushButton>(
                widget, "mixedInverseSelectCpRegionButton")->isChecked());
  }

  void firstBoundaryCanBeDraggedAfterRelease() {
    XFoilInverseDesignWidget widget;
    beginMixed(widget);
    QCustomPlot* plot = cpPlot(widget);
    QVERIFY(plot != nullptr);
    QCPGraph* target = graphOf(plot, "inverseCpTargetUpperGraph");
    QVERIFY(target != nullptr);
    QPoint first;
    QPoint second;
    QVERIFY(curvePointPixel(target, target->dataCount() / 4, first));
    QVERIFY(curvePointPixel(target, target->dataCount() / 2, second));
    child<QPushButton>(widget, "mixedInverseSelectCpRegionButton")->click();
    QCoreApplication::processEvents();
    QTest::mouseClick(plot, Qt::LeftButton, Qt::NoModifier, first);
    QCoreApplication::processEvents();
    QCPGraph* point = plot->findChild<QCPGraph*>(
        QStringLiteral("inverseCpRegionPickPointGraph"));
    QVERIFY(point != nullptr);
    QCOMPARE(point->dataCount(), 1);
    QPoint anchor;
    QVERIFY(curvePointPixel(point, 0, anchor));
    QTest::mousePress(plot, Qt::LeftButton, Qt::NoModifier, anchor);
    QTest::mouseMove(plot, second, 10);
    QTest::mouseRelease(plot, Qt::LeftButton, Qt::NoModifier, second);
    QCoreApplication::processEvents();
    QCOMPARE(point->dataCount(), 1);
    const double releaseX = plot->xAxis->pixelToCoord(second.x());
    QVERIFY(std::abs(point->data()->at(0)->key - releaseX) < 0.02);
    QVERIFY(child<QPushButton>(
                widget, "mixedInverseSelectCpRegionButton")->isChecked());
  }

  void fixedRegionBoundaryCanBeDraggedInDraft() {
    XFoilInverseDesignWidget widget;
    beginMixed(widget);
    bool regionReady = false;
    QTimer::singleShot(0, [&regionReady]() {
      auto* dialog = dynamic_cast<InverseCpRegionDialog*>(
          QApplication::activeModalWidget());
      if (dialog == nullptr) {
        return;
      }
      dialog->startEdit()->setText(QStringLiteral("0.3"));
      dialog->endEdit()->setText(QStringLiteral("0.7"));
      dialog->applyButton()->click();
      regionReady = true;
    });
    child<QPushButton>(widget, "mixedInverseSetCpRegionButton")->click();
    QCoreApplication::processEvents();
    QVERIFY(regionReady);

    QCustomPlot* plot = cpPlot(widget);
    QVERIFY(plot != nullptr);
    QCPGraph* fixed = graphOf(plot, "inverseCpFixedUpperGraph");
    QVERIFY(fixed != nullptr);
    QVERIFY(fixed->dataCount() >= 2);
    QPoint start;
    QVERIFY(curvePointPixel(fixed, 0, start));
    const double before = fixed->data()->at(0)->key;
    const QPoint end(start.x() + 20, start.y());
    QTest::mousePress(plot, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(plot, end, 10);
    QCoreApplication::processEvents();
    QVERIFY(std::abs(fixed->data()->at(0)->key - before) > 1.0e-9);
    auto* preview = plot->findChild<QCPItemRect*>(
        QStringLiteral("inverseCpPickRegionZone"));
    QVERIFY(preview != nullptr);
    QVERIFY(preview->visible());
    QTest::mouseRelease(plot, Qt::LeftButton, Qt::NoModifier, end);
    QCoreApplication::processEvents();
    QVERIFY(fixed->dataCount() >= 2);
    QVERIFY(std::abs(fixed->data()->at(0)->key - before) > 1.0e-9);
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("mixedInverseStatusLabel")) == nullptr);
  }

  void cumulativeSecondRegionApplies() {
    XFoilInverseDesignWidget widget;
    beginMixed(widget);
    bool first = false;
    QTimer::singleShot(0, [&first]() {
      auto* dialog = dynamic_cast<InverseCpRegionDialog*>(
          QApplication::activeModalWidget());
      if (dialog == nullptr) {
        return;
      }
      dialog->startEdit()->setText(QStringLiteral("0.2"));
      dialog->endEdit()->setText(QStringLiteral("0.4"));
      dialog->applyButton()->click();
      first = true;
    });
    child<QPushButton>(widget, "mixedInverseSetCpRegionButton")->click();
    QCoreApplication::processEvents();
    QVERIFY(first);
    auto* geometryView =
        child<QWidget>(widget, "mixedInverseGeometryView");
    QVERIFY(geometryView != nullptr);
    auto* geometryPlot = geometryView->findChild<QCustomPlot*>(
        QStringLiteral("geometryDesignPlot"));
    QVERIFY(geometryPlot != nullptr);
    auto* source = geometryPlot->findChild<QCPCurve*>(
        QStringLiteral("sourceGeometryContour"));
    QVERIFY(source != nullptr);
    const int sourceCountBefore = source->dataCount();
    const double sourceKeyBefore = source->data()->constBegin()->key;
    child<QPushButton>(widget, "mixedInverseApplyCpRegionButton")->click();
    QCoreApplication::processEvents();
    QVERIFY(source->visible());
    QCOMPARE(source->dataCount(), sourceCountBefore);
    QCOMPARE(source->data()->constBegin()->key, sourceKeyBefore);

    bool second = false;
    QTimer::singleShot(0, [&second]() {
      auto* dialog = dynamic_cast<InverseCpRegionDialog*>(
          QApplication::activeModalWidget());
      if (dialog == nullptr) {
        return;
      }
      dialog->startEdit()->setText(QStringLiteral("0.6"));
      dialog->endEdit()->setText(QStringLiteral("0.8"));
      dialog->applyButton()->click();
      second = true;
    });
    child<QPushButton>(widget, "mixedInverseSetCpRegionButton")->click();
    QCoreApplication::processEvents();
    QVERIFY(second);
    child<QPushButton>(widget, "mixedInverseApplyCpRegionButton")->click();
    QCoreApplication::processEvents();
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("mixedInverseStatusLabel")) == nullptr);
    QVERIFY(widget.mixedInverseDirty());
    QVERIFY(child<QPushButton>(
                widget, "mixedInverseSelectCpRegionButton")->isVisible());
  }

  void controlPointDialogUpdatesLiveDraft() {
    XFoilInverseDesignWidget widget;
    beginMixed(widget);
    // Use the numeric region dialog first.
    bool regionReady = false;
    QTimer::singleShot(0, [&regionReady]() {
      auto* dialog = dynamic_cast<InverseCpRegionDialog*>(
          QApplication::activeModalWidget());
      if (dialog == nullptr) {
        return;
      }
      dialog->startEdit()->setText(QStringLiteral("0.3"));
      dialog->endEdit()->setText(QStringLiteral("0.7"));
      dialog->applyButton()->click();
      regionReady = true;
    });
    child<QPushButton>(widget, "mixedInverseSetCpRegionButton")->click();
    QCoreApplication::processEvents();
    QVERIFY(regionReady);

    bool nodeReady = false;
    QTimer::singleShot(0, [&nodeReady]() {
      auto* dialog = dynamic_cast<SelectedRegionCpDraftDialog*>(
          QApplication::activeModalWidget());
      if (dialog == nullptr) {
        return;
      }
      dialog->addButton()->click();
      dialog->table()->item(1, 1)->setText(QStringLiteral("0.1"));
      dialog->applyButton()->click();
      nodeReady = true;
    });
    child<QPushButton>(widget, "mixedInverseEditCpRegionPointsButton")->click();
    QCoreApplication::processEvents();
    QVERIFY(nodeReady);
    QCustomPlot* plot = cpPlot(widget);
    QVERIFY(plot != nullptr);
    QCPGraph* user = graphOf(plot, "inverseCpUserUpperGraph");
    QVERIFY(user != nullptr);
    QVERIFY(user->dataCount() > 0);
  }

  void resetReleasesSideLock() {
    XFoilInverseDesignWidget widget;
    beginMixed(widget);
    // Create an upper segment.
    bool ready = false;
    QTimer::singleShot(0, [&ready]() {
      auto* dialog = dynamic_cast<InverseCpRegionDialog*>(
          QApplication::activeModalWidget());
      if (dialog == nullptr) {
        return;
      }
      dialog->startEdit()->setText(QStringLiteral("0.3"));
      dialog->endEdit()->setText(QStringLiteral("0.6"));
      dialog->applyButton()->click();
      ready = true;
    });
    child<QPushButton>(widget, "mixedInverseSetCpRegionButton")->click();
    QCoreApplication::processEvents();
    QVERIFY(ready);
    child<QPushButton>(widget, "mixedInverseApplyCpRegionButton")->click();
    QCoreApplication::processEvents();

    // The lower region is rejected while the upper segment exists.
    bool blocked = false;
    QTimer::singleShot(0, [&blocked]() {
      auto* dialog = dynamic_cast<InverseCpRegionDialog*>(
          QApplication::activeModalWidget());
      if (dialog == nullptr) {
        return;
      }
      dialog->sideCombo()->setCurrentIndex(1);
      dialog->startEdit()->setText(QStringLiteral("0.3"));
      dialog->endEdit()->setText(QStringLiteral("0.6"));
      dialog->applyButton()->click();
      blocked = !dialog->validationLabel()->text().isEmpty();
      dialog->reject();
    });
    child<QPushButton>(widget, "mixedInverseSetCpRegionButton")->click();
    QCoreApplication::processEvents();
    QVERIFY(blocked);

    child<QPushButton>(widget, "mixedInverseResetCpTargetButton")->click();
    QCoreApplication::processEvents();
    bool lowerAccepted = false;
    QTimer::singleShot(0, [&lowerAccepted]() {
      auto* dialog = dynamic_cast<InverseCpRegionDialog*>(
          QApplication::activeModalWidget());
      if (dialog == nullptr) {
        return;
      }
      dialog->sideCombo()->setCurrentIndex(1);
      dialog->startEdit()->setText(QStringLiteral("0.3"));
      dialog->endEdit()->setText(QStringLiteral("0.6"));
      dialog->applyButton()->click();
      lowerAccepted = true;
    });
    child<QPushButton>(widget, "mixedInverseSetCpRegionButton")->click();
    QCoreApplication::processEvents();
    QVERIFY(lowerAccepted);
    QVERIFY(child<QPushButton>(
                widget, "mixedInverseEditCpRegionPointsButton")->isVisible());
    child<QPushButton>(widget, "mixedInverseApplyCpRegionButton")->click();
    QCoreApplication::processEvents();
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("mixedInverseStatusLabel")) == nullptr);
    QVERIFY(widget.mixedInverseDirty());
  }
};

int runXFoilInverseDesignWidgetCpRegionTests(int argc, char** argv) {
  XFoilInverseDesignWidgetCpRegionTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "XFoilInverseDesignWidgetCpRegionTests.moc"

// End: tests/gui/XFoilInverseDesignWidgetCpRegionTests.cpp
