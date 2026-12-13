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

// File: tests/gui/CamberValuesDialogTests.cpp
// Read-only value-viewer contract: columns, immutable cells, locale text,
// empty state and the draft/workspace mode label.

#include <optional>
#include <string>
#include <vector>

#include <QAbstractItemView>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QtTest/QTest>

#include "CamberValuesDialog.h"

using xfoil::AddedCamberPoint;
using xfoil::AddedLoadingPoint;
using xfoil::AddedLoadingSummary;
using xfoil::gui::CamberValuesDialog;

namespace {

void expectReadOnly(const QTableWidget* table) {
  QCOMPARE(table->editTriggers(), QAbstractItemView::NoEditTriggers);
  for (int row = 0; row < table->rowCount(); ++row) {
    for (int column = 0; column < table->columnCount(); ++column) {
      const QTableWidgetItem* item = table->item(row, column);
      QVERIFY(item != nullptr);
      QVERIFY((item->flags() & Qt::ItemIsEditable) == 0);
    }
  }
}

}  // namespace

class CamberValuesDialogTests : public QObject {
  Q_OBJECT

 private slots:
  void addedCamberColumnsAndReadOnly() {
    CamberValuesDialog dialog(CamberValuesDialog::Kind::addedCamber);
    QCOMPARE(dialog.table()->columnCount(), 2);
    QCOMPARE(dialog.table()->horizontalHeaderItem(0)->text(),
             QStringLiteral("x/c"));
    QCOMPARE(dialog.table()->horizontalHeaderItem(1)->text(),
             QStringLiteral("Added camber y/c"));

    const std::vector<AddedCamberPoint> points = {
        {0.0, 0.0}, {0.5, 0.02}, {1.0, 0.0}};
    dialog.setAddedCamberValues(points, false);
    QCOMPARE(dialog.table()->rowCount(), 3);
    QCOMPARE(dialog.statusLabel()->text(),
             QStringLiteral("Current workspace values"));
    QCOMPARE(QLocale().toDouble(dialog.table()->item(1, 0)->text()), 0.5);
    QCOMPARE(QLocale().toDouble(dialog.table()->item(1, 1)->text()), 0.02);
    expectReadOnly(dialog.table());
    QVERIFY(dialog.summaryLabel()->isHidden());
  }

  void loadingColumnsSummaryAndDraftLabel() {
    CamberValuesDialog dialog(CamberValuesDialog::Kind::addedLoading);
    QCOMPARE(dialog.table()->horizontalHeaderItem(1)->text(),
             QStringLiteral("\u0394Cp"));
    const std::vector<AddedLoadingPoint> points = {
        {0.0, 0.0}, {0.5, 0.8}, {1.0, 0.1}};
    AddedLoadingSummary summary;
    summary.deltaLiftCoefficient = 0.123;
    summary.deltaMomentCoefficient = -0.045;
    dialog.setLoadingValues(points, summary, true);
    QCOMPARE(dialog.table()->rowCount(), 3);
    QCOMPARE(dialog.statusLabel()->text(),
             QStringLiteral("Draft values \u2014 not yet applied"));
    QVERIFY(!dialog.summaryLabel()->isHidden());
    QVERIFY(dialog.summaryLabel()->text().contains(QStringLiteral("CL")));
    QVERIFY(dialog.summaryLabel()->text().contains(QStringLiteral("CM")));
    expectReadOnly(dialog.table());
  }

  void emptyStateIsNeutral() {
    CamberValuesDialog dialog(CamberValuesDialog::Kind::addedCamber);
    dialog.setAddedCamberValues({}, false);
    QCOMPARE(dialog.table()->rowCount(), 0);
    QCOMPARE(dialog.statusLabel()->text(),
             QStringLiteral("No values available"));
    QVERIFY(dialog.summaryLabel()->isHidden());
  }

  void repeatedOpeningRemainsStable() {
    CamberValuesDialog dialog(CamberValuesDialog::Kind::addedLoading);
    const std::vector<AddedLoadingPoint> first = {{0.0, 0.0}, {1.0, 0.2}};
    const std::vector<AddedLoadingPoint> second = {
        {0.0, 0.0}, {0.5, 0.4}, {1.0, 0.1}};
    dialog.setLoadingValues(first, std::nullopt, false);
    QCOMPARE(dialog.table()->rowCount(), 2);
    dialog.setLoadingValues(second, std::nullopt, false);
    QCOMPARE(dialog.table()->rowCount(), 3);
    QCOMPARE(QLocale().toDouble(dialog.table()->item(1, 1)->text()), 0.4);
  }
};

int runCamberValuesDialogTests(int argc, char** argv) {
  CamberValuesDialogTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "CamberValuesDialogTests.moc"
