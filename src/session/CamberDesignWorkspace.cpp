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

template <typename T>
Result<T> failAs(ErrorCategory category, const char* code,
                 const char* message) {
  return Result<T>::fail(makeError(category, code, message));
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

enum class StagingSource {
  none,
  camberPoints,
  loadingPoints
};

struct CleanCheckpoint {
  geometry::AirfoilGeometry working;
  core::geometry_design::GeometryDesignBuffer design;
  core::geometry_design::CamberSession camber;
  StagingSource stagingSource{StagingSource::none};
  std::optional<AddedLoadingSummary> loadingSummary;
};

struct WorkspaceData {
  geometry::AirfoilGeometry source;
  geometry::AirfoilGeometry working;
  core::geometry_design::GeometryDesignBuffer design;
  core::geometry_design::CamberSession camber;
  std::optional<CleanCheckpoint> checkpoint;
  StagingSource stagingSource{StagingSource::none};
  std::optional<AddedLoadingSummary> loadingSummary;
  bool hasSource{false};
  bool dirty{false};
};

bool equalSummary(const std::optional<AddedLoadingSummary>& first,
                  const std::optional<AddedLoadingSummary>& second) {
  if (first.has_value() != second.has_value()) {
    return false;
  }
  if (!first.has_value()) {
    return true;
  }
  return nearlyEqual(first->deltaLiftCoefficient,
                     second->deltaLiftCoefficient) &&
         nearlyEqual(first->deltaMomentCoefficient,
                     second->deltaMomentCoefficient);
}

bool equalCheckpoint(const WorkspaceData& data,
                     const CleanCheckpoint& checkpoint) {
  return equalGeometry(data.working, checkpoint.working) &&
         equalDesign(data.design, checkpoint.design) &&
         equalCamber(data.camber, checkpoint.camber) &&
         data.stagingSource == checkpoint.stagingSource &&
         equalSummary(data.loadingSummary, checkpoint.loadingSummary);
}

CleanCheckpoint currentCheckpoint(const WorkspaceData& data) {
  CleanCheckpoint checkpoint;
  checkpoint.working = data.working;
  checkpoint.design = data.design;
  checkpoint.camber = data.camber;
  checkpoint.stagingSource = data.stagingSource;
  checkpoint.loadingSummary = data.loadingSummary;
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
  data.stagingSource = StagingSource::none;
  data.loadingSummary.reset();
  return Result<void>::ok();
}

Result<void> requireGeometry(const WorkspaceData& data) {
  if (!data.hasSource || data.source.empty()) {
    return fail(ErrorCategory::invalidState, "camberDesign.noGeometry",
                "No geometry is available.");
  }
  return Result<void>::ok();
}

bool inUnitInterval(double value) noexcept {
  return value >= 0.0 && value <= 1.0;
}

bool finiteSummary(const AddedLoadingSummary& summary) noexcept {
  return finite(summary.deltaLiftCoefficient) &&
         finite(summary.deltaMomentCoefficient);
}

AddedLoadingSummary toPublicSummary(
    const core::geometry_design::LoadingIntegrals& integrals) {
  AddedLoadingSummary summary;
  summary.deltaLiftCoefficient = integrals.clx;
  summary.deltaMomentCoefficient = integrals.cmx;
  return summary;
}

bool finiteSpan(std::span<const double> values) noexcept {
  for (double value : values) {
    if (!finite(value)) {
      return false;
    }
  }
  return true;
}

Result<void> validateCamberPoints(
    std::span<const AddedCamberPoint> points) {
  if (points.size() < 2) {
    return fail(ErrorCategory::invalidArgument,
                "camberDesign.invalidStations",
                "At least two Added-Camber points are required.");
  }
  if (points.size() > core::camberTableCapacity) {
    return fail(ErrorCategory::capacityExceeded,
                "camberDesign.capacityExceeded",
                "The Added-Camber point list exceeds the supported capacity.");
  }
  for (const AddedCamberPoint& point : points) {
    if (!finite(point.x) || !finite(point.y)) {
      return fail(ErrorCategory::invalidArgument,
                  "camberDesign.nonFiniteParameter",
                  "The Added-Camber points contain a non-finite value.");
    }
    if (!inUnitInterval(point.x)) {
      return fail(ErrorCategory::invalidArgument,
                  "camberDesign.invalidStations",
                  "Added-Camber x/c must lie within [0,1].");
    }
  }
  return Result<void>::ok();
}

Result<void> validateLoadingPoints(
    std::span<const AddedLoadingPoint> points) {
  if (points.size() < 2) {
    return fail(ErrorCategory::invalidArgument,
                "camberDesign.loadingTooFewPoints",
                "At least two Added-Loading points are required.");
  }
  if (points.size() > core::camberTableCapacity) {
    return fail(ErrorCategory::capacityExceeded,
                "camberDesign.capacityExceeded",
                "The Added-Loading point list exceeds the supported capacity.");
  }

  std::size_t leadingEdgeCount = 0;
  std::size_t trailingEdgeCount = 0;
  std::vector<double> stations;
  stations.reserve(points.size());
  for (const AddedLoadingPoint& point : points) {
    if (!finite(point.x) || !finite(point.deltaCp)) {
      return fail(ErrorCategory::invalidArgument,
                  "camberDesign.nonFiniteParameter",
                  "The Added-Loading points contain a non-finite value.");
    }
    if (!inUnitInterval(point.x)) {
      return fail(ErrorCategory::invalidArgument,
                  "camberDesign.invalidStations",
                  "Added-Loading x/c must lie within [0,1].");
    }
    if (point.x == 0.0) {
      ++leadingEdgeCount;
    }
    if (point.x == 1.0) {
      ++trailingEdgeCount;
    }
    stations.push_back(point.x);
  }

  if (leadingEdgeCount != 1 || trailingEdgeCount != 1) {
    return fail(ErrorCategory::invalidArgument,
                "camberDesign.invalidStations",
                "Added Loading requires exactly one x/c = 0 and one "
                "x/c = 1 point.");
  }

  std::sort(stations.begin(), stations.end());
  for (std::size_t index = 0; index < stations.size();) {
    std::size_t end = index + 1;
    while (end < stations.size() && stations[end] == stations[index]) {
      ++end;
    }
    const double station = stations[index];
    if (station != 0.0 && station != 1.0 &&
        end - index > 2) {
      return fail(ErrorCategory::invalidArgument,
                  "camberDesign.loadingDuplicateX",
                  "At most two identical interior Added-Loading x/c values "
                  "are allowed.");
    }
    index = end;
  }
  return Result<void>::ok();
}

std::vector<core::geometry_design::CamberInputPoint> toCorePoints(
    std::span<const AddedCamberPoint> points) {
  std::vector<core::geometry_design::CamberInputPoint> converted;
  converted.reserve(points.size());
  for (const AddedCamberPoint& point : points) {
    converted.push_back({point.x, point.y});
  }
  return converted;
}

std::vector<core::geometry_design::CamberInputPoint> toCoreLoadingPoints(
    std::span<const AddedLoadingPoint> points) {
  std::vector<core::geometry_design::CamberInputPoint> converted;
  converted.reserve(points.size());
  for (const AddedLoadingPoint& point : points) {
    converted.push_back({point.x, point.deltaCp});
  }
  return converted;
}

AddedCamberPoint publicCamberPoint(
    const core::geometry_design::CamberSession& session, double x,
    double y) {
  AddedCamberPoint point;
  const double xOrigin = session.xcam.empty() ? 0.0 : session.xcam.front();
  const double determinant =
      session.xbch * session.xbch + session.ybch * session.ybch;
  if (!(determinant > 0.0)) {
    return point;
  }
  const double xGeo = x - xOrigin;
  const double yGeo = y;
  point.x = (xGeo * session.xbch + yGeo * session.ybch) / determinant;
  point.y = (-xGeo * session.ybch + yGeo * session.xbch) / determinant;
  return point;
}

AddedLoadingPoint publicLoadingPoint(
    const core::geometry_design::CamberSession& session, double x,
    double deltaCp) {
  AddedLoadingPoint point;
  const double xOrigin = session.xcam.empty() ? 0.0 : session.xcam.front();
  if (!(session.xbch > 0.0)) {
    return point;
  }
  point.x = (x - xOrigin) / session.xbch;
  point.deltaCp = deltaCp;
  return point;
}

std::vector<AddedCamberPoint> activeCamberInputPoints(
    const core::geometry_design::CamberSession& session) {
  std::vector<AddedCamberPoint> points;
  points.reserve(session.ncadd);
  for (std::size_t index = 0; index < session.ncadd; ++index) {
    points.push_back(publicCamberPoint(session, session.xcadd[index],
                                       session.ycadd[index]));
  }
  return points;
}

std::vector<AddedCamberPoint> derivedCamberPoints(
    const core::geometry_design::CamberSession& session) {
  std::vector<AddedCamberPoint> points;
  points.reserve(session.ncam);
  for (std::size_t index = 0; index < session.ncam; ++index) {
    points.push_back(publicCamberPoint(session, session.xcam[index],
                                       session.ycam[index]));
  }
  return points;
}

std::vector<AddedLoadingPoint> activeLoadingPoints(
    const core::geometry_design::CamberSession& session) {
  std::vector<AddedLoadingPoint> points;
  points.reserve(session.npadd);
  for (std::size_t index = 0; index < session.npadd; ++index) {
    points.push_back(publicLoadingPoint(session, session.xpadd[index],
                                        session.ypadd[index]));
  }
  return points;
}

Result<void> validateSessionState(
    const core::geometry_design::CamberSession& session,
    StagingSource source) {
  if (session.ncam < 2 || session.xcam.size() != session.ncam ||
      session.ycam.size() != session.ncam ||
      session.ycamp.size() != session.ncam ||
      session.pcam.size() != session.ncam ||
      session.pcamp.size() != session.ncam ||
      session.xcadd.size() != session.ncadd ||
      session.ycadd.size() != session.ncadd ||
      session.ycadddp.size() != session.ncadd ||
      session.xpadd.size() != session.npadd ||
      session.ypadd.size() != session.npadd ||
      session.ypadddp.size() != session.npadd) {
    return fail(ErrorCategory::internal, "camberDesign.internal",
                "The CAMB staging state has inconsistent active lengths.");
  }
  if (session.ncadd > core::camberTableCapacity ||
      session.npadd > core::camberTableCapacity) {
    return fail(ErrorCategory::capacityExceeded,
                "camberDesign.capacityExceeded",
                "The CAMB staging state exceeds the supported capacity.");
  }
  if ((source == StagingSource::camberPoints && session.ncadd < 2) ||
      (source == StagingSource::loadingPoints && session.npadd < 2)) {
    return fail(ErrorCategory::invalidArgument,
                "camberDesign.invalidStations",
                "The staged definition has too few active stations.");
  }
  if (!finite(session.xbch) || !(session.xbch > 0.0) ||
      !finite(session.ybch) || !finite(session.sbch) ||
      !(session.sbch > 0.0) ||
      !finiteSpan(session.xcam) || !finiteSpan(session.ycam) ||
      !finiteSpan(session.ycamp) || !finiteSpan(session.pcam) ||
      !finiteSpan(session.pcamp) || !finiteSpan(session.xcadd) ||
      !finiteSpan(session.ycadd) || !finiteSpan(session.ycadddp) ||
      !finiteSpan(session.xpadd) || !finiteSpan(session.ypadd) ||
      !finiteSpan(session.ypadddp)) {
    return fail(ErrorCategory::internal, "camberDesign.numericalFailure",
                "The CAMB staging state contains a non-finite value.");
  }
  return Result<void>::ok();
}

Result<void> resetStaging(WorkspaceData& data) {
  try {
    data.camber = core::geometry_design::initCamberSession(
        data.design, data.camber.xcmref);
  } catch (const std::exception&) {
    return fail(ErrorCategory::internal, "camberDesign.internal",
                "The CAMB staging state could not be reset.");
  } catch (...) {
    return fail(ErrorCategory::internal, "camberDesign.internal",
                "The CAMB staging state could not be reset.");
  }
  data.stagingSource = StagingSource::none;
  data.loadingSummary.reset();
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

Result<void>
CamberDesignWorkspace::setAddedCamberFromCurrentCamberline() {
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }

  WorkspaceData candidate = impl_->state;
  const Result<void> reset = resetStaging(candidate);
  if (reset.isErr()) {
    return reset;
  }

  try {
    core::geometry_design::setAddedCamberFromCamberline(candidate.camber,
                                                        candidate.design);
  } catch (const std::invalid_argument&) {
    return fail(ErrorCategory::invalidArgument,
                "camberDesign.numericalFailure",
                "The current camber line cannot be staged.");
  } catch (const std::exception&) {
    return fail(ErrorCategory::internal,
                "camberDesign.numericalFailure",
                "The current camber line staging failed.");
  } catch (...) {
    return fail(ErrorCategory::internal, "camberDesign.internal",
                "The current camber line staging failed.");
  }

  candidate.stagingSource = StagingSource::camberPoints;
  candidate.loadingSummary.reset();
  const Result<void> checked =
      validateSessionState(candidate.camber, candidate.stagingSource);
  if (checked.isErr()) {
    return checked;
  }

  updateDirty(candidate);
  impl_->state = std::move(candidate);
  return Result<void>::ok();
}

Result<void> CamberDesignWorkspace::setAddedCamberFromPoints(
    std::span<const AddedCamberPoint> points) {
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }
  const Result<void> valid = validateCamberPoints(points);
  if (valid.isErr()) {
    return valid;
  }

  WorkspaceData candidate = impl_->state;
  const Result<void> reset = resetStaging(candidate);
  if (reset.isErr()) {
    return reset;
  }

  const std::vector<core::geometry_design::CamberInputPoint> corePoints =
      toCorePoints(points);
  try {
    core::geometry_design::inputAddedCamberPoints(candidate.camber,
                                                  corePoints);
  } catch (const std::invalid_argument&) {
    return fail(ErrorCategory::invalidArgument,
                "camberDesign.invalidStations",
                "The Added-Camber points do not define a valid station set.");
  } catch (const std::exception&) {
    return fail(ErrorCategory::internal,
                "camberDesign.numericalFailure",
                "The Added-Camber staging failed.");
  } catch (...) {
    return fail(ErrorCategory::internal, "camberDesign.internal",
                "The Added-Camber staging failed.");
  }

  candidate.stagingSource = StagingSource::camberPoints;
  candidate.loadingSummary.reset();
  const Result<void> checked =
      validateSessionState(candidate.camber, candidate.stagingSource);
  if (checked.isErr()) {
    return checked;
  }

  updateDirty(candidate);
  impl_->state = std::move(candidate);
  return Result<void>::ok();
}

