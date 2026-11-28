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
// Embeddable GDES-4 shell: one workspace, compact workspace header and
// source/working geometry plot. No worker, operation UI or analysis session.

#include "xfoil/gui/XFoilGeometryDesignWidget.h"

#include <algorithm>
#include <string>
#include <utility>

#include <QCheckBox>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSplitter>
#include <QString>
#include <QVBoxLayout>

#include "plots/GeometryDesignPlotView.h"

namespace xfoil::gui {
namespace {

QString displayName(const geometry::AirfoilGeometry& geometry) {
  const std::string name{geometry.name()};
  return name.empty() ? QStringLiteral("(unnamed)")
                      : QString::fromStdString(name);
}

}  // namespace

class XFoilGeometryDesignWidget::Impl {
 public:
  explicit Impl(XFoilGeometryDesignWidget* owner) : owner_(owner) {
    buildUi();
    refresh(false);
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
    workspacePanel_->setMinimumHeight(96);
    workspacePanel_->setSizePolicy(QSizePolicy::Preferred,
                                   QSizePolicy::Preferred);

    auto* panelLayout = new QVBoxLayout(workspacePanel_);
    panelLayout->setContentsMargins(6, 4, 6, 4);
    panelLayout->setSpacing(4);

    auto* summaryRow = new QHBoxLayout();
    summaryRow->setContentsMargins(0, 0, 0, 0);
    summaryRow->setSpacing(12);

    const auto addField = [this, summaryRow](const QString& title,
                                             QLabel*& valueLabel) {
      auto* titleLabel = new QLabel(title, workspacePanel_);
      titleLabel->setObjectName(
          QStringLiteral("geometryDesignFieldTitle"));
      summaryRow->addWidget(titleLabel);
      valueLabel = new QLabel(workspacePanel_);
      valueLabel->setMinimumWidth(56);
      summaryRow->addWidget(valueLabel);
    };

    addField(QStringLiteral("Airfoil:"), airfoilNameLabel_);
    airfoilNameLabel_->setObjectName(
        QStringLiteral("airfoilNameLabel"));
    QFont nameFont = airfoilNameLabel_->font();
    nameFont.setBold(true);
    airfoilNameLabel_->setFont(nameFont);

    addField(QStringLiteral("Points:"), pointsValueLabel_);
    pointsValueLabel_->setObjectName(
        QStringLiteral("pointsValueLabel"));
    addField(QStringLiteral("State:"), stateValueLabel_);
    stateValueLabel_->setObjectName(QStringLiteral("stateValueLabel"));

    summaryRow->addStretch(1);
    panelLayout->addLayout(summaryRow);

    auto* actionRow = new QHBoxLayout();
    actionRow->setContentsMargins(0, 0, 0, 0);
    actionRow->setSpacing(12);
    actionRow->addStretch(1);

    resetButton_ = new QPushButton(QStringLiteral("Reset to source"),
                                   workspacePanel_);
    resetButton_->setObjectName(
        QStringLiteral("resetToSourceButton"));
    resetButton_->setToolTip(
        QStringLiteral("Restore the working airfoil from the source."));
    actionRow->addWidget(resetButton_);

    showSourceCheckBox_ =
        new QCheckBox(QStringLiteral("Show source airfoil"),
                      workspacePanel_);
    showSourceCheckBox_->setObjectName(
        QStringLiteral("showSourceAirfoilCheckBox"));
    showSourceCheckBox_->setChecked(true);
    showSourceCheckBox_->setToolTip(
        QStringLiteral("Show the unchanged source contour behind the "
                       "working airfoil."));
    actionRow->addWidget(showSourceCheckBox_);
    panelLayout->addLayout(actionRow);

    plot_ = new GeometryDesignPlotView(mainSplitter_);
    plot_->setObjectName(QStringLiteral("geometryDesignView"));

    mainSplitter_->addWidget(workspacePanel_);
    mainSplitter_->addWidget(plot_);
    mainSplitter_->setStretchFactor(0, 1);
    mainSplitter_->setStretchFactor(1, 2);
    mainSplitter_->setSizes({180, 360});
    outer->addWidget(mainSplitter_);

    QObject::connect(resetButton_, &QPushButton::clicked, owner_,
                     [this]() { (void)resetToSource(); });
    QObject::connect(showSourceCheckBox_, &QCheckBox::toggled, owner_,
                     [this](bool checked) {
                       setShowSourceAirfoil(checked);
                     });

    owner_->setMinimumSize(640, 480);
  }

