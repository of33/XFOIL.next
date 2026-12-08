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

// File: src/gui/InverseDesignDialogs.h
// Modal, owner-local Inverse Design drafts. Dialogs never touch a workspace;
// they validate an owning draft and hand it back through a callback.

#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <vector>

#include <QDialog>

#include "xfoil/FullInverseDesignWorkspace.h"
#include "xfoil/MixedInverseDesignWorkspace.h"
#include "xfoil/InverseDesignData.h"
#include "xfoil/Result.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;

namespace xfoil::gui {

struct InversePerturbRequest {
  std::size_t modeIndex{};
  double realIncrement{};
  double imaginaryIncrement{};
};

struct InverseOperatingSpecification {
  InverseOperatingSpecificationKind kind{
      InverseOperatingSpecificationKind::alpha};
  std::vector<double> values;
};

class InverseOperatingDialog : public QDialog {
 public:
  explicit InverseOperatingDialog(
      const FullInverseDesignDefinition& definition,
      QWidget* parent = nullptr);

  [[nodiscard]]
  Result<InverseOperatingSpecification> specification() const;

  [[nodiscard]]
  QComboBox* kindCombo() const noexcept {
    return kindCombo_;
  }
  [[nodiscard]]
  QTableWidget* valuesTable() const noexcept {
    return valuesTable_;
  }
  [[nodiscard]]
  QPushButton* addValueButton() const noexcept {
    return addValueButton_;
  }
  [[nodiscard]]
  QPushButton* deleteValueButton() const noexcept {
    return deleteValueButton_;
  }
  [[nodiscard]]
  QPushButton* applyButton() const noexcept {
    return applyButton_;
  }
  [[nodiscard]]
  QLabel* validationLabel() const noexcept {
    return validationLabel_;
  }

 private:
  void addValue();
  void deleteValue();
  void updateValueHeader();
  void onApply();

  QComboBox* kindCombo_{};
  QTableWidget* valuesTable_{};
  QPushButton* addValueButton_{};
  QPushButton* deleteValueButton_{};
  QPushButton* applyButton_{};
  QLabel* validationLabel_{};
};

class InverseCpRegionDialog : public QDialog {
 public:
  using MappingCallback = std::function<
      Result<MixedInverseCpRegionMapping>(const InverseCpRegion&)>;

  explicit InverseCpRegionDialog(const InverseCpRegion& initial,
                                 QWidget* parent = nullptr);

  void setMappingCallback(MappingCallback callback);
  [[nodiscard]]
  Result<InverseCpRegion> region() const;
  [[nodiscard]]
  Result<MixedInverseCpRegionMapping> mapping() const;

  [[nodiscard]]
  QComboBox* sideCombo() const noexcept {
    return sideCombo_;
  }
  [[nodiscard]]
  QLineEdit* startEdit() const noexcept {
    return startEdit_;
  }
  [[nodiscard]]
  QLineEdit* endEdit() const noexcept {
    return endEdit_;
  }
  [[nodiscard]]
  QLabel* resolvedStartLabel() const noexcept {
    return resolvedStartLabel_;
  }
  [[nodiscard]]
  QLabel* resolvedEndLabel() const noexcept {
    return resolvedEndLabel_;
  }
  [[nodiscard]]
  QLabel* firstIndexLabel() const noexcept {
    return firstIndexLabel_;
  }
  [[nodiscard]]
  QLabel* lastIndexLabel() const noexcept {
    return lastIndexLabel_;
  }
  [[nodiscard]]
  QPushButton* applyButton() const noexcept {
    return applyButton_;
  }
  [[nodiscard]]
  QLabel* validationLabel() const noexcept {
    return validationLabel_;
  }

 private:
  void onApply();
  void updateMappingLabels();

  QComboBox* sideCombo_{};
  QLineEdit* startEdit_{};
  QLineEdit* endEdit_{};
  QLabel* resolvedStartLabel_{};
  QLabel* resolvedEndLabel_{};
  QLabel* firstIndexLabel_{};
  QLabel* lastIndexLabel_{};
  QLabel* validationLabel_{};
  QPushButton* applyButton_{};
  std::optional<MixedInverseCpRegionMapping> mapping_;
  MappingCallback mappingCallback_;
};

class InverseTargetDialog : public QDialog {
 public:
  using ApplyCallback =
      std::function<Result<void>(const FullInverseDesignDefinition&)>;

  explicit InverseTargetDialog(
      const FullInverseDesignDefinition& definition,
      QWidget* parent = nullptr);

  void setApplyCallback(ApplyCallback callback);
  [[nodiscard]]
  Result<FullInverseDesignDefinition> collectDefinition() const;

