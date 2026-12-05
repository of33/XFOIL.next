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

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <exception>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "xfoil/Limits.h"
#include "xfoil/Types.h"
#include "xfoil/core/geometry/GeometryParameters.h"
#include "xfoil/core/geometry/LeadingEdge.h"
#include "xfoil/core/geometry/Refinement.h"
#include "xfoil/core/geometry/Transformations.h"
#include "xfoil/core/polar/PolarOps.h"
#include "xfoil/core/geometry_design/GeometryDesignBuffer.h"
#include "xfoil/core/geometry_design/GeometryDesignOps.h"
#include "xfoil/core/geometry_design/ThicknessCamberOps.h"
#include "xfoil/core/math/Spline.h"

namespace xfoil {
namespace {

constexpr double kLinearStationEpsilon = 1.0e-5;
constexpr double kCheckpointEpsilon = 1.0e-12;
constexpr std::size_t kFortranNameFieldLength = 48;
constexpr const char* kContext = "geometryDesign";

Error makeError(ErrorCategory category, const char* code,
                const char* message) {
  return Error::make(category, code, message, kContext);
}

Result<void> fail(ErrorCategory category, const char* code,
                  const char* message) {
  return Result<void>::fail(makeError(category, code, message));
}

template <typename T>
Result<T> failTyped(ErrorCategory category, const char* code,
                    const char* message) {
  return Result<T>::fail(makeError(category, code, message));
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
    case core::ErrorCode::cancelled:
      return makeError(ErrorCategory::cancelled, "analysis.cancelled",
                       "The operation was cancelled.");
    case core::ErrorCode::ioError:
    case core::ErrorCode::unavailable:
      return makeError(ErrorCategory::internal, "geometryDesign.internal",
                       "The geometry operation failed internally.");
  }
  return makeError(ErrorCategory::internal, "geometryDesign.internal",
                   "The geometry operation failed internally.");
}

struct CleanCheckpoint {
  geometry::AirfoilGeometry working;
  core::geometry_design::GeometryDesignBuffer design;
  std::optional<FlapHinge> flapHinge;
  bool symmetry{false};
  bool internalDesignChanged{false};
};

struct WorkspaceData {
  geometry::AirfoilGeometry source;
  geometry::AirfoilGeometry working;
  core::geometry_design::GeometryDesignBuffer design;
  std::optional<FlapHinge> flapHinge;
  std::optional<CleanCheckpoint> checkpoint;
  bool hasSource{false};
  bool symmetry{false};
  bool internalDesignChanged{false};
  bool dirty{false};
};

bool nearlyEqual(double first, double second) noexcept;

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
    if (!nearlyEqual(firstCoordinates[index].x,
                     secondCoordinates[index].x) ||
        !nearlyEqual(firstCoordinates[index].y,
                     secondCoordinates[index].y)) {
      return false;
    }
  }
  return true;
}

bool nearlyEqual(double first, double second) noexcept {
  const double scale =
      std::max({1.0, std::abs(first), std::abs(second)});
  return std::abs(first - second) <= kCheckpointEpsilon * scale;
}

bool equalDoubleVector(const std::vector<double>& first,
                       const std::vector<double>& second) noexcept {
  if (first.size() != second.size()) {
    return false;
  }
  for (std::size_t index = 0; index < first.size(); ++index) {
    if (!nearlyEqual(first[index], second[index])) {
      return false;
    }
  }
  return true;
}

