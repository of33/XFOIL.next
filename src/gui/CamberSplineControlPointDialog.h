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

// File: src/gui/CamberSplineControlPointDialog.h
// Local modal numeric editor for the graphical Added-Camber and Added-Loading
// drafts. It owns a transient table copy and only commits through the
// supplied Apply handler.

#pragma once

#include <cstddef>
#include <functional>
#include <vector>

#include <QDialog>
#include <QString>

#include "xfoil/CamberDesignWorkspace.h"

class QLabel;
class QPushButton;
class QTableWidget;

namespace xfoil::gui {

class CamberSplineControlPointDialog : public QDialog {
 public:
  enum class Kind { addedCamber, addedLoading };

  using ApplyHandler = std::function<bool(
      const std::vector<AddedCamberPoint>& points, QString& error)>;
  using LoadingApplyHandler = std::function<bool(
      const std::vector<AddedLoadingPoint>& points, QString& error)>;

  explicit CamberSplineControlPointDialog(
      const std::vector<AddedCamberPoint>& points,
      const std::vector<bool>& lockedX, QWidget* parent = nullptr,
      bool seedless = false);
  explicit CamberSplineControlPointDialog(
      const std::vector<AddedLoadingPoint>& points,
      const std::vector<bool>& lockedX, Kind kind,
      QWidget* parent = nullptr, bool seedless = false);
  ~CamberSplineControlPointDialog() override;

  CamberSplineControlPointDialog(const CamberSplineControlPointDialog&) =
      delete;
  CamberSplineControlPointDialog& operator=(
      const CamberSplineControlPointDialog&) = delete;

  void setApplyHandler(ApplyHandler handler);
  void setLoadingApplyHandler(LoadingApplyHandler handler);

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
  QLabel* errorLabel() const noexcept {
    return errorLabel_;
  }

 private:
  struct Row {
    double x{};
    double y{};
    bool locked{false};
    bool endpoint{false};
  };

  void buildUi(const std::vector<Row>& rows);
  void fillRows(const std::vector<Row>& rows);
  void setRow(int row, double x, double y, bool locked, bool endpoint);
  void addRow();
  void deleteSelected();
  void sortRows();
  void requestApply();
  [[nodiscard]] bool collectRows(std::vector<Row>& rows,
                                 QString& error) const;
  [[nodiscard]] static bool parseCell(const QString& text, double& value);
  [[nodiscard]] static QString formatCell(double value);

  Kind kind_{Kind::addedCamber};
  bool seedless_{false};
  QTableWidget* table_{};
  QPushButton* addButton_{};
  QPushButton* deleteButton_{};
  QPushButton* sortButton_{};
  QPushButton* applyButton_{};
  QPushButton* cancelButton_{};
  QLabel* errorLabel_{};
  ApplyHandler applyHandler_;
  LoadingApplyHandler loadingApplyHandler_;
};

}  // namespace xfoil::gui

// End: src/gui/CamberSplineControlPointDialog.h
