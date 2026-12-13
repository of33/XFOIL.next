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

// File: src/gui/CamberValuesDialog.h
// Internal read-only value viewer for Added Camber and Added Loading. It owns
// only the values passed to it and never touches a workspace, file or GUI
// edit state.

#pragma once

#include <optional>
#include <vector>

#include <QDialog>

#include "xfoil/CamberDesignWorkspace.h"

class QLabel;
class QTableWidget;

namespace xfoil::gui {

class CamberValuesDialog : public QDialog {
 public:
  enum class Kind { addedCamber, addedLoading };

  explicit CamberValuesDialog(Kind kind, QWidget* parent = nullptr);
  ~CamberValuesDialog() override;

  CamberValuesDialog(const CamberValuesDialog&) = delete;
  CamberValuesDialog& operator=(const CamberValuesDialog&) = delete;

  void setAddedCamberValues(const std::vector<AddedCamberPoint>& points,
                            bool draft);
  void setLoadingValues(const std::vector<AddedLoadingPoint>& points,
                        const std::optional<AddedLoadingSummary>& summary,
                        bool draft);

  [[nodiscard]]
  Kind kind() const noexcept {
    return kind_;
  }

  [[nodiscard]]
  QTableWidget* table() const noexcept {
    return table_;
  }

  [[nodiscard]]
  QLabel* statusLabel() const noexcept {
    return statusLabel_;
  }

  [[nodiscard]]
  QLabel* summaryLabel() const noexcept {
    return summaryLabel_;
  }

 private:
  void setStatus(bool draft);
  void setEmptyState();
  void applySummary(const std::optional<AddedLoadingSummary>& summary);

  Kind kind_{Kind::addedCamber};
  QTableWidget* table_{};
  QLabel* statusLabel_{};
  QLabel* summaryLabel_{};
};

}  // namespace xfoil::gui

// End: src/gui/CamberValuesDialog.h
