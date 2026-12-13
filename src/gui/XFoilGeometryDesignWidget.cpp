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

// File: src/gui/XFoilGeometryDesignWidget.cpp
// GDES operations UI, worker ownership, report views and name editing.

#include "xfoil/gui/XFoilGeometryDesignWidget.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <QCheckBox>
#include <QComboBox>
#include <QEvent>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHash>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QColor>
#include <QLineEdit>
#include <QPalette>
#include <QLocale>
#include <QMessageBox>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPushButton>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabWidget>
#include <QThread>
#include <QVBoxLayout>
#include <QVector>

#include "plots/GeometryDesignPlotView.h"
#include "plots/GeometryDesignReportPlotView.h"
#include "worker/GuiGeometryDesignWorker.h"

namespace xfoil::gui {
namespace {

Error busyError() {
  return Error::make(ErrorCategory::invalidState, "gui.busy",
                     "A geometry-design job is already active.", "gdes");
}

Error workerUnavailableError() {
  return Error::make(ErrorCategory::invalidState, "gui.gdesWorkerUnavailable",
                     "The geometry-design worker is not available.", "gdes");
}

Error wrongThreadError() {
  return Error::make(ErrorCategory::invalidState, "gui.wrongThread",
                     "The widget was called from a non-GUI thread.", "gdes");
}

Error workerFailureError() {
  return Error::make(ErrorCategory::internal, "gui.gdesWorkerFailure",
                     "The geometry-design worker did not return a result.",
                     "gdes");
}

QString valueText(double value) {
  return QLocale().toString(value, 'g', 12);
}

bool sameGeometryCoordinates(
    const geometry::AirfoilGeometry& first,
    const geometry::AirfoilGeometry& second) {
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

class NameActivationFilter : public QObject {
 public:
  explicit NameActivationFilter(QObject* parent) : QObject(parent) {}
  std::function<void()> activate;

  bool eventFilter(QObject* watched, QEvent* event) override {
    if (event->type() == QEvent::MouseButtonDblClick && activate) {
      auto* mouse = static_cast<QMouseEvent*>(event);
      if (mouse->button() == Qt::LeftButton) {
        activate();
        return true;
      }
    }
    return QObject::eventFilter(watched, event);
  }
};

QWidget* makeFormPage() {
  auto* page = new QWidget;
  auto* form = new QFormLayout(page);
  form->setContentsMargins(2, 2, 2, 2);
  form->setHorizontalSpacing(4);
  form->setVerticalSpacing(1);
  form->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
  form->setRowWrapPolicy(QFormLayout::WrapLongRows);
  return page;
}

QLineEdit* addNumberField(QWidget* page, const QString& label,
                          const QString& objectName) {
  auto* edit = new QLineEdit(page);
  edit->setObjectName(objectName);
  edit->setPlaceholderText(QStringLiteral("—"));
  edit->setClearButtonEnabled(false);
  edit->setMaximumWidth(95);
  edit->setMaximumHeight(20);
  qobject_cast<QFormLayout*>(page->layout())->addRow(label, edit);
  return edit;
}

QComboBox* addComboField(QWidget* page, const QString& label,
                         const QString& objectName) {
  auto* combo = new QComboBox(page);
  combo->setObjectName(objectName);
  combo->setMaximumWidth(120);
  combo->setMaximumHeight(22);
  qobject_cast<QFormLayout*>(page->layout())->addRow(label, combo);
  return combo;
}

QWidget* makeReportContent(QFormLayout*& form) {
  auto* content = new QWidget;
  form = new QFormLayout(content);
  form->setContentsMargins(6, 6, 6, 6);
  form->setHorizontalSpacing(8);
  form->setVerticalSpacing(3);
  return content;
}

QLabel* addReportValue(QFormLayout* form, const QString& label,
                       const QString& objectName) {
  auto* value = new QLabel(QStringLiteral("—"));
  value->setObjectName(objectName);
  value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  value->setFrameShape(QFrame::NoFrame);
  value->setStyleSheet(QStringLiteral(
      "QLabel { background-color: #f4f4f4; "
      "border: 1px solid #b8b8b8; border-radius: 2px; "
      "padding: 1px 4px; }"));
  value->setTextInteractionFlags(Qt::TextSelectableByMouse);
  form->addRow(label, value);
  return value;
}


}  // namespace

class XFoilGeometryDesignWidget::Impl {
 public:
  struct OperationTab {
    QComboBox* combo{};
    QStackedWidget* stack{};
    QPushButton* apply{};
    QGroupBox* frame{};
    QVector<GeometryDesignOperationKind> kinds;
    QVector<GeometryDesignReportKind> reportKinds;
  };

  struct ReportPage {
    QStackedWidget* stack{};
    QWidget* content{};
    QLabel* empty{};
  };

  explicit Impl(XFoilGeometryDesignWidget* owner) : owner_(owner) {
    ensureMetaTypes();
    buildUi();
    startWorker();
    refreshUi(false);
    clearReports();
    setStatus(QStringLiteral("No airfoil"));
  }

  ~Impl() { shutdown(); }

  void ensureMetaTypes() {
    static const int snapshot = qRegisterMetaType<
        GeometryDesignWorkerSnapshot>(
        "xfoil::gui::GeometryDesignWorkerSnapshot");
    static const int report = qRegisterMetaType<
        GeometryDesignReportResult>(
        "xfoil::gui::GeometryDesignReportResult");
    static const int error = qRegisterMetaType<xfoil::Error>("xfoil::Error");
    (void)snapshot;
    (void)report;
    (void)error;
  }

  void buildUi() {
    auto* outer = new QVBoxLayout(owner_);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    mainSplitter_ = new QSplitter(Qt::Vertical, owner_);
    mainSplitter_->setObjectName(QStringLiteral("mainSplitter"));
    mainSplitter_->setChildrenCollapsible(false);
    mainSplitter_->setSizePolicy(QSizePolicy::Expanding,
                                 QSizePolicy::Expanding);

    workspacePanel_ = new QFrame(mainSplitter_);
    workspacePanel_->setObjectName(QStringLiteral("workspacePanel"));
    workspacePanel_->setFrameShape(QFrame::StyledPanel);
    workspacePanel_->setMinimumHeight(215);
    QPalette workspacePalette = workspacePanel_->palette();
    workspacePalette.setColor(QPalette::Window, QColor(QStringLiteral("#ececec")));
    workspacePanel_->setPalette(workspacePalette);
    workspacePanel_->setAutoFillBackground(true);
    workspacePanel_->setSizePolicy(QSizePolicy::Preferred,
                                   QSizePolicy::Preferred);

    auto* workspaceLayout = new QVBoxLayout(workspacePanel_);
    workspaceLayout->setContentsMargins(6, 4, 6, 4);
    workspaceLayout->setSpacing(4);

    buildHeader(workspaceLayout);
    operationsPanel_ = new QFrame(workspacePanel_);
    operationsPanel_->setObjectName(QStringLiteral("geometryOperationsPanel"));
    operationsPanel_->setFrameShape(QFrame::StyledPanel);
    QPalette operationsPalette = operationsPanel_->palette();
    operationsPalette.setColor(QPalette::Window,
                               QColor(QStringLiteral("#f4f4f4")));
    operationsPanel_->setPalette(operationsPalette);
    operationsPanel_->setAutoFillBackground(true);
    operationsPanel_->setStyleSheet(QStringLiteral(
        "QFrame#geometryOperationsPanel { background-color: #f4f4f4; "
        "border: 1px solid #b8b8b8; }"));
    auto* operationsPanelLayout = new QVBoxLayout(operationsPanel_);
    operationsPanelLayout->setContentsMargins(3, 3, 3, 3);
    operationsPanelLayout->setSpacing(0);
    operationsRow_ = new QWidget(operationsPanel_);
    operationsRow_->setObjectName(QStringLiteral("operationsRow"));
    operationsRow_->setSizePolicy(QSizePolicy::Expanding,
                                  QSizePolicy::Preferred);
    operationsRowLayout_ = new QHBoxLayout(operationsRow_);
    operationsRowLayout_->setContentsMargins(0, 0, 0, 0);
    operationsRowLayout_->setSpacing(4);
    operationsPanelLayout->addWidget(operationsRow_);
    workspaceLayout->addWidget(operationsPanel_, 1);

    resultSplitter_ = new QSplitter(Qt::Horizontal, mainSplitter_);
    resultSplitter_->setObjectName(QStringLiteral("resultSplitter"));
    resultSplitter_->setChildrenCollapsible(false);
    resultTabs_ = new QTabWidget(resultSplitter_);
    resultTabs_->setObjectName(QStringLiteral("resultTabs"));
    resultTabs_->setDocumentMode(true);
    plot_ = new GeometryDesignPlotView(resultTabs_);
    plot_->setObjectName(QStringLiteral("geometryDesignView"));
    resultTabs_->addTab(plot_, QStringLiteral("Geometry"));
    cornerPlot_ = new GeometryDesignReportPlotView(
        GeometryDesignReportPlotView::Kind::cornerAngles, resultTabs_);
    cornerPlot_->setObjectName(QStringLiteral("cornerAnglesPlotView"));
    resultTabs_->addTab(cornerPlot_, QStringLiteral("Corner Angles"));
    curvaturePlot_ = new GeometryDesignReportPlotView(
        GeometryDesignReportPlotView::Kind::curvature, resultTabs_);
    curvaturePlot_->setObjectName(QStringLiteral("curvaturePlotView"));
    resultTabs_->addTab(curvaturePlot_, QStringLiteral("Curvature"));
    resultSplitter_->addWidget(resultTabs_);

    reportPanel_ = new QFrame(resultSplitter_);
    reportPanel_->setObjectName(QStringLiteral("reportPanel"));
    reportPanel_->setFrameShape(QFrame::StyledPanel);
    auto* reportLayout = new QVBoxLayout(reportPanel_);
    reportLayout->setContentsMargins(4, 4, 4, 4);
    reportLayout->setSpacing(2);
    auto* reportTitle = new QLabel(QStringLiteral("Report"), reportPanel_);
    QFont titleFont = reportTitle->font();
    titleFont.setBold(true);
    reportTitle->setFont(titleFont);
    reportLayout->addWidget(reportTitle);
    reportTabs_ = new QTabWidget(reportPanel_);
    reportTabs_->setObjectName(QStringLiteral("reportTabs"));
    reportTabs_->setDocumentMode(true);
    reportLayout->addWidget(reportTabs_, 1);
    reportPanel_->setAutoFillBackground(true);
    reportPanel_->setStyleSheet(QStringLiteral(
        "QFrame#reportPanel { background-color: #f4f4f4; "
        "border: 1px solid #b8b8b8; } "
        "QTabWidget#reportTabs::pane { background-color: #ffffff; "
        "border: 1px solid #b8b8b8; } "
        "QTabWidget#reportTabs QWidget { background-color: #ffffff; }"));
    resultSplitter_->addWidget(reportPanel_);
    resultSplitter_->setStretchFactor(0, 7);
    resultSplitter_->setStretchFactor(1, 3);
    resultSplitter_->setSizes({700, 300});

    mainSplitter_->addWidget(workspacePanel_);
    mainSplitter_->addWidget(resultSplitter_);
    mainSplitter_->setStretchFactor(0, 1);
    mainSplitter_->setStretchFactor(1, 2);
    mainSplitter_->setSizes({260, 380});
    outer->addWidget(mainSplitter_, 1);

    buildOperationTabs();
    buildReportPanel();
    connectControls();
    installFieldTooltips();
    equalizeOperationFrameHeights();
    owner_->setMinimumSize(960, 620);
  }

