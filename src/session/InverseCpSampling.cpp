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
// Canonical MDES Cp sampling grid from the initialized inverse state.
// SSPEC/XSPOC/QGAMM/SSPLE come from the session inverse state; the
// stagnation point comes from the canonical STFIND sign change. No second
// inverse numerics and no file/GUI access.

#include "xfoil/session/InverseCpSampling.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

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

void insertOrMerge(std::vector<InverseCpSampleLocation>& samples, double sspec,
                   double xOverChord, InverseCpSide side,
                   InverseQSign qSign) {
  const auto position = std::lower_bound(
      samples.begin(), samples.end(), sspec,
      [](const InverseCpSampleLocation& sample, double value) {
        return sample.normalizedArcLength < value;
      });
  if (position != samples.end() && position->normalizedArcLength == sspec) {
    position->xOverChord = xOverChord;
    position->side = side;
    position->qSign = qSign;
    return;
  }
  InverseCpSampleLocation sample;
  sample.normalizedArcLength = sspec;
  sample.xOverChord = xOverChord;
  sample.side = side;
  sample.qSign = qSign;
  samples.insert(position, sample);
}

}  // namespace

MdesCpSamplingGrid buildMdesCpSamplingGrid(
    const SessionComposition& session) {
  MdesCpSamplingGrid result;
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
    result.message = "Canonical MDES stagnation point not found";
    return result;
  }
  const double sst = stagnation.sst;
  const double ssple = shared.ssple;
  if (!finite(ssple) || ssple < 0.0 || ssple > 1.0) {
    result.message = "Canonical leading-edge arc length is invalid";
    return result;
  }

  std::vector<InverseCpSampleLocation> samples;
  samples.reserve(static_cast<std::size_t>(nsp) + 2);
  for (int index = 0; index < nsp; ++index) {
    const std::size_t i = static_cast<std::size_t>(index);
    InverseCpSampleLocation sample;
    sample.normalizedArcLength = shared.sspec[i];
    // The first and last MDES stations are the upper/lower contour TE, which
    // is the chord endpoint x/c = 1 by definition. The canonical XSPOC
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
  }

  const double stagnationX = chordXAtSpec(panel, sst);
  if (!finite(stagnationX) || stagnationX < 0.0 || stagnationX > 1.0) {
    result.message = "The stagnation x/c projection is invalid";
    return result;
  }
  insertOrMerge(samples, sst, stagnationX, stagnationSide(sst, ssple),
                InverseQSign::stagnation);

  // The shared geometric leading-edge node (SSPLE, x/c = 0) is inserted so
  // that a full-profile Cp target can reach x/c = 0. It belongs to the
  // stagnation side; the snapshot presents it on both side curves.
  if (ssple != sst) {
    insertOrMerge(samples, ssple, 0.0, stagnationSide(sst, ssple),
                  signAt(ssple, sst));
  }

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
  result.ok = true;
  return result;
}

}  // namespace xfoil::session

// End: src/session/InverseCpSampling.cpp
