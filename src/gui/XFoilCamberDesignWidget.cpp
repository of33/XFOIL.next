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

// File: src/gui/XFoilCamberDesignWidget.cpp
// Embeddable CDES shell: one private worker-owned workspace, compact
// operations, modal local drafts and four permanently visible result views.

#include "xfoil/gui/XFoilCamberDesignWidget.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QLineEdit>
#include <QMessageBox>
#include <QPalette>
#include <QPushButton>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabWidget>
#include <QThread>
#include <QVBoxLayout>
#include <QWidget>

#include "CamberDraftDialog.h"
#include "CamberSplineControlPointDialog.h"
#include "CamberValuesDialog.h"
#include "model/AddedCamberSplineDraft.h"
#include "model/AddedLoadingSplineDraft.h"
#include "xfoil/CamberDesignConversion.h"
#include "plots/CamberDistributionPlotView.h"
#include "plots/CamberStagingPlotView.h"
#include "plots/GeometryDesignPlotView.h"
#include "worker/GuiCamberDesignWorker.h"

namespace xfoil::gui {
namespace {

Error guiError(const char* code, const char* message) {
  return Error::make(ErrorCategory::invalidState, code, message, "cdes");
}

Error busyError() {
  return guiError("gui.busy",
                  "A camber-design operation is already running.");
}

Error wrongThreadError() {
  return guiError("gui.wrongThread",
                  "The camber-design widget was called from another thread.");
}

Error workerUnavailableError() {
  return guiError("gui.cdesWorkerUnavailable",
                  "The camber-design worker is unavailable.");
}

Error workerFailureError() {
  return guiError("gui.cdesWorkerFailure",
                  "The camber-design worker did not return a result.");
}

Error noGeometryError() {
  return Error::make(ErrorCategory::invalidState, "gui.cdesNoGeometry",
                     "Camber Design has no airfoil geometry.",
                     "cdes");
}

Error draftOpenError() {
  return Error::make(ErrorCategory::invalidState, "gui.cdesDraftOpen",
                     "A camber-design draft editor is already open.",
                     "cdes");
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

QString stagingText(CamberStagingKind kind) {
  switch (kind) {
    case CamberStagingKind::addedCamber:
      return QStringLiteral("Camber");
    case CamberStagingKind::addedLoading:
      return QStringLiteral("Loading");
    case CamberStagingKind::none:
      break;
  }
  return QStringLiteral("None");
}

constexpr std::size_t kSeedlessBaselineThreshold = 32;

QString airfoilName(const geometry::AirfoilGeometry& geometry) {
  return QString::fromStdString(std::string{geometry.name()});
}

QString successText(CamberDesignOperationKind kind,
                     CamberStagingKind stagingKind) {
  const bool loading = stagingKind == CamberStagingKind::addedLoading;
  switch (kind) {
    case CamberDesignOperationKind::setCamberPoints:
      return QStringLiteral("Added camber applied");
    case CamberDesignOperationKind::setLoadingPoints:
      return QStringLiteral("Loading applied");
    case CamberDesignOperationKind::scaleStagedAddition:
      return loading ? QStringLiteral("Added loading scaled")
                     : QStringLiteral("Added camber scaled");
    case CamberDesignOperationKind::clearStagedAddition:
      return loading ? QStringLiteral("Added loading cleared")
                     : QStringLiteral("Added camber cleared");
    case CamberDesignOperationKind::applyStagedAddition:
      return QStringLiteral(
          "Staged addition applied to working geometry");
    case CamberDesignOperationKind::setCurrentCamberline:
    case CamberDesignOperationKind::scaleThicknessCamber:
    case CamberDesignOperationKind::setThicknessCamberTargets:
    case CamberDesignOperationKind::moveHighPoints:
      break;
  }
  return QStringLiteral("Applied");
}

bool hasStaging(const CamberStagingReport& report) {
  return report.kind != CamberStagingKind::none;
}

}  // namespace

class XFoilCamberDesignWidget::Impl {
 public:
  struct AppliedCamberComparison {
    std::vector<AddedCamberPoint> appliedCurve;
    std::vector<AddedCamberPoint> baselineCurve;
    std::vector<AddedCamberPoint> controlPoints;
  };
  struct AppliedLoadingComparison {
    std::vector<AddedLoadingPoint> appliedCurve;
    std::vector<AddedLoadingPoint> baselineCurve;
    std::vector<AddedLoadingPoint> controlPoints;
    AddedLoadingSummary summary;
  };

  explicit Impl(XFoilCamberDesignWidget* owner) : owner_(owner) {
    ensureMetaTypes();
    buildUi();
    startWorker();
    applySnapshot(CamberDesignWorkerSnapshot{}, false, false);
    setStatus(QStringLiteral("No airfoil"));
  }

  ~Impl() { shutdown(); }

  void ensureMetaTypes() {
    static const int snapshot = qRegisterMetaType<
        CamberDesignWorkerSnapshot>(
        "xfoil::gui::CamberDesignWorkerSnapshot");
    static const int error = qRegisterMetaType<xfoil::Error>("xfoil::Error");
    (void)snapshot;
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
    QPalette workspacePalette = workspacePanel_->palette();
    workspacePalette.setColor(QPalette::Window,
                              QColor(QStringLiteral("#ececec")));
    workspacePanel_->setPalette(workspacePalette);
    workspacePanel_->setAutoFillBackground(true);
    workspacePanel_->setSizePolicy(QSizePolicy::Preferred,
                                   QSizePolicy::Maximum);

    auto* workspaceLayout = new QVBoxLayout(workspacePanel_);
    workspaceLayout->setContentsMargins(6, 4, 6, 4);
    workspaceLayout->setSpacing(3);
    buildHeader(workspaceLayout);
    buildOperations(workspaceLayout);

    buildResultArea();
    connectCamberDraftInteractions();
    connectLoadingDraftInteractions();

    mainSplitter_->addWidget(workspacePanel_);
    mainSplitter_->addWidget(resultSplitter_);
    mainSplitter_->setStretchFactor(0, 0);
    mainSplitter_->setStretchFactor(1, 1);
    mainSplitter_->setSizes({180, 620});
    outer->addWidget(mainSplitter_, 1);

    QObject::connect(showSourceCheckBox_, &QCheckBox::toggled, owner_,
                     [this](bool checked) {
                       if (!updatingControls_) {
                         applySourceVisibility(checked);
                       }
                     });
    QObject::connect(resetButton_, &QPushButton::clicked, owner_,
                     [this]() { (void)resetToSource(); });
    QObject::connect(stagingTabs_, &QTabWidget::currentChanged, owner_,
                     [this](int index) {
                       if (index != 0 &&
                           addedCamberPlot_->draftDragActive()) {
                         addedCamberPlot_->cancelDraftDrag();
                       }
                       if (index != 1 &&
                           addedLoadingPlot_->draftDragActive()) {
                         addedLoadingPlot_->cancelDraftDrag();
                       }
                     });

    connectOperationControls();
    equalizeOperationFrameHeights();
    owner_->setMinimumSize(960, 620);
  }

  void buildResultArea() {
    resultSplitter_ = new QSplitter(Qt::Horizontal, mainSplitter_);
    resultSplitter_->setObjectName(QStringLiteral("resultSplitter"));
    resultSplitter_->setChildrenCollapsible(false);

    geometryPlot_ = new GeometryDesignPlotView(resultSplitter_);
    geometryPlot_->setObjectName(QStringLiteral("camberGeometryView"));
    geometryPanel_ = makePanel(QStringLiteral("geometryPanel"),
                               QStringLiteral("Geometry"),
                               geometryPlot_, resultSplitter_);

    distributionsSplitter_ =
        new QSplitter(Qt::Vertical, resultSplitter_);
    distributionsSplitter_->setObjectName(
        QStringLiteral("distributionsSplitter"));
    distributionsSplitter_->setChildrenCollapsible(false);

    distributionPlot_ =
        new CamberDistributionPlotView(distributionsSplitter_);
    distributionPlot_->setObjectName(
        QStringLiteral("camberDistributionView"));
    thicknessCamberPanel_ =
        makePanel(QStringLiteral("thicknessCamberPanel"),
                  QStringLiteral("Thickness / Camber"),
                  distributionPlot_, distributionsSplitter_,
                  &thicknessHeaderLayout_);
    distributionLegend_ = new QLabel(
        QStringLiteral(
            "<span style='color:#204e79'>\u25a0</span> Half thickness"
            "&nbsp;&nbsp;&nbsp;"
            "<span style='color:#d55e00'>\u25a0</span> Camber"),
        thicknessCamberPanel_);
    distributionLegend_->setObjectName(
        QStringLiteral("camberLegendLabel"));
    distributionLegend_->setTextFormat(Qt::RichText);
    distributionLegend_->setStyleSheet(
        QStringLiteral("color: #4b4b4b;"));
    thicknessHeaderLayout_->addWidget(distributionLegend_);

    stagingTabs_ = new QTabWidget(distributionsSplitter_);
    stagingTabs_->setObjectName(QStringLiteral("stagingTabs"));
    stagingTabs_->setMinimumHeight(220);

    addedCamberPlot_ = new CamberStagingPlotView(
        CamberStagingPlotView::Kind::addedCamber, stagingTabs_);
    addedCamberPlot_->setObjectName(
        QStringLiteral("addedCamberView"));
    addedCamberPlot_->setMinimumHeight(180);
    stagingTabs_->addTab(addedCamberPlot_,
                         QStringLiteral("Added Camber"));

    addedLoadingPlot_ = new CamberStagingPlotView(
        CamberStagingPlotView::Kind::addedLoading, stagingTabs_);
    addedLoadingPlot_->setObjectName(
        QStringLiteral("addedLoadingView"));
    addedLoadingPlot_->setMinimumHeight(180);
    stagingTabs_->addTab(addedLoadingPlot_,
                         QStringLiteral("Added Loading"));

    distributionsSplitter_->addWidget(thicknessCamberPanel_);
    distributionsSplitter_->addWidget(stagingTabs_);
    distributionsSplitter_->setStretchFactor(0, 1);
    distributionsSplitter_->setStretchFactor(1, 1);
    distributionsSplitter_->setSizes({260, 260});

    resultSplitter_->addWidget(geometryPanel_);
    resultSplitter_->addWidget(distributionsSplitter_);
    resultSplitter_->setStretchFactor(0, 40);
    resultSplitter_->setStretchFactor(1, 60);
    resultSplitter_->setSizes({400, 600});
  }