  void buildHeader(QVBoxLayout* workspaceLayout) {
    auto* headerRow = new QWidget(workspacePanel_);
    headerRow->setObjectName(QStringLiteral("geometryWorkspaceHeaderRow"));
    auto* headerLayout = new QHBoxLayout(headerRow);
    headerLayout->setContentsMargins(0, 0, 0, 0);
    headerLayout->setSpacing(4);

    auto* nameTitle = new QFrame(headerRow);
    nameTitle->setObjectName(QStringLiteral("airfoilNameTitle"));
    nameTitle->setFrameShape(QFrame::StyledPanel);
    nameTitle->setStyleSheet(
        QStringLiteral("QFrame#airfoilNameTitle { background-color: #f4f4f4; "
                       "border: 1px solid #b8b8b8; }"));
    nameTitle->setFixedHeight(36);
    auto* nameRow = new QHBoxLayout(nameTitle);
    nameRow->setContentsMargins(4, 2, 4, 2);
    nameRow->setSpacing(6);
    auto* airfoilTitle = new QLabel(QStringLiteral("Airfoil:"),
                                    nameTitle);
    nameRow->addWidget(airfoilTitle);
    airfoilNameLabel_ = new QLabel(QStringLiteral("none"), nameTitle);
    airfoilNameLabel_->setObjectName(QStringLiteral("airfoilNameLabel"));
    QFont nameFont = airfoilNameLabel_->font();
    nameFont.setBold(true);
    airfoilNameLabel_->setFont(nameFont);
    nameRow->addWidget(airfoilNameLabel_);
    nameRow->addStretch(1);

    nameFilter_ = new NameActivationFilter(owner_);
    nameFilter_->activate = [this]() { startNameEdit(); };
    QWidget* const nameTargets[] = {
        nameTitle, airfoilTitle, airfoilNameLabel_};
    for (QWidget* target : nameTargets) {
      target->setToolTip(
          QStringLiteral("Double-click to rename the working airfoil."));
      target->installEventFilter(nameFilter_);
    }

    auto* pointsTitle = new QLabel(QStringLiteral("Points:"),
                                   nameTitle);
    nameRow->addWidget(pointsTitle);
    pointsValueLabel_ = new QLabel(QStringLiteral("0"), nameTitle);
    pointsValueLabel_->setObjectName(QStringLiteral("pointsValueLabel"));
    pointsValueLabel_->setMinimumWidth(42);
    nameRow->addWidget(pointsValueLabel_);

    auto* stateTitle = new QLabel(QStringLiteral("State:"), nameTitle);
    nameRow->addWidget(stateTitle);
    stateValueLabel_ = new QLabel(QStringLiteral("No airfoil"), nameTitle);
    stateValueLabel_->setObjectName(QStringLiteral("stateValueLabel"));
    nameRow->addWidget(stateValueLabel_);
    nameRow->addStretch(1);

    resetButton_ = new QPushButton(QStringLiteral("Reset to source"),
                                   workspacePanel_);
    resetButton_->setObjectName(QStringLiteral("resetToSourceButton"));
    resetButton_->setToolTip(
        QStringLiteral("Restore the working airfoil from the source."));
    nameRow->addWidget(resetButton_);

    showSourceCheckBox_ =
        new QCheckBox(QStringLiteral("Show source airfoil"),
                      workspacePanel_);
    showSourceCheckBox_->setObjectName(
        QStringLiteral("showSourceAirfoilCheckBox"));
    showSourceCheckBox_->setChecked(true);
    showSourceCheckBox_->setToolTip(
        QStringLiteral("Show the unchanged source contour behind the "
                       "working airfoil."));
    nameRow->addWidget(showSourceCheckBox_);

    scaleModeCombo_ = new QComboBox(nameTitle);
    scaleModeCombo_->setObjectName(QStringLiteral("scaleModeCombo"));
    scaleModeCombo_->addItem(QStringLiteral("Proportional"));
    scaleModeCombo_->addItem(QStringLiteral("Maximum Y scale"));
    scaleModeCombo_->setCurrentIndex(0);
    scaleModeCombo_->setMinimumWidth(120);
    scaleModeCombo_->setMaximumWidth(150);
    scaleModeCombo_->setMaximumHeight(22);
    scaleModeCombo_->setToolTip(
        QStringLiteral("Y-axis view: maximize the Y range for detail, or "
                       "keep X and Y proportional."));
    nameRow->addWidget(scaleModeCombo_);
    headerLayout->addWidget(nameTitle, 1);

    transferHost_ = new QFrame(headerRow);
    transferHost_->setObjectName(QStringLiteral("geometryTransferHost"));
    transferHost_->setFrameShape(QFrame::StyledPanel);
    transferHost_->setStyleSheet(
        QStringLiteral("QFrame#geometryTransferHost { "
                       "background-color: #f4f4f4; "
                       "border: 1px solid #b8b8b8; }"));
    transferHost_->setFixedHeight(36);
    auto* hostLayout = new QHBoxLayout(transferHost_);
    hostLayout->setContentsMargins(2, 0, 2, 0);
    hostLayout->setSpacing(2);
    headerLayout->addWidget(transferHost_);

    workspaceLayout->addWidget(headerRow);
  }

  QWidget* makeOperationPage(const QString& /*title*/) {
    return makeFormPage();
  }

  void addOperation(OperationTab& tab, const QString& label,
                    GeometryDesignOperationKind kind, QWidget* page) {
    tab.kinds.push_back(kind);
    tab.combo->addItem(label);
    tab.stack->addWidget(page);
  }

  void addReportOperation(OperationTab& tab, const QString& label,
                          GeometryDesignReportKind kind) {
    tab.reportKinds.push_back(kind);
    tab.combo->addItem(label);
    tab.stack->addWidget(makeOperationPage(label));
  }

