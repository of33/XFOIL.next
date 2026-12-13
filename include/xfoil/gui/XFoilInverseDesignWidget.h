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

#include <QString>
#include <QWidget>

#include "xfoil/AnalysisData.h"
#include "xfoil/Result.h"
#include "xfoil/SessionOptions.h"
#include "xfoil/geometry/AirfoilGeometry.h"
#include "xfoil/gui/Export.h"

class QShowEvent;

namespace xfoil {

struct InverseCpConversionContext;
struct InverseCpTarget;

}  // namespace xfoil

namespace xfoil::gui {

enum class InverseDesignMode { fullInverse, mixedInverse };

// Initial Full target choice for an Analysis-Cp transfer. The default keeps
// the workspace's own initialized source Qspec (exact reproduction); the
// transferred variant converts the supplied Cp and uses it as the design
// target, leaving the current Qspec untouched.
enum class InverseFullInitialTarget { currentQspec, transferredCp };

// Owning host setup for both inverse design modes. The same source geometry
// and paneling are adopted by both workspaces; the Mixed Inverse additionally
// needs its angle of attack. No target distribution, session, file path or
// callback is part of the setup.
struct InverseDesignWorkflowSetup {
  geometry::AirfoilGeometry geometry;
  PanelingOptions paneling;
  double mixedInverseAlphaDegrees{};
  // Optional operating alpha used to initialize the Full Inverse operating
  // state so its current/target Cp reflects the adopted Analysis point. It is
  // set only by the Analysis transfer; the Geometry/Camber setup dialog alpha
  // stays Mixed-only.
  std::optional<double> fullInverseOperatingAlphaDegrees;
  // Initial Full target choice for an Analysis-Cp transfer. Ignored by
  // Geometry/Camber setups, which have no Analysis Cp.
  InverseFullInitialTarget fullInitialTarget{
      InverseFullInitialTarget::currentQspec};
  // Explicit Cp conversion Mach number. The host supplies it; it is not
  // inferred from an analysis configuration or a hidden default.
  double cpConversionMachNumber{};
};

// Owning result value for host transfers. It is produced only by a real
// execute result of the active mode; it is never a source or working
// geometry fallback.
enum class InverseWorkflowResultStatus { notRun, converged, notConverged };

struct InverseWorkflowResultSnapshot {
  InverseDesignMode mode{InverseDesignMode::fullInverse};
  geometry::AirfoilGeometry geometry;
  InverseWorkflowResultStatus status{InverseWorkflowResultStatus::notRun};
  std::size_t iterations{};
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

  // Adopts the setup and seeds the Full Inverse operating state from one
  // owning Analysis surface distribution (the selected operating point). The
  // transferred Cp is validated against the workspace stagnation anchor; the
  // workspace's own initialized source Qspec becomes the initial design
  // target, so an unchanged Cp reproduces the source geometry exactly
  // (Current == Target, clean checkpoint). No execute or draft application is
  // performed.
  [[nodiscard]]
  Result<void> applySetupWithAnalysisCp(
      InverseDesignWorkflowSetup setup,
      const SurfaceDistribution& distribution);

  [[nodiscard]]
  bool hasGeometry() const noexcept;

  [[nodiscard]]
  std::optional<geometry::AirfoilGeometry> sourceGeometry() const;

  [[nodiscard]]
  std::optional<double> cpMachNumber() const;

  [[nodiscard]]
  bool hasLocalCpDraft() const noexcept;

  [[nodiscard]]
  InverseDesignMode currentMode() const noexcept;

  // Host-owned transfer action container for the active mode page.
  [[nodiscard]] QWidget* transferActionHost() const;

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

  [[nodiscard]]
  bool isBusy() const noexcept;

  [[nodiscard]]
  bool activeModeHasResult() const noexcept;

  // Owning active-mode execute result. Returns nullopt when the active mode
  // has no real execute result; source/working geometry is never returned.
  [[nodiscard]]
  std::optional<InverseWorkflowResultSnapshot> activeExecuteResult() const;

  // Marks only the active mode clean after a successful host transfer.
  Result<void> markActiveModeTransferredClean();

  // Opens the Full cp editor with a host-supplied owning Cp target. The
  // widget setup Mach must match the explicit context; the workspace is not
  // changed until the user applies the draft.
  [[nodiscard]]
  Result<void> openFullCpDraftFromExternalTarget(
      const InverseCpTarget& target,
      const InverseCpConversionContext& context,
      const QString& originHint = {});

  // Stores an owning Cp target as the local Selected-region editing basis.
  // No workspace target/segment, no dirty state and no worker operation is
  // touched until the user applies a selected region.
  [[nodiscard]]
  Result<void> setSelectedCpEditingBasis(
      const InverseCpTarget& target,
      const InverseCpConversionContext& context,
      const QString& originHint = {});

  // Converts an owning Analysis surface distribution (TE-upper -> LE ->
  // TE-lower) and opens it in the active Cp Design mode. Full mode opens the
  // local editor as a baseline; Selected mode stores only a local editing
  // basis. The widget setup Mach must match the explicit Analysis Mach. No
  // workspace target/segment, no dirty state, no execute and no automatic
  // apply is touched.
  [[nodiscard]]
  Result<void> openAnalysisCpTarget(
      const SurfaceDistribution& distribution,
      double machNumber);

  // Discards external Full/Selected Cp draft inputs without touching the
  // workspaces.
  void clearExternalCpDrafts();

  // Drops local Full Cp editing drafts and Selected-region bases without
  // touching either workspace target. Used by the host before replacing the
  // Cp basis with a different Analysis operating point.
  void cancelLocalCpDrafts();

 signals:
  void statusMessageChanged(const QString& message);
  void errorOccurred(const QString& message);
  void busyChanged(bool busy);
  void createCpTargetFromAnalysisRequested();
  void headerHostChanged();

 protected:
  void showEvent(QShowEvent* event) override;
  bool eventFilter(QObject* watched, QEvent* event) override;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace xfoil::gui

// End: include/xfoil/gui/XFoilInverseDesignWidget.h