  void refresh(bool fit) {
    const bool present = workspace_.hasGeometry();
    if (!present) {
      airfoilNameLabel_->setText(QStringLiteral("none"));
      pointsValueLabel_->setText(QStringLiteral("0"));
      stateValueLabel_->setText(QStringLiteral("No airfoil"));
      resetButton_->setEnabled(false);
      showSourceCheckBox_->setEnabled(false);
      plot_->setShowSourceAirfoil(showSourceAirfoil_);
      plot_->clear();
      return;
    }

    const geometry::AirfoilGeometry working = workspace_.workingGeometry();
    airfoilNameLabel_->setText(displayName(working));
    pointsValueLabel_->setText(
        QString::number(static_cast<qulonglong>(working.pointCount())));
    stateValueLabel_->setText(
        workspace_.isDirty() ? QStringLiteral("Modified")
                             : QStringLiteral("Clean"));
    resetButton_->setEnabled(workspace_.isDirty());
    showSourceCheckBox_->setEnabled(true);
    {
      const QSignalBlocker blocker(showSourceCheckBox_);
      showSourceCheckBox_->setChecked(showSourceAirfoil_);
    }
    plot_->setShowSourceAirfoil(showSourceAirfoil_);
    plot_->setGeometryData(workspace_.sourceGeometry(), working,
                           workspace_.flapHinge(), fit);
  }

  Result<void> setGeometry(geometry::AirfoilGeometry geometry) {
    const Result<void> adopted = workspace_.adopt(geometry);
    if (adopted.isErr()) {
      return adopted;
    }
    refresh(true);
    return Result<void>::ok();
  }

  Result<void> setName(std::string_view name) {
    const Result<void> renamed = workspace_.setName(name);
    if (renamed.isErr()) {
      return renamed;
    }
    refresh(false);
    return Result<void>::ok();
  }

  Result<void> resetToSource() {
    const Result<void> reset = workspace_.resetToSource();
    if (reset.isErr()) {
      return reset;
    }
    refresh(true);
    return Result<void>::ok();
  }

  void setShowSourceAirfoil(bool visible) {
    showSourceAirfoil_ = visible;
    if (showSourceCheckBox_->isChecked() != visible) {
      const QSignalBlocker blocker(showSourceCheckBox_);
      showSourceCheckBox_->setChecked(visible);
    }
    plot_->setShowSourceAirfoil(visible);
  }

  [[nodiscard]]
  bool showSourceAirfoil() const {
    return showSourceAirfoil_;
  }

  void showEvent() {
    if (!firstShow_) {
      return;
    }
    firstShow_ = false;
    const int total = std::max(owner_->height(), 300);
    const int upperMinimum = workspacePanel_->minimumSizeHint().height();
    const int upper = std::max(upperMinimum, total / 3);
    const int lower = std::max(1, total - upper);
    mainSplitter_->setSizes({upper, lower});
  }

  GeometryDesignWorkspace workspace_;
  QSplitter* mainSplitter_{};
  QFrame* workspacePanel_{};
  GeometryDesignPlotView* plot_{};
  QLabel* airfoilNameLabel_{};
  QLabel* pointsValueLabel_{};
  QLabel* stateValueLabel_{};
  QPushButton* resetButton_{};
  QCheckBox* showSourceCheckBox_{};
  bool showSourceAirfoil_{true};
  bool firstShow_{true};
  XFoilGeometryDesignWidget* owner_{};
};

XFoilGeometryDesignWidget::XFoilGeometryDesignWidget(QWidget* parent)
    : QWidget(parent), impl_(std::make_unique<Impl>(this)) {}

XFoilGeometryDesignWidget::~XFoilGeometryDesignWidget() = default;

Result<void> XFoilGeometryDesignWidget::setGeometry(
    geometry::AirfoilGeometry geometry) {
  return impl_->setGeometry(std::move(geometry));
}

bool XFoilGeometryDesignWidget::hasGeometry() const noexcept {
  return impl_ != nullptr && impl_->workspace_.hasGeometry();
}

std::optional<geometry::AirfoilGeometry>
XFoilGeometryDesignWidget::geometry() const {
  if (impl_ == nullptr || !impl_->workspace_.hasGeometry()) {
    return std::nullopt;
  }
  return impl_->workspace_.workingGeometry();
}

GeometryDesignOutput XFoilGeometryDesignWidget::output() const {
  return impl_ != nullptr ? impl_->workspace_.output()
                          : GeometryDesignOutput{};
}

bool XFoilGeometryDesignWidget::isDirty() const noexcept {
  return impl_ != nullptr && impl_->workspace_.isDirty();
}

Result<void> XFoilGeometryDesignWidget::setName(std::string_view name) {
  return impl_->setName(name);
}

Result<void> XFoilGeometryDesignWidget::resetToSource() {
  return impl_->resetToSource();
}

void XFoilGeometryDesignWidget::setShowSourceAirfoil(bool visible) {
  impl_->setShowSourceAirfoil(visible);
}

bool XFoilGeometryDesignWidget::showSourceAirfoil() const {
  return impl_->showSourceAirfoil();
}

void XFoilGeometryDesignWidget::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  impl_->showEvent();
}

}  // namespace xfoil::gui

// End: src/gui/XFoilGeometryDesignWidget.cpp