Result<AddedLoadingSummary>
CamberDesignWorkspace::setAddedLoadingFromPoints(
    std::span<const AddedLoadingPoint> points) {
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return Result<AddedLoadingSummary>::fail(available.error());
  }
  const Result<void> valid = validateLoadingPoints(points);
  if (valid.isErr()) {
    return Result<AddedLoadingSummary>::fail(valid.error());
  }

  WorkspaceData candidate = impl_->state;
  const Result<void> reset = resetStaging(candidate);
  if (reset.isErr()) {
    return Result<AddedLoadingSummary>::fail(reset.error());
  }

  const std::vector<core::geometry_design::CamberInputPoint> corePoints =
      toCoreLoadingPoints(points);
  core::geometry_design::LoadingIntegrals integrals;
  try {
    integrals = core::geometry_design::inputAddedLoadingPoints(
        candidate.camber, corePoints);
  } catch (const std::invalid_argument&) {
    return failAs<AddedLoadingSummary>(
        ErrorCategory::invalidArgument, "camberDesign.invalidStations",
        "The Added-Loading points do not define a valid station set.");
  } catch (const std::exception&) {
    return failAs<AddedLoadingSummary>(
        ErrorCategory::internal, "camberDesign.numericalFailure",
        "The Added-Loading staging failed.");
  } catch (...) {
    return failAs<AddedLoadingSummary>(
        ErrorCategory::internal, "camberDesign.internal",
        "The Added-Loading staging failed.");
  }

  if (candidate.camber.npadd != points.size()) {
    return failAs<AddedLoadingSummary>(
        ErrorCategory::internal, "camberDesign.internal",
        "The staged Added Loading does not match the explicit points.");
  }

  const AddedLoadingSummary summary = toPublicSummary(integrals);
  if (!finiteSummary(summary)) {
    return failAs<AddedLoadingSummary>(
        ErrorCategory::internal, "camberDesign.numericalFailure",
        "The Added-Loading summary is not finite.");
  }

  candidate.stagingSource = StagingSource::loadingPoints;
  candidate.loadingSummary = summary;
  const Result<void> checked =
      validateSessionState(candidate.camber, candidate.stagingSource);
  if (checked.isErr()) {
    return Result<AddedLoadingSummary>::fail(checked.error());
  }

  updateDirty(candidate);
  impl_->state = std::move(candidate);
  return Result<AddedLoadingSummary>::ok(summary);
}

