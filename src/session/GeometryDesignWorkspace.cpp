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

// File: src/session/GeometryDesignWorkspace.cpp
// Public owning geometry-design workspace. The implementation is a thin
// adapter over the confirmed geometry-design core; the public header exposes
// no core or session type.

#include "xfoil/GeometryDesignWorkspace.h"

#include <cmath>
#include <cstddef>
#include <exception>
#include <string>
#include <utility>
#include <vector>

#include "xfoil/Limits.h"
#include "xfoil/Types.h"
#include "xfoil/core/geometry/GeometryParameters.h"
#include "xfoil/core/geometry_design/GeometryDesignBuffer.h"
#include "xfoil/core/geometry_design/GeometryDesignOps.h"
#include "xfoil/core/geometry_design/ThicknessCamberOps.h"
#include "xfoil/core/math/Spline.h"

namespace xfoil {
namespace {

constexpr double kLinearStationEpsilon = 1.0e-5;
constexpr const char* kContext = "geometryDesign";

Error makeError(ErrorCategory category, const char* code,
                const char* message) {
  return Error::make(category, code, message, kContext);
}

Result<void> fail(ErrorCategory category, const char* code,
                  const char* message) {
  return Result<void>::fail(makeError(category, code, message));
}

bool finite(double value) noexcept {
  return std::isfinite(value);
}

Error coreError(const core::Error& error) {
  switch (error.code) {
    case core::ErrorCode::invalidArgument:
      return makeError(ErrorCategory::invalidArgument,
                       "geometryDesign.invalidInput",
                       "The geometry operation rejected its input.");
    case core::ErrorCode::sizeMismatch:
    case core::ErrorCode::outOfRange:
      return makeError(ErrorCategory::invalidArgument,
                       "geometryDesign.invalidInput",
                       "The geometry operation rejected its input.");
    case core::ErrorCode::capacityExceeded:
      return makeError(ErrorCategory::capacityExceeded,
                       "geometryDesign.capacityExceeded",
                       "The geometry exceeds the supported capacity.");
    case core::ErrorCode::invalidState:
      return makeError(ErrorCategory::invalidState,
                       "geometryDesign.invalidState",
                       "The geometry is not valid for this operation.");
    case core::ErrorCode::numericalFailure:
      return makeError(ErrorCategory::numericalFailure,
                       "geometryDesign.numericalFailure",
                       "The geometry operation failed numerically.");
    case core::ErrorCode::nonConvergence:
      return makeError(ErrorCategory::nonConvergence,
                       "geometryDesign.nonConvergence",
                       "The geometry operation did not converge.");
    case core::ErrorCode::ioError:
    case core::ErrorCode::unavailable:
      return makeError(ErrorCategory::internal, "geometryDesign.internal",
                       "The geometry operation failed internally.");
  }
  return makeError(ErrorCategory::internal, "geometryDesign.internal",
                   "The geometry operation failed internally.");
}

struct WorkspaceData {
  geometry::AirfoilGeometry source;
  geometry::AirfoilGeometry working;
  core::geometry_design::GeometryDesignBuffer design;
  bool hasSource{false};
  bool symmetry{false};
  bool internalDesignChanged{false};
  bool dirty{false};
};

bool equalGeometry(const geometry::AirfoilGeometry& first,
                   const geometry::AirfoilGeometry& second) noexcept {
  if (first.name() != second.name()) {
    return false;
  }
  const auto firstCoordinates = first.coordinates();
  const auto secondCoordinates = second.coordinates();
  if (firstCoordinates.size() != secondCoordinates.size()) {
    return false;
  }
  for (std::size_t index = 0; index < firstCoordinates.size(); ++index) {
    if (firstCoordinates[index].x != secondCoordinates[index].x ||
        firstCoordinates[index].y != secondCoordinates[index].y) {
      return false;
    }
  }
  return true;
}

void updateDirty(WorkspaceData& data) noexcept {
  data.dirty = data.symmetry || data.internalDesignChanged ||
               !equalGeometry(data.working, data.source);
}

Result<void> buildDesign(WorkspaceData& data) {
  const auto coordinates = data.working.coordinates();
  const std::size_t count = coordinates.size();
  if (count < 3) {
    return fail(ErrorCategory::invalidArgument,
                "geometryDesign.emptyGeometry",
                "Geometry is empty or incomplete.");
  }

  core::geometry_design::GeometryDesignBuffer design;
  design.x.resize(count);
  design.y.resize(count);
  design.s.resize(count);
  design.xp.resize(count);
  design.yp.resize(count);
  for (std::size_t index = 0; index < count; ++index) {
    design.x[index] = coordinates[index].x;
    design.y[index] = coordinates[index].y;
  }

  try {
    core::math::scalc(design.x, design.y, design.s);
    core::math::segspl(design.x, design.s, design.xp);
    core::math::segspl(design.y, design.s, design.yp);
    design.metrics = core::geometry::geopar(
        design.x, design.xp, design.y, design.yp, design.s);
  } catch (const std::exception&) {
    return fail(ErrorCategory::internal, "geometryDesign.internal",
                "The geometry initialization failed.");
  } catch (...) {
    return fail(ErrorCategory::internal, "geometryDesign.internal",
                "The geometry initialization failed.");
  }

  design.lgSame = false;
  design.lgSym = false;
  data.design = std::move(design);
  return Result<void>::ok();
}

Result<void> refreshWorking(WorkspaceData& data) {
  const auto& coordinates = data.design.x;
  const auto& yCoordinates = data.design.y;
  if (coordinates.size() != yCoordinates.size() ||
      coordinates.size() < 3) {
    return fail(ErrorCategory::internal, "geometryDesign.internal",
                "The geometry operation produced an invalid contour.");
  }

  std::vector<Point2D> points;
  points.reserve(coordinates.size());
  for (std::size_t index = 0; index < coordinates.size(); ++index) {
    points.push_back(Point2D{coordinates[index], yCoordinates[index]});
  }

  const std::string name{data.working.name()};
  geometry::AirfoilGeometry refreshed;
  const geometry::GeometryAssignmentResult assignment =
      refreshed.assign(name, points);
  if (!assignment.success()) {
    return fail(ErrorCategory::internal, "geometryDesign.internal",
                "The geometry operation produced an invalid contour.");
  }

  data.working = std::move(refreshed);
  updateDirty(data);
  return Result<void>::ok();
}

Result<void> requireGeometry(const WorkspaceData& data) {
  if (!data.hasSource || data.source.empty()) {
    return fail(ErrorCategory::invalidState, "geometryDesign.noGeometry",
                "No geometry is available.");
  }
  return Result<void>::ok();
}

Result<void> requireNonDegenerateChord(const WorkspaceData& data) {
  if (!finite(data.design.metrics.chord) ||
      !(data.design.metrics.chord > 0.0)) {
    return fail(ErrorCategory::invalidState,
                "geometryDesign.degenerateGeometry",
                "The geometry has a degenerate chord.");
  }
  return Result<void>::ok();
}

template <typename Operation>
Result<void> applyAtomic(WorkspaceData& data, Operation operation) {
  try {
    WorkspaceData candidate = data;
    const Result<void> applied = operation(candidate);
    if (applied.isErr()) {
      return applied;
    }
    const Result<void> refreshed = refreshWorking(candidate);
    if (refreshed.isErr()) {
      return refreshed;
    }
    data = std::move(candidate);
    return Result<void>::ok();
  } catch (const std::exception&) {
    return fail(ErrorCategory::invalidState, "geometryDesign.operationFailed",
                "The geometry operation could not be applied.");
  } catch (...) {
    return fail(ErrorCategory::invalidState, "geometryDesign.operationFailed",
                "The geometry operation could not be applied.");
  }
}

}  // namespace

class GeometryDesignWorkspace::Impl {
 public:
  WorkspaceData state;
};

GeometryDesignWorkspace::GeometryDesignWorkspace()
    : impl_(std::make_unique<Impl>()) {}

GeometryDesignWorkspace::~GeometryDesignWorkspace() = default;

GeometryDesignWorkspace::GeometryDesignWorkspace(
    GeometryDesignWorkspace&&) noexcept = default;

GeometryDesignWorkspace& GeometryDesignWorkspace::operator=(
    GeometryDesignWorkspace&&) noexcept = default;

Result<void> GeometryDesignWorkspace::adopt(
    const geometry::AirfoilGeometry& geometry) {
  if (geometry.pointCount() < 3) {
    return fail(ErrorCategory::invalidArgument,
                "geometryDesign.emptyGeometry",
                "Geometry is empty or incomplete.");
  }
  if (geometry.pointCount() > limits::maxInputCoordinates) {
    return fail(ErrorCategory::capacityExceeded,
                "geometryDesign.capacityExceeded",
                "The geometry exceeds the supported capacity.");
  }

  WorkspaceData candidate;
  candidate.source = geometry;
  candidate.working = geometry;
  candidate.hasSource = true;
  candidate.symmetry = false;
  candidate.internalDesignChanged = false;

  const Result<void> built = buildDesign(candidate);
  if (built.isErr()) {
    return built;
  }
  const Result<void> refreshed = refreshWorking(candidate);
  if (refreshed.isErr()) {
    return refreshed;
  }
  candidate.dirty = false;
  impl_->state = std::move(candidate);
  return Result<void>::ok();
}

bool GeometryDesignWorkspace::hasGeometry() const noexcept {
  return impl_ != nullptr && impl_->state.hasSource &&
         !impl_->state.source.empty();
}

const geometry::AirfoilGeometry&
GeometryDesignWorkspace::sourceGeometry() const noexcept {
  static const geometry::AirfoilGeometry empty;
  if (impl_ == nullptr) {
    return empty;
  }
  return impl_->state.source;
}

geometry::AirfoilGeometry GeometryDesignWorkspace::workingGeometry() const {
  if (impl_ == nullptr) {
    return {};
  }
  return impl_->state.working;
}

bool GeometryDesignWorkspace::isDirty() const noexcept {
  return impl_ != nullptr && impl_->state.dirty;
}

bool GeometryDesignWorkspace::symmetryEnabled() const noexcept {
  return impl_ != nullptr && impl_->state.symmetry;
}

Result<void> GeometryDesignWorkspace::resetToSource() {
  if (!hasGeometry()) {
    return fail(ErrorCategory::invalidState, "geometryDesign.noGeometry",
                "No geometry is available.");
  }

  WorkspaceData candidate;
  candidate.source = impl_->state.source;
  candidate.working = candidate.source;
  candidate.hasSource = true;
  candidate.symmetry = false;
  candidate.internalDesignChanged = false;

  const Result<void> built = buildDesign(candidate);
  if (built.isErr()) {
    return built;
  }
  const Result<void> refreshed = refreshWorking(candidate);
  if (refreshed.isErr()) {
    return refreshed;
  }
  candidate.dirty = false;
  impl_->state = std::move(candidate);
  return Result<void>::ok();
}

Result<void> GeometryDesignWorkspace::setSymmetry(bool enabled) {
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }

