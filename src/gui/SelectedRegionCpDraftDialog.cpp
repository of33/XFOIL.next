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

// File: src/gui/SelectedRegionCpDraftDialog.cpp
// Numeric table alternative for one Selected-region Cp draft. The dialog owns
// a transient table copy, validates on Apply with the same draft spacing
// contract, and returns only user nodes.

#include "SelectedRegionCpDraftDialog.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include <QAbstractItemView>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

namespace xfoil::gui {
namespace {

constexpr int kRowKindRole = Qt::UserRole + 1;
constexpr int kXColumn = 0;
constexpr int kDeltaColumn = 1;
constexpr int kTypeColumn = 2;

enum class RowKind { fixed, user };

QString numberText(double value) {
  return QLocale().toString(value, 'g', 12);
}

bool parseNumber(const QString& text, double& value) {
  const QString trimmed = text.trimmed();
  if (trimmed.isEmpty()) {
    return false;
  }
  bool ok = false;
  value = QLocale::system().toDouble(trimmed, &ok);
  if (!ok) {
    value = QLocale::c().toDouble(trimmed, &ok);
  }
  return ok && std::isfinite(value);
}

RowKind kindOf(const QTableWidgetItem* item) {
  if (item == nullptr) {
    return RowKind::user;
  }
  return static_cast<RowKind>(item->data(kRowKindRole).toInt());
}

void makeReadOnly(QTableWidgetItem* item, RowKind kind) {
  item->setFlags(Qt::ItemIsEnabled);
  item->setData(kRowKindRole, static_cast<int>(kind));
}

}  // namespace

SelectedRegionCpDraftDialog::SelectedRegionCpDraftDialog(
    const SelectedRegionCpDraft& draft, QWidget* parent)
    : QDialog(parent), draft_(draft) {
  setObjectName(QStringLiteral("selectedRegionCpDraftDialog"));
  setWindowTitle(QStringLiteral("Edit Selected Cp control points"));
  setModal(true);
  resize(620, 520);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(8, 8, 8, 8);
  layout->setSpacing(6);

  auto* hint = new QLabel(
      QStringLiteral(
          "Fixed region boundaries are read-only. User rows must remain "
          "inside the selected x/c region and keep the canonical minimum "
          "spacing."),
      this);
  hint->setWordWrap(true);
  hint->setStyleSheet(QStringLiteral("color: #4b4b4b;"));
  layout->addWidget(hint);

  table_ = new QTableWidget(0, 3, this);
  table_->setObjectName(QStringLiteral("selectedRegionCpDraftTable"));
  table_->setHorizontalHeaderLabels(
      {QStringLiteral("x/c"), QStringLiteral("ΔCp"),
       QStringLiteral("Type")});
  table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setSelectionMode(QAbstractItemView::SingleSelection);
  buildTable();
  layout->addWidget(table_, 1);

  auto* buttons = new QHBoxLayout();
  addButton_ = new QPushButton(QStringLiteral("Add row"), this);
  addButton_->setObjectName(
      QStringLiteral("selectedRegionCpDraftAddButton"));
  deleteButton_ = new QPushButton(QStringLiteral("Delete selected"), this);
  deleteButton_->setObjectName(
      QStringLiteral("selectedRegionCpDraftDeleteButton"));
  sortButton_ = new QPushButton(QStringLiteral("Sort rows"), this);
  sortButton_->setObjectName(
      QStringLiteral("selectedRegionCpDraftSortButton"));
  buttons->addWidget(addButton_);
  buttons->addWidget(deleteButton_);
  buttons->addWidget(sortButton_);
  buttons->addStretch(1);
  applyButton_ = new QPushButton(QStringLiteral("Apply to draft"), this);
  applyButton_->setObjectName(
      QStringLiteral("selectedRegionCpDraftApplyButton"));
  cancelButton_ = new QPushButton(QStringLiteral("Cancel"), this);
  cancelButton_->setObjectName(
      QStringLiteral("selectedRegionCpDraftCancelButton"));
  buttons->addWidget(applyButton_);
  buttons->addWidget(cancelButton_);
  layout->addLayout(buttons);

  errorLabel_ = new QLabel(this);
  errorLabel_->setObjectName(
      QStringLiteral("selectedRegionCpDraftErrorLabel"));
  errorLabel_->setStyleSheet(QStringLiteral("color: #b00020;"));
  errorLabel_->setWordWrap(true);
  layout->addWidget(errorLabel_);

  QObject::connect(addButton_, &QPushButton::clicked, this,
                   [this]() { addRow(); });
  QObject::connect(deleteButton_, &QPushButton::clicked, this,
                   [this]() { deleteSelected(); });
  QObject::connect(sortButton_, &QPushButton::clicked, this,
                   [this]() { sortRows(); });
  QObject::connect(applyButton_, &QPushButton::clicked, this,
                   [this]() { apply(); });
  QObject::connect(cancelButton_, &QPushButton::clicked, this,
                   [this]() { reject(); });
}

SelectedRegionCpDraftDialog::~SelectedRegionCpDraftDialog() = default;

void SelectedRegionCpDraftDialog::buildTable() {
  std::vector<std::pair<double, int>> rows;
  rows.push_back({draft_.startXOverChord(), 0});
  for (const SelectedRegionCpNode& node : draft_.userNodes()) {
    rows.push_back({node.xOverChord, 1});
  }
  rows.push_back({draft_.endXOverChord(), 0});
  std::sort(rows.begin(), rows.end(),
            [](const std::pair<double, int>& first,
               const std::pair<double, int>& second) {
              return first.first < second.first;
            });
  table_->setRowCount(static_cast<int>(rows.size()));
  for (int row = 0; row < table_->rowCount(); ++row) {
    const double x = rows[static_cast<std::size_t>(row)].first;
    const bool isFixed =
        rows[static_cast<std::size_t>(row)].second == 0;
    auto* xItem = new QTableWidgetItem(numberText(x));
    auto* deltaItem = new QTableWidgetItem(QStringLiteral("0"));
    auto* typeItem = new QTableWidgetItem(
        isFixed ? QStringLiteral("Fixed") : QStringLiteral("User"));
    if (isFixed) {
      makeReadOnly(xItem, RowKind::fixed);
      makeReadOnly(deltaItem, RowKind::fixed);
      makeReadOnly(typeItem, RowKind::fixed);
    } else {
      double delta = 0.0;
      for (const SelectedRegionCpNode& node : draft_.userNodes()) {
        if (node.xOverChord == x) {
          delta = node.deltaCp;
          break;
        }
      }
      deltaItem->setText(numberText(delta));
      xItem->setData(kRowKindRole, static_cast<int>(RowKind::user));
      deltaItem->setData(kRowKindRole, static_cast<int>(RowKind::user));
      typeItem->setData(kRowKindRole, static_cast<int>(RowKind::user));
      typeItem->setFlags(Qt::ItemIsEnabled);
    }
    table_->setItem(row, kXColumn, xItem);
    table_->setItem(row, kDeltaColumn, deltaItem);
    table_->setItem(row, kTypeColumn, typeItem);
  }
}

void SelectedRegionCpDraftDialog::addRow() {
  errorLabel_->clear();
  std::vector<double> xs;
  xs.reserve(static_cast<std::size_t>(table_->rowCount()));
  for (int row = 0; row < table_->rowCount(); ++row) {
    double x = 0.0;
    if (parseNumber(table_->item(row, kXColumn)->text(), x)) {
      xs.push_back(x);
    }
  }
  std::sort(xs.begin(), xs.end());
  double candidate = 0.0;
  bool found = false;
  double bestGap = 0.0;
  for (std::size_t index = 1; index < xs.size(); ++index) {
    const double gap = xs[index] - xs[index - 1];
    if (gap >= 2.0 * inverseCpDraftMinimumSpacing &&
        gap > bestGap) {
      bestGap = gap;
      candidate = 0.5 * (xs[index] + xs[index - 1]);
      found = true;
    }
  }
  if (!found) {
    errorLabel_->setText(
        QStringLiteral("No valid interval for a new control point."));
    return;
  }
  auto* xItem = new QTableWidgetItem(numberText(candidate));
  auto* deltaItem = new QTableWidgetItem(QStringLiteral("0"));
  auto* typeItem = new QTableWidgetItem(QStringLiteral("User"));
  xItem->setData(kRowKindRole, static_cast<int>(RowKind::user));
  deltaItem->setData(kRowKindRole, static_cast<int>(RowKind::user));
  typeItem->setData(kRowKindRole, static_cast<int>(RowKind::user));
  typeItem->setFlags(Qt::ItemIsEnabled);
  int insertAt = table_->rowCount();
  for (int row = 0; row < table_->rowCount(); ++row) {
    double x = 0.0;
    if (parseNumber(table_->item(row, kXColumn)->text(), x) &&
        x > candidate) {
      insertAt = row;
      break;
    }
  }
  table_->insertRow(insertAt);
  table_->setItem(insertAt, kXColumn, xItem);
  table_->setItem(insertAt, kDeltaColumn, deltaItem);
  table_->setItem(insertAt, kTypeColumn, typeItem);
  table_->selectRow(insertAt);
}

void SelectedRegionCpDraftDialog::deleteSelected() {
  const int row = table_->currentRow();
  if (row < 0) {
    errorLabel_->setText(QStringLiteral("Select a row to delete."));
    return;
  }
  if (kindOf(table_->item(row, kTypeColumn)) != RowKind::user) {
    errorLabel_->setText(
        QStringLiteral("Fixed region boundaries cannot be deleted."));
    return;
  }
  table_->removeRow(row);
  errorLabel_->clear();
}

void SelectedRegionCpDraftDialog::sortRows() {
  struct Row {
    double x;
    double delta;
    RowKind kind;
    QString type;
  };
  std::vector<Row> rows;
  rows.reserve(static_cast<std::size_t>(table_->rowCount()));
  for (int row = 0; row < table_->rowCount(); ++row) {
    double x = 0.0;
    double delta = 0.0;
    const bool parsed =
        parseNumber(table_->item(row, kXColumn)->text(), x) &&
        parseNumber(table_->item(row, kDeltaColumn)->text(), delta);
    const RowKind kind = kindOf(table_->item(row, kTypeColumn));
    rows.push_back(Row{x, parsed ? delta : 0.0, kind,
                       table_->item(row, kTypeColumn)->text()});
  }
  std::stable_sort(rows.begin(), rows.end(),
                   [](const Row& first, const Row& second) {
                     return first.x < second.x;
                   });
  table_->setRowCount(static_cast<int>(rows.size()));
  for (int row = 0; row < table_->rowCount(); ++row) {
    const Row& source = rows[static_cast<std::size_t>(row)];
    auto* xItem = new QTableWidgetItem(numberText(source.x));
    auto* deltaItem = new QTableWidgetItem(numberText(source.delta));
    auto* typeItem = new QTableWidgetItem(source.type);
    if (source.kind != RowKind::user) {
      xItem->setFlags(Qt::ItemIsEnabled);
      deltaItem->setFlags(Qt::ItemIsEnabled);
    }
    xItem->setData(kRowKindRole, static_cast<int>(source.kind));
    deltaItem->setData(kRowKindRole, static_cast<int>(source.kind));
    typeItem->setData(kRowKindRole, static_cast<int>(source.kind));
    typeItem->setFlags(Qt::ItemIsEnabled);
    table_->setItem(row, kXColumn, xItem);
    table_->setItem(row, kDeltaColumn, deltaItem);
    table_->setItem(row, kTypeColumn, typeItem);
  }
  errorLabel_->clear();
}

void SelectedRegionCpDraftDialog::apply() {
  errorLabel_->clear();
  double previous = -1.0;
  std::vector<SelectedRegionCpNode> nodes;
  for (int row = 0; row < table_->rowCount(); ++row) {
    double x = 0.0;
    double delta = 0.0;
    if (!parseNumber(table_->item(row, kXColumn)->text(), x)) {
      errorLabel_->setText(
          QStringLiteral("A control-point x/c is not a finite number."));
      return;
    }
    if (x < previous) {
      errorLabel_->setText(QStringLiteral("Sort rows before applying."));
      return;
    }
    previous = x;
    if (kindOf(table_->item(row, kTypeColumn)) != RowKind::user) {
      continue;
    }
    if (!parseNumber(table_->item(row, kDeltaColumn)->text(), delta)) {
      errorLabel_->setText(
          QStringLiteral("A control-point ΔCp is not a finite number."));
      return;
    }
    nodes.push_back(SelectedRegionCpNode{x, delta});
  }
  SelectedRegionCpDraft candidate = draft_;
  std::string error;
  if (!candidate.setUserNodes(nodes, error)) {
    errorLabel_->setText(QString::fromStdString(error));
    return;
  }
  userNodes_ = std::move(nodes);
  accept();
}

}  // namespace xfoil::gui

// End: src/gui/SelectedRegionCpDraftDialog.cpp
