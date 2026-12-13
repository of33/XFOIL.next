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

// File: src/gui/app/MainWindow.cpp
// Thin standalone shell: a workflow tab host with one Analysis page, app
// actions, dialogs, settings, recent files and deferred close. No session or
// solver logic.

#include "app/MainWindow.h"

#include <filesystem>
#include <string>
#include <utility>

#include <QAction>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFrame>
#include <QFileInfo>
#include <QFormLayout>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPalette>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QTimer>

#include "app/AppIcon.h"
#include "app/GuiFileAdapters.h"
#include "app/ProductInfo.h"
#include "xfoil/AnalysisData.h"
#include "xfoil/CamberDesignConversion.h"
#include "xfoil/PolarData.h"
#include "qcustomplot.h"
#include "xfoil/gui/XFoilAnalysisWidget.h"
#include "xfoil/gui/XFoilCamberDesignWidget.h"
#include "xfoil/gui/XFoilGeometryDesignWidget.h"
#include "xfoil/gui/XFoilInverseDesignWidget.h"

namespace xfoil::gui::app {
namespace {

constexpr std::size_t kAnalysisGeometryPointLimit = 596;

QString ensureSuffix(const QString& path, const QString& suffix) {
  return path.endsWith(suffix, Qt::CaseInsensitive) ? path : path + suffix;
}

std::optional<std::pair<double, double>> askInverseSetupDialog(
    QWidget* parent, const QString& title, const QString& alphaInitial,
    const QString& machInitial) {
  QDialog dialog(parent);
  dialog.setWindowTitle(title);
  auto* layout = new QFormLayout(&dialog);
  auto* alphaEdit = new QLineEdit(alphaInitial, &dialog);
  alphaEdit->setObjectName(QStringLiteral("inverseSetupAlphaEdit"));
  auto* machEdit = new QLineEdit(machInitial, &dialog);
  machEdit->setObjectName(QStringLiteral("inverseSetupMachEdit"));
  auto* errorLabel = new QLabel(&dialog);
  errorLabel->setObjectName(QStringLiteral("inverseSetupErrorLabel"));
  errorLabel->setStyleSheet(QStringLiteral("color: #b00020;"));
  errorLabel->hide();
  layout->addRow(QStringLiteral("Mixed Inverse alpha [deg]"), alphaEdit);
  layout->addRow(QStringLiteral("Cp conversion Mach number"), machEdit);
  layout->addRow(errorLabel);
  auto* buttons = new QDialogButtonBox(
      QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
  layout->addRow(buttons);
  QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog,
                   &QDialog::reject);
  QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog,
                   [&dialog, alphaEdit, machEdit, errorLabel]() {
                     const auto parse = [](const QString& text,
                                           double& value) {
                       bool ok = false;
                       value = QLocale::system().toDouble(text, &ok);
                       if (!ok) {
                         value = QLocale::c().toDouble(text, &ok);
                       }
                       return ok && qIsFinite(value);
                     };
                     double alpha = 0.0;
                     double mach = 0.0;
                     if (!parse(alphaEdit->text(), alpha)) {
                       errorLabel->setText(
                           QStringLiteral("Enter a finite alpha in degrees."));
                       errorLabel->show();
                       return;
                     }
                     if (!parse(machEdit->text(), mach) || mach < 0.0 ||
                         mach >= 1.0) {
                       errorLabel->setText(QStringLiteral(
                           "Enter a finite Cp conversion Mach number in "
                           "[0, 1)."));
                       errorLabel->show();
                       return;
                     }
                     dialog.accept();
                   });
  if (dialog.exec() != QDialog::Accepted) {
    return std::nullopt;
  }
  bool alphaOk = false;
  double alpha = QLocale::system().toDouble(alphaEdit->text(), &alphaOk);
  if (!alphaOk) {
    alpha = QLocale::c().toDouble(alphaEdit->text(), &alphaOk);
  }
  bool machOk = false;
  double mach = QLocale::system().toDouble(machEdit->text(), &machOk);
  if (!machOk) {
    mach = QLocale::c().toDouble(machEdit->text(), &machOk);
  }
  return std::make_pair(alpha, mach);
}

QString safeAirfoilBaseName(const QString& name) {
  QString base = QFileInfo(name).fileName();
  if (base.isEmpty() || base == QStringLiteral(".") ||
      base == QStringLiteral("..")) {
    return QStringLiteral("airfoil");
  }
  return base;
}

QString productName() {
  return QString::fromLatin1(xfoil::app::product::name.data(),
                             static_cast<int>(
                                 xfoil::app::product::name.size()));
}

QString productVersion() {
  return QString::fromLatin1(
      xfoil::app::product::version.data(),
      static_cast<int>(xfoil::app::product::version.size()));
}

QString productLicense() {
  return QString::fromLatin1(
      xfoil::app::product::licenseId.data(),
      static_cast<int>(xfoil::app::product::licenseId.size()));
}

QString productUrl() {
  return QString::fromLatin1(
      xfoil::app::product::projectUrl.data(),
      static_cast<int>(xfoil::app::product::projectUrl.size()));
}

QString openFilter() {
  return QStringLiteral("Airfoil files (*.dat *.DAT);;All files (*)");
}

QString airfoilSaveFilter() {
  return QStringLiteral("Airfoil files (*.dat);;All files (*)");
}

QString dxfSaveFilter() {
  return QStringLiteral("DXF R12 (*.dxf);;All files (*)");
}

QString polarOpenFilter() {
  return QStringLiteral("Polar files (*.pol);;All files (*)");
}

QString polarSaveFilter() {
  return QStringLiteral("Polar files (*.pol);;All files (*)");
}

QString cpSaveFilter() {
  return QStringLiteral("Pressure text (*.txt);;All files (*)");
}

QString pngSaveFilter() {
  return QStringLiteral("PNG image (*.png);;All files (*)");
}

QString pdfSaveFilter() {
  return QStringLiteral("PDF document (*.pdf);;All files (*)");
}

QString svgSaveFilter() {
  return QStringLiteral("SVG vector image (*.svg);;All files (*)");
}

std::filesystem::path toPath(const QString& path) {
  return std::filesystem::path(path.toStdString());
}

bool sameGeometry(const xfoil::geometry::AirfoilGeometry& first,
                  const xfoil::geometry::AirfoilGeometry& second) {
  if (first.name() != second.name() ||
      first.pointCount() != second.pointCount()) {
    return false;
  }
  const auto a = first.coordinates();
  const auto b = second.coordinates();
  for (std::size_t index = 0; index < a.size(); ++index) {
    if (a[index].x != b[index].x || a[index].y != b[index].y) {
      return false;
    }
  }
  return true;
}

QString surfaceKindText(xfoil::SurfaceDistributionKind kind) {
  return kind == xfoil::SurfaceDistributionKind::viscous
             ? QStringLiteral("viscous")
             : QStringLiteral("inviscid");
}

QString operatingPointLabel(const xfoil::OperatingPointData& point) {
  QString label = QStringLiteral("alpha %1\u00b0   CL %2")
                      .arg(point.alpha.value, 0, 'f', 3)
                      .arg(point.liftCoefficient, 0, 'f', 4);
  if (point.convergence == xfoil::ConvergenceStatus::unconverged) {
    label += QStringLiteral("   (not converged)");
  } else if (point.convergence == xfoil::ConvergenceStatus::notRun) {
    label += QStringLiteral("   (not run)");
  }
  if (point.surface.has_value() &&
      point.surface->kind == xfoil::SurfaceDistributionKind::viscous) {
    label += QStringLiteral("   (viscous)");
  }
  return label;
}

std::optional<xfoil::OperatingPointData> chooseAnalysisCpPoint(
    QWidget* parent, const std::vector<xfoil::OperatingPointData>& points,
    const std::optional<xfoil::OperatingPointData>& preferred) {
  if (points.empty()) {
    return std::nullopt;
  }
  QDialog dialog(parent);
  dialog.setObjectName(QStringLiteral("inverseCpOperatingPointDialog"));
  dialog.setWindowTitle(
      QStringLiteral("Create Cp from different operating point"));
  auto* layout = new QVBoxLayout(&dialog);
  auto* prompt = new QLabel(
      QStringLiteral("Choose an Analysis result for the new Current / "
                     "Target Cp:"),
      &dialog);
  prompt->setWordWrap(true);
  layout->addWidget(prompt);
  auto* combo = new QComboBox(&dialog);
  combo->setObjectName(QStringLiteral("inverseCpOperatingPointCombo"));
  int preferredIndex = 0;
  for (int index = 0; index < static_cast<int>(points.size()); ++index) {
    combo->addItem(operatingPointLabel(points[static_cast<std::size_t>(index)]));
    if (preferred.has_value() &&
        points[static_cast<std::size_t>(index)].alpha.value ==
            preferred->alpha.value &&
        points[static_cast<std::size_t>(index)].liftCoefficient ==
            preferred->liftCoefficient) {
      preferredIndex = index;
    }
  }
  combo->setCurrentIndex(preferredIndex);
  layout->addWidget(combo);
  auto* buttons = new QDialogButtonBox(
      QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
  layout->addWidget(buttons);
  QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog,
                   &QDialog::accept);
  QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog,
                   &QDialog::reject);
  if (dialog.exec() != QDialog::Accepted) {
    return std::nullopt;
  }
  const int index = combo->currentIndex();
  if (index < 0 || index >= static_cast<int>(points.size())) {
    return std::nullopt;
  }
  return points[static_cast<std::size_t>(index)];
}

QString viscousCpTransferPrompt() {
  return QStringLiteral(
      "The selected pressure distribution is viscous.\n"
      "Inverse Design uses an inviscid model and cannot directly reproduce "
      "viscous Cp.\n"
      "Use Current Inviscid Cp keeps the current inverse Cp/Q as the target.\n"
      "Use Viscous Cp uses the original viscous pressure distribution as the "
      "target and Selected-region basis.");
}

}  // namespace

MainWindow::MainWindow(QWidget* parent)
    : MainWindow(Dependencies{}, parent) {}

