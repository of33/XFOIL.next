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

// File: tests/gui/app/MainWindowTests.cpp
// Thin-shell tests: Analysis and Geometry Design workflow pages, explicit
// host transfer, app actions, file adapter use, settings, recent files, About
// and deferred close with cancellation.

#include <QAction>
#include <QApplication>
#include <QByteArray>
#include <QColor>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QList>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QMenu>
#include <QMessageBox>
#include <QPalette>
#include <QPointer>
#include <QScrollArea>
#include <QSignalSpy>
#include <QSplitter>
#include <QStatusBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest/QTest>

#include <cmath>
#include <limits>
#include <vector>

#include "app/AppIcon.h"
#include "app/MainWindow.h"
#include "app/ProductInfo.h"
#include "qcustomplot.h"
#include "xfoil/AnalysisData.h"
#include "xfoil/gui/XFoilAnalysisWidget.h"
#include "xfoil/gui/XFoilCamberDesignWidget.h"
#include "xfoil/gui/XFoilGeometryDesignWidget.h"
#include "xfoil/gui/XFoilInverseDesignWidget.h"
#include "xfoil/geometry/AirfoilGeometry.h"
#include "xfoil/PolarData.h"

namespace {



using xfoil::gui::XFoilAnalysisWidget;
using xfoil::gui::XFoilCamberDesignWidget;
using xfoil::gui::XFoilGeometryDesignWidget;
using xfoil::gui::XFoilInverseDesignWidget;
using xfoil::gui::app::MainWindow;
using xfoil::geometry::AirfoilGeometry;

QTabWidget* workflowTabs(MainWindow& window) {
  return qobject_cast<QTabWidget*>(window.centralWidget());
}

XFoilAnalysisWidget* analysisWidget(MainWindow& window) {
  QTabWidget* tabs = workflowTabs(window);
  return tabs == nullptr ? nullptr
                         : qobject_cast<XFoilAnalysisWidget*>(tabs->widget(0));
}

XFoilGeometryDesignWidget* geometryDesignWidget(MainWindow& window) {
  QTabWidget* tabs = workflowTabs(window);
  return tabs == nullptr
             ? nullptr
             : qobject_cast<XFoilGeometryDesignWidget*>(tabs->widget(1));
}

XFoilCamberDesignWidget* camberDesignWidget(MainWindow& window) {
  QTabWidget* tabs = workflowTabs(window);
  return tabs == nullptr
             ? nullptr
             : qobject_cast<XFoilCamberDesignWidget*>(tabs->widget(2));
}

AirfoilGeometry ellipticalGeometry(std::string name, std::size_t count) {
  std::vector<xfoil::Point2D> points;
  points.reserve(count);
  const double pi = std::acos(-1.0);
  for (std::size_t index = 0; index < count; ++index) {
    const double angle =
        2.0 * pi * static_cast<double>(index) / static_cast<double>(count);
    points.push_back({0.5 + 0.4 * std::cos(angle),
                      0.06 * std::sin(angle)});
  }
  AirfoilGeometry geometry;
  const auto assigned = geometry.assign(name, points);
  Q_ASSERT(assigned.success());
  (void)assigned;
  return geometry;
}

struct Harness {
  QString openPath;
  QString savePath;
  QStringList errors;
  QStringList infos;
  QString infoTitle;
  QString infoText;
  QString lastSuggested;
  QString askTextAnswer{QStringLiteral("name")};
  std::optional<std::pair<double, double>> askInverseSetupAnswer{
      std::make_pair(4.0, 0.2)};
  QString inverseSetupAlphaInitial;
  QString inverseSetupMachInitial;
  int inverseSetupCalls{};
  int chooseCalls{};
  int confirmCalls{};
  bool confirmAnswer{false};
  QStringList confirmNames;
  QList<bool> confirmAnswers;
  MainWindow::ViscousCpTransferChoice viscousChoice{
      MainWindow::ViscousCpTransferChoice::currentQspec};
  QStringList viscousDialogNames;

  MainWindow::Dependencies dependencies() {
    MainWindow::Dependencies dependencies;
    dependencies.settingsFile = settingsFile;
    dependencies.chooseFile =
        [this](MainWindow::FileDialogMode mode, const QString&, const QString&,
               const QString& suggested) -> std::optional<QString> {
      lastSuggested = suggested;
      ++chooseCalls;
      if (mode == MainWindow::FileDialogMode::open) {
        if (openPath.isEmpty()) {
          return std::nullopt;
        }
        return openPath;
      }
      if (savePath.isEmpty()) {
        return std::nullopt;
      }
      return savePath;
    };
    dependencies.askText =
        [this](const QString&, const QString&, const QString&)
        -> std::optional<QString> { return askTextAnswer; };
    dependencies.askInt =
        [](const QString&, const QString&, int, int, int)
        -> std::optional<int> { return 1; };
    dependencies.askInverseSetup =
        [this](const QString&, const QString& alphaInitial,
               const QString& machInitial)
        -> std::optional<std::pair<double, double>> {
      ++inverseSetupCalls;
      inverseSetupAlphaInitial = alphaInitial;
      inverseSetupMachInitial = machInitial;
      return askInverseSetupAnswer;
    };
    dependencies.confirm = [this](const QString&, const QString&) {
      ++confirmCalls;
      return confirmAnswer;
    };
    dependencies.chooseViscousCpTransfer =
        [this](const QString&, const QString&, const QString& objectName) {
          viscousDialogNames.append(objectName);
          return viscousChoice;
        };
    dependencies.confirmNamed =
        [this](const QString&, const QString&, const QString& objectName) {
          ++confirmCalls;
          confirmNames.append(objectName);
          if (!confirmAnswers.isEmpty()) {
            return confirmAnswers.takeFirst();
          }
          return confirmAnswer;
        };
    dependencies.showError = [this](const QString& title,
                                    const QString& text) {
      errors.append(title + QStringLiteral(": ") + text);
    };
    dependencies.showInfo = [this](const QString& title,
                                   const QString& text) {
      infoTitle = title;
      infoText = text;
      infos.append(text);
    };
    return dependencies;
  }

  QString settingsFile;
};

// Records the observable layout state at the first paint event of a widget,
// which is the frame the user actually sees first.
class FirstPaintRecorder : public QObject {
 public:
  explicit FirstPaintRecorder(QWidget* watched) : watched_(watched) {}

  QSplitter* splitter{nullptr};
  QWidget* transferBar{nullptr};
  bool painted{false};
  int watchedWidth{-1};
  int watchedHeight{-1};
  QList<int> resultSizes;
  int barWidth{-1};
  bool barVisible{false};

 protected:
  bool eventFilter(QObject* eventTarget, QEvent* event) override {
    if (eventTarget == watched_ && event->type() == QEvent::Paint &&
        !painted) {
      painted = true;
      watchedWidth = watched_->width();
      watchedHeight = watched_->height();
      if (splitter != nullptr) {
        resultSizes = splitter->sizes();
      }
      if (transferBar != nullptr) {
        barWidth = transferBar->width();
        barVisible = transferBar->isVisible();
      }
    }
    return false;
  }

 private:
  QWidget* watched_{};
};

bool writeText(const QString& path, const char* text) {
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    return false;
  }
  return file.write(text) == static_cast<qint64>(std::char_traits<char>::length(text));
}

QString readText(const QString& path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    return {};
  }
  return QString::fromUtf8(file.readAll());
}

QString writeDiamond(const QTemporaryDir& directory, const char* name) {
  const QString path = directory.filePath(QString::fromLatin1(name));
  if (!writeText(path,
                 "diamond\n"
                 "1.0 0.0\n"
                 "0.5 0.08\n"
                 "0.0 0.0\n"
                 "0.5 -0.08\n"
                 "1.0 0.0\n")) {
    return {};
  }
  return path;
}

void configurePoint(XFoilAnalysisWidget& widget) {
  QVERIFY(widget.setNaca("2412").isOk());
  QVERIFY(widget.generatePanel(xfoil::PanelingOptions{}).isOk());
  widget.setTarget(xfoil::AlphaTarget{xfoil::Degrees{2.0}});
  widget.analyzeAction()->trigger();
  QTRY_VERIFY_WITH_TIMEOUT(!widget.isRunning(), 30000);
  QTRY_VERIFY_WITH_TIMEOUT(widget.currentOperatingPoint().has_value(),
                           30000);
}

void configureLongRun(XFoilAnalysisWidget& widget) {
  QVERIFY(widget.setNaca("0012").isOk());
  xfoil::PanelingOptions paneling;
  paneling.panelCount = 80;
  QVERIFY(widget.generatePanel(paneling).isOk());
  widget.setSequence(
      xfoil::AlphaSequence{xfoil::Degrees{0.0}, xfoil::Degrees{40.0},
                           xfoil::Degrees{0.1}});
}

// Accepts the modal Analysis operating-point picker at the given index.
// Runs on the nested event loop started by QDialog::exec().
void acceptOperatingPointPicker(int index, int* observed = nullptr) {
  QTimer::singleShot(0, [index, observed]() {
    QWidget* modal = QApplication::activeModalWidget();
    auto* combo = modal == nullptr
                      ? nullptr
                      : modal->findChild<QComboBox*>(
                            QStringLiteral("inverseCpOperatingPointCombo"));
    auto* buttons = modal == nullptr
                        ? nullptr
                        : modal->findChild<QDialogButtonBox*>();
    if (observed != nullptr) {
      *observed = combo == nullptr ? -1 : combo->currentIndex();
    }
    if (combo != nullptr) {
      combo->setCurrentIndex(index);
    }
    if (buttons != nullptr) {
      if (QPushButton* ok = buttons->button(QDialogButtonBox::Ok)) {
        ok->click();
      }
    }
  });
}

XFoilInverseDesignWidget* inverseDesignWidget(MainWindow& window) {
  QTabWidget* tabs = workflowTabs(window);
  return tabs == nullptr ? nullptr
                         : qobject_cast<XFoilInverseDesignWidget*>(
                               tabs->widget(3));
}

}  // namespace

class MainWindowTests : public QObject {
  Q_OBJECT

