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

// File: src/gui/CamberDraftDialog.cpp
// Local table draft editor and validation for CDES point operations.

#include "CamberDraftDialog.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

#include <QAbstractItemView>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

namespace xfoil::gui {
namespace {

constexpr std::size_t kCamberDraftCapacity = 4808;

bool isEndpoint(double x) {
  return x == 0.0 || x == 1.0;
}

}  // namespace

CamberDraftDialog::CamberDraftDialog(Kind kind, QWidget* parent)
    : QDialog(parent), kind_(kind) {
  setObjectName(kind_ == Kind::addedCamber
                    ? QStringLiteral("camberDraftDialog")
                    : QStringLiteral("loadingDraftDialog"));
  setWindowTitle(kind_ == Kind::addedCamber
                     ? QStringLiteral("Edit Added Camber")
                     : QStringLiteral("Edit Added Loading"));
  setModal(true);
  setMinimumSize(520, 360);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(8, 8, 8, 8);
  layout->setSpacing(6);

  formulaLabel_ = new QLabel(this);
  formulaLabel_->setObjectName(QStringLiteral("loadingFormulaLabel"));
  formulaLabel_->setWordWrap(true);
  formulaLabel_->setStyleSheet(QStringLiteral("color: #4b4b4b;"));
  if (kind_ == Kind::addedLoading) {
    formulaLabel_->setText(
        QStringLiteral("\u0394Cp = Cp lower \u2212 Cp upper. "
                       "Endpoint-only values produce zero added loading; "
                       "add interior x/c rows to define the distribution."));
    layout->addWidget(formulaLabel_);
  } else {
    formulaLabel_->hide();
  }

  originLabel_ = new QLabel(this);
  originLabel_->setObjectName(QStringLiteral("draftOriginLabel"));
  originLabel_->setWordWrap(true);
  originLabel_->setStyleSheet(QStringLiteral("color: #4b4b4b;"));
  originLabel_->hide();
  layout->addWidget(originLabel_);

  table_ = new QTableWidget(0, 2, this);
  table_->setObjectName(kind_ == Kind::addedCamber
                            ? QStringLiteral("camberDraftTable")
                            : QStringLiteral("loadingDraftTable"));
  table_->setHorizontalHeaderLabels(
      kind_ == Kind::addedCamber
          ? QStringList{QStringLiteral("x/c"),
                        QStringLiteral("Added camber y/c")}
          : QStringList{QStringLiteral("x/c"),
                        QStringLiteral("\u0394Cp")});
  table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
  table_->verticalHeader()->setVisible(false);
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  table_->setEditTriggers(QAbstractItemView::DoubleClicked |
                          QAbstractItemView::SelectedClicked |
                          QAbstractItemView::EditKeyPressed);
  layout->addWidget(table_, 1);

  validationLabel_ = new QLabel(this);
  validationLabel_->setObjectName(QStringLiteral("draftValidationLabel"));
  validationLabel_->setWordWrap(true);
  validationLabel_->setStyleSheet(QStringLiteral("color: #4b4b4b;"));
  layout->addWidget(validationLabel_);

  auto* buttons = new QHBoxLayout();
  buttons->setContentsMargins(0, 0, 0, 0);
  buttons->setSpacing(6);
  addButton_ = new QPushButton(QStringLiteral("Add row"), this);
  addButton_->setObjectName(QStringLiteral("draftAddRowButton"));
  deleteButton_ = new QPushButton(QStringLiteral("Delete row"), this);
  deleteButton_->setObjectName(QStringLiteral("draftDeleteRowButton"));
  sortButton_ = new QPushButton(QStringLiteral("Sort rows"), this);
  sortButton_->setObjectName(QStringLiteral("draftSortRowsButton"));
  applyButton_ = new QPushButton(QStringLiteral("Apply"), this);
  applyButton_->setObjectName(QStringLiteral("draftApplyButton"));
  cancelButton_ = new QPushButton(QStringLiteral("Cancel"), this);
  cancelButton_->setObjectName(QStringLiteral("draftCancelButton"));
  buttons->addWidget(addButton_);
  buttons->addWidget(deleteButton_);
  buttons->addWidget(sortButton_);
  buttons->addStretch(1);
  buttons->addWidget(applyButton_);
  buttons->addWidget(cancelButton_);
  layout->addLayout(buttons);

  QObject::connect(table_, &QTableWidget::itemChanged, this,
                   [this](QTableWidgetItem*) {
                     if (!updatingTable_) {
                       revalidate();
                     }
                   });
  QObject::connect(addButton_, &QPushButton::clicked, this,
                   [this]() { addRow(); });
  QObject::connect(deleteButton_, &QPushButton::clicked, this,
                   [this]() { deleteSelectedRows(); });
  QObject::connect(sortButton_, &QPushButton::clicked, this,
                   [this]() { sortRows(); });
  QObject::connect(applyButton_, &QPushButton::clicked, this,
                   [this]() { requestApply(); });
  QObject::connect(cancelButton_, &QPushButton::clicked, this,
                   [this]() { reject(); });

  revalidate();
}

CamberDraftDialog::~CamberDraftDialog() = default;

void CamberDraftDialog::setInitialPoints(
    const std::vector<CamberDraftPoint>& points) {
  fillTable(points);
  revalidate();
}

void CamberDraftDialog::setApplyHandler(
    std::function<void(const std::vector<CamberDraftPoint>&)> handler) {
  applyHandler_ = std::move(handler);
}

void CamberDraftDialog::setApplying(bool applying) {
  applying_ = applying;
  table_->setEnabled(!applying);
  addButton_->setEnabled(!applying);
  deleteButton_->setEnabled(!applying);
  sortButton_->setEnabled(!applying);
  cancelButton_->setEnabled(!applying);
  applyButton_->setText(applying ? QStringLiteral("Applying\u2026")
                                 : QStringLiteral("Apply"));
  if (applying) {
    applyButton_->setEnabled(false);
    validationLabel_->setStyleSheet(QStringLiteral("color: #4b4b4b;"));
    validationLabel_->setText(QStringLiteral("Applying\u2026"));
  } else {
    revalidate();
  }
}

void CamberDraftDialog::setApplyError(const QString& message) {
  validationLabel_->setStyleSheet(QStringLiteral("color: #a40000;"));
  validationLabel_->setText(message);
  applyButton_->setEnabled(false);
}

void CamberDraftDialog::clearApplyError() {
  revalidate();
}

void CamberDraftDialog::setOriginHint(const QString& message) {
  originLabel_->setText(message);
  originLabel_->setVisible(!message.isEmpty());
}

std::optional<std::vector<CamberDraftPoint>>
CamberDraftDialog::validatedPoints() const {
  std::vector<CamberDraftPoint> points;
  QString error;
  if (!collect(points, error)) {
    return std::nullopt;
  }
  return points;
}

void CamberDraftDialog::addRow() {
  int row = table_->currentRow();
  row = row < 0 ? table_->rowCount() : row + 1;
  table_->insertRow(row);
  for (int column = 0; column < table_->columnCount(); ++column) {
    table_->setItem(row, column, new QTableWidgetItem(QString()));
  }
  table_->setCurrentCell(row, 0);
  revalidate();
}

void CamberDraftDialog::deleteSelectedRows() {
  QList<int> rows;
  const QModelIndexList selected = table_->selectionModel()->selectedRows();
  for (const QModelIndex& index : selected) {
    rows.append(index.row());
  }
  if (rows.isEmpty() && table_->currentRow() >= 0) {
    rows.append(table_->currentRow());
  }
  std::sort(rows.begin(), rows.end(), std::greater<int>());
  for (int row : rows) {
    table_->removeRow(row);
  }
  revalidate();
}

void CamberDraftDialog::sortRows() {
  std::vector<CamberDraftPoint> points;
  QString error;
  if (!collect(points, error)) {
    setApplyError(error);
    return;
  }
  std::stable_sort(points.begin(), points.end(),
                   [](const CamberDraftPoint& first,
                      const CamberDraftPoint& second) {
                     return first.x < second.x;
                   });
  fillTable(points);
  revalidate();
}

void CamberDraftDialog::requestApply() {
  if (applying_ || !validated_.has_value() || !applyHandler_) {
    return;
  }
  const std::vector<CamberDraftPoint> points = *validated_;
  applyHandler_(points);
}

void CamberDraftDialog::revalidate() {
  validated_.reset();
  std::vector<CamberDraftPoint> points;
  QString error;
  const bool valid = collect(points, error);
  if (valid) {
    validated_ = points;
    validationLabel_->setStyleSheet(QStringLiteral("color: #4b4b4b;"));
    validationLabel_->setText(
        QStringLiteral("%1 point(s)")
            .arg(static_cast<qulonglong>(points.size())));
  } else {
    validationLabel_->setStyleSheet(QStringLiteral("color: #a40000;"));
    validationLabel_->setText(error);
  }
  applyButton_->setEnabled(valid && !applying_);
}

bool CamberDraftDialog::collect(
    std::vector<CamberDraftPoint>& points, QString& error) const {
  const int rows = table_->rowCount();
  if (rows < 2) {
    error = QStringLiteral("At least two points are required.");
    return false;
  }
  if (static_cast<std::size_t>(rows) > kCamberDraftCapacity) {
    error = QStringLiteral("The point list exceeds the supported capacity.");
    return false;
  }

  points.clear();
  points.reserve(static_cast<std::size_t>(rows));
  for (int row = 0; row < rows; ++row) {
    const QTableWidgetItem* xItem = table_->item(row, 0);
    const QTableWidgetItem* yItem = table_->item(row, 1);
    const QString xText = xItem == nullptr ? QString() : xItem->text();
    const QString yText = yItem == nullptr ? QString() : yItem->text();
    double x = 0.0;
    double y = 0.0;
    if (!parseCell(xText, x) || !parseCell(yText, y)) {
      error = QStringLiteral("Enter a finite number in every cell.");
      return false;
    }
    if (x < 0.0 || x > 1.0) {
      error = QStringLiteral("x/c must lie within [0, 1].");
      return false;
    }
    points.push_back(CamberDraftPoint{x, y});
  }

  if (kind_ == Kind::addedCamber) {
    std::vector<double> distinct;
    distinct.reserve(points.size());
    for (const CamberDraftPoint& point : points) {
      distinct.push_back(point.x);
    }
    std::sort(distinct.begin(), distinct.end());
    distinct.erase(std::unique(distinct.begin(), distinct.end()),
                   distinct.end());
    if (distinct.size() < 2) {
      error = QStringLiteral(
          "At least two distinct x/c values are required.");
      return false;
    }
  }

  if (kind_ == Kind::addedLoading) {
    std::size_t leading = 0;
    std::size_t trailing = 0;
    std::vector<double> stations;
    stations.reserve(points.size());
    for (const CamberDraftPoint& point : points) {
      if (point.x == 0.0) {
        ++leading;
      }
      if (point.x == 1.0) {
        ++trailing;
      }
      stations.push_back(point.x);
    }
    if (leading != 1 || trailing != 1) {
      error = QStringLiteral(
          "Added Loading requires exactly one x/c = 0 and one x/c = 1 point.");
      return false;
    }
    std::sort(stations.begin(), stations.end());
    for (std::size_t index = 0; index < stations.size();) {
      std::size_t end = index + 1;
      while (end < stations.size() && stations[end] == stations[index]) {
        ++end;
      }
      if (!isEndpoint(stations[index]) && end - index > 2) {
        error = QStringLiteral(
            "At most two identical interior x/c values are allowed.");
        return false;
      }
      index = end;
    }
  }
  return true;
}

bool CamberDraftDialog::parseCell(const QString& text, double& value) {
  const QString trimmed = text.trimmed();
  if (trimmed.isEmpty()) {
    return false;
  }
  bool ok = false;
  value = QLocale().toDouble(trimmed, &ok);
  if (!ok) {
    value = QLocale::c().toDouble(trimmed, &ok);
  }
  return ok && std::isfinite(value);
}

QString CamberDraftDialog::formatCell(double value) {
  return QLocale().toString(value, 'g', 12);
}

void CamberDraftDialog::fillTable(
    const std::vector<CamberDraftPoint>& points) {
  updatingTable_ = true;
  const QSignalBlocker blocker(table_);
  table_->setRowCount(static_cast<int>(points.size()));
  for (int row = 0; row < table_->rowCount(); ++row) {
    const CamberDraftPoint& point =
        points[static_cast<std::size_t>(row)];
    table_->setItem(row, 0,
                    new QTableWidgetItem(formatCell(point.x)));
    table_->setItem(row, 1,
                    new QTableWidgetItem(formatCell(point.y)));
  }
  updatingTable_ = false;
}

}  // namespace xfoil::gui

// End: src/gui/CamberDraftDialog.cpp