MainWindow::MainWindow(Dependencies dependencies, QWidget* parent)
    : QMainWindow(parent), dependencies_(std::move(dependencies)) {
  setWindowIcon(applicationIcon());
  if (!dependencies_.chooseFile) {
    dependencies_.chooseFile =
        [this](FileDialogMode mode, const QString& title,
               const QString& filter, const QString& suggested)
        -> std::optional<QString> {
      QString selected;
      if (mode == FileDialogMode::open) {
        selected = QFileDialog::getOpenFileName(this, title, suggested,
                                                 filter);
      } else {
        selected = QFileDialog::getSaveFileName(this, title, suggested,
                                                 filter);
      }
      if (selected.isEmpty()) {
        return std::nullopt;
      }
      return selected;
    };
  }
  if (!dependencies_.askText) {
    dependencies_.askText = [this](const QString& title,
                                   const QString& label,
                                   const QString& initial)
        -> std::optional<QString> {
      bool accepted = false;
      const QString value = QInputDialog::getText(
          this, title, label, QLineEdit::Normal, initial, &accepted);
      if (!accepted) {
        return std::nullopt;
      }
      return value;
    };
  }
  if (!dependencies_.askInt) {
    dependencies_.askInt = [this](const QString& title,
                                  const QString& label, int initial,
                                  int minimum, int maximum)
        -> std::optional<int> {
      bool accepted = false;
      const int value = QInputDialog::getInt(
          this, title, label, initial, minimum, maximum, 1, &accepted);
      if (!accepted) {
        return std::nullopt;
      }
      return value;
    };
  }
  if (!dependencies_.askInverseSetup) {
    dependencies_.askInverseSetup =
        [this](const QString& title, const QString& alphaInitial,
               const QString& machInitial)
        -> std::optional<std::pair<double, double>> {
      return askInverseSetupDialog(this, title, alphaInitial, machInitial);
    };
  }
  const bool customConfirm = static_cast<bool>(dependencies_.confirm);
  if (!dependencies_.confirm) {
    dependencies_.confirm = [this](const QString& title,
                                   const QString& text) {
      return QMessageBox::question(
                 this, title, text,
                 QMessageBox::Yes | QMessageBox::No,
                 QMessageBox::No) == QMessageBox::Yes;
    };
  }
  if (!dependencies_.confirmNamed) {
    if (customConfirm) {
      dependencies_.confirmNamed =
          [this](const QString& title, const QString& text,
                 const QString&) {
            return dependencies_.confirm(title, text);
          };
    } else {
      dependencies_.confirmNamed =
          [this](const QString& title, const QString& text,
                 const QString& objectName) {
            QMessageBox dialog(QMessageBox::Question, title, text,
                               QMessageBox::Yes | QMessageBox::No, this);
            dialog.setObjectName(objectName);
            dialog.setDefaultButton(QMessageBox::No);
            return dialog.exec() == QMessageBox::Yes;
          };
    }
  }
  if (!dependencies_.chooseViscousCpTransfer) {
    dependencies_.chooseViscousCpTransfer =
        [this](const QString& title, const QString& text,
               const QString& objectName) {
          QMessageBox dialog(QMessageBox::Question, title, text,
                             QMessageBox::NoButton, this);
          dialog.setObjectName(objectName);
          auto* cancelButton = dialog.addButton(
              QStringLiteral("Do Not Continue"), QMessageBox::RejectRole);
          auto* currentButton = dialog.addButton(
              QStringLiteral("Use Current Inviscid Cp"),
              QMessageBox::AcceptRole);
          auto* viscousButton = dialog.addButton(
              QStringLiteral("Use Viscous Cp"), QMessageBox::AcceptRole);
          currentButton->setToolTip(QStringLiteral(
              "Keep the current inviscid inverse Cp/Q target; no viscous "
              "data is used."));
          viscousButton->setToolTip(QStringLiteral(
              "Use the original viscous pressure distribution as the target "
              "reference."));
          dialog.setDefaultButton(cancelButton);
          dialog.exec();
          if (dialog.clickedButton() == viscousButton) {
            return ViscousCpTransferChoice::viscousCp;
          }
          if (dialog.clickedButton() == currentButton) {
            return ViscousCpTransferChoice::currentQspec;
          }
          return ViscousCpTransferChoice::cancel;
        };
  }
  if (!dependencies_.showError) {
    dependencies_.showError = [this](const QString& title,
                                     const QString& text) {
      QMessageBox::critical(this, title, text);
    };
  }
  if (!dependencies_.showInfo) {
    dependencies_.showInfo = [this](const QString& title,
                                    const QString& text) {
      QMessageBox reference(QMessageBox::Information, title, text,
                            QMessageBox::Ok, this);
      reference.ensurePolished();
      const int baseWidth = reference.sizeHint().width();
      QDialog dialog(this);
      dialog.setObjectName(QStringLiteral("aboutDialog"));
      dialog.setWindowTitle(title);
      auto* layout = new QVBoxLayout(&dialog);
      auto* label = new QLabel(text, &dialog);
      label->setObjectName(QStringLiteral("aboutTextLabel"));
      label->setTextInteractionFlags(Qt::TextBrowserInteraction);
      label->setAutoFillBackground(true);
      label->setMargin(8);
      QPalette labelPalette = label->palette();
      labelPalette.setColor(QPalette::Window, Qt::white);
      labelPalette.setColor(QPalette::WindowText, Qt::black);
      label->setPalette(labelPalette);
      layout->addWidget(label);
      auto* buttons =
          new QDialogButtonBox(QDialogButtonBox::Ok, &dialog);
      QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog,
                       &QDialog::accept);
      layout->addWidget(buttons);
      dialog.ensurePolished();
      dialog.setProperty("aboutBaseWidth", baseWidth);
      const int targetWidth =
          qRound(static_cast<double>(baseWidth) * 1.2);
      dialog.setMinimumWidth(targetWidth);
      dialog.resize(targetWidth, dialog.sizeHint().height());
      dialog.exec();
    };
  }

  if (dependencies_.settingsFile.isEmpty()) {
    settings_ = std::make_unique<QSettings>();
  } else {
    settings_ = std::make_unique<QSettings>(dependencies_.settingsFile,
                                             QSettings::IniFormat);
  }

  setWindowTitle(productName() + QStringLiteral(" ") + productVersion());
  setMinimumSize(1280, 792);
  resize(1280, 792);
  workflowTabs_ = new QTabWidget(this);
  workflowTabs_->setObjectName(QStringLiteral("workflowTabs"));
  widget_ = new XFoilAnalysisWidget(workflowTabs_);
  geometryWidget_ = new XFoilGeometryDesignWidget(workflowTabs_);
  camberWidget_ = new XFoilCamberDesignWidget(workflowTabs_);
  inverseWidget_ = new XFoilInverseDesignWidget(workflowTabs_);
  workflowTabs_->addTab(widget_, QStringLiteral("Analysis"));
  workflowTabs_->addTab(geometryWidget_, QStringLiteral("Geometry Design"));
  workflowTabs_->addTab(camberWidget_, QStringLiteral("Camber Design"));
  workflowTabs_->addTab(inverseWidget_, QStringLiteral("Inverse Design"));
  workflowTabs_->setCurrentIndex(0);
  setCentralWidget(workflowTabs_);
  createTransferBar();
  connect(workflowTabs_, &QTabWidget::currentChanged, this, [this](int) {
    updateTransferHost();
    updateTransferActions();
  });
  connect(geometryWidget_,
          &XFoilGeometryDesignWidget::statusMessageChanged, this,
          [this](const QString& message) {
            statusBar()->showMessage(message);
          });
  connect(camberWidget_,
          &XFoilCamberDesignWidget::statusMessageChanged, this,
          [this](const QString& message) {
            statusBar()->showMessage(message);
          });
  connect(camberWidget_, &XFoilCamberDesignWidget::busyChanged, this,
          [this](bool) { updateTransferActions(); });
  connect(inverseWidget_,
          &XFoilInverseDesignWidget::statusMessageChanged, this,
          [this](const QString& message) {
            statusBar()->showMessage(message);
          });
  connect(inverseWidget_,
          &XFoilInverseDesignWidget::errorOccurred, this,
          [this](const QString& message) {
            showError(QStringLiteral("Inverse Design"), message);
          });
  connect(inverseWidget_, &XFoilInverseDesignWidget::busyChanged, this,
          [this](bool) { updateTransferActions(); });
  connect(inverseWidget_,
          &XFoilInverseDesignWidget::headerHostChanged, this,
          [this]() {
            updateTransferHost();
            updateTransferActions();
          });
  connect(camberWidget_,
          &XFoilCamberDesignWidget::createLoadingFromAnalysisRequested,
          this, [this]() { createLoadingDraftFromAnalysis(); });
  connect(inverseWidget_,
          &XFoilInverseDesignWidget::createCpTargetFromAnalysisRequested,
          this, [this]() { createCpTargetFromAnalysis(); });

  connect(widget_, &XFoilAnalysisWidget::airfoilImportRequested, this,
          [this]() { openFileDialog(); });

  createActions();
  createMenus();
  statusBar()->showMessage(QStringLiteral("Ready"));

  connect(widget_, &XFoilAnalysisWidget::geometryChanged, this,
          [this]() { updateAppActions(); });
  connect(widget_, &XFoilAnalysisWidget::panelingChanged, this,
          [this]() { updateAppActions(); });
  connect(widget_, &XFoilAnalysisWidget::operatingPointReady, this,
          [this](const OperatingPointData&) { updateAppActions(); });
  connect(widget_, &XFoilAnalysisWidget::sequenceReady, this,
          [this](const DetailedSequenceResult&) { updateAppActions(); });
  connect(widget_, &XFoilAnalysisWidget::comparisonPolarsChanged, this,
          [this]() { updateAppActions(); });
  connect(widget_, &XFoilAnalysisWidget::activePlotChanged, this,
          [this]() { updateAppActions(); });
  connect(widget_, &XFoilAnalysisWidget::resultSelectionChanged, this,
          [this]() { updateAppActions(); });
  connect(widget_, &XFoilAnalysisWidget::stateChanged, this,
          [this](XFoilGuiState) {
            updateAppActions();
            if (pendingClose_) {
              schedulePendingCloseCheck();
            }
          });
  connect(widget_, &XFoilAnalysisWidget::analysisCancelled, this, [this]() {
    if (pendingClose_) {
      schedulePendingCloseCheck();
    }
  });
  connect(widget_, &XFoilAnalysisWidget::analysisFailed, this,
          [this](const Error&) {
            if (pendingClose_) {
              schedulePendingCloseCheck();
            }
          });

  loadSettings();
  updateAppActions();
}

MainWindow::~MainWindow() {
  saveSettings();
}