 private slots:
  void constructsOneCentralWidgetAndAppActions() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());

    auto* tabs = workflowTabs(window);
    QVERIFY(tabs != nullptr);
    QCOMPARE(tabs->objectName(), QStringLiteral("workflowTabs"));
    QCOMPARE(tabs->count(), 4);
    QCOMPARE(tabs->currentIndex(), 0);
    QCOMPARE(tabs->tabText(0), QStringLiteral("Analysis"));
    QCOMPARE(tabs->tabText(1), QStringLiteral("Geometry Design"));
    QCOMPARE(tabs->tabText(2), QStringLiteral("Camber Design"));
    QCOMPARE(tabs->tabText(3), QStringLiteral("Inverse Design"));
    QVERIFY(tabs->isTabVisible(0));
    QVERIFY(tabs->isTabVisible(1));
    QVERIFY(tabs->isTabVisible(2));
    QVERIFY(tabs->isTabVisible(3));
    QVERIFY(!tabs->tabsClosable());
    auto* widget = analysisWidget(window);
    auto* design = geometryDesignWidget(window);
    auto* camber = camberDesignWidget(window);
    auto* inverse = inverseDesignWidget(window);
    QVERIFY(widget != nullptr);
    QVERIFY(design != nullptr);
    QVERIFY(camber != nullptr);
    QVERIFY(inverse != nullptr);
    QCOMPARE(tabs->widget(0), widget);
    QCOMPARE(tabs->widget(1), design);
    QCOMPARE(tabs->widget(2), camber);
    QCOMPARE(tabs->widget(3), inverse);
    QVERIFY(tabs->isAncestorOf(widget));
    QVERIFY(tabs->isAncestorOf(design));
    QVERIFY(tabs->isAncestorOf(camber));
    QVERIFY(tabs->isAncestorOf(inverse));
    QCOMPARE(window.findChildren<XFoilAnalysisWidget*>().size(), 1);
    QCOMPARE(window.findChildren<XFoilGeometryDesignWidget*>().size(), 1);
    QCOMPARE(window.findChildren<XFoilCamberDesignWidget*>().size(), 1);
    QCOMPARE(window.findChildren<XFoilInverseDesignWidget*>().size(), 1);
    const QIcon productIcon = xfoil::gui::app::applicationIcon();
    QVERIFY(!productIcon.isNull());
    QVERIFY(!window.windowIcon().isNull());
    QCOMPARE(window.windowIcon().pixmap(64, 64).toImage(),
             productIcon.pixmap(64, 64).toImage());
    QCOMPARE(window.findChild<QAction*>("loadAirfoilAction") != nullptr, true);
    QCOMPARE(window.findChild<QAction*>("loadAirfoilAction")->text(),
             QStringLiteral("&Load Airfoil..."));
    auto* saveAirfoil = window.findChild<QAction*>("saveAirfoilAction");
    auto* exportDxf = window.findChild<QAction*>("exportDxfAction");
    auto* exportAirfoilPng =
        window.findChild<QAction*>("exportAirfoilPngAction");
    auto* exportAirfoilPdf =
        window.findChild<QAction*>("exportAirfoilPdfAction");
    auto* exportAirfoilSvg =
        window.findChild<QAction*>("exportAirfoilSvgAction");
    auto* exportPng = window.findChild<QAction*>("exportPlotPngAction");
    auto* exportPdf = window.findChild<QAction*>("exportPlotPdfAction");
    auto* exportSvg = window.findChild<QAction*>("exportPlotSvgAction");
    QVERIFY(saveAirfoil != nullptr);
    QVERIFY(exportDxf != nullptr);
    QVERIFY(exportAirfoilPng != nullptr);
    QVERIFY(exportAirfoilPdf != nullptr);
    QVERIFY(exportAirfoilSvg != nullptr);
    QVERIFY(exportPng != nullptr);
    QVERIFY(exportPdf != nullptr);
    QVERIFY(exportSvg != nullptr);
    QCOMPARE(saveAirfoil->text(), QStringLiteral("&Data..."));
    QCOMPARE(exportDxf->text(), QStringLiteral("DXF..."));
    QCOMPARE(exportAirfoilPng->text(), QStringLiteral("&PNG..."));
    QCOMPARE(exportAirfoilPdf->text(), QStringLiteral("P&DF..."));
    QCOMPARE(exportAirfoilSvg->text(), QStringLiteral("S&VG..."));
    QCOMPARE(exportPng->text(), QStringLiteral("&PNG..."));
    QCOMPARE(exportPdf->text(), QStringLiteral("P&DF..."));
    QCOMPARE(exportSvg->text(), QStringLiteral("S&VG..."));
    QCOMPARE(window.findChild<QAction*>("exportCpAction") != nullptr, true);
    QCOMPARE(window.findChild<QAction*>("exitAction") != nullptr, true);
    QCOMPARE(window.findChild<QAction*>("aboutAction") != nullptr, true);
    auto* fileMenu = window.findChild<QMenu*>("fileMenu");
    auto* airfoilMenu = window.findChild<QMenu*>("exportAirfoilMenu");
    auto* plotMenu = window.findChild<QMenu*>("exportPlotMenu");
    auto* recentMenu = window.findChild<QMenu*>("recentFilesMenu");
    QVERIFY(fileMenu != nullptr);
    QVERIFY(airfoilMenu != nullptr);
    QVERIFY(plotMenu != nullptr);
    QVERIFY(recentMenu != nullptr);
    QCOMPARE(airfoilMenu->title(), QStringLiteral("Export &Airfoil"));
    QCOMPARE(airfoilMenu->actions().size(), 5);
    QCOMPARE(airfoilMenu->actions().at(0), saveAirfoil);
    QCOMPARE(airfoilMenu->actions().at(1), exportDxf);
    QCOMPARE(airfoilMenu->actions().at(2), exportAirfoilPng);
    QCOMPARE(airfoilMenu->actions().at(3), exportAirfoilPdf);
    QCOMPARE(airfoilMenu->actions().at(4), exportAirfoilSvg);
    QCOMPARE(plotMenu->title(), QStringLiteral("Export &Active Plot"));
    QCOMPARE(plotMenu->actions().size(), 3);
    QCOMPARE(plotMenu->actions().at(0), exportPng);
    QCOMPARE(plotMenu->actions().at(1), exportPdf);
    QCOMPARE(plotMenu->actions().at(2), exportSvg);
    QCOMPARE(recentMenu->title(), QStringLiteral("Recent &Airfoils"));
    QCOMPARE(recentMenu->actions().size(), 1);
    QCOMPARE(recentMenu->actions().at(0)->text(),
             QStringLiteral("No recent airfoils"));
    QVERIFY(!fileMenu->actions().contains(saveAirfoil));
    QVERIFY(!fileMenu->actions().contains(exportDxf));
    QVERIFY(!fileMenu->actions().contains(exportAirfoilPng));
    QVERIFY(!fileMenu->actions().contains(exportAirfoilPdf));
    QVERIFY(!fileMenu->actions().contains(exportAirfoilSvg));
    QVERIFY(!fileMenu->actions().contains(exportPng));
    QVERIFY(!fileMenu->actions().contains(exportPdf));
    QVERIFY(!fileMenu->actions().contains(exportSvg));
    const int recentIndex =
        fileMenu->actions().indexOf(recentMenu->menuAction());
    QVERIFY(recentIndex > 0);
    QVERIFY(fileMenu->actions().at(recentIndex - 1)->isSeparator());
    QVERIFY(window.findChild<QMenu*>("analysisMenu") == nullptr);
    QVERIFY(window.findChild<QMenu*>("helpMenu") != nullptr);
    QVERIFY(window.findChild<QToolBar*>("mainToolBar") == nullptr);
    QCOMPARE(window.minimumSize(), QSize(1280, 792));
    QVERIFY(window.size().width() >= 1280);
    QVERIFY(window.size().height() >= 792);

    QVERIFY(!window.findChild<QAction*>("saveAirfoilAction")->isEnabled());
    QVERIFY(!window.findChild<QAction*>("exportDxfAction")->isEnabled());
    QVERIFY(!window.findChild<QAction*>("exportAirfoilPngAction")
                 ->isEnabled());
    QVERIFY(!window.findChild<QAction*>("exportAirfoilPdfAction")
                 ->isEnabled());
    QVERIFY(!window.findChild<QAction*>("exportAirfoilSvgAction")
                 ->isEnabled());
    QVERIFY(!window.findChild<QAction*>("exportCpAction")->isEnabled());
    QVERIFY(window.findChild<QAction*>("exportPlotPngAction")->isEnabled());
    QVERIFY(window.findChild<QAction*>("exportPlotPdfAction")->isEnabled());
    QVERIFY(window.findChild<QAction*>("exportPlotSvgAction")->isEnabled());
    QVERIFY(window.windowTitle().startsWith(QStringLiteral("XFOIL.next ")));
    QVERIFY(window.windowTitle().contains(QString::fromLatin1(
        xfoil::app::product::version.data(),
        static_cast<int>(xfoil::app::product::version.size()))));
    QVERIFY(window.close());
  }

  void transferButtonsLiveInPageHeaderFrames() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* tabs = workflowTabs(window);
    auto* analysis = analysisWidget(window);
    auto* geometry = geometryDesignWidget(window);
    auto* camber = camberDesignWidget(window);
    auto* inverse = inverseDesignWidget(window);
    auto* bar = window.findChild<QWidget*>(QStringLiteral("transferBar"));
    QVERIFY(tabs != nullptr);
    QVERIFY(analysis != nullptr);
    QVERIFY(geometry != nullptr);
    QVERIFY(camber != nullptr);
    QVERIFY(inverse != nullptr);
    QVERIFY(bar != nullptr);

    const auto expectHost = [&](QWidget* page, const QString& hostName) {
      auto* host = page->findChild<QWidget*>(hostName);
      QVERIFY2(host != nullptr, qPrintable(hostName));
      QCOMPARE(bar->parentWidget(), host);
    };

    tabs->setCurrentWidget(analysis);
    QCoreApplication::processEvents();
    expectHost(analysis, QStringLiteral("analysisTransferHost"));
    tabs->setCurrentWidget(geometry);
    QCoreApplication::processEvents();
    expectHost(geometry, QStringLiteral("geometryTransferHost"));
    tabs->setCurrentWidget(camber);
    QCoreApplication::processEvents();
    expectHost(camber, QStringLiteral("camberTransferHost"));
    tabs->setCurrentWidget(inverse);
    QCoreApplication::processEvents();
    expectHost(inverse, QStringLiteral("fullInverseTransferHost"));
    for (const QString& headerName :
         {QStringLiteral("analysisWorkspaceHeader"),
          QStringLiteral("airfoilNameTitle"),
          QStringLiteral("camberHeader"),
          QStringLiteral("fullInverseWorkspaceBar")}) {
      auto* header = window.findChild<QWidget*>(headerName);
      QVERIFY2(header != nullptr, qPrintable(headerName));
      QCOMPARE(header->minimumHeight(), 36);
      QCOMPARE(header->maximumHeight(), 36);
    }
    inverse->setCurrentMode(xfoil::gui::InverseDesignMode::mixedInverse);
    QCoreApplication::processEvents();
    expectHost(inverse, QStringLiteral("mixedInverseTransferHost"));
    QVERIFY(window.close());
  }

  void firstTransferToSelectedRegionLaysOutBeforeFirstPaint() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisWidget(window);
    auto* inverse = inverseDesignWidget(window);
    auto* tabs = workflowTabs(window);
    QVERIFY(analysis != nullptr);
    QVERIFY(inverse != nullptr);
    QVERIFY(tabs != nullptr);
    xfoil::AnalysisConfig configuration = analysis->configuration();
    configuration.machNumber = 0.3;
    configuration.viscous = false;
    QVERIFY(analysis->setConfiguration(configuration).isOk());
    configurePoint(*analysis);

    QTest::mouseClick(
        window.findChild<QPushButton*>(
            QStringLiteral("editInInverseDesignButton")),
        Qt::LeftButton);
    QCOMPARE(tabs->currentWidget(), inverse);
    QVERIFY(inverse->hasGeometry());
    QCoreApplication::processEvents();

    auto* modes = inverse->findChild<QTabWidget*>(
        QStringLiteral("inverseModeTabs"));
    QVERIFY(modes != nullptr);
    QCOMPARE(modes->currentIndex(), 0);
    auto* mixedResult = inverse->findChild<QSplitter*>(
        QStringLiteral("mixedInverseResultSplitter"));
    auto* mixedGeometry = inverse->findChild<QWidget*>(
        QStringLiteral("mixedInverseGeometryView"));
    auto* mixedTransferHost = inverse->findChild<QWidget*>(
        QStringLiteral("mixedInverseTransferHost"));
    auto* bar = window.findChild<QWidget*>(QStringLiteral("transferBar"));
    QVERIFY(mixedResult != nullptr);
    QVERIFY(mixedGeometry != nullptr);
    QVERIFY(mixedTransferHost != nullptr);
    QVERIFY(bar != nullptr);

    FirstPaintRecorder recorder(mixedGeometry);
    recorder.splitter = mixedResult;
    recorder.transferBar = bar;
    mixedGeometry->installEventFilter(&recorder);

    modes->setCurrentIndex(1);
    // The newly shown Selected cp-Region page must be laid out synchronously
    // with the mode switch, not one event loop pass later: the first frame
    // after the switch already shows the result split and the transferred
    // header buttons.
    const QList<int> sizes = mixedResult->sizes();
    QCOMPARE(sizes.size(), 2);
    const double ratio = static_cast<double>(sizes.at(0)) /
                         static_cast<double>(sizes.at(0) + sizes.at(1));
    QVERIFY2(ratio > 0.35 && ratio < 0.45, qPrintable(QString::number(ratio)));
    QVERIFY(mixedGeometry->width() > inverse->width() / 3);
    QVERIFY(mixedGeometry->height() > 0);
    QCOMPARE(bar->parentWidget(), mixedTransferHost);
    QVERIFY(mixedTransferHost->width() > 0);

    QCoreApplication::processEvents();
    QVERIFY(recorder.painted);
    const double paintedRatio =
        recorder.resultSizes.size() == 2
            ? static_cast<double>(recorder.resultSizes.at(0)) /
                  static_cast<double>(recorder.resultSizes.at(0) +
                                      recorder.resultSizes.at(1))
            : -1.0;
    QVERIFY2(paintedRatio > 0.35 && paintedRatio < 0.45,
             qPrintable(QString::number(paintedRatio)));
    QVERIFY2(recorder.watchedWidth > inverse->width() / 3,
             qPrintable(QString::number(recorder.watchedWidth)));
    QVERIFY2(recorder.barVisible && recorder.barWidth > 100,
             qPrintable(QString::number(recorder.barWidth)));
    QCOMPARE(mixedResult->sizes(), recorder.resultSizes);
    QVERIFY(window.close());
  }

  void workflowTabsOwnAnalysisAndGeometryDesignPages() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QPointer<XFoilAnalysisWidget> guard;
    {
      Harness harness;
      harness.settingsFile =
          directory.filePath(QStringLiteral("settings.ini"));
      MainWindow window(harness.dependencies());
      auto* tabs = workflowTabs(window);
      auto* widget = analysisWidget(window);
      auto* design = geometryDesignWidget(window);
      auto* camber = camberDesignWidget(window);
      auto* inverse = inverseDesignWidget(window);
      QVERIFY(tabs != nullptr);
      QVERIFY(widget != nullptr);
      QVERIFY(design != nullptr);
      QVERIFY(camber != nullptr);
      QVERIFY(inverse != nullptr);
      QCOMPARE(tabs->parentWidget(), &window);
      QCOMPARE(tabs->widget(0), widget);
      QCOMPARE(tabs->widget(1), design);
      QCOMPARE(tabs->widget(2), camber);
      QCOMPARE(tabs->widget(3), inverse);
      QVERIFY(tabs->isAncestorOf(widget));
      QVERIFY(tabs->isAncestorOf(design));
      QVERIFY(tabs->isAncestorOf(camber));
      QVERIFY(tabs->isAncestorOf(inverse));
      QCOMPARE(tabs->count(), 4);
      QCOMPARE(tabs->currentWidget(), widget);
      QCOMPARE(window.findChildren<XFoilAnalysisWidget*>().size(), 1);
      QCOMPARE(window.findChildren<XFoilGeometryDesignWidget*>().size(), 1);
      QCOMPARE(window.findChildren<XFoilCamberDesignWidget*>().size(), 1);
      QCOMPARE(window.findChildren<XFoilInverseDesignWidget*>().size(), 1);
      QCOMPARE(window.minimumSize(), QSize(1280, 792));
      QCOMPARE(widget->minimumSize(), QSize(960, 620));
      QCOMPARE(design->minimumSize(), QSize(960, 620));
      QCOMPARE(camber->minimumSize(), QSize(960, 620));
      QVERIFY(widget->findChild<QWidget*>("definitionsFrame") != nullptr);
      QVERIFY(widget->findChild<QWidget*>("resultsColumn") != nullptr);
      QVERIFY(window.findChild<QScrollArea*>("definitionsScrollArea") !=
              nullptr);
      QCOMPARE(window.findChildren<QScrollArea*>().size(),
               widget->findChildren<QScrollArea*>().size());

      window.show();
      QCoreApplication::processEvents();
      QVERIFY(tabs->isVisible());
      QVERIFY(widget->isVisible());
      QVERIFY(!design->isVisible());
      QVERIFY(!camber->isVisible());
      QVERIFY(widget->width() >= widget->minimumWidth());
      QVERIFY(widget->height() >= widget->minimumHeight());
      auto* splitter = widget->findChild<QSplitter*>("mainSplitter");
      QVERIFY(splitter != nullptr);
      QCOMPARE(splitter->sizes().size(), 2);
      QVERIFY(splitter->sizes().at(0) > 0);
      QVERIFY(splitter->sizes().at(1) > 0);

      guard = widget;
      QVERIFY(window.close());
    }
    QVERIFY(guard.isNull());
  }

  void analysisToGeometryDesignTransferUsesOwningCopy() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisWidget(window);
    auto* design = geometryDesignWidget(window);
    auto* tabs = workflowTabs(window);
    QVERIFY(analysis != nullptr);
    QVERIFY(design != nullptr);
    QVERIFY(tabs != nullptr);
    QVERIFY(analysis->setNaca("2412").isOk());

    auto* edit = window.findChild<QPushButton*>(
        QStringLiteral("editInGeometryDesignButton"));
    QVERIFY(edit != nullptr);
    QVERIFY(edit->isVisible());
    QTest::mouseClick(edit, Qt::LeftButton);
    QCOMPARE(tabs->currentWidget(), design);
    QVERIFY(design->hasGeometry());
    QCOMPARE(QString::fromStdString(std::string(design->geometry()->name())),
             QStringLiteral("NACA 2412"));
    QVERIFY(!design->isDirty());
    QVERIFY(window.statusBar()->currentMessage().contains(
        QStringLiteral("Analysis geometry transferred")));

    QVERIFY(design->setName("Changed").isOk());
    QCOMPARE(QString::fromStdString(std::string(analysis->geometry()->name())),
             QStringLiteral("NACA 2412"));
    QVERIFY(design->isDirty());

    tabs->setCurrentWidget(analysis);
    QCoreApplication::processEvents();
    harness.confirmAnswer = false;
    QTest::mouseClick(edit, Qt::LeftButton);
    QVERIFY(harness.confirmCalls >= 1);
    QCOMPARE(QString::fromStdString(std::string(design->geometry()->name())),
             QStringLiteral("Changed"));

    harness.confirmAnswer = true;
    QTest::mouseClick(edit, Qt::LeftButton);
    QCOMPARE(tabs->currentWidget(), design);
    QCOMPARE(QString::fromStdString(std::string(design->geometry()->name())),
             QStringLiteral("NACA 2412"));
    QVERIFY(!design->isDirty());
    QVERIFY(window.close());
  }

  void geometryDesignToAnalysisRepanelsAndCleansOnlyAfterSuccess() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisWidget(window);
    auto* design = geometryDesignWidget(window);
    auto* tabs = workflowTabs(window);
    QVERIFY(analysis != nullptr);
    QVERIFY(design != nullptr);
    QVERIFY(tabs != nullptr);
    QVERIFY(analysis->setNaca("0012").isOk());
    xfoil::PolarData comparison;
    comparison.metadata.name = "Historical polar";
    comparison.points.push_back(xfoil::PolarPoint{});
    QVERIFY(analysis->addComparisonPolar(comparison).isOk());
    QCOMPARE(analysis->selectedComparisonPolar()->metadata.name,
             std::string{"Historical polar"});
    QVERIFY(design->setGeometry(ellipticalGeometry("Custom", 81)).isOk());
    QVERIFY(design->setName("Custom 2").isOk());
    QVERIFY(design->isDirty());

    tabs->setCurrentWidget(design);
    QCoreApplication::processEvents();
    auto* use = window.findChild<QPushButton*>(
        QStringLiteral("useInAnalysisButton"));
    QVERIFY(use != nullptr);
    QVERIFY(use->isVisible());
    QTest::mouseClick(use, Qt::LeftButton);
    QVERIFY2(harness.errors.empty(),
             harness.errors.join(QStringLiteral("; ")).toUtf8().constData());
    QCOMPARE(tabs->currentWidget(), analysis);
    QVERIFY(analysis->geometry().has_value());
    QCOMPARE(QString::fromStdString(std::string(analysis->geometry()->name())),
             QStringLiteral("Custom 2"));
    QVERIFY(analysis->panelGeometry().has_value());
    QVERIFY(analysis->selectedComparisonPolar().has_value());
    QCOMPARE(analysis->selectedComparisonPolar()->metadata.name,
             std::string{"Historical polar"});
    QVERIFY(!design->isDirty());

    tabs->setCurrentWidget(design);
    QCoreApplication::processEvents();
    QVERIFY(design->setName("Custom 3").isOk());
    QVERIFY(design->isDirty());
    QTest::mouseClick(use, Qt::LeftButton);
    QVERIFY2(harness.errors.empty(),
             harness.errors.join(QStringLiteral("; ")).toUtf8().constData());
    QCOMPARE(QString::fromStdString(std::string(analysis->geometry()->name())),
             QStringLiteral("Custom 3"));
    QVERIFY(!design->isDirty());
    QVERIFY(analysis->selectedComparisonPolar().has_value());
    QVERIFY(window.close());
  }

  void oversizedGeometryTransferIsRejectedBeforeAnalysisMutation() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisWidget(window);
    auto* design = geometryDesignWidget(window);
    auto* tabs = workflowTabs(window);
    QVERIFY(analysis != nullptr);
    QVERIFY(design != nullptr);
    QVERIFY(tabs != nullptr);
    QVERIFY(analysis->setNaca("0012").isOk());
    const std::string analysisNameBefore{
        analysis->geometry()->name()};
    const std::size_t analysisPointsBefore =
        analysis->geometry()->pointCount();
    QVERIFY(design->setGeometry(ellipticalGeometry("Too large", 597)).isOk());
    QVERIFY(design->setName("Too large 2").isOk());
    QVERIFY(design->isDirty());

    tabs->setCurrentWidget(design);
    QCoreApplication::processEvents();
    auto* use = window.findChild<QPushButton*>(
        QStringLiteral("useInAnalysisButton"));
    QVERIFY(use != nullptr);
    QTest::mouseClick(use, Qt::LeftButton);
    QVERIFY(!harness.errors.isEmpty());
    QVERIFY(harness.errors.join(QStringLiteral("; ")).contains(
        QStringLiteral("596")));
    QCOMPARE(tabs->currentWidget(), design);
    QCOMPARE(QString::fromStdString(std::string(analysis->geometry()->name())),
             QString::fromStdString(analysisNameBefore));
    QCOMPARE(analysis->geometry()->pointCount(), analysisPointsBefore);
    QVERIFY(design->isDirty());
    QVERIFY(window.close());
  }

  void rejectedResultConfirmationKeepsBothWorkflowsUnchanged() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisWidget(window);
    auto* design = geometryDesignWidget(window);
    auto* tabs = workflowTabs(window);
    QVERIFY(analysis != nullptr);
    QVERIFY(design != nullptr);
    QVERIFY(tabs != nullptr);
    QVERIFY(analysis->setNaca("0012").isOk());
    QVERIFY(analysis->generatePanel(xfoil::PanelingOptions{}).isOk());
    analysis->setTarget(xfoil::AlphaTarget{xfoil::Degrees{2.0}});
    analysis->analyzeAction()->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(analysis->currentOperatingPoint().has_value(),
                             30000);
    const std::string analysisNameBefore{
        analysis->geometry()->name()};
    QVERIFY(design->setGeometry(*analysis->geometry()).isOk());
    QVERIFY(design->setName("Rejected transfer").isOk());
    QVERIFY(design->isDirty());

    tabs->setCurrentWidget(design);
    QCoreApplication::processEvents();
    harness.confirmAnswer = false;
    harness.confirmCalls = 0;
    auto* use = window.findChild<QPushButton*>(
        QStringLiteral("useInAnalysisButton"));
    QVERIFY(use != nullptr);
    QTest::mouseClick(use, Qt::LeftButton);
    QCOMPARE(harness.confirmCalls, 1);
    QCOMPARE(tabs->currentWidget(), design);
    QVERIFY(design->isDirty());
    QCOMPARE(QString::fromStdString(std::string(analysis->geometry()->name())),
             QString::fromStdString(analysisNameBefore));
    QVERIFY(analysis->currentOperatingPoint().has_value());
    QVERIFY(window.close());
  }

  void geometryDesignToInverseAndResultBackToAnalysis() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisWidget(window);
    auto* design = geometryDesignWidget(window);
    auto* inverse = inverseDesignWidget(window);
    auto* tabs = workflowTabs(window);
    QVERIFY(analysis != nullptr);
    QVERIFY(design != nullptr);
    QVERIFY(inverse != nullptr);
    QVERIFY(tabs != nullptr);
    QCOMPARE(tabs->count(), 4);
    QCOMPARE(tabs->currentWidget(), analysis);

    QVERIFY(design->setGeometry(ellipticalGeometry("Inverse source", 120))
                .isOk());
    tabs->setCurrentWidget(design);
    QCoreApplication::processEvents();
    auto* editInverse = window.findChild<QPushButton*>(
        QStringLiteral("editInInverseDesignButton"));
    QVERIFY(editInverse != nullptr);
    QVERIFY(editInverse->isVisible());
    QVERIFY(editInverse->isEnabled());
    QTest::mouseClick(editInverse, Qt::LeftButton);
    QCOMPARE(tabs->currentWidget(), inverse);
    QVERIFY(inverse->hasGeometry());
    QVERIFY(!inverse->isDirty());
    QVERIFY(!inverse->activeModeHasResult());
    QCOMPARE(harness.inverseSetupCalls, 1);
    QVERIFY(harness.inverseSetupAlphaInitial.isEmpty());
    QVERIFY(harness.inverseSetupMachInitial.isEmpty());
    QVERIFY(inverse->cpMachNumber().has_value());
    QCOMPARE(*inverse->cpMachNumber(), 0.2);

    auto* useAnalysis = window.findChild<QPushButton*>(
        QStringLiteral("useInAnalysisButton"));
    QVERIFY(useAnalysis != nullptr);
    QVERIFY(useAnalysis->isVisible());
    QVERIFY(!useAnalysis->isEnabled());

    auto* execute = inverse->findChild<QPushButton*>(
        QStringLiteral("fullInverseExecuteButton"));
    QVERIFY(execute != nullptr);
    QVERIFY(execute->isEnabled());
    QTest::mouseClick(execute, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(execute->isEnabled(), 120000);
    QVERIFY(inverse->activeModeHasResult());
    QVERIFY(useAnalysis->isEnabled());
    QTest::mouseClick(useAnalysis, Qt::LeftButton);
    QCOMPARE(tabs->currentWidget(), analysis);
    QVERIFY(!inverse->isDirty());
    QVERIFY(window.statusBar()->currentMessage().contains(
        QStringLiteral("Inverse result copied to Analysis")));
    QVERIFY(window.close());
  }

  void fullInverseLowLiftExecuteProducesFiniteNose() {
    for (const double lift : {-0.2, -0.1, 0.0, 0.1, 0.2}) {
      QTemporaryDir directory;
      QVERIFY(directory.isValid());
      Harness harness;
      harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
      MainWindow window(harness.dependencies());
      window.show();
      QCoreApplication::processEvents();
      auto* analysis = analysisWidget(window);
      auto* inverse = inverseDesignWidget(window);
      auto* tabs = workflowTabs(window);
      QVERIFY(analysis != nullptr);
      QVERIFY(inverse != nullptr);
      QVERIFY(tabs != nullptr);
      xfoil::AnalysisConfig configuration = analysis->configuration();
      configuration.machNumber = 0.3;
      configuration.viscous = false;
      QVERIFY(analysis->setConfiguration(configuration).isOk());
      QVERIFY(analysis->setNaca("2312").isOk());
      QVERIFY(analysis->generatePanel(xfoil::PanelingOptions{}).isOk());
      analysis->setTarget(xfoil::LiftTarget{lift});
      analysis->analyzeAction()->trigger();
      QTRY_VERIFY_WITH_TIMEOUT(!analysis->isRunning(), 60000);
      QTRY_VERIFY_WITH_TIMEOUT(
          analysis->selectedOperatingPoint().has_value() &&
              analysis->selectedOperatingPoint()->surface.has_value(),
          60000);
      tabs->setCurrentWidget(analysis);
      QCoreApplication::processEvents();
      QTest::mouseClick(
          window.findChild<QPushButton*>(
              QStringLiteral("editInInverseDesignButton")),
          Qt::LeftButton);
      QCOMPARE(tabs->currentWidget(), inverse);

      auto* execute = inverse->findChild<QPushButton*>(
          QStringLiteral("fullInverseExecuteButton"));
      QVERIFY(execute != nullptr);
      QVERIFY(execute->isEnabled());
      QTest::mouseClick(execute, Qt::LeftButton);
      QTRY_VERIFY_WITH_TIMEOUT(execute->isEnabled(), 120000);
      QVERIFY2(inverse->activeModeHasResult(),
               qPrintable(QStringLiteral("CL %1")
                              .arg(lift, 0, 'f', 2)));
      const auto result = inverse->activeExecuteResult();
      QVERIFY(result.has_value());
      const auto coordinates = result->geometry.coordinates();
      QVERIFY(!coordinates.empty());
      double leadingX = 2.0;
      double leadingY = 2.0;
      for (const xfoil::Point2D& point : coordinates) {
        QVERIFY(std::isfinite(point.x));
        QVERIFY(std::isfinite(point.y));
        if (point.x < leadingX) {
          leadingX = point.x;
          leadingY = point.y;
        }
      }
      QVERIFY2(std::abs(leadingX) < 1.0e-2,
               qPrintable(QStringLiteral("CL %1 leading x %2")
                              .arg(lift, 0, 'f', 2)
                              .arg(leadingX)));
      QVERIFY2(std::abs(leadingY) < 2.0e-2,
               qPrintable(QStringLiteral("CL %1 leading y %2")
                              .arg(lift, 0, 'f', 2)
                              .arg(leadingY)));
      QVERIFY(window.close());
    }
  }

  void inverseResultReanalysisCpConversionAcceptsChordRoundoff() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisWidget(window);
    auto* inverse = inverseDesignWidget(window);
    auto* tabs = workflowTabs(window);
    QVERIFY(analysis != nullptr);
    QVERIFY(inverse != nullptr);
    QVERIFY(tabs != nullptr);
    xfoil::AnalysisConfig configuration = analysis->configuration();
    configuration.machNumber = 0.2;
    configuration.viscous = false;
    QVERIFY(analysis->setConfiguration(configuration).isOk());
    configurePoint(*analysis);
    tabs->setCurrentWidget(analysis);
    QCoreApplication::processEvents();
    QTest::mouseClick(
        window.findChild<QPushButton*>(
            QStringLiteral("editInInverseDesignButton")),
        Qt::LeftButton);
    QCOMPARE(tabs->currentWidget(), inverse);

    auto* execute = inverse->findChild<QPushButton*>(
        QStringLiteral("fullInverseExecuteButton"));
    QVERIFY(execute != nullptr);
    QVERIFY(execute->isEnabled());
    QTest::mouseClick(execute, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(execute->isEnabled(), 120000);
    QVERIFY(inverse->activeModeHasResult());

    auto* useAnalysis = window.findChild<QPushButton*>(
        QStringLiteral("useInAnalysisButton"));
    QVERIFY(useAnalysis != nullptr);
    QVERIFY(useAnalysis->isEnabled());
    harness.confirmAnswer = true;
    QTest::mouseClick(useAnalysis, Qt::LeftButton);
    QCOMPARE(tabs->currentWidget(), analysis);

    analysis->setTarget(xfoil::AlphaTarget{xfoil::Degrees{2.0}});
    QVERIFY(analysis->analyzeAction()->isEnabled());
    analysis->analyzeAction()->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!analysis->isRunning(), 60000);
    QTRY_VERIFY_WITH_TIMEOUT(
        analysis->selectedOperatingPoint().has_value() &&
            analysis->selectedOperatingPoint()->surface.has_value(),
        60000);

    harness.confirmAnswer = true;
    tabs->setCurrentWidget(inverse);
    QCoreApplication::processEvents();
    auto* create = inverse->findChild<QPushButton*>(
        QStringLiteral("fullInverseCreateCpFromAnalysisButton"));
    QVERIFY(create != nullptr);
    acceptOperatingPointPicker(0);
    QTest::mouseClick(create, Qt::LeftButton);
    QVERIFY2(harness.errors.isEmpty(),
             qPrintable(harness.errors.join(QStringLiteral("; "))));
    QVERIFY(!inverse->isDirty());
    QVERIFY(window.statusBar()->currentMessage().contains(
        QStringLiteral("new Current / Target")));
    QVERIFY(window.close());
  }

  void analysisCpOperatingPointPickerSeedsFullCurrentAndTarget() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisWidget(window);
    auto* inverse = inverseDesignWidget(window);
    auto* tabs = workflowTabs(window);
    QVERIFY(analysis != nullptr);
    QVERIFY(inverse != nullptr);
    QVERIFY(tabs != nullptr);
    xfoil::AnalysisConfig configuration = analysis->configuration();
    configuration.machNumber = 0.2;
    configuration.viscous = false;
    QVERIFY(analysis->setConfiguration(configuration).isOk());
    configurePoint(*analysis);
    tabs->setCurrentWidget(analysis);
    QCoreApplication::processEvents();
    QTest::mouseClick(
        window.findChild<QPushButton*>(
            QStringLiteral("editInInverseDesignButton")),
        Qt::LeftButton);
    QCOMPARE(tabs->currentWidget(), inverse);

    auto* create = inverse->findChild<QPushButton*>(
        QStringLiteral("fullInverseCreateCpFromAnalysisButton"));
    QVERIFY(create != nullptr);
    acceptOperatingPointPicker(0);
    QTest::mouseClick(create, Qt::LeftButton);
    QVERIFY2(harness.errors.isEmpty(),
             qPrintable(harness.errors.join(QStringLiteral("; "))));
    QVERIFY(!inverse->hasLocalCpDraft());
    QVERIFY(!inverse->isDirty());
    QVERIFY(window.statusBar()->currentMessage().contains(
        QStringLiteral("new Current / Target")));
    QVERIFY(window.close());
  }

  void analysisCpOperatingPointPickerSelectsAmongAvailableResults() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisWidget(window);
    auto* inverse = inverseDesignWidget(window);
    auto* tabs = workflowTabs(window);
    QVERIFY(analysis != nullptr);
    QVERIFY(inverse != nullptr);
    QVERIFY(tabs != nullptr);
    xfoil::AnalysisConfig configuration = analysis->configuration();
    configuration.machNumber = 0.2;
    configuration.viscous = false;
    QVERIFY(analysis->setConfiguration(configuration).isOk());
    QVERIFY(analysis->setNaca("2412").isOk());
    QVERIFY(analysis->generatePanel(xfoil::PanelingOptions{}).isOk());
    analysis->setSequence(xfoil::AlphaSequence{xfoil::Degrees{0.0},
                                               xfoil::Degrees{6.0},
                                               xfoil::Degrees{2.0}});
    QVERIFY(analysis->analyzeAction()->isEnabled());
    analysis->analyzeAction()->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!analysis->isRunning(), 60000);
    QTRY_VERIFY_WITH_TIMEOUT(analysis->operatingPoints().size() >= 2, 60000);
    const std::vector<xfoil::OperatingPointData> points =
        analysis->operatingPoints();
    QVERIFY(points.size() >= 2);
    const auto selected = analysis->selectedOperatingPoint();
    QVERIFY(selected.has_value());
    int chosenIndex = -1;
    for (int index = 0; index < static_cast<int>(points.size()); ++index) {
      if (points[static_cast<std::size_t>(index)].alpha.value !=
          selected->alpha.value) {
        chosenIndex = index;
        break;
      }
    }
    QVERIFY(chosenIndex >= 0);
    const xfoil::OperatingPointData& chosen =
        points[static_cast<std::size_t>(chosenIndex)];

    auto sample = [](const xfoil::SurfaceDistribution& surface) {
      std::size_t leadingEdge = 0;
      for (std::size_t index = 0; index < surface.x.size(); ++index) {
        if (surface.x[index] < surface.x[leadingEdge]) {
          leadingEdge = index;
        }
      }
      std::size_t node = 0;
      double closest = std::numeric_limits<double>::max();
      for (std::size_t index = 0; index <= leadingEdge; ++index) {
        const double distance = std::abs(surface.x[index] - 0.5);
        if (distance < closest) {
          closest = distance;
          node = index;
        }
      }
      return std::pair<double, double>{surface.x[node], surface.cp[node]};
    };
    const auto [chosenX, chosenCp] = sample(*chosen.surface);
    const auto [otherX, otherCp] = sample(*selected->surface);
    QVERIFY(std::abs(chosenX - otherX) < 1.0e-9);
    QVERIFY(std::abs(chosenCp - otherCp) > 0.05);

    tabs->setCurrentWidget(analysis);
    QCoreApplication::processEvents();
    QTest::mouseClick(
        window.findChild<QPushButton*>(
            QStringLiteral("editInInverseDesignButton")),
        Qt::LeftButton);
    QCOMPARE(tabs->currentWidget(), inverse);

    auto* create = inverse->findChild<QPushButton*>(
        QStringLiteral("fullInverseCreateCpFromAnalysisButton"));
    QVERIFY(create != nullptr);
    acceptOperatingPointPicker(chosenIndex);
    QTest::mouseClick(create, Qt::LeftButton);
    QVERIFY2(harness.errors.isEmpty(),
             qPrintable(harness.errors.join(QStringLiteral("; "))));
    QVERIFY(!inverse->hasLocalCpDraft());
    QVERIFY(!inverse->isDirty());
    QVERIFY(window.statusBar()->currentMessage().contains(
        QStringLiteral("new Current / Target")));
    QVERIFY(window.statusBar()->currentMessage().contains(
        QStringLiteral("alpha %1").arg(chosen.alpha.value, 0, 'f', 3)));

    // Reopening the picker must preselect the last chosen point, not the
    // still-selected Analysis point.
    int preselected = -1;
    acceptOperatingPointPicker(chosenIndex, &preselected);
    QTest::mouseClick(create, Qt::LeftButton);
    QCOMPARE(preselected, chosenIndex);
    QVERIFY2(harness.errors.isEmpty(),
             qPrintable(harness.errors.join(QStringLiteral("; "))));

    auto* plotView =
        inverse->findChild<QWidget*>(QStringLiteral("fullInverseCpView"));
    QVERIFY(plotView != nullptr);
    auto* plot = plotView->findChild<QCustomPlot*>(
        QStringLiteral("inverseCpDistributionPlot"));
    QVERIFY(plot != nullptr);
    auto* current = plot->findChild<QCPGraph*>(
        QStringLiteral("inverseCpCurrentUpperGraph"));
    auto* target = plot->findChild<QCPGraph*>(
        QStringLiteral("inverseCpTargetUpperGraph"));
    QVERIFY(current != nullptr);
    QVERIFY(target != nullptr);
    double value = 0.0;
    double key = 0.0;
    double best = std::numeric_limits<double>::max();
    const auto data = current->data();
    for (int index = 0; index < current->dataCount(); ++index) {
      const double distance = std::abs(data->at(index)->key - chosenX);
      if (distance < best) {
        best = distance;
        key = data->at(index)->key;
        value = data->at(index)->value;
      }
    }
    QVERIFY(best < 0.01);
    QVERIFY(std::abs(value + chosenCp) < 0.03);
    bool targetFound = false;
    double targetValue = 0.0;
    const auto targetData = target->data();
    for (int index = 0; index < target->dataCount(); ++index) {
      if (std::abs(targetData->at(index)->key - key) < 1.0e-12) {
        targetFound = true;
        targetValue = targetData->at(index)->value;
        break;
      }
    }
    QVERIFY(targetFound);
    QVERIFY(std::abs(targetValue - value) < 1.0e-9);
    QVERIFY(window.close());
  }

  void analysisCpEditFarFromStagnationApplies() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisWidget(window);
    auto* inverse = inverseDesignWidget(window);
    auto* tabs = workflowTabs(window);
    QVERIFY(analysis != nullptr);
    QVERIFY(inverse != nullptr);
    QVERIFY(tabs != nullptr);
    xfoil::AnalysisConfig configuration = analysis->configuration();
    configuration.machNumber = 0.2;
    configuration.viscous = false;
    QVERIFY(analysis->setConfiguration(configuration).isOk());
    configurePoint(*analysis);
    tabs->setCurrentWidget(analysis);
    QCoreApplication::processEvents();
    QTest::mouseClick(
        window.findChild<QPushButton*>(
            QStringLiteral("editInInverseDesignButton")),
        Qt::LeftButton);
    QCOMPARE(tabs->currentWidget(), inverse);

    auto* edit = inverse->findChild<QPushButton*>(
        QStringLiteral("fullInverseEditCpTargetButton"));
    QVERIFY(edit != nullptr);
    QTest::mouseClick(edit, Qt::LeftButton);
    QCoreApplication::processEvents();

    auto* plotView =
        inverse->findChild<QWidget*>(QStringLiteral("fullInverseCpView"));
    QVERIFY(plotView != nullptr);
    auto* plot = plotView->findChild<QCustomPlot*>(
        QStringLiteral("inverseCpDistributionPlot"));
    QVERIFY(plot != nullptr);
    auto* target = plot->findChild<QCPGraph*>(
        QStringLiteral("inverseCpTargetUpperGraph"));
    QVERIFY(target != nullptr);
    const auto data = target->data();
    int index = 0;
    double closest = std::numeric_limits<double>::max();
    for (int candidate = 0; candidate < target->dataCount(); ++candidate) {
      const double distance = std::abs(data->at(candidate)->key - 0.7);
      if (distance < closest) {
        closest = distance;
        index = candidate;
      }
    }
    QVERIFY(closest < 0.1);
    const QPoint sample(
        static_cast<int>(plot->xAxis->coordToPixel(data->at(index)->key)),
        static_cast<int>(plot->yAxis->coordToPixel(data->at(index)->value)));
    QTest::mouseClick(plot, Qt::LeftButton, Qt::ControlModifier, sample);
    QCoreApplication::processEvents();
    const QPoint moved(sample.x(), sample.y() - 25);
    QTest::mousePress(plot, Qt::LeftButton, Qt::NoModifier, sample);
    QTest::mouseMove(plot, moved, 10);
    QTest::mouseRelease(plot, Qt::LeftButton, Qt::NoModifier, moved);
    QCoreApplication::processEvents();

    auto* apply = inverse->findChild<QPushButton*>(
        QStringLiteral("fullInverseApplyCpTargetButton"));
    QVERIFY(apply != nullptr);
    QVERIFY(apply->isEnabled());
    QTest::mouseClick(apply, Qt::LeftButton);
    QCoreApplication::processEvents();
    QVERIFY(inverse->findChild<QLabel*>(
                QStringLiteral("fullInverseStatusLabel")) == nullptr);
    QVERIFY(inverse->isDirty());
    QVERIFY(window.close());
  }

  void analysisToInverseFullCurrentUsesTransferredAlpha() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisWidget(window);
    auto* inverse = inverseDesignWidget(window);
    auto* tabs = workflowTabs(window);
    QVERIFY(analysis != nullptr);
    QVERIFY(inverse != nullptr);
    QVERIFY(tabs != nullptr);
    xfoil::AnalysisConfig configuration = analysis->configuration();
    configuration.machNumber = 0.3;
    configuration.viscous = false;
    QVERIFY(analysis->setConfiguration(configuration).isOk());
    configurePoint(*analysis);  // alpha 2
    const auto point = analysis->selectedOperatingPoint();
    QVERIFY(point.has_value());
    QVERIFY(point->surface.has_value());
    const xfoil::SurfaceDistribution& surface = *point->surface;
    std::size_t leadingEdge = 0;
    for (std::size_t index = 0; index < surface.x.size(); ++index) {
      if (surface.x[index] < surface.x[leadingEdge]) {
        leadingEdge = index;
      }
    }
    std::size_t node = 0;
    double closest = std::numeric_limits<double>::max();
    for (std::size_t index = 0; index <= leadingEdge; ++index) {
      const double distance = std::abs(surface.x[index] - 0.5);
      if (distance < closest) {
        closest = distance;
        node = index;
      }
    }
    const double nodeX = surface.x[node];
    const double nodeCp = surface.cp[node];

    QCOMPARE(tabs->currentWidget(), analysis);
    QTest::mouseClick(
        window.findChild<QPushButton*>(
            QStringLiteral("editInInverseDesignButton")),
        Qt::LeftButton);
    QCOMPARE(tabs->currentWidget(), inverse);
    QVERIFY(inverse->hasGeometry());

    // The plain Analysis transfer must seed the Full operating state with the
    // selected alpha, so the Full current Cp follows the Analysis point rather
    // than the canonical default (alpha 0).
    auto* plotView =
        inverse->findChild<QWidget*>(QStringLiteral("fullInverseCpView"));
    QVERIFY(plotView != nullptr);
    auto* plot = plotView->findChild<QCustomPlot*>(
        QStringLiteral("inverseCpDistributionPlot"));
    QVERIFY(plot != nullptr);
    auto* current = plot->findChild<QCPGraph*>(
        QStringLiteral("inverseCpCurrentUpperGraph"));
    auto* target = plot->findChild<QCPGraph*>(
        QStringLiteral("inverseCpTargetUpperGraph"));
    QVERIFY(current != nullptr);
    QVERIFY(target != nullptr);
    double value = 0.0;
    double key = 0.0;
    double best = std::numeric_limits<double>::max();
    const auto data = current->data();
    for (int index = 0; index < current->dataCount(); ++index) {
      const double distance = std::abs(data->at(index)->key - nodeX);
      if (distance < best) {
        best = distance;
        key = data->at(index)->key;
        value = data->at(index)->value;
      }
    }
    QVERIFY(best < 0.01);
    // Visible y is -Cp. At alpha 2 this is close to the Analysis Cp; the old
    // alpha-0 default was about 0.10 lower in magnitude.
    QVERIFY(std::abs(value + nodeCp) < 0.03);
    // The initial Analysis-Cp seed makes Current and the initial Target the
    // same distribution, and the seeded state is clean.
    bool targetFound = false;
    double targetValue = 0.0;
    const auto targetData = target->data();
    for (int index = 0; index < target->dataCount(); ++index) {
      if (std::abs(targetData->at(index)->key - key) < 1.0e-12) {
        targetFound = true;
        targetValue = targetData->at(index)->value;
        break;
      }
    }
    QVERIFY(targetFound);
    QVERIFY(std::abs(targetValue - value) < 1.0e-9);
    QVERIFY(!inverse->isDirty());
    QVERIFY(window.close());
  }

  void analysisCpViscousTransferChoices() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisWidget(window);
    auto* inverse = inverseDesignWidget(window);
    auto* tabs = workflowTabs(window);
    QVERIFY(analysis != nullptr);
    QVERIFY(inverse != nullptr);
    QVERIFY(tabs != nullptr);
    xfoil::AnalysisConfig configuration = analysis->configuration();
    configuration.viscous = true;
    configuration.machNumber = 0.0;
    configuration.reynoldsNumber = 100000.0;
    QVERIFY(analysis->setConfiguration(configuration).isOk());
    configurePoint(*analysis);
    const auto point = analysis->selectedOperatingPoint();
    QVERIFY(point.has_value());
    QVERIFY(point->surface.has_value());
    QCOMPARE(point->surface->kind,
             xfoil::SurfaceDistributionKind::viscous);
    tabs->setCurrentWidget(analysis);
    QCoreApplication::processEvents();
    // The initial Analysis -> Inverse transfer also asks for the viscous mode.
    harness.viscousDialogNames.clear();
    QTest::mouseClick(
        window.findChild<QPushButton*>(
            QStringLiteral("editInInverseDesignButton")),
        Qt::LeftButton);
    QCOMPARE(tabs->currentWidget(), inverse);
    QCOMPARE(harness.viscousDialogNames,
             QStringList{QStringLiteral("inverseCpViscousDialog")});

    auto* create = inverse->findChild<QPushButton*>(
        QStringLiteral("fullInverseCreateCpFromAnalysisButton"));
    QVERIFY(create != nullptr);

    harness.viscousChoice = MainWindow::ViscousCpTransferChoice::cancel;
    harness.viscousDialogNames.clear();
    acceptOperatingPointPicker(0);
    QTest::mouseClick(create, Qt::LeftButton);
    QCOMPARE(harness.viscousDialogNames,
             QStringList{QStringLiteral("inverseCpViscousDialog")});
    QCOMPARE(window.statusBar()->currentMessage(),
             QStringLiteral("Transfer cancelled"));
    QVERIFY(!inverse->hasLocalCpDraft());
    QVERIFY(!inverse->isDirty());

    harness.viscousChoice =
        MainWindow::ViscousCpTransferChoice::currentQspec;
    harness.viscousDialogNames.clear();
    acceptOperatingPointPicker(0);
    QTest::mouseClick(create, Qt::LeftButton);
    QCOMPARE(harness.viscousDialogNames,
             QStringList{QStringLiteral("inverseCpViscousDialog")});
    QVERIFY(!inverse->hasLocalCpDraft());
    QVERIFY(!inverse->isDirty());
    QVERIFY(window.statusBar()->currentMessage().contains(
        QStringLiteral("new Current / Target")));

    harness.viscousChoice =
        MainWindow::ViscousCpTransferChoice::viscousCp;
    harness.viscousDialogNames.clear();
    acceptOperatingPointPicker(0);
    QTest::mouseClick(create, Qt::LeftButton);
    QCOMPARE(harness.viscousDialogNames,
             QStringList{QStringLiteral("inverseCpViscousDialog")});
    QVERIFY(!inverse->hasLocalCpDraft());
    QVERIFY(!inverse->isDirty());
    QVERIFY(window.statusBar()->currentMessage().contains(
        QStringLiteral("new Current / Target")));

    // The viscous-Cp choice must make the viscous surface the target.
    const xfoil::SurfaceDistribution& surface = *point->surface;
    std::size_t leadingEdge = 0;
    for (std::size_t index = 0; index < surface.x.size(); ++index) {
      if (surface.x[index] < surface.x[leadingEdge]) {
        leadingEdge = index;
      }
    }
    std::size_t node = 0;
    double closest = std::numeric_limits<double>::max();
    for (std::size_t index = 0; index <= leadingEdge; ++index) {
      const double distance = std::abs(surface.x[index] - 0.5);
      if (distance < closest) {
        closest = distance;
        node = index;
      }
    }
    const double nodeX = surface.x[node];
    const double nodeCp = surface.cp[node];
    auto* plotView =
        inverse->findChild<QWidget*>(QStringLiteral("fullInverseCpView"));
    QVERIFY(plotView != nullptr);
    auto* plot = plotView->findChild<QCustomPlot*>(
        QStringLiteral("inverseCpDistributionPlot"));
    QVERIFY(plot != nullptr);
    auto* current = plot->findChild<QCPGraph*>(
        QStringLiteral("inverseCpCurrentUpperGraph"));
    auto* target = plot->findChild<QCPGraph*>(
        QStringLiteral("inverseCpTargetUpperGraph"));
    QVERIFY(current != nullptr);
    QVERIFY(target != nullptr);
    double value = 0.0;
    double best = std::numeric_limits<double>::max();
    const auto data = target->data();
    for (int index = 0; index < target->dataCount(); ++index) {
      const double distance = std::abs(data->at(index)->key - nodeX);
      if (distance < best) {
        best = distance;
        value = data->at(index)->value;
      }
    }
    QVERIFY(best < 0.01);
    QVERIFY(std::abs(value + nodeCp) < 0.03);
    auto* fullLegend = inverse->findChild<QLabel*>(
        QStringLiteral("fullInverseCpLegend"));
    QVERIFY(fullLegend != nullptr);
    QVERIFY(fullLegend->text().contains(QStringLiteral("Upper")));
    QVERIFY(!fullLegend->text().contains(QStringLiteral("solid")));
    QVERIFY(current->pen().widthF() > target->pen().widthF());
    auto* fullOverlay = plotView->findChild<QWidget*>(
        QStringLiteral("inverseCpViscousLegend"));
    QVERIFY(fullOverlay != nullptr);
    QVERIFY(fullOverlay->isVisible());
    QVERIFY(fullOverlay->accessibleName().contains(
        QStringLiteral("Viscous Cp")));
    QVERIFY(fullOverlay->sizeHint().height() > 0);

    // The same transferred viscous Cp is the Selected-region editing basis
    // and must be visible there as the thin target curve.
    inverse->setCurrentMode(xfoil::gui::InverseDesignMode::mixedInverse);
    auto* mixedView =
        inverse->findChild<QWidget*>(QStringLiteral("mixedInverseCpView"));
    QVERIFY(mixedView != nullptr);
    auto* mixedPlot = mixedView->findChild<QCustomPlot*>(
        QStringLiteral("inverseCpDistributionPlot"));
    QVERIFY(mixedPlot != nullptr);
    auto* mixedTarget = mixedPlot->findChild<QCPGraph*>(
        QStringLiteral("inverseCpTargetUpperGraph"));
    QVERIFY(mixedTarget != nullptr);
    double mixedValue = 0.0;
    double mixedBest = std::numeric_limits<double>::max();
    const auto mixedData = mixedTarget->data();
    for (int index = 0; index < mixedTarget->dataCount(); ++index) {
      const double distance = std::abs(mixedData->at(index)->key - nodeX);
      if (distance < mixedBest) {
        mixedBest = distance;
        mixedValue = mixedData->at(index)->value;
      }
    }
    QVERIFY(mixedBest < 0.01);
    QVERIFY(std::abs(mixedValue + nodeCp) < 0.03);
    auto* mixedLegend = inverse->findChild<QLabel*>(
        QStringLiteral("mixedInverseCpLegend"));
    QVERIFY(mixedLegend != nullptr);
    QVERIFY(mixedLegend->text().contains(QStringLiteral("Upper")));
    QVERIFY(!mixedLegend->text().contains(QStringLiteral("dashed")));
    auto* mixedOverlay = mixedView->findChild<QWidget*>(
        QStringLiteral("inverseCpViscousLegend"));
    QVERIFY(mixedOverlay != nullptr);
    QVERIFY(mixedOverlay->isVisible());
    QVERIFY(mixedOverlay->accessibleName().contains(
        QStringLiteral("Viscous Cp")));
    auto* mixedGeometry = inverse->findChild<QWidget*>(
        QStringLiteral("mixedInverseGeometryView"));
    QVERIFY(mixedGeometry != nullptr);
    auto* mixedGeometryPlot = mixedGeometry->findChild<QCustomPlot*>(
        QStringLiteral("geometryDesignPlot"));
    QVERIFY(mixedGeometryPlot != nullptr);
    auto* mixedSource = mixedGeometryPlot->findChild<QCPCurve*>(
        QStringLiteral("sourceGeometryContour"));
    QVERIFY(mixedSource != nullptr);
    QVERIFY(mixedSource->visible());
    QVERIFY(mixedSource->dataCount() > 0);
    QCOMPARE(mixedSource->layer()->name(), QStringLiteral("sourceOverlay"));
    inverse->setCurrentMode(xfoil::gui::InverseDesignMode::fullInverse);
    QVERIFY(window.close());
  }

  void busyAnalysisRejectsTransferWithoutMutation() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    QCoreApplication::processEvents();
    auto* analysis = analysisWidget(window);
    auto* design = geometryDesignWidget(window);
    auto* tabs = workflowTabs(window);
    QVERIFY(analysis != nullptr);
    QVERIFY(design != nullptr);
    QVERIFY(tabs != nullptr);
    configureLongRun(*analysis);
    QVERIFY(design->setGeometry(*analysis->geometry()).isOk());
    QVERIFY(design->setName("Busy transfer").isOk());
    QVERIFY(design->isDirty());

    analysis->analyzeAction()->trigger();
    QVERIFY(analysis->isRunning());
    tabs->setCurrentWidget(design);
    QCoreApplication::processEvents();
    auto* use = window.findChild<QPushButton*>(
        QStringLiteral("useInAnalysisButton"));
    QVERIFY(use != nullptr);
    QVERIFY(!use->isEnabled());
    QVERIFY(harness.errors.isEmpty());
    QVERIFY(design->isDirty());
    QVERIFY(analysis->isRunning());

    QSignalSpy cancelled(analysis, &XFoilAnalysisWidget::analysisCancelled);
    analysis->cancelAction()->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(cancelled.count() == 1, 30000);
    QVERIFY(window.close());
  }

  void applicationIconIsEmbeddedAndLoadable() {
    QFile resource(QStringLiteral(":/xfoil-next/xfoil-next-icon.png"));
    QVERIFY(resource.open(QIODevice::ReadOnly));
    QVERIFY(resource.size() > 0);
    QCOMPARE(resource.read(8), QByteArray("\x89PNG\r\n\x1a\n", 8));

    const QString previousDirectory = QDir::currentPath();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir::setCurrent(directory.path()));
    const QIcon icon = xfoil::gui::app::applicationIcon();
    QVERIFY(QDir::setCurrent(previousDirectory));
    QVERIFY(!icon.isNull());
    QVERIFY(!icon.availableSizes().isEmpty());
  }

  void applicationIconCanBeAppliedToQApplication() {
    const QIcon previous = qApp->windowIcon();
    qApp->setWindowIcon(QIcon());
    qApp->setWindowIcon(xfoil::gui::app::applicationIcon());
    QVERIFY(!qApp->windowIcon().isNull());
    qApp->setWindowIcon(previous);
  }

  void applicationIconHasWhiteInteriorAndTransparentOutside() {
    const QImage image(QStringLiteral(":/xfoil-next/xfoil-next-icon.png"));
    QVERIFY(!image.isNull());
    QCOMPARE(image.size(), QSize(512, 512));
    QVERIFY(image.hasAlphaChannel());
    const QPoint corners[] = {{0, 0}, {511, 0}, {0, 511}, {511, 511}};
    for (const QPoint& point : corners) {
      QCOMPARE(qAlpha(image.pixel(point)), 0);
    }
    QCOMPARE(qAlpha(image.pixel(0, 256)), 0);
    QCOMPARE(qAlpha(image.pixel(511, 256)), 0);
    const QColor centre = image.pixelColor(256, 256);
    QVERIFY(centre.alpha() >= 230);
    QVERIFY(centre.red() >= 250);
    QVERIFY(centre.green() >= 250);
    QVERIFY(centre.blue() >= 250);
    int transparent = 0;
    int white = 0;
    int blue = 0;
    int black = 0;
    for (int y = 0; y < image.height(); ++y) {
      for (int x = 0; x < image.width(); ++x) {
        const QColor colour = image.pixelColor(x, y);
        if (colour.alpha() == 0) {
          ++transparent;
        } else if (colour.alpha() >= 230 && colour.red() >= 250 &&
                   colour.green() >= 250 && colour.blue() >= 250) {
          ++white;
        } else if (colour.blue() > 80 && colour.red() < 80 &&
                   colour.green() < 80) {
          ++blue;
        } else if (colour.red() < 50 && colour.green() < 50 &&
                   colour.blue() < 50) {
          ++black;
        }
      }
    }
    const int total = image.width() * image.height();
    QVERIFY(transparent > total / 100);
    QVERIFY(white > total / 20);
    QVERIFY(blue > 0);
    QVERIFY(black > 0);
  }

  void polarImportAndComparisonExportUseAppAdapter() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    harness.openPath =
        QFileInfo(QStringLiteral(
                      "tests/data/xfoil-6.996/s11/canonical-base.pol"))
            .absoluteFilePath();
    harness.savePath = directory.filePath(QStringLiteral("output"));
    MainWindow window(harness.dependencies());
    auto* widget = analysisWidget(window);
    QVERIFY(widget != nullptr);

    QVERIFY(!window.findChild<QAction*>("exportCurrentPolarAction")->isEnabled());
    QVERIFY(!window.findChild<QAction*>("exportComparisonPolarAction")->isEnabled());
    window.findChild<QAction*>("importPolarAction")->trigger();
    QVERIFY2(harness.errors.empty(),
             harness.errors.join(QStringLiteral("; ")).toUtf8().constData());
    QCOMPARE(widget->findChild<QListWidget*>("polarListView")->count(), 1);
    QVERIFY(window.findChild<QAction*>("exportComparisonPolarAction")->isEnabled());

    window.findChild<QAction*>("exportComparisonPolarAction")->trigger();
    QVERIFY2(harness.errors.empty(),
             harness.errors.join(QStringLiteral("; ")).toUtf8().constData());
    QVERIFY(harness.lastSuggested.endsWith(QStringLiteral(".pol")));
    const QString saved = readText(harness.savePath + QStringLiteral(".pol"));
    QVERIFY(saved.contains(QStringLiteral("Calculated polar for: NACA 0012")));

    harness.savePath = directory.filePath(QStringLiteral("upper.POL"));
    window.findChild<QAction*>("exportComparisonPolarAction")->trigger();
    QVERIFY2(harness.errors.empty(),
             harness.errors.join(QStringLiteral("; ")).toUtf8().constData());
    QVERIFY(harness.lastSuggested.endsWith(QStringLiteral(".pol")));
    QVERIFY(QFile::exists(harness.savePath));

    harness.savePath = directory.filePath(QStringLiteral("foreign.txt"));
    window.findChild<QAction*>("exportComparisonPolarAction")->trigger();
    QVERIFY2(harness.errors.empty(),
             harness.errors.join(QStringLiteral("; ")).toUtf8().constData());
    QVERIFY(QFile::exists(harness.savePath + QStringLiteral(".pol")));
    QVERIFY(window.close());
  }

  void cpAndPlotExportsWriteOwningBytes() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    auto* widget = analysisWidget(window);
    QVERIFY(widget != nullptr);
    QVERIFY(widget->setNaca("0012").isOk());
    xfoil::PanelingOptions paneling;
    paneling.panelCount = 80;
    QVERIFY(widget->generatePanel(paneling).isOk());
    xfoil::AnalysisConfig config;
    config.viscous = false;
    config.maximumIterations = 50;
    QVERIFY(widget->setConfiguration(config).isOk());
    widget->setTarget(xfoil::LiftTarget{0.5});
    widget->analyze();
    QTRY_VERIFY_WITH_TIMEOUT(!widget->isRunning(), 30000);
    QTRY_VERIFY_WITH_TIMEOUT(
        window.findChild<QAction*>("exportCpAction")->isEnabled(), 5000);

    harness.savePath = directory.filePath(QStringLiteral("out_cp"));
    window.findChild<QAction*>("exportCpAction")->trigger();
    QVERIFY2(harness.errors.empty(),
             harness.errors.join(QStringLiteral("; ")).toUtf8().constData());
    QVERIFY(harness.lastSuggested.endsWith(QStringLiteral(".cp")));
    QVERIFY(harness.lastSuggested.startsWith(QStringLiteral("NACA 0012")));
    const QString cp = readText(harness.savePath + QStringLiteral(".cp"));
    QVERIFY(cp.startsWith(QStringLiteral("#      x          Cp")));

    harness.savePath = directory.filePath(QStringLiteral("out_cp.CP"));
    window.findChild<QAction*>("exportCpAction")->trigger();
    QVERIFY2(harness.errors.empty(),
             harness.errors.join(QStringLiteral("; ")).toUtf8().constData());
    QVERIFY(QFile::exists(harness.savePath));

    harness.savePath = directory.filePath(QStringLiteral("out_cp.txt"));
    window.findChild<QAction*>("exportCpAction")->trigger();
    QVERIFY2(harness.errors.empty(),
             harness.errors.join(QStringLiteral("; ")).toUtf8().constData());
    QVERIFY(QFile::exists(harness.savePath + QStringLiteral(".cp")));

    harness.savePath = directory.filePath(QStringLiteral("plot.png"));
    window.findChild<QAction*>("exportPlotPngAction")->trigger();
    QVERIFY2(harness.errors.empty(),
             harness.errors.join(QStringLiteral("; ")).toUtf8().constData());
    QFile png(harness.savePath);
    QVERIFY(png.open(QIODevice::ReadOnly));
    QVERIFY(png.readAll().startsWith("\x89PNG\r\n\x1a\n"));

    harness.savePath = directory.filePath(QStringLiteral("plot.pdf"));
    window.findChild<QAction*>("exportPlotPdfAction")->trigger();
    QVERIFY2(harness.errors.empty(),
             harness.errors.join(QStringLiteral("; ")).toUtf8().constData());
    QFile pdf(harness.savePath);
    QVERIFY(pdf.open(QIODevice::ReadOnly));
    const QByteArray pdfBytes = pdf.readAll();
    QVERIFY(pdfBytes.startsWith("%PDF"));
    QVERIFY(!pdfBytes.contains("C:\\Users"));
    QVERIFY(!pdfBytes.contains("/local/"));
    QVERIFY(!pdfBytes.contains("g6d-accept"));

    harness.savePath = directory.filePath(QStringLiteral("plot.svg"));
    window.findChild<QAction*>("exportPlotSvgAction")->trigger();
    QVERIFY2(harness.errors.empty(),
             harness.errors.join(QStringLiteral("; ")).toUtf8().constData());
    const QString svg = readText(harness.savePath);
    QVERIFY(svg.contains(QStringLiteral("<svg")));
    QVERIFY(!svg.contains(QStringLiteral("<image")));
    QVERIFY(!svg.contains(QStringLiteral("C:\\Users")));
    QVERIFY(!svg.contains(QStringLiteral("/local/")));
    QVERIFY(!svg.contains(QStringLiteral("g6d-accept")));
    QVERIFY(window.close());
  }

  void loadAirfoilNormalizesClockwiseAndCancelRestoresSource() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    harness.openPath = directory.filePath(QStringLiteral("clockwise.dat"));
    QVERIFY(writeText(harness.openPath,
                      "clockwise\n"
                      "1.0 0.0\n"
                      "0.5 -0.08\n"
                      "0.0 0.0\n"
                      "0.5 0.08\n"
                      "1.0 0.0\n"));
    MainWindow window(harness.dependencies());
    auto* widget = analysisWidget(window);
    QVERIFY(widget != nullptr);
    QSignalSpy started(widget, &XFoilAnalysisWidget::analysisStarted);

    window.findChild<QAction*>("loadAirfoilAction")->trigger();
    QVERIFY2(harness.errors.empty(),
             harness.errors.join(QStringLiteral("; ")).toUtf8().constData());
    QCOMPARE(started.count(), 0);
    QVERIFY(widget->geometry().has_value());
    QCOMPARE(QString::fromStdString(std::string(widget->geometry()->name())),
             QStringLiteral("clockwise"));
    QVERIFY(widget->panelGeometry().has_value());
    QVERIFY(widget->isReadyToAnalyze());
    auto* notice =
        widget->findChild<QLabel*>("geometryImportNoticeLabel");
    QVERIFY(notice != nullptr);
    QVERIFY(!notice->isHidden());
    QCOMPARE(widget->geometry()->coordinates()[1].y, 0.08);

    QVERIFY(widget->setNaca("0012").isOk());
    QVERIFY(notice->isHidden());
    QVERIFY(widget->findChild<QRadioButton*>("geometryNacaRadio")
                ->isChecked());
    harness.openPath.clear();
    QTest::mouseClick(
        widget->findChild<QRadioButton*>("geometryImportRadio"),
        Qt::LeftButton);
    QVERIFY(widget->findChild<QRadioButton*>("geometryNacaRadio")
                ->isChecked());
    QVERIFY(!widget->findChild<QRadioButton*>("geometryImportRadio")
                 ->isChecked());
    QCOMPARE(QString::fromStdString(std::string(widget->geometry()->name())),
             QStringLiteral("NACA 0012"));

    const QString beforeName =
        QString::fromStdString(std::string(widget->geometry()->name()));
    harness.openPath = directory.filePath(QStringLiteral("degenerate.dat"));
    QVERIFY(writeText(harness.openPath,
                      "degenerate\n"
                      "0.0 0.0\n"
                      "0.5 0.0\n"
                      "1.0 0.0\n"));
    harness.errors.clear();
    window.findChild<QAction*>("loadAirfoilAction")->trigger();
    QVERIFY(!harness.errors.isEmpty());
    QCOMPARE(QString::fromStdString(std::string(widget->geometry()->name())),
             beforeName);
    QVERIFY(notice->isHidden());
    QVERIFY(widget->panelGeometry().has_value());
    QVERIFY(window.close());
  }

  void importRadioUsesSameDialogProvider() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    harness.openPath = directory.filePath(QStringLiteral("radio.dat"));
    QVERIFY(writeText(harness.openPath,
                      "radio\n"
                      "1.0 0.0\n"
                      "0.5 0.08\n"
                      "0.0 0.0\n"
                      "0.5 -0.08\n"
                      "1.0 0.0\n"));
    MainWindow window(harness.dependencies());
    auto* widget = analysisWidget(window);
    QVERIFY(widget != nullptr);
    QVERIFY(widget->setNaca("0012").isOk());
    harness.chooseCalls = 0;

    QTest::mouseClick(
        widget->findChild<QRadioButton*>("geometryImportRadio"),
        Qt::LeftButton);
    QCOMPARE(harness.chooseCalls, 1);
    QVERIFY(harness.errors.isEmpty());
    QCOMPARE(QString::fromStdString(std::string(widget->geometry()->name())),
             QStringLiteral("radio"));
    QVERIFY(widget->findChild<QRadioButton*>("geometryImportRadio")
                ->isChecked());
    harness.chooseCalls = 0;
    QTest::mouseClick(
        widget->findChild<QPushButton*>("loadAirfoilButton"),
        Qt::LeftButton);
    QCOMPARE(harness.chooseCalls, 1);
    QVERIFY(harness.errors.isEmpty());
    QVERIFY(window.close());
  }

  void openSaveExportAndAboutUseExistingContracts() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    harness.openPath = writeDiamond(directory, "input.dat");
    harness.savePath = directory.filePath(QStringLiteral("saved.dat"));
    QVERIFY(!harness.openPath.isEmpty());
    MainWindow window(harness.dependencies());
    auto* widget = analysisWidget(window);
    QVERIFY(widget != nullptr);

    window.findChild<QAction*>("loadAirfoilAction")->trigger();
    QVERIFY(harness.errors.isEmpty());
    QVERIFY(widget->geometry().has_value());
    QVERIFY(widget->panelGeometry().has_value());
    QVERIFY(window.findChild<QAction*>("saveAirfoilAction")->isEnabled());
    QVERIFY(window.findChild<QAction*>("exportDxfAction")->isEnabled());

    QVERIFY(window.findChild<QAction*>("exportAirfoilPngAction")
                ->isEnabled());
    QVERIFY(window.findChild<QAction*>("exportAirfoilPdfAction")
                ->isEnabled());
    QVERIFY(window.findChild<QAction*>("exportAirfoilSvgAction")
                ->isEnabled());

    harness.savePath = directory.filePath(QStringLiteral("saved"));
    window.findChild<QAction*>("saveAirfoilAction")->trigger();
    QVERIFY(harness.errors.isEmpty());
    QCOMPARE(harness.lastSuggested, QStringLiteral("diamond.dat"));
    QString saved = readText(harness.savePath + QStringLiteral(".dat"));
    QVERIFY(saved.startsWith(QStringLiteral("diamond\n")));
    QCOMPARE(saved.count(QLatin1Char('\n')), 6);

    harness.savePath = directory.filePath(QStringLiteral("saved-upper.DAT"));
    window.findChild<QAction*>("saveAirfoilAction")->trigger();
    QVERIFY(harness.errors.isEmpty());
    QVERIFY(QFile::exists(harness.savePath));

    harness.savePath = directory.filePath(QStringLiteral("saved-foreign.txt"));
    window.findChild<QAction*>("saveAirfoilAction")->trigger();
    QVERIFY(harness.errors.isEmpty());
    QVERIFY(QFile::exists(harness.savePath + QStringLiteral(".dat")));
    saved = readText(harness.savePath + QStringLiteral(".dat"));
    QVERIFY(saved.startsWith(QStringLiteral("diamond\n")));

    harness.savePath = directory.filePath(QStringLiteral("panel.dxf"));
    window.findChild<QAction*>("exportDxfAction")->trigger();
    QVERIFY(harness.errors.isEmpty());
    const QString dxf = readText(harness.savePath);
    QVERIFY(dxf.startsWith(QStringLiteral("999\n")));
    QVERIFY(dxf.contains(QStringLiteral("LINE")));

    harness.savePath = directory.filePath(QStringLiteral("airfoil.png"));
    window.findChild<QAction*>("exportAirfoilPngAction")->trigger();
    QVERIFY(harness.errors.isEmpty());
    QFile airfoilPng(harness.savePath);
    QVERIFY(airfoilPng.open(QIODevice::ReadOnly));
    QVERIFY(airfoilPng.readAll().startsWith("\x89PNG\r\n\x1a\n"));

    harness.savePath = directory.filePath(QStringLiteral("airfoil.pdf"));
    window.findChild<QAction*>("exportAirfoilPdfAction")->trigger();
    QVERIFY(harness.errors.isEmpty());
    QFile airfoilPdf(harness.savePath);
    QVERIFY(airfoilPdf.open(QIODevice::ReadOnly));
    QVERIFY(airfoilPdf.readAll().startsWith("%PDF"));

    harness.savePath = directory.filePath(QStringLiteral("airfoil.svg"));
    window.findChild<QAction*>("exportAirfoilSvgAction")->trigger();
    QVERIFY(harness.errors.isEmpty());
    const QString airfoilSvg = readText(harness.savePath);
    QVERIFY(airfoilSvg.contains(QStringLiteral("<svg")));
    QVERIFY(!airfoilSvg.contains(QStringLiteral("<image")));

    window.findChild<QAction*>("aboutAction")->trigger();
    QVERIFY(harness.infoTitle.contains(QStringLiteral("About")));
    const QString aboutPrefix =
        QStringLiteral("XFOIL.next ") +
        QString::fromLatin1(xfoil::app::product::version.data(),
                            static_cast<int>(
                                xfoil::app::product::version.size()));
    QVERIFY(harness.infoText.startsWith(aboutPrefix));
    QVERIFY(harness.infoText.contains(QStringLiteral("XFOIL.next")));
    QVERIFY(harness.infoText.contains(QStringLiteral("Qt ")));
    QVERIFY(harness.infoText.contains(
        QString::fromLatin1(QCUSTOMPLOT_VERSION_STR)));
    QVERIFY(harness.infoText.contains(QString::fromLatin1(
        xfoil::app::product::version.data(),
        static_cast<int>(xfoil::app::product::version.size()))));
    QVERIFY(harness.infoText.contains(
        QStringLiteral("Copyright (C) 2026 Olaf Frommann")));
    QVERIFY(harness.infoText.contains(QStringLiteral(
        "Copyright (C) 2026 Olaf Frommann\n\n"
        "https://github.com/of33/XFOIL.next")));
    QVERIFY(harness.infoText.contains(
        QStringLiteral("This software uses:\n")));
    const QString bullet(QChar(0x2022));
    QVERIFY(harness.infoText.contains(bullet + QStringLiteral(" Qt ")));
    QVERIFY(harness.infoText.contains(
        bullet + QStringLiteral(" QCustomPlot ")));
    QVERIFY(harness.infoText.contains(QStringLiteral("XFOIL 6.996")));
    QVERIFY(harness.infoText.contains(QStringLiteral("GPL-3.0-or-later")));
    QCOMPARE(harness.infoText.count(
                 QStringLiteral("https://github.com/of33/XFOIL.next")),
             1);
    QVERIFY(!harness.infoText.contains(QStringLiteral("1.2.1")));
    QVERIFY(window.close());
  }

  void aboutDialogUsesWiderMinimum() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MainWindow::Dependencies dependencies;
    dependencies.settingsFile =
        directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(dependencies);
    window.show();
    int baseWidth = 0;
    int minimumWidth = 0;
    int actualWidth = 0;
    bool found = false;
    bool whiteBackground = false;
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &window, [&]() {
      for (QWidget* widget : QApplication::topLevelWidgets()) {
        auto* box = qobject_cast<QDialog*>(widget);
        if (box == nullptr ||
            box->objectName() != QStringLiteral("aboutDialog")) {
          continue;
        }
        baseWidth = box->property("aboutBaseWidth").toInt();
        minimumWidth = box->minimumWidth();
        actualWidth = box->width();
        auto* label = box->findChild<QLabel*>("aboutTextLabel");
        whiteBackground = label != nullptr &&
            label->palette().color(QPalette::Window) == QColor(Qt::white);
        found = true;
        timer.stop();
        box->accept();
        return;
      }
    });
    timer.start(10);
    window.findChild<QAction*>("aboutAction")->trigger();
    QVERIFY(found);
    QVERIFY(whiteBackground);
    QVERIFY2(baseWidth > 0, "base width missing");
    const int targetWidth = qRound(static_cast<double>(baseWidth) * 1.2);
    QVERIFY2(minimumWidth >= targetWidth || actualWidth >= targetWidth,
             qPrintable(QStringLiteral("base=%1 min=%2 width=%3")
                            .arg(baseWidth).arg(minimumWidth).arg(actualWidth)));
    QVERIFY(window.close());
  }

  void cancellationLeavesStateUnchanged() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    harness.openPath.clear();
    MainWindow window(harness.dependencies());
    auto* widget = analysisWidget(window);
    QVERIFY(widget != nullptr);

    window.findChild<QAction*>("loadAirfoilAction")->trigger();
    QVERIFY(harness.errors.isEmpty());
    QVERIFY(!widget->geometry().has_value());
    QVERIFY(window.findChild<QMenu*>("recentFilesMenu")->actions().size() == 1);
    QVERIFY(window.close());
  }

  void failedOpenIsReportedAndNotRecent() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    harness.openPath = directory.filePath(QStringLiteral("missing.dat"));
    MainWindow window(harness.dependencies());

    window.findChild<QAction*>("loadAirfoilAction")->trigger();
    QCOMPARE(harness.errors.size(), 1);
    QVERIFY(window.findChild<QMenu*>("recentFilesMenu")->actions().size() == 1);
    QVERIFY(window.close());
  }

  void recentFilesPersistAcrossWindows() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString settings = directory.filePath(QStringLiteral("settings.ini"));
    const QString input = writeDiamond(directory, "recent.dat");
    QVERIFY(!input.isEmpty());

    {
      Harness harness;
      harness.settingsFile = settings;
      harness.openPath = input;
      MainWindow window(harness.dependencies());
      window.findChild<QAction*>("loadAirfoilAction")->trigger();
      QVERIFY(harness.errors.isEmpty());
      QVERIFY(window.findChild<QAction*>("recentFile0Action") != nullptr);
      QVERIFY(window.close());
    }

    Harness second;
    second.settingsFile = settings;
    MainWindow window(second.dependencies());
    QAction* recent = window.findChild<QAction*>("recentFile0Action");
    QVERIFY(recent != nullptr);
    QCOMPARE(recent->data().toString(), QFileInfo(input).absoluteFilePath());
    QVERIFY(window.close());
  }

  void closeWhileRunningRequiresConfirmationAndCancels() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    window.show();
    auto* widget = analysisWidget(window);
    QVERIFY(widget != nullptr);
    configureLongRun(*widget);

    QSignalSpy cancelled(widget, &XFoilAnalysisWidget::analysisCancelled);
    widget->analyzeAction()->trigger();
    QVERIFY(widget->isRunning());

    harness.confirmAnswer = false;
    QVERIFY(!window.close());
    QCOMPARE(harness.confirmCalls, 1);
    QVERIFY(widget->isRunning());

    harness.confirmAnswer = true;
    QVERIFY(!window.close());
    QCOMPARE(harness.confirmCalls, 2);
    QTRY_VERIFY_WITH_TIMEOUT(cancelled.count() == 1, 30000);
    QTRY_VERIFY_WITH_TIMEOUT(!window.isVisible(), 30000);
    QVERIFY(!widget->isRunning());
  }

  void closeWithoutRunWritesSettings() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Harness harness;
    harness.settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    MainWindow window(harness.dependencies());
    QVERIFY(window.close());
    QVERIFY(QFileInfo::exists(harness.settingsFile));
  }
};

int runMainWindowTests(int argc, char** argv) {
  MainWindowTests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "MainWindowTests.moc"

// End: tests/gui/app/MainWindowTests.cpp
