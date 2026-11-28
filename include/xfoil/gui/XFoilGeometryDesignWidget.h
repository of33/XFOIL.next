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
// Public embeddable geometry-design shell. GDES-4 exposes only owning
// geometry adoption, workspace state queries, source reset and the source
// airfoil view option. It owns one GeometryDesignWorkspace, starts no
// operation, has no worker and performs no file or analysis I/O.

#pragma once

#include <memory>
#include <optional>
#include <string_view>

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

  // Takes an owning copy, adopts it into the widget-owned workspace and
  // leaves source and working geometry equal. The caller may destroy or
  // mutate its value afterwards. Failed adoption leaves the complete widget
  // state unchanged.
  [[nodiscard]]
  Result<void> setGeometry(geometry::AirfoilGeometry geometry);

  [[nodiscard]]
  bool hasGeometry() const noexcept;

  [[nodiscard]]
  std::optional<geometry::AirfoilGeometry> geometry() const;

  [[nodiscard]]
  GeometryDesignOutput output() const;

  [[nodiscard]]
  bool isDirty() const noexcept;

  // Programmatic NAME passthrough for host/test setup and later GDES-5.
  // GDES-4 adds no name editor or operation controls. A success makes the
  // workspace dirty until reset; the source geometry remains unchanged.
  [[nodiscard]]
  Result<void> setName(std::string_view name);

  // Restores the working geometry from the source through the existing
  // GeometryDesignWorkspace::resetToSource() contract. No dialog, operation,
  // worker or tab change is started.
  [[nodiscard]]
  Result<void> resetToSource();

  // View-only source-airfoil overlay option. This never changes the
  // workspace, dirty state or source geometry.
  void setShowSourceAirfoil(bool visible);
  [[nodiscard]]
  bool showSourceAirfoil() const;

 protected:
  void showEvent(QShowEvent* event) override;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace xfoil::gui

// End: include/xfoil/gui/XFoilGeometryDesignWidget.h