  void buildHeader(QVBoxLayout* workspaceLayout) {
    auto* headerRow = new QWidget(workspacePanel_);
    headerRow->setObjectName(QStringLiteral("camberWorkspaceHeaderRow"));
    auto* headerLayout = new QHBoxLayout(headerRow);
    headerLayout->setContentsMargins(0, 0, 0, 0);
    headerLayout->setSpacing(4);

    auto* header = new QFrame(headerRow);
    header->setObjectName(QStringLiteral("camberHeader"));
    header->setFrameShape(QFrame::StyledPanel);
    header->setStyleSheet(
        QStringLiteral("QFrame#camberHeader { background-color: #f4f4f4; "
                       "border: 1px solid #b8b8b8; }"));
    header->setFixedHeight(36);
    auto* row = new QHBoxLayout(header);
    row->setContentsMargins(4, 2, 4, 2);
    row->setSpacing(6);

    auto* airfoilTitle = new QLabel(QStringLiteral("Airfoil:"), header);
    row->addWidget(airfoilTitle);
    airfoilNameLabel_ = new QLabel(QStringLiteral("none"), header);
    airfoilNameLabel_->setObjectName(
        QStringLiteral("airfoilNameLabel"));
    QFont nameFont = airfoilNameLabel_->font();
    nameFont.setBold(true);
    airfoilNameLabel_->setFont(nameFont);
    row->addWidget(airfoilNameLabel_);
    row->addStretch(1);

    row->addWidget(new QLabel(QStringLiteral("Points:"), header));
    pointsValueLabel_ = new QLabel(QStringLiteral("0"), header);
    pointsValueLabel_->setObjectName(
        QStringLiteral("pointsValueLabel"));
    pointsValueLabel_->setMinimumWidth(42);
    row->addWidget(pointsValueLabel_);

    row->addWidget(new QLabel(QStringLiteral("State:"), header));
    stateValueLabel_ = new QLabel(QStringLiteral("No airfoil"), header);
    stateValueLabel_->setObjectName(
        QStringLiteral("stateValueLabel"));
    row->addWidget(stateValueLabel_);
    row->addStretch(1);

    row->addWidget(new QLabel(QStringLiteral("Added camber:"), header));
    stagingValueLabel_ = new QLabel(QStringLiteral("None"), header);
    stagingValueLabel_->setObjectName(
        QStringLiteral("stagingValueLabel"));
    row->addWidget(stagingValueLabel_);

    resetButton_ = new QPushButton(QStringLiteral("Reset to source"),
                                   header);
    resetButton_->setObjectName(
        QStringLiteral("resetToSourceButton"));
    resetButton_->setToolTip(
        QStringLiteral("Restore the working airfoil from the source."));
    row->addWidget(resetButton_);

    showSourceCheckBox_ =
        new QCheckBox(QStringLiteral("Show source airfoil"), header);
    showSourceCheckBox_->setObjectName(
        QStringLiteral("showSourceAirfoilCheckBox"));
    showSourceCheckBox_->setChecked(true);
    showSourceCheckBox_->setToolTip(
        QStringLiteral("Show the unchanged source contour behind the "
                       "working airfoil."));
    row->addWidget(showSourceCheckBox_);

    scaleModeCombo_ = new QComboBox(header);
    scaleModeCombo_->setObjectName(QStringLiteral("scaleModeCombo"));
    scaleModeCombo_->addItem(QStringLiteral("Proportional"));
    scaleModeCombo_->addItem(QStringLiteral("Maximum Y scale"));
    scaleModeCombo_->setCurrentIndex(0);
    scaleModeCombo_->setMinimumWidth(120);
    scaleModeCombo_->setMaximumWidth(150);
    scaleModeCombo_->setMaximumHeight(22);
    scaleModeCombo_->setToolTip(
        QStringLiteral("Y-axis view: keep X and Y proportional, or maximize "
                       "the Y range for detail."));
    row->addWidget(scaleModeCombo_);
    headerLayout->addWidget(header, 1);

    transferHost_ = new QFrame(headerRow);
    transferHost_->setObjectName(QStringLiteral("camberTransferHost"));
    transferHost_->setFrameShape(QFrame::StyledPanel);
    transferHost_->setStyleSheet(
        QStringLiteral("QFrame#camberTransferHost { "
                       "background-color: #f4f4f4; "
                       "border: 1px solid #b8b8b8; }"));
    transferHost_->setFixedHeight(36);
    auto* hostLayout = new QHBoxLayout(transferHost_);
    hostLayout->setContentsMargins(2, 0, 2, 0);
    hostLayout->setSpacing(2);
    headerLayout->addWidget(transferHost_);

    workspaceLayout->addWidget(headerRow);
  }

  void buildOperations(QVBoxLayout* workspaceLayout) {
    operationsPanel_ = new QFrame(workspacePanel_);
    operationsPanel_->setObjectName(QStringLiteral("camberOperationsPanel"));
    operationsPanel_->setFrameShape(QFrame::StyledPanel);
    QPalette operationsPalette = operationsPanel_->palette();
    operationsPalette.setColor(QPalette::Window,
                               QColor(QStringLiteral("#f4f4f4")));
    operationsPanel_->setPalette(operationsPalette);
    operationsPanel_->setAutoFillBackground(true);
    operationsPanel_->setStyleSheet(QStringLiteral(
        "QFrame#camberOperationsPanel { background-color: #f4f4f4; "
        "border: 1px solid #b8b8b8; }"));
    auto* operationsPanelLayout = new QVBoxLayout(operationsPanel_);
    operationsPanelLayout->setContentsMargins(3, 3, 3, 3);
    operationsPanelLayout->setSpacing(0);
    operationsRow_ = new QWidget(operationsPanel_);
    operationsRow_->setObjectName(QStringLiteral("camberOperationsRow"));
    operationsRow_->setSizePolicy(QSizePolicy::Expanding,
                                  QSizePolicy::Maximum);
    auto* row = new QHBoxLayout(operationsRow_);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(4);

    addedCamberGroup_ = makeOperationGroup(
        QStringLiteral("addedCamberGroup"),
        QStringLiteral("Added Camber"), operationsRow_);
    auto* addedCamberLayout =
        new QVBoxLayout(addedCamberGroup_);
    addedCamberLayout->setContentsMargins(4, 3, 4, 4);
    addedCamberLayout->setSpacing(3);

    addedCamberActionStack_ = new QStackedWidget(addedCamberGroup_);
    addedCamberActionStack_->setObjectName(
        QStringLiteral("addedCamberActionStack"));

    auto* idlePage = new QWidget(addedCamberActionStack_);
    auto* idleLayout = new QVBoxLayout(idlePage);
    idleLayout->setContentsMargins(0, 0, 0, 0);
    idleLayout->setSpacing(3);
    addedCamberCurrentButton_ = new QPushButton(
        QStringLiteral("Use current camberline"), idlePage);
    addedCamberCurrentButton_->setObjectName(
        QStringLiteral("addedCamberCurrentButton"));
    addedCamberCurrentButton_->setMaximumHeight(22);
    addedCamberEditButton_ = new QPushButton(
        QStringLiteral("Edit Added Camber"), idlePage);
    addedCamberEditButton_->setObjectName(
        QStringLiteral("addedCamberEditButton"));
    addedCamberEditButton_->setMaximumHeight(22);
    addedCamberEditButton_->setToolTip(
        QStringLiteral("Edit the current Added Camber point definition."));
    idleLayout->addWidget(addedCamberCurrentButton_);
    idleLayout->addWidget(addedCamberEditButton_);
    idleLayout->addStretch(1);

    auto* draftPage = new QWidget(addedCamberActionStack_);
    auto* draftLayout = new QVBoxLayout(draftPage);
    draftLayout->setContentsMargins(0, 0, 0, 0);
    draftLayout->setSpacing(3);
    addedCamberControlPointsButton_ = new QPushButton(
        QStringLiteral("Control points\u2026"), draftPage);
    addedCamberControlPointsButton_->setObjectName(
        QStringLiteral("addedCamberControlPointsButton"));
    addedCamberControlPointsButton_->setMaximumHeight(22);
    addedCamberControlPointsButton_->setToolTip(
        QStringLiteral("Edit the absolute Added Camber control points."));
    addedCamberApplyButton_ = new QPushButton(
        QStringLiteral("Finish editing"), draftPage);
    addedCamberApplyButton_->setObjectName(
        QStringLiteral("addedCamberApplyButton"));
    addedCamberApplyButton_->setMaximumHeight(22);
    addedCamberApplyButton_->setToolTip(
        QStringLiteral(
            "Finish editing and replace the staged Added Camber with this "
            "draft."));
    addedCamberCancelButton_ = new QPushButton(
        QStringLiteral("Cancel"), draftPage);
    addedCamberCancelButton_->setObjectName(
        QStringLiteral("addedCamberCancelButton"));
    addedCamberCancelButton_->setMaximumHeight(22);
    addedCamberCancelButton_->setToolTip(
        QStringLiteral("Discard the local Added Camber draft."));
    draftLayout->addWidget(addedCamberControlPointsButton_);
    draftLayout->addWidget(addedCamberApplyButton_);
    draftLayout->addWidget(addedCamberCancelButton_);
    draftLayout->addStretch(1);

    addedCamberActionStack_->addWidget(idlePage);
    addedCamberActionStack_->addWidget(draftPage);
    addedCamberActionStack_->setCurrentIndex(0);
    addedCamberLayout->addWidget(addedCamberActionStack_);

    addedCamberShowValuesButton_ = new QPushButton(
        QStringLiteral("Show Added Camber Values\u2026"), addedCamberGroup_);
    addedCamberShowValuesButton_->setObjectName(
        QStringLiteral("addedCamberShowValuesButton"));
    addedCamberShowValuesButton_->setMaximumHeight(22);
    addedCamberShowValuesButton_->setToolTip(
        QStringLiteral("Show the current Added Camber values read-only."));
    addedCamberLayout->addWidget(addedCamberShowValuesButton_);

    addedLoadingGroup_ = makeOperationGroup(
        QStringLiteral("addedLoadingGroup"),
        QStringLiteral("Added Loading"), operationsRow_);
    auto* addedLoadingLayout = new QVBoxLayout(addedLoadingGroup_);
    addedLoadingLayout->setContentsMargins(4, 3, 4, 4);
    addedLoadingLayout->setSpacing(3);
    auto* loadingFormula = new QLabel(
        QStringLiteral("\u0394Cp = Cp lower \u2212 Cp upper"),
        addedLoadingGroup_);
    loadingFormula->setObjectName(
        QStringLiteral("addedLoadingFormulaLabel"));
    loadingFormula->setWordWrap(true);
    loadingFormula->setStyleSheet(
        QStringLiteral("color: #4b4b4b;"));
    addedLoadingLayout->addWidget(loadingFormula);

    addedLoadingActionStack_ = new QStackedWidget(addedLoadingGroup_);
    addedLoadingActionStack_->setObjectName(
        QStringLiteral("addedLoadingActionStack"));

    auto* loadingIdlePage = new QWidget(addedLoadingActionStack_);
    auto* loadingIdleLayout = new QVBoxLayout(loadingIdlePage);
    loadingIdleLayout->setContentsMargins(0, 0, 0, 0);
    loadingIdleLayout->setSpacing(3);
    createLoadingFromAnalysisButton_ = new QPushButton(
        QStringLiteral("Create from Analysis Cp\u2026"),
        loadingIdlePage);
    createLoadingFromAnalysisButton_->setObjectName(
        QStringLiteral("createLoadingFromAnalysisButton"));
    createLoadingFromAnalysisButton_->setMaximumHeight(22);
    addedLoadingEditButton_ = new QPushButton(
        QStringLiteral("Edit Loading"), loadingIdlePage);
    addedLoadingEditButton_->setObjectName(
        QStringLiteral("addedLoadingEditButton"));
    addedLoadingEditButton_->setMaximumHeight(22);
    addedLoadingEditButton_->setToolTip(
        QStringLiteral("Edit the current Added Loading point definition."));
    loadingIdleLayout->addWidget(createLoadingFromAnalysisButton_);
    loadingIdleLayout->addWidget(addedLoadingEditButton_);
    loadingIdleLayout->addStretch(1);

    auto* loadingDraftPage = new QWidget(addedLoadingActionStack_);
    auto* loadingDraftLayout = new QVBoxLayout(loadingDraftPage);
    loadingDraftLayout->setContentsMargins(0, 0, 0, 0);
    loadingDraftLayout->setSpacing(3);
    addedLoadingControlPointsButton_ = new QPushButton(
        QStringLiteral("Control points\u2026"), loadingDraftPage);
    addedLoadingControlPointsButton_->setObjectName(
        QStringLiteral("addedLoadingControlPointsButton"));
    addedLoadingControlPointsButton_->setMaximumHeight(22);
    addedLoadingControlPointsButton_->setToolTip(
        QStringLiteral("Edit the absolute Added Loading control points."));
    addedLoadingApplyButton_ = new QPushButton(
        QStringLiteral("Finish editing"), loadingDraftPage);
    addedLoadingApplyButton_->setObjectName(
        QStringLiteral("addedLoadingApplyButton"));
    addedLoadingApplyButton_->setMaximumHeight(22);
    addedLoadingApplyButton_->setToolTip(
        QStringLiteral(
            "Finish editing and replace the staged Added Loading with this "
            "draft."));
    addedLoadingCancelButton_ = new QPushButton(
        QStringLiteral("Cancel"), loadingDraftPage);
    addedLoadingCancelButton_->setObjectName(
        QStringLiteral("addedLoadingCancelButton"));
    addedLoadingCancelButton_->setMaximumHeight(22);
    addedLoadingCancelButton_->setToolTip(
        QStringLiteral("Discard the local Added Loading draft."));
    loadingDraftLayout->addWidget(addedLoadingControlPointsButton_);
    loadingDraftLayout->addWidget(addedLoadingApplyButton_);
    loadingDraftLayout->addWidget(addedLoadingCancelButton_);
    loadingDraftLayout->addStretch(1);

    addedLoadingActionStack_->addWidget(loadingIdlePage);
    addedLoadingActionStack_->addWidget(loadingDraftPage);
    addedLoadingActionStack_->setCurrentIndex(0);
    addedLoadingLayout->addWidget(addedLoadingActionStack_);

    addedLoadingShowValuesButton_ = new QPushButton(
        QStringLiteral("Show Loading Values\u2026"), addedLoadingGroup_);
    addedLoadingShowValuesButton_->setObjectName(
        QStringLiteral("addedLoadingShowValuesButton"));
    addedLoadingShowValuesButton_->setMaximumHeight(22);
    addedLoadingShowValuesButton_->setToolTip(
        QStringLiteral("Show the current Added Loading values read-only."));
    addedLoadingLayout->addWidget(addedLoadingShowValuesButton_);
    addedLoadingLayout->addStretch(1);

    buildGeometryGroup();
    buildStagingGroup();

    row->addWidget(addedCamberGroup_, 1);
    row->addWidget(addedLoadingGroup_, 1);
    row->addWidget(geometryGroup_, 1);
    row->addWidget(stagingGroup_, 1);
    operationsPanelLayout->addWidget(operationsRow_);
    workspaceLayout->addWidget(operationsPanel_);
  }