  return applyAtomic(impl_->state, [enabled](WorkspaceData& data) {
    const auto result =
        core::geometry_design::setSymmetry(data.design, enabled);
    if (result.isErr()) {
      return Result<void>::fail(coreError(result.error()));
    }
    data.symmetry = enabled;
    return Result<void>::ok();
  });
}

Result<void> GeometryDesignWorkspace::rotateDegrees(double degrees) {
  if (!finite(degrees)) {
    return fail(ErrorCategory::invalidArgument,
                "geometryDesign.nonFiniteParameter",
                "Geometry design parameters must be finite.");
  }
  return rotateRadians(toRadians(Degrees{degrees}).value);
}

Result<void> GeometryDesignWorkspace::rotateRadians(double radians) {
  if (!finite(radians)) {
    return fail(ErrorCategory::invalidArgument,
                "geometryDesign.nonFiniteParameter",
                "Geometry design parameters must be finite.");
  }
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }

  return applyAtomic(impl_->state, [radians](WorkspaceData& data) {
    core::geometry_design::rotateBuffer(data.design, radians);
    return Result<void>::ok();
  });
}

Result<void> GeometryDesignWorkspace::translate(double deltaX,
                                                double deltaY) {
  if (!finite(deltaX) || !finite(deltaY)) {
    return fail(ErrorCategory::invalidArgument,
                "geometryDesign.nonFiniteParameter",
                "Geometry design parameters must be finite.");
  }
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }

  return applyAtomic(impl_->state,
                     [deltaX, deltaY](WorkspaceData& data) {
                       core::geometry_design::translateBuffer(
                           data.design, deltaX, deltaY);
                       return Result<void>::ok();
                     });
}

