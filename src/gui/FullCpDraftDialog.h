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

// File: src/gui/FullCpDraftDialog.h
// Local modal numeric editor for the Full-profile Cp draft. The dialog owns a
// transient table copy and only returns validated user nodes; it never touches
// a workspace or the worker.

#pragma once

#include <cstddef>
#include <vector>

#include <QDialog>

#include "model/FullCpDraft.h"

class QLabel;
class QPushButton;
class QTableWidget;

namespace xfoil::gui {

class FullCpDraftDialog : public QDialog {
 public:
  explicit FullCpDraftDialog(const FullCpDraft& draft,
                             QWidget* parent = nullptr);
  ~FullCpDraftDialog() override;

  FullCpDraftDialog(const FullCpDraftDialog&) = delete;
  FullCpDraftDialog& operator=(const FullCpDraftDialog&) = delete;

  [[nodiscard]]
  std::vector<FullCpDraftNode> upperNodes() const {
    return upperNodes_;
  }
  [[nodiscard]]
  std::vector<FullCpDraftNode> lowerNodes() const {
    return lowerNodes_;
  }

  [[nodiscard]]
  QTableWidget* upperTable() const noexcept {
    return upperTable_;
  }
  [[nodiscard]]
  QTableWidget* lowerTable() const noexcept {
    return lowerTable_;
  }
  [[nodiscard]]
  QPushButton* addButton() const noexcept {
    return addButton_;
  }
  [[nodiscard]]
  QPushButton* deleteButton() const noexcept {
    return deleteButton_;
  }
  [[nodiscard]]
  QPushButton* sortButton() const noexcept {
    return sortButton_;
  }
  [[nodiscard]]
  QPushButton* applyButton() const noexcept {
    return applyButton_;
  }
  [[nodiscard]]
  QPushButton* cancelButton() const noexcept {
    return cancelButton_;
  }
  [[nodiscard]]
  QLabel* errorLabel() const noexcept {
    return errorLabel_;
  }

 private:
  void buildTable(QTableWidget* table, InverseCpSide side,
                  const std::vector<FullCpDraftAnchor>& anchors,
                  const std::vector<FullCpDraftNode>& nodes);
  void addRow(QTableWidget* table, InverseCpSide side);
  void deleteSelected(QTableWidget* table);
  void sortRows(QTableWidget* table);
  void apply();

  FullCpDraft draft_;
  QTableWidget* upperTable_{};
  QTableWidget* lowerTable_{};
  QPushButton* addButton_{};
  QPushButton* deleteButton_{};
  QPushButton* sortButton_{};
  QPushButton* applyButton_{};
  QPushButton* cancelButton_{};
  QLabel* errorLabel_{};
  QTableWidget* activeTable_{};
  std::vector<FullCpDraftNode> upperNodes_;
  std::vector<FullCpDraftNode> lowerNodes_;
};

}  // namespace xfoil::gui

// End: src/gui/FullCpDraftDialog.h