  OperationTab makeOperationTab(const QString& title,
                                const QString& comboName,
                                const QString& buttonName,
                                const QString& buttonText,
                                const QString& singleOperation = {}) {
    OperationTab tab;
    auto* page = new QGroupBox(title, operationsRow_);
    page->setObjectName(QStringLiteral("operationFrame"));
    page->setMinimumWidth(160);
    QPalette framePalette = page->palette();
    framePalette.setColor(QPalette::Window, QColor(QStringLiteral("#fbfbfb")));
    page->setPalette(framePalette);
    page->setAutoFillBackground(true);
    page->setSizePolicy(QSizePolicy::Expanding,
                        QSizePolicy::Preferred);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(4, 3, 4, 3);
    layout->setSpacing(2);
    auto* top = new QHBoxLayout();
    top->setContentsMargins(0, 0, 0, 0);
    tab.combo = new QComboBox(page);
    tab.combo->setObjectName(comboName);
    tab.combo->setMinimumWidth(90);
    tab.combo->setMaximumHeight(22);
    if (singleOperation.isEmpty()) {
      top->addWidget(tab.combo, 1);
    } else {
      tab.combo->hide();
      auto* single = new QLineEdit(singleOperation, page);
      single->setObjectName(QStringLiteral("singleOperationDisplay"));
      single->setReadOnly(true);
      single->setFocusPolicy(Qt::NoFocus);
      single->setMinimumWidth(90);
      single->setMaximumHeight(22);
      single->setStyleSheet(QStringLiteral(
          "QLineEdit { background-color: white; color: black; "
          "border: 1px solid #808080; border-radius: 2px; "
          "padding: 1px 6px; }"));
      top->addWidget(single, 1);
    }
    tab.apply = new QPushButton(buttonText, page);
    tab.apply->setObjectName(buttonName);
    tab.apply->setMaximumWidth(buttonText == QStringLiteral("Calculate")
                                   ? 78
                                   : 64);
    tab.apply->setMaximumHeight(22);
    top->addWidget(tab.apply);
    layout->addLayout(top);
    tab.stack = new QStackedWidget(page);
    tab.stack->setObjectName(QStringLiteral("parameterStack"));
    layout->addWidget(tab.stack, 1);
    tab.frame = page;

    operationsRowLayout_->addWidget(page, 1);
    return tab;
  }

  void buildOperationTabs() {
    OperationTab transform = makeOperationTab(
        QStringLiteral("Transform"), QStringLiteral("transformOperationCombo"),
        QStringLiteral("transformApplyButton"), QStringLiteral("Apply"));
    auto* sym = makeOperationPage(QStringLiteral("Symmetry"));
    auto* symTarget = new QComboBox(sym);
    symTarget->setObjectName(QStringLiteral("symmetryTargetCombo"));
    symTarget->addItem(QStringLiteral("Disable"), false);
    symTarget->addItem(QStringLiteral("Enable"), true);
    qobject_cast<QFormLayout*>(sym->layout())->addRow(
        QStringLiteral("Target"), symTarget);
    addOperation(transform, QStringLiteral("Symmetry"),
                 GeometryDesignOperationKind::symmetry, sym);

    auto* rotate = makeOperationPage(QStringLiteral("Rotate"));
    addNumberField(rotate, QStringLiteral("Angle"), QStringLiteral("rotateAngleEdit"));
    auto* rotateUnit = addComboField(
        rotate, QStringLiteral("Unit"), QStringLiteral("rotateUnitCombo"));
    rotateUnit->addItem(QStringLiteral("Degrees"));
    rotateUnit->addItem(QStringLiteral("Radians"));
    addOperation(transform, QStringLiteral("Rotate"),
                 GeometryDesignOperationKind::rotate, rotate);

    auto* translate = makeOperationPage(QStringLiteral("Translate"));
    addNumberField(translate, QStringLiteral("dx"),
                   QStringLiteral("translateDxEdit"));
    addNumberField(translate, QStringLiteral("dy"),
                   QStringLiteral("translateDyEdit"));
    addOperation(transform, QStringLiteral("Translate"),
                 GeometryDesignOperationKind::translate, translate);

    auto* scale = makeOperationPage(QStringLiteral("Scale"));
    addNumberField(scale, QStringLiteral("X factor"),
                   QStringLiteral("scaleXFactorEdit"));
    addNumberField(scale, QStringLiteral("Y factor"),
                   QStringLiteral("scaleYFactorEdit"));
    addOperation(transform, QStringLiteral("Scale"),
                 GeometryDesignOperationKind::scale, scale);

    auto* topBottom = makeOperationPage(QStringLiteral("Scale top/bottom"));
    addNumberField(topBottom, QStringLiteral("Top Y factor"),
                   QStringLiteral("topFactorEdit"));
    addNumberField(topBottom, QStringLiteral("Bottom Y factor"),
                   QStringLiteral("bottomFactorEdit"));
    addOperation(transform, QStringLiteral("Scale top/bottom"),
                 GeometryDesignOperationKind::scaleTopBottomY, topBottom);

    auto* linear = makeOperationPage(QStringLiteral("Linear Y scale"));
    addNumberField(linear, QStringLiteral("Station 1"),
                   QStringLiteral("linearStation1Edit"));
    addNumberField(linear, QStringLiteral("Factor 1"),
                   QStringLiteral("linearFactor1Edit"));
    addNumberField(linear, QStringLiteral("Station 2"),
                   QStringLiteral("linearStation2Edit"));
    addNumberField(linear, QStringLiteral("Factor 2"),
                   QStringLiteral("linearFactor2Edit"));
    addOperation(transform, QStringLiteral("Linear Y scale"),
                 GeometryDesignOperationKind::linearYScale, linear);

    addOperation(transform, QStringLiteral("Align chord line"),
                 GeometryDesignOperationKind::alignChordLine,
                 makeOperationPage(QStringLiteral("Align chord line")));
    addOperation(transform, QStringLiteral("Normalize to unit chord"),
                 GeometryDesignOperationKind::normalizeToUnitChord,
                 makeOperationPage(QStringLiteral("Normalize to unit chord")));

    auto* normals = makeOperationPage(QStringLiteral("Move surface normals"));
    addNumberField(normals, QStringLiteral("Distance"),
                   QStringLiteral("normalDistanceEdit"));
    addOperation(transform, QStringLiteral("Move surface normals"),
                 GeometryDesignOperationKind::moveSurfaceNormals, normals);
    operationTabs_.push_back(transform);

    OperationTab shape = makeOperationTab(
        QStringLiteral("Shape"), QStringLiteral("shapeOperationCombo"),
        QStringLiteral("shapeApplyButton"), QStringLiteral("Apply"));
    auto* gap = makeOperationPage(QStringLiteral("Trailing-edge gap"));
    addNumberField(gap, QStringLiteral("Gap"), QStringLiteral("tgapGapEdit"));
    addNumberField(gap, QStringLiteral("DOC"), QStringLiteral("tgapDocEdit"));
    addNumberField(gap, QStringLiteral("FTB"), QStringLiteral("tgapFtbEdit"));
    addOperation(shape, QStringLiteral("Trailing-edge gap"),
                 GeometryDesignOperationKind::trailingEdgeGap, gap);

    auto* lera = makeOperationPage(QStringLiteral("Leading-edge radius"));
    addNumberField(lera, QStringLiteral("Radius factor"),
                   QStringLiteral("leraRadiusFactorEdit"));
    addNumberField(lera, QStringLiteral("DOC"),
                   QStringLiteral("leraDocEdit"));
    addOperation(shape, QStringLiteral("Leading-edge radius"),
                 GeometryDesignOperationKind::leadingEdgeRadius, lera);
    addOperation(shape, QStringLiteral("Square trailing edge"),
                 GeometryDesignOperationKind::squareTrailingEdge,
                 makeOperationPage(QStringLiteral("Square trailing edge")));

    auto* circle = makeOperationPage(QStringLiteral("Trailing-edge circle"));
    addNumberField(circle, QStringLiteral("Points per side"),
                   QStringLiteral("circlePointsEdit"));
    addOperation(shape, QStringLiteral("Trailing-edge circle"),
                 GeometryDesignOperationKind::trailingEdgeCircle, circle);

    auto* tfac = makeOperationPage(QStringLiteral("Scale thickness/camber"));
    addNumberField(tfac, QStringLiteral("Thickness factor (1 = unchanged)"),
                   QStringLiteral("tfacThicknessEdit"));
    addNumberField(tfac, QStringLiteral("Camber factor (1 = unchanged)"),
                   QStringLiteral("tfacCamberEdit"));
    addOperation(shape, QStringLiteral("Scale thickness/camber"),
                 GeometryDesignOperationKind::scaleThicknessCamber, tfac);

    auto* tset = makeOperationPage(QStringLiteral("Set thickness/camber"));
    addNumberField(tset, QStringLiteral("Max thickness"),
                   QStringLiteral("tsetThicknessEdit"));
    addNumberField(tset, QStringLiteral("Max camber"),
                   QStringLiteral("tsetCamberEdit"));
    auto* tsetHint = new QLabel(
        QStringLiteral("Zero-camber profiles: a nonzero camber target is "
                       "rejected; use a cambered geometry."),
        tset);
    tsetHint->setObjectName(QStringLiteral("tsetSymmetricHint"));
    tsetHint->setWordWrap(true);
    tsetHint->setStyleSheet(
        QStringLiteral("QLabel { color: #6a4c00; background: #fff4d6; "
                       "border: 1px solid #e0c36a; border-radius: 3px; "
                       "padding: 2px; }"));
    qobject_cast<QFormLayout*>(tset->layout())->addRow(tsetHint);
    addOperation(shape, QStringLiteral("Set thickness/camber"),
                 GeometryDesignOperationKind::setThicknessCamberTargets,
                 tset);

    auto* high = makeOperationPage(QStringLiteral("Move high points"));
    addNumberField(high, QStringLiteral("Thickness x"),
                   QStringLiteral("highThicknessEdit"));
    addNumberField(high, QStringLiteral("Camber x"),
                   QStringLiteral("highCamberEdit"));
    addOperation(shape, QStringLiteral("Move high points"),
                 GeometryDesignOperationKind::moveHighPoints, high);
    operationTabs_.push_back(shape);

    OperationTab flap = makeOperationTab(
        QStringLiteral("Flap"), QStringLiteral("flapOperationCombo"),
        QStringLiteral("flapApplyButton"), QStringLiteral("Apply"),
        QStringLiteral("Deflect flap"));
    auto* flapPage = makeOperationPage(QStringLiteral("Deflect flap"));
    addNumberField(flapPage, QStringLiteral("Hinge X"),
                   QStringLiteral("flapHingeXEdit"));
    addNumberField(flapPage, QStringLiteral("Hinge Y"),
                   QStringLiteral("flapHingeYEdit"));
    addNumberField(flapPage, QStringLiteral("Deflection [deg]"),
                   QStringLiteral("flapDeflectionEdit"));
    addOperation(flap, QStringLiteral("Deflect flap"),
                 GeometryDesignOperationKind::flap, flapPage);
    operationTabs_.push_back(flap);

    OperationTab refinement = makeOperationTab(
        QStringLiteral("Refinement"), QStringLiteral("refinementOperationCombo"),
        QStringLiteral("refinementApplyButton"), QStringLiteral("Apply"));
    auto* cadd = makeOperationPage(QStringLiteral("Add corner points"));
    addNumberField(cadd, QStringLiteral("Angle tolerance [deg]"),
                   QStringLiteral("caddAngleEdit"));
    auto* mode = addComboField(cadd, QStringLiteral("Spline mode"),
                               QStringLiteral("caddSplineModeCombo"));
    mode->addItem(QStringLiteral("Uniform"), static_cast<int>(CaddSplineMode::uniform));
    mode->addItem(QStringLiteral("Arc length"), static_cast<int>(CaddSplineMode::arcLength));
    addNumberField(cadd, QStringLiteral("X range start"),
                   QStringLiteral("caddXrf1Edit"));
    addNumberField(cadd, QStringLiteral("X range end"),
                   QStringLiteral("caddXrf2Edit"));
    addOperation(refinement, QStringLiteral("Add corner points"),
                 GeometryDesignOperationKind::addCornerPoints, cadd);
    addOperation(refinement, QStringLiteral("Respline arc length (expert)"),
                 GeometryDesignOperationKind::resplineArcLength,
                 makeOperationPage(QStringLiteral("Respline arc length")));
    operationTabs_.push_back(refinement);

    OperationTab reports = makeOperationTab(
        QStringLiteral("Reports"), QStringLiteral("reportOperationCombo"),
        QStringLiteral("reportCalculateButton"), QStringLiteral("Calculate"));
    addReportOperation(reports, QStringLiteral("Center point"),
                       GeometryDesignReportKind::centerPoint);
    auto* centerPage = reports.stack->widget(0);
    addNumberField(centerPage, QStringLiteral("x/c"),
                   QStringLiteral("reportCenterXocEdit"));
    addNumberField(centerPage, QStringLiteral("y/t"),
                   QStringLiteral("reportCenterYotEdit"));
    addReportOperation(reports, QStringLiteral("Bending properties"),
                       GeometryDesignReportKind::bending);
    operationTabs_.push_back(reports);
    reportTab_ = reports;

    for (OperationTab& tab : operationTabs_) {
      QObject::connect(tab.combo, QOverload<int>::of(&QComboBox::currentIndexChanged),
                       owner_, [this, &tab](int index) {
                         tab.stack->setCurrentIndex(index);
                         refreshActionStates();
                       });
    }

    for (int index = 0; index < static_cast<int>(operationTabs_.size());
         ++index) {
      QObject::connect(operationTabs_[static_cast<std::size_t>(index)].apply,
                       &QPushButton::clicked, owner_, [this, index]() {
                         if (index == 4) {
                           calculateReportFromPanel();
                         } else {
                           applyOperationFromPanel(index);
                         }
                       });
    }
  }

