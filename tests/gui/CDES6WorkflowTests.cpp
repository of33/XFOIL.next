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

// File: tests/gui/CDES6WorkflowTests.cpp
// CDES-6 host integration: selected Analysis point, three workflow tabs,
// four geometry transfers, clean checkpoints and Analysis-Cp loading drafts.

#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QGuiApplication>
#include <QLabel>
#include <QLocale>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QSplitter>
#include <QStatusBar>
#include <QStringList>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest/QTest>

#include "app/MainWindow.h"
#include "xfoil/AnalysisData.h"
#include "xfoil/CamberDesignConversion.h"
#include "xfoil/gui/XFoilAnalysisWidget.h"
#include "xfoil/gui/XFoilCamberDesignWidget.h"
#include "xfoil/gui/XFoilGeometryDesignWidget.h"
#include "xfoil/geometry/AirfoilGeometry.h"

namespace {

using xfoil::AnalysisConfig;
using xfoil::AlphaSequence;
using xfoil::AlphaTarget;
using xfoil::ConvergenceStatus;
using xfoil::Degrees;
using xfoil::DetailedSequenceResult;
using xfoil::LiftSequence;
using xfoil::OperatingPointData;
using xfoil::PanelingOptions;
using xfoil::SurfaceDistribution;
using xfoil::gui::XFoilAnalysisWidget;
using xfoil::gui::XFoilCamberDesignWidget;
using xfoil::gui::XFoilGeometryDesignWidget;
using xfoil::gui::app::MainWindow;
using xfoil::geometry::AirfoilGeometry;

QTabWidget* tabsOf(MainWindow& window) {
  return qobject_cast<QTabWidget*>(window.centralWidget());
}

XFoilAnalysisWidget* analysisOf(MainWindow& window) {
  QTabWidget* tabs = tabsOf(window);
  return tabs == nullptr ? nullptr
                         : qobject_cast<XFoilAnalysisWidget*>(tabs->widget(0));
}

XFoilGeometryDesignWidget* geometryOf(MainWindow& window) {
  QTabWidget* tabs = tabsOf(window);
  return tabs == nullptr
             ? nullptr
             : qobject_cast<XFoilGeometryDesignWidget*>(tabs->widget(1));
}

XFoilCamberDesignWidget* camberOf(MainWindow& window) {
  QTabWidget* tabs = tabsOf(window);
  return tabs == nullptr
             ? nullptr
             : qobject_cast<XFoilCamberDesignWidget*>(tabs->widget(2));
}

QPushButton* button(QWidget& widget, const char* name) {
  QPushButton* result =
      widget.findChild<QPushButton*>(QString::fromLatin1(name));
  Q_ASSERT(result != nullptr);
  return result;
}

AirfoilGeometry ellipse(std::string name, std::size_t count) {
  std::vector<xfoil::Point2D> points;
  points.reserve(count);
  const double pi = std::acos(-1.0);
  for (std::size_t index = 0; index < count; ++index) {
    const double angle =
        2.0 * pi * static_cast<double>(index) /
        static_cast<double>(count);
    points.push_back({0.5 + 0.4 * std::cos(angle),
                      0.06 * std::sin(angle)});
  }
  AirfoilGeometry geometry;
  const auto assigned = geometry.assign(name, points);
  Q_ASSERT(assigned.success());
  (void)assigned;
  return geometry;
}

QString nameOf(const AirfoilGeometry& geometry) {
  return QString::fromStdString(std::string{geometry.name()});
}

void acceptCamberPicker(int index) {
  QTimer::singleShot(0, [index]() {
    QWidget* modal = QApplication::activeModalWidget();
    auto* combo = modal == nullptr
                      ? nullptr
                      : modal->findChild<QComboBox*>(
                            QStringLiteral("camberCpOperatingPointCombo"));
    auto* buttons = modal == nullptr
                        ? nullptr
                        : modal->findChild<QDialogButtonBox*>();
    if (combo != nullptr && index >= 0) {
      combo->setCurrentIndex(index);
    }
    if (buttons != nullptr) {
      if (QPushButton* ok = buttons->button(QDialogButtonBox::Ok)) {
        ok->click();
      }
    }
  });
}

class Harness {
 public:
  MainWindow::Dependencies dependencies() {
    MainWindow::Dependencies value;
    value.settingsFile = settingsFile;
    value.confirm = [this](const QString&, const QString&) {
      return answer();
    };
    value.confirmNamed = [this](const QString&, const QString&,
                                const QString& objectName) {
      confirmNames.append(objectName);
      return answer();
    };
    value.showError = [this](const QString& title,
                             const QString& text) {
      errors.append(title + QStringLiteral(": ") + text);
    };
    value.showInfo = [](const QString&, const QString&) {};
    return value;
  }