  [[nodiscard]]
  QTableWidget* table() const noexcept {
    return table_;
  }
  [[nodiscard]]
  QTableWidget* valuesTable() const noexcept {
    return valuesTable_;
  }
  [[nodiscard]]
  QComboBox* specCombo() const noexcept {
    return specCombo_;
  }
  [[nodiscard]]
  QPushButton* applyButton() const noexcept {
    return applyButton_;
  }
  [[nodiscard]]
  QLabel* validationLabel() const noexcept {
    return validationLabel_;
  }

 private:
  void addRow();
  void deleteRow();
  void sortRows();
  void addValue();
  void deleteValue();
  void updateValueHeader();
  void onApply();

  QTableWidget* table_{};
  QTableWidget* valuesTable_{};
  QComboBox* specCombo_{};
  QLabel* valueHeader_{};
  QLabel* kindNote_{};
  QLabel* validationLabel_{};
  QPushButton* addValueButton_{};
  QPushButton* deleteValueButton_{};
  QPushButton* applyButton_{};
  ApplyCallback applyCallback_;
};

class InverseMixedTargetDialog : public QDialog {
 public:
  using ApplyCallback =
      std::function<Result<void>(const InverseTargetDistribution&)>;

  explicit InverseMixedTargetDialog(
      const InverseTargetDistribution& target,
      std::optional<InverseTargetSegment> segment = std::nullopt,
      QWidget* parent = nullptr);

  void setApplyCallback(ApplyCallback callback);
  [[nodiscard]]
  Result<InverseTargetDistribution> collectTarget() const;

  [[nodiscard]]
  QTableWidget* table() const noexcept {
    return table_;
  }
  [[nodiscard]]
  QPushButton* applyButton() const noexcept {
    return applyButton_;
  }
  [[nodiscard]]
  QLabel* validationLabel() const noexcept {
    return validationLabel_;
  }

 private:
  void onApply();

  InverseTargetDistribution fullTarget_;
  std::vector<std::size_t> displayedIndices_;
  QTableWidget* table_{};
  QLabel* validationLabel_{};
  QPushButton* applyButton_{};
  ApplyCallback applyCallback_;
};

class InversePerturbDialog : public QDialog {
 public:
  explicit InversePerturbDialog(QWidget* parent = nullptr);

  void setRequest(const InversePerturbRequest& request);
  [[nodiscard]]
  Result<InversePerturbRequest> request() const;

  [[nodiscard]]
  QSpinBox* indexEdit() const noexcept {
    return indexEdit_;
  }
  [[nodiscard]]
  QLineEdit* realEdit() const noexcept {
    return realEdit_;
  }
  [[nodiscard]]
  QLineEdit* imaginaryEdit() const noexcept {
    return imaginaryEdit_;
  }
  [[nodiscard]]
  QPushButton* applyButton() const noexcept {
    return applyButton_;
  }
  [[nodiscard]]
  QLabel* validationLabel() const noexcept {
    return validationLabel_;
  }

 private:
  void onApply();

  QSpinBox* indexEdit_{};
  QLineEdit* realEdit_{};
  QLineEdit* imaginaryEdit_{};
  QLabel* validationLabel_{};
  QPushButton* applyButton_{};
};

class InverseSegmentDialog : public QDialog {
 public:
  using ApplyCallback =
      std::function<Result<void>(const InverseTargetSegment&)>;

  explicit InverseSegmentDialog(std::size_t pointCount,
                                QWidget* parent = nullptr);

  void setSegment(const InverseTargetSegment& segment);
  void setApplyCallback(ApplyCallback callback);
  [[nodiscard]]
  Result<InverseTargetSegment> segment() const;

  [[nodiscard]]
  QSpinBox* firstEdit() const noexcept {
    return firstEdit_;
  }
  [[nodiscard]]
  QSpinBox* lastEdit() const noexcept {
    return lastEdit_;
  }
  [[nodiscard]]
  QPushButton* applyButton() const noexcept {
    return applyButton_;
  }
  [[nodiscard]]
  QLabel* validationLabel() const noexcept {
    return validationLabel_;
  }

 private:
  void onApply();

  std::size_t pointCount_{};
  QSpinBox* firstEdit_{};
  QSpinBox* lastEdit_{};
  QLabel* validationLabel_{};
  QPushButton* applyButton_{};
  ApplyCallback applyCallback_;
};

class InverseSpectrumDialog : public QDialog {
 public:
  explicit InverseSpectrumDialog(
      const std::vector<FullInverseCoefficientRow>& rows,
      QWidget* parent = nullptr);

  [[nodiscard]]
  QTableWidget* table() const noexcept {
    return table_;
  }

 private:
  QTableWidget* table_{};
};

}  // namespace xfoil::gui

// End: src/gui/InverseDesignDialogs.h