bool equalMetrics(const core::geometry::GeometryMetrics& first,
                  const core::geometry::GeometryMetrics& second) noexcept {
  return nearlyEqual(first.sle, second.sle) &&
         nearlyEqual(first.chord, second.chord) &&
         nearlyEqual(first.area, second.area) &&
         nearlyEqual(first.radle, second.radle) &&
         nearlyEqual(first.angte, second.angte) &&
         nearlyEqual(first.ei11a, second.ei11a) &&
         nearlyEqual(first.ei22a, second.ei22a) &&
         nearlyEqual(first.apx1a, second.apx1a) &&
         nearlyEqual(first.apx2a, second.apx2a) &&
         nearlyEqual(first.ei11t, second.ei11t) &&
         nearlyEqual(first.ei22t, second.ei22t) &&
         nearlyEqual(first.apx1t, second.apx1t) &&
         nearlyEqual(first.apx2t, second.apx2t) &&
         nearlyEqual(first.thick, second.thick) &&
         nearlyEqual(first.thickX, second.thickX) &&
         nearlyEqual(first.cambr, second.cambr) &&
         nearlyEqual(first.cambrX, second.cambrX) &&
         first.oppositePointFailures == second.oppositePointFailures &&
         first.lefindFailures == second.lefindFailures;
}

bool equalDesign(const core::geometry_design::GeometryDesignBuffer& first,
                 const core::geometry_design::GeometryDesignBuffer& second) {
  return equalDoubleVector(first.x, second.x) &&
         equalDoubleVector(first.y, second.y) &&
         equalDoubleVector(first.s, second.s) &&
         equalDoubleVector(first.xp, second.xp) &&
         equalDoubleVector(first.yp, second.yp) &&
         equalMetrics(first.metrics, second.metrics) &&
         first.lgSame == second.lgSame && first.lgSym == second.lgSym &&
         first.xbf == second.xbf && first.ybf == second.ybf &&
         first.lbFlap == second.lbFlap;
}

bool equalHinge(const std::optional<FlapHinge>& first,
                const std::optional<FlapHinge>& second) noexcept {
  if (first.has_value() != second.has_value()) {
    return false;
  }
  if (!first.has_value()) {
    return true;
  }
  return nearlyEqual(first->x, second->x) &&
         nearlyEqual(first->y, second->y);
}

bool equalCheckpoint(const WorkspaceData& data,
                     const CleanCheckpoint& checkpoint) {
  return data.symmetry == checkpoint.symmetry &&
         data.internalDesignChanged == checkpoint.internalDesignChanged &&
         equalHinge(data.flapHinge, checkpoint.flapHinge) &&
         equalGeometry(data.working, checkpoint.working) &&
         equalDesign(data.design, checkpoint.design);
}

CleanCheckpoint currentCheckpoint(const WorkspaceData& data) {
  CleanCheckpoint checkpoint;
  checkpoint.working = data.working;
  checkpoint.design = data.design;
  checkpoint.flapHinge = data.flapHinge;
  checkpoint.symmetry = data.symmetry;
  checkpoint.internalDesignChanged = data.internalDesignChanged;
  return checkpoint;
}

void setCleanCheckpoint(WorkspaceData& data) {
  data.checkpoint = currentCheckpoint(data);
  data.dirty = false;
}

void updateDirty(WorkspaceData& data) noexcept {
  data.dirty = !data.checkpoint.has_value() ||
               !equalCheckpoint(data, *data.checkpoint);
}

std::string canonicalFortranName(std::string_view text) {
  const std::size_t length =
      std::min(text.size(), kFortranNameFieldLength);
  std::string result{text.substr(0, length)};
  const std::size_t first = result.find_first_not_of(' ');
  if (first == std::string::npos) {
    return {};
  }
  const std::size_t last = result.find_last_not_of(' ');
  result = result.substr(first, last - first + 1);
  return result;
}

std::string versionedFortranName(const std::string& name, int delta) {
  const core::Result<std::string> tagged =
      core::polar::applyVersionTag(name, delta, 1);
  // NAMMOD falls back to the current name when the bracket content is not
  // a valid integer; the public workspace preserves that canonical fallback.
  if (tagged.isErr()) {
    return canonicalFortranName(name);
  }
  return canonicalFortranName(tagged.value());
}

void rotateHinge(std::optional<FlapHinge>& hinge, double radians) {
  if (!hinge.has_value()) {
    return;
  }
  const double ca = std::cos(radians);
  const double sa = std::sin(radians);
  const double x = hinge->x;
  const double y = hinge->y;
  hinge->x = ca * x + sa * y;
  hinge->y = ca * y - sa * x;
}