  void installFieldTooltips() {
    const QHash<QString, QString> tips = {
        {QStringLiteral("transformOperationCombo"),
         QStringLiteral("Select the Transform operation.")},
        {QStringLiteral("shapeOperationCombo"),
         QStringLiteral("Select the Shape operation.")},
        {QStringLiteral("flapOperationCombo"),
         QStringLiteral("Deflect flap is the canonical Flap operation.")},
        {QStringLiteral("refinementOperationCombo"),
         QStringLiteral("Select the Refinement operation.")},
        {QStringLiteral("reportOperationCombo"),
         QStringLiteral("Select the manual report to calculate.")},
        {QStringLiteral("symmetryTargetCombo"),
         QStringLiteral("Symmetry: Disable leaves coordinates unchanged; "
                        "Enable applies the canonical zero-camber symmetry.")},
        {QStringLiteral("rotateAngleEdit"),
         QStringLiteral("Rotation angle; positive is counter-clockwise.")},
        {QStringLiteral("rotateUnitCombo"),
         QStringLiteral("Angle unit for the rotation: degrees or radians.")},
        {QStringLiteral("translateDxEdit"),
         QStringLiteral("Translation in x in the current geometry units.")},
        {QStringLiteral("translateDyEdit"),
         QStringLiteral("Translation in y in the current geometry units.")},
        {QStringLiteral("scaleXFactorEdit"),
         QStringLiteral("X scale factor about the origin; 1 keeps the x "
                        "coordinates.")},
        {QStringLiteral("scaleYFactorEdit"),
         QStringLiteral("Y scale factor about the origin; 1 keeps the y "
                        "coordinates.")},
        {QStringLiteral("topFactorEdit"),
         QStringLiteral("Y scale factor for the upper surface.")},
        {QStringLiteral("bottomFactorEdit"),
         QStringLiteral("Y scale factor for the lower surface.")},
        {QStringLiteral("linearStation1Edit"),
         QStringLiteral("First x/c station for the linear Y scale.")},
        {QStringLiteral("linearFactor1Edit"),
         QStringLiteral("Y factor at the first station.")},
        {QStringLiteral("linearStation2Edit"),
         QStringLiteral("Second x/c station; it must differ from the first.")},
        {QStringLiteral("linearFactor2Edit"),
         QStringLiteral("Y factor at the second station.")},
        {QStringLiteral("normalDistanceEdit"),
         QStringLiteral("Displacement along the current surface normals in "
                        "geometry units.")},
        {QStringLiteral("tgapGapEdit"),
         QStringLiteral("Desired trailing-edge gap in the current geometry "
                        "units.")},
        {QStringLiteral("tgapDocEdit"),
         QStringLiteral("DOC: blend distance as a chord fraction in [0,1]. "
                        "0 changes almost only the TE; 1 blends over the "
                        "chord. Values outside are clamped.")},
        {QStringLiteral("tgapFtbEdit"),
         QStringLiteral("FTB: top/bottom split in [-1,1]. 0 is symmetric; "
                        "+1 puts the gap on the upper side, -1 on the lower "
                        "side. Values outside are clamped.")},
        {QStringLiteral("leraRadiusFactorEdit"),
         QStringLiteral("Relative leading-edge radius factor (new/old); 1 "
                        "keeps the radius.")},
        {QStringLiteral("leraDocEdit"),
         QStringLiteral("DOC: leading-edge blend distance as a chord "
                        "fraction in [0.001,1]. Values outside are "
                        "clamped.")},
        {QStringLiteral("circlePointsEdit"),
         QStringLiteral("Points inserted per side; 0 is the square-TE "
                        "limit.")},
        {QStringLiteral("tfacThicknessEdit"),
         QStringLiteral("Relative thickness factor; 1 keeps the thickness.")},
        {QStringLiteral("tfacCamberEdit"),
         QStringLiteral("Relative camber factor; 1 keeps the camber.")},
        {QStringLiteral("tsetThicknessEdit"),
         QStringLiteral("Requested maximum thickness in geometry units.")},
        {QStringLiteral("tsetCamberEdit"),
         QStringLiteral("Requested maximum camber; a nonzero target "
                        "requires an already cambered geometry.")},
        {QStringLiteral("highThicknessEdit"),
         QStringLiteral("x position of maximum thickness; <= 0 keeps the "
                        "current location.")},
        {QStringLiteral("highCamberEdit"),
         QStringLiteral("x position of maximum camber; <= 0 keeps the "
                        "current location.")},
        {QStringLiteral("caddAngleEdit"),
         QStringLiteral("Corner-angle tolerance in degrees.")},
        {QStringLiteral("caddSplineModeCombo"),
         QStringLiteral("Spline parameterization used during refinement.")},
        {QStringLiteral("caddXrf1Edit"),
         QStringLiteral("Start of the x refinement range.")},
        {QStringLiteral("caddXrf2Edit"),
         QStringLiteral("End of the x refinement range.")},
        {QStringLiteral("flapHingeXEdit"),
         QStringLiteral("Flap hinge x in the current geometry coordinates.")},
        {QStringLiteral("flapHingeYEdit"),
         QStringLiteral("Flap hinge y in the current geometry coordinates.")},
        {QStringLiteral("flapDeflectionEdit"),
         QStringLiteral("Flap rotation angle in degrees.")},
        {QStringLiteral("reportCenterXocEdit"),
         QStringLiteral("x/c location for the center-point report.")},
        {QStringLiteral("reportCenterYotEdit"),
         QStringLiteral("y/t location for the center-point report.")},
        {QStringLiteral("scaleModeCombo"),
         QStringLiteral("Plot Y scaling: keep X/Y proportional or maximize "
                        "Y detail. The current mode is preserved across "
                        "operations.")},
        {QStringLiteral("singleOperationDisplay"),
         QStringLiteral("Flap has one canonical operation: Deflect flap.")}};
    for (QLineEdit* edit : owner_->findChildren<QLineEdit*>()) {
      const auto it = tips.constFind(edit->objectName());
      if (it != tips.constEnd()) {
        edit->setToolTip(*it);
      }
    }
    for (QComboBox* combo : owner_->findChildren<QComboBox*>()) {
      const auto it = tips.constFind(combo->objectName());
      if (it != tips.constEnd()) {
        combo->setToolTip(*it);
      }
    }
  }

