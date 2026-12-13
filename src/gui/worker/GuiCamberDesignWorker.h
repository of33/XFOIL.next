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

// File: src/gui/worker/GuiCamberDesignWorker.h
// Worker-owned canonical CDES workspace. The GUI thread receives only owning
// snapshots and errors.

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include <QMetaType>
#include <QObject>

#include "xfoil/CamberDesignWorkspace.h"
#include "xfoil/Result.h"
#include "xfoil/geometry/AirfoilGeometry.h"

namespace xfoil::gui {

enum class CamberDesignOperationKind {
  setCurrentCamberline,
  setCamberPoints,
  setLoadingPoints,
  scaleStagedAddition,
  clearStagedAddition,
  applyStagedAddition,
  scaleThicknessCamber,
  setThicknessCamberTargets,
  moveHighPoints
};

struct CamberDesignOperation {
  CamberDesignOperationKind kind{
      CamberDesignOperationKind::setCurrentCamberline};
  std::vector<AddedCamberPoint> camberPoints;
  std::vector<AddedLoadingPoint> loadingPoints;
  double a{0.0};
  double b{0.0};
  QuestionableInputPolicy policy{QuestionableInputPolicy::reject};
};

struct CamberDesignWorkerSnapshot {
  bool hasGeometry{false};
  bool hasThicknessReport{false};
  geometry::AirfoilGeometry source;
  CamberDesignOutput output;
  CamberThicknessReport thicknessCamber;
  CamberStagingReport staging;
  // Canonical CAMB evaluation grid owned by the worker snapshot. It contains
  // no spline or derivative arrays and is the only grid later live drafts use.
  CamberEvaluationGrid camberEvaluationGrid;
  bool dirty{false};
  std::size_t pointCount{0};
  std::string name;
};

class GuiCamberDesignWorker : public QObject {
  Q_OBJECT

 public:
  explicit GuiCamberDesignWorker(QObject* parent = nullptr);
  ~GuiCamberDesignWorker() override;

  GuiCamberDesignWorker(const GuiCamberDesignWorker&) = delete;
  GuiCamberDesignWorker& operator=(const GuiCamberDesignWorker&) = delete;

  [[nodiscard]]
  Result<CamberDesignWorkerSnapshot> setGeometry(
      geometry::AirfoilGeometry geometry);
  [[nodiscard]]
  Result<CamberDesignWorkerSnapshot> resetToSource();
  [[nodiscard]]
  Result<CamberDesignWorkerSnapshot> markClean();
  [[nodiscard]]
  CamberDesignWorkerSnapshot snapshot() const;

 public slots:
  void runOperation(qulonglong jobId, CamberDesignOperation operation);

 signals:
  void operationFinished(qulonglong jobId, bool success, xfoil::Error error,
                         xfoil::gui::CamberDesignWorkerSnapshot snapshot);

 private:
  [[nodiscard]]
  Result<CamberDesignWorkerSnapshot> apply(
      const CamberDesignOperation& operation);

  CamberDesignWorkspace workspace_;
};

}  // namespace xfoil::gui

Q_DECLARE_METATYPE(xfoil::gui::CamberDesignWorkerSnapshot)

// End: src/gui/worker/GuiCamberDesignWorker.h
