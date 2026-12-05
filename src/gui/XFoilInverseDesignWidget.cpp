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

// File: src/gui/XFoilInverseDesignWidget.cpp
// Embeddable Inverse Design shell with two independent workspaces, a shared
// read-only geometry view per mode and linked Q/difference plots.

#include "xfoil/gui/XFoilInverseDesignWidget.h"

#include <memory>
#include <optional>
#include <utility>

#include <QCheckBox>
#include <QComboBox>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTabWidget>
#include <QVBoxLayout>

#include "xfoil/FullInverseDesignWorkspace.h"
#include "xfoil/MixedInverseDesignWorkspace.h"
#include "plots/GeometryDesignPlotView.h"
#include "plots/InversePlotView.h"

namespace xfoil::gui {
namespace {

QString geometryName(const geometry::AirfoilGeometry& geometry) {
  const std::string_view name = geometry.name();
  if (name.empty()) {
    return QStringLiteral("\u2014");
  }
  return QString::fromUtf8(name.data(), static_cast<int>(name.size()));
}

QString fullStateText(const FullInverseDesignWorkspace& workspace) {
  if (workspace.hasResult()) {
    const auto result = workspace.result();
    if (result.has_value()) {
      switch (result->diagnostics.status) {
        case InverseConvergenceStatus::converged:
          return QStringLiteral("Converged");
        case InverseConvergenceStatus::notConverged:
          return QStringLiteral("Not converged");
        case InverseConvergenceStatus::notRun:
          break;
      }
    }
  }
  return workspace.isDirty() ? QStringLiteral("Modified")
                             : QStringLiteral("Ready");
}

QString mixedStateText(const MixedInverseDesignWorkspace& workspace) {
  if (workspace.hasResult()) {
    const auto result = workspace.result();
    if (result.has_value()) {
      switch (result->diagnostics.status) {
        case InverseConvergenceStatus::converged:
          return QStringLiteral("Converged");
        case InverseConvergenceStatus::notConverged:
          return QStringLiteral("Not converged");
        case InverseConvergenceStatus::notRun:
          break;
      }
    }
  }
  return workspace.isDirty() ? QStringLiteral("Modified")
                             : QStringLiteral("Ready");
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

}  // namespace

class XFoilInverseDesignWidget::Impl {
 public:
  explicit Impl(XFoilInverseDesignWidget* owner) : owner_(owner) {}

  struct ModePage {
    QWidget* page{};
    QFrame* workspaceBar{};
    QLabel* airfoilLabel{};
    QLabel* pointsLabel{};
    QLabel* stateLabel{};
    QPushButton* resetButton{};
    QCheckBox* showSourceCheck{};
    QComboBox* scaleModeCombo{};
    QLabel* geometryHint{};
    GeometryDesignPlotView* geometryView{};
    InversePlotView* distributionView{};
    InversePlotView* differenceView{};
    QSplitter* resultSplitter{};
    QSplitter* distributionsSplitter{};
    std::unique_ptr<InversePlotAxisLink> axisLink{};
  };

  void build();
  void buildPage(ModePage& page, const QString& prefix,
                 const QString& distributionTitle, InverseDesignMode mode);
  void commit(FullInverseDesignWorkspace full,
              MixedInverseDesignWorkspace mixed);
  void refreshAll(bool fit);
  void refreshFull(bool fit);
  void refreshMixed(bool fit);
  Result<void> resetMode(InverseDesignMode mode);

