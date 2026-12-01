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

// File: src/session/CamberDesignWorkspace.cpp
// Public owning Camber Design workspace foundation. The implementation is a
// thin adapter over the confirmed CAMB initialization kernels; the public
// header exposes no core or session type.

#include "xfoil/CamberDesignWorkspace.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <optional>
#include <utility>
#include <vector>

#include "xfoil/Limits.h"
#include "xfoil/core/geometry/GeometryParameters.h"
#include "xfoil/core/geometry_design/CamberSession.h"
#include "xfoil/core/geometry_design/GeometryDesignBuffer.h"
#include "xfoil/core/math/Spline.h"

namespace xfoil {
namespace {

constexpr const char* kContext = "camberDesign";
constexpr double kCheckpointEpsilon = 1.0e-12;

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

bool nearlyEqual(double first, double second) noexcept {
  const double scale = std::max({1.0, std::abs(first), std::abs(second)});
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
         nearlyEqual(first.xbf, second.xbf) &&
         nearlyEqual(first.ybf, second.ybf) &&
         first.lbFlap == second.lbFlap;
}

bool equalCamber(const core::geometry_design::CamberSession& first,
                 const core::geometry_design::CamberSession& second) {
  return first.ncam == second.ncam &&
         first.ncadd == second.ncadd &&
         first.npadd == second.npadd &&
         equalDoubleVector(first.xcam, second.xcam) &&
         equalDoubleVector(first.ycam, second.ycam) &&
         equalDoubleVector(first.ycamp, second.ycamp) &&
         equalDoubleVector(first.pcam, second.pcam) &&
         equalDoubleVector(first.pcamp, second.pcamp) &&
         equalDoubleVector(first.xcadd, second.xcadd) &&
         equalDoubleVector(first.ycadd, second.ycadd) &&
         equalDoubleVector(first.ycadddp, second.ycadddp) &&
         equalDoubleVector(first.xpadd, second.xpadd) &&
         equalDoubleVector(first.ypadd, second.ypadd) &&
         equalDoubleVector(first.ypadddp, second.ypadddp) &&
         nearlyEqual(first.sbl, second.sbl) &&
         nearlyEqual(first.xbl, second.xbl) &&
         nearlyEqual(first.ybl, second.ybl) &&
         nearlyEqual(first.xbch, second.xbch) &&
         nearlyEqual(first.ybch, second.ybch) &&
         nearlyEqual(first.sbch, second.sbch) &&
         nearlyEqual(first.xcmref, second.xcmref) &&
         first.xlStatus == second.xlStatus;
}

struct CleanCheckpoint {
  geometry::AirfoilGeometry working;
  core::geometry_design::GeometryDesignBuffer design;
  core::geometry_design::CamberSession camber;
};

struct WorkspaceData {
  geometry::AirfoilGeometry source;
  geometry::AirfoilGeometry working;
  core::geometry_design::GeometryDesignBuffer design;
  core::geometry_design::CamberSession camber;
  std::optional<CleanCheckpoint> checkpoint;
  bool hasSource{false};
  bool dirty{false};
};

bool equalCheckpoint(const WorkspaceData& data,
                     const CleanCheckpoint& checkpoint) {
  return equalGeometry(data.working, checkpoint.working) &&
         equalDesign(data.design, checkpoint.design) &&
         equalCamber(data.camber, checkpoint.camber);
}

CleanCheckpoint currentCheckpoint(const WorkspaceData& data) {
  CleanCheckpoint checkpoint;
  checkpoint.working = data.working;
  checkpoint.design = data.design;
  checkpoint.camber = data.camber;
  return checkpoint;
}

void updateDirty(WorkspaceData& data) noexcept {
  data.dirty = !data.checkpoint.has_value() ||
               !equalCheckpoint(data, *data.checkpoint);
}

void setCleanCheckpoint(WorkspaceData& data) {
  data.checkpoint = currentCheckpoint(data);
  updateDirty(data);
}

Result<void> buildState(WorkspaceData& data) {
  const auto coordinates = data.working.coordinates();
  const std::size_t count = coordinates.size();
  if (count < 3) {
    return fail(ErrorCategory::invalidArgument,
                "camberDesign.emptyGeometry",
                "Geometry is empty or incomplete.");
  }
  if (count > limits::maxInputCoordinates) {
    return fail(ErrorCategory::capacityExceeded,
                "camberDesign.capacityExceeded",
                "The geometry exceeds the supported capacity.");
  }
  for (const Point2D point : coordinates) {
    if (!finite(point.x) || !finite(point.y)) {
      return fail(ErrorCategory::invalidArgument,
                  "camberDesign.nonFiniteGeometry",
                  "The geometry contains a non-finite coordinate.");
    }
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
    return fail(ErrorCategory::internal, "camberDesign.internal",
                "The geometry initialization failed.");
  } catch (...) {
    return fail(ErrorCategory::internal, "camberDesign.internal",
                "The geometry initialization failed.");
  }

  design.lgSame = false;
  design.lgSym = false;

  if (!finite(design.metrics.chord) || !(design.metrics.chord > 0.0)) {
    return fail(ErrorCategory::invalidArgument,
                "camberDesign.degenerateGeometry",
                "The geometry has a degenerate chord.");
  }

  core::geometry_design::CamberSession camber;
  try {
    camber = core::geometry_design::initCamberSession(design);
  } catch (const std::invalid_argument&) {
    return fail(ErrorCategory::invalidArgument,
                "camberDesign.degenerateGeometry",
                "The geometry cannot initialize the CAMB state.");
  } catch (const std::exception&) {
    return fail(ErrorCategory::internal, "camberDesign.internal",
                "The CAMB initialization failed.");
  } catch (...) {
    return fail(ErrorCategory::internal, "camberDesign.internal",
                "The CAMB initialization failed.");
  }

  if (camber.ncam < 2 || camber.xcam.size() != camber.ncam ||
      camber.ycam.size() != camber.ncam ||
      !finite(camber.xcam.front()) || !finite(camber.xcam.back()) ||
      !finite(camber.sbch) || !(camber.sbch > 0.0)) {
    return fail(ErrorCategory::invalidArgument,
                "camberDesign.degenerateGeometry",
                "The geometry cannot initialize a valid camber state.");
  }

  data.design = std::move(design);
  data.camber = std::move(camber);
  return Result<void>::ok();
}

Result<void> requireGeometry(const WorkspaceData& data) {
  if (!data.hasSource || data.source.empty()) {
    return fail(ErrorCategory::invalidState, "camberDesign.noGeometry",
                "No geometry is available.");
  }
  return Result<void>::ok();
}

}  // namespace

class CamberDesignWorkspace::Impl {
 public:
  WorkspaceData state;
};

CamberDesignWorkspace::CamberDesignWorkspace()
    : impl_(std::make_unique<Impl>()) {}

CamberDesignWorkspace::~CamberDesignWorkspace() = default;

CamberDesignWorkspace::CamberDesignWorkspace(
    CamberDesignWorkspace&&) noexcept = default;

CamberDesignWorkspace& CamberDesignWorkspace::operator=(
    CamberDesignWorkspace&&) noexcept = default;

Result<void> CamberDesignWorkspace::adopt(
    const geometry::AirfoilGeometry& geometry) {
  WorkspaceData candidate;
  candidate.source = geometry;
  candidate.working = geometry;
  candidate.hasSource = true;

  const Result<void> built = buildState(candidate);
  if (built.isErr()) {
    return built;
  }
  setCleanCheckpoint(candidate);
  impl_->state = std::move(candidate);
  return Result<void>::ok();
}

bool CamberDesignWorkspace::hasGeometry() const noexcept {
  return impl_ != nullptr && impl_->state.hasSource &&
         !impl_->state.source.empty();
}

const geometry::AirfoilGeometry&
CamberDesignWorkspace::sourceGeometry() const noexcept {
  static const geometry::AirfoilGeometry empty;
  if (impl_ == nullptr) {
    return empty;
  }
  return impl_->state.source;
}

geometry::AirfoilGeometry CamberDesignWorkspace::workingGeometry() const {
  if (impl_ == nullptr) {
    return {};
  }
  return impl_->state.working;
}

CamberDesignOutput CamberDesignWorkspace::output() const {
  CamberDesignOutput result;
  if (impl_ != nullptr) {
    result.geometry = impl_->state.working;
  }
  return result;
}

bool CamberDesignWorkspace::isDirty() const noexcept {
  return impl_ != nullptr && impl_->state.dirty;
}

Result<void> CamberDesignWorkspace::markClean() {
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }
  setCleanCheckpoint(impl_->state);
  return Result<void>::ok();
}

Result<void> CamberDesignWorkspace::resetToSource() {
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }

  WorkspaceData candidate;
  candidate.source = impl_->state.source;
  candidate.working = candidate.source;
  candidate.hasSource = true;

  const Result<void> built = buildState(candidate);
  if (built.isErr()) {
    return built;
  }
  setCleanCheckpoint(candidate);
  impl_->state = std::move(candidate);
  return Result<void>::ok();
}

}  // namespace xfoil

// End: src/session/CamberDesignWorkspace.cpp