void MainWindow::createActions() {
  loadAirfoilAction_ = new QAction(QStringLiteral("&Load Airfoil..."), this);
  loadAirfoilAction_->setObjectName(QStringLiteral("loadAirfoilAction"));
  loadAirfoilAction_->setShortcut(QKeySequence::Open);
  connect(loadAirfoilAction_, &QAction::triggered, this,
          [this](bool) { openFileDialog(); });

  saveAirfoilAction_ = new QAction(QStringLiteral("&Data..."), this);
  saveAirfoilAction_->setObjectName(QStringLiteral("saveAirfoilAction"));
  saveAirfoilAction_->setShortcut(QKeySequence::Save);
  connect(saveAirfoilAction_, &QAction::triggered, this,
          [this](bool) { saveAirfoilDialog(); });

  exportDxfAction_ = new QAction(QStringLiteral("DXF..."), this);
  exportDxfAction_->setObjectName(QStringLiteral("exportDxfAction"));
  connect(exportDxfAction_, &QAction::triggered, this,
          [this](bool) { exportDxfDialog(); });

  exportAirfoilPngAction_ =
      new QAction(QStringLiteral("&PNG..."), this);
  exportAirfoilPngAction_->setObjectName(
      QStringLiteral("exportAirfoilPngAction"));
  connect(exportAirfoilPngAction_, &QAction::triggered, this,
          [this](bool) { exportAirfoilPngDialog(); });

  exportAirfoilPdfAction_ =
      new QAction(QStringLiteral("P&DF..."), this);
  exportAirfoilPdfAction_->setObjectName(
      QStringLiteral("exportAirfoilPdfAction"));
  connect(exportAirfoilPdfAction_, &QAction::triggered, this,
          [this](bool) { exportAirfoilPdfDialog(); });

  exportAirfoilSvgAction_ =
      new QAction(QStringLiteral("S&VG..."), this);
  exportAirfoilSvgAction_->setObjectName(
      QStringLiteral("exportAirfoilSvgAction"));
  connect(exportAirfoilSvgAction_, &QAction::triggered, this,
          [this](bool) { exportAirfoilSvgDialog(); });

  importPolarAction_ = new QAction(QStringLiteral("&Import Polar..."), this);
  importPolarAction_->setObjectName(QStringLiteral("importPolarAction"));
  connect(importPolarAction_, &QAction::triggered, this,
          [this](bool) { importPolarDialog(); });

  exportCurrentPolarAction_ =
      new QAction(QStringLiteral("Export &Current Polar..."), this);
  exportCurrentPolarAction_->setObjectName(
      QStringLiteral("exportCurrentPolarAction"));
  connect(exportCurrentPolarAction_, &QAction::triggered, this,
          [this](bool) { exportCurrentPolarDialog(); });

  exportComparisonPolarAction_ =
      new QAction(QStringLiteral("Export &Comparison Polar..."), this);
  exportComparisonPolarAction_->setObjectName(
      QStringLiteral("exportComparisonPolarAction"));
  connect(exportComparisonPolarAction_, &QAction::triggered, this,
          [this](bool) { exportComparisonPolarDialog(); });

  exportCpAction_ = new QAction(QStringLiteral("Export &Pressure (Cp)..."), this);
  exportCpAction_->setObjectName(QStringLiteral("exportCpAction"));
  connect(exportCpAction_, &QAction::triggered, this,
          [this](bool) { exportCpDialog(); });

  exportPlotPngAction_ = new QAction(QStringLiteral("&PNG..."), this);
  exportPlotPngAction_->setObjectName(QStringLiteral("exportPlotPngAction"));
  connect(exportPlotPngAction_, &QAction::triggered, this,
          [this](bool) { exportPlotPngDialog(); });

  exportPlotPdfAction_ = new QAction(QStringLiteral("P&DF..."), this);
  exportPlotPdfAction_->setObjectName(QStringLiteral("exportPlotPdfAction"));
  connect(exportPlotPdfAction_, &QAction::triggered, this,
          [this](bool) { exportPlotPdfDialog(); });

  exportPlotSvgAction_ = new QAction(QStringLiteral("S&VG..."), this);
  exportPlotSvgAction_->setObjectName(QStringLiteral("exportPlotSvgAction"));
  connect(exportPlotSvgAction_, &QAction::triggered, this,
          [this](bool) { exportPlotSvgDialog(); });

  exitAction_ = new QAction(QStringLiteral("E&xit"), this);
  exitAction_->setObjectName(QStringLiteral("exitAction"));
  exitAction_->setShortcut(QKeySequence::Quit);
  connect(exitAction_, &QAction::triggered, this,
          [this](bool) { close(); });

  aboutAction_ = new QAction(QStringLiteral("&About XFOIL.next"), this);
  aboutAction_->setObjectName(QStringLiteral("aboutAction"));
  connect(aboutAction_, &QAction::triggered, this,
          [this](bool) { showAbout(); });
}

void MainWindow::createMenus() {
  fileMenu_ = menuBar()->addMenu(QStringLiteral("&File"));
  fileMenu_->setObjectName(QStringLiteral("fileMenu"));
  fileMenu_->addAction(loadAirfoilAction_);
  exportAirfoilMenu_ = fileMenu_->addMenu(QStringLiteral("Export &Airfoil"));
  exportAirfoilMenu_->setObjectName(QStringLiteral("exportAirfoilMenu"));
  exportAirfoilMenu_->addAction(saveAirfoilAction_);
  exportAirfoilMenu_->addAction(exportDxfAction_);
  exportAirfoilMenu_->addAction(exportAirfoilPngAction_);
  exportAirfoilMenu_->addAction(exportAirfoilPdfAction_);
  exportAirfoilMenu_->addAction(exportAirfoilSvgAction_);
  fileMenu_->addSeparator();
  fileMenu_->addAction(importPolarAction_);
  fileMenu_->addAction(exportCurrentPolarAction_);
  fileMenu_->addAction(exportComparisonPolarAction_);
  fileMenu_->addSeparator();
  fileMenu_->addAction(exportCpAction_);
  exportPlotMenu_ = fileMenu_->addMenu(QStringLiteral("Export &Active Plot"));
  exportPlotMenu_->setObjectName(QStringLiteral("exportPlotMenu"));
  exportPlotMenu_->addAction(exportPlotPngAction_);
  exportPlotMenu_->addAction(exportPlotPdfAction_);
  exportPlotMenu_->addAction(exportPlotSvgAction_);
  fileMenu_->addSeparator();
  recentFilesMenu_ = fileMenu_->addMenu(QStringLiteral("Recent &Airfoils"));
  recentFilesMenu_->setObjectName(QStringLiteral("recentFilesMenu"));
  fileMenu_->addSeparator();
  fileMenu_->addAction(exitAction_);

  helpMenu_ = menuBar()->addMenu(QStringLiteral("&Help"));
  helpMenu_->setObjectName(QStringLiteral("helpMenu"));
  helpMenu_->addAction(aboutAction_);

  updateRecentMenu();
}

void MainWindow::loadSettings() {
  if (!settings_) {
    return;
  }
  restoreGeometry(settings_->value(QStringLiteral("window.geometry")).toByteArray());
  restoreState(settings_->value(QStringLiteral("window.state")).toByteArray());
  const QStringList stored =
      settings_->value(QStringLiteral("recentFiles")).toStringList();
  recentFiles_.clear();
  for (const QString& path : stored) {
    if (path.isEmpty() || recentFiles_.size() >= 8) {
      continue;
    }
    const QString absolute = QFileInfo(path).absoluteFilePath();
    if (!recentFiles_.contains(absolute)) {
      recentFiles_.append(absolute);
    }
  }
  updateRecentMenu();
}

void MainWindow::saveSettings() {
  if (!settings_) {
    return;
  }
  settings_->setValue(QStringLiteral("window.geometry"), saveGeometry());
  settings_->setValue(QStringLiteral("window.state"), saveState());
  settings_->setValue(QStringLiteral("recentFiles"), recentFiles_);
  settings_->sync();
}

void MainWindow::updateAppActions() {
  const bool airfoil = widget_ != nullptr && widget_->geometry().has_value();
  saveAirfoilAction_->setEnabled(airfoil);
  exportAirfoilPngAction_->setEnabled(airfoil);
  exportAirfoilPdfAction_->setEnabled(airfoil);
  exportAirfoilSvgAction_->setEnabled(airfoil);
  exportDxfAction_->setEnabled(widget_ != nullptr &&
                               widget_->panelGeometry().has_value());
  importPolarAction_->setEnabled(widget_ != nullptr);
  exportCurrentPolarAction_->setEnabled(
      widget_ != nullptr && widget_->currentPolar().has_value());
  exportComparisonPolarAction_->setEnabled(
      widget_ != nullptr && widget_->selectedComparisonPolar().has_value());
  exportCpAction_->setEnabled(widget_ != nullptr &&
                              widget_->hasCurrentCp());
  const bool activePlot = widget_ != nullptr && widget_->hasActivePlot();
  exportPlotPngAction_->setEnabled(activePlot);
  exportPlotPdfAction_->setEnabled(activePlot);
  exportPlotSvgAction_->setEnabled(activePlot);
  updateTransferActions();
}

void MainWindow::createTransferBar() {
  auto* bar = new QFrame(workflowTabs_);
  bar->setObjectName(QStringLiteral("transferBar"));
  bar->setFrameShape(QFrame::NoFrame);
  transferBar_ = bar;
  auto* layout = new QHBoxLayout(bar);
  layout->setContentsMargins(2, 0, 2, 0);
  layout->setSpacing(4);

  useInAnalysisButton_ =
      new QPushButton(QStringLiteral("Use in Analysis"), bar);
  useInAnalysisButton_->setObjectName(
      QStringLiteral("useInAnalysisButton"));
  useInAnalysisButton_->setAutoDefault(false);
  useInGeometryDesignButton_ =
      new QPushButton(QStringLiteral("Use in Geometry Design"), bar);
  useInGeometryDesignButton_->setObjectName(
      QStringLiteral("useInGeometryDesignButton"));
  useInGeometryDesignButton_->setAutoDefault(false);
  editInGeometryDesignButton_ =
      new QPushButton(QStringLiteral("Edit in Geometry Design"), bar);
  editInGeometryDesignButton_->setObjectName(
      QStringLiteral("editInGeometryDesignButton"));
  editInGeometryDesignButton_->setAutoDefault(false);
  editInCamberDesignButton_ =
      new QPushButton(QStringLiteral("Edit in Camber Design"), bar);
  editInCamberDesignButton_->setObjectName(
      QStringLiteral("editInCamberDesignButton"));
  editInCamberDesignButton_->setAutoDefault(false);
  useInCamberDesignButton_ =
      new QPushButton(QStringLiteral("Use in Camber Design"), bar);
  useInCamberDesignButton_->setObjectName(
      QStringLiteral("useInCamberDesignButton"));
  useInCamberDesignButton_->setAutoDefault(false);
  editInInverseDesignButton_ =
      new QPushButton(QStringLiteral("Edit in Inverse Design"), bar);
  editInInverseDesignButton_->setObjectName(
      QStringLiteral("editInInverseDesignButton"));
  editInInverseDesignButton_->setAutoDefault(false);

  layout->addWidget(useInAnalysisButton_);
  layout->addWidget(useInGeometryDesignButton_);
  layout->addWidget(useInCamberDesignButton_);
  layout->addWidget(editInGeometryDesignButton_);
  layout->addWidget(editInCamberDesignButton_);
  layout->addWidget(editInInverseDesignButton_);

  connect(editInGeometryDesignButton_, &QPushButton::clicked, this,
          [this](bool) { transferToGeometryDesign(); });
  connect(editInCamberDesignButton_, &QPushButton::clicked, this,
          [this](bool) { transferToCamberDesign(); });
  connect(useInAnalysisButton_, &QPushButton::clicked, this,
          [this](bool) { transferToAnalysis(); });
  connect(useInGeometryDesignButton_, &QPushButton::clicked, this,
          [this](bool) { transferCamberToGeometryDesign(); });
  connect(useInCamberDesignButton_, &QPushButton::clicked, this,
          [this](bool) { transferInverseToCamberDesign(); });
  connect(editInInverseDesignButton_, &QPushButton::clicked, this,
          [this](bool) { transferToInverseDesign(); });
  useInAnalysisButton_->hide();
  useInGeometryDesignButton_->hide();
  useInCamberDesignButton_->hide();
  editInInverseDesignButton_->hide();
  updateTransferHost();
}

void MainWindow::updateTransferHost() {
  if (transferBar_ == nullptr || workflowTabs_ == nullptr) {
    return;
  }
  QWidget* host = nullptr;
  QWidget* current = workflowTabs_->currentWidget();
  if (current == widget_) {
    host = widget_ != nullptr ? widget_->transferActionHost() : nullptr;
  } else if (current == geometryWidget_) {
    host = geometryWidget_ != nullptr
               ? geometryWidget_->transferActionHost()
               : nullptr;
  } else if (current == camberWidget_) {
    host = camberWidget_ != nullptr
               ? camberWidget_->transferActionHost()
               : nullptr;
  } else if (current == inverseWidget_) {
    host = inverseWidget_ != nullptr
               ? inverseWidget_->transferActionHost()
               : nullptr;
  }
  if (host == transferHost_ && transferBar_->parentWidget() == host) {
    return;
  }
  if (transferHost_ != nullptr && transferHost_->layout() != nullptr) {
    transferHost_->layout()->removeWidget(transferBar_);
  }
  if (host != nullptr && host->layout() != nullptr) {
    host->layout()->addWidget(transferBar_);
    transferBar_->show();
    transferHost_ = host;
  } else {
    transferBar_->hide();
    transferHost_ = nullptr;
  }
}

