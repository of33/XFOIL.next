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

// File: src/gui/worker/GuiGeometryDesignWorker.h
// Worker-owned canonical GDES workspace. Mutations and report calculations
// run on this worker and cross back to the widget as owning snapshots.

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include <QMetaType>
#include <QObject>

#include "xfoil/GeometryDesignWorkspace.h"
#include "xfoil/Result.h"
#include "xfoil/geometry/AirfoilGeometry.h"

namespace xfoil::gui {

enum class GeometryDesignOperationKind {
  symmetry,
  rotate,
  translate,
  scale,
  scaleTopBottomY,
  linearYScale,
  alignChordLine,
  normalizeToUnitChord,
  moveSurfaceNormals,
  trailingEdgeGap,
  leadingEdgeRadius,
  squareTrailingEdge,
  trailingEdgeCircle,
  scaleThicknessCamber,
  setThicknessCamberTargets,
  moveHighPoints,
  addCornerPoints,
  resplineArcLength,
  flap
};

struct GeometryDesignOperation {
  GeometryDesignOperationKind kind{GeometryDesignOperationKind::symmetry};
  double a{0.0};
  double b{0.0};
  double c{0.0};
  double d{0.0};
  int count{0};
  CaddSplineMode splineMode{CaddSplineMode::uniform};
  QuestionableInputPolicy policy{QuestionableInputPolicy::reject};
  bool flag{false};
  bool useRadians{false};
};

enum class GeometryDesignReportKind {
  centerPoint,
  bending,
  cornerAngles,
  curvature
};

struct GeometryDesignWorkerSnapshot {
  bool hasGeometry{false};
  geometry::AirfoilGeometry source;
  GeometryDesignOutput output;
  bool dirty{false};
  bool symmetry{false};
  std::size_t pointCount{0};
  std::string name;
  std::optional<GeometryDesignCangReport> cornerAngles;
  std::optional<GeometryDesignCurvatureReport> curvature;
};

struct GeometryDesignReportResult {
  GeometryDesignReportKind kind{GeometryDesignReportKind::centerPoint};
  std::optional<GeometryDesignCenterPointReport> centerPoint;
  std::optional<GeometryDesignBendingReport> bending;
  std::optional<GeometryDesignCangReport> cornerAngles;
  std::optional<GeometryDesignCurvatureReport> curvature;
};

class GuiGeometryDesignWorker : public QObject {
  Q_OBJECT

 public:
  explicit GuiGeometryDesignWorker(QObject* parent = nullptr);
  ~GuiGeometryDesignWorker() override;

  GuiGeometryDesignWorker(const GuiGeometryDesignWorker&) = delete;
  GuiGeometryDesignWorker& operator=(const GuiGeometryDesignWorker&) =
      delete;

  [[nodiscard]]
  Result<GeometryDesignWorkerSnapshot> setGeometry(
      geometry::AirfoilGeometry geometry);
  [[nodiscard]]
  Result<GeometryDesignWorkerSnapshot> resetToSource();
  [[nodiscard]]
  Result<GeometryDesignWorkerSnapshot> setName(std::string_view name);
  [[nodiscard]]
  Result<GeometryDesignWorkerSnapshot> incrementNameVersion();
  [[nodiscard]]
  Result<GeometryDesignWorkerSnapshot> decrementNameVersion();
  [[nodiscard]]
  Result<GeometryDesignWorkerSnapshot> markClean();

  [[nodiscard]]
  Result<GeometryDesignWorkerSnapshot> apply(
      const GeometryDesignOperation& operation);
  [[nodiscard]]
  Result<GeometryDesignReportResult> calculateReport(
      GeometryDesignReportKind kind, double xoc, double yot) const;

  [[nodiscard]]
  GeometryDesignWorkerSnapshot snapshot() const;

 public slots:
  void runMutation(qulonglong jobId, GeometryDesignOperation operation);
  void runReport(qulonglong jobId, GeometryDesignReportKind kind,
                 double xoc, double yot);

 signals:
  void mutationFinished(qulonglong jobId, bool success,
                        xfoil::Error error,
                        xfoil::gui::GeometryDesignWorkerSnapshot snapshot);
  void reportFinished(qulonglong jobId, bool success, xfoil::Error error,
                      xfoil::gui::GeometryDesignReportResult report);

 private:
  GeometryDesignWorkspace workspace_;
};

}  // namespace xfoil::gui

Q_DECLARE_METATYPE(xfoil::gui::GeometryDesignWorkerSnapshot)
Q_DECLARE_METATYPE(xfoil::gui::GeometryDesignReportResult)

// End: src/gui/worker/GuiGeometryDesignWorker.h
