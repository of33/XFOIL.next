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

// File: src/gui/worker/GuiCamberDesignWorker.cpp
// Canonical worker-side CDES workspace and job execution.

#include "worker/GuiCamberDesignWorker.h"

#include <exception>
#include <utility>

namespace xfoil::gui {
namespace {

Error workerExceptionError() {
  return Error::make(ErrorCategory::internal, "gui.cdesWorkerException",
                     "The camber-design worker caught an unexpected "
                     "exception.",
                     "cdes.worker");
}

}  // namespace

GuiCamberDesignWorker::GuiCamberDesignWorker(QObject* parent)
    : QObject(parent) {}

GuiCamberDesignWorker::~GuiCamberDesignWorker() = default;

CamberDesignWorkerSnapshot GuiCamberDesignWorker::snapshot() const {
  CamberDesignWorkerSnapshot result;
  result.hasGeometry = workspace_.hasGeometry();
  if (!result.hasGeometry) {
    return result;
  }
  result.source = workspace_.sourceGeometry();
  result.output = workspace_.output();
  result.dirty = workspace_.isDirty();
  result.pointCount = result.output.geometry.pointCount();
  result.name = std::string{result.output.geometry.name()};
  result.staging = workspace_.camberStagingReport();
  result.camberEvaluationGrid = workspace_.camberEvaluationGrid();
  const Result<CamberThicknessReport> report =
      workspace_.camberThicknessReport();
  if (report.isOk()) {
    result.thicknessCamber = report.value();
    result.hasThicknessReport = true;
  }
  return result;
}

Result<CamberDesignWorkerSnapshot>
GuiCamberDesignWorker::setGeometry(geometry::AirfoilGeometry geometry) {
  const Result<void> adopted = workspace_.adopt(geometry);
  if (adopted.isErr()) {
    return Result<CamberDesignWorkerSnapshot>::fail(adopted.error());
  }
  return Result<CamberDesignWorkerSnapshot>::ok(snapshot());
}

Result<CamberDesignWorkerSnapshot>
GuiCamberDesignWorker::resetToSource() {
  const Result<void> reset = workspace_.resetToSource();
  if (reset.isErr()) {
    return Result<CamberDesignWorkerSnapshot>::fail(reset.error());
  }
  return Result<CamberDesignWorkerSnapshot>::ok(snapshot());
}

Result<CamberDesignWorkerSnapshot>
GuiCamberDesignWorker::markClean() {
  const Result<void> marked = workspace_.markClean();
  if (marked.isErr()) {
    return Result<CamberDesignWorkerSnapshot>::fail(marked.error());
  }
  return Result<CamberDesignWorkerSnapshot>::ok(snapshot());
}

Result<CamberDesignWorkerSnapshot> GuiCamberDesignWorker::apply(
    const CamberDesignOperation& operation) {
  Result<void> result = Result<void>::ok();
  switch (operation.kind) {
    case CamberDesignOperationKind::setCurrentCamberline:
      result = workspace_.setAddedCamberFromCurrentCamberline();
      break;
    case CamberDesignOperationKind::setCamberPoints:
      result = workspace_.setAddedCamberFromPoints(operation.camberPoints);
      break;
    case CamberDesignOperationKind::setLoadingPoints: {
      const Result<AddedLoadingSummary> loaded =
          workspace_.setAddedLoadingFromPoints(operation.loadingPoints);
      if (loaded.isErr()) {
        return Result<CamberDesignWorkerSnapshot>::fail(loaded.error());
      }
      break;
    }
    case CamberDesignOperationKind::scaleStagedAddition: {
      const Result<std::optional<AddedLoadingSummary>> scaled =
          workspace_.scaleStagedAddition(operation.a);
      if (scaled.isErr()) {
        return Result<CamberDesignWorkerSnapshot>::fail(scaled.error());
      }
      break;
    }
    case CamberDesignOperationKind::clearStagedAddition:
      result = workspace_.clearStagedAddition();
      break;
    case CamberDesignOperationKind::applyStagedAddition:
      result = workspace_.applyStagedAddition();
      break;
    case CamberDesignOperationKind::scaleThicknessCamber:
      result = workspace_.scaleThicknessCamber(operation.a, operation.b);
      break;
    case CamberDesignOperationKind::setThicknessCamberTargets:
      result = workspace_.setThicknessCamberTargets(
          operation.a, operation.b, operation.policy);
      break;
    case CamberDesignOperationKind::moveHighPoints:
      result = workspace_.moveHighPoints(operation.a, operation.b);
      break;
  }
  if (result.isErr()) {
    return Result<CamberDesignWorkerSnapshot>::fail(result.error());
  }
  return Result<CamberDesignWorkerSnapshot>::ok(snapshot());
}

void GuiCamberDesignWorker::runOperation(
    qulonglong jobId, CamberDesignOperation operation) {
  try {
    const Result<CamberDesignWorkerSnapshot> result = apply(operation);
    if (result.isOk()) {
      Q_EMIT operationFinished(jobId, true, Error{}, result.value());
    } else {
      Q_EMIT operationFinished(jobId, false, result.error(),
                               CamberDesignWorkerSnapshot{});
    }
  } catch (const std::exception&) {
    Q_EMIT operationFinished(jobId, false, workerExceptionError(),
                             CamberDesignWorkerSnapshot{});
  } catch (...) {
    Q_EMIT operationFinished(jobId, false, workerExceptionError(),
                             CamberDesignWorkerSnapshot{});
  }
}

}  // namespace xfoil::gui

// End: src/gui/worker/GuiCamberDesignWorker.cpp