void translateHinge(std::optional<FlapHinge>& hinge, double dx, double dy) {
  if (!hinge.has_value()) {
    return;
  }
  hinge->x += dx;
  hinge->y += dy;
}

void scaleHinge(std::optional<FlapHinge>& hinge, double sx, double sy) {
  if (!hinge.has_value()) {
    return;
  }
  hinge->x *= sx;
  hinge->y *= sy;
}

struct ChordFrame {
  double xle{0.0};
  double yle{0.0};
  double chord{0.0};
};

std::optional<ChordFrame> currentChordFrame(const WorkspaceData& data) {
  const auto& design = data.design;
  if (design.x.size() < 3) {
    return std::nullopt;
  }
  const core::geometry::LeadingEdgeResult le = core::geometry::lefind(
      design.x, design.xp, design.y, design.yp, design.s);
  const double xle = core::math::seval(le.sle, design.x, design.xp, design.s);
  const double yle = core::math::seval(le.sle, design.y, design.yp, design.s);
  const double xte =
      0.5 * (design.x.front() + design.x.back());
  const double yte =
      0.5 * (design.y.front() + design.y.back());
  const double chord =
      std::hypot(xte - xle, yte - yle);
  if (!std::isfinite(xle) || !std::isfinite(yle) ||
      !std::isfinite(chord) || !(chord > 0.0)) {
    return std::nullopt;
  }
  return ChordFrame{xle, yle, chord};
}

void invalidateNonFiniteHinge(std::optional<FlapHinge>& hinge) noexcept {
  if (hinge.has_value() &&
      (!std::isfinite(hinge->x) || !std::isfinite(hinge->y))) {
    hinge.reset();
  }
}