  bool answer() {
    if (answers.isEmpty()) {
      return true;
    }
    return answers.takeFirst();
  }

  QString settingsFile;
  QStringList errors;
  QStringList confirmNames;
  QList<bool> answers;
};

void configurePoint(XFoilAnalysisWidget& widget) {
  QVERIFY(widget.setNaca("2412").isOk());
  QVERIFY(widget.generatePanel(PanelingOptions{}).isOk());
  widget.setTarget(AlphaTarget{Degrees{2.0}});
  widget.analyzeAction()->trigger();
  QTRY_VERIFY_WITH_TIMEOUT(!widget.isRunning(), 30000);
  QTRY_VERIFY_WITH_TIMEOUT(widget.currentOperatingPoint().has_value(),
                           30000);
}

void configureAlphaSequence(XFoilAnalysisWidget& widget) {
  QVERIFY(widget.setNaca("0012").isOk());
  QVERIFY(widget.generatePanel(PanelingOptions{}).isOk());
  widget.setSequence(
      AlphaSequence{Degrees{0.0}, Degrees{3.0}, Degrees{1.0}});
  widget.analyzeAction()->trigger();
  QTRY_VERIFY_WITH_TIMEOUT(!widget.isRunning(), 30000);
  QTRY_VERIFY_WITH_TIMEOUT(widget.currentSequence().has_value(), 30000);
}

void configureClSequence(XFoilAnalysisWidget& widget) {
  QVERIFY(widget.setNaca("0012").isOk());
  QVERIFY(widget.generatePanel(PanelingOptions{}).isOk());
  widget.setClSequence(LiftSequence{0.0, 2.0, 1.0});
  widget.analyzeAction()->trigger();
  QTRY_VERIFY_WITH_TIMEOUT(!widget.isRunning(), 30000);
  QTRY_VERIFY_WITH_TIMEOUT(widget.currentSequence().has_value(), 30000);
}

void configureLongRun(XFoilAnalysisWidget& widget) {
  QVERIFY(widget.setNaca("0012").isOk());
  PanelingOptions paneling;
  paneling.panelCount = 80;
  QVERIFY(widget.generatePanel(paneling).isOk());
  widget.setSequence(
      AlphaSequence{Degrees{0.0}, Degrees{40.0}, Degrees{0.1}});
}

void configureUnconvergedViscousSequence(XFoilAnalysisWidget& widget) {
  AnalysisConfig config;
  config.viscous = true;
  config.reynoldsNumber = 1.0e6;
  config.maximumIterations = 100;
  QVERIFY(widget.setConfiguration(config).isOk());
  QVERIFY(widget.setNaca("0012").isOk());
  QVERIFY(widget.generatePanel(PanelingOptions{}).isOk());
  widget.setSequence(
      AlphaSequence{Degrees{0.0}, Degrees{40.0}, Degrees{2.0}});
  widget.analyzeAction()->trigger();
  QTRY_VERIFY_WITH_TIMEOUT(!widget.isRunning(), 60000);
  QTRY_VERIFY_WITH_TIMEOUT(widget.currentSequence().has_value(), 30000);
  auto* operating =
      widget.findChild<QComboBox*>(QStringLiteral("operatingPointCombo"));
  QVERIFY(operating != nullptr);
  QCOMPARE(operating->count(), 20);
  operating->setCurrentIndex(11);
  const std::optional<OperatingPointData> selected =
      widget.selectedOperatingPoint();
  QVERIFY(selected.has_value());
  QVERIFY(selected->convergence == ConvergenceStatus::unconverged);
  QVERIFY(selected->surface.has_value());
}

void waitCamberIdle(XFoilCamberDesignWidget& widget) {
  QTRY_VERIFY_WITH_TIMEOUT(!widget.isBusy(), 10000);
}

}  // namespace

class CDES6WorkflowTests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void selectedOperatingPointTracksSingleAndDetailedSelection() {
    XFoilAnalysisWidget single;
    configurePoint(single);
    const std::optional<OperatingPointData> point =
        single.selectedOperatingPoint();
    QVERIFY(point.has_value());
    QCOMPARE(point->alpha.value, 2.0);
    QVERIFY(point->surface.has_value());

    OperatingPointData copy = *point;
    copy.alpha = Degrees{-9.0};
    copy.surface->cp.front() += 123.0;
    const std::optional<OperatingPointData> still =
        single.selectedOperatingPoint();
    QVERIFY(still.has_value());
    QCOMPARE(still->alpha.value, 2.0);
    QVERIFY(still->surface->cp.front() != copy.surface->cp.front());