Result<void> GeometryDesignWorkspace::scale(double xFactor, double yFactor) {
  if (!finite(xFactor) || !finite(yFactor)) {
    return fail(ErrorCategory::invalidArgument,
                "geometryDesign.nonFiniteParameter",
                "Geometry design parameters must be finite.");
  }
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }

  return applyAtomic(impl_->state,
                     [xFactor, yFactor](WorkspaceData& data) {
                       core::geometry_design::scaleBuffer(
                           data.design, xFactor, yFactor);
                       return Result<void>::ok();
                     });
}

Result<void> GeometryDesignWorkspace::scaleTopBottomY(double topFactor,
                                                       double bottomFactor) {
  if (!finite(topFactor) || !finite(bottomFactor)) {
    return fail(ErrorCategory::invalidArgument,
                "geometryDesign.nonFiniteParameter",
                "Geometry design parameters must be finite.");
  }
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }

  return applyAtomic(impl_->state,
                     [topFactor, bottomFactor](WorkspaceData& data) {
                       const core::Status result =
                           core::geometry_design::scaleTopBottomY(
                               data.design, topFactor, bottomFactor);
                       if (result.isErr()) {
                         return Result<void>::fail(coreError(result.error()));
                       }
                       return Result<void>::ok();
                     });
}

Result<void> GeometryDesignWorkspace::linearYScale(double xc1,
                                                    double scale1,
                                                    double xc2,
                                                    double scale2) {
  if (!finite(xc1) || !finite(scale1) || !finite(xc2) || !finite(scale2)) {
    return fail(ErrorCategory::invalidArgument,
                "geometryDesign.nonFiniteParameter",
                "Geometry design parameters must be finite.");
  }
  if (std::abs(xc1 - xc2) < kLinearStationEpsilon) {
    return fail(ErrorCategory::invalidArgument,
                "geometryDesign.invalidStations",
                "The linear scale stations must be different.");
  }
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }

  return applyAtomic(impl_->state,
                     [xc1, scale1, xc2, scale2](WorkspaceData& data) {
                       const core::Status result =
                           core::geometry_design::linearYScale(
                               data.design, xc1, scale1, xc2, scale2);
                       if (result.isErr()) {
                         return Result<void>::fail(coreError(result.error()));
                       }
                       return Result<void>::ok();
                     });
}

