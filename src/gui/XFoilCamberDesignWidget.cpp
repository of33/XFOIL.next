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
// Embeddable CDES shell: one private CamberDesignWorkspace, compact state
// header, Geometry plot and three read-only distribution/staging views.

#include "xfoil/gui/XFoilCamberDesignWidget.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <QCheckBox>
#include <QColor>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPalette>
#include <QPushButton>
#include <QShowEvent>
#include <QSizePolicy>
#include <QSplitter>
#include <QVBoxLayout>
#include <QWidget>

#include "plots/CamberDistributionPlotView.h"
#include "plots/CamberStagingPlotView.h"
#include "plots/GeometryDesignPlotView.h"

namespace xfoil::gui {
namespace {

QString stagingText(CamberStagingKind kind) {
  switch (kind) {
    case CamberStagingKind::addedCamber:
      return QStringLiteral("Added Camber");
    case CamberStagingKind::addedLoading:
      return QStringLiteral("Added Loading");
    case CamberStagingKind::none:
      break;
  }
  return QStringLiteral("None");
}

QString airfoilName(const geometry::AirfoilGeometry& geometry) {
  return QString::fromStdString(std::string{geometry.name()});
}

}  // namespace

class XFoilCamberDesignWidget::Impl {
 public:
  explicit Impl(XFoilCamberDesignWidget* owner) : owner_(owner) {
    buildUi();
    refreshAll(false);
  }

  ~Impl() = default;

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
    workspaceLayout->setSpacing(0);
    buildHeader(workspaceLayout);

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

    stagedSplitter_ = new QSplitter(Qt::Vertical,
                                    distributionsSplitter_);
    stagedSplitter_->setObjectName(QStringLiteral("stagedSplitter"));
    stagedSplitter_->setChildrenCollapsible(false);

    addedCamberPlot_ = new CamberStagingPlotView(
        CamberStagingPlotView::Kind::addedCamber, stagedSplitter_);
    addedCamberPlot_->setObjectName(
        QStringLiteral("addedCamberView"));
    addedCamberPanel_ =
        makePanel(QStringLiteral("addedCamberPanel"),
                  QStringLiteral("Added Camber"),
                  addedCamberPlot_, stagedSplitter_);

    addedLoadingPlot_ = new CamberStagingPlotView(
        CamberStagingPlotView::Kind::addedLoading, stagedSplitter_);
    addedLoadingPlot_->setObjectName(
        QStringLiteral("addedLoadingView"));
    addedLoadingPanel_ =
        makePanel(QStringLiteral("addedLoadingPanel"),
                  QStringLiteral("Added Loading"),
                  addedLoadingPlot_, stagedSplitter_);

    distributionsSplitter_->addWidget(thicknessCamberPanel_);
    distributionsSplitter_->addWidget(stagedSplitter_);
    distributionsSplitter_->setStretchFactor(0, 1);
    distributionsSplitter_->setStretchFactor(1, 1);
    distributionsSplitter_->setSizes({260, 260});

    stagedSplitter_->addWidget(addedCamberPanel_);
    stagedSplitter_->addWidget(addedLoadingPanel_);
    stagedSplitter_->setStretchFactor(0, 1);
    stagedSplitter_->setStretchFactor(1, 1);
    stagedSplitter_->setSizes({130, 130});

    resultSplitter_->addWidget(geometryPanel_);
    resultSplitter_->addWidget(distributionsSplitter_);
    resultSplitter_->setStretchFactor(0, 55);
    resultSplitter_->setStretchFactor(1, 45);
    resultSplitter_->setSizes({550, 450});

    mainSplitter_->addWidget(workspacePanel_);
    mainSplitter_->addWidget(resultSplitter_);
    mainSplitter_->setStretchFactor(0, 0);
    mainSplitter_->setStretchFactor(1, 1);
    mainSplitter_->setSizes({40, 580});
    outer->addWidget(mainSplitter_, 1);

    stagingLink_ = std::make_unique<CamberStagingAxisLink>(
        addedCamberPlot_, addedLoadingPlot_);

    QObject::connect(showSourceCheckBox_, &QCheckBox::toggled, owner_,
                     [this](bool checked) {
                       if (!updatingControls_) {
                         applySourceVisibility(checked);
                       }
                     });
    QObject::connect(resetButton_, &QPushButton::clicked, owner_,
                     [this]() { (void)workspace_.resetToSource(); refreshAll(true); });

    owner_->setMinimumSize(960, 620);
  }