void MainWindow::updateTransferActions() {
  if (workflowTabs_ == nullptr || editInGeometryDesignButton_ == nullptr ||
      editInCamberDesignButton_ == nullptr ||
      editInInverseDesignButton_ == nullptr ||
      useInAnalysisButton_ == nullptr ||
      useInGeometryDesignButton_ == nullptr ||
      useInCamberDesignButton_ == nullptr ||
      inverseWidget_ == nullptr) {
    return;
  }
  const bool onAnalysis = workflowTabs_->currentWidget() == widget_;
  const bool onGeometryDesign =
      workflowTabs_->currentWidget() == geometryWidget_;
  const bool onCamber = workflowTabs_->currentWidget() == camberWidget_;
  const bool onInverse = workflowTabs_->currentWidget() == inverseWidget_;
  const bool analysisBusy = widget_ != nullptr && widget_->isRunning();
  const bool analysisGeometry =
      widget_ != nullptr && widget_->geometry().has_value();
  const bool analysisPoint =
      widget_ != nullptr && widget_->selectedOperatingPoint().has_value();
  const bool gdesReady =
      geometryWidget_ != nullptr && geometryWidget_->hasGeometry() &&
      !geometryWidget_->isBusy();
  const bool camberReady =
      camberWidget_ != nullptr && camberWidget_->hasGeometry() &&
      !camberWidget_->isBusy();
  const bool inverseBusy = inverseWidget_->isBusy();
  const bool inverseResult = inverseWidget_->activeModeHasResult();

  editInGeometryDesignButton_->setVisible(onAnalysis);
  editInGeometryDesignButton_->setEnabled(
      onAnalysis && analysisGeometry && !analysisBusy &&
      !geometryWidget_->isBusy());
  editInCamberDesignButton_->setVisible(onAnalysis || onGeometryDesign);
  editInCamberDesignButton_->setEnabled(
      (onAnalysis && analysisGeometry && !analysisBusy &&
       !camberWidget_->isBusy()) ||
      (onGeometryDesign && gdesReady && !camberWidget_->isBusy()));
  editInInverseDesignButton_->setVisible(
      onAnalysis || onGeometryDesign || onCamber);
  editInInverseDesignButton_->setEnabled(
      (onAnalysis && analysisGeometry && analysisPoint && !analysisBusy &&
       !inverseBusy) ||
      (onGeometryDesign && gdesReady && !inverseBusy) ||
      (onCamber && camberReady && !inverseBusy));

  useInAnalysisButton_->setVisible(
      onGeometryDesign || onCamber || onInverse);
  useInAnalysisButton_->setEnabled(
      (onGeometryDesign && gdesReady && !analysisBusy) ||
      (onCamber && camberReady && !analysisBusy) ||
      (onInverse && inverseResult && !inverseBusy && !analysisBusy));

  useInGeometryDesignButton_->setVisible(onCamber || onInverse);
  useInGeometryDesignButton_->setEnabled(
      (onCamber && camberReady && !geometryWidget_->isBusy()) ||
      (onInverse && inverseResult && !inverseBusy &&
       !geometryWidget_->isBusy()));

  useInCamberDesignButton_->setVisible(onInverse);
  useInCamberDesignButton_->setEnabled(
      onInverse && inverseResult && !inverseBusy &&
      !camberWidget_->isBusy());
}

void MainWindow::transferToGeometryDesign() {
  const std::optional<geometry::AirfoilGeometry> geometry =
      widget_->geometry();
  if (!geometry.has_value()) {
    showError(QStringLiteral("Transfer to Geometry Design"),
              QStringLiteral("Analysis has no geometry to transfer."));
    return;
  }
  if (widget_->isRunning()) {
    showError(QStringLiteral("Transfer to Geometry Design"),
              QStringLiteral("Analysis is running; wait for it to finish "
                             "before transferring."));
    return;
  }
  if (geometryWidget_->isBusy()) {
    showError(QStringLiteral("Transfer to Geometry Design"),
              QStringLiteral("Geometry Design is busy; wait for the active "
                             "operation to finish."));
    return;
  }
  if (geometryWidget_->hasGeometry() && geometryWidget_->isDirty() &&
      !confirmNamed(
          QStringLiteral("Replace Geometry Design"),
          QStringLiteral("The Geometry Design workspace has unsaved "
                         "changes. Replace it with the Analysis geometry?"),
          QStringLiteral("replaceGeometryDesignDialog"))) {
    statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
    return;
  }
  if (const Result<void> result = geometryWidget_->setGeometry(*geometry);
      result.isErr()) {
    showError(QStringLiteral("Transfer to Geometry Design"),
              QString::fromStdString(result.error().message));
    return;
  }
  workflowTabs_->setCurrentWidget(geometryWidget_);
  statusBar()->showMessage(
      QStringLiteral("Analysis geometry transferred to Geometry Design"));
  updateAppActions();
}

void MainWindow::transferToCamberDesign() {
  const bool fromAnalysis = workflowTabs_->currentWidget() == widget_;
  const bool fromGeometry =
      workflowTabs_->currentWidget() == geometryWidget_;
  if (!fromAnalysis && !fromGeometry) {
    return;
  }
  if (camberWidget_ == nullptr) {
    return;
  }
  if (camberWidget_->isBusy()) {
    showError(QStringLiteral("Transfer to Camber Design"),
              QStringLiteral("Camber Design is busy; wait for the active "
                             "operation to finish."));
    return;
  }
  std::optional<geometry::AirfoilGeometry> geometry;
  if (fromAnalysis) {
    if (widget_->isRunning()) {
      showError(QStringLiteral("Transfer to Camber Design"),
                QStringLiteral("Analysis is running; wait for it to finish "
                               "before transferring."));
      return;
    }
    geometry = widget_->geometry();
  } else {
    if (geometryWidget_->isBusy()) {
      showError(QStringLiteral("Transfer to Camber Design"),
                QStringLiteral("Geometry Design is busy; wait for the active "
                               "operation to finish."));
      return;
    }
    geometry = geometryWidget_->output().geometry;
  }
  if (!geometry.has_value()) {
    showError(QStringLiteral("Transfer to Camber Design"),
              QStringLiteral("The source workflow has no geometry to "
                             "transfer."));
    return;
  }
  if (camberWidget_->hasGeometry() && camberWidget_->isDirty() &&
      !confirmNamed(
          QStringLiteral("Replace Camber Design"),
          QStringLiteral("The Camber Design workspace has unsaved changes. "
                         "Replace it with the source geometry?"),
          QStringLiteral("replaceCamberDesignDialog"))) {
    statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
    return;
  }
  const Result<void> adopted = camberWidget_->setGeometry(*geometry);
  if (adopted.isErr()) {
    showError(QStringLiteral("Transfer to Camber Design"),
              QString::fromStdString(adopted.error().message));
    return;
  }
  if (fromGeometry) {
    const Result<void> marked = geometryWidget_->markTransferredClean();
    if (marked.isErr()) {
      showError(QStringLiteral("Transfer to Camber Design"),
                QStringLiteral("The geometry was transferred, but Geometry "
                               "Design could not be marked clean: ") +
                    QString::fromStdString(marked.error().message));
    }
  }
  workflowTabs_->setCurrentWidget(camberWidget_);
  statusBar()->showMessage(
      QStringLiteral("Geometry copied to Camber Design"));
  updateAppActions();
}

void MainWindow::transferToAnalysis() {
  if (workflowTabs_->currentWidget() == camberWidget_) {
    transferCamberToAnalysis();
    return;
  }
  if (workflowTabs_->currentWidget() == inverseWidget_) {
    transferInverseToAnalysis();
    return;
  }
  if (geometryWidget_ == nullptr || !geometryWidget_->hasGeometry()) {
    showError(QStringLiteral("Transfer to Analysis"),
              QStringLiteral("Geometry Design has no geometry to transfer."));
    return;
  }
  if (geometryWidget_->isBusy()) {
    showError(QStringLiteral("Transfer to Analysis"),
              QStringLiteral("Geometry Design is busy; wait for the active "
                             "operation to finish."));
    return;
  }
  const GeometryDesignOutput output = geometryWidget_->output();
  const bool hasResults = widget_->hasCurrentCp() ||
                          widget_->currentOperatingPoint().has_value() ||
                          widget_->currentSequence().has_value();
  if (hasResults &&
      !confirmNamed(
          QStringLiteral("Replace Analysis"),
          QStringLiteral("The Geometry Design geometry will replace the "
                         "Analysis geometry and invalidate its current "
                         "results. Comparison Polars are preserved. "
                         "Continue?"),
          QStringLiteral("replaceAnalysisDialog"))) {
    statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
    return;
  }
  const Result<void> applied =
      widget_->applyImportedGeometry(output.geometry, false);
  if (applied.isErr()) {
    showError(QStringLiteral("Transfer to Analysis"),
              QString::fromStdString(applied.error().message));
    return;
  }
  const Result<void> marked = geometryWidget_->markTransferredClean();
  if (marked.isErr()) {
    showError(QStringLiteral("Transfer to Analysis"),
              QStringLiteral("The geometry was transferred, but Geometry "
                             "Design could not be marked clean: ") +
                  QString::fromStdString(marked.error().message));
  }
  workflowTabs_->setCurrentWidget(widget_);
  statusBar()->showMessage(
      QStringLiteral("Geometry Design geometry copied to Analysis"));
  updateAppActions();
}

void MainWindow::transferCamberToAnalysis() {
  if (camberWidget_ == nullptr || !camberWidget_->hasGeometry()) {
    showError(QStringLiteral("Transfer to Analysis"),
              QStringLiteral("Camber Design has no geometry to transfer."));
    return;
  }
  if (camberWidget_->isBusy()) {
    showError(QStringLiteral("Transfer to Analysis"),
              QStringLiteral("Camber Design is busy; wait for the active "
                             "operation to finish."));
    return;
  }
  if (widget_->isRunning()) {
    showError(QStringLiteral("Transfer to Analysis"),
              QStringLiteral("Analysis is running; wait for it to finish "
                             "before transferring."));
    return;
  }
  const CamberDesignOutput output = camberWidget_->output();
  const bool hasResults = widget_->hasCurrentCp() ||
                          widget_->currentOperatingPoint().has_value() ||
                          widget_->currentSequence().has_value();
  if (hasResults &&
      !confirmNamed(
          QStringLiteral("Replace Analysis"),
          QStringLiteral("The Camber Design geometry will replace the "
                         "Analysis geometry and invalidate its current "
                         "results. Comparison Polars are preserved. "
                         "Continue?"),
          QStringLiteral("replaceAnalysisDialog"))) {
    statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
    return;
  }
  const Result<void> applied =
      widget_->applyImportedGeometry(output.geometry, false);
  if (applied.isErr()) {
    showError(QStringLiteral("Transfer to Analysis"),
              QString::fromStdString(applied.error().message));
    return;
  }
  const Result<void> marked = camberWidget_->markTransferredClean();
  if (marked.isErr()) {
    showError(QStringLiteral("Transfer to Analysis"),
              QStringLiteral("The geometry was transferred, but Camber "
                             "Design could not be marked clean: ") +
                  QString::fromStdString(marked.error().message));
  }
  workflowTabs_->setCurrentWidget(widget_);
  statusBar()->showMessage(
      QStringLiteral("Camber geometry copied to Analysis"));
  updateAppActions();
}