Result<void> GeometryDesignWorkspace::alignChordLine() {
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }
  const Result<void> chord = requireNonDegenerateChord(impl_->state);
  if (chord.isErr()) {
    return chord;
  }

  return applyAtomic(impl_->state, [](WorkspaceData& data) {
    const core::Result<double> result =
        core::geometry_design::derotateBuffer(data.design);
    if (result.isErr()) {
      return Result<void>::fail(coreError(result.error()));
    }
    return Result<void>::ok();
  });
}

Result<void> GeometryDesignWorkspace::normalizeToUnitChord() {
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }
  const Result<void> chord = requireNonDegenerateChord(impl_->state);
  if (chord.isErr()) {
    return chord;
  }

  return applyAtomic(impl_->state, [](WorkspaceData& data) {
    const core::Status result =
        core::geometry_design::normalizeBuffer(data.design);
    if (result.isErr()) {
      return Result<void>::fail(coreError(result.error()));
    }
    return Result<void>::ok();
  });
}

Result<void> GeometryDesignWorkspace::moveSurfaceNormals(double distance) {
  if (!finite(distance)) {
    return fail(ErrorCategory::invalidArgument,
                "geometryDesign.nonFiniteParameter",
                "Geometry design parameters must be finite.");
  }
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }

  return applyAtomic(impl_->state, [distance](WorkspaceData& data) {
    const core::Status result =
        core::geometry_design::moveSurfaceNormals(data.design, distance);
    if (result.isErr()) {
      return Result<void>::fail(coreError(result.error()));
    }
    return Result<void>::ok();
  });
}

