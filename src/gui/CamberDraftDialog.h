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

// File: src/gui/CamberDraftDialog.h
// Local modal draft editor for Added Camber or Added Loading points. The
// dialog owns only its table draft and never touches a workspace.

#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <vector>

#include <QDialog>

class QLabel;
class QPushButton;
class QTableWidget;

namespace xfoil::gui {

struct CamberDraftPoint {
  double x{0.0};
  double y{0.0};
};

class CamberDraftDialog : public QDialog {
 public:
  enum class Kind { addedCamber, addedLoading };

  explicit CamberDraftDialog(Kind kind, QWidget* parent = nullptr);
  ~CamberDraftDialog() override;

  CamberDraftDialog(const CamberDraftDialog&) = delete;
  CamberDraftDialog& operator=(const CamberDraftDialog&) = delete;

  void setInitialPoints(const std::vector<CamberDraftPoint>& points);
  void setApplyHandler(
      std::function<void(const std::vector<CamberDraftPoint>&)> handler);
  void setApplying(bool applying);
  void setApplyError(const QString& message);
  void clearApplyError();
  void setOriginHint(const QString& message);

  [[nodiscard]]
  std::optional<std::vector<CamberDraftPoint>> validatedPoints() const;

  [[nodiscard]]
  Kind kind() const noexcept {
    return kind_;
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
  QLabel* validationLabel() const noexcept {
    return validationLabel_;
  }

 private:
  void addRow();
  void deleteSelectedRows();
  void sortRows();
  void requestApply();
  void revalidate();
  void fillTable(const std::vector<CamberDraftPoint>& points);
  [[nodiscard]]
  bool collect(std::vector<CamberDraftPoint>& points,
               QString& error) const;
  [[nodiscard]]
  static bool parseCell(const QString& text, double& value);
  [[nodiscard]]
  static QString formatCell(double value);

  Kind kind_{Kind::addedCamber};
  QTableWidget* table_{};
  QPushButton* addButton_{};
  QPushButton* deleteButton_{};
  QPushButton* sortButton_{};
  QPushButton* applyButton_{};
  QPushButton* cancelButton_{};
  QLabel* validationLabel_{};
  QLabel* formulaLabel_{};
  QLabel* originLabel_{};
  std::function<void(const std::vector<CamberDraftPoint>&)> applyHandler_;
  std::optional<std::vector<CamberDraftPoint>> validated_;
  bool applying_{false};
  bool updatingTable_{false};
};

}  // namespace xfoil::gui

// End: src/gui/CamberDraftDialog.h