  void buildGeometryGroup() {
    geometryGroup_ = makeOperationGroup(
        QStringLiteral("geometryGroup"),
        QStringLiteral("Geometry"), operationsRow_);
    auto* layout = new QVBoxLayout(geometryGroup_);
    layout->setContentsMargins(4, 3, 4, 4);
    layout->setSpacing(3);

    geometryOperationCombo_ = new QComboBox(geometryGroup_);
    geometryOperationCombo_->setObjectName(
        QStringLiteral("geometryOperationCombo"));
    geometryOperationCombo_->addItem(
        QStringLiteral("Scale thickness/camber"));
    geometryOperationCombo_->addItem(
        QStringLiteral("Set thickness/camber"));
    geometryOperationCombo_->addItem(
        QStringLiteral("Move high points"));
    geometryOperationCombo_->setMaximumHeight(22);
    layout->addWidget(geometryOperationCombo_);

    geometryOperationStack_ = new QStackedWidget(geometryGroup_);
    geometryOperationStack_->setObjectName(
        QStringLiteral("geometryOperationStack"));

    auto* scalePage = new QWidget(geometryOperationStack_);
    auto* scaleForm = new QFormLayout(scalePage);
    scaleForm->setContentsMargins(0, 0, 0, 0);
    scaleForm->setVerticalSpacing(2);
    scaleForm->setHorizontalSpacing(6);
    thicknessFactorEdit_ = new QLineEdit(scalePage);
    thicknessFactorEdit_->setObjectName(
        QStringLiteral("thicknessFactorEdit"));
    thicknessFactorEdit_->setMaximumHeight(20);
    camberFactorEdit_ = new QLineEdit(scalePage);
    camberFactorEdit_->setObjectName(QStringLiteral("camberFactorEdit"));
    camberFactorEdit_->setMaximumHeight(20);
    scaleForm->addRow(QStringLiteral("Thickness factor"),
                      thicknessFactorEdit_);
    scaleForm->addRow(QStringLiteral("Camber factor"),
                      camberFactorEdit_);
    geometryOperationStack_->addWidget(scalePage);

    auto* targetPage = new QWidget(geometryOperationStack_);
    auto* targetForm = new QFormLayout(targetPage);
    targetForm->setContentsMargins(0, 0, 0, 0);
    targetForm->setVerticalSpacing(2);
    targetForm->setHorizontalSpacing(6);
    maximumFullThicknessEdit_ = new QLineEdit(targetPage);
    maximumFullThicknessEdit_->setObjectName(
        QStringLiteral("maximumFullThicknessEdit"));
    maximumFullThicknessEdit_->setMaximumHeight(20);
    maximumCamberEdit_ = new QLineEdit(targetPage);
    maximumCamberEdit_->setObjectName(
        QStringLiteral("maximumCamberEdit"));
    maximumCamberEdit_->setMaximumHeight(20);
    targetForm->addRow(QStringLiteral("Maximum full thickness"),
                       maximumFullThicknessEdit_);
    targetForm->addRow(QStringLiteral("Maximum camber"),
                       maximumCamberEdit_);
    geometryOperationStack_->addWidget(targetPage);

    auto* highPointPage = new QWidget(geometryOperationStack_);
    auto* highPointForm = new QFormLayout(highPointPage);
    highPointForm->setContentsMargins(0, 0, 0, 0);
    highPointForm->setVerticalSpacing(2);
    highPointForm->setHorizontalSpacing(6);
    thicknessHighPointEdit_ = new QLineEdit(highPointPage);
    thicknessHighPointEdit_->setObjectName(
        QStringLiteral("thicknessHighPointEdit"));
    thicknessHighPointEdit_->setMaximumHeight(20);
    thicknessHighPointEdit_->setToolTip(
        QStringLiteral("Values <= 0 keep the current thickness high point."));
    camberHighPointEdit_ = new QLineEdit(highPointPage);
    camberHighPointEdit_->setObjectName(
        QStringLiteral("camberHighPointEdit"));
    camberHighPointEdit_->setMaximumHeight(20);
    camberHighPointEdit_->setToolTip(
        QStringLiteral("Values <= 0 keep the current camber high point."));
    highPointForm->addRow(QStringLiteral("Thickness high point"),
                          thicknessHighPointEdit_);
    highPointForm->addRow(QStringLiteral("Camber high point"),
                          camberHighPointEdit_);
    geometryOperationStack_->addWidget(highPointPage);

    layout->addWidget(geometryOperationStack_);
    geometryApplyButton_ = new QPushButton(
        QStringLiteral("Apply"), geometryGroup_);
    geometryApplyButton_->setObjectName(
        QStringLiteral("geometryApplyButton"));
    geometryApplyButton_->setMaximumHeight(22);
    layout->addWidget(geometryApplyButton_);
  }

  void buildStagingGroup() {
    stagingGroup_ = makeOperationGroup(
        QStringLiteral("stagingGroup"),
        QStringLiteral("Apply Added Camber"), operationsRow_);
    auto* layout = new QVBoxLayout(stagingGroup_);
    layout->setContentsMargins(4, 3, 4, 4);
    layout->setSpacing(3);

    auto* form = new QFormLayout();
    form->setContentsMargins(0, 0, 0, 0);
    form->setVerticalSpacing(2);
    form->setHorizontalSpacing(6);
    stagingScaleFactorEdit_ = new QLineEdit(stagingGroup_);
    stagingScaleFactorEdit_->setObjectName(
        QStringLiteral("stagingScaleFactorEdit"));
    stagingScaleFactorEdit_->setMaximumHeight(20);
    stagingScaleFactorEdit_->setText(QStringLiteral("1.0"));
    form->addRow(QStringLiteral("Scale factor"),
                 stagingScaleFactorEdit_);
    layout->addLayout(form);

    stagingScaleButton_ = new QPushButton(
        QStringLiteral("Scale Added Camber"), stagingGroup_);
    stagingScaleButton_->setObjectName(
        QStringLiteral("stagingScaleButton"));
    stagingScaleButton_->setMaximumHeight(22);
    stagingClearButton_ = new QPushButton(
        QStringLiteral("Clear Added Camber"), stagingGroup_);
    stagingClearButton_->setObjectName(
        QStringLiteral("stagingClearButton"));
    stagingClearButton_->setMaximumHeight(22);
    stagingAddButton_ = new QPushButton(
        QStringLiteral("Apply to Working Geometry"), stagingGroup_);
    stagingAddButton_->setObjectName(
        QStringLiteral("stagingAddButton"));
    stagingAddButton_->setMaximumHeight(22);
    layout->addWidget(stagingScaleButton_);
    layout->addWidget(stagingClearButton_);
    layout->addWidget(stagingAddButton_);
  }

  QGroupBox* makeOperationGroup(const QString& objectName,
                                const QString& title, QWidget* parent) {
    auto* group = new QGroupBox(title, parent);
    group->setObjectName(objectName);
    group->setMinimumWidth(170);
    QPalette groupPalette = group->palette();
    groupPalette.setColor(QPalette::Window,
                          QColor(QStringLiteral("#fbfbfb")));
    group->setPalette(groupPalette);
    group->setAutoFillBackground(true);
    group->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    return group;
  }

  void equalizeOperationFrameHeights() {
    const QList<QGroupBox*> groups = {
        addedCamberGroup_, addedLoadingGroup_, geometryGroup_,
        stagingGroup_};
    int height = 0;
    for (QGroupBox* group : groups) {
      height = std::max(height, group->sizeHint().height());
    }
    if (height <= 0) {
      return;
    }
    for (QGroupBox* group : groups) {
      group->setFixedHeight(height);
    }
  }

