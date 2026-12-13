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

// File: src/gui/CamberSplineControlPointDialog.cpp
// Numeric table alternative for the graphical Added-Camber draft. The dialog
// owns only this transient table copy; the draft model validates on OK.

#include "CamberSplineControlPointDialog.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include <QAbstractItemView>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include "xfoil/CamberSplineDraft.h"

namespace xfoil::gui {
namespace {

constexpr int kLockedRole = Qt::UserRole + 1;
constexpr int kXColumn = 0;
constexpr int kYColumn = 1;
constexpr int kTypeColumn = 2;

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

bool belowMinimumSpacing(double spacing) {
  constexpr double roundoff =
      64.0 * std::numeric_limits<double>::epsilon();
  return spacing < camberSplineDraftMinimumSpacing - roundoff;
}

bool rowLocked(const QTableWidgetItem* xItem) {
  return xItem != nullptr && xItem->data(kLockedRole).toBool();
}

}  // namespace

CamberSplineControlPointDialog::CamberSplineControlPointDialog(
    const std::vector<AddedCamberPoint>& points,
    const std::vector<bool>& lockedX, QWidget* parent)
    : QDialog(parent) {
  setObjectName(QStringLiteral("camberSplineControlPointDialog"));
  setWindowTitle(QStringLiteral("Added Camber Control Points"));
  setModal(true);
  setMinimumSize(520, 360);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(8, 8, 8, 8);
  layout->setSpacing(6);

  auto* hint = new QLabel(
      QStringLiteral(
          "Absolute Added Camber points. Slope-break x/c values are locked; "
          "normal rows must keep the minimum x/c spacing."),
      this);
  hint->setWordWrap(true);
  hint->setStyleSheet(QStringLiteral("color: #4b4b4b;"));
  layout->addWidget(hint);

  table_ = new QTableWidget(0, 3, this);
  table_->setObjectName(QStringLiteral("camberSplineControlPointTable"));
  table_->setHorizontalHeaderLabels(
      {QStringLiteral("x/c"), QStringLiteral("Added camber y/c"),
       QStringLiteral("Type")});
  table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
  table_->verticalHeader()->setVisible(false);
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setSelectionMode(QAbstractItemView::SingleSelection);
  table_->setEditTriggers(QAbstractItemView::DoubleClicked |
                          QAbstractItemView::SelectedClicked |
                          QAbstractItemView::EditKeyPressed);
  layout->addWidget(table_, 1);

  errorLabel_ = new QLabel(this);
  errorLabel_->setObjectName(
      QStringLiteral("camberSplineControlPointErrorLabel"));
  errorLabel_->setWordWrap(true);
  errorLabel_->setStyleSheet(QStringLiteral("color: #b00020;"));
  layout->addWidget(errorLabel_);

  auto* buttons = new QHBoxLayout();
  buttons->setContentsMargins(0, 0, 0, 0);
  buttons->setSpacing(6);
  addButton_ = new QPushButton(QStringLiteral("Add row"), this);
  addButton_->setObjectName(
      QStringLiteral("camberSplineControlPointAddButton"));
  deleteButton_ = new QPushButton(QStringLiteral("Delete selected"), this);
  deleteButton_->setObjectName(
      QStringLiteral("camberSplineControlPointDeleteButton"));
  sortButton_ = new QPushButton(QStringLiteral("Sort rows"), this);
  sortButton_->setObjectName(
      QStringLiteral("camberSplineControlPointSortButton"));
  applyButton_ = new QPushButton(QStringLiteral("OK"), this);
  applyButton_->setObjectName(
      QStringLiteral("camberSplineControlPointApplyButton"));
  cancelButton_ = new QPushButton(QStringLiteral("Cancel"), this);
  cancelButton_->setObjectName(
      QStringLiteral("camberSplineControlPointCancelButton"));
  buttons->addWidget(addButton_);
  buttons->addWidget(deleteButton_);
  buttons->addWidget(sortButton_);
  buttons->addStretch(1);
  buttons->addWidget(applyButton_);
  buttons->addWidget(cancelButton_);
  layout->addLayout(buttons);

  QObject::connect(addButton_, &QPushButton::clicked, this,
                   [this]() { addRow(); });
  QObject::connect(deleteButton_, &QPushButton::clicked, this,
                   [this]() { deleteSelected(); });
  QObject::connect(sortButton_, &QPushButton::clicked, this,
                   [this]() { sortRows(); });
  QObject::connect(applyButton_, &QPushButton::clicked, this,
                   [this]() { requestApply(); });
  QObject::connect(cancelButton_, &QPushButton::clicked, this,
                   [this]() { reject(); });

  fillTable(points, lockedX);
}

CamberSplineControlPointDialog::~CamberSplineControlPointDialog() = default;

void CamberSplineControlPointDialog::setApplyHandler(ApplyHandler handler) {
  applyHandler_ = std::move(handler);
}

void CamberSplineControlPointDialog::setRow(int row, double x, double y,
                                            bool locked) {
  auto* xItem = new QTableWidgetItem(numberText(x));
  auto* yItem = new QTableWidgetItem(numberText(y));
  auto* typeItem = new QTableWidgetItem(
      locked ? QStringLiteral("Slope break") : QStringLiteral("User"));
  xItem->setData(kLockedRole, locked);
  if (locked) {
    xItem->setFlags(Qt::ItemIsEnabled);
  }
  typeItem->setFlags(Qt::ItemIsEnabled);
  table_->setItem(row, kXColumn, xItem);
  table_->setItem(row, kYColumn, yItem);
  table_->setItem(row, kTypeColumn, typeItem);
}

void CamberSplineControlPointDialog::fillTable(
    const std::vector<AddedCamberPoint>& points,
    const std::vector<bool>& lockedX) {
  table_->setRowCount(static_cast<int>(points.size()));
  for (int row = 0; row < table_->rowCount(); ++row) {
    const std::size_t index = static_cast<std::size_t>(row);
    const bool locked = index < lockedX.size() && lockedX[index];
    setRow(row, points[index].x, points[index].y, locked);
  }
}

void CamberSplineControlPointDialog::addRow() {
  errorLabel_->clear();
  std::vector<double> xs;
  xs.reserve(static_cast<std::size_t>(table_->rowCount()));
  for (int row = 0; row < table_->rowCount(); ++row) {
    double x = 0.0;
    if (!parseNumber(table_->item(row, kXColumn)->text(), x)) {
      errorLabel_->setText(
          QStringLiteral("A control-point x/c is not a finite number."));
      return;
    }
    xs.push_back(x);
  }
  std::sort(xs.begin(), xs.end());
  xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
  double candidate = 0.5;
  bool found = false;
  double bestGap = 0.0;
  for (std::size_t index = 1; index < xs.size(); ++index) {
    const double gap = xs[index] - xs[index - 1];
    const double midpoint = 0.5 * (xs[index] + xs[index - 1]);
    if (gap <= bestGap || belowMinimumSpacing(midpoint - xs[index - 1]) ||
        belowMinimumSpacing(xs[index] - midpoint)) {
      continue;
    }
    bestGap = gap;
    candidate = midpoint;
    found = true;
  }
  if (!found) {
    errorLabel_->setText(
        QStringLiteral("No valid interval for a new control point."));
    return;
  }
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
  setRow(insertAt, candidate, 0.0, false);
  table_->selectRow(insertAt);
  table_->setCurrentCell(insertAt, kXColumn);
}

void CamberSplineControlPointDialog::deleteSelected() {
  errorLabel_->clear();
  const int row = table_->currentRow();
  if (row < 0) {
    errorLabel_->setText(QStringLiteral("Select a row to delete."));
    return;
  }
  if (rowLocked(table_->item(row, kXColumn))) {
    errorLabel_->setText(
        QStringLiteral("Slope-break control points cannot be deleted."));
    return;
  }
  if (table_->rowCount() <= 2) {
    errorLabel_->setText(
        QStringLiteral("At least two control points must remain."));
    return;
  }
  table_->removeRow(row);
}

void CamberSplineControlPointDialog::sortRows() {
  errorLabel_->clear();
  struct Row {
    AddedCamberPoint point;
    bool locked{false};
  };
  std::vector<Row> rows;
  rows.reserve(static_cast<std::size_t>(table_->rowCount()));
  for (int row = 0; row < table_->rowCount(); ++row) {
    double x = 0.0;
    double y = 0.0;
    if (!parseNumber(table_->item(row, kXColumn)->text(), x) ||
        !parseNumber(table_->item(row, kYColumn)->text(), y)) {
      errorLabel_->setText(
          QStringLiteral("Enter a finite number in every cell."));
      return;
    }
    rows.push_back(
        Row{AddedCamberPoint{x, y}, rowLocked(table_->item(row, kXColumn))});
  }
  std::stable_sort(rows.begin(), rows.end(),
                   [](const Row& first, const Row& second) {
                     return first.point.x < second.point.x;
                   });
  std::vector<AddedCamberPoint> points;
  std::vector<bool> locked;
  points.reserve(rows.size());
  locked.reserve(rows.size());
  for (const Row& row : rows) {
    points.push_back(row.point);
    locked.push_back(row.locked);
  }
  fillTable(points, locked);
}

bool CamberSplineControlPointDialog::collect(
    std::vector<AddedCamberPoint>& points, QString& error) const {
  const int rows = table_->rowCount();
  if (rows < 2) {
    error = QStringLiteral("At least two control points are required.");
    return false;
  }
  points.clear();
  points.reserve(static_cast<std::size_t>(rows));
  double previous = -1.0;
  for (int row = 0; row < rows; ++row) {
    double x = 0.0;
    double y = 0.0;
    if (!parseNumber(table_->item(row, kXColumn)->text(), x) ||
        !parseNumber(table_->item(row, kYColumn)->text(), y)) {
      error = QStringLiteral("Enter a finite number in every cell.");
      return false;
    }
    if (x < 0.0 || x > 1.0) {
      error = QStringLiteral("x/c must lie within [0,1].");
      return false;
    }
    if (x < previous) {
      error = QStringLiteral("Sort rows before applying.");
      return false;
    }
    previous = x;
    points.push_back(AddedCamberPoint{x, y});
  }
  return true;
}

void CamberSplineControlPointDialog::requestApply() {
  errorLabel_->clear();
  std::vector<AddedCamberPoint> points;
  QString error;
  if (!collect(points, error)) {
    errorLabel_->setText(error);
    return;
  }
  if (!applyHandler_) {
    errorLabel_->setText(QStringLiteral("The draft editor is unavailable."));
    return;
  }
  if (!applyHandler_(points, error)) {
    errorLabel_->setText(error);
    return;
  }
  accept();
}

bool CamberSplineControlPointDialog::parseCell(const QString& text,
                                               double& value) {
  return parseNumber(text, value);
}

QString CamberSplineControlPointDialog::formatCell(double value) {
  return numberText(value);
}

}  // namespace xfoil::gui

// End: src/gui/CamberSplineControlPointDialog.cpp
