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
// Numeric table alternative for the graphical Added-Camber and Added-Loading
// drafts. The dialog owns only this transient table copy; the draft model
// validates on OK.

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
constexpr int kEndpointRole = Qt::UserRole + 2;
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

bool rowEndpoint(const QTableWidgetItem* xItem) {
  return xItem != nullptr && xItem->data(kEndpointRole).toBool();
}

bool isEndpointX(double x) {
  return x == 0.0 || x == 1.0;
}

}  // namespace

CamberSplineControlPointDialog::CamberSplineControlPointDialog(
    const std::vector<AddedCamberPoint>& points,
    const std::vector<bool>& lockedX, QWidget* parent, bool seedless)
    : QDialog(parent), kind_(Kind::addedCamber), seedless_(seedless) {
  std::vector<Row> rows;
  rows.reserve(points.size());
  for (std::size_t index = 0; index < points.size(); ++index) {
    rows.push_back(Row{points[index].x, points[index].y,
                       index < lockedX.size() && lockedX[index], false});
  }
  buildUi(rows);
}

CamberSplineControlPointDialog::CamberSplineControlPointDialog(
    const std::vector<AddedLoadingPoint>& points,
    const std::vector<bool>& lockedX, Kind kind, QWidget* parent,
    bool seedless)
    : QDialog(parent), kind_(kind), seedless_(seedless) {
  std::vector<Row> rows;
  rows.reserve(points.size());
  for (std::size_t index = 0; index < points.size(); ++index) {
    const double x = points[index].x;
    rows.push_back(Row{x, points[index].deltaCp,
                       index < lockedX.size() && lockedX[index],
                       isEndpointX(x)});
  }
  buildUi(rows);
}

CamberSplineControlPointDialog::~CamberSplineControlPointDialog() = default;

