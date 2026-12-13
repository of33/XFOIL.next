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

// File: src/gui/InverseDesignDialogs.cpp
// Owning drafts for target Q, PERT, smoothing segment and coefficient
// spectrum. No dialog mutates a workspace or performs file I/O.

#include "InverseDesignDialogs.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <QAbstractItemView>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

namespace xfoil::gui {
namespace {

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

QString formatNumber(double value) {
  return QLocale().toString(value, 'g', 12);
}

Result<FullInverseDesignDefinition> failDefinition(const char* message) {
  return Result<FullInverseDesignDefinition>::fail(Error::make(
      ErrorCategory::invalidArgument, "gui.invalidTarget", message,
      "inverse.target"));
}

}  // namespace

Result<InverseCpRegion> failRegion(const char* message) {
  return Result<InverseCpRegion>::fail(Error::make(
      ErrorCategory::invalidArgument, "gui.invalidCpRegion", message,
      "inverse.cpRegion"));
}

Result<InverseOperatingSpecification> failOperating(const char* message) {
  return Result<InverseOperatingSpecification>::fail(Error::make(
      ErrorCategory::invalidArgument, "gui.invalidOperatingSpecification",
      message, "inverse.operating"));
}

InverseCpRegionDialog::InverseCpRegionDialog(
    const InverseCpRegion& initial, QWidget* parent)
    : QDialog(parent) {
  setWindowTitle(QStringLiteral("Set Cp Region"));
  setModal(true);
  resize(420, 360);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(8, 8, 8, 8);
  layout->setSpacing(6);

  auto* intro = new QLabel(
      QStringLiteral(
          "Select one upper or lower x/c region. The resolved boundaries "
          "and panel indices are read-only."),
      this);
  intro->setWordWrap(true);
  layout->addWidget(intro);

  auto* form = new QFormLayout();
  sideCombo_ = new QComboBox(this);
  sideCombo_->setObjectName(QStringLiteral("inverseCpRegionSideCombo"));
  sideCombo_->addItem(QStringLiteral("Upper"),
                      static_cast<int>(InverseCpSide::upper));
  sideCombo_->addItem(QStringLiteral("Lower"),
                      static_cast<int>(InverseCpSide::lower));
  sideCombo_->setCurrentIndex(initial.side == InverseCpSide::upper ? 0 : 1);
  form->addRow(QStringLiteral("Side:"), sideCombo_);

  startEdit_ = new QLineEdit(formatNumber(initial.startXOverChord), this);
  startEdit_->setObjectName(QStringLiteral("inverseCpRegionStartEdit"));
  endEdit_ = new QLineEdit(formatNumber(initial.endXOverChord), this);
  endEdit_->setObjectName(QStringLiteral("inverseCpRegionEndEdit"));
  form->addRow(QStringLiteral("Start x/c"), startEdit_);
  form->addRow(QStringLiteral("End x/c"), endEdit_);

  resolvedStartLabel_ = new QLabel(QStringLiteral("—"), this);
  resolvedStartLabel_->setObjectName(
      QStringLiteral("inverseCpRegionResolvedStartLabel"));
  resolvedEndLabel_ = new QLabel(QStringLiteral("—"), this);
  resolvedEndLabel_->setObjectName(
      QStringLiteral("inverseCpRegionResolvedEndLabel"));
  firstIndexLabel_ = new QLabel(QStringLiteral("—"), this);
  firstIndexLabel_->setObjectName(
      QStringLiteral("inverseCpRegionFirstIndexLabel"));
  lastIndexLabel_ = new QLabel(QStringLiteral("—"), this);
  lastIndexLabel_->setObjectName(
      QStringLiteral("inverseCpRegionLastIndexLabel"));
  form->addRow(QStringLiteral("Resolved start x/c"), resolvedStartLabel_);
  form->addRow(QStringLiteral("Resolved end x/c"), resolvedEndLabel_);
  form->addRow(QStringLiteral("First index"), firstIndexLabel_);
  form->addRow(QStringLiteral("Last index"), lastIndexLabel_);
  layout->addLayout(form);

  validationLabel_ = new QLabel(this);
  validationLabel_->setObjectName(
      QStringLiteral("inverseCpRegionValidationLabel"));
  validationLabel_->setStyleSheet(QStringLiteral("color: #a40000;"));
  validationLabel_->setWordWrap(true);
  layout->addWidget(validationLabel_);

  auto* buttons = new QHBoxLayout();
  buttons->addStretch(1);
  auto* cancel = new QPushButton(QStringLiteral("Cancel"), this);
  cancel->setObjectName(QStringLiteral("inverseCpRegionCancelButton"));
  applyButton_ = new QPushButton(QStringLiteral("Apply"), this);
  applyButton_->setObjectName(QStringLiteral("inverseCpRegionApplyButton"));
  buttons->addWidget(cancel);
  buttons->addWidget(applyButton_);
  layout->addLayout(buttons);

  QObject::connect(applyButton_, &QPushButton::clicked, this,
                   [this]() { onApply(); });
  QObject::connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
}

void InverseCpRegionDialog::setMappingCallback(
    MappingCallback callback) {
  mappingCallback_ = std::move(callback);
}

Result<InverseCpRegion> InverseCpRegionDialog::region() const {
  InverseCpRegion region;
  region.side =
      sideCombo_->currentData().toInt() ==
              static_cast<int>(InverseCpSide::lower)
          ? InverseCpSide::lower
          : InverseCpSide::upper;
  double start = 0.0;
  double end = 0.0;
  if (!parseNumber(startEdit_->text(), start) ||
      !parseNumber(endEdit_->text(), end)) {
    return failRegion("Start and end x/c must be finite numbers.");
  }
  if (start < 0.0 || start > 1.0 || end < 0.0 || end > 1.0) {
    return failRegion("Start and end x/c must be in [0,1].");
  }
  region.startXOverChord = start;
  region.endXOverChord = end;
  return Result<InverseCpRegion>::ok(region);
}

Result<MixedInverseCpRegionMapping> InverseCpRegionDialog::mapping() const {
  if (!mapping_.has_value()) {
    return Result<MixedInverseCpRegionMapping>::fail(Error::make(
        ErrorCategory::invalidState, "gui.invalidCpRegion",
        "The Cp region has not been resolved.", "inverse.cpRegion"));
  }
  return Result<MixedInverseCpRegionMapping>::ok(*mapping_);
}

void InverseCpRegionDialog::onApply() {
  validationLabel_->clear();
  const Result<InverseCpRegion> requested = region();
  if (requested.isErr()) {
    validationLabel_->setText(
        QString::fromStdString(requested.error().message));
    return;
  }
  if (!mappingCallback_) {
    validationLabel_->setText(
        QStringLiteral("The Cp region resolver is not available."));
    return;
  }
  const Result<MixedInverseCpRegionMapping> resolved =
      mappingCallback_(requested.value());
  if (resolved.isErr()) {
    validationLabel_->setText(
        QString::fromStdString(resolved.error().message));
    return;
  }
  mapping_ = resolved.value();
  updateMappingLabels();
  accept();
}

void InverseCpRegionDialog::updateMappingLabels() {
  if (!mapping_.has_value()) {
    return;
  }
  resolvedStartLabel_->setText(
      formatNumber(mapping_->resolvedStartXOverChord));
  resolvedEndLabel_->setText(
      formatNumber(mapping_->resolvedEndXOverChord));
  firstIndexLabel_->setText(
      QString::number(mapping_->targetSegment.firstIndex));
  lastIndexLabel_->setText(
      QString::number(mapping_->targetSegment.lastIndex));
}

InverseOperatingDialog::InverseOperatingDialog(
    const FullInverseDesignDefinition& definition, QWidget* parent)
    : QDialog(parent) {
  setWindowTitle(QStringLiteral("Alpha / CL"));
  setModal(true);
  resize(420, 360);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(8, 8, 8, 8);
  layout->setSpacing(6);

  auto* intro = new QLabel(
      QStringLiteral(
          "Design operating specification. Alpha is in degrees; "
          "lift coefficient is dimensionless."),
      this);
  intro->setWordWrap(true);
  layout->addWidget(intro);

  auto* kindRow = new QHBoxLayout();
  kindRow->addWidget(new QLabel(QStringLiteral("Specification:"), this));
  kindCombo_ = new QComboBox(this);
  kindCombo_->setObjectName(QStringLiteral("inverseOperatingKindCombo"));
  kindCombo_->addItem(
      QStringLiteral("Alpha"),
      static_cast<int>(InverseOperatingSpecificationKind::alpha));
  kindCombo_->addItem(
      QStringLiteral("Lift coefficient"),
      static_cast<int>(
          InverseOperatingSpecificationKind::liftCoefficient));
  kindCombo_->setCurrentIndex(
      definition.operatingKind ==
              InverseOperatingSpecificationKind::liftCoefficient
          ? 1
          : 0);
  kindRow->addWidget(kindCombo_);
  kindRow->addStretch(1);
  layout->addLayout(kindRow);

  valuesTable_ = new QTableWidget(0, 1, this);
  valuesTable_->setObjectName(QStringLiteral("inverseOperatingValuesTable"));
  valuesTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
  valuesTable_->verticalHeader()->setVisible(false);
  layout->addWidget(valuesTable_, 1);

  const auto addFormattedRow = [this](double value) {
    const int row = valuesTable_->rowCount();
    valuesTable_->insertRow(row);
    valuesTable_->setItem(row, 0,
                          new QTableWidgetItem(formatNumber(value)));
  };
  if (definition.operatingValues.empty()) {
    addFormattedRow(0.0);
  } else {
    for (const double value : definition.operatingValues) {
      addFormattedRow(value);
    }
  }

  auto* valueButtons = new QHBoxLayout();
  addValueButton_ = new QPushButton(QStringLiteral("Add value"), this);
  addValueButton_->setObjectName(
      QStringLiteral("inverseOperatingAddValueButton"));
  deleteValueButton_ = new QPushButton(QStringLiteral("Delete value"), this);
  deleteValueButton_->setObjectName(
      QStringLiteral("inverseOperatingDeleteValueButton"));
  valueButtons->addWidget(addValueButton_);
  valueButtons->addWidget(deleteValueButton_);
  valueButtons->addStretch(1);
  layout->addLayout(valueButtons);

  validationLabel_ = new QLabel(this);
  validationLabel_->setObjectName(
      QStringLiteral("inverseOperatingValidationLabel"));
  validationLabel_->setStyleSheet(QStringLiteral("color: #a40000;"));
  validationLabel_->setWordWrap(true);
  layout->addWidget(validationLabel_);

  auto* actionButtons = new QHBoxLayout();
  actionButtons->addStretch(1);
  auto* cancel = new QPushButton(QStringLiteral("Cancel"), this);
  cancel->setObjectName(QStringLiteral("inverseOperatingCancelButton"));
  applyButton_ = new QPushButton(QStringLiteral("Apply"), this);
  applyButton_->setObjectName(
      QStringLiteral("inverseOperatingApplyButton"));
  actionButtons->addWidget(cancel);
  actionButtons->addWidget(applyButton_);
  layout->addLayout(actionButtons);

  QObject::connect(kindCombo_,
                   QOverload<int>::of(&QComboBox::currentIndexChanged),
                   this, [this](int) { updateValueHeader(); });
  QObject::connect(addValueButton_, &QPushButton::clicked, this,
                   [this]() { addValue(); });
  QObject::connect(deleteValueButton_, &QPushButton::clicked, this,
                   [this]() { deleteValue(); });
  QObject::connect(applyButton_, &QPushButton::clicked, this,
                   [this]() { onApply(); });
  QObject::connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
  updateValueHeader();
}

Result<InverseOperatingSpecification>
InverseOperatingDialog::specification() const {
  InverseOperatingSpecification specification;
  specification.kind =
      kindCombo_->currentData().toInt() ==
              static_cast<int>(
                  InverseOperatingSpecificationKind::liftCoefficient)
          ? InverseOperatingSpecificationKind::liftCoefficient
          : InverseOperatingSpecificationKind::alpha;
  const int count = valuesTable_->rowCount();
  if (count < 1 ||
      count > static_cast<int>(maxFullInverseOperatingValues)) {
    return failOperating(
        "One to five operating values are required.");
  }
  specification.values.reserve(static_cast<std::size_t>(count));
  for (int row = 0; row < count; ++row) {
    QTableWidgetItem* item = valuesTable_->item(row, 0);
    double value = 0.0;
    if (item == nullptr || !parseNumber(item->text(), value)) {
      return failOperating(
          "All operating values must be finite numbers.");
    }
    specification.values.push_back(value);
  }
  return Result<InverseOperatingSpecification>::ok(
      std::move(specification));
}

void InverseOperatingDialog::addValue() {
  if (valuesTable_->rowCount() >=
      static_cast<int>(maxFullInverseOperatingValues)) {
    return;
  }
  const int row = valuesTable_->rowCount();
  valuesTable_->insertRow(row);
  valuesTable_->setItem(row, 0,
                        new QTableWidgetItem(QStringLiteral("0")));
}

void InverseOperatingDialog::deleteValue() {
  if (valuesTable_->rowCount() <= 1) {
    return;
  }
  int row = valuesTable_->currentRow();
  if (row < 0) {
    row = valuesTable_->rowCount() - 1;
  }
  valuesTable_->removeRow(row);
}

void InverseOperatingDialog::updateValueHeader() {
  const bool alpha =
      kindCombo_->currentData().toInt() ==
      static_cast<int>(InverseOperatingSpecificationKind::alpha);
  valuesTable_->setHorizontalHeaderLabels(
      {alpha ? QStringLiteral("Alpha [deg]")
             : QStringLiteral("Lift coefficient CL")});
}

void InverseOperatingDialog::onApply() {
  const Result<InverseOperatingSpecification> result = specification();
  if (result.isErr()) {
    validationLabel_->setText(
        QString::fromStdString(result.error().message));
    return;
  }
  accept();
}

InverseTargetDialog::InverseTargetDialog(
    const FullInverseDesignDefinition& definition, QWidget* parent)
    : QDialog(parent) {
  setWindowTitle(QStringLiteral("Target Q"));
  setModal(true);
  resize(620, 620);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(8, 8, 8, 8);
  layout->setSpacing(6);

  auto* intro = new QLabel(
      QStringLiteral(
          "Target distribution: normalized arc length S/S(N) and "
          "incompressible velocity ratio (Q). Values are not Cp."),
      this);
  intro->setWordWrap(true);
  layout->addWidget(intro);

  table_ = new QTableWidget(0, 2, this);
  table_->setObjectName(QStringLiteral("inverseTargetTable"));
  table_->setHorizontalHeaderLabels(
      {QStringLiteral("Normalized arc length S/S(N)"),
       QStringLiteral("Incompressible velocity ratio (Q)")});
  table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
  table_->verticalHeader()->setVisible(false);
  layout->addWidget(table_, 1);

  auto* rowButtons = new QHBoxLayout();
  auto* addRowButton =
      new QPushButton(QStringLiteral("Add row"), this);
  addRowButton->setObjectName(
      QStringLiteral("inverseTargetAddRowButton"));
  auto* deleteRowButton =
      new QPushButton(QStringLiteral("Delete row"), this);
  deleteRowButton->setObjectName(
      QStringLiteral("inverseTargetDeleteRowButton"));
  auto* sortButton = new QPushButton(QStringLiteral("Sort rows"), this);
  sortButton->setObjectName(
      QStringLiteral("inverseTargetSortButton"));
  rowButtons->addWidget(addRowButton);
  rowButtons->addWidget(deleteRowButton);
  rowButtons->addWidget(sortButton);
  rowButtons->addStretch(1);
  layout->addLayout(rowButtons);

  auto* specRow = new QHBoxLayout();
  specRow->addWidget(new QLabel(QStringLiteral("Specification:"), this));
  specCombo_ = new QComboBox(this);
  specCombo_->setObjectName(QStringLiteral("inverseTargetSpecCombo"));
  specCombo_->addItem(QStringLiteral("Alpha"),
                      static_cast<int>(InverseOperatingSpecificationKind::alpha));
  specCombo_->addItem(
      QStringLiteral("Lift coefficient"),
      static_cast<int>(
          InverseOperatingSpecificationKind::liftCoefficient));
  specCombo_->setCurrentIndex(
      definition.operatingKind ==
              InverseOperatingSpecificationKind::liftCoefficient
          ? 1
          : 0);
  specRow->addWidget(specCombo_);
  valueHeader_ = new QLabel(this);
  valueHeader_->setObjectName(
      QStringLiteral("inverseTargetValueHeader"));
  specRow->addWidget(valueHeader_);
  specRow->addStretch(1);
  layout->addLayout(specRow);

  kindNote_ = new QLabel(
      QStringLiteral(
          "Changing the specification keeps the numeric values and "
          "changes their explicit meaning; no conversion is applied."),
      this);
  kindNote_->setObjectName(QStringLiteral("inverseTargetKindNote"));
  kindNote_->setWordWrap(true);
  kindNote_->setStyleSheet(QStringLiteral("color: #4b4b4b;"));
  layout->addWidget(kindNote_);

  valuesTable_ = new QTableWidget(0, 1, this);
  valuesTable_->setObjectName(
      QStringLiteral("inverseTargetValuesTable"));
  valuesTable_->horizontalHeader()->setSectionResizeMode(
      QHeaderView::Stretch);
  valuesTable_->verticalHeader()->setVisible(false);
  layout->addWidget(valuesTable_);

  auto* valueButtons = new QHBoxLayout();
  addValueButton_ = new QPushButton(QStringLiteral("Add value"), this);
  addValueButton_->setObjectName(
      QStringLiteral("inverseTargetAddValueButton"));
  deleteValueButton_ =
      new QPushButton(QStringLiteral("Delete value"), this);
  deleteValueButton_->setObjectName(
      QStringLiteral("inverseTargetDeleteValueButton"));
  valueButtons->addWidget(addValueButton_);
  valueButtons->addWidget(deleteValueButton_);
  valueButtons->addStretch(1);
  layout->addLayout(valueButtons);

  validationLabel_ = new QLabel(this);
  validationLabel_->setObjectName(
      QStringLiteral("inverseTargetValidationLabel"));
  validationLabel_->setWordWrap(true);
  validationLabel_->setStyleSheet(QStringLiteral("color: #b00020;"));
  layout->addWidget(validationLabel_);

  auto* actions = new QHBoxLayout();
  actions->addStretch(1);
  applyButton_ = new QPushButton(QStringLiteral("Apply"), this);
  applyButton_->setObjectName(
      QStringLiteral("inverseTargetApplyButton"));
  auto* cancelButton = new QPushButton(QStringLiteral("Cancel"), this);
  cancelButton->setObjectName(
      QStringLiteral("inverseTargetCancelButton"));
  actions->addWidget(applyButton_);
  actions->addWidget(cancelButton);
  layout->addLayout(actions);

  for (const InverseTargetPoint& point :
       definition.designDistribution.points) {
    const int row = table_->rowCount();
    table_->insertRow(row);
    table_->setItem(row, 0,
                    new QTableWidgetItem(
                        formatNumber(point.normalizedArcLength)));
    table_->setItem(row, 1,
                    new QTableWidgetItem(
                        formatNumber(point.incompressibleVelocityRatio)));
  }
  for (const double value : definition.operatingValues) {
    const int row = valuesTable_->rowCount();
    valuesTable_->insertRow(row);
    valuesTable_->setItem(row, 0,
                          new QTableWidgetItem(formatNumber(value)));
  }
  if (valuesTable_->rowCount() == 0) {
    valuesTable_->insertRow(0);
    valuesTable_->setItem(0, 0, new QTableWidgetItem(QStringLiteral("0")));
  }

  updateValueHeader();
  connect(table_, &QTableWidget::itemChanged, this,
          [this]() { validationLabel_->clear(); });
  connect(valuesTable_, &QTableWidget::itemChanged, this,
          [this]() { validationLabel_->clear(); });
  connect(addRowButton, &QPushButton::clicked, this,
          [this]() { addRow(); });
  connect(deleteRowButton, &QPushButton::clicked, this,
          [this]() { deleteRow(); });
  connect(sortButton, &QPushButton::clicked, this,
          [this]() { sortRows(); });
  connect(addValueButton_, &QPushButton::clicked, this,
          [this]() { addValue(); });
  connect(deleteValueButton_, &QPushButton::clicked, this,
          [this]() { deleteValue(); });
  connect(specCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
          this, [this](int) { updateValueHeader(); });
  connect(applyButton_, &QPushButton::clicked, this,
          [this]() { onApply(); });
  connect(cancelButton, &QPushButton::clicked, this,
          [this]() { reject(); });
}

void InverseTargetDialog::setApplyCallback(ApplyCallback callback) {
  applyCallback_ = std::move(callback);
}

void InverseTargetDialog::addRow() {
  double x = 0.0;
  double q = 0.0;
  if (table_->rowCount() > 0) {
    QTableWidgetItem* last =
        table_->item(table_->rowCount() - 1, 0);
    if (last != nullptr) {
      parseNumber(last->text(), x);
    }
    x = std::min(1.0, x + 0.1);
  }
  const int row = table_->rowCount();
  table_->insertRow(row);
  table_->setItem(row, 0,
                  new QTableWidgetItem(formatNumber(x)));
  table_->setItem(row, 1,
                  new QTableWidgetItem(formatNumber(q)));
}

void InverseTargetDialog::deleteRow() {
  if (table_->rowCount() == 0) {
    return;
  }
  int row = table_->currentRow();
  if (row < 0) {
    row = table_->rowCount() - 1;
  }
  table_->removeRow(row);
}

void InverseTargetDialog::sortRows() {
  struct Row {
    double x{};
    double q{};
  };
  std::vector<Row> rows;
  rows.reserve(static_cast<std::size_t>(table_->rowCount()));
  for (int row = 0; row < table_->rowCount(); ++row) {
    double x = 0.0;
    double q = 0.0;
    QTableWidgetItem* xItem = table_->item(row, 0);
    QTableWidgetItem* qItem = table_->item(row, 1);
    if (xItem == nullptr || qItem == nullptr ||
        !parseNumber(xItem->text(), x) ||
        !parseNumber(qItem->text(), q)) {
      validationLabel_->setText(
          QStringLiteral("All target cells must be finite numbers."));
      return;
    }
    rows.push_back(Row{x, q});
  }
  std::sort(rows.begin(), rows.end(),
            [](const Row& a, const Row& b) { return a.x < b.x; });
  table_->setRowCount(0);
  for (const Row& row : rows) {
    const int index = table_->rowCount();
    table_->insertRow(index);
    table_->setItem(index, 0,
                    new QTableWidgetItem(formatNumber(row.x)));
    table_->setItem(index, 1,
                    new QTableWidgetItem(formatNumber(row.q)));
  }
}

void InverseTargetDialog::addValue() {
  if (valuesTable_->rowCount() >=
      static_cast<int>(maxFullInverseOperatingValues)) {
    return;
  }
  const int row = valuesTable_->rowCount();
  valuesTable_->insertRow(row);
  valuesTable_->setItem(row, 0,
                        new QTableWidgetItem(QStringLiteral("0")));
}

void InverseTargetDialog::deleteValue() {
  if (valuesTable_->rowCount() <= 1) {
    return;
  }
  int row = valuesTable_->currentRow();
  if (row < 0) {
    row = valuesTable_->rowCount() - 1;
  }
  valuesTable_->removeRow(row);
}

void InverseTargetDialog::updateValueHeader() {
  const bool alpha =
      specCombo_->currentData().toInt() ==
      static_cast<int>(InverseOperatingSpecificationKind::alpha);
  valueHeader_->setText(alpha ? QStringLiteral("Alpha [deg]")
                              : QStringLiteral("CL [-]"));
  valuesTable_->setHorizontalHeaderLabels(
      {alpha ? QStringLiteral("Alpha [deg]")
             : QStringLiteral("Lift coefficient CL")});
}


void InverseTargetDialog::onApply() {
  const Result<FullInverseDesignDefinition> definition =
      collectDefinition();
  if (definition.isErr()) {
    validationLabel_->setText(
        QString::fromStdString(definition.error().message));
    return;
  }
  if (applyCallback_) {
    const Result<void> applied = applyCallback_(definition.value());
    if (applied.isErr()) {
      validationLabel_->setText(
          QString::fromStdString(applied.error().message));
      return;
    }
  }
  accept();
}

Result<FullInverseDesignDefinition>
InverseTargetDialog::collectDefinition() const {
  FullInverseDesignDefinition definition;
  definition.operatingKind =
      specCombo_->currentData().toInt() ==
              static_cast<int>(
                  InverseOperatingSpecificationKind::liftCoefficient)
          ? InverseOperatingSpecificationKind::liftCoefficient
          : InverseOperatingSpecificationKind::alpha;

  if (table_->rowCount() < 2) {
    return failDefinition(
        "At least two target points are required.");
  }
  std::vector<InverseTargetPoint> points;
  points.reserve(static_cast<std::size_t>(table_->rowCount()));
  double previousX = -1.0;
  bool hasPositive = false;
  bool hasNegative = false;
  for (int row = 0; row < table_->rowCount(); ++row) {
    QTableWidgetItem* xItem = table_->item(row, 0);
    QTableWidgetItem* qItem = table_->item(row, 1);
    if (xItem == nullptr || qItem == nullptr) {
      return failDefinition("Every target row needs both cells.");
    }
    double x = 0.0;
    double q = 0.0;
    if (!parseNumber(xItem->text(), x) ||
        !parseNumber(qItem->text(), q)) {
      return failDefinition(
          "All target cells must be finite numbers.");
    }
    if (x < 0.0 || x > 1.0) {
      return failDefinition(
          "normalizedArcLength must be in [0,1].");
    }
    if (row > 0 && x <= previousX) {
      return failDefinition(
          "normalizedArcLength must be strictly increasing.");
    }
    previousX = x;
    if (q > 0.0) {
      hasPositive = true;
    } else if (q < 0.0) {
      hasNegative = true;
    }
    points.push_back(InverseTargetPoint{x, q});
  }
  if (!hasPositive || !hasNegative) {
    return failDefinition(
        "Target distribution must contain a stagnation point.");
  }
  definition.designDistribution.points = std::move(points);

  const int valueCount = valuesTable_->rowCount();
  if (valueCount < 1 ||
      valueCount >
          static_cast<int>(maxFullInverseOperatingValues)) {
    return failDefinition(
        "One to five operating values are required.");
  }
  definition.operatingValues.reserve(
      static_cast<std::size_t>(valueCount));
  for (int row = 0; row < valueCount; ++row) {
    QTableWidgetItem* item = valuesTable_->item(row, 0);
    double value = 0.0;
    if (item == nullptr || !parseNumber(item->text(), value)) {
      return failDefinition(
          "All operating values must be finite numbers.");
    }
    definition.operatingValues.push_back(value);
  }
  return Result<FullInverseDesignDefinition>::ok(std::move(definition));
}

InverseMixedTargetDialog::InverseMixedTargetDialog(
    const InverseTargetDistribution& target,
    std::optional<InverseTargetSegment> segment, QWidget* parent)
    : QDialog(parent), fullTarget_(target) {
  setWindowTitle(QStringLiteral("Mixed Target Q"));
  setModal(true);
  resize(560, 560);

  const bool segmentMode =
      segment.has_value() && !target.points.empty() &&
      segment->firstIndex <= segment->lastIndex &&
      segment->lastIndex < target.points.size();
  const std::size_t first =
      segmentMode ? segment->firstIndex : 0;
  const std::size_t last =
      target.points.empty()
          ? 0
          : (segmentMode ? segment->lastIndex
                         : target.points.size() - 1);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(8, 8, 8, 8);
  layout->setSpacing(6);
  auto* intro = new QLabel(
      segmentMode
          ? QStringLiteral(
                "Editing target segment rows %1..%2 (0-based inclusive) on "
                "the fixed QDES grid. S/S(N) is read-only; only Q is "
                "editable.")
                .arg(first)
                .arg(last)
          : QStringLiteral(
                "Editing the full fixed QDES grid. Normalized arc length "
                "S/S(N) is read-only; only Q is editable."),
      this);
  intro->setWordWrap(true);
  layout->addWidget(intro);

  if (!target.points.empty()) {
    for (std::size_t index = first; index <= last; ++index) {
      displayedIndices_.push_back(index);
    }
  }
  table_ = new QTableWidget(
      static_cast<int>(displayedIndices_.size()), 2, this);
  table_->setObjectName(QStringLiteral("inverseMixedTargetTable"));
  table_->setHorizontalHeaderLabels(
      {QStringLiteral("Normalized arc length S/S(N)"),
       QStringLiteral("Incompressible velocity ratio (Q)")});
  table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
  table_->verticalHeader()->setVisible(false);
  for (std::size_t rowIndex = 0; rowIndex < displayedIndices_.size();
       ++rowIndex) {
    const std::size_t fullIndex = displayedIndices_[rowIndex];
    const int row = static_cast<int>(rowIndex);
    const auto& point = target.points[fullIndex];
    auto* xItem = new QTableWidgetItem(
        formatNumber(point.normalizedArcLength));
    xItem->setFlags(xItem->flags() & ~Qt::ItemIsEditable);
    table_->setItem(row, 0, xItem);
    table_->setItem(row, 1,
                    new QTableWidgetItem(
                        formatNumber(point.incompressibleVelocityRatio)));
  }
  layout->addWidget(table_, 1);

  validationLabel_ = new QLabel(this);
  validationLabel_->setObjectName(
      QStringLiteral("inverseMixedTargetValidationLabel"));
  validationLabel_->setWordWrap(true);
  validationLabel_->setStyleSheet(QStringLiteral("color: #b00020;"));
  layout->addWidget(validationLabel_);

  auto* actions = new QHBoxLayout();
  actions->addStretch(1);
  applyButton_ = new QPushButton(QStringLiteral("Apply"), this);
  applyButton_->setObjectName(
      QStringLiteral("inverseMixedTargetApplyButton"));
  auto* cancelButton = new QPushButton(QStringLiteral("Cancel"), this);
  cancelButton->setObjectName(
      QStringLiteral("inverseMixedTargetCancelButton"));
  actions->addWidget(applyButton_);
  actions->addWidget(cancelButton);
  layout->addLayout(actions);

  connect(table_, &QTableWidget::itemChanged, this,
          [this]() { validationLabel_->clear(); });
  connect(applyButton_, &QPushButton::clicked, this,
          [this]() { onApply(); });
  connect(cancelButton, &QPushButton::clicked, this,
          [this]() { reject(); });
}

void InverseMixedTargetDialog::setApplyCallback(ApplyCallback callback) {
  applyCallback_ = std::move(callback);
}

Result<InverseTargetDistribution>
InverseMixedTargetDialog::collectTarget() const {
  InverseTargetDistribution target = fullTarget_;
  for (std::size_t rowIndex = 0; rowIndex < displayedIndices_.size();
       ++rowIndex) {
    const std::size_t fullIndex = displayedIndices_[rowIndex];
    const int row = static_cast<int>(rowIndex);
    QTableWidgetItem* qItem = table_->item(row, 1);
    double q = 0.0;
    if (qItem == nullptr || !parseNumber(qItem->text(), q)) {
      return Result<InverseTargetDistribution>::fail(Error::make(
          ErrorCategory::invalidArgument, "gui.invalidTarget",
          "All target Q cells must be finite numbers.", "inverse.target"));
    }
    target.points[fullIndex].incompressibleVelocityRatio = q;
  }
  return Result<InverseTargetDistribution>::ok(std::move(target));
}

void InverseMixedTargetDialog::onApply() {
  const Result<InverseTargetDistribution> target = collectTarget();
  if (target.isErr()) {
    validationLabel_->setText(
        QString::fromStdString(target.error().message));
    return;
  }
  if (applyCallback_) {
    const Result<void> applied = applyCallback_(target.value());
    if (applied.isErr()) {
      validationLabel_->setText(
          QString::fromStdString(applied.error().message));
      return;
    }
  }
  accept();
}

InversePerturbDialog::InversePerturbDialog(QWidget* parent)
    : QDialog(parent) {
  setWindowTitle(QStringLiteral("Perturb and Execute"));
  setModal(true);
  resize(420, 230);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(8, 8, 8, 8);
  layout->setSpacing(6);
  auto* form = new QFormLayout();
  indexEdit_ = new QSpinBox(this);
  indexEdit_->setObjectName(QStringLiteral("inversePerturbIndex"));
  indexEdit_->setRange(0, 1000000);
  indexEdit_->setToolTip(
      QStringLiteral("Coefficient index in the public 0-based API."));
  realEdit_ = new QLineEdit(QStringLiteral("0"), this);
  realEdit_->setObjectName(QStringLiteral("inversePerturbReal"));
  imaginaryEdit_ = new QLineEdit(QStringLiteral("0"), this);
  imaginaryEdit_->setObjectName(
      QStringLiteral("inversePerturbImaginary"));
  form->addRow(QStringLiteral("Coefficient index (0-based)"),
               indexEdit_);
  form->addRow(QStringLiteral("Real increment"), realEdit_);
  form->addRow(QStringLiteral("Imaginary increment"),
               imaginaryEdit_);
  layout->addLayout(form);

  validationLabel_ = new QLabel(this);
  validationLabel_->setObjectName(
      QStringLiteral("inversePerturbValidationLabel"));
  validationLabel_->setWordWrap(true);
  validationLabel_->setStyleSheet(QStringLiteral("color: #b00020;"));
  layout->addWidget(validationLabel_);

  auto* actions = new QHBoxLayout();
  actions->addStretch(1);
  applyButton_ = new QPushButton(QStringLiteral("Apply"), this);
  applyButton_->setObjectName(
      QStringLiteral("inversePerturbApplyButton"));
  auto* cancelButton = new QPushButton(QStringLiteral("Cancel"), this);
  cancelButton->setObjectName(
      QStringLiteral("inversePerturbCancelButton"));
  actions->addWidget(applyButton_);
  actions->addWidget(cancelButton);
  layout->addLayout(actions);

  connect(applyButton_, &QPushButton::clicked, this,
          [this]() { onApply(); });
  connect(cancelButton, &QPushButton::clicked, this,
          [this]() { reject(); });
}

void InversePerturbDialog::setRequest(
    const InversePerturbRequest& request) {
  indexEdit_->setValue(static_cast<int>(std::min<std::size_t>(
      request.modeIndex, 1000000)));
  realEdit_->setText(formatNumber(request.realIncrement));
  imaginaryEdit_->setText(formatNumber(request.imaginaryIncrement));
}

Result<InversePerturbRequest> InversePerturbDialog::request() const {
  InversePerturbRequest request;
  request.modeIndex = static_cast<std::size_t>(indexEdit_->value());
  if (!parseNumber(realEdit_->text(), request.realIncrement) ||
      !parseNumber(imaginaryEdit_->text(),
                   request.imaginaryIncrement)) {
    return Result<InversePerturbRequest>::fail(Error::make(
        ErrorCategory::invalidArgument, "gui.invalidPerturbation",
        "Real and imaginary increments must be finite numbers.",
        "inverse.perturb"));
  }
  return Result<InversePerturbRequest>::ok(request);
}

void InversePerturbDialog::onApply() {
  const Result<InversePerturbRequest> value = request();
  if (value.isErr()) {
    validationLabel_->setText(
        QString::fromStdString(value.error().message));
    return;
  }
  accept();
}

InverseSegmentDialog::InverseSegmentDialog(std::size_t pointCount,
                                           QWidget* parent)
    : QDialog(parent), pointCount_(pointCount) {
  setWindowTitle(QStringLiteral("Smoothing Segment"));
  setModal(true);
  resize(380, 200);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(8, 8, 8, 8);
  layout->setSpacing(6);
  auto* intro = new QLabel(
      QStringLiteral(
          "Smoothing target segment on the Full Inverse target grid "
          "(0-based inclusive indices)."),
      this);
  intro->setWordWrap(true);
  layout->addWidget(intro);

  auto* form = new QFormLayout();
  firstEdit_ = new QSpinBox(this);
  firstEdit_->setObjectName(QStringLiteral("inverseSegmentFirst"));
  lastEdit_ = new QSpinBox(this);
  lastEdit_->setObjectName(QStringLiteral("inverseSegmentLast"));
  const int maximum =
      pointCount_ == 0 ? 0 : static_cast<int>(pointCount_ - 1);
  firstEdit_->setRange(0, maximum);
  lastEdit_->setRange(0, maximum);
  form->addRow(QStringLiteral("First index (0-based inclusive)"),
               firstEdit_);
  form->addRow(QStringLiteral("Last index (0-based inclusive)"),
               lastEdit_);
  layout->addLayout(form);

  validationLabel_ = new QLabel(this);
  validationLabel_->setObjectName(
      QStringLiteral("inverseSegmentValidationLabel"));
  validationLabel_->setWordWrap(true);
  validationLabel_->setStyleSheet(QStringLiteral("color: #b00020;"));
  layout->addWidget(validationLabel_);

  auto* actions = new QHBoxLayout();
  actions->addStretch(1);
  applyButton_ = new QPushButton(QStringLiteral("Apply"), this);
  applyButton_->setObjectName(
      QStringLiteral("inverseSegmentApplyButton"));
  auto* cancelButton = new QPushButton(QStringLiteral("Cancel"), this);
  cancelButton->setObjectName(
      QStringLiteral("inverseSegmentCancelButton"));
  actions->addWidget(applyButton_);
  actions->addWidget(cancelButton);
  layout->addLayout(actions);

  connect(applyButton_, &QPushButton::clicked, this,
          [this]() { onApply(); });
  connect(cancelButton, &QPushButton::clicked, this,
          [this]() { reject(); });
}

void InverseSegmentDialog::setSegment(
    const InverseTargetSegment& segment) {
  firstEdit_->setValue(static_cast<int>(segment.firstIndex));
  lastEdit_->setValue(static_cast<int>(segment.lastIndex));
}

void InverseSegmentDialog::setApplyCallback(ApplyCallback callback) {
  applyCallback_ = std::move(callback);
}

Result<InverseTargetSegment> InverseSegmentDialog::segment() const {
  const std::size_t first =
      static_cast<std::size_t>(firstEdit_->value());
  const std::size_t last =
      static_cast<std::size_t>(lastEdit_->value());
  if (pointCount_ == 0 || first >= last || last >= pointCount_) {
    return Result<InverseTargetSegment>::fail(Error::make(
        ErrorCategory::invalidArgument, "gui.invalidSegment",
        "Segment bounds must be distinct and inside the target grid.",
        "inverse.segment"));
  }
  return Result<InverseTargetSegment>::ok(
      InverseTargetSegment{first, last});
}

void InverseSegmentDialog::onApply() {
  const Result<InverseTargetSegment> value = segment();
  if (value.isErr()) {
    validationLabel_->setText(
        QString::fromStdString(value.error().message));
    return;
  }
  if (applyCallback_) {
    const Result<void> applied = applyCallback_(value.value());
    if (applied.isErr()) {
      validationLabel_->setText(
          QString::fromStdString(applied.error().message));
      return;
    }
  }
  accept();
}

InverseSpectrumDialog::InverseSpectrumDialog(
    const std::vector<FullInverseCoefficientRow>& rows, QWidget* parent)
    : QDialog(parent) {
  setWindowTitle(QStringLiteral("Coefficient Overview"));
  setModal(true);
  resize(620, 480);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(8, 8, 8, 8);
  layout->setSpacing(6);
  auto* intro = new QLabel(
      QStringLiteral(
          "Read-only DUMP coefficient spectrum. Values are mapping "
          "coefficients, not target Q."),
      this);
  intro->setWordWrap(true);
  layout->addWidget(intro);

  table_ = new QTableWidget(static_cast<int>(rows.size()), 5, this);
  table_->setObjectName(QStringLiteral("inverseSpectrumTable"));
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table_->setHorizontalHeaderLabels(
      {QStringLiteral("Mode"), QStringLiteral("Cn real"),
       QStringLiteral("Cn imaginary"), QStringLiteral("PIQ real"),
       QStringLiteral("PIQ imaginary")});
  table_->horizontalHeader()->setSectionResizeMode(
      QHeaderView::Stretch);
  table_->verticalHeader()->setVisible(false);
  for (std::size_t index = 0; index < rows.size(); ++index) {
    const auto& row = rows[index];
    const int tableRow = static_cast<int>(index);
    table_->setItem(tableRow, 0,
                    new QTableWidgetItem(
                        QString::number(row.mode)));
    table_->setItem(tableRow, 1,
                    new QTableWidgetItem(formatNumber(row.cnReal)));
    table_->setItem(tableRow, 2,
                    new QTableWidgetItem(formatNumber(row.cnImag)));
    table_->setItem(tableRow, 3,
                    new QTableWidgetItem(formatNumber(row.piqReal)));
    table_->setItem(tableRow, 4,
                    new QTableWidgetItem(formatNumber(row.piqImag)));
  }
  layout->addWidget(table_, 1);

  auto* actions = new QHBoxLayout();
  actions->addStretch(1);
  auto* closeButton = new QPushButton(QStringLiteral("Close"), this);
  closeButton->setObjectName(
      QStringLiteral("inverseSpectrumCloseButton"));
  actions->addWidget(closeButton);
  layout->addLayout(actions);
  connect(closeButton, &QPushButton::clicked, this,
          [this]() { accept(); });
}

}  // namespace xfoil::gui

// End: src/gui/InverseDesignDialogs.cpp
