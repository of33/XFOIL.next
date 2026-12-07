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

// File: src/session/InverseCpSampling.cpp
// Canonical Cp sampling grid from the initialized inverse state (MDES circle
// grid or QDES panel grid), plus the shared pure Q resampling / Cp endpoint
// helpers. No second inverse numerics and no file/GUI access.

#include "xfoil/session/InverseCpSampling.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <exception>
#include <utility>
#include <vector>

#include "xfoil/core/Limits.h"
#include "xfoil/core/inviscid/Stagnation.h"
#include "xfoil/core/math/Spline.h"
#include "xfoil/session/SessionState.h"

namespace xfoil::session {
namespace {

bool finite(double value) {
  return std::isfinite(value);
}

// Chord-projected x/c at an arbitrary SSPEC, using the same panel-geometry
// spline and projection as mapGam (core::inverse::mapGam).
double chordXAtSpec(const core::paneling::PanelGeometry& panel, double sspec) {
  const std::size_t n = panel.s.size();
  const double sn = panel.s[n - 1];
  const double sParam = sn * sspec;
  const double xic =
      core::math::seval(sParam, panel.x, panel.xp, panel.s);
  const double yic =
      core::math::seval(sParam, panel.y, panel.yp, panel.s);
  const double chx = panel.xte - panel.xle;
  const double chy = panel.yte - panel.yle;
  const double chsq = chx * chx + chy * chy;
  return ((xic - panel.xle) * chx + (yic - panel.yle) * chy) / chsq;
}

InverseCpSide sideAt(double sspec, double ssple) {
  return sspec < ssple ? InverseCpSide::upper : InverseCpSide::lower;
}

InverseCpSide stagnationSide(double sst, double ssple) {
  return sst < ssple ? InverseCpSide::upper : InverseCpSide::lower;
}

InverseQSign signAt(double sspec, double sst) {
  if (sspec < sst) {
    return InverseQSign::positive;
  }
  if (sspec > sst) {
    return InverseQSign::negative;
  }
  return InverseQSign::stagnation;
}

void insertOrMerge(std::vector<InverseCpSampleLocation>& samples,
                   std::vector<int>& sourceIndex, double sspec,
                   double xOverChord, InverseCpSide side,
                   InverseQSign qSign, int source) {
  const auto position = std::lower_bound(
      samples.begin(), samples.end(), sspec,
      [](const InverseCpSampleLocation& sample, double value) {
        return sample.normalizedArcLength < value;
      });
  if (position != samples.end() && position->normalizedArcLength == sspec) {
    position->xOverChord = xOverChord;
    position->side = side;
    position->qSign = qSign;
    // Keep the existing source index (a source station stays a source
    // station even when it also carries the stagnation/leading-edge role).
    return;
  }
  InverseCpSampleLocation sample;
  sample.normalizedArcLength = sspec;
  sample.xOverChord = xOverChord;
  sample.side = side;
  sample.qSign = qSign;
  const std::size_t offset =
      static_cast<std::size_t>(position - samples.begin());
  samples.insert(samples.begin() + static_cast<std::ptrdiff_t>(offset),
                 sample);
  sourceIndex.insert(
      sourceIndex.begin() + static_cast<std::ptrdiff_t>(offset), source);
}

}  // namespace

InverseCpSamplingGrid buildInverseCpSamplingGrid(
    const SessionComposition& session) {
  InverseCpSamplingGrid result;
  const auto& shared = session.inverse.shared;
  const int nsp = shared.nsp;
  if (nsp < 2 ||
      shared.sspec.size() != static_cast<std::size_t>(nsp) ||
      shared.qgamm.size() != static_cast<std::size_t>(nsp) ||
      shared.xspoc.size() != static_cast<std::size_t>(nsp)) {
    result.message = "Inverse current Q distribution is not initialized";
    return result;
  }
  const core::paneling::PanelGeometry& panel = session.paneling.panel;
  const std::size_t panelCount = panel.x.size();
  if (panelCount < 2 || panel.s.size() != panelCount ||
      panel.xp.size() != panelCount || panel.y.size() != panelCount ||
      panel.yp.size() != panelCount || !(panel.s[panelCount - 1] > 0.0)) {
    result.message = "Canonical panel geometry is not initialized";
    return result;
  }

  const core::inviscid::StagnationPointResult stagnation =
      core::inviscid::stfind(shared.qgamm, shared.sspec);
  if (!stagnation.found || !finite(stagnation.sst) ||
      !(stagnation.sst > 0.0) || !(stagnation.sst < 1.0)) {
    result.message = "Canonical inverse stagnation point not found";
    return result;
  }
  const double sst = stagnation.sst;
  const double ssple = shared.ssple;
  if (!finite(ssple) || ssple < 0.0 || ssple > 1.0) {
    result.message = "Canonical leading-edge arc length is invalid";
    return result;
  }

  std::vector<InverseCpSampleLocation> samples;
  std::vector<int> sourceIndex;
  samples.reserve(static_cast<std::size_t>(nsp) + 2);
  sourceIndex.reserve(static_cast<std::size_t>(nsp) + 2);
  for (int index = 0; index < nsp; ++index) {
    const std::size_t i = static_cast<std::size_t>(index);
    InverseCpSampleLocation sample;
    sample.normalizedArcLength = shared.sspec[i];
    // The first and last stations are the upper/lower contour TE, which is
    // the chord endpoint x/c = 1 by definition. The canonical XSPOC
    // projection can overshoot by roundoff on a cambered geometry; interior
    // stations keep their canonical XSPOC value unchanged.
    sample.xOverChord =
        (index == 0 || index == nsp - 1) ? 1.0 : shared.xspoc[i];
    sample.side = sideAt(sample.normalizedArcLength, ssple);
    sample.qSign = signAt(sample.normalizedArcLength, sst);
    if (!finite(sample.normalizedArcLength) || !finite(sample.xOverChord)) {
      result.message = "Canonical SSPEC/XSPOC is not finite";
      return result;
    }
    samples.push_back(sample);
    sourceIndex.push_back(index);
  }

  const double stagnationX = chordXAtSpec(panel, sst);
  if (!finite(stagnationX) || stagnationX < 0.0 || stagnationX > 1.0) {
    result.message = "The stagnation x/c projection is invalid";
    return result;
  }
  insertOrMerge(samples, sourceIndex, sst, stagnationX,
                stagnationSide(sst, ssple), InverseQSign::stagnation, -1);

  // The shared geometric leading-edge node (SSPLE, x/c = 0) is inserted so
  // that a full-profile Cp target can reach x/c = 0. It belongs to the
  // stagnation side; the snapshot presents it on both side curves. When the
  // stagnation already sits exactly at SSPLE the merge keeps the single
  // stagnation sample and pins its x/c to 0.
  insertOrMerge(samples, sourceIndex, ssple, 0.0, stagnationSide(sst, ssple),
                signAt(ssple, sst), -1);

  // The source SSPEC is strictly increasing; the two inserts preserve the
  // order. Verify the final invariant and the single stagnation explicitly.
  std::size_t stagnationCount = 0;
  for (std::size_t index = 0; index < samples.size(); ++index) {
    if (!(samples[index].normalizedArcLength >= 0.0 &&
          samples[index].normalizedArcLength <= 1.0)) {
      result.message = "The sampling SSPEC leaves [0,1]";
      return result;
    }
    if (index > 0 && !(samples[index].normalizedArcLength >
                       samples[index - 1].normalizedArcLength)) {
      result.message = "The sampling SSPEC is not strictly increasing";
      return result;
    }
    if (samples[index].qSign == InverseQSign::stagnation) {
      ++stagnationCount;
    }
  }
  if (stagnationCount != 1) {
    result.message = "The sampling grid does not have exactly one stagnation";
    return result;
  }

  result.samples = std::move(samples);
  result.sourceIndex = std::move(sourceIndex);
  result.ok = true;
  return result;
}

Result<std::vector<double>> resampleQToCpGrid(
    const std::vector<double>& q, const std::vector<double>& s,
    const std::vector<InverseCpSampleLocation>& grid,
    bool forceStagnationZero) {
  if (q.size() != s.size() || q.size() < 2) {
    return Result<std::vector<double>>::fail(
        Error::make(ErrorCategory::invalidState, "inverseCp.invalidSamplingGrid",
                    "The Q distribution is not initialized", "inverseCp"));
  }
  std::vector<double> coefficients(q.size(), 0.0);
  try {
    if (q.size() <= core::splineWorkspaceCapacity) {
      core::math::splind(q, s, coefficients, -999.0, -999.0);
    } else {
      core::math::splina(q, s, coefficients);
    }
  } catch (const std::exception&) {
    return Result<std::vector<double>>::fail(
        Error::make(ErrorCategory::numericalFailure,
                    "inverseCp.interpolationFailed",
                    "The Q resampling spline failed", "inverseCp"));
  } catch (...) {
    return Result<std::vector<double>>::fail(
        Error::make(ErrorCategory::numericalFailure,
                    "inverseCp.interpolationFailed",
                    "The Q resampling spline failed", "inverseCp"));
  }

  std::vector<double> values;
  values.reserve(grid.size());
  for (const InverseCpSampleLocation& sample : grid) {
    double value = 0.0;
    if (forceStagnationZero && sample.qSign == InverseQSign::stagnation) {
      value = 0.0;
    } else {
      try {
        value = core::math::seval(sample.normalizedArcLength, q, coefficients,
                                  s);
      } catch (const std::exception&) {
        return Result<std::vector<double>>::fail(
            Error::make(ErrorCategory::numericalFailure,
                        "inverseCp.interpolationFailed",
                        "The Q resampling evaluation failed", "inverseCp"));
      } catch (...) {
        return Result<std::vector<double>>::fail(
            Error::make(ErrorCategory::numericalFailure,
                        "inverseCp.interpolationFailed",
                        "The Q resampling evaluation failed", "inverseCp"));
      }
      if (!std::isfinite(value)) {
        return Result<std::vector<double>>::fail(
            Error::make(ErrorCategory::numericalFailure,
                        "inverseCp.numericalFailure",
                        "The resampled Q is not finite", "inverseCp"));
      }
    }
    values.push_back(value);
  }
  return Result<std::vector<double>>::ok(std::move(values));
}

InverseTargetDistribution distributionOnCpGrid(
    const std::vector<InverseCpSampleLocation>& grid,
    const std::vector<double>& q) {
  InverseTargetDistribution distribution;
  const std::size_t count = std::min(grid.size(), q.size());
  distribution.points.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    distribution.points.push_back(
        InverseTargetPoint{grid[i].normalizedArcLength, q[i]});
  }
  return distribution;
}

bool addSharedLeadingEdgePoint(InverseCpTarget& target) {
  const bool upperHas =
      !target.upper.empty() && target.upper.front().xOverChord == 0.0;
  const bool lowerHas =
      !target.lower.empty() && target.lower.front().xOverChord == 0.0;
  if (!upperHas && !lowerHas) {
    return false;
  }
  const double leadingEdgeCp = upperHas
                                   ? target.upper.front().pressureCoefficient
                                   : target.lower.front().pressureCoefficient;
  const auto prepend = [leadingEdgeCp](
                           const std::vector<InverseCpPoint>& side) {
    std::vector<InverseCpPoint> result;
    result.reserve(side.size() + 1);
    result.push_back(InverseCpPoint{0.0, leadingEdgeCp});
    for (const InverseCpPoint& point : side) {
      result.push_back(point);
    }
    return result;
  };
  if (!upperHas) {
    target.upper = prepend(target.upper);
  }
  if (!lowerHas) {
    target.lower = prepend(target.lower);
  }
  return true;
}

}  // namespace xfoil::session

// End: src/session/InverseCpSampling.cpp
