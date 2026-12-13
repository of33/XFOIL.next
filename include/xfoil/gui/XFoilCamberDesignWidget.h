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

// File: include/xfoil/gui/XFoilCamberDesignWidget.h
// Public embeddable camber-design shell. CDES-6 exposes owning geometry
// adoption, worker-owned operations, local drafts, host-provided Analysis-Cp
// drafts, transfer clean checkpoints, workspace state queries, source reset
// and read-only Geometry, half-thickness/camber and staging plots. It performs
// no host transfer or file I/O itself.

#pragma once

#include <memory>
#include <optional>

#include <QString>
#include <QWidget>

#include "xfoil/CamberDesignWorkspace.h"
#include "xfoil/Result.h"
#include "xfoil/geometry/AirfoilGeometry.h"
#include "xfoil/gui/Export.h"

class QShowEvent;

namespace xfoil {
struct AddedLoadingDraft;
}

namespace xfoil::gui {

class XFOIL_GUI_API XFoilCamberDesignWidget : public QWidget {
  Q_OBJECT

 public:
  explicit XFoilCamberDesignWidget(QWidget* parent = nullptr);
  ~XFoilCamberDesignWidget() override;

  XFoilCamberDesignWidget(const XFoilCamberDesignWidget&) = delete;
  XFoilCamberDesignWidget& operator=(const XFoilCamberDesignWidget&) = delete;
  XFoilCamberDesignWidget(XFoilCamberDesignWidget&&) = delete;
  XFoilCamberDesignWidget& operator=(XFoilCamberDesignWidget&&) = delete;

  // Takes an owning copy and adopts it through the widget-owned
  // CamberDesignWorkspace. On success source and working geometry are equal
  // and the workspace is clean. The caller may destroy or mutate its value
  // afterwards. A failed adoption leaves the complete widget state unchanged.
  [[nodiscard]]
  Result<void> setGeometry(geometry::AirfoilGeometry geometry);

  [[nodiscard]]
  bool hasGeometry() const noexcept;

  // Host-owned transfer action container in the compact workspace header.
  [[nodiscard]] QWidget* transferActionHost() const;

  [[nodiscard]]
  std::optional<geometry::AirfoilGeometry> geometry() const;

  [[nodiscard]]
  CamberDesignOutput output() const;

  [[nodiscard]]
  bool isDirty() const noexcept;

  [[nodiscard]]
  bool hasStagedAddition() const noexcept;

  // True while one worker mutation is active. The host must not transfer or
  // mutate the widget state during a busy interval.
  [[nodiscard]]
  bool isBusy() const noexcept;

  // Last operation status for a host-owned status area.
  [[nodiscard]]
  QString statusMessage() const;

  // Host entry point for an already converted, owning Analysis-Cp draft.
  // The draft is local editor content: source, working geometry, staging,
  // reports and dirty state stay unchanged until the editor Apply path
  // starts the normal setAddedLoadingFromPoints worker job.
  [[nodiscard]]
  Result<void> openAddedLoadingDraft(
      const AddedLoadingDraft& draft,
      const QString& originHint = {});

  // Clears the dirty checkpoint after a host transfer succeeded. Source,
  // working geometry, staging, reports and plots are unchanged.
  [[nodiscard]]
  Result<void> markTransferredClean();

  // Restores the working geometry from the source through the existing
  // CamberDesignWorkspace::resetToSource() contract. It clears staged
  // Camber/Loading, refreshes the reports/plots and starts no dialog or
  // worker. View options and splitter positions are preserved.
  [[nodiscard]]
  Result<void> resetToSource();

  // View-only source-airfoil overlay option. This never changes the
  // workspace, dirty state or source geometry.
  void setShowSourceAirfoil(bool visible);
  [[nodiscard]]
  bool showSourceAirfoil() const;

 signals:
  // Emitted after every status change. The host displays this message in its
  // own status bar; the widget has no internal footer label.
  void statusMessageChanged(const QString& message);
  // Host request from the Added Loading group. The widget has no Analysis
  // pointer; the host owns selection, warnings and conversion.
  void createLoadingFromAnalysisRequested();
  void busyChanged(bool busy);

 protected:
  void showEvent(QShowEvent* event) override;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace xfoil::gui

// End: include/xfoil/gui/XFoilCamberDesignWidget.h
