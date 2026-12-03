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

// File: tests/gui/CamberDraftDialogTests.cpp
// Local table draft contracts for Added Camber and Added Loading.

#include <cmath>
#include <optional>
#include <utility>
#include <vector>

#include <QApplication>
#include <QGuiApplication>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableWidget>
#include <QtTest/QTest>

#include "CamberDraftDialog.h"

namespace {

using xfoil::gui::CamberDraftDialog;
using xfoil::gui::CamberDraftPoint;

QString number(double value) {
  return QLocale().toString(value, 'g', 12);
}

void setCell(QTableWidget* table, int row, int column,
             const QString& text) {
  table->item(row, column)->setText(text);
}

QString labelText(const CamberDraftDialog& dialog, const char* name) {
  QLabel* label =
      dialog.findChild<QLabel*>(QString::fromLatin1(name));
  Q_ASSERT(label != nullptr);
  return label->text();
}

}  // namespace

class CamberDraftDialogTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void camberDialogContractAddDeleteSortAndApply() {
    CamberDraftDialog dialog(CamberDraftDialog::Kind::addedCamber);
    QCOMPARE(dialog.objectName(), QStringLiteral("camberDraftDialog"));
    QVERIFY(dialog.isModal());
    QCOMPARE(dialog.table()->columnCount(), 2);
    QCOMPARE(dialog.table()->horizontalHeaderItem(0)->text(),
             QStringLiteral("x/c"));
    QCOMPARE(dialog.table()->horizontalHeaderItem(1)->text(),
             QStringLiteral("Added camber y/c"));

    dialog.setInitialPoints(
        {CamberDraftPoint{0.5, 0.02}, CamberDraftPoint{0.2, 0.01}});
    QCOMPARE(dialog.table()->rowCount(), 2);
    QVERIFY(dialog.applyButton()->isEnabled());
    auto points = dialog.validatedPoints();
    QVERIFY(points.has_value());
    QCOMPARE(points->at(0).x, 0.5);
    QCOMPARE(points->at(1).x, 0.2);

    dialog.sortButton()->click();
    points = dialog.validatedPoints();
    QVERIFY(points.has_value());
    QCOMPARE(points->at(0).x, 0.2);
    QCOMPARE(points->at(0).y, 0.01);
    QCOMPARE(points->at(1).x, 0.5);
    QCOMPARE(points->at(1).y, 0.02);

    dialog.addButton()->click();
    QCOMPARE(dialog.table()->rowCount(), 3);
    QVERIFY(!dialog.applyButton()->isEnabled());
    dialog.table()->setCurrentCell(2, 0);
    dialog.deleteButton()->click();
    QCOMPARE(dialog.table()->rowCount(), 2);

    setCell(dialog.table(), 0, 0, number(0.25));
    setCell(dialog.table(), 0, 1, number(0.015));
    points = dialog.validatedPoints();
    QVERIFY(points.has_value());
    QCOMPARE(points->at(0).x, 0.25);
    QCOMPARE(points->at(0).y, 0.015);

    std::vector<CamberDraftPoint> applied;
    dialog.setApplyHandler(
        [&applied](const std::vector<CamberDraftPoint>& values) {
          applied = values;
        });
    dialog.applyButton()->click();
    QCOMPARE(applied.size(), std::size_t{2});
    QCOMPARE(applied[0].x, 0.25);