  void buildHeader(QVBoxLayout* workspaceLayout) {
    auto* header = new QWidget(workspacePanel_);
    header->setObjectName(QStringLiteral("camberHeader"));
    auto* row = new QHBoxLayout(header);
    row->setContentsMargins(0, 0, 0, 0);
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

    row->addWidget(new QLabel(QStringLiteral("Staging:"), header));
    stagingValueLabel_ = new QLabel(QStringLiteral("None"), header);
    stagingValueLabel_->setObjectName(
        QStringLiteral("stagingValueLabel"));
    row->addWidget(stagingValueLabel_);
    row->addStretch(1);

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

    workspaceLayout->addWidget(header);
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

  void applySourceVisibility(bool visible) {
    geometryPlot_->setShowSourceAirfoil(visible);
  }

  void refreshAll(bool fit) {
    if (!workspace_.hasGeometry()) {
      geometryPlot_->clear();
      distributionPlot_->clear();
      addedCamberPlot_->clear();
      addedLoadingPlot_->clear();
      updateHeader();
      return;
    }

    geometryPlot_->setGeometryData(workspace_.sourceGeometry(),
                                   workspace_.workingGeometry(),
                                   std::nullopt, fit);

    const Result<CamberThicknessReport> report =
        workspace_.camberThicknessReport();
    if (report.isOk()) {
      distributionPlot_->setReport(report.value(), fit);
    } else {
      distributionPlot_->clear();
    }

    const CamberStagingReport staging = workspace_.camberStagingReport();
    addedCamberPlot_->setReport(staging, false);
    addedLoadingPlot_->setReport(staging, false);
    if (fit && stagingLink_ != nullptr) {
      stagingLink_->fitBoth();
    }
    updateHeader();
  }

  void updateHeader() {
    const bool hasGeometry = workspace_.hasGeometry();
    if (!hasGeometry) {
      airfoilNameLabel_->setText(QStringLiteral("none"));
      pointsValueLabel_->setText(QStringLiteral("0"));
      stateValueLabel_->setText(QStringLiteral("No airfoil"));
      stagingValueLabel_->setText(QStringLiteral("None"));
    } else {
      const geometry::AirfoilGeometry working = workspace_.workingGeometry();
      airfoilNameLabel_->setText(airfoilName(working));
      pointsValueLabel_->setText(
          QString::number(static_cast<qulonglong>(working.pointCount())));
      stateValueLabel_->setText(workspace_.isDirty()
                                    ? QStringLiteral("Modified")
                                    : QStringLiteral("Clean"));
      stagingValueLabel_->setText(
          stagingText(workspace_.camberStagingReport().kind));
    }

    resetButton_->setEnabled(hasGeometry && workspace_.isDirty());
    showSourceCheckBox_->setEnabled(hasGeometry);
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
    const int geometryWidth = (width * 55) / 100;
    resultSplitter_->setSizes(
        {geometryWidth, std::max(1, width - geometryWidth)});

    const int distributionTop = std::max(1, lower / 2);
    distributionsSplitter_->setSizes(
        {distributionTop, std::max(1, lower - distributionTop)});
    const int stagedTop = std::max(1, (lower / 2) / 2);
    stagedSplitter_->setSizes(
        {stagedTop, std::max(1, (lower / 2) - stagedTop)});
  }

  XFoilCamberDesignWidget* owner_{};
  CamberDesignWorkspace workspace_;
  QSplitter* mainSplitter_{};
  QSplitter* resultSplitter_{};
  QSplitter* distributionsSplitter_{};
  QSplitter* stagedSplitter_{};
  QFrame* workspacePanel_{};
  QFrame* geometryPanel_{};
  QFrame* thicknessCamberPanel_{};
  QFrame* addedCamberPanel_{};
  QFrame* addedLoadingPanel_{};
  GeometryDesignPlotView* geometryPlot_{};
  CamberDistributionPlotView* distributionPlot_{};
  CamberStagingPlotView* addedCamberPlot_{};
  CamberStagingPlotView* addedLoadingPlot_{};
  QLabel* airfoilNameLabel_{};
  QLabel* pointsValueLabel_{};
  QLabel* stateValueLabel_{};
  QLabel* stagingValueLabel_{};
  QLabel* distributionLegend_{};
  QHBoxLayout* thicknessHeaderLayout_{};
  QCheckBox* showSourceCheckBox_{};
  QPushButton* resetButton_{};
  std::unique_ptr<CamberStagingAxisLink> stagingLink_;
  bool firstShow_{true};
  bool updatingControls_{false};
};

XFoilCamberDesignWidget::XFoilCamberDesignWidget(QWidget* parent)
    : QWidget(parent), impl_(std::make_unique<Impl>(this)) {}

XFoilCamberDesignWidget::~XFoilCamberDesignWidget() = default;

Result<void> XFoilCamberDesignWidget::setGeometry(
    geometry::AirfoilGeometry geometry) {
  const Result<void> adopted = impl_->workspace_.adopt(geometry);
  if (adopted.isErr()) {
    return adopted;
  }
  impl_->refreshAll(true);
  return Result<void>::ok();
}

bool XFoilCamberDesignWidget::hasGeometry() const noexcept {
  return impl_ != nullptr && impl_->workspace_.hasGeometry();
}

std::optional<geometry::AirfoilGeometry>
XFoilCamberDesignWidget::geometry() const {
  if (impl_ == nullptr || !impl_->workspace_.hasGeometry()) {
    return std::nullopt;
  }
  return impl_->workspace_.workingGeometry();
}

CamberDesignOutput XFoilCamberDesignWidget::output() const {
  if (impl_ == nullptr) {
    return {};
  }
  return impl_->workspace_.output();
}

bool XFoilCamberDesignWidget::isDirty() const noexcept {
  return impl_ != nullptr && impl_->workspace_.isDirty();
}

Result<void> XFoilCamberDesignWidget::resetToSource() {
  if (impl_ == nullptr) {
    return Result<void>::fail(
        Error::make(ErrorCategory::invalidState, "gui.noGeometry",
                    "No airfoil is loaded.", "cdes"));
  }
  const Result<void> reset = impl_->workspace_.resetToSource();
  if (reset.isErr()) {
    return reset;
  }
  impl_->refreshAll(true);
  return Result<void>::ok();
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