Result<std::optional<AddedLoadingSummary>>
CamberDesignWorkspace::scaleStagedAddition(double factor) {
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return Result<std::optional<AddedLoadingSummary>>::fail(
        available.error());
  }
  if (!finite(factor)) {
    return failAs<std::optional<AddedLoadingSummary>>(
        ErrorCategory::invalidArgument, "camberDesign.nonFiniteParameter",
        "The staging scale factor must be finite.");
  }
  if (impl_->state.stagingSource == StagingSource::none) {
    return Result<std::optional<AddedLoadingSummary>>::ok(std::nullopt);
  }
  if (factor == 1.0) {
    return Result<std::optional<AddedLoadingSummary>>::ok(
        impl_->state.stagingSource == StagingSource::loadingPoints
            ? impl_->state.loadingSummary
            : std::nullopt);
  }

  WorkspaceData candidate = impl_->state;
  core::geometry_design::LoadingIntegrals integrals;
  try {
    integrals = core::geometry_design::scaleAddedCamberAllActive(
        candidate.camber, factor);
  } catch (const std::invalid_argument&) {
    return failAs<std::optional<AddedLoadingSummary>>(
        ErrorCategory::invalidArgument, "camberDesign.numericalFailure",
        "The staged definition cannot be scaled.");
  } catch (const std::exception&) {
    return failAs<std::optional<AddedLoadingSummary>>(
        ErrorCategory::internal, "camberDesign.numericalFailure",
        "The staging scale operation failed.");
  } catch (...) {
    return failAs<std::optional<AddedLoadingSummary>>(
        ErrorCategory::internal, "camberDesign.internal",
        "The staging scale operation failed.");
  }

  const AddedLoadingSummary summary = toPublicSummary(integrals);
  if (!finiteSummary(summary)) {
    return failAs<std::optional<AddedLoadingSummary>>(
        ErrorCategory::internal, "camberDesign.numericalFailure",
        "The scaled Added-Loading summary is not finite.");
  }

  const bool hasLoadingSummary =
      candidate.stagingSource == StagingSource::loadingPoints;
  if (hasLoadingSummary) {
    candidate.loadingSummary = summary;
  } else {
    candidate.loadingSummary.reset();
  }
  const Result<void> checked =
      validateSessionState(candidate.camber, candidate.stagingSource);
  if (checked.isErr()) {
    return Result<std::optional<AddedLoadingSummary>>::fail(
        checked.error());
  }

  updateDirty(candidate);
  impl_->state = std::move(candidate);
  return Result<std::optional<AddedLoadingSummary>>::ok(
      hasLoadingSummary
          ? std::optional<AddedLoadingSummary>(summary)
          : std::nullopt);
}