    dialog.setApplying(true);
    QVERIFY(!dialog.applyButton()->isEnabled());
    QVERIFY(!dialog.cancelButton()->isEnabled());
    dialog.setApplying(false);
    dialog.setApplyError(QStringLiteral("worker rejected"));
    QCOMPARE(labelText(dialog, "draftValidationLabel"),
             QStringLiteral("worker rejected"));
    QVERIFY(!dialog.applyButton()->isEnabled());
    dialog.clearApplyError();
    QVERIFY(dialog.applyButton()->isEnabled());
  }

  void camberDialogInvalidCellAndCancelAreLocal() {
    CamberDraftDialog dialog(CamberDraftDialog::Kind::addedCamber);
    dialog.setInitialPoints(
        {CamberDraftPoint{0.0, 0.0}, CamberDraftPoint{1.0, 0.0}});
    QVERIFY(dialog.applyButton()->isEnabled());
    setCell(dialog.table(), 1, 0, QStringLiteral("not-a-number"));
    QVERIFY(!dialog.applyButton()->isEnabled());
    QVERIFY(!dialog.validatedPoints().has_value());
    QVERIFY(!labelText(dialog, "draftValidationLabel").isEmpty());
    setCell(dialog.table(), 1, 0, QStringLiteral("1.2"));
    QVERIFY(!dialog.applyButton()->isEnabled());
    setCell(dialog.table(), 1, 0, QStringLiteral("1.0"));
    QVERIFY(dialog.applyButton()->isEnabled());

    QSignalSpy rejected(&dialog, &QDialog::rejected);
    dialog.reject();
    QCOMPARE(rejected.count(), 1);
  }

  void camberDialogCapacityAndDuplicatesFollowWorkspaceRules() {
    CamberDraftDialog dialog(CamberDraftDialog::Kind::addedCamber);
    std::vector<CamberDraftPoint> tooMany(4809, {0.5, 0.0});
    tooMany[0] = {0.0, 0.0};
    tooMany[1] = {1.0, 0.0};
    dialog.setInitialPoints(tooMany);
    QVERIFY(!dialog.applyButton()->isEnabled());
    QVERIFY(labelText(dialog, "draftValidationLabel")
                .contains(QStringLiteral("capacity")));

    dialog.setInitialPoints(
        {CamberDraftPoint{0.5, 0.01}, CamberDraftPoint{0.5, 0.02},
         CamberDraftPoint{0.5, 0.03}});
    QVERIFY(!dialog.applyButton()->isEnabled());
    QVERIFY(labelText(dialog, "draftValidationLabel")
                .contains(QStringLiteral("distinct")));
    QVERIFY(dialog.validatedPoints().has_value() == false);
  }

  void loadingDialogRequiresExplicitUniqueEndpoints() {
    CamberDraftDialog dialog(CamberDraftDialog::Kind::addedLoading);
    QCOMPARE(dialog.objectName(), QStringLiteral("loadingDraftDialog"));
    QCOMPARE(dialog.table()->horizontalHeaderItem(1)->text(),
             QStringLiteral("\u0394Cp"));
    QVERIFY(labelText(dialog, "loadingFormulaLabel")
                .contains(QStringLiteral("Cp lower")));

    dialog.setInitialPoints(
        {CamberDraftPoint{0.0, 0.0}, CamberDraftPoint{1.0, 0.0}});
    QVERIFY(dialog.applyButton()->isEnabled());
    QCOMPARE(dialog.validatedPoints()->size(), std::size_t{2});

    setCell(dialog.table(), 1, 0, number(0.9));
    QVERIFY(!dialog.applyButton()->isEnabled());
    dialog.setInitialPoints(
        {CamberDraftPoint{0.0, 0.0}, CamberDraftPoint{1.0, 0.0}});
    dialog.addButton()->click();
    setCell(dialog.table(), 2, 0, number(0.0));
    setCell(dialog.table(), 2, 1, number(0.0));
    QVERIFY(!dialog.applyButton()->isEnabled());
    QVERIFY(labelText(dialog, "draftValidationLabel")
                .contains(QStringLiteral("exactly one")));
  }

  void loadingDialogDistinguishesInteriorDuplicatesAndKeepsSign() {
    CamberDraftDialog dialog(CamberDraftDialog::Kind::addedLoading);
    dialog.setInitialPoints(
        {CamberDraftPoint{0.0, 0.0}, CamberDraftPoint{0.5, -0.8},
         CamberDraftPoint{0.5, -0.7}, CamberDraftPoint{1.0, -0.2}});
    QVERIFY(dialog.applyButton()->isEnabled());
    const auto points = dialog.validatedPoints();
    QVERIFY(points.has_value());
    QCOMPARE(points->at(1).y, -0.8);

    dialog.addButton()->click();
    setCell(dialog.table(), 4, 0, number(0.5));
    setCell(dialog.table(), 4, 1, number(-0.6));
    QVERIFY(!dialog.applyButton()->isEnabled());
    QVERIFY(labelText(dialog, "draftValidationLabel")
                .contains(QStringLiteral("two identical")));

    setCell(dialog.table(), 4, 0, number(0.500001));
    QVERIFY(dialog.applyButton()->isEnabled());
    QVERIFY(dialog.validatedPoints().has_value());
  }
};

int runCamberDraftDialogTests(int argc, char** argv) {
  CamberDraftDialogTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "CamberDraftDialogTests.moc"

// End: tests/gui/CamberDraftDialogTests.cpp
