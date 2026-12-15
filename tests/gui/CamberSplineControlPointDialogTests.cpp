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

// File: tests/gui/CamberSplineControlPointDialogTests.cpp
// CDES-SPL-2 numeric control-point dialog contracts.

#include <cmath>
#include <cstddef>
#include <vector>

#include <QApplication>
#include <QGuiApplication>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QtTest/QTest>

#include "CamberSplineControlPointDialog.h"
#include "xfoil/CamberDesignWorkspace.h"

namespace {

using xfoil::AddedCamberPoint;
using xfoil::AddedLoadingPoint;
using xfoil::gui::CamberSplineControlPointDialog;

std::vector<AddedCamberPoint> normalPoints() {
  return {{0.0, 0.0}, {0.5, 0.01}, {1.0, 0.0}};
}

double parseText(const QString& text, bool& ok) {
  double value = QLocale().toDouble(text, &ok);
  if (!ok) {
    value = QLocale::c().toDouble(text, &ok);
  }
  return value;
}

}  // namespace

class CamberSplineControlPointDialogTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void showsAbsolutePointsAndLocksSlopeBreakRows() {
    CamberSplineControlPointDialog dialog(
        {{0.0, 0.0}, {0.4, 0.01}, {0.4, 0.02}, {1.0, 0.0}},
        {false, true, true, false});
    QCOMPARE(dialog.objectName(),
             QStringLiteral("camberSplineControlPointDialog"));
    QTableWidget* table = dialog.table();
    QVERIFY(table != nullptr);
    QCOMPARE(table->rowCount(), 4);
    QCOMPARE(table->horizontalHeaderItem(0)->text(),
             QStringLiteral("x/c"));
    QCOMPARE(table->horizontalHeaderItem(1)->text(),
             QStringLiteral("Added camber y/c"));
    QCOMPARE(table->item(1, 2)->text(), QStringLiteral("Slope break"));
    QCOMPARE(table->item(2, 2)->text(), QStringLiteral("Slope break"));
    QCOMPARE(table->item(0, 2)->text(), QStringLiteral("User"));
    QVERIFY(!(table->item(1, 0)->flags() & Qt::ItemIsEditable));
    QVERIFY(!(table->item(2, 0)->flags() & Qt::ItemIsEditable));
    QVERIFY(table->item(1, 1)->flags() & Qt::ItemIsEditable);
    QVERIFY(table->item(2, 1)->flags() & Qt::ItemIsEditable);
    QVERIFY(table->item(0, 0)->flags() & Qt::ItemIsEditable);
  }

  void addDeleteAndSortFollowDraftRules() {
    CamberSplineControlPointDialog dialog(normalPoints(), {false, false,
                                                           false});
    QTableWidget* table = dialog.table();
    QCOMPARE(table->rowCount(), 3);
    dialog.addButton()->click();
    QCOMPARE(table->rowCount(), 4);
    table->setCurrentCell(2, 0);
    dialog.deleteButton()->click();
    QCOMPARE(table->rowCount(), 3);

    table->item(0, 0)->setText(QStringLiteral("0.9"));
    table->item(1, 0)->setText(QStringLiteral("0.1"));
    table->item(2, 0)->setText(QStringLiteral("0.5"));
    dialog.sortButton()->click();
    double previous = -1.0;
    for (int row = 0; row < table->rowCount(); ++row) {
      bool ok = false;
      const double x = parseText(table->item(row, 0)->text(), ok);
      QVERIFY(ok);
      QVERIFY(x >= previous);
      previous = x;
    }

    table->setCurrentCell(0, 0);
    dialog.deleteButton()->click();
    QCOMPARE(table->rowCount(), 2);
    table->setCurrentCell(0, 0);
    dialog.deleteButton()->click();
    QCOMPARE(table->rowCount(), 2);
    QVERIFY(!dialog.errorLabel()->text().isEmpty());
  }

  void lockedRowsCannotBeDeleted() {
    CamberSplineControlPointDialog dialog(
        {{0.0, 0.0}, {0.4, 0.01}, {0.4, 0.02}, {1.0, 0.0}},
        {false, true, true, false});
    dialog.table()->setCurrentCell(1, 0);
    dialog.deleteButton()->click();
    QCOMPARE(dialog.table()->rowCount(), 4);
    QVERIFY(!dialog.errorLabel()->text().isEmpty());
  }

  void applyHandlerReceivesAbsolutePoints() {
    CamberSplineControlPointDialog dialog(normalPoints(), {false, false,
                                                           false});
    std::vector<AddedCamberPoint> received;
    dialog.setApplyHandler(
        [&received](const std::vector<AddedCamberPoint>& points,
                    QString&) {
          received = points;
          return true;
        });
    dialog.applyButton()->click();
    QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
    QCOMPARE(received.size(), std::size_t{3});
    QCOMPARE(received[1].x, 0.5);
    QCOMPARE(received[1].y, 0.01);
  }

  void failedHandlerKeepsDialogOpen() {
    CamberSplineControlPointDialog dialog(normalPoints(), {false, false,
                                                           false});
    dialog.setApplyHandler(
        [](const std::vector<AddedCamberPoint>&, QString& error) {
          error = QStringLiteral("rejected by draft");
          return false;
        });
    dialog.applyButton()->click();
    QCOMPARE(dialog.result(), 0);
    QCOMPARE(dialog.errorLabel()->text(),
             QStringLiteral("rejected by draft"));
  }

  void loadingRowsLockEndpointsAndSlopeBreaks() {
    CamberSplineControlPointDialog dialog(
        std::vector<AddedLoadingPoint>{
            {0.0, 0.0}, {0.4, 0.1}, {0.4, 0.2}, {1.0, 0.0}},
        {false, true, true, false},
        CamberSplineControlPointDialog::Kind::addedLoading);
    QCOMPARE(dialog.kind(),
             CamberSplineControlPointDialog::Kind::addedLoading);
    QTableWidget* table = dialog.table();
    QCOMPARE(table->horizontalHeaderItem(1)->text(),
             QStringLiteral("\u0394Cp"));
    QCOMPARE(table->item(0, 2)->text(), QStringLiteral("LE/TE"));
    QCOMPARE(table->item(3, 2)->text(), QStringLiteral("LE/TE"));
    QCOMPARE(table->item(1, 2)->text(), QStringLiteral("Slope break"));
    QVERIFY(!(table->item(0, 0)->flags() & Qt::ItemIsEditable));
    QVERIFY(!(table->item(3, 0)->flags() & Qt::ItemIsEditable));
    QVERIFY(table->item(0, 1)->flags() & Qt::ItemIsEditable);
    QVERIFY(table->item(3, 1)->flags() & Qt::ItemIsEditable);
    QVERIFY(!(table->item(1, 0)->flags() & Qt::ItemIsEditable));

    table->setCurrentCell(0, 0);
    dialog.deleteButton()->click();
    QCOMPARE(table->rowCount(), 4);
    QVERIFY(dialog.errorLabel()->text().contains(
        QStringLiteral("LE/TE")));
    table->setCurrentCell(1, 0);
    dialog.deleteButton()->click();
    QCOMPARE(table->rowCount(), 4);
  }

  void loadingApplyUsesLoadingHandler() {
    CamberSplineControlPointDialog dialog(
        std::vector<AddedLoadingPoint>{
            {0.0, 0.0}, {0.5, 0.8}, {1.0, 0.0}},
        {false, false, false},
        CamberSplineControlPointDialog::Kind::addedLoading);
    std::vector<AddedLoadingPoint> received;
    dialog.setLoadingApplyHandler(
        [&received](const std::vector<AddedLoadingPoint>& points,
                    QString&) {
          received = points;
          return true;
        });
    dialog.applyButton()->click();
    QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
    QCOMPARE(received.size(), std::size_t{3});
    QCOMPARE(received[1].x, 0.5);
    QCOMPARE(received[1].deltaCp, 0.8);
  }

  void loadingRejectsMissingEndpointsAndCloseSpacing() {
    CamberSplineControlPointDialog dialog(
        std::vector<AddedLoadingPoint>{
            {0.0, 0.0}, {0.5, 0.8}, {1.0, 0.0}},
        {false, false, false},
        CamberSplineControlPointDialog::Kind::addedLoading);
    bool called = false;
    dialog.setLoadingApplyHandler(
        [&called](const std::vector<AddedLoadingPoint>&, QString&) {
          called = true;
          return true;
        });
    dialog.table()->item(1, 0)->setText(QStringLiteral("0"));
    dialog.applyButton()->click();
    QVERIFY(!called);
    QVERIFY(dialog.errorLabel()->text().contains(
        QStringLiteral("exactly one")));

    dialog.table()->item(1, 0)->setText(QStringLiteral("0.000001"));
    dialog.applyButton()->click();
    QVERIFY(!called);
    QVERIFY(dialog.errorLabel()->text().contains(
        QStringLiteral("spacing")));
  }

  void unsortedRowsAreRejectedBeforeHandler() {
    CamberSplineControlPointDialog dialog(normalPoints(), {false, false,
                                                           false});
    bool called = false;
    dialog.setApplyHandler(
        [&called](const std::vector<AddedCamberPoint>&, QString&) {
          called = true;
          return true;
        });
    dialog.table()->item(0, 0)->setText(QStringLiteral("0.9"));
    dialog.table()->item(1, 0)->setText(QStringLiteral("0.1"));
    dialog.applyButton()->click();
    QVERIFY(!called);
    QVERIFY(dialog.errorLabel()->text().contains(
        QStringLiteral("Sort rows")));
  }
};

int runCamberSplineControlPointDialogTests(int argc, char** argv) {
  CamberSplineControlPointDialogTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "CamberSplineControlPointDialogTests.moc"

// End: tests/gui/CamberSplineControlPointDialogTests.cpp
