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

// File: tests/gui/XFoilInverseDesignWidgetOperationsTests.cpp
// INV-5 worker/control contracts: one worker, target draft, mapping,
// refinement, execute/cancel, PERT, spectrum and mode independence.

#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTableWidget>
#include <QThread>
#include <QTimer>
#include <QWidget>
#include <QtTest/QTest>

#include "InverseDesignDialogs.h"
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
using xfoil::gui::InversePerturbDialog;
using xfoil::gui::InverseSegmentDialog;
using xfoil::gui::InverseSpectrumDialog;
using xfoil::gui::InverseTargetDialog;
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

void applyValidTarget(XFoilInverseDesignWidget& widget) {
  QPushButton* edit = child<QPushButton>(
      widget, "fullInverseEditTargetButton");
  QVERIFY(edit != nullptr);
  const bool acted = runModalAction<InverseTargetDialog>(
      edit, [](InverseTargetDialog& dialog) {
        const int rows = dialog.table()->rowCount();
        for (int row = 0; row < rows; ++row) {
          const double q = (row == 0 || row == rows - 1) ? -1.0 : 1.0;
          dialog.table()->item(row, 1)->setText(
              QString::number(q));
        }
        if (dialog.valuesTable()->rowCount() > 0) {
          dialog.valuesTable()->item(0, 0)->setText(
              QStringLiteral("2"));
        }
        dialog.applyButton()->click();
      });
  QVERIFY(acted);
}

}  // namespace

class XFoilInverseDesignWidgetOperationsTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void setupCreatesOneWorkerAndFullControls() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    QVERIFY(widget.hasGeometry());
    QCOMPARE(widget.currentMode(), InverseDesignMode::fullInverse);

    const auto threads = widget.findChildren<QThread*>(
        QStringLiteral("inverseWorkerThread"));
    QCOMPARE(threads.size(), 1);
    QVERIFY(!threads.front()->isFinished());

    QVERIFY(child<QWidget>(widget, "fullInverseControls") != nullptr);
    QVERIFY(child<QWidget>(widget, "fullInverseTargetPanel") != nullptr);
    QVERIFY(child<QWidget>(widget, "mixedInverseTargetPanel") != nullptr);
    QVERIFY(!widget.isDirty());
    QVERIFY(!widget.fullInverseDirty());
    QVERIFY(!widget.mixedInverseDirty());
  }

  void controlsRemainCompactAtReviewSize() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    widget.resize(900, 700);
    widget.show();
    QCoreApplication::processEvents();

    QTabWidget* tabs =
        widget.findChild<QTabWidget*>(QStringLiteral("inverseModeTabs"));
    QVERIFY(tabs != nullptr);
    QWidget* page = tabs->widget(0);
    QVERIFY(page != nullptr);
    QFrame* bar = page->findChild<QFrame*>(
        QStringLiteral("fullInverseWorkspaceBar"));
    QWidget* controls =
        page->findChild<QWidget*>(QStringLiteral("fullInverseControls"));
    QVERIFY(bar != nullptr);
    QVERIFY(controls != nullptr);
    QVERIFY((bar->height() + controls->height()) * 3 <= page->height());
    QVERIFY(page->findChild<QWidget*>(
                QStringLiteral("mixedInverseTargetPanel")) == nullptr);
  }

  void targetDialogApplyIsAtomicAndCancelIsLocal() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    const std::size_t before = widget.activeOutputGeometry()->pointCount();

    QPushButton* edit = child<QPushButton>(
        widget, "fullInverseEditTargetButton");
    QVERIFY(edit != nullptr);
    const bool cancelled = runModalAction<InverseTargetDialog>(
        edit, [](InverseTargetDialog& dialog) {
          dialog.findChild<QPushButton*>(
                    QStringLiteral("inverseTargetCancelButton"))
              ->click();
        });
    QVERIFY(cancelled);
    QVERIFY(!widget.isDirty());
    QCOMPARE(widget.activeOutputGeometry()->pointCount(), before);

    applyValidTarget(widget);
    QVERIFY(widget.isDirty());
    QVERIFY(!child<QLabel>(widget, "fullInverseGeometryHint")->isHidden());
  }

  void mappingAndResetInvalidateAndRestore() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());

    QCheckBox* symmetry =
        child<QCheckBox>(widget, "fullInverseSymmetryCheck");
    QVERIFY(symmetry != nullptr);
    symmetry->setChecked(true);
    QVERIFY(widget.isDirty());

    QPushButton* reset =
        child<QPushButton>(widget, "fullInverseResetButton");
    QVERIFY(reset != nullptr);
    reset->click();
    QVERIFY(!widget.isDirty());

    QLineEdit* gapX = child<QLineEdit>(widget, "fullInverseGapXEdit");
    QLineEdit* gapY = child<QLineEdit>(widget, "fullInverseGapYEdit");
    QPushButton* applyGap =
        child<QPushButton>(widget, "fullInverseApplyGapButton");
    QVERIFY(gapX != nullptr);
    QVERIFY(gapY != nullptr);
    QVERIFY(applyGap != nullptr);
    gapX->setText(QStringLiteral("0.01"));
    gapY->setText(QStringLiteral("0"));
    applyGap->click();
    QVERIFY(widget.isDirty());

    QSignalSpy errors(&widget,
                      &XFoilInverseDesignWidget::errorOccurred);
    gapX->setText(QStringLiteral("not-a-number"));
    applyGap->click();
    QCOMPARE(errors.count(), 1);
    QVERIFY(errors.last().at(0).toString().contains(
        QStringLiteral("TE gap values")));
    gapX->setText(QStringLiteral("0.01"));

    QLineEdit* angle = child<QLineEdit>(widget, "fullInverseTeAngleEdit");
    QPushButton* applyAngle =
        child<QPushButton>(widget, "fullInverseApplyAngleButton");
    QVERIFY(angle != nullptr);
    QVERIFY(applyAngle != nullptr);
    angle->setText(QStringLiteral("2"));
    applyAngle->click();
    QVERIFY(widget.isDirty());

    reset->click();
    QVERIFY(!widget.isDirty());
  }

  void segmentSmoothAndFilterRemainLocalToFull() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    QPushButton* setSegment =
        child<QPushButton>(widget, "fullInverseSetSegmentButton");
    QVERIFY(setSegment != nullptr);
    const bool acted = runModalAction<InverseSegmentDialog>(
        setSegment, [](InverseSegmentDialog& dialog) {
          dialog.firstEdit()->setValue(1);
          dialog.lastEdit()->setValue(2);
          dialog.applyButton()->click();
        });
    QVERIFY(acted);
    QVERIFY(widget.isDirty());

    child<QPushButton>(widget, "fullInverseSmoothButton")->click();
    child<QPushButton>(widget, "fullInverseFilterButton")->click();
    QVERIFY(widget.isDirty());
    QVERIFY(!widget.mixedInverseDirty());

    child<QPushButton>(widget, "fullInverseClearSegmentButton")->click();
    QVERIFY(widget.isDirty());
    child<QPushButton>(widget, "fullInverseResetButton")->click();
    QVERIFY(!widget.isDirty());
  }

  void executeShowsResultAndDiagnostics() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());

    QPushButton* execute =
        child<QPushButton>(widget, "fullInverseExecuteButton");
    QVERIFY(execute != nullptr);
    execute->click();
    QTRY_VERIFY_WITH_TIMEOUT(execute->isEnabled(), 120000);
    QVERIFY(child<QLabel>(widget, "fullInverseGeometryHint")->isHidden());
    QVERIFY(child<QLabel>(widget, "fullInverseDiagnosticsLabel")
                ->text()
                .contains(QStringLiteral("Iterations")));
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("fullInverseStatusLabel")) == nullptr);
    const QString state =
        child<QLabel>(widget, "fullInverseStateLabel")->text();
    QVERIFY(state == QStringLiteral("Converged") ||
            state == QStringLiteral("Not converged"));
  }

  void cancelKeepsLastSnapshot() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    QPushButton* execute =
        child<QPushButton>(widget, "fullInverseExecuteButton");
    QPushButton* cancel =
        child<QPushButton>(widget, "fullInverseCancelButton");
    QVERIFY(execute != nullptr);
    QVERIFY(cancel != nullptr);
    execute->click();
    cancel->click();
    QTRY_VERIFY_WITH_TIMEOUT(execute->isEnabled(), 120000);
    QVERIFY(widget.findChild<QLabel*>(
                QStringLiteral("fullInverseStatusLabel")) == nullptr);
    QVERIFY(!child<QLabel>(widget, "fullInverseGeometryHint")->isHidden());
  }

  void busyRejectsSetupAndSecondJob() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    QPushButton* execute =
        child<QPushButton>(widget, "fullInverseExecuteButton");
    execute->click();
    const auto rejected = widget.applySetup(setupFor(makeNaca(0012)));
    QVERIFY(rejected.isErr());
    QCOMPARE(QString::fromStdString(rejected.error().code),
             QStringLiteral("gui.busy"));
    child<QPushButton>(widget, "fullInverseCancelButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(execute->isEnabled(), 120000);
  }

  void perturbDialogStartsAndRestoresButtons() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    QPushButton* perturb =
        child<QPushButton>(widget, "fullInversePerturbButton");
    QVERIFY(perturb != nullptr);
    const bool acted = runModalAction<InversePerturbDialog>(
        perturb, [](InversePerturbDialog& dialog) {
          dialog.indexEdit()->setValue(0);
          dialog.realEdit()->setText(QStringLiteral("0.001"));
          dialog.imaginaryEdit()->setText(QStringLiteral("0"));
          dialog.applyButton()->click();
        });
    QVERIFY(acted);
    QTRY_VERIFY_WITH_TIMEOUT(perturb->isEnabled(), 120000);
    QVERIFY(perturb->text().contains(QStringLiteral("Perturb")));
    QVERIFY(widget.hasGeometry());
  }

  void spectrumDialogIsReadOnlyAndKeepsDirty() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    QPushButton* spectrum =
        child<QPushButton>(widget, "fullInverseSpectrumButton");
    QVERIFY(spectrum != nullptr);
    int rows = 0;
    int columns = 0;
    QAbstractItemView::EditTriggers triggers = QAbstractItemView::AllEditTriggers;
    const bool acted = runModalAction<InverseSpectrumDialog>(
        spectrum, [&rows, &columns, &triggers](InverseSpectrumDialog& dialog) {
          rows = dialog.table()->rowCount();
          columns = dialog.table()->columnCount();
          triggers = dialog.table()->editTriggers();
          dialog.findChild<QPushButton*>(
                    QStringLiteral("inverseSpectrumCloseButton"))
              ->click();
        });
    QVERIFY(acted);
    QCOMPARE(columns, 5);
    QCOMPARE(triggers, QAbstractItemView::NoEditTriggers);
    QVERIFY(rows > 0);
    QVERIFY(!widget.isDirty());
  }

  void fullOperationsDoNotChangeMixedAndResetIsActiveOnly() {
    XFoilInverseDesignWidget widget;
    QVERIFY(widget.applySetup(setupFor(makeNaca(2412))).isOk());
    widget.setCurrentMode(InverseDesignMode::mixedInverse);
    QVERIFY(!widget.mixedInverseDirty());
    child<QCheckBox>(widget, "fullInverseSymmetryCheck")->setChecked(true);
    QVERIFY(widget.fullInverseDirty());
    QVERIFY(!widget.mixedInverseDirty());

    QVERIFY(widget.resetActiveModeToSource().isOk());
    QVERIFY(widget.fullInverseDirty());
    QVERIFY(!widget.mixedInverseDirty());

    widget.setCurrentMode(InverseDesignMode::fullInverse);
    QVERIFY(widget.isDirty());
  }

  void twoWidgetsAreIndependent() {
    XFoilInverseDesignWidget first;
    XFoilInverseDesignWidget second;
    QVERIFY(first.applySetup(setupFor(makeNaca(2412))).isOk());
    QVERIFY(second.applySetup(setupFor(makeNaca(0012))).isOk());
    child<QCheckBox>(first, "fullInverseSymmetryCheck")->setChecked(true);
    QVERIFY(first.fullInverseDirty());
    QVERIFY(!second.fullInverseDirty());
  }

  void destructionDuringExecuteIsSafe() {
    auto* widget = new XFoilInverseDesignWidget();
    QVERIFY(widget->applySetup(setupFor(makeNaca(2412))).isOk());
    child<QPushButton>(*widget, "fullInverseExecuteButton")->click();
    delete widget;
    QCoreApplication::processEvents();
    QVERIFY(true);
  }
};

int runXFoilInverseDesignWidgetOperationsTests(int argc, char** argv) {
  XFoilInverseDesignWidgetOperationsTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "XFoilInverseDesignWidgetOperationsTests.moc"

// End: tests/gui/XFoilInverseDesignWidgetOperationsTests.cpp