void MainWindow::transferCamberToGeometryDesign() {
  if (workflowTabs_->currentWidget() == inverseWidget_) {
    transferInverseToGeometryDesign();
    return;
  }
  if (camberWidget_ == nullptr || !camberWidget_->hasGeometry()) {
    showError(QStringLiteral("Transfer to Geometry Design"),
              QStringLiteral("Camber Design has no geometry to transfer."));
    return;
  }
  if (camberWidget_->isBusy()) {
    showError(QStringLiteral("Transfer to Geometry Design"),
              QStringLiteral("Camber Design is busy; wait for the active "
                             "operation to finish."));
    return;
  }
  if (geometryWidget_->isBusy()) {
    showError(QStringLiteral("Transfer to Geometry Design"),
              QStringLiteral("Geometry Design is busy; wait for the active "
                             "operation to finish."));
    return;
  }
  if (geometryWidget_->hasGeometry() && geometryWidget_->isDirty() &&
      !confirmNamed(
          QStringLiteral("Replace Geometry Design"),
          QStringLiteral("The Geometry Design workspace has unsaved "
                         "changes. Replace it with the Camber Design "
                         "geometry?"),
          QStringLiteral("replaceGeometryDesignDialog"))) {
    statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
    return;
  }
  const CamberDesignOutput output = camberWidget_->output();
  const Result<void> adopted = geometryWidget_->setGeometry(output.geometry);
  if (adopted.isErr()) {
    showError(QStringLiteral("Transfer to Geometry Design"),
              QString::fromStdString(adopted.error().message));
    return;
  }
  const Result<void> marked = camberWidget_->markTransferredClean();
  if (marked.isErr()) {
    showError(QStringLiteral("Transfer to Geometry Design"),
              QStringLiteral("The geometry was transferred, but Camber "
                             "Design could not be marked clean: ") +
                  QString::fromStdString(marked.error().message));
  }
  workflowTabs_->setCurrentWidget(geometryWidget_);
  statusBar()->showMessage(
      QStringLiteral("Camber geometry copied to Geometry Design"));
  updateAppActions();
}

void MainWindow::transferToInverseDesign() {
  const QWidget* current = workflowTabs_->currentWidget();
  if (inverseWidget_ == nullptr) {
    return;
  }
  if (inverseWidget_->isBusy()) {
    showError(QStringLiteral("Transfer to Inverse Design"),
              QStringLiteral("Inverse Design is busy; wait for the active "
                             "job to finish."));
    return;
  }

  geometry::AirfoilGeometry geometry;
  double alphaDegrees = 0.0;
  double machNumber = 0.0;
  std::optional<SurfaceDistribution> analysisSurface;
  bool fromAnalysis = false;
  bool fromGeometryDesign = false;
  bool fromCamber = false;
  bool useViscousCpTarget = false;

  if (current == widget_) {
    if (widget_->isRunning()) {
      showError(QStringLiteral("Transfer to Inverse Design"),
                QStringLiteral("Analysis is running; wait for it to finish "
                               "before transferring."));
      return;
    }
    const std::optional<geometry::AirfoilGeometry> source =
        widget_->geometry();
    if (!source.has_value()) {
      showError(QStringLiteral("Transfer to Inverse Design"),
                QStringLiteral("Analysis has no geometry to transfer."));
      return;
    }
    const std::optional<xfoil::OperatingPointData> point =
        widget_->selectedOperatingPoint();
    if (!point.has_value()) {
      showError(QStringLiteral("Transfer to Inverse Design"),
                QStringLiteral("Select an active Analysis operating point "
                               "before opening Inverse Design."));
      return;
    }
    if (!qIsFinite(point->alpha.value)) {
      showError(QStringLiteral("Transfer to Inverse Design"),
                QStringLiteral("The selected Analysis alpha is not finite."));
      return;
    }
    if (!point->surface.has_value()) {
      showError(QStringLiteral("Transfer to Inverse Design"),
                QStringLiteral("The selected Analysis operating point has no "
                               "pressure distribution."));
      return;
    }
    geometry = *source;
    alphaDegrees = point->alpha.value;
    machNumber = widget_->configuration().machNumber;
    if (!qIsFinite(machNumber) || machNumber < 0.0 || machNumber >= 1.0) {
      showError(QStringLiteral("Transfer to Inverse Design"),
                QStringLiteral("The Analysis Mach number is invalid for Cp "
                               "conversion."));
      return;
    }
    analysisSurface = *point->surface;
    fromAnalysis = true;
  } else if (current == geometryWidget_) {
    if (geometryWidget_->isBusy()) {
      showError(QStringLiteral("Transfer to Inverse Design"),
                QStringLiteral("Geometry Design is busy; wait for the "
                               "active operation to finish."));
      return;
    }
    if (!geometryWidget_->hasGeometry()) {
      showError(QStringLiteral("Transfer to Inverse Design"),
                QStringLiteral("Geometry Design has no geometry to "
                               "transfer."));
      return;
    }
    geometry = geometryWidget_->output().geometry;
    const std::optional<std::pair<double, double>> values =
        askInverseSetup();
    if (!values.has_value()) {
      statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
      return;
    }
    alphaDegrees = values->first;
    machNumber = values->second;
    if (!qIsFinite(alphaDegrees) || !qIsFinite(machNumber) ||
        machNumber < 0.0 || machNumber >= 1.0) {
      showError(QStringLiteral("Transfer to Inverse Design"),
                QStringLiteral("Enter a finite alpha and a Cp conversion "
                               "Mach number in [0, 1)."));
      return;
    }
    fromGeometryDesign = true;
  } else if (current == camberWidget_) {
    if (camberWidget_->isBusy()) {
      showError(QStringLiteral("Transfer to Inverse Design"),
                QStringLiteral("Camber Design is busy; wait for the active "
                               "operation to finish."));
      return;
    }
    if (!camberWidget_->hasGeometry()) {
      showError(QStringLiteral("Transfer to Inverse Design"),
                QStringLiteral("Camber Design has no geometry to transfer."));
      return;
    }
    geometry = camberWidget_->output().geometry;
    const std::optional<std::pair<double, double>> values =
        askInverseSetup();
    if (!values.has_value()) {
      statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
      return;
    }
    alphaDegrees = values->first;
    machNumber = values->second;
    if (!qIsFinite(alphaDegrees) || !qIsFinite(machNumber) ||
        machNumber < 0.0 || machNumber >= 1.0) {
      showError(QStringLiteral("Transfer to Inverse Design"),
                QStringLiteral("Enter a finite alpha and a Cp conversion "
                               "Mach number in [0, 1)."));
      return;
    }
    fromCamber = true;
  } else {
    return;
  }

  if (analysisSurface.has_value() &&
      analysisSurface->kind == SurfaceDistributionKind::viscous) {
    const ViscousCpTransferChoice choice =
        dependencies_.chooseViscousCpTransfer(
            QStringLiteral("Viscous Pressure Distribution"),
            viscousCpTransferPrompt(),
            QStringLiteral("inverseCpViscousDialog"));
    if (choice == ViscousCpTransferChoice::cancel) {
      statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
      return;
    }
    useViscousCpTarget = choice == ViscousCpTransferChoice::viscousCp;
  }

  if (!confirmInverseTargetReplacement()) {
    return;
  }

  InverseDesignWorkflowSetup setup;
  setup.geometry = std::move(geometry);
  setup.paneling = widget_->panelingOptions();
  setup.mixedInverseAlphaDegrees = alphaDegrees;
  if (fromAnalysis) {
    setup.fullInverseOperatingAlphaDegrees = alphaDegrees;
    setup.fullInitialTarget =
        useViscousCpTarget ? InverseFullInitialTarget::transferredCp
                           : InverseFullInitialTarget::currentQspec;
  }
  setup.cpConversionMachNumber = machNumber;
  const Result<void> applied =
      fromAnalysis && analysisSurface.has_value()
          ? inverseWidget_->applySetupWithAnalysisCp(std::move(setup),
                                                     *analysisSurface)
          : inverseWidget_->applySetup(std::move(setup));
  if (applied.isErr()) {
    showError(QStringLiteral("Transfer to Inverse Design"),
              QString::fromStdString(applied.error().message));
    return;
  }

  if (fromGeometryDesign) {
    const Result<void> marked = geometryWidget_->markTransferredClean();
    if (marked.isErr()) {
      showError(QStringLiteral("Transfer to Inverse Design"),
                QStringLiteral("The geometry was transferred, but Geometry "
                               "Design could not be marked clean: ") +
                    QString::fromStdString(marked.error().message));
    }
    lastMixedInverseAlpha_ = alphaDegrees;
    lastMixedInverseMach_ = machNumber;
  } else if (fromCamber) {
    const Result<void> marked = camberWidget_->markTransferredClean();
    if (marked.isErr()) {
      showError(QStringLiteral("Transfer to Inverse Design"),
                QStringLiteral("The geometry was transferred, but Camber "
                               "Design could not be marked clean: ") +
                    QString::fromStdString(marked.error().message));
    }
    lastMixedInverseAlpha_ = alphaDegrees;
    lastMixedInverseMach_ = machNumber;
  }

  workflowTabs_->setCurrentWidget(inverseWidget_);
  statusBar()->showMessage(
      QStringLiteral("Geometry copied to Inverse Design"));
  updateAppActions();
}

void MainWindow::transferInverseToAnalysis() {
  if (inverseWidget_ == nullptr || inverseWidget_->isBusy()) {
    showError(QStringLiteral("Transfer to Analysis"),
              QStringLiteral("Inverse Design is busy; wait for the active "
                             "job to finish."));
    return;
  }
  const std::optional<InverseWorkflowResultSnapshot> snapshot =
      inverseWidget_->activeExecuteResult();
  if (!snapshot.has_value()) {
    showError(QStringLiteral("Transfer to Analysis"),
              QStringLiteral("The active Inverse Design mode has no execute "
                             "result to transfer."));
    return;
  }
  if (widget_->isRunning()) {
    showError(QStringLiteral("Transfer to Analysis"),
              QStringLiteral("Analysis is running; wait for it to finish "
                             "before transferring."));
    return;
  }
  if (snapshot->geometry.pointCount() > kAnalysisGeometryPointLimit) {
    showError(QStringLiteral("Transfer to Analysis"),
              QStringLiteral("Inverse result exceeds the Analysis geometry "
                             "limit of 596 points."));
    return;
  }
  if (!confirmInverseNonConvergence(snapshot->status)) {
    return;
  }
  const bool hasResults = widget_->hasCurrentCp() ||
                          widget_->currentOperatingPoint().has_value() ||
                          widget_->currentSequence().has_value();
  if (hasResults &&
      !confirmNamed(
          QStringLiteral("Replace Analysis"),
          QStringLiteral("The Inverse Design result will replace the "
                         "Analysis geometry and invalidate its current "
                         "results. Comparison Polars are preserved. "
                         "Continue?"),
          QStringLiteral("replaceAnalysisDialog"))) {
    statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
    return;
  }
  const Result<void> applied =
      widget_->applyImportedGeometry(snapshot->geometry, false);
  if (applied.isErr()) {
    showError(QStringLiteral("Transfer to Analysis"),
              QString::fromStdString(applied.error().message));
    return;
  }
  const Result<void> marked =
      inverseWidget_->markActiveModeTransferredClean();
  if (marked.isErr()) {
    showError(QStringLiteral("Transfer to Analysis"),
              QStringLiteral("The geometry was transferred, but Inverse "
                             "Design could not be marked clean: ") +
                  QString::fromStdString(marked.error().message));
  }
  workflowTabs_->setCurrentWidget(widget_);
  statusBar()->showMessage(
      QStringLiteral("Inverse result copied to Analysis"));
  updateAppActions();
}

