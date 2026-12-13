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

// File: include/xfoil/gui/XFoilGeometryDesignWidget.h
// Public embeddable geometry-design shell. GDES-5 exposes owning geometry
// adoption, workspace state queries, source reset, name editing and the
// canonical GDES operation/report workflow. The widget owns one worker thread
// and one canonical GeometryDesignWorkspace in that thread. It performs no
// file, analysis or MainWindow transfer I/O.

#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include <QString>
#include <QWidget>

#include "xfoil/GeometryDesignWorkspace.h"
#include "xfoil/Result.h"
#include "xfoil/geometry/AirfoilGeometry.h"
#include "xfoil/gui/Export.h"

class QShowEvent;

namespace xfoil::gui {

class XFOIL_GUI_API XFoilGeometryDesignWidget : public QWidget {
  Q_OBJECT

 public:
  explicit XFoilGeometryDesignWidget(QWidget* parent = nullptr);
  ~XFoilGeometryDesignWidget() override;

  XFoilGeometryDesignWidget(const XFoilGeometryDesignWidget&) = delete;
  XFoilGeometryDesignWidget& operator=(const XFoilGeometryDesignWidget&) =
      delete;
  XFoilGeometryDesignWidget(XFoilGeometryDesignWidget&&) = delete;
  XFoilGeometryDesignWidget& operator=(XFoilGeometryDesignWidget&&) = delete;

  // Takes an owning copy and adopts it through the worker-owned workspace.
  // On success source and working geometry are equal. The caller may destroy
  // or mutate its value afterwards. Failed adoption or a busy widget leaves
  // the complete widget state unchanged.
  [[nodiscard]]
  Result<void> setGeometry(geometry::AirfoilGeometry geometry);

  [[nodiscard]]
  bool hasGeometry() const noexcept;

  // Host-owned transfer action container in the compact workspace header.
  [[nodiscard]] QWidget* transferActionHost() const;

  [[nodiscard]]
  std::optional<geometry::AirfoilGeometry> geometry() const;

  [[nodiscard]]
  GeometryDesignOutput output() const;

  [[nodiscard]]
  bool isDirty() const noexcept;

  // True while one worker mutation or report is active. The host must not
  // transfer a geometry snapshot while the workspace is busy.
  [[nodiscard]]
  bool isBusy() const noexcept;

  // Clears the dirty flag after the host has successfully transferred the
  // current output. Geometry, source, name, hinge metadata and reports remain
  // unchanged. A rejected or failed transfer must not call this method.
  [[nodiscard]]
  Result<void> markTransferredClean();

  // Programmatic NAME/NINC/NDEC passthrough matching the name editor. A
  // success changes only the working name and leaves source coordinates
  // unchanged; the name difference is part of the dirty state.
  [[nodiscard]]
  Result<void> setName(std::string_view name);
  [[nodiscard]]
  Result<void> incrementNameVersion();
  [[nodiscard]]
  Result<void> decrementNameVersion();

  // Restores the working geometry from the source through the existing
  // GeometryDesignWorkspace::resetToSource() contract. It starts no operation,
  // report or dialog. All reports are cleared.
  [[nodiscard]]
  Result<void> resetToSource();

  // View-only source-airfoil overlay option. This never changes the
  // workspace, dirty state or source geometry.
  void setShowSourceAirfoil(bool visible);
  [[nodiscard]]
  bool showSourceAirfoil() const;

  // Last operation/status text. Hosts normally display this through
  // statusMessageChanged() in their own status area.
  [[nodiscard]]
  QString statusMessage() const;

 signals:
  void statusMessageChanged(const QString& message);

 protected:
  void showEvent(QShowEvent* event) override;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace xfoil::gui

// End: include/xfoil/gui/XFoilGeometryDesignWidget.h