  void equalizeOperationFrameHeights() {
    int height = 0;
    for (const OperationTab& tab : operationTabs_) {
      if (tab.frame != nullptr) {
        height = std::max(height, tab.frame->minimumSizeHint().height());
      }
    }
    for (OperationTab& tab : operationTabs_) {
      if (tab.frame != nullptr) {
        tab.frame->setFixedHeight(height);
      }
    }
  }

  void buildReportPanel() {
    auto* centerContent = makeReportContent(centerForm_);
    centerContent->setObjectName(QStringLiteral("centerPointReportContent"));
    const std::array<const char*, 10> centerNames = {
        "centerTopFoundValue", "centerTopConvergedValue",
        "centerTopXValue", "centerTopYValue", "centerMiddleXValue",
        "centerMiddleYValue", "centerBottomFoundValue",
        "centerBottomConvergedValue", "centerBottomXValue",
        "centerBottomYValue"};
    const std::array<const char*, 10> centerLabels = {
        "Top found", "Top converged", "Top x", "Top y", "Middle x",
        "Middle y", "Bottom found", "Bottom converged", "Bottom x",
        "Bottom y"};
    for (std::size_t index = 0; index < centerValues_.size(); ++index) {
      centerValues_[index] = addReportValue(
          centerForm_, QString::fromLatin1(centerLabels[index]),
          QString::fromLatin1(centerNames[index]));
    }
    centerPage_ = addReportPage(QStringLiteral("Center Point"),
                                centerContent,
                                QStringLiteral("centerPointReportEmpty"));

    auto* bendingContent = makeReportContent(bendingForm_);
    bendingContent->setObjectName(QStringLiteral("bendingReportContent"));
    const std::array<const char*, 16> bendingNames = {
        "bendingAreaValue", "bendingSlenValue", "bendingXminValue",
        "bendingXmaxValue", "bendingYminValue", "bendingYmaxValue",
        "bendingXcValue", "bendingYcValue", "bendingXctValue",
        "bendingYctValue", "bendingAixxValue", "bendingAiyyValue",
        "bendingAixxtValue", "bendingAiyytValue", "bendingAjValue",
        "bendingAjtValue"};
    const std::array<const char*, 16> bendingLabels = {
        "Area", "Slen", "x min", "x max", "y min", "y max", "xc", "yc",
        "xct", "yct", "aixx", "aiyy", "aixxt", "aiyyt", "aj", "ajt"};
    for (std::size_t index = 0; index < bendingValues_.size(); ++index) {
      bendingValues_[index] = addReportValue(
          bendingForm_, QString::fromLatin1(bendingLabels[index]),
          QString::fromLatin1(bendingNames[index]));
    }
    bendingPage_ = addReportPage(QStringLiteral("Bending"),
                                 bendingContent,
                                 QStringLiteral("bendingReportEmpty"));

  }

  ReportPage addReportPage(const QString& title, QWidget* content,
                           const QString& emptyName) {
    auto* stack = new QStackedWidget(reportTabs_);
    auto* empty = new QLabel(QStringLiteral("No report calculated"), stack);
    empty->setObjectName(emptyName);
    empty->setAlignment(Qt::AlignCenter);
    stack->addWidget(empty);
    stack->addWidget(content);
    stack->setCurrentWidget(empty);
    reportTabs_->addTab(stack, title);
    return ReportPage{stack, content, empty};
  }

  void connectControls() {
    QObject::connect(resetButton_, &QPushButton::clicked, owner_,
                     [this]() { (void)resetToSource(); });
    QObject::connect(showSourceCheckBox_, &QCheckBox::toggled, owner_,
                     [this](bool checked) { setShowSourceAirfoil(checked); });
    QObject::connect(scaleModeCombo_, QOverload<int>::of(
                         &QComboBox::currentIndexChanged),
                     owner_, [this](int index) {
                       plot_->setScaleMode(
                           index == 0
                               ? GeometryDesignPlotView::ScaleMode::proportional
                               : GeometryDesignPlotView::ScaleMode::maximizeY);
                     });
    for (QLineEdit* edit : owner_->findChildren<QLineEdit*>()) {
      QObject::connect(edit, &QLineEdit::textChanged, owner_,
                       [this]() { refreshActionStates(); });
    }
  }

  void startWorker() {
    thread_ = new QThread(owner_);
    worker_ = new GuiGeometryDesignWorker();
    worker_->moveToThread(thread_);
    QObject::connect(
        worker_, &GuiGeometryDesignWorker::mutationFinished, owner_,
        [this](qulonglong jobId, bool success, Error error,
               GeometryDesignWorkerSnapshot snapshot) {
          onMutationFinished(jobId, success, std::move(error),
                             std::move(snapshot));
        },
        Qt::QueuedConnection);
    QObject::connect(
        worker_, &GuiGeometryDesignWorker::reportFinished, owner_,
        [this](qulonglong jobId, bool success, Error error,
               GeometryDesignReportResult report) {
          onReportFinished(jobId, success, std::move(error),
                           std::move(report));
        },
        Qt::QueuedConnection);
    thread_->start();
    workerReady_ = true;
  }

  void shutdown() {
    if (shutdown_) {
      return;
    }
    shutdown_ = true;
    if (worker_ != nullptr) {
      QObject::disconnect(worker_, nullptr, nullptr, nullptr);
    }
    if (thread_ != nullptr) {
      thread_->quit();
      thread_->wait();
    }
    delete worker_;
    worker_ = nullptr;
    delete thread_;
    thread_ = nullptr;
    workerReady_ = false;
  }

  template <typename Function>
  std::optional<decltype(std::declval<Function>()())> invokeWorker(
      Function&& function) {
    if (!workerReady_ || worker_ == nullptr || thread_ == nullptr ||
        !thread_->isRunning() || QThread::currentThread() != owner_->thread()) {
      return std::nullopt;
    }
    std::optional<decltype(std::declval<Function>()())> result;
    const bool invoked = QMetaObject::invokeMethod(
        worker_, [&function, &result]() { result.emplace(function()); },
        Qt::BlockingQueuedConnection);
    if (!invoked) {
      return std::nullopt;
    }
    return result;
  }

  [[nodiscard]]
  Result<void> checkSynchronousCall() {
    if (QThread::currentThread() != owner_->thread()) {
      return Result<void>::fail(wrongThreadError());
    }
    if (busy_) {
      return Result<void>::fail(busyError());
    }
    if (!workerReady_) {
      return Result<void>::fail(workerUnavailableError());
    }
    return Result<void>::ok();
  }

  Result<void> setGeometry(geometry::AirfoilGeometry geometry) {
    if (const Result<void> check = checkSynchronousCall(); check.isErr()) {
      return check;
    }
    const auto result = invokeWorker(
        [this, geometry = std::move(geometry)]() mutable {
          return worker_->setGeometry(std::move(geometry));
        });
    if (!result.has_value()) {
      return Result<void>::fail(workerFailureError());
    }
    if (result->isErr()) {
      return Result<void>::fail(result->error());
    }
    applySnapshot(result->value(), true);
    clearReports();
    setStatus(QStringLiteral("Geometry adopted"));
    return Result<void>::ok();
  }

  Result<void> resetToSource() {
    if (const Result<void> check = checkSynchronousCall(); check.isErr()) {
      return check;
    }
    const auto result = invokeWorker([this]() {
      return worker_->resetToSource();
    });
    if (!result.has_value()) {
      return Result<void>::fail(workerFailureError());
    }
    if (result->isErr()) {
      return Result<void>::fail(result->error());
    }
    applySnapshot(result->value(), true);
    clearReports();
    setStatus(QStringLiteral("Reset to source"));
    return Result<void>::ok();
  }