void MainWindow::transferInverseToGeometryDesign() {
  if (inverseWidget_ == nullptr || inverseWidget_->isBusy()) {
    showError(QStringLiteral("Transfer to Geometry Design"),
              QStringLiteral("Inverse Design is busy; wait for the active "
                             "job to finish."));
    return;
  }
  const std::optional<InverseWorkflowResultSnapshot> snapshot =
      inverseWidget_->activeExecuteResult();
  if (!snapshot.has_value()) {
    showError(QStringLiteral("Transfer to Geometry Design"),
              QStringLiteral("The active Inverse Design mode has no execute "
                             "result to transfer."));
    return;
  }
  if (geometryWidget_->isBusy()) {
    showError(QStringLiteral("Transfer to Geometry Design"),
              QStringLiteral("Geometry Design is busy; wait for the active "
                             "operation to finish."));
    return;
  }
  if (!confirmInverseNonConvergence(snapshot->status)) {
    return;
  }
  if (geometryWidget_->hasGeometry() && geometryWidget_->isDirty() &&
      !confirmNamed(
          QStringLiteral("Replace Geometry Design"),
          QStringLiteral("The Geometry Design workspace has unsaved "
                         "changes. Replace it with the Inverse Design "
                         "result?"),
          QStringLiteral("replaceGeometryDesignDialog"))) {
    statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
    return;
  }
  const Result<void> adopted =
      geometryWidget_->setGeometry(snapshot->geometry);
  if (adopted.isErr()) {
    showError(QStringLiteral("Transfer to Geometry Design"),
              QString::fromStdString(adopted.error().message));
    return;
  }
  const Result<void> marked =
      inverseWidget_->markActiveModeTransferredClean();
  if (marked.isErr()) {
    showError(QStringLiteral("Transfer to Geometry Design"),
              QStringLiteral("The geometry was transferred, but Inverse "
                             "Design could not be marked clean: ") +
                  QString::fromStdString(marked.error().message));
  }
  workflowTabs_->setCurrentWidget(geometryWidget_);
  statusBar()->showMessage(
      QStringLiteral("Inverse result copied to Geometry Design"));
  updateAppActions();
}

void MainWindow::transferInverseToCamberDesign() {
  if (inverseWidget_ == nullptr || inverseWidget_->isBusy()) {
    showError(QStringLiteral("Transfer to Camber Design"),
              QStringLiteral("Inverse Design is busy; wait for the active "
                             "job to finish."));
    return;
  }
  const std::optional<InverseWorkflowResultSnapshot> snapshot =
      inverseWidget_->activeExecuteResult();
  if (!snapshot.has_value()) {
    showError(QStringLiteral("Transfer to Camber Design"),
              QStringLiteral("The active Inverse Design mode has no execute "
                             "result to transfer."));
    return;
  }
  if (camberWidget_->isBusy()) {
    showError(QStringLiteral("Transfer to Camber Design"),
              QStringLiteral("Camber Design is busy; wait for the active "
                             "operation to finish."));
    return;
  }
  if (!confirmInverseNonConvergence(snapshot->status)) {
    return;
  }
  if (camberWidget_->hasGeometry() && camberWidget_->isDirty() &&
      !confirmNamed(
          QStringLiteral("Replace Camber Design"),
          QStringLiteral("The Camber Design workspace has unsaved changes. "
                         "Replace it with the Inverse Design result?"),
          QStringLiteral("replaceCamberDesignDialog"))) {
    statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
    return;
  }
  const Result<void> adopted =
      camberWidget_->setGeometry(snapshot->geometry);
  if (adopted.isErr()) {
    showError(QStringLiteral("Transfer to Camber Design"),
              QString::fromStdString(adopted.error().message));
    return;
  }
  const Result<void> marked =
      inverseWidget_->markActiveModeTransferredClean();
  if (marked.isErr()) {
    showError(QStringLiteral("Transfer to Camber Design"),
              QStringLiteral("The geometry was transferred, but Inverse "
                             "Design could not be marked clean: ") +
                  QString::fromStdString(marked.error().message));
  }
  workflowTabs_->setCurrentWidget(camberWidget_);
  statusBar()->showMessage(
      QStringLiteral("Inverse result copied to Camber Design"));
  updateAppActions();
}

std::optional<std::pair<double, double>> MainWindow::askInverseSetup() const {
  QString alphaInitial;
  QString machInitial;
  if (lastMixedInverseAlpha_.has_value() &&
      lastMixedInverseMach_.has_value()) {
    alphaInitial = QLocale().toString(*lastMixedInverseAlpha_, 'g', 12);
    machInitial = QLocale().toString(*lastMixedInverseMach_, 'g', 12);
  }
  return dependencies_.askInverseSetup(
      QStringLiteral("Inverse Design Setup"), alphaInitial, machInitial);
}

bool MainWindow::confirmInverseTargetReplacement() {
  const bool full = inverseWidget_->fullInverseDirty();
  const bool mixed = inverseWidget_->mixedInverseDirty();
  if (!full && !mixed) {
    return true;
  }
  const QString modes =
      full && mixed
          ? QStringLiteral("both modes")
          : (full ? QStringLiteral("Full cp-Distribution")
                  : QStringLiteral("Selected cp-Region"));
  if (!confirmNamed(
          QStringLiteral("Replace Inverse Design"),
          QStringLiteral("Replace the current Inverse Design work?\n"
                         "Unsaved changes in %1 will be discarded.")
              .arg(modes),
          QStringLiteral("replaceInverseDesignDialog"))) {
    statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
    return false;
  }
  return true;
}

bool MainWindow::confirmInverseNonConvergence(
    InverseWorkflowResultStatus status) {
  if (status == InverseWorkflowResultStatus::notRun) {
    showError(QStringLiteral("Transfer from Inverse Design"),
              QStringLiteral("The active Inverse Design mode has no "
                             "completed execute result."));
    return false;
  }
  if (status != InverseWorkflowResultStatus::notConverged) {
    return true;
  }
  if (!confirmNamed(
          QStringLiteral("Inverse Design Did Not Converge"),
          QStringLiteral("The inverse design did not converge. Use the "
                         "resulting geometry anyway?"),
          QStringLiteral("inverseNotConvergedDialog"))) {
    statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
    return false;
  }
  return true;
}

void MainWindow::createCpTargetFromAnalysis() {
  if (inverseWidget_ == nullptr || widget_ == nullptr) {
    return;
  }
  if (inverseWidget_->isBusy()) {
    showError(QStringLiteral("Create Cp from different operating point"),
              QStringLiteral("Inverse Design is busy; wait for the active "
                             "job to finish."));
    return;
  }
  if (widget_->isRunning()) {
    showError(QStringLiteral("Create Cp from different operating point"),
              QStringLiteral("Analysis is running; wait for it to finish "
                             "before using its pressure distribution."));
    return;
  }
  const std::optional<geometry::AirfoilGeometry> analysisGeometry =
      widget_->geometry();
  if (!analysisGeometry.has_value()) {
    showError(QStringLiteral("Create Cp from different operating point"),
              QStringLiteral("Analysis has no airfoil geometry."));
    return;
  }
  const std::vector<OperatingPointData> points = widget_->operatingPoints();
  if (points.empty()) {
    showError(QStringLiteral("Create Cp from different operating point"),
              QStringLiteral("No Analysis operating point with a pressure "
                             "distribution is available. Run Analysis first."));
    return;
  }
  std::optional<OperatingPointData> preferred =
      widget_->selectedOperatingPoint();
  if (lastInverseCpOperatingPoint_.has_value()) {
    for (const OperatingPointData& point : points) {
      if (point.alpha.value == lastInverseCpOperatingPoint_->first &&
          point.liftCoefficient == lastInverseCpOperatingPoint_->second) {
        preferred = point;
        break;
      }
    }
  }
  const std::optional<OperatingPointData> chosen =
      chooseAnalysisCpPoint(this, points, preferred);
  if (!chosen.has_value()) {
    statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
    return;
  }
  if (!chosen->surface.has_value()) {
    showError(QStringLiteral("Create Cp from different operating point"),
              QStringLiteral("The selected operating point has no pressure "
                             "distribution."));
    return;
  }
  const double mach = widget_->configuration().machNumber;
  if (!std::isfinite(mach) || mach < 0.0 || mach >= 1.0) {
    showError(QStringLiteral("Create Cp from different operating point"),
              QStringLiteral("The current Analysis Mach number is invalid."));
    return;
  }
  const std::optional<geometry::AirfoilGeometry> inverseGeometry =
      inverseWidget_->sourceGeometry();
  if (!inverseGeometry.has_value()) {
    showError(QStringLiteral("Create Cp from different operating point"),
              QStringLiteral("Inverse Design has no source geometry."));
    return;
  }
  if (chosen->convergence == ConvergenceStatus::unconverged &&
      !confirmNamed(
          QStringLiteral("Use Unconverged Pressure Distribution"),
          QStringLiteral("The selected operating point did not converge.\n"
                         "Use its pressure distribution anyway?"),
          QStringLiteral("inverseCpNonconvergedDialog"))) {
    statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
    return;
  }
  bool useViscousCpTarget = false;
  if (chosen->surface->kind == SurfaceDistributionKind::viscous) {
    const ViscousCpTransferChoice choice =
        dependencies_.chooseViscousCpTransfer(
            QStringLiteral("Viscous Pressure Distribution"),
            viscousCpTransferPrompt(),
            QStringLiteral("inverseCpViscousDialog"));
    if (choice == ViscousCpTransferChoice::cancel) {
      statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
      return;
    }
    useViscousCpTarget = choice == ViscousCpTransferChoice::viscousCp;
  }
  if (!sameGeometry(*analysisGeometry, *inverseGeometry) &&
      !confirmNamed(
          QStringLiteral("Different Airfoil Geometry"),
          QStringLiteral("The selected pressure distribution belongs to a "
                         "different airfoil geometry.\n"
                         "Use it for the current Inverse Design source "
                         "anyway?"),
          QStringLiteral("inverseCpGeometryMismatchDialog"))) {
    statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
    return;
  }
  if ((inverseWidget_->hasLocalCpDraft() || inverseWidget_->isDirty()) &&
      !confirmNamed(
          QStringLiteral("Replace Current Inverse Cp Work"),
          QStringLiteral("The Inverse Design has local Cp work or design "
                         "changes.\nReplace them with the selected "
                         "operating point?"),
          QStringLiteral("inverseCpReplaceDraftDialog"))) {
    statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
    return;
  }
  const std::optional<double> inverseMach = inverseWidget_->cpMachNumber();
  if (!inverseMach.has_value() ||
      std::abs(*inverseMach - mach) > 1.0e-12) {
    showError(QStringLiteral("Create Cp from different operating point"),
              QStringLiteral("The Analysis Mach number does not match the "
                             "current Inverse Design Cp conversion context."));
    return;
  }
  inverseWidget_->cancelLocalCpDrafts();
  InverseDesignWorkflowSetup setup;
  setup.geometry = *inverseGeometry;
  setup.paneling = widget_->panelingOptions();
  setup.mixedInverseAlphaDegrees = chosen->alpha.value;
  setup.fullInverseOperatingAlphaDegrees = chosen->alpha.value;
  setup.fullInitialTarget =
      useViscousCpTarget ? InverseFullInitialTarget::transferredCp
                         : InverseFullInitialTarget::currentQspec;
  setup.cpConversionMachNumber = mach;
  const Result<void> applied =
      inverseWidget_->applySetupWithAnalysisCp(setup, *chosen->surface);
  if (applied.isErr()) {
    showError(QStringLiteral("Create Cp from different operating point"),
              QString::fromStdString(applied.error().message));
    updateAppActions();
    return;
  }
  lastInverseCpOperatingPoint_ =
      std::make_pair(chosen->alpha.value, chosen->liftCoefficient);
  statusBar()->showMessage(
      QStringLiteral("Analysis Cp for alpha %1\u00b0 loaded as new "
                     "Current / Target")
          .arg(chosen->alpha.value, 0, 'f', 3));
  updateAppActions();
}