Result<void> CamberDesignWorkspace::clearStagedAddition() {
  const Result<void> available = requireGeometry(impl_->state);
  if (available.isErr()) {
    return available;
  }

  WorkspaceData candidate = impl_->state;
  const Result<void> reset = resetStaging(candidate);
  if (reset.isErr()) {
    return reset;
  }
  updateDirty(candidate);
  impl_->state = std::move(candidate);
  return Result<void>::ok();
}

bool CamberDesignWorkspace::hasStagedAddition() const noexcept {
  return impl_ != nullptr &&
         impl_->state.stagingSource != StagingSource::none;
}

std::vector<AddedCamberPoint>
CamberDesignWorkspace::addedCamberPoints() const {
  if (impl_ == nullptr ||
      impl_->state.stagingSource == StagingSource::none) {
    return {};
  }
  if (impl_->state.stagingSource == StagingSource::camberPoints) {
    return activeCamberInputPoints(impl_->state.camber);
  }
  return derivedCamberPoints(impl_->state.camber);
}

std::vector<AddedLoadingPoint>
CamberDesignWorkspace::addedLoadingPoints() const {
  if (impl_ == nullptr ||
      impl_->state.stagingSource != StagingSource::loadingPoints) {
    return {};
  }
  return activeLoadingPoints(impl_->state.camber);
}

std::optional<AddedLoadingSummary>
CamberDesignWorkspace::addedLoadingSummary() const {
  if (impl_ == nullptr ||
      impl_->state.stagingSource != StagingSource::loadingPoints) {
    return std::nullopt;
  }
  return impl_->state.loadingSummary;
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