  Result<void> setName(std::string_view name) {
    if (const Result<void> check = checkSynchronousCall(); check.isErr()) {
      return check;
    }
    const auto result = invokeWorker([this, name]() {
      return worker_->setName(name);
    });
    if (!result.has_value()) {
      return Result<void>::fail(workerFailureError());
    }
    if (result->isErr()) {
      return Result<void>::fail(result->error());
    }
    applySnapshot(result->value(), false);
    setStatus(QStringLiteral("Name updated"));
    return Result<void>::ok();
  }

  Result<void> incrementNameVersion() {
    if (const Result<void> check = checkSynchronousCall(); check.isErr()) {
      return check;
    }
    const auto result = invokeWorker([this]() {
      return worker_->incrementNameVersion();
    });
    if (!result.has_value()) {
      return Result<void>::fail(workerFailureError());
    }
    if (result->isErr()) {
      return Result<void>::fail(result->error());
    }
    applySnapshot(result->value(), false);
    setStatus(QStringLiteral("Name updated"));
    return Result<void>::ok();
  }

  Result<void> decrementNameVersion() {
    if (const Result<void> check = checkSynchronousCall(); check.isErr()) {
      return check;
    }
    const auto result = invokeWorker([this]() {
      return worker_->decrementNameVersion();
    });
    if (!result.has_value()) {
      return Result<void>::fail(workerFailureError());
    }
    if (result->isErr()) {
      return Result<void>::fail(result->error());
    }
    applySnapshot(result->value(), false);
    setStatus(QStringLiteral("Name updated"));
    return Result<void>::ok();
  }

  Result<void> markTransferredClean() {
    if (const Result<void> check = checkSynchronousCall(); check.isErr()) {
      return check;
    }
    const auto result = invokeWorker([this]() {
      return worker_->markClean();
    });
    if (!result.has_value()) {
      return Result<void>::fail(workerFailureError());
    }
    if (result->isErr()) {
      return Result<void>::fail(result->error());
    }
    applySnapshot(result->value(), false);
    setStatus(QStringLiteral("Transferred to Analysis"));
    return Result<void>::ok();
  }

  void applySnapshot(const GeometryDesignWorkerSnapshot& snapshot, bool fit) {
    snapshot_ = snapshot;
    updatingControls_ = true;
    if (!snapshot_.hasGeometry) {
      airfoilNameLabel_->setText(QStringLiteral("none"));
      pointsValueLabel_->setText(QStringLiteral("0"));
      stateValueLabel_->setText(QStringLiteral("No airfoil"));
      plot_->clear();
    } else {
      airfoilNameLabel_->setText(QString::fromStdString(snapshot_.name));
      pointsValueLabel_->setText(QString::number(
          static_cast<qulonglong>(snapshot_.pointCount)));
      stateValueLabel_->setText(snapshot_.dirty ? QStringLiteral("Modified")
                                                : QStringLiteral("Clean"));
      plot_->setShowSourceAirfoil(showSourceAirfoil_);
      plot_->setGeometryData(snapshot_.source, snapshot_.output.geometry,
                             snapshot_.output.flapHinge, fit);
    }
    updateAutomaticReports(snapshot_);
    updatingControls_ = false;
    refreshActionStates();
  }

  void refreshUi(bool fit) {
    if (!snapshot_.hasGeometry) {
      plot_->clear();
    } else {
      plot_->setShowSourceAirfoil(showSourceAirfoil_);
      plot_->setGeometryData(snapshot_.source, snapshot_.output.geometry,
                             snapshot_.output.flapHinge, fit);
    }
    updateAutomaticReports(snapshot_);
    refreshActionStates();
  }

  void updateAutomaticReports(const GeometryDesignWorkerSnapshot& snapshot) {
    if (snapshot.cornerAngles.has_value()) {
      cornerPlot_->setCornerAngles(*snapshot.cornerAngles);
    } else {
      cornerPlot_->clear();
    }
    if (snapshot.curvature.has_value()) {
      curvaturePlot_->setCurvature(*snapshot.curvature);
    } else {
      curvaturePlot_->clear();
    }
  }

  bool readDouble(const QString& objectName, double& value) const {
    const auto* edit = owner_->findChild<QLineEdit*>(objectName);
    if (edit == nullptr) {
      return false;
    }
    bool ok = false;
    const QString text = edit->text().trimmed();
    value = edit->locale().toDouble(text, &ok);
    if (!ok) {
      value = QLocale::c().toDouble(text, &ok);
    }
    return ok && std::isfinite(value);
  }

  bool readInt(const QString& objectName, int& value) const {
    const auto* edit = owner_->findChild<QLineEdit*>(objectName);
    if (edit == nullptr) {
      return false;
    }
    bool ok = false;
    value = edit->text().trimmed().toInt(&ok);
    return ok;
  }

  std::optional<GeometryDesignOperation> makeOperation(int tabIndex) const {
    const OperationTab& tab = operationTabs_.at(
        static_cast<std::size_t>(tabIndex));
    const int index = tab.combo->currentIndex();
    if (index < 0 || index >= tab.kinds.size()) {
      return std::nullopt;
    }
    GeometryDesignOperation operation;
    operation.kind = tab.kinds.at(index);
    switch (operation.kind) {
      case GeometryDesignOperationKind::symmetry: {
        const auto* target =
            owner_->findChild<QComboBox*>(QStringLiteral("symmetryTargetCombo"));
        if (target == nullptr) {
          return std::nullopt;
        }
        operation.flag = target->currentData().toBool();
        break;
      }
      case GeometryDesignOperationKind::rotate: {
        if (!readDouble(QStringLiteral("rotateAngleEdit"), operation.a)) {
          return std::nullopt;
        }
        const auto* unit = owner_->findChild<QComboBox*>(
            QStringLiteral("rotateUnitCombo"));
        if (unit == nullptr) {
          return std::nullopt;
        }
        operation.useRadians = unit->currentIndex() == 1;
        break;
      }
      case GeometryDesignOperationKind::translate:
        if (!readDouble(QStringLiteral("translateDxEdit"), operation.a) ||
            !readDouble(QStringLiteral("translateDyEdit"), operation.b)) {
          return std::nullopt;
        }
        break;
      case GeometryDesignOperationKind::scale:
        if (!readDouble(QStringLiteral("scaleXFactorEdit"), operation.a) ||
            !readDouble(QStringLiteral("scaleYFactorEdit"), operation.b)) {
          return std::nullopt;
        }
        break;
      case GeometryDesignOperationKind::scaleTopBottomY:
        if (!readDouble(QStringLiteral("topFactorEdit"), operation.a) ||
            !readDouble(QStringLiteral("bottomFactorEdit"), operation.b)) {
          return std::nullopt;
        }
        break;
      case GeometryDesignOperationKind::linearYScale:
        if (!readDouble(QStringLiteral("linearStation1Edit"), operation.a) ||
            !readDouble(QStringLiteral("linearFactor1Edit"), operation.b) ||
            !readDouble(QStringLiteral("linearStation2Edit"), operation.c) ||
            !readDouble(QStringLiteral("linearFactor2Edit"), operation.d)) {
          return std::nullopt;
        }
        break;
      case GeometryDesignOperationKind::moveSurfaceNormals:
        if (!readDouble(QStringLiteral("normalDistanceEdit"), operation.a)) {
          return std::nullopt;
        }
        break;
      case GeometryDesignOperationKind::trailingEdgeGap:
        if (!readDouble(QStringLiteral("tgapGapEdit"), operation.a) ||
            !readDouble(QStringLiteral("tgapDocEdit"), operation.b) ||
            !readDouble(QStringLiteral("tgapFtbEdit"), operation.c)) {
          return std::nullopt;
        }
        break;
      case GeometryDesignOperationKind::leadingEdgeRadius:
        if (!readDouble(QStringLiteral("leraRadiusFactorEdit"), operation.a) ||
            !readDouble(QStringLiteral("leraDocEdit"), operation.b)) {
          return std::nullopt;
        }
        break;
      case GeometryDesignOperationKind::trailingEdgeCircle:
        if (!readInt(QStringLiteral("circlePointsEdit"), operation.count)) {
          return std::nullopt;
        }
        break;
      case GeometryDesignOperationKind::scaleThicknessCamber:
        if (!readDouble(QStringLiteral("tfacThicknessEdit"), operation.a) ||
            !readDouble(QStringLiteral("tfacCamberEdit"), operation.b)) {
          return std::nullopt;
        }
        break;
      case GeometryDesignOperationKind::setThicknessCamberTargets:
        if (!readDouble(QStringLiteral("tsetThicknessEdit"), operation.a) ||
            !readDouble(QStringLiteral("tsetCamberEdit"), operation.b)) {
          return std::nullopt;
        }
        break;
      case GeometryDesignOperationKind::moveHighPoints:
        if (!readDouble(QStringLiteral("highThicknessEdit"), operation.a) ||
            !readDouble(QStringLiteral("highCamberEdit"), operation.b)) {
          return std::nullopt;
        }
        break;
      case GeometryDesignOperationKind::addCornerPoints: {
        if (!readDouble(QStringLiteral("caddAngleEdit"), operation.a) ||
            !readDouble(QStringLiteral("caddXrf1Edit"), operation.b) ||
            !readDouble(QStringLiteral("caddXrf2Edit"), operation.c)) {
          return std::nullopt;
        }
        const auto* mode = owner_->findChild<QComboBox*>(
            QStringLiteral("caddSplineModeCombo"));
        if (mode == nullptr || mode->currentData().toInt() < 0) {
          return std::nullopt;
        }
        operation.splineMode = static_cast<CaddSplineMode>(
            mode->currentData().toInt());
        break;
      }
      case GeometryDesignOperationKind::flap:
        if (!readDouble(QStringLiteral("flapHingeXEdit"), operation.a) ||
            !readDouble(QStringLiteral("flapHingeYEdit"), operation.b) ||
            !readDouble(QStringLiteral("flapDeflectionEdit"), operation.c)) {
          return std::nullopt;
        }
        break;
      case GeometryDesignOperationKind::alignChordLine:
      case GeometryDesignOperationKind::normalizeToUnitChord:
      case GeometryDesignOperationKind::squareTrailingEdge:
      case GeometryDesignOperationKind::resplineArcLength:
        break;
    }
    return operation;
  }