void MainWindow::createLoadingDraftFromAnalysis() {
  if (widget_ == nullptr || camberWidget_ == nullptr) {
    return;
  }
  if (widget_->isRunning()) {
    showError(QStringLiteral("Create Loading Draft"),
              QStringLiteral("Analysis is running; wait for it to finish "
                             "before selecting a pressure distribution."));
    return;
  }
  if (camberWidget_->isBusy()) {
    showError(QStringLiteral("Create Loading Draft"),
              QStringLiteral("Camber Design is busy; wait for the active "
                             "operation to finish."));
    return;
  }
  if (!camberWidget_->hasGeometry()) {
    showError(QStringLiteral("Create Loading Draft"),
              QStringLiteral("Camber Design has no airfoil geometry. Copy "
                             "an airfoil from Analysis or Geometry Design "
                             "first."));
    return;
  }
  const std::optional<geometry::AirfoilGeometry> analysisGeometry =
      widget_->geometry();
  if (!analysisGeometry.has_value()) {
    showError(QStringLiteral("Create Loading Draft"),
              QStringLiteral("Analysis has no airfoil geometry."));
    return;
  }
  const std::optional<OperatingPointData> selected =
      widget_->selectedOperatingPoint();
  if (!selected.has_value()) {
    showError(QStringLiteral("Create Loading Draft"),
              QStringLiteral("Select an Analysis operating point first."));
    return;
  }
  if (!selected->surface.has_value()) {
    showError(QStringLiteral("Create Loading Draft"),
              QStringLiteral("The selected operating point has no pressure "
                             "distribution."));
    return;
  }
  const SurfaceDistribution& surface = *selected->surface;
  if (selected->convergence == ConvergenceStatus::unconverged &&
      !confirmNamed(
          QStringLiteral("Use Unconverged Pressure Distribution"),
          QStringLiteral("The selected operating point did not converge.\n"
                         "Use its pressure distribution anyway?"),
          QStringLiteral("cdesNonconvergedDialog"))) {
    statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
    return;
  }
  if (!sameGeometry(*analysisGeometry, camberWidget_->output().geometry) &&
      !confirmNamed(
          QStringLiteral("Different Airfoil Geometry"),
          QStringLiteral("The selected pressure distribution belongs to a "
                         "different airfoil geometry.\n"
                         "Create a loading draft for the current Camber "
                         "Design airfoil anyway?"),
          QStringLiteral("cdesGeometryMismatchDialog"))) {
    statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
    return;
  }
  if (camberWidget_->hasStagedAddition() &&
      !confirmNamed(
          QStringLiteral("Replace Added Camber/Loading"),
          QStringLiteral("Creating this loading draft will replace the "
                         "current Added Camber/Loading when you apply it. "
                         "Continue?"),
          QStringLiteral("cdesStagingReplaceDialog"))) {
    statusBar()->showMessage(QStringLiteral("Transfer cancelled"));
    return;
  }
  const Result<AddedLoadingDraft> converted =
      addedLoadingFromSurfaceDistribution(surface);
  if (converted.isErr()) {
    showError(QStringLiteral("Create Loading Draft"),
              QString::fromStdString(converted.error().message));
    return;
  }
  const QString originHint =
      QStringLiteral("Draft created from selected Analysis Cp distribution "
                     "(%1)").arg(surfaceKindText(surface.kind));
  const Result<void> opened =
      camberWidget_->openAddedLoadingDraft(converted.value(), originHint);
  if (opened.isErr()) {
    showError(QStringLiteral("Create Loading Draft"),
              QString::fromStdString(opened.error().message));
    return;
  }
  statusBar()->showMessage(
      QStringLiteral("Loading draft created from Analysis Cp"));
}

void MainWindow::updateRecentMenu() {
  if (recentFilesMenu_ == nullptr) {
    return;
  }
  recentFilesMenu_->clear();
  recentActions_.clear();
  if (recentFiles_.isEmpty()) {
    QAction* empty = recentFilesMenu_->addAction(
        QStringLiteral("No recent airfoils"));
    empty->setEnabled(false);
    return;
  }
  for (int index = 0; index < recentFiles_.size(); ++index) {
    const QString path = recentFiles_.at(index);
    QAction* action = recentFilesMenu_->addAction(
        QFileInfo(path).fileName());
    action->setObjectName(QStringLiteral("recentFile%1Action").arg(index));
    action->setToolTip(path);
    action->setData(path);
    connect(action, &QAction::triggered, this,
            [this, path](bool) { openPath(path); });
    recentActions_.push_back(action);
  }
}

void MainWindow::addRecentFile(const QString& path) {
  const QString absolute = QFileInfo(path).absoluteFilePath();
  recentFiles_.removeAll(absolute);
  recentFiles_.prepend(absolute);
  while (recentFiles_.size() > 8) {
    recentFiles_.removeLast();
  }
  updateRecentMenu();
  if (settings_) {
    settings_->setValue(QStringLiteral("recentFiles"), recentFiles_);
    settings_->sync();
  }
}

void MainWindow::removeRecentFile(const QString& path) {
  const QString absolute = QFileInfo(path).absoluteFilePath();
  if (recentFiles_.removeAll(absolute) > 0) {
    updateRecentMenu();
    if (settings_) {
      settings_->setValue(QStringLiteral("recentFiles"), recentFiles_);
      settings_->sync();
    }
  }
}

void MainWindow::openFileDialog() {
  const std::optional<QString> path =
      chooseFile(FileDialogMode::open, QStringLiteral("Load Airfoil"),
                 openFilter(), QString());
  if (!path.has_value()) {
    widget_->cancelAirfoilImportRequest();
    return;
  }
  openPath(*path);
}

void MainWindow::openPath(const QString& path) {
  int selectedElement = 0;
  QString suppliedName;
  AirfoilFileReadResult read;
  QString suggestedName = QFileInfo(path).completeBaseName();

  for (;;) {
    read = readAirfoilFile(toPath(path), selectedElement,
                           suppliedName.toStdString());
    if (read.status == AirfoilFileReadStatus::elementSelectionRequired) {
      const std::optional<int> selected = askInt(
          QStringLiteral("Load Airfoil"),
          QStringLiteral("Enter element number:"),
          selectedElement > 0 ? selectedElement : 1, 1, 100000);
      if (!selected.has_value()) {
        widget_->cancelAirfoilImportRequest();
        return;
      }
      selectedElement = *selected;
      continue;
    }
    if (read.status == AirfoilFileReadStatus::nameRequired) {
      const std::optional<QString> name = askText(
          QStringLiteral("Load Airfoil"),
          QStringLiteral("Enter profile name:"), suggestedName);
      if (!name.has_value()) {
        widget_->cancelAirfoilImportRequest();
        return;
      }
      suppliedName = name->isEmpty() ? suggestedName : *name;
      continue;
    }
    break;
  }

  if (read.status != AirfoilFileReadStatus::success) {
    showError(QStringLiteral("Load Airfoil"),
              QString::fromStdString(read.message));
    widget_->cancelAirfoilImportRequest();
    removeRecentFile(path);
    return;
  }

  const Result<void> set =
      widget_->applyImportedGeometry(read.geometry, read.clockwiseReversed);
  if (set.isErr()) {
    showError(QStringLiteral("Load Airfoil"),
              QString::fromStdString(set.error().message));
    widget_->cancelAirfoilImportRequest();
    return;
  }

  addRecentFile(path);
  statusBar()->showMessage(
      QStringLiteral("Loaded %1").arg(QFileInfo(path).fileName()));
  updateAppActions();
}

void MainWindow::saveAirfoilDialog() {
  const std::optional<geometry::AirfoilGeometry> geometry =
      widget_->geometry();
  if (!geometry.has_value()) {
    showError(QStringLiteral("Save Airfoil"),
              QStringLiteral("No airfoil geometry is available."));
    return;
  }

  QString suggested = ensureSuffix(
      safeAirfoilBaseName(
          QString::fromStdString(std::string(geometry->name()))),
      QStringLiteral(".dat"));
  const std::optional<QString> path = chooseFile(
      FileDialogMode::save, QStringLiteral("Save Airfoil"),
      airfoilSaveFilter(), suggested);
  if (!path.has_value()) {
    return;
  }
  const QString targetPath = ensureSuffix(*path, QStringLiteral(".dat"));
  const FileWriteResult written =
      saveAirfoilFile(toPath(targetPath), *geometry, true);
  if (!written.success) {
    showError(QStringLiteral("Save Airfoil"),
              QString::fromStdString(written.message));
    return;
  }
  statusBar()->showMessage(
      QStringLiteral("Saved %1").arg(QFileInfo(targetPath).fileName()));
}

void MainWindow::exportDxfDialog() {
  const std::optional<SurfaceGeometry> panel = widget_->panelGeometry();
  if (!panel.has_value()) {
    showError(QStringLiteral("Export DXF"),
              QStringLiteral("No panel geometry is available."));
    return;
  }
  QString suggested = safeAirfoilBaseName(QString::fromStdString(
      std::string(widget_->geometry().has_value()
                      ? widget_->geometry()->name()
                      : std::string_view{})));
  const std::optional<QString> path = chooseFile(
      FileDialogMode::save, QStringLiteral("Export DXF"), dxfSaveFilter(),
      suggested);
  if (!path.has_value()) {
    return;
  }
  const FileWriteResult written =
      exportDxfFile(toPath(*path), *panel, true);
  if (!written.success) {
    showError(QStringLiteral("Export DXF"),
              QString::fromStdString(written.message));
    return;
  }
  statusBar()->showMessage(
      QStringLiteral("Exported %1").arg(QFileInfo(*path).fileName()));
}

void MainWindow::importPolarDialog() {
  const std::optional<QString> path =
      chooseFile(FileDialogMode::open, QStringLiteral("Import Polar"),
                 polarOpenFilter(), QString());
  if (!path.has_value()) {
    return;
  }
  const Result<PolarData> polar = readPolarFile(toPath(*path));
  if (polar.isErr()) {
    showError(QStringLiteral("Import Polar"),
              QString::fromStdString(polar.error().message));
    return;
  }
  const Result<std::uint64_t> added =
      widget_->addComparisonPolar(polar.value());
  if (added.isErr()) {
    showError(QStringLiteral("Import Polar"),
              QString::fromStdString(added.error().message));
    return;
  }
  statusBar()->showMessage(
      QStringLiteral("Imported %1").arg(QFileInfo(*path).fileName()));
  updateAppActions();
}