Result<void> GeometryDesignWorkspace::setTrailingEdgeGap(double gap,
                                                          double doc,
                                                          double ftb) {
  if (!finite(gap) || !finite(doc) || !finite(ftb)) {
    return fail(ErrorCategory::invalidArgument,
                "geometryDesign.nonFiniteParameter",
                "Geometry design parameters must be finite.");
  }
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }

  return applyAtomic(impl_->state, [gap, doc, ftb](WorkspaceData& data) {
    const core::Status result =
        core::geometry_design::setTrailingEdgeGap(data.design, gap, doc, ftb);
    if (result.isErr()) {
      return Result<void>::fail(coreError(result.error()));
    }
    return Result<void>::ok();
  });
}

Result<void> GeometryDesignWorkspace::scaleLeadingEdgeRadius(
    double radiusFactor, double doc) {
  if (!finite(radiusFactor) || !finite(doc)) {
    return fail(ErrorCategory::invalidArgument,
                "geometryDesign.nonFiniteParameter",
                "Geometry design parameters must be finite.");
  }
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }

  return applyAtomic(impl_->state,
                     [radiusFactor, doc](WorkspaceData& data) {
                       const core::Result<double> result =
                           core::geometry_design::scaleLeadingEdgeRadius(
                               data.design, radiusFactor, doc);
                       if (result.isErr()) {
                         return Result<void>::fail(coreError(result.error()));
                       }
                       return Result<void>::ok();
                     });
}

Result<void> GeometryDesignWorkspace::squareTrailingEdge() {
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }

  return applyAtomic(impl_->state, [](WorkspaceData& data) {
    const core::Result<core::geometry_design::SqteResult> result =
        core::geometry_design::squareTrailingEdge(data.design);
    if (result.isErr()) {
      return Result<void>::fail(coreError(result.error()));
    }
    return Result<void>::ok();
  });
}

Result<void> GeometryDesignWorkspace::addTrailingEdgeCircle(
    int pointsPerSide) {
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }

  return applyAtomic(impl_->state, [pointsPerSide](WorkspaceData& data) {
    const core::Result<core::geometry_design::TrailingEdgeCircleResult>
        result = core::geometry_design::addTrailingEdgeCircle(
            data.design, pointsPerSide);
    if (result.isErr()) {
      return Result<void>::fail(coreError(result.error()));
    }
    return Result<void>::ok();
  });
}

Result<void> GeometryDesignWorkspace::scaleThicknessCamber(
    double thicknessFactor, double camberFactor) {
  if (!finite(thicknessFactor) || !finite(camberFactor)) {
    return fail(ErrorCategory::invalidArgument,
                "geometryDesign.nonFiniteParameter",
                "Geometry design parameters must be finite.");
  }
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }

  return applyAtomic(impl_->state,
                     [thicknessFactor, camberFactor](WorkspaceData& data) {
                       const core::Result<core::geometry_design::ScaleResult>
                           result =
                               core::geometry_design::scaleThicknessCamber(
                                   data.design, thicknessFactor,
                                   camberFactor);
                       if (result.isErr()) {
                         return Result<void>::fail(coreError(result.error()));
                       }
                       return Result<void>::ok();
                     });
}