  std::optional<GeometryDesignReportKind> reportKind() const {
    const int index = reportTab_.combo->currentIndex();
    if (index < 0 || index >= reportTab_.reportKinds.size()) {
      return std::nullopt;
    }
    return reportTab_.reportKinds.at(index);
  }

  bool reportInputsValid(double& xoc, double& yot) const {
    const auto kind = reportKind();
    if (!kind.has_value() || !snapshot_.hasGeometry) {
      return false;
    }
    if (*kind != GeometryDesignReportKind::centerPoint) {
      return true;
    }
    return readDouble(QStringLiteral("reportCenterXocEdit"), xoc) &&
           readDouble(QStringLiteral("reportCenterYotEdit"), yot);
  }

  void refreshActionStates() {
    if (updatingControls_) {
      return;
    }
    const bool hasGeometry = snapshot_.hasGeometry;
    for (int index = 0; index < static_cast<int>(operationTabs_.size());
         ++index) {
      OperationTab& tab = operationTabs_[static_cast<std::size_t>(index)];
      bool valid = false;
      if (index == 4) {
        double xoc = 0.0;
        double yot = 0.0;
        valid = reportInputsValid(xoc, yot);
      } else {
        valid = hasGeometry && makeOperation(index).has_value();
      }
      tab.combo->setEnabled(!busy_);
      tab.stack->setEnabled(!busy_);
      tab.apply->setEnabled(hasGeometry && !busy_ && valid);
      if (busy_ && index == activeTab_) {
        tab.apply->setText(index == 4 ? QStringLiteral("Calculating…")
                                      : QStringLiteral("Applying…"));
      } else {
        tab.apply->setText(index == 4 ? QStringLiteral("Calculate")
                                      : QStringLiteral("Apply"));
      }
    }
    airfoilNameLabel_->setEnabled(hasGeometry && !busy_);
    resetButton_->setEnabled(
        hasGeometry && !busy_ &&
        (snapshot_.dirty ||
         !sameGeometryCoordinates(snapshot_.source,
                                  snapshot_.output.geometry)));
    showSourceCheckBox_->setEnabled(hasGeometry && !busy_);
  }

  void setStatus(const QString& text, const QString& code = {}) {
    statusText_ = text;
    statusCode_ = code;
    Q_EMIT owner_->statusMessageChanged(text);
  }

  void setErrorStatus(const Error& error) {
    setStatus(QString::fromStdString(error.message),
              QString::fromStdString(error.code));
  }

  void setBusy(bool busy) {
    busy_ = busy;
    refreshActionStates();
  }

  void clampField(const QString& name, double minimum, double maximum) {
    auto* edit = owner_->findChild<QLineEdit*>(name);
    if (edit == nullptr) {
      return;
    }
    bool ok = false;
    const double value = edit->locale().toDouble(edit->text().trimmed(), &ok);
    if (!ok || !std::isfinite(value)) {
      return;
    }
    const double clamped = std::clamp(value, minimum, maximum);
    if (clamped != value) {
      edit->setText(QLocale().toString(clamped, 'g', 12));
    }
  }

  void normalizeOperationInputs() {
    clampField(QStringLiteral("tgapDocEdit"), 0.0, 1.0);
    clampField(QStringLiteral("tgapFtbEdit"), -1.0, 1.0);
    clampField(QStringLiteral("leraDocEdit"), 0.001, 1.0);
  }

  void applyOperationFromPanel(int tabIndex) {
    if (busy_ || !snapshot_.hasGeometry) {
      return;
    }
    normalizeOperationInputs();
    const auto operation = makeOperation(tabIndex);
    if (!operation.has_value()) {
      setStatus(QStringLiteral("Check the operation inputs."));
      return;
    }
    startMutation(*operation, tabIndex);
  }

  void startMutation(const GeometryDesignOperation& operation, int tabIndex) {
    if (busy_ || !workerReady_) {
      return;
    }
    activeTab_ = tabIndex;
    activeOperation_ = operation;
    activeJobId_ = ++lastJobId_;
    setBusy(true);
    setStatus(QStringLiteral("Applying…"));
    GuiGeometryDesignWorker* const worker = worker_;
    const qulonglong jobId = activeJobId_.value();
    const bool queued = QMetaObject::invokeMethod(
        worker_,
        [worker, jobId, operation]() {
          worker->runMutation(jobId, operation);
        },
        Qt::QueuedConnection);
    if (!queued) {
      setBusy(false);
      setStatus(QStringLiteral("The geometry-design worker is unavailable."));
    }
  }

  void calculateReportFromPanel() {
    if (busy_ || !snapshot_.hasGeometry) {
      return;
    }
    double xoc = 0.0;
    double yot = 0.0;
    if (!reportInputsValid(xoc, yot)) {
      setStatus(QStringLiteral("Check the report inputs."));
      return;
    }
    const auto kind = reportKind();
    if (!kind.has_value()) {
      return;
    }
    activeTab_ = 4;
    activeJobId_ = ++lastJobId_;
    setBusy(true);
    setStatus(QStringLiteral("Calculating…"));
    GuiGeometryDesignWorker* const worker = worker_;
    const qulonglong jobId = activeJobId_.value();
    const bool queued = QMetaObject::invokeMethod(
        worker_,
        [worker, jobId, kind = *kind, xoc, yot]() {
          worker->runReport(jobId, kind, xoc, yot);
        },
        Qt::QueuedConnection);
    if (!queued) {
      setBusy(false);
      setStatus(QStringLiteral("The geometry-design worker is unavailable."));
    }
  }

  void onMutationFinished(qulonglong jobId, bool success, Error error,
                          GeometryDesignWorkerSnapshot snapshot) {
    if (!activeJobId_.has_value() || jobId != *activeJobId_) {
      return;
    }
    const std::optional<GeometryDesignOperation> operation = activeOperation_;
    activeJobId_.reset();
    activeOperation_.reset();
    setBusy(false);
    if (success) {
      applySnapshot(snapshot, true);
      clearReports();
      setStatus(QStringLiteral("Applied"));
      return;
    }
    if (operation.has_value() &&
        operation->kind ==
            GeometryDesignOperationKind::setThicknessCamberTargets &&
        operation->policy == QuestionableInputPolicy::reject &&
        error.code == "geometryDesign.confirmationRequired") {
      askTsetConfirmation(*operation);
      return;
    }
    setErrorStatus(error);
  }

  void askTsetConfirmation(const GeometryDesignOperation& operation) {
    QMessageBox dialog(QMessageBox::Question,
                       QStringLiteral("Confirm thickness/camber"),
                       QStringLiteral("The requested thickness/camber values "
                                      "are questionable. Apply them anyway?"),
                       QMessageBox::Yes | QMessageBox::No, owner_);
    dialog.setObjectName(QStringLiteral("tsetConfirmationDialog"));
    dialog.setDefaultButton(QMessageBox::No);
    if (dialog.exec() != QMessageBox::Yes) {
      setStatus(QStringLiteral("TSET cancelled"));
      return;
    }
    GeometryDesignOperation accepted = operation;
    accepted.policy = QuestionableInputPolicy::accept;
    startMutation(accepted, 1);
  }

  void onReportFinished(qulonglong jobId, bool success, Error error,
                        GeometryDesignReportResult report) {
    if (!activeJobId_.has_value() || jobId != *activeJobId_) {
      return;
    }
    activeJobId_.reset();
    setBusy(false);
    if (!success) {
      setErrorStatus(error);
      return;
    }
    installReport(report);
    setStatus(QStringLiteral("Calculated"));
    reportTabs_->setCurrentIndex(static_cast<int>(report.kind));
  }