bool hingeFinite(const std::optional<FlapHinge>& hinge) noexcept {
  return !hinge.has_value() ||
         (std::isfinite(hinge->x) && std::isfinite(hinge->y));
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
  candidate.flapHinge.reset();

  const Result<void> built = buildDesign(candidate);
  if (built.isErr()) {
    return built;
  }
  const Result<void> refreshed = refreshWorking(candidate);
  if (refreshed.isErr()) {
    return refreshed;
  }
  setCleanCheckpoint(candidate);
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

GeometryDesignOutput GeometryDesignWorkspace::output() const {
  GeometryDesignOutput result;
  if (impl_ != nullptr) {
    result.geometry = impl_->state.working;
    result.flapHinge = impl_->state.flapHinge;
  }
  return result;
}

std::optional<FlapHinge> GeometryDesignWorkspace::flapHinge() const {
  if (impl_ == nullptr) {
    return std::nullopt;
  }
  return impl_->state.flapHinge;
}

bool GeometryDesignWorkspace::isDirty() const noexcept {
  return impl_ != nullptr && impl_->state.dirty;
}

Result<void> GeometryDesignWorkspace::markClean() {
  if (!hasGeometry()) {
    return fail(ErrorCategory::invalidState, "geometryDesign.noGeometry",
                "No geometry is available.");
  }
  setCleanCheckpoint(impl_->state);
  return Result<void>::ok();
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
  candidate.flapHinge.reset();

  const Result<void> built = buildDesign(candidate);
  if (built.isErr()) {
    return built;
  }
  const Result<void> refreshed = refreshWorking(candidate);
  if (refreshed.isErr()) {
    return refreshed;
  }
  setCleanCheckpoint(candidate);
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
    // ZERCAM does not provide a canonical hinge mapping; the enabled
    // operation invalidates the previous hinge metadata. Disabling the flag
    // alone keeps an existing hinge because it does not change coordinates.
    if (enabled) {
      data.flapHinge.reset();
    }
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
    rotateHinge(data.flapHinge, radians);
    invalidateNonFiniteHinge(data.flapHinge);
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
                       translateHinge(data.flapHinge, deltaX, deltaY);
                       invalidateNonFiniteHinge(data.flapHinge);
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
                       scaleHinge(data.flapHinge, xFactor, yFactor);
                       invalidateNonFiniteHinge(data.flapHinge);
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
                       data.flapHinge.reset();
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
                       data.flapHinge.reset();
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
    rotateHinge(data.flapHinge, result.value());
    invalidateNonFiniteHinge(data.flapHinge);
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
    const std::optional<ChordFrame> frame =
        data.flapHinge.has_value() ? currentChordFrame(data)
                                   : std::optional<ChordFrame>{};
    const core::Status result =
        core::geometry_design::normalizeBuffer(data.design);
    if (result.isErr()) {
      return Result<void>::fail(coreError(result.error()));
    }
    if (data.flapHinge.has_value()) {
      if (!frame.has_value()) {
        data.flapHinge.reset();
      } else {
        data.flapHinge->x = (data.flapHinge->x - frame->xle) / frame->chord;
        data.flapHinge->y = (data.flapHinge->y - frame->yle) / frame->chord;
        invalidateNonFiniteHinge(data.flapHinge);
      }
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
    data.flapHinge.reset();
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
    data.flapHinge.reset();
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
                       data.flapHinge.reset();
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
    data.flapHinge.reset();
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
    data.flapHinge.reset();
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
                       data.flapHinge.reset();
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
                       const core::geometry_design::ThicknessCamberReport current =
                           core::geometry_design::reportThicknessCamber(
                               data.design);
                       if (std::abs(maxCamber) > 1.0e-12 &&
                           std::abs(current.camberMax.y) <= 1.0e-4) {
                         return fail(
                             ErrorCategory::invalidState,
                             "geometryDesign.symmetricCamberTarget",
                             "A nonzero camber target requires a cambered "
                             "geometry; use a cambered airfoil or add camber "
                             "first.");
                       }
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
                       data.flapHinge.reset();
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
                       data.flapHinge.reset();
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
                       data.flapHinge.reset();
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

Result<void> GeometryDesignWorkspace::deflectFlap(
    double hingeX, double hingeY, double deflectionDegrees) {
  if (!finite(hingeX) || !finite(hingeY) || !finite(deflectionDegrees)) {
    return fail(ErrorCategory::invalidArgument,
                "geometryDesign.nonFiniteParameter",
                "Geometry design parameters must be finite.");
  }
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }

  return applyAtomic(impl_->state,
                     [hingeX, hingeY, deflectionDegrees](WorkspaceData& data) {
                       const core::Result<core::geometry_design::FlapResult>
                           result = core::geometry_design::deflectFlap(
                               data.design, hingeX, hingeY, deflectionDegrees);
                       if (result.isErr()) {
                         return Result<void>::fail(coreError(result.error()));
                       }
                       if (deflectionDegrees != 0.0) {
                         if (data.design.x.size() >
                             limits::maxInputCoordinates) {
                           return fail(
                               ErrorCategory::capacityExceeded,
                               "geometryDesign.capacityExceeded",
                               "The geometry exceeds the supported capacity.");
                         }
                         const std::optional<FlapHinge> hinge{
                             FlapHinge{result.value().xbf,
                                       result.value().ybf}};
                         if (!hingeFinite(hinge)) {
                           return fail(ErrorCategory::invalidState,
                                       "geometryDesign.invalidState",
                                       "The flap hinge is not finite.");
                         }
                         data.flapHinge = hinge;
                         data.symmetry = false;
                       }
                       return Result<void>::ok();
                     });
}

Result<void> GeometryDesignWorkspace::setName(std::string_view name) {
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }
  const std::string canonical = canonicalFortranName(name);
  return applyAtomic(impl_->state, [canonical](WorkspaceData& data) {
    data.working.setName(canonical);
    return Result<void>::ok();
  });
}

Result<void> GeometryDesignWorkspace::incrementNameVersion() {
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }
  const std::string next =
      versionedFortranName(std::string{impl_->state.working.name()}, 1);
  return applyAtomic(impl_->state, [next](WorkspaceData& data) {
    data.working.setName(next);
    return Result<void>::ok();
  });
}

