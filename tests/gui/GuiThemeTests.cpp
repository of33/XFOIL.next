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

// File: tests/gui/GuiThemeTests.cpp
// Windows-only surface, tab and button theme contract. Linux must keep the
// original palette and must not receive the Windows application stylesheet.

#include <QApplication>
#include <QColor>
#include <QFrame>
#include <QGroupBox>
#include <QGuiApplication>
#include <QPalette>
#include <QWidget>
#include <QtTest/QTest>

#include "GuiTheme.h"
#include "xfoil/gui/XFoilAnalysisWidget.h"
#include "xfoil/gui/XFoilCamberDesignWidget.h"
#include "xfoil/gui/XFoilGeometryDesignWidget.h"
#include "xfoil/gui/XFoilInverseDesignWidget.h"

namespace {

using xfoil::gui::theme::applicationStyleSheet;
using xfoil::gui::theme::border;
using xfoil::gui::theme::frameStyle;
using xfoil::gui::theme::groupBackground;
using xfoil::gui::theme::groupBackgroundColor;
using xfoil::gui::theme::panelBackground;
using xfoil::gui::theme::reportTabsPageRule;
using xfoil::gui::theme::windowsThemeActive;
using xfoil::gui::theme::workspaceBackgroundColor;

void expectPalette(QWidget* widget, const QColor& color) {
  QVERIFY(widget != nullptr);
  QCOMPARE(widget->palette().color(QPalette::Window), color);
}

void expectStyle(QWidget* widget, const QString& color) {
  QVERIFY(widget != nullptr);
  QVERIFY2(widget->styleSheet().contains(color),
           qPrintable(widget->styleSheet()));
}

}  // namespace

class GuiThemeTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void nativeSelectionMatchesPlatform() {
#if defined(Q_OS_WIN)
    QVERIFY(windowsThemeActive());
    QVERIFY(!applicationStyleSheet().isEmpty());
#else
    QVERIFY(!windowsThemeActive());
    QVERIFY(applicationStyleSheet().isEmpty());
#endif
  }

  void explicitLinuxAndWindowsTokens() {
    QCOMPARE(groupBackground(false), QStringLiteral("#fbfbfb"));
    QCOMPARE(panelBackground(false), QStringLiteral("#f4f4f4"));
    QCOMPARE(border(false), QStringLiteral("#b8b8b8"));
    QCOMPARE(workspaceBackgroundColor(false).name(),
             QStringLiteral("#ececec"));

    QCOMPARE(groupBackground(true), QStringLiteral("#e8e8e8"));
    QCOMPARE(panelBackground(true), QStringLiteral("#dedede"));
    QCOMPARE(border(true), QStringLiteral("#a3a3a3"));
    QCOMPARE(workspaceBackgroundColor(true).name(),
             QStringLiteral("#d9d9d9"));

    QVERIFY(applicationStyleSheet(false).isEmpty());
    QVERIFY(reportTabsPageRule(true).isEmpty());
    QVERIFY(reportTabsPageRule(false).contains(
        QStringLiteral("background-color: #ffffff")));
  }

  void windowsStyleSheetCoversTabsAndButtons() {
    const QString style = applicationStyleSheet(true);
    QVERIFY(style.contains(QStringLiteral("QTabBar::tab")));
    QVERIFY(style.contains(QStringLiteral("QTabBar::tab:selected")));
    QVERIFY(style.contains(QStringLiteral("#cccccc")));
    QVERIFY(style.contains(QStringLiteral("#ededed")));
    QVERIFY(style.contains(QStringLiteral("#d9d9d9")));
    QVERIFY(style.contains(QStringLiteral("QPushButton")));
    QVERIFY(style.contains(QStringLiteral("QPushButton:hover")));
    QVERIFY(style.contains(QStringLiteral("QPushButton:pressed")));
    QVERIFY(style.contains(QStringLiteral("QPushButton:disabled")));
    QVERIFY(style.contains(QStringLiteral("#ffffff")));
    QVERIFY(style.contains(QStringLiteral("#e6e6e6")));
    QCOMPARE(applicationStyleSheet(true), style);
  }

  void workflowsUseThemeSurfaceTokens() {
    xfoil::gui::XFoilCamberDesignWidget camber;
    expectPalette(
        camber.findChild<QWidget*>(QStringLiteral("workspacePanel")),
        workspaceBackgroundColor());
    expectStyle(
        camber.findChild<QWidget*>(QStringLiteral("camberHeader")),
        panelBackground());
    expectStyle(
        camber.findChild<QWidget*>(
            QStringLiteral("camberOperationsPanel")),
        panelBackground());
    expectPalette(
        camber.findChild<QWidget*>(QStringLiteral("addedCamberGroup")),
        groupBackgroundColor());

    xfoil::gui::XFoilGeometryDesignWidget geometry;
    expectPalette(
        geometry.findChild<QWidget*>(QStringLiteral("workspacePanel")),
        workspaceBackgroundColor());
    expectStyle(
        geometry.findChild<QWidget*>(
            QStringLiteral("geometryOperationsPanel")),
        panelBackground());
    expectStyle(
        geometry.findChild<QWidget*>(QStringLiteral("reportPanel")),
        panelBackground());
    expectPalette(
        geometry.findChild<QWidget*>(QStringLiteral("operationFrame")),
        groupBackgroundColor());

    xfoil::gui::XFoilAnalysisWidget analysis;
    expectPalette(
        analysis.findChild<QWidget*>(
            QStringLiteral("definitionsFrame")),
        workspaceBackgroundColor());
    expectStyle(
        analysis.findChild<QWidget*>(
            QStringLiteral("analysisWorkspaceHeader")),
        panelBackground());
    expectStyle(
        analysis.findChild<QWidget*>(
            QStringLiteral("analysisTransferHost")),
        panelBackground());
    expectPalette(
        analysis.findChild<QWidget*>(QStringLiteral("geometryGroup")),
        groupBackgroundColor());

    xfoil::gui::XFoilInverseDesignWidget inverse;
    expectStyle(
        inverse.findChild<QWidget*>(
            QStringLiteral("fullInverseWorkspaceBar")),
        panelBackground());
    expectStyle(
        inverse.findChild<QWidget*>(
            QStringLiteral("fullInverseTransferHost")),
        panelBackground());
    expectStyle(
        inverse.findChild<QWidget*>(
            QStringLiteral("fullInverseGeometryPanel")),
        panelBackground());
    expectStyle(
        inverse.findChild<QWidget*>(
            QStringLiteral("mixedInverseWorkspaceBar")),
        panelBackground());
  }

  void frameStyleUsesTheSameSurfaceTokens() {
    const QString style =
        frameStyle(QStringLiteral("probe"), true);
    QVERIFY(style.contains(QStringLiteral("QFrame#probe")));
    QVERIFY(style.contains(panelBackground(true)));
    QVERIFY(style.contains(border(true)));
  }
};

int runGuiThemeTests(int argc, char** argv) {
  GuiThemeTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "GuiThemeTests.moc"

// End: tests/gui/GuiThemeTests.cpp