void CamberSplineControlPointDialog::buildUi(
    const std::vector<Row>& rows) {
  const bool loading = kind_ == Kind::addedLoading;
  setObjectName(QStringLiteral("camberSplineControlPointDialog"));
  setWindowTitle(loading ? QStringLiteral("Added Loading Control Points")
                         : QStringLiteral("Added Camber Control Points"));
  setModal(true);
  setMinimumSize(520, 360);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(8, 8, 8, 8);
  layout->setSpacing(6);

  auto* hint = new QLabel(
      seedless_
          ? QStringLiteral(
                "User control points. The distribution stays unchanged until "
                "you add rows; rows must lie strictly inside x/c = 0..1 and "
                "keep the minimum x/c spacing.")
          : (loading
                 ? QStringLiteral(
                       "Absolute Added Loading points. LE/TE and slope-break "
                       "x/c values are locked; exactly one x/c = 0 and one "
                       "x/c = 1 are required. Normal rows must keep the "
                       "minimum x/c spacing.")
                 : QStringLiteral(
                       "Absolute Added Camber points. Slope-break x/c values "
                       "are locked; normal rows must keep the minimum x/c "
                       "spacing.")),
      this);
  hint->setWordWrap(true);
  hint->setStyleSheet(QStringLiteral("color: #4b4b4b;"));
  layout->addWidget(hint);

  table_ = new QTableWidget(0, 3, this);
  table_->setObjectName(QStringLiteral("camberSplineControlPointTable"));
  table_->setHorizontalHeaderLabels(
      {QStringLiteral("x/c"),
       loading ? QStringLiteral("\u0394Cp")
               : QStringLiteral("Added camber y/c"),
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

  fillRows(rows);
}

void CamberSplineControlPointDialog::setApplyHandler(ApplyHandler handler) {
  applyHandler_ = std::move(handler);
}

void CamberSplineControlPointDialog::setLoadingApplyHandler(
    LoadingApplyHandler handler) {
  loadingApplyHandler_ = std::move(handler);
}

void CamberSplineControlPointDialog::setRow(int row, double x, double y,
                                            bool locked, bool endpoint) {
  auto* xItem = new QTableWidgetItem(numberText(x));
  auto* yItem = new QTableWidgetItem(numberText(y));
  auto* typeItem = new QTableWidgetItem(
      endpoint ? QStringLiteral("LE/TE")
               : (locked ? QStringLiteral("Slope break")
                         : QStringLiteral("User")));
  xItem->setData(kLockedRole, locked);
  xItem->setData(kEndpointRole, endpoint);
  if (locked || endpoint) {
    xItem->setFlags(Qt::ItemIsEnabled);
  }
  typeItem->setFlags(Qt::ItemIsEnabled);
  table_->setItem(row, kXColumn, xItem);
  table_->setItem(row, kYColumn, yItem);
  table_->setItem(row, kTypeColumn, typeItem);
}

void CamberSplineControlPointDialog::fillRows(
    const std::vector<Row>& rows) {
  table_->setRowCount(static_cast<int>(rows.size()));
  for (int row = 0; row < table_->rowCount(); ++row) {
    const Row& values = rows[static_cast<std::size_t>(row)];
    setRow(row, values.x, values.y, values.locked, values.endpoint);
  }
}

void CamberSplineControlPointDialog::addRow() {
  errorLabel_->clear();
  std::vector<double> xs;
  xs.reserve(static_cast<std::size_t>(table_->rowCount()) + 2);
  if (seedless_) {
    xs.push_back(0.0);
    xs.push_back(1.0);
  }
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
  setRow(insertAt, candidate, 0.0, false, false);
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
  if (rowEndpoint(table_->item(row, kXColumn))) {
    errorLabel_->setText(
        QStringLiteral("LE/TE control points cannot be deleted."));
    return;
  }
  if (rowLocked(table_->item(row, kXColumn))) {
    errorLabel_->setText(
        QStringLiteral("Slope-break control points cannot be deleted."));
    return;
  }
  if (!seedless_ && table_->rowCount() <= 2) {
    errorLabel_->setText(
        QStringLiteral("At least two control points must remain."));
    return;
  }
  table_->removeRow(row);
}

void CamberSplineControlPointDialog::sortRows() {
  errorLabel_->clear();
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
    rows.push_back(Row{x, y, rowLocked(table_->item(row, kXColumn)),
                       rowEndpoint(table_->item(row, kXColumn))});
  }
  std::stable_sort(rows.begin(), rows.end(),
                   [](const Row& first, const Row& second) {
                     return first.x < second.x;
                   });
  fillRows(rows);
}

bool CamberSplineControlPointDialog::collectRows(
    std::vector<Row>& rows, QString& error) const {
  const int count = table_->rowCount();
  if (!seedless_ && count < 2) {
    error = QStringLiteral("At least two control points are required.");
    return false;
  }
  rows.clear();
  rows.reserve(static_cast<std::size_t>(count));
  double previous = -1.0;
  for (int row = 0; row < count; ++row) {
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
    rows.push_back(Row{x, y, rowLocked(table_->item(row, kXColumn)),
                       rowEndpoint(table_->item(row, kXColumn))});
  }
  if (seedless_) {
    for (const Row& row : rows) {
      if (!(row.x > 0.0 && row.x < 1.0)) {
        error = QStringLiteral(
            "Draft control-point x/c must lie strictly inside (0,1).");
        return false;
      }
      if (row.x < camberSplineDraftMinimumSpacing ||
          1.0 - row.x < camberSplineDraftMinimumSpacing) {
        error = QStringLiteral(
            "Draft control-point x/c is too close to an endpoint.");
        return false;
      }
    }
    return true;
  }

  if (kind_ == Kind::addedCamber) {
    return true;
  }

  std::size_t leadingEdgeCount = 0;
  std::size_t trailingEdgeCount = 0;
  double previousGroupX = rows.front().x;
  for (std::size_t index = 0; index < rows.size();) {
    std::size_t end = index + 1;
    while (end < rows.size() && rows[end].x == rows[index].x) {
      ++end;
    }
    const std::size_t groupCount = end - index;
    const double x = rows[index].x;
    if (x == 0.0) {
      leadingEdgeCount += groupCount;
    } else if (x == 1.0) {
      trailingEdgeCount += groupCount;
    } else if (groupCount > 2) {
      error = QStringLiteral(
          "At most two identical inner x/c values are allowed.");
      return false;
    }
    if (index > 0 && x > previousGroupX &&
        belowMinimumSpacing(x - previousGroupX)) {
      error = QStringLiteral(
          "Control-point x/c spacing is below the draft minimum.");
      return false;
    }
    previousGroupX = x;
    index = end;
  }
  if (leadingEdgeCount != 1 || trailingEdgeCount != 1) {
    error = QStringLiteral(
        "Added Loading requires exactly one x/c = 0 and one x/c = 1.");
    return false;
  }
  return true;
}

void CamberSplineControlPointDialog::requestApply() {
  errorLabel_->clear();
  std::vector<Row> rows;
  QString error;
  if (!collectRows(rows, error)) {
    errorLabel_->setText(error);
    return;
  }
  if (kind_ == Kind::addedCamber) {
    if (!applyHandler_) {
      errorLabel_->setText(QStringLiteral("The draft editor is unavailable."));
      return;
    }
    std::vector<AddedCamberPoint> points;
    points.reserve(rows.size());
    for (const Row& row : rows) {
      points.push_back(AddedCamberPoint{row.x, row.y});
    }
    if (!applyHandler_(points, error)) {
      errorLabel_->setText(error);
      return;
    }
    accept();
    return;
  }

  if (!loadingApplyHandler_) {
    errorLabel_->setText(QStringLiteral("The draft editor is unavailable."));
    return;
  }
  std::vector<AddedLoadingPoint> points;
  points.reserve(rows.size());
  for (const Row& row : rows) {
    points.push_back(AddedLoadingPoint{row.x, row.y});
  }
  if (!loadingApplyHandler_(points, error)) {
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