Result<void> GeometryDesignWorkspace::decrementNameVersion() {
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }
  const std::string next =
      versionedFortranName(std::string{impl_->state.working.name()}, -1);
  return applyAtomic(impl_->state, [next](WorkspaceData& data) {
    data.working.setName(next);
    return Result<void>::ok();
  });
}

Result<GeometryDesignCenterPointReport>
GeometryDesignWorkspace::centerPointReport(double xoc, double yot) const {
  using Report = GeometryDesignCenterPointReport;
  if (!finite(xoc) || !finite(yot)) {
    return failTyped<Report>(ErrorCategory::invalidArgument,
                             "geometryDesign.nonFiniteParameter",
                             "Report parameters must be finite.");
  }
  if (impl_ == nullptr) {
    return failTyped<Report>(ErrorCategory::invalidState,
                             "geometryDesign.noGeometry",
                             "No geometry is available.");
  }
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return Result<Report>::fail(available.error());
  }

  try {
    const auto& d = impl_->state.design;
    const std::size_t n = d.x.size();
    const core::geometry::LeadingEdgeResult le = core::geometry::lefind(
        d.x, d.xp, d.y, d.yp, d.s);
    const double xle = core::math::seval(le.sle, d.x, d.xp, d.s);
    const double yle = core::math::seval(le.sle, d.y, d.yp, d.s);
    const double xte = 0.5 * (d.x.front() + d.x.back());
    const double yte = 0.5 * (d.y.front() + d.y.back());
    const double chbsq = (xte - xle) * (xte - xle) +
                         (yte - yle) * (yte - yle);
    if (!(chbsq > 0.0) || !std::isfinite(chbsq)) {
      return failTyped<Report>(ErrorCategory::invalidState,
                               "geometryDesign.degenerateGeometry",
                               "The geometry has a degenerate chord.");
    }

    Report result;
    double sb1 = d.s[n - 1];
    for (std::size_t i = 0; i < n; ++i) {
      const double xoc1 = ((d.x[i] - xle) * (xte - xle) +
                           (d.y[i] - yle) * (yte - yle)) /
                          chbsq;
      sb1 = d.s[i];
      if (xoc1 <= xoc) {
        break;
      }
      if (i + 1 == n) {
        result.topFound = false;
      }
    }
    for (int iter = 1; iter <= 8; ++iter) {
      const double xb1 = core::math::seval(sb1, d.x, d.xp, d.s);
      const double yb1 = core::math::seval(sb1, d.y, d.yp, d.s);
      const double xbp1 = core::math::deval(sb1, d.x, d.xp, d.s);
      const double ybp1 = core::math::deval(sb1, d.y, d.yp, d.s);
      const double xoc1 = ((xb1 - xle) * (xte - xle) +
                           (yb1 - yle) * (yte - yle)) /
                          chbsq;
      const double xocp1 =
          (xbp1 * (xte - xle) + ybp1 * (yte - yle)) / chbsq;
      if (xocp1 == 0.0 || !std::isfinite(xocp1)) {
        result.topConverged = false;
        break;
      }
      const double dsb1 = -(xoc1 - xoc) / xocp1;
      sb1 += dsb1;
      if (std::abs(dsb1) < (d.s[n - 1] - d.s[0]) * 1.0e-8) {
        break;
      }
      if (iter == 8) {
        result.topConverged = false;
      }
    }

    double sb2 = d.s[0];
    for (std::size_t i = n; i-- > 0;) {
      const double xoc2 = ((d.x[i] - xle) * (xte - xle) +
                           (d.y[i] - yle) * (yte - yle)) /
                          chbsq;
      sb2 = d.s[i];
      if (xoc2 <= xoc) {
        break;
      }
      if (i == 0) {
        result.bottomFound = false;
      }
    }
    for (int iter = 1; iter <= 8; ++iter) {
      const double xb2 = core::math::seval(sb2, d.x, d.xp, d.s);
      const double yb2 = core::math::seval(sb2, d.y, d.yp, d.s);
      const double xbp2 = core::math::deval(sb2, d.x, d.xp, d.s);
      const double ybp2 = core::math::deval(sb2, d.y, d.yp, d.s);
      const double xoc2 = ((xb2 - xle) * (xte - xle) +
                           (yb2 - yle) * (yte - yle)) /
                          chbsq;
      const double xocp2 =
          (xbp2 * (xte - xle) + ybp2 * (yte - yle)) / chbsq;
      if (xocp2 == 0.0 || !std::isfinite(xocp2)) {
        result.bottomConverged = false;
        break;
      }
      const double dsb2 = -(xoc2 - xoc) / xocp2;
      sb2 += dsb2;
      if (std::abs(dsb2) < (d.s[n - 1] - d.s[0]) * 1.0e-8) {
        break;
      }
      if (iter == 8) {
        result.bottomConverged = false;
      }
    }

    result.topX = core::math::seval(sb1, d.x, d.xp, d.s);
    result.topY = core::math::seval(sb1, d.y, d.yp, d.s);
    result.bottomX = core::math::seval(sb2, d.x, d.xp, d.s);
    result.bottomY = core::math::seval(sb2, d.y, d.yp, d.s);
    result.middleX = result.topX * yot + result.bottomX * (1.0 - yot);
    result.middleY = result.topY * yot + result.bottomY * (1.0 - yot);
    if (!std::isfinite(result.topX) || !std::isfinite(result.topY) ||
        !std::isfinite(result.bottomX) ||
        !std::isfinite(result.bottomY) ||
        !std::isfinite(result.middleX) ||
        !std::isfinite(result.middleY)) {
      return failTyped<Report>(ErrorCategory::numericalFailure,
                               "geometryDesign.numericalFailure",
                               "The center-point report is not finite.");
    }
    return Result<Report>::ok(result);
  } catch (const std::exception&) {
    return failTyped<Report>(ErrorCategory::internal,
                             "geometryDesign.internal",
                             "The center-point report failed internally.");
  } catch (...) {
    return failTyped<Report>(ErrorCategory::internal,
                             "geometryDesign.internal",
                             "The center-point report failed internally.");
  }
}