  void startNameEdit() {
    if (busy_ || !snapshot_.hasGeometry || updatingControls_) {
      return;
    }
    const QString current = QString::fromStdString(snapshot_.name);
    bool accepted = false;
    const QString requested = QInputDialog::getText(
        owner_, QStringLiteral("Rename geometry"),
        QStringLiteral("Airfoil name:"), QLineEdit::Normal, current,
        &accepted);
    if (!accepted) {
      return;
    }
    const std::string name = requested.trimmed().toStdString();
    if (name == snapshot_.name) {
      return;
    }
    const auto result = invokeWorker([this, name]() {
      return worker_->setName(name);
    });
    if (!result.has_value() || result->isErr()) {
      if (result.has_value()) {
        setErrorStatus(result->error());
      } else {
        setStatus(QStringLiteral("The geometry-design worker is unavailable."));
      }
      return;
    }
    applySnapshot(result->value(), false);
    setStatus(QStringLiteral("Name updated"));
  }

  void setShowSourceAirfoil(bool visible) {
    showSourceAirfoil_ = visible;
    if (showSourceCheckBox_->isChecked() != visible) {
      const QSignalBlocker blocker(showSourceCheckBox_);
      showSourceCheckBox_->setChecked(visible);
    }
    plot_->setShowSourceAirfoil(visible);
  }

  void clearReports() {
    centerReport_.reset();
    bendingReport_.reset();
    centerPage_.stack->setCurrentWidget(centerPage_.empty);
    bendingPage_.stack->setCurrentWidget(bendingPage_.empty);
  }

  void installReport(const GeometryDesignReportResult& report) {
    switch (report.kind) {
      case GeometryDesignReportKind::centerPoint:
        if (!report.centerPoint.has_value()) {
          return;
        }
        centerReport_ = report.centerPoint;
        fillCenterReport(*report.centerPoint);
        centerPage_.stack->setCurrentWidget(centerPage_.content);
        break;
      case GeometryDesignReportKind::bending:
        if (!report.bending.has_value()) {
          return;
        }
        bendingReport_ = report.bending;
        fillBendingReport(*report.bending);
        bendingPage_.stack->setCurrentWidget(bendingPage_.content);
        break;
      case GeometryDesignReportKind::cornerAngles:
      case GeometryDesignReportKind::curvature:
        return;
    }
  }

  void fillCenterReport(const GeometryDesignCenterPointReport& report) {
    centerValues_[0]->setText(report.topFound ? QStringLiteral("Yes")
                                             : QStringLiteral("No"));
    centerValues_[1]->setText(report.topConverged ? QStringLiteral("Yes")
                                                  : QStringLiteral("No"));
    centerValues_[2]->setText(valueText(report.topX));
    centerValues_[3]->setText(valueText(report.topY));
    centerValues_[4]->setText(valueText(report.middleX));
    centerValues_[5]->setText(valueText(report.middleY));
    centerValues_[6]->setText(report.bottomFound ? QStringLiteral("Yes")
                                                 : QStringLiteral("No"));
    centerValues_[7]->setText(report.bottomConverged
                                  ? QStringLiteral("Yes")
                                  : QStringLiteral("No"));
    centerValues_[8]->setText(valueText(report.bottomX));
    centerValues_[9]->setText(valueText(report.bottomY));
  }

  void fillBendingReport(const GeometryDesignBendingReport& report) {
    bendingValues_[0]->setText(valueText(report.area));
    bendingValues_[1]->setText(valueText(report.slen));
    bendingValues_[2]->setText(valueText(report.xmin));
    bendingValues_[3]->setText(valueText(report.xmax));
    bendingValues_[4]->setText(valueText(report.ymin));
    bendingValues_[5]->setText(valueText(report.ymax));
    bendingValues_[6]->setText(valueText(report.xc));
    bendingValues_[7]->setText(valueText(report.yc));
    bendingValues_[8]->setText(valueText(report.xct));
    bendingValues_[9]->setText(valueText(report.yct));
    bendingValues_[10]->setText(valueText(report.aixx));
    bendingValues_[11]->setText(valueText(report.aiyy));
    bendingValues_[12]->setText(valueText(report.aixxt));
    bendingValues_[13]->setText(valueText(report.aiyyt));
    bendingValues_[14]->setText(valueText(report.aj));
    bendingValues_[15]->setText(valueText(report.ajt));
  }

  void showEvent() {
    if (!firstShow_) {
      return;
    }
    firstShow_ = false;
    const int height = std::max(owner_->height(), 620);
    const int upper = std::max(
        workspacePanel_->minimumSizeHint().height(),
        workspacePanel_->sizeHint().height());
    mainSplitter_->setSizes({upper, std::max(1, height - upper)});
    const int width = std::max(owner_->width(), 960);
    const int plotWidth = (width * 7) / 10;
    resultSplitter_->setSizes({plotWidth, std::max(1, width - plotWidth)});
  }

  XFoilGeometryDesignWidget* owner_{};
  QSplitter* mainSplitter_{};
  QSplitter* resultSplitter_{};
  QFrame* workspacePanel_{};
  QFrame* operationsPanel_{};
  QFrame* transferHost_{nullptr};
  GeometryDesignPlotView* plot_{};
  GeometryDesignReportPlotView* cornerPlot_{};
  GeometryDesignReportPlotView* curvaturePlot_{};
  QTabWidget* resultTabs_{};
  QFrame* reportPanel_{};
  QWidget* operationsRow_{};
  QHBoxLayout* operationsRowLayout_{};
  QTabWidget* reportTabs_{};
  QString statusText_{QStringLiteral("Ready")};
  QString statusCode_;
  QLabel* airfoilNameLabel_{};
  QLabel* pointsValueLabel_{};
  QLabel* stateValueLabel_{};
  QPushButton* resetButton_{};
  QCheckBox* showSourceCheckBox_{};
  QComboBox* scaleModeCombo_{};
  NameActivationFilter* nameFilter_{};
  QVector<OperationTab> operationTabs_;
  OperationTab reportTab_;
  std::array<QLabel*, 10> centerValues_{};
  std::array<QLabel*, 16> bendingValues_{};
  QFormLayout* centerForm_{};
  QFormLayout* bendingForm_{};
  ReportPage centerPage_{};
  ReportPage bendingPage_{};
  std::optional<GeometryDesignCenterPointReport> centerReport_;
  std::optional<GeometryDesignBendingReport> bendingReport_;
  GeometryDesignWorkerSnapshot snapshot_;
  std::optional<GeometryDesignOperation> activeOperation_;
  std::optional<qulonglong> activeJobId_;
  qulonglong lastJobId_{0};
  int activeTab_{-1};
  bool busy_{false};
  bool updatingControls_{false};
  bool showSourceAirfoil_{true};
  bool firstShow_{true};
  bool workerReady_{false};
  bool shutdown_{false};
  QThread* thread_{};
  GuiGeometryDesignWorker* worker_{};
};

XFoilGeometryDesignWidget::XFoilGeometryDesignWidget(QWidget* parent)
    : QWidget(parent), impl_(std::make_unique<Impl>(this)) {}

XFoilGeometryDesignWidget::~XFoilGeometryDesignWidget() = default;

Result<void> XFoilGeometryDesignWidget::setGeometry(
    geometry::AirfoilGeometry geometry) {
  return impl_->setGeometry(std::move(geometry));
}

bool XFoilGeometryDesignWidget::hasGeometry() const noexcept {
  return impl_ != nullptr && impl_->snapshot_.hasGeometry;
}

QWidget* XFoilGeometryDesignWidget::transferActionHost() const {
  return impl_ != nullptr ? impl_->transferHost_ : nullptr;
}

std::optional<geometry::AirfoilGeometry>
XFoilGeometryDesignWidget::geometry() const {
  if (impl_ == nullptr || !impl_->snapshot_.hasGeometry) {
    return std::nullopt;
  }
  return impl_->snapshot_.output.geometry;
}

GeometryDesignOutput XFoilGeometryDesignWidget::output() const {
  return impl_ != nullptr ? impl_->snapshot_.output
                          : GeometryDesignOutput{};
}

bool XFoilGeometryDesignWidget::isDirty() const noexcept {
  return impl_ != nullptr && impl_->snapshot_.dirty;
}

bool XFoilGeometryDesignWidget::isBusy() const noexcept {
  return impl_ != nullptr && impl_->busy_;
}

Result<void> XFoilGeometryDesignWidget::setName(std::string_view name) {
  return impl_->setName(name);
}

Result<void> XFoilGeometryDesignWidget::incrementNameVersion() {
  return impl_->incrementNameVersion();
}

Result<void> XFoilGeometryDesignWidget::decrementNameVersion() {
  return impl_->decrementNameVersion();
}

Result<void> XFoilGeometryDesignWidget::markTransferredClean() {
  return impl_->markTransferredClean();
}

Result<void> XFoilGeometryDesignWidget::resetToSource() {
  return impl_->resetToSource();
}

void XFoilGeometryDesignWidget::setShowSourceAirfoil(bool visible) {
  impl_->setShowSourceAirfoil(visible);
}

bool XFoilGeometryDesignWidget::showSourceAirfoil() const {
  return impl_->showSourceAirfoil_;
}

QString XFoilGeometryDesignWidget::statusMessage() const {
  return impl_ != nullptr ? impl_->statusText_ : QString();
}

void XFoilGeometryDesignWidget::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  impl_->showEvent();
}

}  // namespace xfoil::gui

// End: src/gui/XFoilGeometryDesignWidget.cpp
