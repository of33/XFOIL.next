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

// File: tests/gui/InverseDesignDialogsTests.cpp
// Owning-draft contracts for the INV-5 target, PERT, segment and spectrum
// dialogs.

#include <cmath>
#include <cstddef>
#include <vector>

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QGuiApplication>
#include <QLabel>
#include <QLocale>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QtTest/QTest>

#include "InverseDesignDialogs.h"

namespace {

using xfoil::FullInverseCoefficientRow;
using xfoil::FullInverseDesignDefinition;
using xfoil::InverseCpRegion;
using xfoil::InverseCpSide;
using xfoil::InverseOperatingSpecificationKind;
using xfoil::gui::InversePerturbRequest;
using xfoil::InverseTargetPoint;
using xfoil::InverseTargetSegment;
using xfoil::gui::InverseMixedTargetDialog;
using xfoil::gui::InverseCpRegionDialog;
using xfoil::gui::InverseOperatingDialog;
using xfoil::gui::InversePerturbDialog;
using xfoil::gui::InverseSegmentDialog;
using xfoil::gui::InverseSpectrumDialog;
using xfoil::gui::InverseTargetDialog;

FullInverseDesignDefinition exampleDefinition() {
  FullInverseDesignDefinition definition;
  definition.designDistribution.points = {
      InverseTargetPoint{0.0, -1.0},
      InverseTargetPoint{0.5, 1.0},
      InverseTargetPoint{1.0, -0.5}};
  definition.operatingKind =
      InverseOperatingSpecificationKind::alpha;
  definition.operatingValues = {2.0, 4.0};
  return definition;
}

}  // namespace

class InverseDesignDialogsTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void cpRegionDialogResolvesAndShowsResolvedBounds() {
    InverseCpRegion initial;
    initial.side = InverseCpSide::upper;
    initial.startXOverChord = 0.3;
    initial.endXOverChord = 0.7;
    InverseCpRegionDialog dialog(initial);
    bool called = false;
    dialog.setMappingCallback(
        [&called](const xfoil::InverseCpRegion& region) {
          called = true;
          xfoil::MixedInverseCpRegionMapping mapping;
          mapping.requestedRegion = region;
          mapping.targetSegment.firstIndex = 7;
          mapping.targetSegment.lastIndex = 19;
          mapping.resolvedStartXOverChord = 0.31;
          mapping.resolvedEndXOverChord = 0.69;
          return xfoil::Result<xfoil::MixedInverseCpRegionMapping>::ok(
              mapping);
        });
    dialog.sideCombo()->setCurrentIndex(1);
    dialog.startEdit()->setText(QStringLiteral("0.7"));
    dialog.endEdit()->setText(QStringLiteral("0.3"));
    dialog.applyButton()->click();
    QVERIFY(called);
    const auto mapping = dialog.mapping();
    QVERIFY(mapping.isOk());
    QCOMPARE(mapping.value().targetSegment.firstIndex, std::size_t{7});
    QCOMPARE(mapping.value().targetSegment.lastIndex, std::size_t{19});
    QCOMPARE(mapping.value().requestedRegion.side, InverseCpSide::lower);
    QCOMPARE(dialog.firstIndexLabel()->text(), QStringLiteral("7"));
    QCOMPARE(dialog.lastIndexLabel()->text(), QStringLiteral("19"));
  }

  void cpRegionDialogRejectsInvalidAndMappingErrors() {
    InverseCpRegion initial;
    initial.side = InverseCpSide::upper;
    initial.startXOverChord = 0.3;
    initial.endXOverChord = 0.7;
    InverseCpRegionDialog dialog(initial);
    dialog.setMappingCallback([](const xfoil::InverseCpRegion&) {
      return xfoil::Result<xfoil::MixedInverseCpRegionMapping>::fail(
          xfoil::Error::make(xfoil::ErrorCategory::invalidArgument,
                             "mixedInverse.targetSideLocked",
                             "locked", "inverse.cpRegion"));
    });
    dialog.startEdit()->setText(QStringLiteral("not-a-number"));
    QVERIFY(dialog.region().isErr());
    dialog.startEdit()->setText(QStringLiteral("0.2"));
    dialog.applyButton()->click();
    QVERIFY(dialog.mapping().isErr());
    QVERIFY(!dialog.validationLabel()->text().isEmpty());
  }

  void operatingDialogShowsCurrentSpecAndCollectsChanges() {
    InverseOperatingDialog dialog(exampleDefinition());
    QCOMPARE(dialog.kindCombo()->count(), 2);
    QCOMPARE(dialog.kindCombo()->currentIndex(), 0);
    QCOMPARE(dialog.valuesTable()->rowCount(), 2);
    QCOMPARE(dialog.valuesTable()->horizontalHeaderItem(0)->text(),
             QStringLiteral("Alpha [deg]"));

    dialog.kindCombo()->setCurrentIndex(1);
    QCOMPARE(dialog.valuesTable()->horizontalHeaderItem(0)->text(),
             QStringLiteral("Lift coefficient CL"));
    dialog.valuesTable()->item(0, 0)->setText(QStringLiteral("1.25"));
    const auto specification = dialog.specification();
    QVERIFY(specification.isOk());
    QCOMPARE(specification.value().kind,
             InverseOperatingSpecificationKind::liftCoefficient);
    QCOMPARE(specification.value().values.size(), std::size_t{2});
    QCOMPARE(specification.value().values[0], 1.25);
    QCOMPARE(specification.value().values[1], 4.0);
  }

  void operatingDialogValidatesFiniteAndOneToFiveValues() {
    InverseOperatingDialog dialog(exampleDefinition());
    dialog.valuesTable()->item(0, 0)->setText(
        QStringLiteral("not-a-number"));
    QVERIFY(dialog.specification().isErr());
    dialog.valuesTable()->item(0, 0)->setText(QStringLiteral("2"));
    QVERIFY(dialog.specification().isOk());

    for (int index = 0; index < 6; ++index) {
      dialog.addValueButton()->click();
    }
    QCOMPARE(dialog.valuesTable()->rowCount(), 5);
    for (int index = 0; index < 6; ++index) {
      dialog.deleteValueButton()->click();
    }
    QCOMPARE(dialog.valuesTable()->rowCount(), 1);
    QVERIFY(dialog.specification().isOk());
  }

  void targetDialogUsesCanonicalColumnsAndDraft() {
    InverseTargetDialog dialog(exampleDefinition());
    QCOMPARE(dialog.table()->columnCount(), 2);
    QCOMPARE(dialog.table()->rowCount(), 3);
    QCOMPARE(dialog.table()->horizontalHeaderItem(0)->text(),
             QStringLiteral("Normalized arc length S/S(N)"));
    QCOMPARE(dialog.table()->horizontalHeaderItem(1)->text(),
             QStringLiteral("Incompressible velocity ratio (Q)"));
    QCOMPARE(dialog.valuesTable()->rowCount(), 2);
    QCOMPARE(dialog.specCombo()->count(), 2);
    QCOMPARE(dialog.specCombo()->itemText(0), QStringLiteral("Alpha"));
    QCOMPARE(dialog.specCombo()->itemText(1),
             QStringLiteral("Lift coefficient"));

    const auto draft = dialog.collectDefinition();
    QVERIFY(draft.isOk());
    QCOMPARE(draft.value().designDistribution.points.size(),
             std::size_t{3});
    QCOMPARE(draft.value().operatingValues.size(), std::size_t{2});
  }

  void targetDialogSortsAndValidatesStrictGrid() {
    InverseTargetDialog dialog(exampleDefinition());
    dialog.table()->item(0, 0)->setText(QStringLiteral("0.9"));
    dialog.findChild<QPushButton*>(
              QStringLiteral("inverseTargetSortButton"))
        ->click();
    QCOMPARE(dialog.table()->item(0, 0)->text(),
             QLocale().toString(0.5, 'g', 12));
    QCOMPARE(dialog.table()->item(2, 0)->text(),
             QLocale().toString(1.0, 'g', 12));

    dialog.table()->item(1, 0)->setText(QStringLiteral("0.5"));
    QVERIFY(dialog.collectDefinition().isErr());
    dialog.table()->item(1, 0)->setText(QStringLiteral("0.7"));
    QVERIFY(dialog.collectDefinition().isOk());
  }

  void targetDialogRejectsInvalidCellAndStagnation() {
    InverseTargetDialog dialog(exampleDefinition());
    dialog.table()->item(0, 1)->setText(QStringLiteral("not-a-number"));
    QVERIFY(dialog.collectDefinition().isErr());
    dialog.table()->item(0, 1)->setText(QStringLiteral("-1"));
    dialog.table()->item(1, 1)->setText(QStringLiteral("-2"));
    dialog.table()->item(2, 1)->setText(QStringLiteral("-3"));
    QVERIFY(dialog.collectDefinition().isErr());
  }

  void targetDialogKeepsValuesWhenKindChanges() {
    InverseTargetDialog dialog(exampleDefinition());
    dialog.specCombo()->setCurrentIndex(1);
    const auto draft = dialog.collectDefinition();
    QVERIFY(draft.isOk());
    QCOMPARE(draft.value().operatingKind,
             InverseOperatingSpecificationKind::liftCoefficient);
    QCOMPARE(draft.value().operatingValues.size(), std::size_t{2});
    QCOMPARE(draft.value().operatingValues[0], 2.0);
    QCOMPARE(draft.value().operatingValues[1], 4.0);
  }

  void targetDialogEnforcesOneToFiveValues() {
    InverseTargetDialog dialog(exampleDefinition());
    for (int index = 0; index < 6; ++index) {
      dialog.findChild<QPushButton*>(
                QStringLiteral("inverseTargetAddValueButton"))
          ->click();
    }
    QCOMPARE(dialog.valuesTable()->rowCount(), 5);
    for (int index = 0; index < 6; ++index) {
      dialog.findChild<QPushButton*>(
                QStringLiteral("inverseTargetDeleteValueButton"))
          ->click();
    }
    QCOMPARE(dialog.valuesTable()->rowCount(), 1);
    QVERIFY(dialog.collectDefinition().isOk());
  }

  void mixedTargetDialogKeepsGridReadOnly() {
    xfoil::InverseTargetDistribution target;
    target.points = {InverseTargetPoint{0.0, -1.0},
                     InverseTargetPoint{0.5, 1.0},
                     InverseTargetPoint{1.0, -0.5}};
    InverseMixedTargetDialog dialog(target);
    QCOMPARE(dialog.table()->rowCount(), 3);
    QCOMPARE(dialog.table()->columnCount(), 2);
    QVERIFY(!(dialog.table()->item(0, 0)->flags() &
              Qt::ItemIsEditable));
    QVERIFY(dialog.table()->item(0, 1)->flags() &
            Qt::ItemIsEditable);
    QVERIFY(dialog.findChild<QPushButton*>(
                QStringLiteral("inverseTargetAddRowButton")) ==
            nullptr);
    QVERIFY(dialog.findChild<QPushButton*>(
                QStringLiteral("inverseTargetSortButton")) ==
            nullptr);
    const auto parsed = dialog.collectTarget();
    QVERIFY(parsed.isOk());
    QCOMPARE(parsed.value().points.size(), std::size_t{3});
    QCOMPARE(parsed.value().points[0].normalizedArcLength, 0.0);
    QCOMPARE(parsed.value().points[2].normalizedArcLength, 1.0);

    dialog.table()->item(1, 1)->setText(QStringLiteral("bad"));
    QVERIFY(dialog.collectTarget().isErr());
  }

  void mixedTargetDialogShowsOnlySelectedSegment() {
    xfoil::InverseTargetDistribution target;
    target.points = {InverseTargetPoint{0.0, -1.0},
                     InverseTargetPoint{0.3, -0.5},
                     InverseTargetPoint{0.6, 0.8},
                     InverseTargetPoint{1.0, -0.2}};
    InverseMixedTargetDialog dialog(target, InverseTargetSegment{1, 2});
    QCOMPARE(dialog.table()->rowCount(), 2);
    QCOMPARE(dialog.table()->item(0, 0)->text(),
             QLocale().toString(0.3, 'g', 12));
    QCOMPARE(dialog.table()->item(1, 0)->text(),
             QLocale().toString(0.6, 'g', 12));
    dialog.table()->item(0, 1)->setText(QStringLiteral("0.25"));
    const auto edited = dialog.collectTarget();
    QVERIFY(edited.isOk());
    QCOMPARE(edited.value().points.size(), std::size_t{4});
    QCOMPARE(edited.value().points[0].incompressibleVelocityRatio, -1.0);
    QCOMPARE(edited.value().points[1].incompressibleVelocityRatio, 0.25);
    QCOMPARE(edited.value().points[3].incompressibleVelocityRatio, -0.2);
    QCOMPARE(edited.value().points[1].normalizedArcLength, 0.3);
    QCOMPARE(edited.value().points[2].normalizedArcLength, 0.6);
  }

  void mixedTargetDialogApplyCallbackKeepsGrid() {
    xfoil::InverseTargetDistribution target;
    target.points = {InverseTargetPoint{0.0, -1.0},
                     InverseTargetPoint{1.0, 1.0}};
    InverseMixedTargetDialog dialog(target);
    bool applied = false;
    std::size_t pointCount = 0;
    double firstX = -1.0;
    double lastX = -1.0;
    dialog.setApplyCallback(
        [&applied, &pointCount, &firstX,
         &lastX](const xfoil::InverseTargetDistribution& value) {
          applied = true;
          pointCount = value.points.size();
          firstX = value.points.front().normalizedArcLength;
          lastX = value.points.back().normalizedArcLength;
          return xfoil::Result<void>::ok();
        });
    dialog.applyButton()->click();
    QVERIFY(applied);
    QCOMPARE(pointCount, std::size_t{2});
    QCOMPARE(firstX, 0.0);
    QCOMPARE(lastX, 1.0);
    QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
  }

  void perturbDialogValidatesNumbers() {
    InversePerturbDialog dialog;
    const InversePerturbRequest request{2, 0.25, -0.5};
    dialog.setRequest(request);
    const auto parsed = dialog.request();
    QVERIFY(parsed.isOk());
    QCOMPARE(parsed.value().modeIndex, std::size_t{2});
    QCOMPARE(parsed.value().realIncrement, 0.25);
    QCOMPARE(parsed.value().imaginaryIncrement, -0.5);

    dialog.realEdit()->setText(QStringLiteral("invalid"));
    QVERIFY(dialog.request().isErr());
  }

  void segmentDialogValidatesInclusiveBounds() {
    InverseSegmentDialog dialog(10);
    dialog.setSegment(InverseTargetSegment{2, 5});
    const auto parsed = dialog.segment();
    QVERIFY(parsed.isOk());
    QCOMPARE(parsed.value().firstIndex, std::size_t{2});
    QCOMPARE(parsed.value().lastIndex, std::size_t{5});

    dialog.setSegment(InverseTargetSegment{5, 2});
    QVERIFY(dialog.segment().isErr());
    dialog.setSegment(InverseTargetSegment{3, 3});
    QVERIFY(dialog.segment().isErr());
    dialog.setSegment(InverseTargetSegment{0, 9});
    QVERIFY(dialog.segment().isOk());
  }

  void spectrumDialogIsReadOnlyWithCanonicalColumns() {
    std::vector<FullInverseCoefficientRow> rows;
    rows.push_back(FullInverseCoefficientRow{0, 1.0, 2.0, 3.0, 4.0});
    rows.push_back(FullInverseCoefficientRow{1, 5.0, 6.0, 7.0, 8.0});
    InverseSpectrumDialog dialog(rows);
    QCOMPARE(dialog.table()->rowCount(), 2);
    QCOMPARE(dialog.table()->columnCount(), 5);
    QCOMPARE(dialog.table()->horizontalHeaderItem(0)->text(),
             QStringLiteral("Mode"));
    QCOMPARE(dialog.table()->horizontalHeaderItem(4)->text(),
             QStringLiteral("PIQ imaginary"));
    QCOMPARE(dialog.table()->editTriggers(),
             QAbstractItemView::NoEditTriggers);
    QCOMPARE(dialog.table()->item(1, 0)->text(), QStringLiteral("1"));
  }
};

int runInverseDesignDialogsTests(int argc, char** argv) {
  InverseDesignDialogsTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "InverseDesignDialogsTests.moc"

// End: tests/gui/InverseDesignDialogsTests.cpp