Result<GeometryDesignBendingReport>
GeometryDesignWorkspace::bendingReport() const {
  using Report = GeometryDesignBendingReport;
  if (impl_ == nullptr) {
    return failTyped<Report>(ErrorCategory::invalidState,
                             "geometryDesign.noGeometry",
                             "No geometry is available.");
  }
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return Result<Report>::fail(available.error());
  }
  try {
    const auto& d = impl_->state.design;
    const core::geometry::SectionBending b =
        core::geometry::ijsect(d.x, d.y);
    Report result{b.area, b.slen, b.xmin, b.xmax, b.ymin, b.ymax,
                  b.xc,   b.yc,   b.xct,  b.yct,  b.aixx, b.aiyy,
                  b.aixxt, b.aiyyt, b.aj,  b.ajt};
    const std::array<double, 16> values{
        result.area, result.slen, result.xmin, result.xmax, result.ymin,
        result.ymax, result.xc, result.yc, result.xct, result.yct,
        result.aixx, result.aiyy, result.aixxt, result.aiyyt, result.aj,
        result.ajt};
    if (!std::all_of(values.begin(), values.end(),
                     [](double value) { return std::isfinite(value); })) {
      return failTyped<Report>(ErrorCategory::numericalFailure,
                               "geometryDesign.numericalFailure",
                               "The bending report is not finite.");
    }
    return Result<Report>::ok(result);
  } catch (const std::exception&) {
    return failTyped<Report>(ErrorCategory::internal,
                             "geometryDesign.internal",
                             "The bending report failed internally.");
  } catch (...) {
    return failTyped<Report>(ErrorCategory::internal,
                             "geometryDesign.internal",
                             "The bending report failed internally.");
  }
}

