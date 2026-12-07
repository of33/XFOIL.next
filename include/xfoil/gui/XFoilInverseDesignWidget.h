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

// File: include/xfoil/gui/XFoilInverseDesignWidget.h
// Embeddable Inverse Design workspace widget. It owns one Full Inverse
// (MDES) and one Mixed Inverse (QDES) workspace and presents their read-only
// source geometry, Q distribution and Target-minus-Current difference. The
// widget does not expose workspaces, file I/O, sessions or worker controls.

#pragma once

#include <memory>
#include <optional>

#include <QWidget>

#include "xfoil/Result.h"
#include "xfoil/SessionOptions.h"
#include "xfoil/geometry/AirfoilGeometry.h"
#include "xfoil/gui/Export.h"

class QShowEvent;

namespace xfoil::gui {

enum class InverseDesignMode { fullInverse, mixedInverse };

// Owning host setup for both inverse design modes. The same source geometry
// and paneling are adopted by both workspaces; the Mixed Inverse additionally
// needs its angle of attack. No target distribution, session, file path or
// callback is part of the setup.
struct InverseDesignWorkflowSetup {
  geometry::AirfoilGeometry geometry;
  PanelingOptions paneling;
  double mixedInverseAlphaDegrees{};
  // Explicit Cp conversion Mach number. The host supplies it; it is not
  // inferred from an analysis configuration or a hidden default.
  double cpConversionMachNumber{};
};

class XFOIL_GUI_API XFoilInverseDesignWidget : public QWidget {
  Q_OBJECT

 public:
  explicit XFoilInverseDesignWidget(QWidget* parent = nullptr);
  ~XFoilInverseDesignWidget() override;

  XFoilInverseDesignWidget(const XFoilInverseDesignWidget&) = delete;
  XFoilInverseDesignWidget& operator=(const XFoilInverseDesignWidget&) =
      delete;

  // Adopts the setup atomically in both workspaces. If either adoption
  // fails, the previous setup and all workspace state remain unchanged.
  Result<void> applySetup(InverseDesignWorkflowSetup setup);

  [[nodiscard]]
  bool hasGeometry() const noexcept;

  [[nodiscard]]
  InverseDesignMode currentMode() const noexcept;

  void setCurrentMode(InverseDesignMode mode);

  // Dirty state of the active mode.
  [[nodiscard]]
  bool isDirty() const noexcept;

  [[nodiscard]]
  bool fullInverseDirty() const noexcept;
  [[nodiscard]]
  bool mixedInverseDirty() const noexcept;

  // Output/result geometry of the active mode, when available. Full Inverse
  // returns the result geometry if one exists, otherwise the source; Mixed
  // Inverse returns its working geometry.
  [[nodiscard]]
  std::optional<geometry::AirfoilGeometry> activeOutputGeometry() const;

  // Resets only the active mode to its adopted source geometry.
  Result<void> resetActiveModeToSource();

  // View-only source-airfoil overlay. It never changes a workspace.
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

// End: include/xfoil/gui/XFoilInverseDesignWidget.h
