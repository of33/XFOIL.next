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

// File: src/gui/worker/GuiGeometryDesignWorker.cpp
// Canonical worker-side GDES workspace and job execution.

#include "worker/GuiGeometryDesignWorker.h"

#include <exception>
#include <utility>

namespace xfoil::gui {
namespace {

Error workerExceptionError() {
  return Error::make(ErrorCategory::internal, "gui.gdesWorkerException",
                     "The geometry-design worker caught an unexpected "
                     "exception.",
                     "gdes.worker");
}

}  // namespace

GuiGeometryDesignWorker::GuiGeometryDesignWorker(QObject* parent)
    : QObject(parent) {}

GuiGeometryDesignWorker::~GuiGeometryDesignWorker() = default;

GeometryDesignWorkerSnapshot GuiGeometryDesignWorker::snapshot() const {
  GeometryDesignWorkerSnapshot result;
  result.hasGeometry = workspace_.hasGeometry();
  if (!result.hasGeometry) {
    return result;
  }
  result.source = workspace_.sourceGeometry();
  result.output = workspace_.output();
  result.dirty = workspace_.isDirty();
  result.symmetry = workspace_.symmetryEnabled();
  result.pointCount = result.output.geometry.pointCount();
  result.name = std::string{result.output.geometry.name()};
  const auto corner = workspace_.cornerAngleReport();
  if (corner.isOk()) {
    result.cornerAngles = corner.value();
  }
  const auto curvature = workspace_.curvatureReport();
  if (curvature.isOk()) {
    result.curvature = curvature.value();
  }
  return result;
}

Result<GeometryDesignWorkerSnapshot>
GuiGeometryDesignWorker::setGeometry(geometry::AirfoilGeometry geometry) {
  const Result<void> adopted = workspace_.adopt(geometry);
  if (adopted.isErr()) {
    return Result<GeometryDesignWorkerSnapshot>::fail(adopted.error());
  }
  return Result<GeometryDesignWorkerSnapshot>::ok(snapshot());
}

Result<GeometryDesignWorkerSnapshot>
GuiGeometryDesignWorker::resetToSource() {
  const Result<void> reset = workspace_.resetToSource();
  if (reset.isErr()) {
    return Result<GeometryDesignWorkerSnapshot>::fail(reset.error());
  }
  return Result<GeometryDesignWorkerSnapshot>::ok(snapshot());
}

Result<GeometryDesignWorkerSnapshot>
GuiGeometryDesignWorker::setName(std::string_view name) {
  const Result<void> renamed = workspace_.setName(name);
  if (renamed.isErr()) {
    return Result<GeometryDesignWorkerSnapshot>::fail(renamed.error());
  }
  return Result<GeometryDesignWorkerSnapshot>::ok(snapshot());
}

Result<GeometryDesignWorkerSnapshot>
GuiGeometryDesignWorker::incrementNameVersion() {
  const Result<void> renamed = workspace_.incrementNameVersion();
  if (renamed.isErr()) {
    return Result<GeometryDesignWorkerSnapshot>::fail(renamed.error());
  }
  return Result<GeometryDesignWorkerSnapshot>::ok(snapshot());
}

Result<GeometryDesignWorkerSnapshot>
GuiGeometryDesignWorker::decrementNameVersion() {
  const Result<void> renamed = workspace_.decrementNameVersion();
  if (renamed.isErr()) {
    return Result<GeometryDesignWorkerSnapshot>::fail(renamed.error());
  }
  return Result<GeometryDesignWorkerSnapshot>::ok(snapshot());
}

Result<GeometryDesignWorkerSnapshot>
GuiGeometryDesignWorker::markClean() {
  const Result<void> marked = workspace_.markClean();
  if (marked.isErr()) {
    return Result<GeometryDesignWorkerSnapshot>::fail(marked.error());
  }
  return Result<GeometryDesignWorkerSnapshot>::ok(snapshot());
}

Result<GeometryDesignWorkerSnapshot> GuiGeometryDesignWorker::apply(
    const GeometryDesignOperation& operation) {
  Result<void> result = Result<void>::ok();
  switch (operation.kind) {
    case GeometryDesignOperationKind::symmetry:
      result = workspace_.setSymmetry(operation.flag);
      break;
    case GeometryDesignOperationKind::rotate:
      result = operation.useRadians
                   ? workspace_.rotateRadians(operation.a)
                   : workspace_.rotateDegrees(operation.a);
      break;
    case GeometryDesignOperationKind::translate:
      result = workspace_.translate(operation.a, operation.b);
      break;
    case GeometryDesignOperationKind::scale:
      result = workspace_.scale(operation.a, operation.b);
      break;
    case GeometryDesignOperationKind::scaleTopBottomY:
      result = workspace_.scaleTopBottomY(operation.a, operation.b);
      break;
    case GeometryDesignOperationKind::linearYScale:
      result = workspace_.linearYScale(operation.a, operation.b,
                                       operation.c, operation.d);
      break;
    case GeometryDesignOperationKind::alignChordLine:
      result = workspace_.alignChordLine();
      break;
    case GeometryDesignOperationKind::normalizeToUnitChord:
      result = workspace_.normalizeToUnitChord();
      break;
    case GeometryDesignOperationKind::moveSurfaceNormals:
      result = workspace_.moveSurfaceNormals(operation.a);
      break;
    case GeometryDesignOperationKind::trailingEdgeGap:
      result = workspace_.setTrailingEdgeGap(operation.a, operation.b,
                                             operation.c);
      break;
    case GeometryDesignOperationKind::leadingEdgeRadius:
      result = workspace_.scaleLeadingEdgeRadius(operation.a,
                                                 operation.b);
      break;
    case GeometryDesignOperationKind::squareTrailingEdge:
      result = workspace_.squareTrailingEdge();
      break;
    case GeometryDesignOperationKind::trailingEdgeCircle:
      result = workspace_.addTrailingEdgeCircle(operation.count);
      break;
    case GeometryDesignOperationKind::scaleThicknessCamber:
      result = workspace_.scaleThicknessCamber(operation.a, operation.b);
      break;
    case GeometryDesignOperationKind::setThicknessCamberTargets:
      result = workspace_.setThicknessCamberTargets(
          operation.a, operation.b, operation.policy);
      break;
    case GeometryDesignOperationKind::moveHighPoints:
      result = workspace_.moveHighPoints(operation.a, operation.b);
      break;
    case GeometryDesignOperationKind::addCornerPoints:
      result = workspace_.addCornerPoints(operation.a, operation.splineMode,
                                          operation.b, operation.c);
      break;
    case GeometryDesignOperationKind::resplineArcLength:
      result = workspace_.resplineArcLength();
      break;
    case GeometryDesignOperationKind::flap:
      result = workspace_.deflectFlap(operation.a, operation.b, operation.c);
      break;
  }
  if (result.isErr()) {
    return Result<GeometryDesignWorkerSnapshot>::fail(result.error());
  }
  return Result<GeometryDesignWorkerSnapshot>::ok(snapshot());
}

Result<GeometryDesignReportResult>
GuiGeometryDesignWorker::calculateReport(GeometryDesignReportKind kind,
                                         double xoc, double yot) const {
  GeometryDesignReportResult result;
  result.kind = kind;
  switch (kind) {
    case GeometryDesignReportKind::centerPoint: {
      const auto report = workspace_.centerPointReport(xoc, yot);
      if (report.isErr()) {
        return Result<GeometryDesignReportResult>::fail(report.error());
      }
      result.centerPoint = report.value();
      break;
    }
    case GeometryDesignReportKind::bending: {
      const auto report = workspace_.bendingReport();
      if (report.isErr()) {
        return Result<GeometryDesignReportResult>::fail(report.error());
      }
      result.bending = report.value();
      break;
    }
    case GeometryDesignReportKind::cornerAngles: {
      const auto report = workspace_.cornerAngleReport();
      if (report.isErr()) {
        return Result<GeometryDesignReportResult>::fail(report.error());
      }
      result.cornerAngles = report.value();
      break;
    }
    case GeometryDesignReportKind::curvature: {
      const auto report = workspace_.curvatureReport();
      if (report.isErr()) {
        return Result<GeometryDesignReportResult>::fail(report.error());
      }
      result.curvature = report.value();
      break;
    }
  }
  return Result<GeometryDesignReportResult>::ok(std::move(result));
}

void GuiGeometryDesignWorker::runMutation(
    qulonglong jobId, GeometryDesignOperation operation) {
  try {
    const Result<GeometryDesignWorkerSnapshot> result = apply(operation);
    if (result.isOk()) {
      Q_EMIT mutationFinished(jobId, true, Error{}, result.value());
    } else {
      Q_EMIT mutationFinished(jobId, false, result.error(),
                              GeometryDesignWorkerSnapshot{});
    }
  } catch (const std::exception&) {
    Q_EMIT mutationFinished(jobId, false, workerExceptionError(),
                            GeometryDesignWorkerSnapshot{});
  } catch (...) {
    Q_EMIT mutationFinished(jobId, false, workerExceptionError(),
                            GeometryDesignWorkerSnapshot{});
  }
}

void GuiGeometryDesignWorker::runReport(qulonglong jobId,
                                        GeometryDesignReportKind kind,
                                        double xoc, double yot) {
  try {
    const Result<GeometryDesignReportResult> result =
        calculateReport(kind, xoc, yot);
    if (result.isOk()) {
      Q_EMIT reportFinished(jobId, true, Error{}, result.value());
    } else {
      GeometryDesignReportResult empty;
      empty.kind = kind;
      Q_EMIT reportFinished(jobId, false, result.error(), empty);
    }
  } catch (const std::exception&) {
    GeometryDesignReportResult empty;
    empty.kind = kind;
    Q_EMIT reportFinished(jobId, false, workerExceptionError(), empty);
  } catch (...) {
    GeometryDesignReportResult empty;
    empty.kind = kind;
    Q_EMIT reportFinished(jobId, false, workerExceptionError(), empty);
  }
}

}  // namespace xfoil::gui

// End: src/gui/worker/GuiGeometryDesignWorker.cpp