    XFoilAnalysisWidget detailed;
    configureAlphaSequence(detailed);
    auto* operating =
        detailed.findChild<QComboBox*>(
            QStringLiteral("operatingPointCombo"));
    QVERIFY(operating != nullptr);
    QCOMPARE(operating->count(), 3);
    operating->setCurrentIndex(1);
    const std::optional<OperatingPointData> middle =
        detailed.selectedOperatingPoint();
    QVERIFY(middle.has_value());
    QCOMPARE(middle->alpha.value, 1.0);
    QVERIFY(middle->surface.has_value());

    configureClSequence(detailed);
    operating =
        detailed.findChild<QComboBox*>(
            QStringLiteral("operatingPointCombo"));
    QVERIFY(operating != nullptr);
    QVERIFY(operating->count() >= 2);
    operating->setCurrentIndex(1);
    QVERIFY(detailed.selectedOperatingPoint().has_value());
  }

  void selectedOperatingPointHonorsDeactivationAndNoSelection() {
    XFoilAnalysisWidget widget;
    QVERIFY(!widget.selectedOperatingPoint().has_value());

    configureAlphaSequence(widget);
    auto* operating =
        widget.findChild<QComboBox*>(
            QStringLiteral("operatingPointCombo"));
    auto* deactivate =
        widget.findChild<QComboBox*>(
            QStringLiteral("deactivatePointCombo"));
    QVERIFY(operating != nullptr);
    QVERIFY(deactivate != nullptr);
    operating->setCurrentIndex(1);
    const std::optional<OperatingPointData> selected =
        widget.selectedOperatingPoint();
    QVERIFY(selected.has_value());
    QCOMPARE(selected->alpha.value, 1.0);
    const qulonglong sourceIndex = operating->currentData().toULongLong();

    const int deactivateIndex =
        deactivate->findData(sourceIndex);
    QVERIFY(deactivateIndex >= 0);
    deactivate->setCurrentIndex(deactivateIndex);
    const std::optional<OperatingPointData> replacement =
        widget.selectedOperatingPoint();
    QVERIFY(replacement.has_value());
    QVERIFY(replacement->alpha.value != selected->alpha.value);

    while (deactivate->count() > 0) {
      deactivate->setCurrentIndex(0);
    }
    QVERIFY(!widget.selectedOperatingPoint().has_value());
  }

  void mainWindowHasThreeContextualWorkflowTabs() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile =
        directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();

    QTabWidget* tabs = tabsOf(window);
    QVERIFY(tabs != nullptr);
    QCOMPARE(tabs->count(), 4);
    QCOMPARE(tabs->tabText(0), QStringLiteral("Analysis"));
    QCOMPARE(tabs->tabText(1), QStringLiteral("Geometry Design"));
    QCOMPARE(tabs->tabText(2), QStringLiteral("Camber Design"));
    QCOMPARE(tabs->tabText(3), QStringLiteral("Inverse Design"));
    QCOMPARE(tabs->currentIndex(), 0);
    QVERIFY(!tabs->tabsClosable());
    QVERIFY(window.findChild<QPushButton*>(
                QStringLiteral("editInGeometryDesignButton"))
                ->isVisible());
    QVERIFY(window.findChild<QPushButton*>(
                QStringLiteral("editInCamberDesignButton"))
                ->isVisible());
    QVERIFY(!window.findChild<QPushButton*>(
                 QStringLiteral("useInAnalysisButton"))
                 ->isVisible());
    QVERIFY(!window.findChild<QPushButton*>(
                 QStringLiteral("useInGeometryDesignButton"))
                 ->isVisible());

    QVERIFY(analysisOf(window)->setNaca("2412").isOk());
    tabs->setCurrentWidget(geometryOf(window));
    QCoreApplication::processEvents();
    QVERIFY(window.findChild<QPushButton*>(
                QStringLiteral("useInAnalysisButton"))
                ->isVisible());
    QVERIFY(window.findChild<QPushButton*>(
                QStringLiteral("editInCamberDesignButton"))
                ->isVisible());
    QVERIFY(!window.findChild<QPushButton*>(
                 QStringLiteral("editInGeometryDesignButton"))
                 ->isVisible());

    tabs->setCurrentWidget(camberOf(window));
    QCoreApplication::processEvents();
    QVERIFY(window.findChild<QPushButton*>(
                QStringLiteral("useInAnalysisButton"))
                ->isVisible());
    QVERIFY(window.findChild<QPushButton*>(
                QStringLiteral("useInGeometryDesignButton"))
                ->isVisible());
    QVERIFY(!window.findChild<QPushButton*>(
                 QStringLiteral("editInCamberDesignButton"))
                 ->isVisible());
    QVERIFY(camberOf(window)->findChild<XFoilAnalysisWidget*>() == nullptr);
    QVERIFY(window.close());
  }

  void analysisToCamberTransferAndDirtyConfirmation() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile =
        directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisOf(window);
    auto* camber = camberOf(window);
    QVERIFY(analysis->setNaca("2412").isOk());
    QVERIFY(camber->setGeometry(ellipse("Old target", 81)).isOk());
    button(*camber, "addedCamberCurrentButton")->click();
    waitCamberIdle(*camber);
    QVERIFY(camber->isDirty());
    QVERIFY(camber->hasStagedAddition());

    auto* edit = window.findChild<QPushButton*>(
        QStringLiteral("editInCamberDesignButton"));
    QVERIFY(edit != nullptr);
    harness.answers = {false};
    QTest::mouseClick(edit, Qt::LeftButton);
    QCOMPARE(harness.confirmNames,
             QStringList{QStringLiteral("replaceCamberDesignDialog")});
    QCOMPARE(tabsOf(window)->currentWidget(), analysis);
    QVERIFY(camber->isDirty());
    QVERIFY(camber->hasStagedAddition());

    harness.answers = {true};
    QTest::mouseClick(edit, Qt::LeftButton);
    QCOMPARE(tabsOf(window)->currentWidget(), camber);
    QVERIFY(camber->hasGeometry());
    QCOMPARE(nameOf(camber->geometry().value()), QStringLiteral("NACA 2412"));
    QVERIFY(!camber->isDirty());
    QVERIFY(!camber->hasStagedAddition());
    QVERIFY(window.statusBar()->currentMessage().contains(
        QStringLiteral("Camber Design")));
    QVERIFY(window.close());
  }

  void geometryDesignToCamberTransferCleansSourceCheckpoint() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile =
        directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisOf(window);
    auto* geometry = geometryOf(window);
    auto* camber = camberOf(window);
    QVERIFY(analysis->setNaca("2412").isOk());
    QVERIFY(geometry->setGeometry(ellipse("GDES source", 81)).isOk());
    QVERIFY(geometry->setName("GDES source edited").isOk());
    QVERIFY(geometry->isDirty());
    tabsOf(window)->setCurrentWidget(geometry);
    QCoreApplication::processEvents();
    auto* edit = window.findChild<QPushButton*>(
        QStringLiteral("editInCamberDesignButton"));
    QTest::mouseClick(edit, Qt::LeftButton);
    QCOMPARE(tabsOf(window)->currentWidget(), camber);
    QCOMPARE(nameOf(camber->geometry().value()),
             QStringLiteral("GDES source edited"));
    QVERIFY(!geometry->isDirty());
    QVERIFY(!camber->isDirty());
    QVERIFY(window.close());
  }

  void camberToAnalysisTransfersOwningGeometryAndPreservesComparisons() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile =
        directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisOf(window);
    auto* camber = camberOf(window);
    configurePoint(*analysis);
    xfoil::PolarData comparison;
    comparison.metadata.name = "Historical polar";
    comparison.points.push_back(xfoil::PolarPoint{});
    QVERIFY(analysis->addComparisonPolar(comparison).isOk());
    QVERIFY(camber->setGeometry(ellipse("Camber source", 81)).isOk());
    button(*camber, "addedCamberCurrentButton")->click();
    waitCamberIdle(*camber);
    QVERIFY(camber->isDirty());
    QVERIFY(camber->hasStagedAddition());
    tabsOf(window)->setCurrentWidget(camber);
    QCoreApplication::processEvents();

    auto* use = window.findChild<QPushButton*>(
        QStringLiteral("useInAnalysisButton"));
    QVERIFY(use != nullptr);
    harness.answers = {false};
    QTest::mouseClick(use, Qt::LeftButton);
    QCOMPARE(harness.confirmNames,
             QStringList{QStringLiteral("replaceAnalysisDialog")});
    QCOMPARE(tabsOf(window)->currentWidget(), camber);
    QVERIFY(camber->isDirty());

    harness.answers = {true};
    QTest::mouseClick(use, Qt::LeftButton);
    QCOMPARE(tabsOf(window)->currentWidget(), analysis);
    QCOMPARE(nameOf(analysis->geometry().value()),
             QStringLiteral("Camber source"));
    QVERIFY(analysis->panelGeometry().has_value());
    QVERIFY(analysis->selectedComparisonPolar().has_value());
    QCOMPARE(analysis->selectedComparisonPolar()->metadata.name,
             std::string{"Historical polar"});
    QVERIFY(!analysis->currentOperatingPoint().has_value());
    QVERIFY(!analysis->isRunning());
    QVERIFY(!camber->isDirty());
    QVERIFY(camber->hasStagedAddition());
    QVERIFY(window.statusBar()->currentMessage().contains(
        QStringLiteral("Camber geometry copied to Analysis")));
    QVERIFY(window.close());
  }

  void camberToAnalysisCapacityIsAtomicAndKeepsDirty() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile =
        directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisOf(window);
    auto* camber = camberOf(window);
    QVERIFY(analysis->setNaca("0012").isOk());
    const std::string before{analysis->geometry()->name()};
    QVERIFY(camber->setGeometry(ellipse("Too large", 597)).isOk());
    button(*camber, "addedCamberCurrentButton")->click();
    waitCamberIdle(*camber);
    QVERIFY(camber->isDirty());
    tabsOf(window)->setCurrentWidget(camber);
    QCoreApplication::processEvents();

    QTest::mouseClick(
        window.findChild<QPushButton*>(
            QStringLiteral("useInAnalysisButton")),
        Qt::LeftButton);
    QVERIFY(!harness.errors.isEmpty());
    QVERIFY(harness.errors.join(QStringLiteral("; ")).contains(
        QStringLiteral("596")));
    QCOMPARE(tabsOf(window)->currentWidget(), camber);
    QCOMPARE(std::string{analysis->geometry()->name()}, before);
    QVERIFY(camber->isDirty());
    QVERIFY(window.close());
  }

  void camberToGeometryDesignCleansOnlyAfterAdoption() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile =
        directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisOf(window);
    auto* geometry = geometryOf(window);
    auto* camber = camberOf(window);
    QVERIFY(analysis->setNaca("2412").isOk());
    QVERIFY(camber->setGeometry(ellipse("Camber to GDES", 81)).isOk());
    button(*camber, "addedCamberCurrentButton")->click();
    waitCamberIdle(*camber);
    QVERIFY(camber->isDirty());
    QVERIFY(camber->hasStagedAddition());
    QVERIFY(geometry->setGeometry(ellipse("Old GDES", 81)).isOk());
    QVERIFY(geometry->setName("Old GDES dirty").isOk());
    QVERIFY(geometry->isDirty());
    tabsOf(window)->setCurrentWidget(camber);
    QCoreApplication::processEvents();

    auto* use = window.findChild<QPushButton*>(
        QStringLiteral("useInGeometryDesignButton"));
    QVERIFY(use != nullptr);
    harness.answers = {false};
    QTest::mouseClick(use, Qt::LeftButton);
    QCOMPARE(harness.confirmNames,
             QStringList{QStringLiteral("replaceGeometryDesignDialog")});
    QCOMPARE(tabsOf(window)->currentWidget(), camber);
    QVERIFY(camber->isDirty());

    harness.answers = {true};
    QTest::mouseClick(use, Qt::LeftButton);
    QCOMPARE(tabsOf(window)->currentWidget(), geometry);
    QCOMPARE(nameOf(geometry->geometry().value()),
             QStringLiteral("Camber to GDES"));
    QVERIFY(!geometry->isDirty());
    QVERIFY(!camber->isDirty());
    QVERIFY(camber->hasStagedAddition());
    QVERIFY(window.statusBar()->currentMessage().contains(
        QStringLiteral("Camber geometry copied to Geometry Design")));
    QVERIFY(window.close());
  }

  void camberCleanCheckpointKeepsSourceWorkingStagingAndPlots() {
    XFoilCamberDesignWidget camber;
    QVERIFY(camber.setGeometry(ellipse("checkpoint", 81)).isOk());
    const AirfoilGeometry before = camber.output().geometry;
    button(camber, "addedCamberCurrentButton")->click();
    waitCamberIdle(camber);
    QVERIFY(camber.isDirty());
    QVERIFY(camber.hasStagedAddition());
    QVERIFY(camber.markTransferredClean().isOk());
    QVERIFY(!camber.isDirty());
    QVERIFY(camber.hasStagedAddition());
    QCOMPARE(nameOf(camber.output().geometry), QStringLiteral("checkpoint"));
    QCOMPARE(nameOf(before), QStringLiteral("checkpoint"));
    QVERIFY(camber.resetToSource().isOk());
    QVERIFY(!camber.hasStagedAddition());
    QVERIFY(!camber.isDirty());
    QCOMPARE(nameOf(camber.output().geometry), QStringLiteral("checkpoint"));
  }

  void cleanTransferCheckpointKeepsResetAvailableWhenWorkingDiffers() {
    XFoilCamberDesignWidget camber;
    QVERIFY(camber.setGeometry(ellipse("camber checkpoint", 81)).isOk());
    auto* operation = camber.findChild<QComboBox*>(
        QStringLiteral("geometryOperationCombo"));
    auto* thickness = camber.findChild<QLineEdit*>(
        QStringLiteral("thicknessFactorEdit"));
    auto* camberFactor = camber.findChild<QLineEdit*>(
        QStringLiteral("camberFactorEdit"));
    QVERIFY(operation != nullptr);
    QVERIFY(thickness != nullptr);
    QVERIFY(camberFactor != nullptr);
    operation->setCurrentIndex(0);
    thickness->setText(QLocale().toString(1.1, 'g', 12));
    camberFactor->setText(QLocale().toString(1.0, 'g', 12));
    button(camber, "geometryApplyButton")->click();
    waitCamberIdle(camber);
    QVERIFY(camber.isDirty());
    QVERIFY(camber.markTransferredClean().isOk());
    QVERIFY(!camber.isDirty());
    QVERIFY(!camber.hasStagedAddition());
    QVERIFY(button(camber, "resetToSourceButton")->isEnabled());

    XFoilGeometryDesignWidget geometry;
    QVERIFY(geometry.setGeometry(ellipse("gdes checkpoint", 81)).isOk());
    QVERIFY(geometry.setName("gdes checkpoint edited").isOk());
    QVERIFY(geometry.isDirty());
    QVERIFY(geometry.markTransferredClean().isOk());
    QVERIFY(!geometry.isDirty());
    QVERIFY(button(geometry, "resetToSourceButton")->isEnabled());
  }

  void analysisCpActionOpensDraftAndAppliesOnlyOnApply() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile =
        directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisOf(window);
    auto* camber = camberOf(window);
    configurePoint(*analysis);
    tabsOf(window)->setCurrentWidget(analysis);
    QCoreApplication::processEvents();
    QTest::mouseClick(
        window.findChild<QPushButton*>(
            QStringLiteral("editInCamberDesignButton")),
        Qt::LeftButton);
    QCOMPARE(tabsOf(window)->currentWidget(), camber);

    const std::optional<OperatingPointData> selected =
        analysis->selectedOperatingPoint();
    QVERIFY(selected.has_value());
    QVERIFY(selected->surface.has_value());
    const auto expected =
        xfoil::addedLoadingFromSurfaceDistribution(*selected->surface);
    QVERIFY(expected.isOk());

    auto* create = button(*camber, "createLoadingFromAnalysisButton");
    QVERIFY(create != nullptr);
    QVERIFY(create->isEnabled());
    acceptCamberPicker(-1);
    QTest::mouseClick(create, Qt::LeftButton);
    QVERIFY(harness.confirmNames.isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(
        camber->findChild<QDialog*>(
            QStringLiteral("loadingDraftDialog")) != nullptr,
        5000);
    auto* dialog = camber->findChild<QDialog*>(
        QStringLiteral("loadingDraftDialog"));
    QVERIFY(dialog != nullptr);
    auto* table = dialog->findChild<QTableWidget*>(
        QStringLiteral("loadingDraftTable"));
    QVERIFY(table != nullptr);
    QCOMPARE(table->rowCount(),
             static_cast<int>(expected.value().points.size()));
    QCOMPARE(QLocale().toDouble(table->item(0, 0)->text()),
             expected.value().points.front().x);
    QVERIFY(dialog->findChild<QLabel*>(
                QStringLiteral("draftOriginLabel"))
                ->text()
                .contains(QStringLiteral("Analysis Cp")));
    QVERIFY(!camber->hasStagedAddition());
    QVERIFY(!camber->isDirty());

    dialog->reject();
    QTRY_VERIFY_WITH_TIMEOUT(
        camber->findChild<QDialog*>(
            QStringLiteral("loadingDraftDialog")) == nullptr,
        5000);
    QVERIFY(!camber->hasStagedAddition());
    QVERIFY(!camber->isDirty());

    acceptCamberPicker(-1);
    QTest::mouseClick(create, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(
        camber->findChild<QDialog*>(
            QStringLiteral("loadingDraftDialog")) != nullptr,
        5000);
    dialog = camber->findChild<QDialog*>(
        QStringLiteral("loadingDraftDialog"));
    QVERIFY(dialog != nullptr);
    const QString geometryBefore =
        nameOf(camber->output().geometry);
    QTest::mouseClick(
        dialog->findChild<QPushButton*>(
            QStringLiteral("draftApplyButton")),
        Qt::LeftButton);
    waitCamberIdle(*camber);
    QTRY_VERIFY_WITH_TIMEOUT(
        camber->findChild<QDialog*>(
            QStringLiteral("loadingDraftDialog")) == nullptr,
        5000);
    QVERIFY(camber->hasStagedAddition());
    QVERIFY(camber->isDirty());
    QCOMPARE(nameOf(camber->output().geometry), geometryBefore);

    const QString staging = camber->findChild<QLabel*>(
        QStringLiteral("stagingValueLabel"))->text();
    QCOMPARE(staging, QStringLiteral("Loading"));
    QVERIFY(window.close());
  }

  void stagedReplacementWarningKeepsStagingOnCancel() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile =
        directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisOf(window);
    auto* camber = camberOf(window);
    configurePoint(*analysis);
    tabsOf(window)->setCurrentWidget(analysis);
    QCoreApplication::processEvents();
    QTest::mouseClick(
        window.findChild<QPushButton*>(
            QStringLiteral("editInCamberDesignButton")),
        Qt::LeftButton);
    button(*camber, "addedCamberCurrentButton")->click();
    waitCamberIdle(*camber);
    QVERIFY(camber->hasStagedAddition());
    const QString before =
        nameOf(camber->output().geometry);

    auto* create = button(*camber, "createLoadingFromAnalysisButton");
    harness.answers = {false};
    acceptCamberPicker(-1);
    QTest::mouseClick(create, Qt::LeftButton);
    QCOMPARE(harness.confirmNames,
             QStringList{QStringLiteral("cdesStagingReplaceDialog")});
    QVERIFY(camber->findChild<QDialog*>(
                QStringLiteral("loadingDraftDialog")) == nullptr);
    QCOMPARE(nameOf(camber->output().geometry), before);

    harness.answers = {true};
    acceptCamberPicker(-1);
    QTest::mouseClick(create, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(
        camber->findChild<QDialog*>(
            QStringLiteral("loadingDraftDialog")) != nullptr,
        5000);
    auto* dialog = camber->findChild<QDialog*>(
        QStringLiteral("loadingDraftDialog"));
    QVERIFY(dialog != nullptr);
    dialog->reject();
    QTRY_VERIFY_WITH_TIMEOUT(
        camber->findChild<QDialog*>(
            QStringLiteral("loadingDraftDialog")) == nullptr,
        5000);
    QCOMPARE(camber->findChild<QLabel*>(
                 QStringLiteral("stagingValueLabel"))
                 ->text(),
             QStringLiteral("Camber"));
    QVERIFY(camber->hasStagedAddition());
    QCOMPARE(nameOf(camber->output().geometry), before);
    QVERIFY(window.close());
  }

  void warningOrderStopsAtFirstNo() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile =
        directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisOf(window);
    auto* camber = camberOf(window);
    configureUnconvergedViscousSequence(*analysis);
    QVERIFY(camber->setGeometry(ellipse("Mismatch target", 81)).isOk());
    button(*camber, "addedCamberCurrentButton")->click();
    waitCamberIdle(*camber);
    QVERIFY(camber->hasStagedAddition());
    tabsOf(window)->setCurrentWidget(camber);
    QCoreApplication::processEvents();
    auto* create = button(*camber, "createLoadingFromAnalysisButton");

    harness.answers = {false};
    acceptCamberPicker(-1);
    QTest::mouseClick(create, Qt::LeftButton);
    QCOMPARE(harness.confirmNames,
             QStringList{QStringLiteral("cdesNonconvergedDialog")});
    QVERIFY(camber->findChild<QDialog*>(
                QStringLiteral("loadingDraftDialog")) == nullptr);
    QCOMPARE(window.statusBar()->currentMessage(),
             QStringLiteral("Transfer cancelled"));

    harness.confirmNames.clear();
    harness.answers = {true, false};
    acceptCamberPicker(-1);
    QTest::mouseClick(create, Qt::LeftButton);
    QCOMPARE(harness.confirmNames,
             QStringList({QStringLiteral("cdesNonconvergedDialog"),
                          QStringLiteral("cdesGeometryMismatchDialog")}));
    QVERIFY(camber->findChild<QDialog*>(
                QStringLiteral("loadingDraftDialog")) == nullptr);

    harness.confirmNames.clear();
    harness.answers = {true, true, false};
    acceptCamberPicker(-1);
    QTest::mouseClick(create, Qt::LeftButton);
    QCOMPARE(harness.confirmNames,
             QStringList({QStringLiteral("cdesNonconvergedDialog"),
                          QStringLiteral("cdesGeometryMismatchDialog"),
                          QStringLiteral("cdesStagingReplaceDialog")}));
    QVERIFY(camber->findChild<QDialog*>(
                QStringLiteral("loadingDraftDialog")) == nullptr);

    harness.confirmNames.clear();
    harness.answers = {true, true, true};
    acceptCamberPicker(-1);
    QTest::mouseClick(create, Qt::LeftButton);
    QCOMPARE(harness.confirmNames.size(), 3);
    QTRY_VERIFY_WITH_TIMEOUT(
        camber->findChild<QDialog*>(
            QStringLiteral("loadingDraftDialog")) != nullptr,
        5000);
    camber->findChild<QDialog*>(
        QStringLiteral("loadingDraftDialog"))->reject();
    QTRY_VERIFY_WITH_TIMEOUT(
        camber->findChild<QDialog*>(
            QStringLiteral("loadingDraftDialog")) == nullptr,
        5000);
    QVERIFY(window.close());
  }

  void busySourcesDisableContextActionsAndKeepState() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile =
        directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisOf(window);
    auto* camber = camberOf(window);
    configureLongRun(*analysis);
    analysis->analyzeAction()->trigger();
    QVERIFY(analysis->isRunning());
    tabsOf(window)->setCurrentWidget(analysis);
    QCoreApplication::processEvents();
    auto* editCamber = window.findChild<QPushButton*>(
        QStringLiteral("editInCamberDesignButton"));
    QVERIFY(editCamber != nullptr);
    QVERIFY(!editCamber->isEnabled());
    analysis->cancelAction()->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!analysis->isRunning(), 30000);

    QVERIFY(camber->setGeometry(ellipse("Busy camber", 81)).isOk());
    tabsOf(window)->setCurrentWidget(camber);
    QCoreApplication::processEvents();
    auto* create = button(*camber, "createLoadingFromAnalysisButton");
    auto* useAnalysis = window.findChild<QPushButton*>(
        QStringLiteral("useInAnalysisButton"));
    auto* useGeometry = window.findChild<QPushButton*>(
        QStringLiteral("useInGeometryDesignButton"));
    button(*camber, "addedCamberCurrentButton")->click();
    QVERIFY(camber->isBusy());
    QVERIFY(!create->isEnabled());
    QVERIFY(!useAnalysis->isEnabled());
    QVERIFY(!useGeometry->isEnabled());
    waitCamberIdle(*camber);
    QVERIFY(create->isEnabled());
    QVERIFY(useAnalysis->isEnabled());
    QVERIFY(useGeometry->isEnabled());
    QVERIFY(window.close());
  }

  void camberLayoutAtMinimumStaysCompactWithCpAction() {
    XFoilCamberDesignWidget camber;
    QVERIFY(camber.setGeometry(ellipse("layout", 81)).isOk());
    camber.resize(960, 620);
    camber.show();
    QCoreApplication::processEvents();
    auto* splitter =
        camber.findChild<QSplitter*>(QStringLiteral("mainSplitter"));
    QVERIFY(splitter != nullptr);
    QCOMPARE(splitter->count(), 2);
    QVERIFY(splitter->sizes().at(0) <= camber.height() / 3 + 8);
    QVERIFY(splitter->sizes().at(1) > splitter->sizes().at(0));
    QVERIFY(button(camber, "createLoadingFromAnalysisButton")->isVisible());
  }

  void cpActionWithoutCamberGeometryOrSelectionIsBlocked() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile =
        directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisOf(window);
    auto* camber = camberOf(window);
    tabsOf(window)->setCurrentWidget(camber);
    QCoreApplication::processEvents();
    auto* create = button(*camber, "createLoadingFromAnalysisButton");
    QVERIFY(!create->isEnabled());
    QVERIFY(camber->findChild<QDialog*>(
                QStringLiteral("loadingDraftDialog")) == nullptr);

    QVERIFY(analysis->setNaca("2412").isOk());
    tabsOf(window)->setCurrentWidget(analysis);
    QCoreApplication::processEvents();
    QTest::mouseClick(
        window.findChild<QPushButton*>(
            QStringLiteral("editInCamberDesignButton")),
        Qt::LeftButton);
    QVERIFY(create->isEnabled());
    QTest::mouseClick(create, Qt::LeftButton);
    QVERIFY(!harness.errors.isEmpty());
    QVERIFY(harness.errors.join(QStringLiteral("; ")).contains(
        QStringLiteral("Select an Analysis operating point")));
    QVERIFY(window.close());
  }
};

int runCDES6WorkflowTests(int argc, char** argv) {
  CDES6WorkflowTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "CDES6WorkflowTests.moc"

// End: tests/gui/CDES6WorkflowTests.cpp