void MainWindow::exportCurrentPolarDialog() {
  const std::optional<PolarData> polar = widget_->currentPolar();
  if (!polar.has_value()) {
    showError(QStringLiteral("Export Current Polar"),
              QStringLiteral("No current polar is available."));
    return;
  }
  QString suggested = QString::fromStdString(polar->metadata.name);
  if (suggested.isEmpty()) {
    suggested = QStringLiteral("polar");
  }
  suggested = ensureSuffix(safeAirfoilBaseName(suggested),
                           QStringLiteral(".pol"));
  const std::optional<QString> path = chooseFile(
      FileDialogMode::save, QStringLiteral("Export Current Polar"),
      polarSaveFilter(), suggested);
  if (!path.has_value()) {
    return;
  }
  const FileWriteResult written =
      savePolarFile(toPath(ensureSuffix(*path, QStringLiteral(".pol"))),
                    *polar, true);
  if (!written.success) {
    showError(QStringLiteral("Export Current Polar"),
              QString::fromStdString(written.message));
    return;
  }
  statusBar()->showMessage(
      QStringLiteral("Exported %1").arg(QFileInfo(*path).fileName()));
}

void MainWindow::exportComparisonPolarDialog() {
  const std::optional<PolarData> polar = widget_->selectedComparisonPolar();
  if (!polar.has_value()) {
    showError(QStringLiteral("Export Comparison Polar"),
              QStringLiteral("No comparison polar is selected."));
    return;
  }
  QString suggested = QString::fromStdString(polar->metadata.name);
  if (suggested.isEmpty()) {
    suggested = QStringLiteral("polar");
  }
  suggested = ensureSuffix(safeAirfoilBaseName(suggested),
                           QStringLiteral(".pol"));
  const std::optional<QString> path = chooseFile(
      FileDialogMode::save, QStringLiteral("Export Comparison Polar"),
      polarSaveFilter(), suggested);
  if (!path.has_value()) {
    return;
  }
  const FileWriteResult written =
      savePolarFile(toPath(ensureSuffix(*path, QStringLiteral(".pol"))),
                    *polar, true);
  if (!written.success) {
    showError(QStringLiteral("Export Comparison Polar"),
              QString::fromStdString(written.message));
    return;
  }
  statusBar()->showMessage(
      QStringLiteral("Exported %1").arg(QFileInfo(*path).fileName()));
}

void MainWindow::exportCpDialog() {
  const std::optional<PressureExportData> data =
      widget_->selectedPressureExport();
  if (!data.has_value()) {
    showError(QStringLiteral("Export Pressure (Cp)"),
              QStringLiteral("No selected operating point has pressure "
                             "export data."));
    return;
  }
  const Result<std::string> encoded = encodePressureDumpText(*data);
  if (encoded.isErr()) {
    showError(QStringLiteral("Export Pressure (Cp)"),
              QString::fromStdString(encoded.error().message));
    return;
  }
  const QString suggested = ensureSuffix(
      safeAirfoilBaseName(QString::fromStdString(std::string(
          widget_->geometry().has_value() ? widget_->geometry()->name()
                                          : std::string_view{}))),
      QStringLiteral(".cp"));
  const std::optional<QString> path = chooseFile(
      FileDialogMode::save, QStringLiteral("Export Pressure (Cp)"),
      cpSaveFilter(), suggested);
  if (!path.has_value()) {
    return;
  }
  const FileWriteResult written =
      saveTextFile(toPath(ensureSuffix(*path, QStringLiteral(".cp"))),
                   encoded.value(), true);
  if (!written.success) {
    showError(QStringLiteral("Export Pressure (Cp)"),
              QString::fromStdString(written.message));
    return;
  }
  statusBar()->showMessage(
      QStringLiteral("Exported %1").arg(QFileInfo(*path).fileName()));
}

void MainWindow::exportAirfoilPngDialog() {
  const Result<std::string> encoded = widget_->airfoilPlotPng();
  if (encoded.isErr()) {
    showError(QStringLiteral("Export Airfoil as PNG"),
              QString::fromStdString(encoded.error().message));
    return;
  }
  const std::optional<QString> path = chooseFile(
      FileDialogMode::save, QStringLiteral("Export Airfoil as PNG"),
      pngSaveFilter(), QStringLiteral("xfoil_airfoil.png"));
  if (!path.has_value()) {
    return;
  }
  const FileWriteResult written =
      saveBinaryFile(toPath(*path), encoded.value(), true);
  if (!written.success) {
    showError(QStringLiteral("Export Airfoil as PNG"),
              QString::fromStdString(written.message));
    return;
  }
  statusBar()->showMessage(
      QStringLiteral("Exported %1").arg(QFileInfo(*path).fileName()));
}

void MainWindow::exportAirfoilPdfDialog() {
  const Result<std::string> encoded = widget_->airfoilPlotPdf();
  if (encoded.isErr()) {
    showError(QStringLiteral("Export Airfoil as PDF"),
              QString::fromStdString(encoded.error().message));
    return;
  }
  const std::optional<QString> path = chooseFile(
      FileDialogMode::save, QStringLiteral("Export Airfoil as PDF"),
      pdfSaveFilter(), QStringLiteral("xfoil_airfoil.pdf"));
  if (!path.has_value()) {
    return;
  }
  const FileWriteResult written =
      saveBinaryFile(toPath(*path), encoded.value(), true);
  if (!written.success) {
    showError(QStringLiteral("Export Airfoil as PDF"),
              QString::fromStdString(written.message));
    return;
  }
  statusBar()->showMessage(
      QStringLiteral("Exported %1").arg(QFileInfo(*path).fileName()));
}

void MainWindow::exportAirfoilSvgDialog() {
  const Result<std::string> encoded = widget_->airfoilPlotSvg();
  if (encoded.isErr()) {
    showError(QStringLiteral("Export Airfoil as SVG"),
              QString::fromStdString(encoded.error().message));
    return;
  }
  const std::optional<QString> path = chooseFile(
      FileDialogMode::save, QStringLiteral("Export Airfoil as SVG"),
      svgSaveFilter(), QStringLiteral("xfoil_airfoil.svg"));
  if (!path.has_value()) {
    return;
  }
  const FileWriteResult written =
      saveBinaryFile(toPath(*path), encoded.value(), true);
  if (!written.success) {
    showError(QStringLiteral("Export Airfoil as SVG"),
              QString::fromStdString(written.message));
    return;
  }
  statusBar()->showMessage(
      QStringLiteral("Exported %1").arg(QFileInfo(*path).fileName()));
}

void MainWindow::exportPlotPngDialog() {
  const Result<std::string> encoded = widget_->activePlotPng();
  if (encoded.isErr()) {
    showError(QStringLiteral("Export PNG"),
              QString::fromStdString(encoded.error().message));
    return;
  }
  QString suggested = QStringLiteral("xfoil_plot.png");
  const std::optional<QString> path = chooseFile(
      FileDialogMode::save, QStringLiteral("Export Active Plot as PNG"),
      pngSaveFilter(), suggested);
  if (!path.has_value()) {
    return;
  }
  const FileWriteResult written =
      saveBinaryFile(toPath(*path), encoded.value(), true);
  if (!written.success) {
    showError(QStringLiteral("Export PNG"),
              QString::fromStdString(written.message));
    return;
  }
  statusBar()->showMessage(
      QStringLiteral("Exported %1").arg(QFileInfo(*path).fileName()));
}

void MainWindow::exportPlotPdfDialog() {
  const Result<std::string> encoded = widget_->activePlotPdf();
  if (encoded.isErr()) {
    showError(QStringLiteral("Export PDF"),
              QString::fromStdString(encoded.error().message));
    return;
  }
  QString suggested = QStringLiteral("xfoil_plot.pdf");
  const std::optional<QString> path = chooseFile(
      FileDialogMode::save, QStringLiteral("Export Active Plot as PDF"),
      pdfSaveFilter(), suggested);
  if (!path.has_value()) {
    return;
  }
  const FileWriteResult written =
      saveBinaryFile(toPath(*path), encoded.value(), true);
  if (!written.success) {
    showError(QStringLiteral("Export PDF"),
              QString::fromStdString(written.message));
    return;
  }
  statusBar()->showMessage(
      QStringLiteral("Exported %1").arg(QFileInfo(*path).fileName()));
}

void MainWindow::exportPlotSvgDialog() {
  const Result<std::string> encoded = widget_->activePlotSvg();
  if (encoded.isErr()) {
    showError(QStringLiteral("Export SVG"),
              QString::fromStdString(encoded.error().message));
    return;
  }
  QString suggested = QStringLiteral("xfoil_plot.svg");
  const std::optional<QString> path = chooseFile(
      FileDialogMode::save, QStringLiteral("Export Active Plot as SVG"),
      svgSaveFilter(), suggested);
  if (!path.has_value()) {
    return;
  }
  const FileWriteResult written =
      saveBinaryFile(toPath(*path), encoded.value(), true);
  if (!written.success) {
    showError(QStringLiteral("Export SVG"),
              QString::fromStdString(written.message));
    return;
  }
  statusBar()->showMessage(
      QStringLiteral("Exported %1").arg(QFileInfo(*path).fileName()));
}

void MainWindow::showAbout() {
  const QString text =
      QStringLiteral(
          "%1 %2\n\n"
          "Copyright (C) 2026 Olaf Frommann\n"
          "\n"
          "%6\n\n"
          "XFOIL.next is based on XFOIL 6.996\n"
          "by Mark Drela and Harold Youngren.\n\n"
          "License: %5\n\n"
          "This software uses:\n"
          "\u2022 Qt %3\n"
          "\u2022 QCustomPlot %4")
          .arg(productName(), productVersion(),
               QStringLiteral(QT_VERSION_STR),
               QStringLiteral(QCUSTOMPLOT_VERSION_STR), productLicense(),
               productUrl());
  showInfo(QStringLiteral("About XFOIL.next"), text);
}

void MainWindow::closeEvent(QCloseEvent* event) {
  if (pendingClose_) {
    event->ignore();
    return;
  }
  if (widget_ != nullptr && widget_->isRunning()) {
    if (!confirm(QStringLiteral("Close XFOIL.next"),
                  QStringLiteral(
                      "Analysis is still running. Cancel and close?"))) {
      event->ignore();
      return;
    }
    pendingClose_ = true;
    widget_->cancel();
    event->ignore();
    return;
  }
  saveSettings();
  event->accept();
}

void MainWindow::schedulePendingCloseCheck() {
  QTimer::singleShot(20, this, [this]() {
    if (!pendingClose_) {
      return;
    }
    if (widget_ == nullptr || !widget_->isRunning()) {
      pendingClose_ = false;
      close();
      return;
    }
    schedulePendingCloseCheck();
  });
}

std::optional<QString> MainWindow::chooseFile(
    FileDialogMode mode, const QString& title, const QString& filter,
    const QString& suggested) const {
  return dependencies_.chooseFile(mode, title, filter, suggested);
}

std::optional<QString> MainWindow::askText(
    const QString& title, const QString& label,
    const QString& initial) const {
  return dependencies_.askText(title, label, initial);
}

std::optional<int> MainWindow::askInt(
    const QString& title, const QString& label, int initial, int minimum,
    int maximum) const {
  return dependencies_.askInt(title, label, initial, minimum, maximum);
}

bool MainWindow::confirm(const QString& title, const QString& text) const {
  return dependencies_.confirm(title, text);
}

bool MainWindow::confirmNamed(const QString& title, const QString& text,
                              const QString& objectName) const {
  return dependencies_.confirmNamed(title, text, objectName);
}

void MainWindow::showError(const QString& title,
                           const QString& text) const {
  dependencies_.showError(title, text);
}

void MainWindow::showInfo(const QString& title, const QString& text) const {
  dependencies_.showInfo(title, text);
}

}  // namespace xfoil::gui::app

// End: src/gui/app/MainWindow.cpp