  void connectOperationControls() {
    QObject::connect(addedCamberCurrentButton_, &QPushButton::clicked,
                     owner_, [this]() {
                       CamberDesignOperation operation;
                       operation.kind =
                           CamberDesignOperationKind::setCurrentCamberline;
                       (void)startOperation(operation,
                                            addedCamberCurrentButton_);
                     });
    QObject::connect(addedCamberEditButton_, &QPushButton::clicked,
                     owner_, [this]() { startCamberSplineEditing(); });
    QObject::connect(addedCamberControlPointsButton_,
                     &QPushButton::clicked, owner_,
                     [this]() { openCamberSplineControlPoints(); });
    QObject::connect(addedCamberApplyButton_, &QPushButton::clicked,
                     owner_, [this]() { startCamberSplineApply(); });
    QObject::connect(addedCamberCancelButton_, &QPushButton::clicked,
                     owner_, [this]() { cancelCamberSplineEditing(); });
    QObject::connect(addedCamberShowValuesButton_, &QPushButton::clicked,
                     owner_, [this]() { showAddedCamberValues(); });
    QObject::connect(addedLoadingEditButton_, &QPushButton::clicked,
                     owner_, [this]() { startLoadingSplineEditing(); });
    QObject::connect(addedLoadingControlPointsButton_,
                     &QPushButton::clicked, owner_,
                     [this]() { openLoadingSplineControlPoints(); });
    QObject::connect(addedLoadingApplyButton_, &QPushButton::clicked,
                     owner_, [this]() { startLoadingSplineApply(); });
    QObject::connect(addedLoadingCancelButton_, &QPushButton::clicked,
                     owner_, [this]() { cancelLoadingSplineEditing(); });
    QObject::connect(addedLoadingShowValuesButton_, &QPushButton::clicked,
                     owner_, [this]() { showLoadingValues(); });
    QObject::connect(scaleModeCombo_, QOverload<int>::of(
                         &QComboBox::currentIndexChanged),
                     owner_, [this](int index) {
                       geometryPlot_->setScaleMode(
                           index == 0
                               ? GeometryDesignPlotView::ScaleMode::proportional
                               : GeometryDesignPlotView::ScaleMode::maximizeY);
                     });
    QObject::connect(createLoadingFromAnalysisButton_,
                     &QPushButton::clicked, owner_, [this]() {
                       Q_EMIT owner_->createLoadingFromAnalysisRequested();
                     });
    QObject::connect(geometryOperationCombo_,
                     qOverload<int>(&QComboBox::currentIndexChanged),
                     owner_, [this](int index) {
                       geometryOperationStack_->setCurrentIndex(index);
                       refreshActionStates();
                     });
    QObject::connect(geometryApplyButton_, &QPushButton::clicked, owner_,
                     [this]() { startGeometryOperation(); });
    QObject::connect(stagingScaleButton_, &QPushButton::clicked, owner_,
                     [this]() { startStagingScale(); });
    QObject::connect(stagingClearButton_, &QPushButton::clicked, owner_,
                     [this]() {
                       CamberDesignOperation operation;
                       operation.kind =
                           CamberDesignOperationKind::clearStagedAddition;
                       (void)startOperation(operation, stagingClearButton_);
                     });
    QObject::connect(stagingAddButton_, &QPushButton::clicked, owner_,
                     [this]() {
                       CamberDesignOperation operation;
                       operation.kind =
                           CamberDesignOperationKind::applyStagedAddition;
                       (void)startOperation(operation, stagingAddButton_);
                     });
    for (QLineEdit* edit : owner_->findChildren<QLineEdit*>()) {
      QObject::connect(edit, &QLineEdit::textChanged, owner_,
                       [this]() { refreshActionStates(); });
    }
  }

  void connectCamberDraftInteractions() {
    addedCamberPlot_->setDraftAddCallback([this](double x, double y) {
      std::string error;
      if (!camberSplineDraft_.addNode(x, y, error)) {
        setStatus(QString::fromStdString(error));
        return false;
      }
      refreshCamberDraftView();
      return true;
    });
    addedCamberPlot_->setDraftDeleteCallback([this](std::size_t index) {
      std::string error;
      if (!camberSplineDraft_.removeNode(index, error)) {
        setStatus(QString::fromStdString(error));
        return false;
      }
      refreshCamberDraftView();
      return true;
    });
    addedCamberPlot_->setDraftDragStartCallback([this](std::size_t index) {
      if (!camberSplineDraft_.beginDrag(index)) {
        return false;
      }
      refreshCamberDraftView();
      return true;
    });
    addedCamberPlot_->setDraftDragMoveCallback(
        [this](std::size_t index, double x, double y) {
          std::string error;
          if (!camberSplineDraft_.moveNode(index, x, y, error)) {
            setStatus(QString::fromStdString(error));
            return false;
          }
          refreshCamberDraftView();
          return true;
        });
    addedCamberPlot_->setDraftDragEndCallback([this]() {
      camberSplineDraft_.endDrag();
      refreshCamberDraftView();
    });
    addedCamberPlot_->setDraftDragCancelCallback([this]() {
      (void)camberSplineDraft_.cancelDrag();
      refreshCamberDraftView();
    });
    addedCamberPlot_->setDraftEscapeCallback([this]() {
      if (!camberSplineEditing_ || !camberSplineDraft_.restoreLastDrag()) {
        return false;
      }
      refreshCamberDraftView();
      return true;
    });
  }

  void connectLoadingDraftInteractions() {
    addedLoadingPlot_->setDraftAddCallback([this](double x, double y) {
      std::string error;
      if (!loadingSplineDraft_.addNode(x, y, error)) {
        setStatus(QString::fromStdString(error));
        return false;
      }
      refreshLoadingDraftView();
      return true;
    });
    addedLoadingPlot_->setDraftDeleteCallback([this](std::size_t index) {
      std::string error;
      if (!loadingSplineDraft_.removeNode(index, error)) {
        setStatus(QString::fromStdString(error));
        return false;
      }
      refreshLoadingDraftView();
      return true;
    });
    addedLoadingPlot_->setDraftDragStartCallback([this](std::size_t index) {
      if (!loadingSplineDraft_.beginDrag(index)) {
        return false;
      }
      refreshLoadingDraftView();
      return true;
    });
    addedLoadingPlot_->setDraftDragMoveCallback(
        [this](std::size_t index, double x, double y) {
          std::string error;
          if (!loadingSplineDraft_.moveNode(index, x, y, error)) {
            setStatus(QString::fromStdString(error));
            return false;
          }
          refreshLoadingDraftView();
          return true;
        });
    addedLoadingPlot_->setDraftDragEndCallback([this]() {
      loadingSplineDraft_.endDrag();
      refreshLoadingDraftView();
    });
    addedLoadingPlot_->setDraftDragCancelCallback([this]() {
      (void)loadingSplineDraft_.cancelDrag();
      refreshLoadingDraftView();
    });
    addedLoadingPlot_->setDraftEscapeCallback([this]() {
      if (!loadingSplineEditing_ ||
          !loadingSplineDraft_.restoreLastDrag()) {
        return false;
      }
      refreshLoadingDraftView();
      return true;
    });
  }

  QFrame* makePanel(const QString& objectName, const QString& title,
                    QWidget* content, QWidget* parent,
                    QHBoxLayout** headerOut = nullptr) {
    auto* panel = new QFrame(parent);
    panel->setObjectName(objectName);
    panel->setFrameShape(QFrame::StyledPanel);
    panel->setStyleSheet(
        QStringLiteral("QFrame#%1 { background-color: #f4f4f4; "
                       "border: 1px solid #b8b8b8; }")
            .arg(objectName));

    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(4, 3, 4, 4);
    layout->setSpacing(2);
    auto* header = new QHBoxLayout();
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(6);
    auto* titleLabel = new QLabel(title, panel);
    QFont titleFont = titleLabel->font();
    titleFont.setBold(true);
    titleLabel->setFont(titleFont);
    titleLabel->setStyleSheet(QStringLiteral("border: 0;"));
    header->addWidget(titleLabel);
    header->addStretch(1);
    layout->addLayout(header);
    layout->addWidget(content, 1);
    if (headerOut != nullptr) {
      *headerOut = header;
    }
    return panel;
  }

