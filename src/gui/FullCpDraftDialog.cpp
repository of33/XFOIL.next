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

// File: src/gui/FullCpDraftDialog.cpp
// Numeric table alternative for the Full-profile Cp draft. The dialog owns a
// transient table copy, validates on Apply with the same FullCpDraft spacing
// contract, and returns only user nodes.

#include "FullCpDraftDialog.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

namespace xfoil::gui {
namespace {

constexpr int kRowKindRole = Qt::UserRole + 1;
constexpr int kXColumn = 0;
constexpr int kDeltaColumn = 1;
constexpr int kTypeColumn = 2;

enum class RowKind { fixed, stagnation, user };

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

FullCpDraftDialog::FullCpDraftDialog(const FullCpDraft& draft,
                                     QWidget* parent)
    : QDialog(parent), draft_(draft) {
  setObjectName(QStringLiteral("fullCpDraftDialog"));
  setWindowTitle(QStringLiteral("Edit Full Cp control points"));
  setModal(true);
  resize(620, 520);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(8, 8, 8, 8);
  layout->setSpacing(6);

  auto* hint = new QLabel(
      QStringLiteral(
          "Fixed LE/TE/stagnation anchors are read-only. User rows must "
          "keep the canonical x/c minimum spacing."),
      this);
  hint->setWordWrap(true);
  hint->setStyleSheet(QStringLiteral("color: #4b4b4b;"));
  layout->addWidget(hint);

  auto* tabs = new QTabWidget(this);
  tabs->setObjectName(QStringLiteral("fullCpDraftTabs"));
  upperTable_ = new QTableWidget(0, 3, tabs);
  upperTable_->setObjectName(QStringLiteral("fullCpDraftUpperTable"));
  lowerTable_ = new QTableWidget(0, 3, tabs);
  lowerTable_->setObjectName(QStringLiteral("fullCpDraftLowerTable"));
  for (QTableWidget* table : {upperTable_, lowerTable_}) {
    table->setHorizontalHeaderLabels(
        {QStringLiteral("x/c"), QStringLiteral("ΔCp"),
         QStringLiteral("Type")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
  }
  buildTable(upperTable_, InverseCpSide::upper, draft_.anchors(),
             draft_.userNodes(InverseCpSide::upper));
  buildTable(lowerTable_, InverseCpSide::lower, draft_.anchors(),
             draft_.userNodes(InverseCpSide::lower));
  tabs->addTab(upperTable_, QStringLiteral("Upper"));
  tabs->addTab(lowerTable_, QStringLiteral("Lower"));
  layout->addWidget(tabs, 1);

  auto* buttons = new QHBoxLayout();
  addButton_ = new QPushButton(QStringLiteral("Add row"), this);
  addButton_->setObjectName(QStringLiteral("fullCpDraftAddButton"));
  deleteButton_ = new QPushButton(QStringLiteral("Delete selected"), this);
  deleteButton_->setObjectName(QStringLiteral("fullCpDraftDeleteButton"));
  sortButton_ = new QPushButton(QStringLiteral("Sort rows"), this);
  sortButton_->setObjectName(QStringLiteral("fullCpDraftSortButton"));
  buttons->addWidget(addButton_);
  buttons->addWidget(deleteButton_);
  buttons->addWidget(sortButton_);
  buttons->addStretch(1);
  applyButton_ = new QPushButton(QStringLiteral("Apply to draft"), this);
  applyButton_->setObjectName(QStringLiteral("fullCpDraftApplyButton"));
  cancelButton_ = new QPushButton(QStringLiteral("Cancel"), this);
  cancelButton_->setObjectName(QStringLiteral("fullCpDraftCancelButton"));
  buttons->addWidget(applyButton_);
  buttons->addWidget(cancelButton_);
  layout->addLayout(buttons);

  errorLabel_ = new QLabel(this);
  errorLabel_->setObjectName(QStringLiteral("fullCpDraftErrorLabel"));
  errorLabel_->setStyleSheet(QStringLiteral("color: #b00020;"));
  errorLabel_->setWordWrap(true);
  layout->addWidget(errorLabel_);

  const auto tableForTab = [tabs, this]() {
    return tabs->currentIndex() == 0 ? upperTable_ : lowerTable_;
  };
  const auto sideForTab = [tabs]() {
    return tabs->currentIndex() == 0 ? InverseCpSide::upper
                                     : InverseCpSide::lower;
  };
  QObject::connect(addButton_, &QPushButton::clicked, this,
                   [this, tableForTab, sideForTab]() {
                     activeTable_ = tableForTab();
                     addRow(activeTable_, sideForTab());
                   });
  QObject::connect(deleteButton_, &QPushButton::clicked, this,
                   [this, tableForTab]() {
                     activeTable_ = tableForTab();
                     deleteSelected(activeTable_);
                   });
  QObject::connect(sortButton_, &QPushButton::clicked, this,
                   [this, tableForTab]() {
                     activeTable_ = tableForTab();
                     sortRows(activeTable_);
                   });
  QObject::connect(applyButton_, &QPushButton::clicked, this,
                   [this]() { apply(); });
  QObject::connect(cancelButton_, &QPushButton::clicked, this,
                   [this]() { reject(); });
}

FullCpDraftDialog::~FullCpDraftDialog() = default;

void FullCpDraftDialog::buildTable(
    QTableWidget* table, InverseCpSide side,
    const std::vector<FullCpDraftAnchor>& anchors,
    const std::vector<FullCpDraftNode>& nodes) {
  std::vector<std::pair<double, int>> rows;
  rows.reserve(anchors.size() + nodes.size());
  for (const FullCpDraftAnchor& anchor : anchors) {
    if (anchor.side != side) {
      continue;
    }
    rows.push_back({anchor.xOverChord, 0});
  }
  for (const FullCpDraftNode& node : nodes) {
    rows.push_back({node.xOverChord, 1});
  }
  std::sort(rows.begin(), rows.end(),
            [](const std::pair<double, int>& first,
               const std::pair<double, int>& second) {
              return first.first < second.first;
            });
  table->setRowCount(static_cast<int>(rows.size()));
  for (int row = 0; row < table->rowCount(); ++row) {
    const double x = rows[static_cast<std::size_t>(row)].first;
    const bool isAnchor =
        (rows[static_cast<std::size_t>(row)].second == 0);
    if (isAnchor) {
      FullCpDraftAnchor anchor{side, x, FullCpAnchorKind::leadingEdge};
      for (const FullCpDraftAnchor& candidate : anchors) {
        if (candidate.side == side && candidate.xOverChord == x) {
          anchor = candidate;
          break;
        }
      }
      auto* xItem = new QTableWidgetItem(numberText(x));
      auto* deltaItem = new QTableWidgetItem(QStringLiteral("0"));
      auto* typeItem = new QTableWidgetItem();
      const RowKind kind = anchor.kind == FullCpAnchorKind::stagnation
                               ? RowKind::stagnation
                               : RowKind::fixed;
      const QString typeText =
          kind == RowKind::stagnation ? QStringLiteral("Stagnation")
                                      : QStringLiteral("Fixed");
      makeReadOnly(xItem, kind);
      makeReadOnly(deltaItem, kind);
      makeReadOnly(typeItem, kind);
      typeItem->setText(typeText);
      table->setItem(row, kXColumn, xItem);
      table->setItem(row, kDeltaColumn, deltaItem);
      table->setItem(row, kTypeColumn, typeItem);
    } else {
      double delta = 0.0;
      for (const FullCpDraftNode& node : nodes) {
        if (node.xOverChord == x) {
          delta = node.deltaCp;
          break;
        }
      }
      auto* xItem = new QTableWidgetItem(numberText(x));
      auto* deltaItem = new QTableWidgetItem(numberText(delta));
      auto* typeItem = new QTableWidgetItem(QStringLiteral("User"));
      xItem->setData(kRowKindRole, static_cast<int>(RowKind::user));
      deltaItem->setData(kRowKindRole, static_cast<int>(RowKind::user));
      typeItem->setData(kRowKindRole, static_cast<int>(RowKind::user));
      typeItem->setFlags(Qt::ItemIsEnabled);
      table->setItem(row, kXColumn, xItem);
      table->setItem(row, kDeltaColumn, deltaItem);
      table->setItem(row, kTypeColumn, typeItem);
    }
  }
}

void FullCpDraftDialog::addRow(QTableWidget* table, InverseCpSide side) {
  if (table == nullptr) {
    return;
  }
  errorLabel_->clear();
  std::vector<double> xs;
  xs.reserve(static_cast<std::size_t>(table->rowCount()));
  for (int row = 0; row < table->rowCount(); ++row) {
    double x = 0.0;
    if (parseNumber(table->item(row, kXColumn)->text(), x)) {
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
  (void)side;
  auto* xItem = new QTableWidgetItem(numberText(candidate));
  auto* deltaItem = new QTableWidgetItem(QStringLiteral("0"));
  auto* typeItem = new QTableWidgetItem(QStringLiteral("User"));
  xItem->setData(kRowKindRole, static_cast<int>(RowKind::user));
  deltaItem->setData(kRowKindRole, static_cast<int>(RowKind::user));
  typeItem->setData(kRowKindRole, static_cast<int>(RowKind::user));
  typeItem->setFlags(Qt::ItemIsEnabled);
  int insertAt = table->rowCount();
  for (int row = 0; row < table->rowCount(); ++row) {
    double x = 0.0;
    if (parseNumber(table->item(row, kXColumn)->text(), x) &&
        x > candidate) {
      insertAt = row;
      break;
    }
  }
  table->insertRow(insertAt);
  table->setItem(insertAt, kXColumn, xItem);
  table->setItem(insertAt, kDeltaColumn, deltaItem);
  table->setItem(insertAt, kTypeColumn, typeItem);
  table->selectRow(insertAt);
}

void FullCpDraftDialog::deleteSelected(QTableWidget* table) {
  if (table == nullptr) {
    return;
  }
  const int row = table->currentRow();
  if (row < 0) {
    errorLabel_->setText(QStringLiteral("Select a row to delete."));
    return;
  }
  if (kindOf(table->item(row, kTypeColumn)) != RowKind::user) {
    errorLabel_->setText(
        QStringLiteral("Fixed and stagnation anchors cannot be deleted."));
    return;
  }
  table->removeRow(row);
  errorLabel_->clear();
}

void FullCpDraftDialog::sortRows(QTableWidget* table) {
  if (table == nullptr) {
    return;
  }
  struct Row {
    double x;
    double delta;
    RowKind kind;
    QString type;
  };
  std::vector<Row> rows;
  rows.reserve(static_cast<std::size_t>(table->rowCount()));
  for (int row = 0; row < table->rowCount(); ++row) {
    double x = 0.0;
    double delta = 0.0;
    const bool parsed =
        parseNumber(table->item(row, kXColumn)->text(), x) &&
        parseNumber(table->item(row, kDeltaColumn)->text(), delta);
    const RowKind kind = kindOf(table->item(row, kTypeColumn));
    rows.push_back(Row{x, parsed ? delta : 0.0, kind,
                       table->item(row, kTypeColumn)->text()});
  }
  std::stable_sort(rows.begin(), rows.end(),
                   [](const Row& first, const Row& second) {
                     return first.x < second.x;
                   });
  table->setRowCount(static_cast<int>(rows.size()));
  for (int row = 0; row < table->rowCount(); ++row) {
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
    table->setItem(row, kXColumn, xItem);
    table->setItem(row, kDeltaColumn, deltaItem);
    table->setItem(row, kTypeColumn, typeItem);
  }
  errorLabel_->clear();
}

void FullCpDraftDialog::apply() {
  errorLabel_->clear();
  const auto collect = [this](QTableWidget* table,
                              std::vector<FullCpDraftNode>& nodes) {
    double previous = -1.0;
    for (int row = 0; row < table->rowCount(); ++row) {
      double x = 0.0;
      double delta = 0.0;
      if (!parseNumber(table->item(row, kXColumn)->text(), x)) {
        errorLabel_->setText(
            QStringLiteral("A control-point x/c is not a finite number."));
        return false;
      }
      if (x < previous) {
        errorLabel_->setText(
            QStringLiteral("Sort rows before applying."));
        return false;
      }
      previous = x;
      if (kindOf(table->item(row, kTypeColumn)) != RowKind::user) {
        continue;
      }
      if (!parseNumber(table->item(row, kDeltaColumn)->text(), delta)) {
        errorLabel_->setText(
            QStringLiteral("A control-point ΔCp is not a finite number."));
        return false;
      }
      nodes.push_back(FullCpDraftNode{x, delta});
    }
    return true;
  };
  std::vector<FullCpDraftNode> upper;
  std::vector<FullCpDraftNode> lower;
  if (!collect(upperTable_, upper) ||
      !collect(lowerTable_, lower)) {
    return;
  }
  FullCpDraft candidate = draft_;
  std::string error;
  if (!candidate.setUserNodes(upper, lower, error)) {
    errorLabel_->setText(QString::fromStdString(error));
    return;
  }
  upperNodes_ = std::move(upper);
  lowerNodes_ = std::move(lower);
  accept();
}

}  // namespace xfoil::gui

// End: src/gui/FullCpDraftDialog.cpp