  XFoilInverseDesignWidget* owner_{};
  QTabWidget* modeTabs_{};
  ModePage fullPage_{};
  ModePage mixedPage_{};
  std::optional<FullInverseDesignWorkspace> full_{};
  std::optional<MixedInverseDesignWorkspace> mixed_{};
  InverseDesignMode mode_{InverseDesignMode::fullInverse};
  bool showSource_{true};
  bool firstShow_{true};
};

void XFoilInverseDesignWidget::Impl::build() {
  auto* root = new QVBoxLayout(owner_);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  modeTabs_ = new QTabWidget(owner_);
  modeTabs_->setObjectName(QStringLiteral("inverseModeTabs"));

  buildPage(fullPage_, QStringLiteral("fullInverse"),
            QStringLiteral("Q Distribution (MDES)"),
            InverseDesignMode::fullInverse);
  buildPage(mixedPage_, QStringLiteral("mixedInverse"),
            QStringLiteral("Q Distribution (QDES)"),
            InverseDesignMode::mixedInverse);

  modeTabs_->addTab(fullPage_.page,
                    QStringLiteral("Full Inverse (MDES)"));
  modeTabs_->addTab(mixedPage_.page,
                    QStringLiteral("Mixed Inverse (QDES)"));
  modeTabs_->setCurrentIndex(0);

  root->addWidget(modeTabs_);

  QObject::connect(modeTabs_, &QTabWidget::currentChanged, owner_,
                   [this](int index) {
                     mode_ = index == 1 ? InverseDesignMode::mixedInverse
                                        : InverseDesignMode::fullInverse;
                   });
}

void XFoilInverseDesignWidget::Impl::buildPage(
    ModePage& page, const QString& prefix,
    const QString& distributionTitle, InverseDesignMode mode) {
  page.page = new QWidget(owner_);
  auto* pageLayout = new QVBoxLayout(page.page);
  pageLayout->setContentsMargins(4, 4, 4, 4);
  pageLayout->setSpacing(4);

  page.workspaceBar = new QFrame(page.page);
  const QString barName = prefix + QStringLiteral("WorkspaceBar");
  page.workspaceBar->setObjectName(barName);
  page.workspaceBar->setFrameShape(QFrame::StyledPanel);
  page.workspaceBar->setStyleSheet(
      QStringLiteral("QFrame#%1 { background-color: #f4f4f4; "
                     "border: 1px solid #b8b8b8; }")
          .arg(barName));
  page.workspaceBar->setMaximumHeight(44);
  auto* barLayout = new QHBoxLayout(page.workspaceBar);
  barLayout->setContentsMargins(6, 4, 6, 4);
  barLayout->setSpacing(10);

  auto* airfoilTitle =
      new QLabel(QStringLiteral("Airfoil:"), page.workspaceBar);
  airfoilTitle->setStyleSheet(QStringLiteral("border: 0;"));
  barLayout->addWidget(airfoilTitle);
  page.airfoilLabel = new QLabel(QStringLiteral("\u2014"),
                                 page.workspaceBar);
  page.airfoilLabel->setObjectName(prefix +
                                   QStringLiteral("AirfoilLabel"));
  page.airfoilLabel->setStyleSheet(QStringLiteral("border: 0;"));
  QFont nameFont = page.airfoilLabel->font();
  nameFont.setBold(true);
  page.airfoilLabel->setFont(nameFont);
  barLayout->addWidget(page.airfoilLabel);

  barLayout->addStretch(1);

  auto* pointsTitle =
      new QLabel(QStringLiteral("Points:"), page.workspaceBar);
  pointsTitle->setStyleSheet(QStringLiteral("border: 0;"));
  barLayout->addWidget(pointsTitle);
  page.pointsLabel = new QLabel(QStringLiteral("\u2014"),
                                page.workspaceBar);
  page.pointsLabel->setObjectName(prefix + QStringLiteral("PointsLabel"));
  page.pointsLabel->setStyleSheet(QStringLiteral("border: 0;"));
  page.pointsLabel->setMinimumWidth(42);
  barLayout->addWidget(page.pointsLabel);

  auto* stateTitle =
      new QLabel(QStringLiteral("State:"), page.workspaceBar);
  stateTitle->setStyleSheet(QStringLiteral("border: 0;"));
  barLayout->addWidget(stateTitle);
  page.stateLabel = new QLabel(QStringLiteral("No airfoil"),
                               page.workspaceBar);
  page.stateLabel->setObjectName(prefix + QStringLiteral("StateLabel"));
  page.stateLabel->setStyleSheet(QStringLiteral("border: 0;"));
  barLayout->addWidget(page.stateLabel);

  barLayout->addStretch(1);

  page.resetButton =
      new QPushButton(QStringLiteral("Reset to source"),
                      page.workspaceBar);
  page.resetButton->setObjectName(prefix + QStringLiteral("ResetButton"));
  page.resetButton->setToolTip(
      QStringLiteral("Restore this inverse mode from the source."));
  page.resetButton->setEnabled(false);
  barLayout->addWidget(page.resetButton);

  page.showSourceCheck =
      new QCheckBox(QStringLiteral("Show source airfoil"),
                    page.workspaceBar);
  page.showSourceCheck->setObjectName(prefix +
                                      QStringLiteral("ShowSourceCheck"));
  page.showSourceCheck->setChecked(true);
  page.showSourceCheck->setToolTip(
      QStringLiteral("Show the unchanged source contour behind the "
                     "working airfoil."));
  barLayout->addWidget(page.showSourceCheck);

  page.scaleModeCombo = new QComboBox(page.workspaceBar);
  page.scaleModeCombo->setObjectName(prefix +
                                     QStringLiteral("ScaleModeCombo"));
  page.scaleModeCombo->addItem(QStringLiteral("Proportional"));
  page.scaleModeCombo->addItem(QStringLiteral("Maximum Y scale"));
  page.scaleModeCombo->setCurrentIndex(0);
  page.scaleModeCombo->setMinimumWidth(120);
  page.scaleModeCombo->setMaximumWidth(150);
  page.scaleModeCombo->setMaximumHeight(22);
  page.scaleModeCombo->setToolTip(
      QStringLiteral("Y-axis view: keep X and Y proportional, or maximize "
                     "the Y range for detail."));
  barLayout->addWidget(page.scaleModeCombo);

  pageLayout->addWidget(page.workspaceBar);

  page.resultSplitter = new QSplitter(Qt::Horizontal, page.page);
  page.resultSplitter->setObjectName(prefix +
                                     QStringLiteral("ResultSplitter"));
  page.resultSplitter->setChildrenCollapsible(false);

  page.geometryView = new GeometryDesignPlotView(page.resultSplitter);
  page.geometryView->setObjectName(prefix + QStringLiteral("GeometryView"));
  QHBoxLayout* geometryHeader = nullptr;
  QWidget* geometryPanel = makePanel(
      prefix + QStringLiteral("GeometryPanel"), QStringLiteral("Geometry"),
      page.geometryView, page.resultSplitter, &geometryHeader);
  page.geometryHint =
      new QLabel(QStringLiteral("No inverse result"), geometryPanel);
  page.geometryHint->setObjectName(prefix + QStringLiteral("GeometryHint"));
  page.geometryHint->setStyleSheet(
      QStringLiteral("color: #666666; border: 0;"));
  QFont hintFont = page.geometryHint->font();
  hintFont.setItalic(true);
  page.geometryHint->setFont(hintFont);
  page.geometryHint->setVisible(false);
  geometryHeader->addWidget(page.geometryHint);
  page.resultSplitter->addWidget(geometryPanel);

  page.distributionsSplitter =
      new QSplitter(Qt::Vertical, page.resultSplitter);
  page.distributionsSplitter->setObjectName(
      prefix + QStringLiteral("DistributionsSplitter"));
  page.distributionsSplitter->setChildrenCollapsible(false);

  page.distributionView = new InversePlotView(
      InversePlotView::Kind::distribution, page.distributionsSplitter);
  page.distributionView->setObjectName(prefix +
                                       QStringLiteral("DistributionView"));
  QHBoxLayout* distributionHeader = nullptr;
  QWidget* distributionPanel = makePanel(
      prefix + QStringLiteral("DistributionPanel"), distributionTitle,
      page.distributionView, page.distributionsSplitter,
      &distributionHeader);
  auto* legend = new QLabel(
      QStringLiteral(
          "<span style='color:#204e79'>\u25a0</span> Current"
          "&nbsp;&nbsp;&nbsp;"
          "<span style='color:#d55e00'>\u25a0</span> Target"),
      distributionPanel);
  legend->setObjectName(prefix + QStringLiteral("DistributionLegend"));
  legend->setTextFormat(Qt::RichText);
  legend->setStyleSheet(QStringLiteral("color: #4b4b4b; border: 0;"));
  distributionHeader->addWidget(legend);

  page.differenceView = new InversePlotView(
      InversePlotView::Kind::difference, page.distributionsSplitter);
  page.differenceView->setObjectName(prefix +
                                     QStringLiteral("DifferenceView"));
  QWidget* differencePanel = makePanel(
      prefix + QStringLiteral("DifferencePanel"),
      QStringLiteral("Difference (Target - Current)"),
      page.differenceView, page.distributionsSplitter);

  page.distributionsSplitter->addWidget(distributionPanel);
  page.distributionsSplitter->addWidget(differencePanel);
  page.distributionsSplitter->setStretchFactor(0, 3);
  page.distributionsSplitter->setStretchFactor(1, 2);
  page.distributionsSplitter->setSizes({260, 180});

  page.resultSplitter->addWidget(page.distributionsSplitter);
  page.resultSplitter->setStretchFactor(0, 55);
  page.resultSplitter->setStretchFactor(1, 45);
  page.resultSplitter->setSizes({550, 450});

  pageLayout->addWidget(page.resultSplitter, 1);

  page.axisLink = std::make_unique<InversePlotAxisLink>(
      page.distributionView, page.differenceView);

  page.geometryView->setScaleMode(
      GeometryDesignPlotView::ScaleMode::proportional);
  QObject::connect(
      page.scaleModeCombo,
      QOverload<int>::of(&QComboBox::currentIndexChanged), owner_,
      [view = page.geometryView](int index) {
        view->setScaleMode(
            index == 0
                ? GeometryDesignPlotView::ScaleMode::proportional
                : GeometryDesignPlotView::ScaleMode::maximizeY);
      });

  QObject::connect(page.showSourceCheck, &QCheckBox::toggled, owner_,
                   [this](bool checked) {
                     owner_->setShowSourceAirfoil(checked);
                   });
  QObject::connect(page.resetButton, &QPushButton::clicked, owner_,
                   [this, mode]() { (void)resetMode(mode); });
}

void XFoilInverseDesignWidget::Impl::commit(
    FullInverseDesignWorkspace full,
    MixedInverseDesignWorkspace mixed) {
  full_ = std::move(full);
  mixed_ = std::move(mixed);
  mode_ = InverseDesignMode::fullInverse;
  showSource_ = true;

  {
    QSignalBlocker blocker(modeTabs_);
    modeTabs_->setCurrentIndex(0);
  }
  for (ModePage* page : {&fullPage_, &mixedPage_}) {
    QSignalBlocker blocker(page->showSourceCheck);
    page->showSourceCheck->setChecked(true);
    page->geometryView->setShowSourceAirfoil(true);
  }

  refreshAll(true);
}

void XFoilInverseDesignWidget::Impl::refreshAll(bool fit) {
  if (full_.has_value()) {
    refreshFull(fit);
  }
  if (mixed_.has_value()) {
    refreshMixed(fit);
  }
}

void XFoilInverseDesignWidget::Impl::refreshFull(bool fit) {
  if (!full_.has_value()) {
    return;
  }
  const FullInverseDesignWorkspace& workspace = *full_;
  const std::optional<FullInverseDesignResult> result = workspace.result();
  fullPage_.geometryHint->setVisible(!result.has_value());
  const geometry::AirfoilGeometry working =
      result.has_value() ? result->geometry : geometry::AirfoilGeometry{};
  fullPage_.geometryView->setGeometryData(workspace.sourceGeometry(),
                                          working, std::nullopt, fit);
  fullPage_.geometryView->setShowSourceAirfoil(showSource_);

  InverseDistributionSnapshot snapshot;
  snapshot.target = workspace.designDefinition().designDistribution;
  snapshot.current = workspace.currentDistribution();
  fullPage_.distributionView->setSnapshot(snapshot, false,
                                          InverseTargetSegment{}, fit);
  fullPage_.differenceView->setSnapshot(snapshot, false,
                                        InverseTargetSegment{}, fit);

  fullPage_.airfoilLabel->setText(
      geometryName(workspace.sourceGeometry()));
  fullPage_.pointsLabel->setText(
      QString::number(workspace.sourceGeometry().pointCount()));
  fullPage_.stateLabel->setText(fullStateText(workspace));
  fullPage_.resetButton->setEnabled(workspace.isDirty());
}

void XFoilInverseDesignWidget::Impl::refreshMixed(bool fit) {
  if (!mixed_.has_value()) {
    return;
  }
  const MixedInverseDesignWorkspace& workspace = *mixed_;
  mixedPage_.geometryHint->setVisible(false);
  mixedPage_.geometryView->setGeometryData(
      workspace.sourceGeometry(), workspace.workingGeometry(),
      std::nullopt, fit);
  mixedPage_.geometryView->setShowSourceAirfoil(showSource_);

  InverseDistributionSnapshot snapshot;
  snapshot.target = workspace.targetDistribution();
  snapshot.current = workspace.currentDistribution();
  const std::optional<InverseTargetSegment> segment =
      workspace.targetSegment();
  mixedPage_.distributionView->setSnapshot(
      snapshot, segment.has_value(),
      segment.value_or(InverseTargetSegment{}), fit);
  mixedPage_.differenceView->setSnapshot(
      snapshot, segment.has_value(),
      segment.value_or(InverseTargetSegment{}), fit);

  mixedPage_.airfoilLabel->setText(
      geometryName(workspace.sourceGeometry()));
  mixedPage_.pointsLabel->setText(
      QString::number(workspace.sourceGeometry().pointCount()));
  mixedPage_.stateLabel->setText(mixedStateText(workspace));
  mixedPage_.resetButton->setEnabled(workspace.isDirty());
}

Result<void> XFoilInverseDesignWidget::Impl::resetMode(
    InverseDesignMode mode) {
  if (mode == InverseDesignMode::fullInverse) {
    if (!full_.has_value()) {
      return Result<void>::ok();
    }
    const Result<void> result = full_->resetToSource();
    if (result.isErr()) {
      return result;
    }
    refreshFull(true);
    return Result<void>::ok();
  }

  if (!mixed_.has_value()) {
    return Result<void>::ok();
  }
  const Result<void> result = mixed_->resetToSource();
  if (result.isErr()) {
    return result;
  }
  refreshMixed(true);
  return Result<void>::ok();
}

XFoilInverseDesignWidget::XFoilInverseDesignWidget(QWidget* parent)
    : QWidget(parent), impl_(std::make_unique<Impl>(this)) {
  setObjectName(QStringLiteral("inverseDesignWidget"));
  setMinimumSize(640, 420);
  impl_->build();
}

XFoilInverseDesignWidget::~XFoilInverseDesignWidget() = default;

Result<void> XFoilInverseDesignWidget::applySetup(
    InverseDesignWorkflowSetup setup) {
  FullInverseDesignWorkspace full;
  const Result<void> fullResult =
      full.adopt(FullInverseDesignSetup{setup.geometry, setup.paneling});
  if (fullResult.isErr()) {
    return fullResult;
  }

  MixedInverseDesignWorkspace mixed;
  const Result<void> mixedResult = mixed.adopt(MixedInverseDesignSetup{
      setup.geometry, setup.paneling, setup.mixedInverseAlphaDegrees});
  if (mixedResult.isErr()) {
    return mixedResult;
  }

  impl_->commit(std::move(full), std::move(mixed));
  return Result<void>::ok();
}

bool XFoilInverseDesignWidget::hasGeometry() const noexcept {
  return impl_->full_.has_value() && impl_->mixed_.has_value();
}

InverseDesignMode XFoilInverseDesignWidget::currentMode() const noexcept {
  return impl_->mode_;
}

void XFoilInverseDesignWidget::setCurrentMode(InverseDesignMode mode) {
  const int index = mode == InverseDesignMode::mixedInverse ? 1 : 0;
  if (impl_->modeTabs_->currentIndex() != index) {
    impl_->modeTabs_->setCurrentIndex(index);
  }
  impl_->mode_ = mode;
}

bool XFoilInverseDesignWidget::fullInverseDirty() const noexcept {
  return impl_->full_.has_value() && impl_->full_->isDirty();
}

bool XFoilInverseDesignWidget::mixedInverseDirty() const noexcept {
  return impl_->mixed_.has_value() && impl_->mixed_->isDirty();
}

bool XFoilInverseDesignWidget::isDirty() const noexcept {
  if (impl_->mode_ == InverseDesignMode::fullInverse) {
    return fullInverseDirty();
  }
  return mixedInverseDirty();
}

std::optional<geometry::AirfoilGeometry>
XFoilInverseDesignWidget::activeOutputGeometry() const {
  if (impl_->mode_ == InverseDesignMode::fullInverse) {
    if (!impl_->full_.has_value()) {
      return std::nullopt;
    }
    const std::optional<FullInverseDesignResult> result =
        impl_->full_->result();
    if (result.has_value()) {
      return result->geometry;
    }
    return impl_->full_->sourceGeometry();
  }
  if (!impl_->mixed_.has_value()) {
    return std::nullopt;
  }
  return impl_->mixed_->workingGeometry();
}

Result<void> XFoilInverseDesignWidget::resetActiveModeToSource() {
  return impl_->resetMode(impl_->mode_);
}

void XFoilInverseDesignWidget::setShowSourceAirfoil(bool visible) {
  impl_->showSource_ = visible;
  QSignalBlocker fullBlocker(impl_->fullPage_.showSourceCheck);
  QSignalBlocker mixedBlocker(impl_->mixedPage_.showSourceCheck);
  impl_->fullPage_.showSourceCheck->setChecked(visible);
  impl_->mixedPage_.showSourceCheck->setChecked(visible);
  impl_->fullPage_.geometryView->setShowSourceAirfoil(visible);
  impl_->mixedPage_.geometryView->setShowSourceAirfoil(visible);
}

bool XFoilInverseDesignWidget::showSourceAirfoil() const {
  return impl_->showSource_;
}

void XFoilInverseDesignWidget::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  if (!impl_->firstShow_) {
    return;
  }
  impl_->firstShow_ = false;
  impl_->fullPage_.resultSplitter->setSizes({550, 450});
  impl_->mixedPage_.resultSplitter->setSizes({550, 450});
  impl_->fullPage_.distributionsSplitter->setSizes({260, 180});
  impl_->mixedPage_.distributionsSplitter->setSizes({260, 180});
  impl_->refreshAll(true);
}

}  // namespace xfoil::gui

// End: src/gui/XFoilInverseDesignWidget.cpp