  void startWorker() {
    thread_ = new QThread(owner_);
    thread_->setObjectName(QStringLiteral("camberWorkerThread"));
    worker_ = new GuiCamberDesignWorker();
    worker_->setObjectName(QStringLiteral("camberDesignWorker"));
    worker_->moveToThread(thread_);
    QObject::connect(
        worker_, &GuiCamberDesignWorker::operationFinished, owner_,
        [this](qulonglong jobId, bool success, Error error,
               CamberDesignWorkerSnapshot snapshot) {
          onOperationFinished(jobId, success, std::move(error),
                              std::move(snapshot));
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

  void clearCamberSplineDraftState() {
    camberSplineDraft_.clear();
    camberSplineEditing_ = false;
    appliedCamberComparison_.reset();
    setCamberDraftUi(false);
    if (addedCamberPlot_ != nullptr) {
      addedCamberPlot_->setDraftEditingEnabled(false);
      addedCamberPlot_->clearDraft();
    }
  }

  Result<void> setGeometry(geometry::AirfoilGeometry geometry) {
    if (const Result<void> check = checkSynchronousCall(); check.isErr()) {
      return check;
    }
    if (camberSplineEditing_ || loadingSplineEditing_ ||
        activeDraft_ != nullptr ||
        camberSplineControlPointDialog_ != nullptr) {
      return Result<void>::fail(draftOpenError());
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
    clearCamberSplineDraftState();
    clearLoadingSplineDraftState();
    applySnapshot(result->value(), true, true);
    setStatus(QStringLiteral("Geometry adopted"));
    return Result<void>::ok();
  }

  Result<void> resetToSource() {
    if (const Result<void> check = checkSynchronousCall(); check.isErr()) {
      return check;
    }
    if (camberSplineEditing_ || loadingSplineEditing_ ||
        activeDraft_ != nullptr ||
        camberSplineControlPointDialog_ != nullptr) {
      return Result<void>::fail(draftOpenError());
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
    clearCamberSplineDraftState();
    clearLoadingSplineDraftState();
    applySnapshot(result->value(), true, true);
    setStatus(QStringLiteral("Reset to source"));
    return Result<void>::ok();
  }

  bool startOperation(const CamberDesignOperation& operation,
                      QPushButton* button = nullptr,
                      CamberDraftDialog* dialog = nullptr) {
    if (busy_ || !workerReady_ || !snapshot_.hasGeometry) {
      return false;
    }

    activeOperation_ = operation;
    activeDialog_ = dialog;
    activeJobId_ = ++lastJobId_;
    activeButton_ = button;
    activeButtonText_ = button == nullptr ? QString() : button->text();
    if (button != nullptr) {
      button->setText(QStringLiteral("Applying\u2026"));
    }
    if (dialog != nullptr) {
      dialog->setApplying(true);
    }
    setBusy(true);
    setStatus(QStringLiteral("Applying\u2026"));

    GuiCamberDesignWorker* const worker = worker_;
    const qulonglong jobId = activeJobId_.value();
    const bool queued = QMetaObject::invokeMethod(
        worker_,
        [worker, jobId, operation]() {
          worker->runOperation(jobId, operation);
        },
        Qt::QueuedConnection);
    if (!queued) {
      activeJobId_.reset();
      activeOperation_.reset();
      activeDialog_ = nullptr;
      setBusy(false);
      if (dialog != nullptr) {
        dialog->setApplying(false);
        dialog->setApplyError(
            QStringLiteral("The camber-design worker is unavailable."));
      }
      setErrorStatus(workerUnavailableError());
      return false;
    }
    return true;
  }

  void onOperationFinished(qulonglong jobId, bool success, Error error,
                           CamberDesignWorkerSnapshot snapshot) {
    if (!activeJobId_.has_value() || jobId != *activeJobId_) {
      return;
    }
    const std::optional<CamberDesignOperation> operation = activeOperation_;
    CamberDraftDialog* const dialog = activeDialog_;
    const CamberStagingKind stagingBefore = snapshot_.staging.kind;
    activeJobId_.reset();
    activeOperation_.reset();
    if (!success && operation.has_value() &&
        operation->kind ==
            CamberDesignOperationKind::setThicknessCamberTargets &&
        operation->policy == QuestionableInputPolicy::reject &&
        error.code == "camberDesign.confirmationRequired") {
      activeDialog_ = nullptr;
      setBusy(false);
      askTsetConfirmation(*operation);
      return;
    }

    const bool camberSplineApply =
        operation.has_value() &&
        operation->kind == CamberDesignOperationKind::setCamberPoints &&
        camberSplineEditing_;
    const bool loadingSplineApply =
        operation.has_value() &&
        operation->kind == CamberDesignOperationKind::setLoadingPoints &&
        loadingSplineEditing_;
    if (success) {
      activeDialog_ = nullptr;
      if (dialog != nullptr) {
        dialog->setApplying(false);
        dialog->accept();
      }
      if (camberSplineApply) {
        const std::vector<AddedCamberPoint> appliedCurve =
            camberSplineDraft_.evaluated();
        const std::vector<AddedCamberPoint> baselineCurve =
            camberSplineDraft_.evaluatedBaseline();
        camberSplineDraft_.clear();
        camberSplineEditing_ = false;
        appliedCamberComparison_ = AppliedCamberComparison{
            appliedCurve, baselineCurve, snapshot.staging.addedCamber};
        appliedLoadingComparison_.reset();
        addedCamberPlot_->setDraftEditingEnabled(false);
        addedCamberPlot_->clearDraft();
        stagingTabs_->setCurrentIndex(0);
        setCamberDraftUi(false);
      } else if (loadingSplineApply) {
        const std::vector<AddedLoadingPoint> appliedCurve =
            loadingSplineDraft_.evaluatedLoadingCurve();
        const std::vector<AddedLoadingPoint> baselineCurve =
            loadingSplineDraft_.evaluatedBaselineLoadingCurve();
        const std::vector<AddedLoadingPoint> controlPoints =
            loadingSplineDraft_.points();
        const AddedLoadingSummary summary = loadingSplineDraft_.summary();
        loadingSplineDraft_.clear();
        loadingSplineEditing_ = false;
        loadingDraftOriginHint_.clear();
        appliedLoadingComparison_ = AppliedLoadingComparison{
            appliedCurve, baselineCurve, controlPoints, summary};
        appliedCamberComparison_.reset();
        addedLoadingPlot_->setDraftEditingEnabled(false);
        addedLoadingPlot_->clearLoadingDraft();
        addedCamberPlot_->clearDerivedCamberDraft();
        stagingTabs_->setCurrentIndex(1);
        setLoadingDraftUi(false);
      } else {
        appliedCamberComparison_.reset();
        appliedLoadingComparison_.reset();
      }
      setBusy(false);
      bool fitGeometry = false;
      bool fitStaging = false;
      if (operation.has_value()) {
        switch (operation->kind) {
          case CamberDesignOperationKind::setCurrentCamberline:
            stagingTabs_->setCurrentIndex(0);
            fitStaging = true;
            break;
          case CamberDesignOperationKind::setCamberPoints:
          case CamberDesignOperationKind::setLoadingPoints:
          case CamberDesignOperationKind::scaleStagedAddition:
          case CamberDesignOperationKind::clearStagedAddition:
            fitStaging = true;
            break;
          case CamberDesignOperationKind::applyStagedAddition:
            fitGeometry = true;
            fitStaging = true;
            break;
          case CamberDesignOperationKind::scaleThicknessCamber:
          case CamberDesignOperationKind::setThicknessCamberTargets:
          case CamberDesignOperationKind::moveHighPoints:
            fitGeometry = true;
            break;
        }
      }
      applySnapshot(snapshot, fitGeometry, fitStaging);
      setStatus(operation.has_value()
                    ? successText(operation->kind, stagingBefore)
                    : QStringLiteral("Applied"));
      return;
    }

    setBusy(false);
    if (camberSplineEditing_ && operation.has_value() &&
        operation->kind == CamberDesignOperationKind::setCamberPoints) {
      stagingTabs_->setCurrentIndex(0);
      addedCamberPlot_->setDraftEditingEnabled(true);
      refreshCamberDraftView();
    }
    if (loadingSplineEditing_ && operation.has_value() &&
        operation->kind == CamberDesignOperationKind::setLoadingPoints) {
      stagingTabs_->setCurrentIndex(1);
      addedLoadingPlot_->setDraftEditingEnabled(true);
      refreshLoadingDraftView();
    }
    if (dialog != nullptr) {
      dialog->setApplying(false);
      dialog->setApplyError(
          QString::fromStdString(error.message));
    }
    setErrorStatus(error);
  }

  void askTsetConfirmation(const CamberDesignOperation& operation) {
    QMessageBox dialog(QMessageBox::Question,
                       QStringLiteral("Confirm thickness/camber"),
                       QStringLiteral("The requested thickness/camber values "
                                      "are questionable. Apply them anyway?"),
                       QMessageBox::Yes | QMessageBox::No, owner_);
    dialog.setObjectName(QStringLiteral("camberTsetConfirmationDialog"));
    dialog.setDefaultButton(QMessageBox::No);
    if (dialog.exec() != QMessageBox::Yes) {
      setStatus(QStringLiteral("TSET cancelled"));
      return;
    }
    CamberDesignOperation accepted = operation;
    accepted.policy = QuestionableInputPolicy::accept;
    (void)startOperation(accepted, geometryApplyButton_);
  }

  void startCamberSplineEditing() {
    if (busy_ || !snapshot_.hasGeometry || activeDraft_ != nullptr ||
        camberSplineControlPointDialog_ != nullptr ||
        camberSplineEditing_ || loadingSplineEditing_) {
      return;
    }
    stagingTabs_->setCurrentIndex(0);
    if (snapshot_.camberEvaluationGrid.x.size() < 2) {
      setStatus(QStringLiteral(
          "The Added Camber evaluation grid is unavailable."));
      return;
    }
    if (snapshot_.staging.kind == CamberStagingKind::addedLoading) {
      QMessageBox box(
          QMessageBox::Question, QStringLiteral("Edit Added Camber"),
          QStringLiteral(
              "The current Added Camber was generated from Added Loading.\n"
              "Editing it will replace the Loading definition with explicit "
              "Added Camber\ncontrol points when applied."),
          QMessageBox::Yes | QMessageBox::No, owner_);
      box.setObjectName(
          QStringLiteral("camberLoadingToCamberConfirmationDialog"));
      box.setDefaultButton(QMessageBox::No);
      if (box.exec() != QMessageBox::Yes) {
        setStatus(QStringLiteral("Added Camber edit cancelled"));
        return;
      }
    }
    std::vector<AddedCamberPoint> baseline;
    if (snapshot_.staging.kind == CamberStagingKind::addedCamber ||
        snapshot_.staging.kind == CamberStagingKind::addedLoading) {
      baseline = snapshot_.staging.addedCamber;
    } else {
      baseline = {AddedCamberPoint{0.0, 0.0},
                  AddedCamberPoint{1.0, 0.0}};
    }
    if (baseline.size() < 2) {
      setStatus(QStringLiteral(
          "The current Added Camber definition has fewer than two points."));
      return;
    }
    std::string error;
    const bool began =
        baseline.size() > kSeedlessBaselineThreshold
            ? camberSplineDraft_.beginSeedless(
                  std::move(baseline), snapshot_.camberEvaluationGrid, error)
            : camberSplineDraft_.begin(
                  std::move(baseline), snapshot_.camberEvaluationGrid, error);
    if (!began) {
      setStatus(QString::fromStdString(error));
      return;
    }
    camberSplineEditing_ = true;
    appliedCamberComparison_.reset();
    setCamberDraftUi(true);
    addedCamberPlot_->setDraftEditingEnabled(true);
    refreshCamberDraftView();
    addedCamberPlot_->setFocus(Qt::OtherFocusReason);
    setStatus(QStringLiteral("Editing Added Camber"));
  }

  void setCamberDraftUi(bool editing) {
    if (addedCamberActionStack_ != nullptr) {
      addedCamberActionStack_->setCurrentIndex(editing ? 1 : 0);
    }
    refreshActionStates();
  }

  void refreshCamberDraftView() {
    if (!camberSplineEditing_ || !camberSplineDraft_.active()) {
      return;
    }
    const std::vector<AddedCamberPoint>& points =
        camberSplineDraft_.points();
    std::vector<bool> locked;
    locked.reserve(points.size());
    for (std::size_t index = 0; index < points.size(); ++index) {
      locked.push_back(camberSplineDraft_.slopeBreakLocked(index));
    }
    addedCamberPlot_->setDraft(
        camberSplineDraft_.evaluatedBaseline(),
        camberSplineDraft_.evaluated(), points, locked,
        camberSplineDraft_.activeNode(), false);
    updateCamberValuesDialog();
    refreshActionStates();
  }

  void startCamberSplineApply() {
    if (busy_ || !camberSplineEditing_ || !camberSplineDraft_.active()) {
      return;
    }
    stagingTabs_->setCurrentIndex(0);
    camberSplineDraft_.clearDragUndo();
    std::string error;
    if (!camberSplineDraft_.revalidate(error)) {
      setStatus(QString::fromStdString(error));
      return;
    }
    CamberDesignOperation operation;
    operation.kind = CamberDesignOperationKind::setCamberPoints;
    operation.camberPoints = camberSplineDraft_.applyPoints();
    addedCamberPlot_->setDraftEditingEnabled(false);
    if (!startOperation(operation, addedCamberApplyButton_)) {
      addedCamberPlot_->setDraftEditingEnabled(true);
      setStatus(QStringLiteral("The operation could not be started."));
      return;
    }
  }

  void cancelCamberSplineEditing() {
    if (busy_ || !camberSplineEditing_) {
      return;
    }
    stagingTabs_->setCurrentIndex(0);
    camberSplineDraft_.clearDragUndo();
    camberSplineDraft_.clear();
    camberSplineEditing_ = false;
    appliedCamberComparison_.reset();
    addedCamberPlot_->setDraftEditingEnabled(false);
    addedCamberPlot_->clearDraft();
    addedCamberPlot_->setReport(snapshot_.staging, true);
    setCamberDraftUi(false);
    updateCamberValuesDialog();
    refreshActionStates();
    setStatus(QStringLiteral("Added Camber edit cancelled"));
  }

  void openCamberSplineControlPoints() {
    if (busy_ || !camberSplineEditing_ ||
        camberSplineControlPointDialog_ != nullptr) {
      return;
    }
    stagingTabs_->setCurrentIndex(0);
    camberSplineDraft_.clearDragUndo();
    std::vector<bool> locked;
    const std::vector<AddedCamberPoint>& points =
        camberSplineDraft_.points();
    locked.reserve(points.size());
    for (std::size_t index = 0; index < points.size(); ++index) {
      locked.push_back(camberSplineDraft_.slopeBreakLocked(index));
    }
    auto* dialog = new CamberSplineControlPointDialog(
        points, locked, owner_, camberSplineDraft_.seedless());
    camberSplineControlPointDialog_ = dialog;
    dialog->setApplyHandler(
        [this](const std::vector<AddedCamberPoint>& points,
               QString& error) {
          std::string modelError;
          if (!camberSplineDraft_.setControlPoints(points, modelError)) {
            error = QString::fromStdString(modelError);
            return false;
          }
          camberSplineDraft_.clearDragUndo();
          refreshCamberDraftView();
          return true;
        });
    QObject::connect(dialog, &QDialog::finished, owner_,
                     [this, dialog](int) {
                       if (camberSplineControlPointDialog_ == dialog) {
                         camberSplineControlPointDialog_ = nullptr;
                       }
                       dialog->deleteLater();
                     });
    dialog->open();
  }

  void startLoadingSplineEditing() {
    if (busy_ || !snapshot_.hasGeometry || activeDraft_ != nullptr ||
        camberSplineControlPointDialog_ != nullptr ||
        camberSplineEditing_ || loadingSplineEditing_) {
      return;
    }
    stagingTabs_->setCurrentIndex(1);
    if (snapshot_.camberEvaluationGrid.x.size() < 2) {
      setStatus(QStringLiteral(
          "The Added Loading evaluation grid is unavailable."));
      return;
    }
    std::vector<AddedLoadingPoint> baseline;
    if (snapshot_.staging.kind == CamberStagingKind::addedLoading) {
      baseline = snapshot_.staging.addedLoading;
    } else if (snapshot_.staging.kind == CamberStagingKind::addedCamber) {
      QMessageBox box(
          QMessageBox::Question, QStringLiteral("Edit Added Loading"),
          QStringLiteral(
              "The current staging contains explicit Added Camber.\n"
              "Editing Loading will replace it with a new Loading "
              "definition when you finish editing.\n\n"
              "Start with a neutral Loading distribution?"),
          QMessageBox::Yes | QMessageBox::No, owner_);
      box.setObjectName(
          QStringLiteral("camberCamberToLoadingConfirmationDialog"));
      box.setDefaultButton(QMessageBox::No);
      if (box.exec() != QMessageBox::Yes) {
        setStatus(QStringLiteral("Added Loading edit cancelled"));
        return;
      }
      baseline = {AddedLoadingPoint{0.0, 0.0},
                  AddedLoadingPoint{1.0, 0.0}};
    } else {
      baseline = {AddedLoadingPoint{0.0, 0.0},
                  AddedLoadingPoint{1.0, 0.0}};
    }
    if (baseline.size() < 2) {
      setStatus(QStringLiteral(
          "The current Added Loading definition has fewer than two points."));
      return;
    }
    if (!beginLoadingSplineDraft(
            std::move(baseline), {},
            baseline.size() > kSeedlessBaselineThreshold)) {
      return;
    }
    setStatus(QStringLiteral("Editing Added Loading"));
  }

  bool beginLoadingSplineDraft(std::vector<AddedLoadingPoint> baseline,
                               const QString& originHint,
                               bool seedless = false) {
    std::string error;
    const bool began =
        seedless
            ? loadingSplineDraft_.beginSeedless(
                  std::move(baseline), snapshot_.camberEvaluationGrid, error)
            : loadingSplineDraft_.begin(
                  std::move(baseline), snapshot_.camberEvaluationGrid, error);
    if (!began) {
      setStatus(QString::fromStdString(error));
      return false;
    }
    loadingSplineEditing_ = true;
    appliedLoadingComparison_.reset();
    loadingDraftOriginHint_ = originHint;
    stagingTabs_->setCurrentIndex(1);
    setLoadingDraftUi(true);
    addedLoadingPlot_->setDraftEditingEnabled(true);
    addedCamberPlot_->setDraftEditingEnabled(false);
    addedLoadingPlot_->setSampleMarkersEnabled(false);
    addedCamberPlot_->setSampleMarkersEnabled(false);
    refreshLoadingDraftView();
    addedLoadingPlot_->fitVisibleData();
    addedCamberPlot_->fitVisibleData();
    addedLoadingPlot_->setFocus(Qt::OtherFocusReason);
    if (!originHint.isEmpty()) {
      setStatus(originHint);
    }
    return true;
  }

  void setLoadingDraftUi(bool editing) {
    if (addedLoadingActionStack_ != nullptr) {
      addedLoadingActionStack_->setCurrentIndex(editing ? 1 : 0);
    }
    refreshActionStates();
  }

  void refreshLoadingDraftView() {
    if (!loadingSplineEditing_ || !loadingSplineDraft_.active()) {
      return;
    }
    const std::vector<AddedLoadingPoint>& points =
        loadingSplineDraft_.points();
    std::vector<bool> locked;
    std::vector<bool> endpoint;
    locked.reserve(points.size());
    endpoint.reserve(points.size());
    for (std::size_t index = 0; index < points.size(); ++index) {
      locked.push_back(loadingSplineDraft_.slopeBreakLocked(index));
      endpoint.push_back(loadingSplineDraft_.endpoint(index));
    }
    addedLoadingPlot_->setLoadingDraft(
        loadingSplineDraft_.evaluatedBaselineLoadingCurve(),
        loadingSplineDraft_.evaluatedLoadingCurve(), points, locked, endpoint,
        loadingSplineDraft_.activeNode(), loadingSplineDraft_.summary(),
        false);
    addedCamberPlot_->setDerivedCamberDraft(
        loadingSplineDraft_.evaluatedBaselineCamber(),
        loadingSplineDraft_.evaluatedCamber(),
        QStringLiteral(
            "Live Added Camber from Added Loading draft (readonly)"),
        false);
    updateLoadingValuesDialog();
    updateCamberValuesDialog();
    refreshActionStates();
  }

  void startLoadingSplineApply() {
    if (busy_ || !loadingSplineEditing_ || !loadingSplineDraft_.active()) {
      return;
    }
    stagingTabs_->setCurrentIndex(1);
    loadingSplineDraft_.clearDragUndo();
    std::string error;
    if (!loadingSplineDraft_.revalidate(error)) {
      setStatus(QString::fromStdString(error));
      return;
    }
    CamberDesignOperation operation;
    operation.kind = CamberDesignOperationKind::setLoadingPoints;
    operation.loadingPoints = loadingSplineDraft_.applyPoints();
    addedLoadingPlot_->setDraftEditingEnabled(false);
    if (!startOperation(operation, addedLoadingApplyButton_)) {
      addedLoadingPlot_->setDraftEditingEnabled(true);
      setStatus(QStringLiteral("The operation could not be started."));
      return;
    }
  }

  void cancelLoadingSplineEditing() {
    if (busy_ || !loadingSplineEditing_) {
      return;
    }
    stagingTabs_->setCurrentIndex(1);
    loadingSplineDraft_.clearDragUndo();
    loadingSplineDraft_.clear();
    loadingSplineEditing_ = false;
    appliedLoadingComparison_.reset();
    loadingDraftOriginHint_.clear();
    addedLoadingPlot_->setDraftEditingEnabled(false);
    addedLoadingPlot_->clearLoadingDraft();
    addedLoadingPlot_->setReport(snapshot_.staging, true);
    addedCamberPlot_->clearDerivedCamberDraft();
    addedCamberPlot_->setReport(snapshot_.staging, true);
    setLoadingDraftUi(false);
    updateLoadingValuesDialog();
    updateCamberValuesDialog();
    refreshActionStates();
    setStatus(QStringLiteral("Added Loading edit cancelled"));
  }

  void openLoadingSplineControlPoints() {
    if (busy_ || !loadingSplineEditing_ ||
        camberSplineControlPointDialog_ != nullptr) {
      return;
    }
    stagingTabs_->setCurrentIndex(1);
    loadingSplineDraft_.clearDragUndo();
    std::vector<bool> locked;
    const std::vector<AddedLoadingPoint>& points =
        loadingSplineDraft_.points();
    locked.reserve(points.size());
    for (std::size_t index = 0; index < points.size(); ++index) {
      locked.push_back(loadingSplineDraft_.slopeBreakLocked(index));
    }
    auto* dialog = new CamberSplineControlPointDialog(
        points, locked, CamberSplineControlPointDialog::Kind::addedLoading,
        owner_, loadingSplineDraft_.seedless());
    camberSplineControlPointDialog_ = dialog;
    dialog->setLoadingApplyHandler(
        [this](const std::vector<AddedLoadingPoint>& points,
               QString& error) {
          std::string modelError;
          if (!loadingSplineDraft_.setControlPoints(points, modelError)) {
            error = QString::fromStdString(modelError);
            return false;
          }
          loadingSplineDraft_.clearDragUndo();
          refreshLoadingDraftView();
          return true;
        });
    QObject::connect(dialog, &QDialog::finished, owner_,
                     [this, dialog](int) {
                       if (camberSplineControlPointDialog_ == dialog) {
                         camberSplineControlPointDialog_ = nullptr;
                       }
                       dialog->deleteLater();
                     });
    dialog->open();
  }

  void clearLoadingSplineDraftState() {
    loadingSplineDraft_.clear();
    loadingSplineEditing_ = false;
    appliedLoadingComparison_.reset();
    loadingDraftOriginHint_.clear();
    setLoadingDraftUi(false);
    if (addedLoadingPlot_ != nullptr) {
      addedLoadingPlot_->setDraftEditingEnabled(false);
      addedLoadingPlot_->clearLoadingDraft();
    }
    if (addedCamberPlot_ != nullptr) {
      addedCamberPlot_->clearDerivedCamberDraft();
    }
  }

  Result<void> openAddedLoadingDraft(const AddedLoadingDraft& draft,
                                     const QString& originHint) {
    if (const Result<void> check = checkSynchronousCall();
        check.isErr()) {
      return check;
    }
    if (!snapshot_.hasGeometry) {
      return Result<void>::fail(noGeometryError());
    }
    if (activeDraft_ != nullptr || camberSplineEditing_ ||
        loadingSplineEditing_ ||
        camberSplineControlPointDialog_ != nullptr) {
      return Result<void>::fail(draftOpenError());
    }
    if (!beginLoadingSplineDraft(
            draft.points, originHint,
            draft.points.size() > kSeedlessBaselineThreshold)) {
      return Result<void>::fail(
          guiError("gui.cdesLoadingDraftInvalid",
                   "The analysis loading draft could not be opened."));
    }
    return Result<void>::ok();
  }

  void showAddedCamberValues() {
    if (!snapshot_.hasGeometry) {
      return;
    }
    stagingTabs_->setCurrentIndex(0);
    if (camberValuesDialog_ == nullptr) {
      camberValuesDialog_ = new CamberValuesDialog(
          CamberValuesDialog::Kind::addedCamber, owner_);
      QObject::connect(camberValuesDialog_, &QDialog::finished, owner_,
                       [this]() {
                         if (camberValuesDialog_ != nullptr) {
                           camberValuesDialog_->deleteLater();
                           camberValuesDialog_ = nullptr;
                         }
                       });
    }
    updateCamberValuesDialog();
    camberValuesDialog_->show();
    camberValuesDialog_->raise();
    camberValuesDialog_->activateWindow();
  }

  void showLoadingValues() {
    if (!snapshot_.hasGeometry) {
      return;
    }
    stagingTabs_->setCurrentIndex(1);
    if (loadingValuesDialog_ == nullptr) {
      loadingValuesDialog_ = new CamberValuesDialog(
          CamberValuesDialog::Kind::addedLoading, owner_);
      QObject::connect(loadingValuesDialog_, &QDialog::finished, owner_,
                       [this]() {
                         if (loadingValuesDialog_ != nullptr) {
                           loadingValuesDialog_->deleteLater();
                           loadingValuesDialog_ = nullptr;
                         }
                       });
    }
    updateLoadingValuesDialog();
    loadingValuesDialog_->show();
    loadingValuesDialog_->raise();
    loadingValuesDialog_->activateWindow();
  }

  void updateCamberValuesDialog() {
    if (camberValuesDialog_ == nullptr) {
      return;
    }
    if (loadingSplineEditing_ && loadingSplineDraft_.active()) {
      camberValuesDialog_->setAddedCamberValues(
          loadingSplineDraft_.evaluatedCamber(), true);
      return;
    }
    if (camberSplineEditing_ && camberSplineDraft_.active()) {
      camberValuesDialog_->setAddedCamberValues(
          camberSplineDraft_.applyPoints(), true);
      return;
    }
    camberValuesDialog_->setAddedCamberValues(
        snapshot_.staging.addedCamber, false);
  }

  void updateLoadingValuesDialog() {
    if (loadingValuesDialog_ == nullptr) {
      return;
    }
    if (loadingSplineEditing_ && loadingSplineDraft_.active()) {
      loadingValuesDialog_->setLoadingValues(
          loadingSplineDraft_.applyPoints(),
          std::optional<AddedLoadingSummary>{loadingSplineDraft_.summary()},
          true);
      return;
    }
    loadingValuesDialog_->setLoadingValues(
        snapshot_.staging.addedLoading, snapshot_.staging.loadingSummary,
        false);
  }

  void refreshValuesDialogs() {
    updateCamberValuesDialog();
    updateLoadingValuesDialog();
  }

  Result<void> markTransferredClean() {
    if (const Result<void> check = checkSynchronousCall();
        check.isErr()) {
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
    applySnapshot(result->value(), false, false);
    setStatus(QStringLiteral("Transferred"));
    return Result<void>::ok();
  }

  [[nodiscard]]
  bool hasStagedAddition() const noexcept {
    return snapshot_.staging.kind != CamberStagingKind::none;
  }

  void openDraft(CamberDraftDialog* dialog) {
    activeDraft_ = dialog;
    if (dialog->kind() == CamberDraftDialog::Kind::addedCamber) {
      dialog->setApplyHandler(
          [this, dialog](const std::vector<CamberDraftPoint>& points) {
            CamberDesignOperation operation;
            operation.kind = CamberDesignOperationKind::setCamberPoints;
            operation.camberPoints.reserve(points.size());
            for (const CamberDraftPoint& point : points) {
              operation.camberPoints.push_back(
                  AddedCamberPoint{point.x, point.y});
            }
            if (!startOperation(operation, nullptr, dialog)) {
              dialog->setApplying(false);
              dialog->setApplyError(
                  QStringLiteral("The operation could not be started."));
            }
          });
    } else {
      dialog->setApplyHandler(
          [this, dialog](const std::vector<CamberDraftPoint>& points) {
            CamberDesignOperation operation;
            operation.kind = CamberDesignOperationKind::setLoadingPoints;
            operation.loadingPoints.reserve(points.size());
            for (const CamberDraftPoint& point : points) {
              operation.loadingPoints.push_back(
                  AddedLoadingPoint{point.x, point.y});
            }
            if (!startOperation(operation, nullptr, dialog)) {
              dialog->setApplying(false);
              dialog->setApplyError(
                  QStringLiteral("The operation could not be started."));
            }
          });
    }
    QObject::connect(dialog, &QDialog::finished, owner_,
                     [this, dialog](int) {
                       if (activeDraft_ == dialog) {
                         activeDraft_ = nullptr;
                       }
                       if (activeDialog_ == dialog) {
                         activeDialog_ = nullptr;
                       }
                       dialog->deleteLater();
                     });
    dialog->open();
  }

  void startGeometryOperation() {
    const std::optional<CamberDesignOperation> operation =
        geometryOperation();
    if (!operation.has_value()) {
      setStatus(QStringLiteral("Check the geometry inputs."));
      return;
    }
    (void)startOperation(*operation, geometryApplyButton_);
  }

  std::optional<CamberDesignOperation> geometryOperation() const {
    CamberDesignOperation operation;
    const int index = geometryOperationCombo_->currentIndex();
    if (index == 0) {
      operation.kind =
          CamberDesignOperationKind::scaleThicknessCamber;
      if (!readDouble(thicknessFactorEdit_, operation.a) ||
          !readDouble(camberFactorEdit_, operation.b)) {
        return std::nullopt;
      }
    } else if (index == 1) {
      operation.kind =
          CamberDesignOperationKind::setThicknessCamberTargets;
      if (!readDouble(maximumFullThicknessEdit_, operation.a) ||
          !readDouble(maximumCamberEdit_, operation.b)) {
        return std::nullopt;
      }
      operation.policy = QuestionableInputPolicy::reject;
    } else if (index == 2) {
      operation.kind = CamberDesignOperationKind::moveHighPoints;
      if (!readDouble(thicknessHighPointEdit_, operation.a) ||
          !readDouble(camberHighPointEdit_, operation.b)) {
        return std::nullopt;
      }
    } else {
      return std::nullopt;
    }
    return operation;
  }

  void startStagingScale() {
    double factor = 0.0;
    if (!readDouble(stagingScaleFactorEdit_, factor)) {
      setStatus(QStringLiteral("Check the Added Camber scale factor."));
      return;
    }
    CamberDesignOperation operation;
    operation.kind = CamberDesignOperationKind::scaleStagedAddition;
    operation.a = factor;
    (void)startOperation(operation, stagingScaleButton_);
  }

  bool readDouble(const QLineEdit* edit, double& value) const {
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

  void applySourceVisibility(bool visible) {
    geometryPlot_->setShowSourceAirfoil(visible);
  }

  void applySnapshot(const CamberDesignWorkerSnapshot& snapshot,
                     bool fitGeometry, bool fitStaging) {
    snapshot_ = snapshot;
    if (!snapshot_.hasGeometry) {
      camberSplineDraft_.clear();
      camberSplineEditing_ = false;
      appliedCamberComparison_.reset();
      setCamberDraftUi(false);
      loadingSplineDraft_.clear();
      loadingSplineEditing_ = false;
      appliedLoadingComparison_.reset();
      loadingDraftOriginHint_.clear();
      setLoadingDraftUi(false);
      airfoilNameLabel_->setText(QStringLiteral("none"));
      pointsValueLabel_->setText(QStringLiteral("0"));
      stateValueLabel_->setText(QStringLiteral("No airfoil"));
      stagingValueLabel_->setText(QStringLiteral("None"));
      refreshStagingLabels();
      geometryPlot_->clear();
      distributionPlot_->clear();
      addedCamberPlot_->clear();
      addedLoadingPlot_->clear();
      refreshActionStates();
      refreshValuesDialogs();
      return;
    }

    airfoilNameLabel_->setText(airfoilName(snapshot_.output.geometry));
    pointsValueLabel_->setText(
        QString::number(static_cast<qulonglong>(snapshot_.pointCount)));
    stateValueLabel_->setText(snapshot_.dirty
                                  ? QStringLiteral("Modified")
                                  : QStringLiteral("Clean"));
    stagingValueLabel_->setText(stagingText(snapshot_.staging.kind));
    refreshStagingLabels();
    geometryPlot_->setShowSourceAirfoil(
        showSourceCheckBox_->isChecked());
    geometryPlot_->setGeometryData(snapshot_.source,
                                   snapshot_.output.geometry,
                                   std::nullopt, fitGeometry);
    if (snapshot_.hasThicknessReport) {
      distributionPlot_->setReport(snapshot_.thicknessCamber,
                                   fitGeometry);
    } else {
      distributionPlot_->clear();
    }
    if (!camberSplineEditing_ && !appliedCamberComparison_.has_value()) {
      addedCamberPlot_->clearAppliedComparison();
    }
    if (!loadingSplineEditing_ && !appliedLoadingComparison_.has_value()) {
      addedLoadingPlot_->clearAppliedComparison();
    }
    if (camberSplineEditing_) {
      addedCamberPlot_->setReport(snapshot_.staging, false);
      refreshCamberDraftView();
    } else {
      addedCamberPlot_->clearDraft();
      addedCamberPlot_->setReport(snapshot_.staging, false);
      if (!loadingSplineEditing_) {
        if (appliedCamberComparison_.has_value()) {
          addedCamberPlot_->setAppliedComparison(
              appliedCamberComparison_->appliedCurve,
              appliedCamberComparison_->baselineCurve,
              appliedCamberComparison_->controlPoints, fitStaging);
        } else if (fitStaging) {
          addedCamberPlot_->fitVisibleData();
        }
      }
    }
    if (loadingSplineEditing_) {
      refreshLoadingDraftView();
    } else {
      addedLoadingPlot_->setReport(snapshot_.staging, false);
      if (appliedLoadingComparison_.has_value()) {
        addedLoadingPlot_->setLoadingAppliedComparison(
            appliedLoadingComparison_->appliedCurve,
            appliedLoadingComparison_->baselineCurve,
            appliedLoadingComparison_->controlPoints,
            appliedLoadingComparison_->summary, fitStaging);
      } else if (fitStaging) {
        addedLoadingPlot_->fitVisibleData();
      }
    }
    refreshActionStates();
    refreshValuesDialogs();
  }

  void refreshActionStates() {
    if (updatingControls_) {
      return;
    }
    const bool hasGeometry = snapshot_.hasGeometry;
    const bool staged = hasStaging(snapshot_.staging);
    const bool camberEditing = camberSplineEditing_;
    const bool loadingEditing = loadingSplineEditing_;
    const bool editing = camberEditing || loadingEditing;
    const bool canOperate = hasGeometry && !busy_ && !editing;
    resetButton_->setEnabled(
        canOperate &&
        (snapshot_.dirty || snapshot_.staging.kind != CamberStagingKind::none ||
         !sameGeometryCoordinates(snapshot_.source,
                                  snapshot_.output.geometry)));
    showSourceCheckBox_->setEnabled(hasGeometry && !busy_);
    addedCamberCurrentButton_->setEnabled(canOperate);
    addedCamberEditButton_->setEnabled(canOperate);
    addedCamberControlPointsButton_->setEnabled(camberEditing && !busy_ &&
                                                hasGeometry);
    addedCamberApplyButton_->setEnabled(camberEditing && !busy_);
    addedCamberCancelButton_->setEnabled(camberEditing && !busy_);
    addedCamberShowValuesButton_->setEnabled(hasGeometry && !busy_);
    addedLoadingEditButton_->setEnabled(canOperate);
    addedLoadingControlPointsButton_->setEnabled(
        loadingEditing && !busy_ && hasGeometry);
    addedLoadingApplyButton_->setEnabled(loadingEditing && !busy_);
    addedLoadingCancelButton_->setEnabled(loadingEditing && !busy_);
    addedLoadingShowValuesButton_->setEnabled(hasGeometry && !busy_);
    createLoadingFromAnalysisButton_->setEnabled(canOperate);
    geometryOperationCombo_->setEnabled(canOperate);
    geometryOperationStack_->setEnabled(canOperate);
    geometryApplyButton_->setEnabled(
        canOperate && geometryOperation().has_value());
    double ignored = 0.0;
    stagingScaleFactorEdit_->setEnabled(canOperate && staged);
    stagingScaleButton_->setEnabled(
        canOperate && staged &&
        readDouble(stagingScaleFactorEdit_, ignored));
    stagingClearButton_->setEnabled(canOperate && staged);
    stagingAddButton_->setEnabled(canOperate && staged);
  }

  void refreshStagingLabels() {
    if (stagingGroup_ == nullptr) {
      return;
    }
    const CamberStagingKind kind = snapshot_.staging.kind;
    if (kind == CamberStagingKind::addedLoading) {
      stagingGroup_->setTitle(QStringLiteral("Apply Added Loading"));
      stagingScaleButton_->setText(QStringLiteral("Scale Added Loading"));
      stagingClearButton_->setText(QStringLiteral("Clear Added Loading"));
      stagingAddButton_->setText(
          QStringLiteral("Apply Added Loading to Geometry"));
    } else if (kind == CamberStagingKind::addedCamber) {
      stagingGroup_->setTitle(QStringLiteral("Apply Added Camber"));
      stagingScaleButton_->setText(QStringLiteral("Scale Added Camber"));
      stagingClearButton_->setText(QStringLiteral("Clear Added Camber"));
      stagingAddButton_->setText(
          QStringLiteral("Apply Added Camber to Geometry"));
    } else {
      stagingGroup_->setTitle(QStringLiteral("Staged Addition"));
      stagingScaleButton_->setText(
          QStringLiteral("Scale Staged Addition"));
      stagingClearButton_->setText(
          QStringLiteral("Clear Staged Addition"));
      stagingAddButton_->setText(
          QStringLiteral("Apply Staged Addition to Geometry"));
    }
  }

  void setBusy(bool busy) {
    const bool changed = busy_ != busy;
    busy_ = busy;
    if (!busy && activeButton_ != nullptr) {
      activeButton_->setText(activeButtonText_);
      activeButton_ = nullptr;
      activeButtonText_.clear();
    }
    refreshActionStates();
    if (changed) {
      Q_EMIT owner_->busyChanged(busy);
    }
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

  void showEvent() {
    if (!firstShow_) {
      return;
    }
    firstShow_ = false;
    const int height = std::max(owner_->height(), 620);
    const int contentHeight =
        std::max(workspacePanel_->minimumSizeHint().height(),
                 workspacePanel_->sizeHint().height());
    const int maximumUpper = std::max(1, height / 3);
    const int upper = std::min(contentHeight, maximumUpper);
    const int lower = std::max(1, height - upper);
    mainSplitter_->setSizes({upper, lower});

    const int width = std::max(owner_->width(), 960);
    const int geometryWidth = (width * 40) / 100;
    resultSplitter_->setSizes(
        {geometryWidth, std::max(1, width - geometryWidth)});

    const int distributionTop = std::max(1, lower / 2);
    distributionsSplitter_->setSizes(
        {distributionTop, std::max(1, lower - distributionTop)});
  }

  XFoilCamberDesignWidget* owner_{};
  QSplitter* mainSplitter_{};
  QSplitter* resultSplitter_{};
  QSplitter* distributionsSplitter_{};
  QTabWidget* stagingTabs_{};
  QFrame* workspacePanel_{};
  QFrame* operationsPanel_{};
  QFrame* transferHost_{nullptr};
  QFrame* geometryPanel_{};
  QFrame* thicknessCamberPanel_{};
  GeometryDesignPlotView* geometryPlot_{};
  CamberDistributionPlotView* distributionPlot_{};
  CamberStagingPlotView* addedCamberPlot_{};
  CamberStagingPlotView* addedLoadingPlot_{};
  QLabel* airfoilNameLabel_{};
  QLabel* pointsValueLabel_{};
  QLabel* stateValueLabel_{};
  QLabel* stagingValueLabel_{};
  QLabel* distributionLegend_{};
  QCheckBox* showSourceCheckBox_{};
  QComboBox* scaleModeCombo_{};
  QPushButton* resetButton_{};
  QWidget* operationsRow_{};
  QGroupBox* addedCamberGroup_{};
  QGroupBox* addedLoadingGroup_{};
  QGroupBox* geometryGroup_{};
  QGroupBox* stagingGroup_{};
  QStackedWidget* addedCamberActionStack_{};
  QStackedWidget* addedLoadingActionStack_{};
  QPushButton* addedCamberCurrentButton_{};
  QPushButton* addedCamberEditButton_{};
  QPushButton* addedCamberControlPointsButton_{};
  QPushButton* addedCamberApplyButton_{};
  QPushButton* addedCamberCancelButton_{};
  QPushButton* addedCamberShowValuesButton_{};
  QPushButton* createLoadingFromAnalysisButton_{};
  QPushButton* addedLoadingEditButton_{};
  QPushButton* addedLoadingControlPointsButton_{};
  QPushButton* addedLoadingApplyButton_{};
  QPushButton* addedLoadingCancelButton_{};
  QPushButton* addedLoadingShowValuesButton_{};
  QComboBox* geometryOperationCombo_{};
  QStackedWidget* geometryOperationStack_{};
  QLineEdit* thicknessFactorEdit_{};
  QLineEdit* camberFactorEdit_{};
  QLineEdit* maximumFullThicknessEdit_{};
  QLineEdit* maximumCamberEdit_{};
  QLineEdit* thicknessHighPointEdit_{};
  QLineEdit* camberHighPointEdit_{};
  QPushButton* geometryApplyButton_{};
  QLineEdit* stagingScaleFactorEdit_{};
  QPushButton* stagingScaleButton_{};
  QPushButton* stagingClearButton_{};
  QPushButton* stagingAddButton_{};
  QHBoxLayout* thicknessHeaderLayout_{};
  CamberValuesDialog* camberValuesDialog_{nullptr};
  CamberValuesDialog* loadingValuesDialog_{nullptr};
  CamberDesignWorkerSnapshot snapshot_;
  QString statusText_{QStringLiteral("No airfoil")};
  QString statusCode_;
  std::optional<CamberDesignOperation> activeOperation_;
  std::optional<qulonglong> activeJobId_;
  QPushButton* activeButton_{};
  QString activeButtonText_;
  CamberDraftDialog* activeDialog_{};
  CamberDraftDialog* activeDraft_{};
  AddedCamberSplineDraft camberSplineDraft_;
  bool camberSplineEditing_{false};
  std::optional<AppliedCamberComparison> appliedCamberComparison_;
  AddedLoadingSplineDraft loadingSplineDraft_;
  bool loadingSplineEditing_{false};
  std::optional<AppliedLoadingComparison> appliedLoadingComparison_;
  QString loadingDraftOriginHint_;
  CamberSplineControlPointDialog* camberSplineControlPointDialog_{nullptr};
  qulonglong lastJobId_{0};
  bool busy_{false};
  bool updatingControls_{false};
  bool firstShow_{true};
  bool workerReady_{false};
  bool shutdown_{false};
  QThread* thread_{};
  GuiCamberDesignWorker* worker_{};
};

XFoilCamberDesignWidget::XFoilCamberDesignWidget(QWidget* parent)
    : QWidget(parent), impl_(std::make_unique<Impl>(this)) {}

XFoilCamberDesignWidget::~XFoilCamberDesignWidget() = default;

Result<void> XFoilCamberDesignWidget::setGeometry(
    geometry::AirfoilGeometry geometry) {
  return impl_->setGeometry(std::move(geometry));
}

bool XFoilCamberDesignWidget::hasGeometry() const noexcept {
  return impl_ != nullptr && impl_->snapshot_.hasGeometry;
}

QWidget* XFoilCamberDesignWidget::transferActionHost() const {
  return impl_ != nullptr ? impl_->transferHost_ : nullptr;
}

std::optional<geometry::AirfoilGeometry>
XFoilCamberDesignWidget::geometry() const {
  if (impl_ == nullptr || !impl_->snapshot_.hasGeometry) {
    return std::nullopt;
  }
  return impl_->snapshot_.output.geometry;
}

CamberDesignOutput XFoilCamberDesignWidget::output() const {
  if (impl_ == nullptr) {
    return {};
  }
  return impl_->snapshot_.output;
}

bool XFoilCamberDesignWidget::isDirty() const noexcept {
  return impl_ != nullptr && impl_->snapshot_.dirty;
}

bool XFoilCamberDesignWidget::hasStagedAddition() const noexcept {
  return impl_ != nullptr && impl_->hasStagedAddition();
}

bool XFoilCamberDesignWidget::isBusy() const noexcept {
  return impl_ != nullptr && impl_->busy_;
}

QString XFoilCamberDesignWidget::statusMessage() const {
  return impl_ == nullptr ? QString() : impl_->statusText_;
}

Result<void> XFoilCamberDesignWidget::openAddedLoadingDraft(
    const AddedLoadingDraft& draft, const QString& originHint) {
  if (impl_ == nullptr) {
    return Result<void>::fail(workerUnavailableError());
  }
  return impl_->openAddedLoadingDraft(draft, originHint);
}

Result<void> XFoilCamberDesignWidget::markTransferredClean() {
  if (impl_ == nullptr) {
    return Result<void>::fail(workerUnavailableError());
  }
  return impl_->markTransferredClean();
}

Result<void> XFoilCamberDesignWidget::resetToSource() {
  if (impl_ == nullptr) {
    return Result<void>::fail(workerUnavailableError());
  }
  return impl_->resetToSource();
}

void XFoilCamberDesignWidget::setShowSourceAirfoil(bool visible) {
  if (impl_ == nullptr) {
    return;
  }
  impl_->updatingControls_ = true;
  impl_->showSourceCheckBox_->setChecked(visible);
  impl_->updatingControls_ = false;
  impl_->applySourceVisibility(visible);
}

bool XFoilCamberDesignWidget::showSourceAirfoil() const {
  return impl_ != nullptr && impl_->showSourceCheckBox_->isChecked();
}

void XFoilCamberDesignWidget::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  impl_->showEvent();
}

}  // namespace xfoil::gui

// End: src/gui/XFoilCamberDesignWidget.cpp
