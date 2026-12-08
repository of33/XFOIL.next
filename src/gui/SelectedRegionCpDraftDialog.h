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

// File: src/gui/SelectedRegionCpDraftDialog.h
// Local modal numeric editor for one Selected-region Cp draft. The dialog owns
// a transient table copy and only returns validated user nodes; it never
// touches a workspace or the worker.

#pragma once

#include <cstddef>
#include <vector>

#include <QDialog>

#include "model/SelectedRegionCpDraft.h"

class QLabel;
class QPushButton;
class QTableWidget;

namespace xfoil::gui {

class SelectedRegionCpDraftDialog : public QDialog {
 public:
  explicit SelectedRegionCpDraftDialog(
      const SelectedRegionCpDraft& draft, QWidget* parent = nullptr);
  ~SelectedRegionCpDraftDialog() override;

  SelectedRegionCpDraftDialog(const SelectedRegionCpDraftDialog&) = delete;
  SelectedRegionCpDraftDialog& operator=(const SelectedRegionCpDraftDialog&) =
      delete;

  [[nodiscard]]
  std::vector<SelectedRegionCpNode> userNodes() const {
    return userNodes_;
  }

  [[nodiscard]]
  QTableWidget* table() const noexcept {
    return table_;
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
  void buildTable();
  void addRow();
  void deleteSelected();
  void sortRows();
  void apply();

  SelectedRegionCpDraft draft_;
  QTableWidget* table_{};
  QPushButton* addButton_{};
  QPushButton* deleteButton_{};
  QPushButton* sortButton_{};
  QPushButton* applyButton_{};
  QPushButton* cancelButton_{};
  QLabel* errorLabel_{};
  std::vector<SelectedRegionCpNode> userNodes_;
};

}  // namespace xfoil::gui

// End: src/gui/SelectedRegionCpDraftDialog.h