Result<GeometryDesignCangReport>
GeometryDesignWorkspace::cornerAngleReport() const {
  using Report = GeometryDesignCangReport;
  if (impl_ == nullptr) {
    return failTyped<Report>(ErrorCategory::invalidState,
                             "geometryDesign.noGeometry",
                             "No geometry is available.");
  }
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return Result<Report>::fail(available.error());
  }
  try {
    const auto& d = impl_->state.design;
    const core::geometry::CornerAngleReport r =
        core::geometry::cang(d.x, d.y);
    Report result;
    result.rows.reserve(r.angles.size());
    for (std::size_t i = 0; i < r.angles.size(); ++i) {
      const std::size_t point = i + 1;
      const double x = d.x[point];
      const double y = d.y[point];
      const double angle = r.angles[i];
      if (!std::isfinite(x) || !std::isfinite(y) ||
          !std::isfinite(angle)) {
        return failTyped<Report>(ErrorCategory::numericalFailure,
                                 "geometryDesign.numericalFailure",
                                 "The corner-angle report is not finite.");
      }
      result.rows.push_back(GeometryDesignCangRow{point, x, y, angle});
    }
    result.maxAngleDegrees = r.maxAngle;
    result.maxPointIndex = r.maxIndex;
    if (!std::isfinite(result.maxAngleDegrees)) {
      return failTyped<Report>(ErrorCategory::numericalFailure,
                               "geometryDesign.numericalFailure",
                               "The corner-angle report is not finite.");
    }
    return Result<Report>::ok(std::move(result));
  } catch (const std::exception&) {
    return failTyped<Report>(ErrorCategory::internal,
                             "geometryDesign.internal",
                             "The corner-angle report failed internally.");
  } catch (...) {
    return failTyped<Report>(ErrorCategory::internal,
                             "geometryDesign.internal",
                             "The corner-angle report failed internally.");
  }
}

Result<GeometryDesignCurvatureReport>
GeometryDesignWorkspace::curvatureReport() const {
  using Report = GeometryDesignCurvatureReport;
  if (impl_ == nullptr) {
    return failTyped<Report>(ErrorCategory::invalidState,
                             "geometryDesign.noGeometry",
                             "No geometry is available.");
  }
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return Result<Report>::fail(available.error());
  }
  try {
    const auto& d = impl_->state.design;
    const core::geometry::CurvatureReport r =
        core::geometry::clis(d.x, d.xp, d.y, d.yp, d.s);
    Report result;
    result.rows.reserve(r.rows.size());
    for (std::size_t i = 0; i < r.rows.size(); ++i) {
      const auto& row = r.rows[i];
      if (!std::isfinite(row.x) || !std::isfinite(row.y) ||
          !std::isfinite(row.s) || !std::isfinite(row.angleDeg) ||
          !std::isfinite(row.curvature)) {
        return failTyped<Report>(ErrorCategory::numericalFailure,
                                 "geometryDesign.numericalFailure",
                                 "The curvature report is not finite.");
      }
      result.rows.push_back(GeometryDesignCurvatureRow{
          i, row.x, row.y, row.s, row.angleDeg, row.curvature});
    }
    result.maxCurvature = r.maxCurvature;
    result.maxPointIndex = r.maxIndex;
    if (!std::isfinite(result.maxCurvature)) {
      return failTyped<Report>(ErrorCategory::numericalFailure,
                               "geometryDesign.numericalFailure",
                               "The curvature report is not finite.");
    }
    return Result<Report>::ok(std::move(result));
  } catch (const std::exception&) {
    return failTyped<Report>(ErrorCategory::internal,
                             "geometryDesign.internal",
                             "The curvature report failed internally.");
  } catch (...) {
    return failTyped<Report>(ErrorCategory::internal,
                             "geometryDesign.internal",
                             "The curvature report failed internally.");
  }
}

}  // namespace xfoil

// End: src/session/GeometryDesignWorkspace.cpp
