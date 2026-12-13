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

// File: src/gui/CamberValuesDialog.cpp
// Read-only value viewer with locale formatting and a clear draft/workspace
// mode label.

#include "CamberValuesDialog.h"

#include <cstddef>
#include <utility>

#include <QAbstractItemView>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QStringList>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

namespace xfoil::gui {
namespace {

QString valueText(double value) {
  return QLocale().toString(value, 'g', 12);
}

QTableWidgetItem* readOnlyItem(const QString& text) {
  auto* item = new QTableWidgetItem(text);
  item->setFlags(item->flags() & ~Qt::ItemIsEditable);
  return item;
}

}  // namespace

CamberValuesDialog::CamberValuesDialog(Kind kind, QWidget* parent)
    : QDialog(parent), kind_(kind) {
  const bool camber = kind_ == Kind::addedCamber;
  setObjectName(camber ? QStringLiteral("camberValuesDialog")
                       : QStringLiteral("loadingValuesDialog"));
  setWindowTitle(camber ? QStringLiteral("Added Camber Values")
                        : QStringLiteral("Loading Values"));
  setModal(false);
  setMinimumSize(420, 320);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(8, 8, 8, 8);
  layout->setSpacing(6);

  statusLabel_ = new QLabel(this);
  statusLabel_->setObjectName(camber
                                  ? QStringLiteral("camberValuesStatusLabel")
                                  : QStringLiteral("loadingValuesStatusLabel"));
  statusLabel_->setWordWrap(true);
  statusLabel_->setStyleSheet(QStringLiteral("color: #4b4b4b;"));
  layout->addWidget(statusLabel_);

  table_ = new QTableWidget(0, 2, this);
  table_->setObjectName(camber ? QStringLiteral("camberValuesTable")
                               : QStringLiteral("loadingValuesTable"));
  table_->setHorizontalHeaderLabels(
      camber ? QStringList{QStringLiteral("x/c"),
                           QStringLiteral("Added camber y/c")}
             : QStringList{QStringLiteral("x/c"),
                           QStringLiteral("\u0394Cp")});
  table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
  table_->verticalHeader()->setVisible(false);
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setSelectionMode(QAbstractItemView::SingleSelection);
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table_->setFocusPolicy(Qt::NoFocus);
  layout->addWidget(table_, 1);

  summaryLabel_ = new QLabel(this);
  summaryLabel_->setObjectName(camber
                                   ? QStringLiteral("camberValuesSummaryLabel")
                                   : QStringLiteral("loadingValuesSummaryLabel"));
  summaryLabel_->setWordWrap(true);
  summaryLabel_->setStyleSheet(QStringLiteral("color: #4b4b4b;"));
  summaryLabel_->setVisible(false);
  layout->addWidget(summaryLabel_);

  auto* buttons = new QHBoxLayout();
  buttons->setContentsMargins(0, 0, 0, 0);
  buttons->addStretch(1);
  auto* closeButton = new QPushButton(QStringLiteral("Close"), this);
  closeButton->setObjectName(camber ? QStringLiteral("camberValuesCloseButton")
                                    : QStringLiteral("loadingValuesCloseButton"));
  closeButton->setAutoDefault(false);
  buttons->addWidget(closeButton);
  layout->addLayout(buttons);

  QObject::connect(closeButton, &QPushButton::clicked, this,
                   [this]() { accept(); });

  setEmptyState();
}

CamberValuesDialog::~CamberValuesDialog() = default;

void CamberValuesDialog::setAddedCamberValues(
    const std::vector<AddedCamberPoint>& points, bool draft) {
  if (kind_ != Kind::addedCamber) {
    return;
  }
  if (points.empty()) {
    setEmptyState();
    return;
  }
  table_->setRowCount(static_cast<int>(points.size()));
  for (int row = 0; row < table_->rowCount(); ++row) {
    const AddedCamberPoint& point = points[static_cast<std::size_t>(row)];
    table_->setItem(row, 0, readOnlyItem(valueText(point.x)));
    table_->setItem(row, 1, readOnlyItem(valueText(point.y)));
  }
  summaryLabel_->clear();
  summaryLabel_->setVisible(false);
  setStatus(draft);
}

void CamberValuesDialog::setLoadingValues(
    const std::vector<AddedLoadingPoint>& points,
    const std::optional<AddedLoadingSummary>& summary, bool draft) {
  if (kind_ != Kind::addedLoading) {
    return;
  }
  if (points.empty()) {
    setEmptyState();
    return;
  }
  table_->setRowCount(static_cast<int>(points.size()));
  for (int row = 0; row < table_->rowCount(); ++row) {
    const AddedLoadingPoint& point = points[static_cast<std::size_t>(row)];
    table_->setItem(row, 0, readOnlyItem(valueText(point.x)));
    table_->setItem(row, 1, readOnlyItem(valueText(point.deltaCp)));
  }
  applySummary(summary);
  setStatus(draft);
}

void CamberValuesDialog::setStatus(bool draft) {
  statusLabel_->setText(draft
                            ? QStringLiteral("Draft values \u2014 not yet applied")
                            : QStringLiteral("Current workspace values"));
}

void CamberValuesDialog::setEmptyState() {
  table_->setRowCount(0);
  summaryLabel_->clear();
  summaryLabel_->setVisible(false);
  statusLabel_->setText(QStringLiteral("No values available"));
}

void CamberValuesDialog::applySummary(
    const std::optional<AddedLoadingSummary>& summary) {
  if (!summary.has_value()) {
    summaryLabel_->clear();
    summaryLabel_->setVisible(false);
    return;
  }
  summaryLabel_->setText(
      QStringLiteral("\u0394CL = %1   \u0394CM = %2")
          .arg(valueText(summary->deltaLiftCoefficient),
               valueText(summary->deltaMomentCoefficient)));
  summaryLabel_->setVisible(true);
}

}  // namespace xfoil::gui

// End: src/gui/CamberValuesDialog.cpp