Result<void> GeometryDesignWorkspace::setThicknessCamberTargets(
    double maxThickness, double maxCamber, QuestionableInputPolicy policy) {
  if (!finite(maxThickness) || !finite(maxCamber)) {
    return fail(ErrorCategory::invalidArgument,
                "geometryDesign.nonFiniteParameter",
                "Geometry design parameters must be finite.");
  }
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }

  return applyAtomic(impl_->state,
                     [maxThickness, maxCamber, policy](WorkspaceData& data) {
                       const bool applyQuestionable =
                           policy == QuestionableInputPolicy::accept;
                       const core::Result<core::geometry_design::SetTargetsResult>
                           result =
                               core::geometry_design::setThicknessCamberTargets(
                                   data.design, maxThickness, maxCamber,
                                   applyQuestionable);
                       if (result.isErr()) {
                         return Result<void>::fail(coreError(result.error()));
                       }
                       if (result.value().abortedQuestionable) {
                         return fail(ErrorCategory::invalidState,
                                     "geometryDesign.confirmationRequired",
                                     "The requested thickness or camber "
                                     "scaling requires confirmation.");
                       }
                       return Result<void>::ok();
                     });
}

Result<void> GeometryDesignWorkspace::moveHighPoints(
    double thicknessHighPoint, double camberHighPoint) {
  if (!finite(thicknessHighPoint) || !finite(camberHighPoint)) {
    return fail(ErrorCategory::invalidArgument,
                "geometryDesign.nonFiniteParameter",
                "Geometry design parameters must be finite.");
  }
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }

  return applyAtomic(impl_->state,
                     [thicknessHighPoint, camberHighPoint](
                         WorkspaceData& data) {
                       (void)core::geometry_design::moveHighPoints(
                           data.design, thicknessHighPoint,
                           camberHighPoint);
                       return Result<void>::ok();
                     });
}

Result<void> GeometryDesignWorkspace::addCornerPoints(
    double angleToleranceDegrees, CaddSplineMode splineMode, double xrf1,
    double xrf2) {
  if (!finite(angleToleranceDegrees) || !finite(xrf1) || !finite(xrf2)) {
    return fail(ErrorCategory::invalidArgument,
                "geometryDesign.nonFiniteParameter",
                "Geometry design parameters must be finite.");
  }
  if (angleToleranceDegrees < 0.0) {
    return fail(ErrorCategory::invalidArgument,
                "geometryDesign.invalidInput",
                "The corner-angle tolerance must be non-negative.");
  }
  if (xrf1 > xrf2) {
    return fail(ErrorCategory::invalidArgument,
                "geometryDesign.invalidInput",
                "The refinement window bounds are not ordered.");
  }
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }

  const int ispl = splineMode == CaddSplineMode::uniform ? 1 : 2;
  return applyAtomic(impl_->state,
                     [angleToleranceDegrees, ispl, xrf1, xrf2](
                         WorkspaceData& data) {
                       const core::Result<
                           core::geometry_design::CornerAddResult>
                           result = core::geometry_design::addCornerPoints(
                               data.design, angleToleranceDegrees, ispl,
                               xrf1, xrf2);
                       if (result.isErr()) {
                         return Result<void>::fail(coreError(result.error()));
                       }
                       return Result<void>::ok();
                     });
}

Result<void> GeometryDesignWorkspace::resplineArcLength() {
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }

  return applyAtomic(impl_->state, [](WorkspaceData& data) {
    (void)core::geometry_design::splineArcLengthRespline(data.design);
    data.internalDesignChanged = true;
    return Result<void>::ok();
  });
}

}  // namespace xfoil

// End: src/session/GeometryDesignWorkspace.cpp
