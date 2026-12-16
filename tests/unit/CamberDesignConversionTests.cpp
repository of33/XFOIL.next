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

// File: tests/unit/CamberDesignConversionTests.cpp
// Public contract tests for the pure Analysis-Cp to Added-Loading conversion.

#include "TestSupport.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <string>
#include <vector>

#include "xfoil/CamberDesignConversion.h"
#include "xfoil/Session.h"
#include "xfoil/core/Limits.h"
#include "xfoil/core/math/Spline.h"

namespace {

using xfoil::AddedLoadingDraft;
using xfoil::SurfaceDistribution;
using xfoil::SurfaceDistributionKind;

double thickness(double x) {
  return 0.08 * x * (1.0 - x);
}

SurfaceDistribution makeDistribution(
    const std::vector<double>& upperInterior,
    const std::vector<double>& lowerInterior,
    const std::function<double(double)>& upperCp,
    const std::function<double(double)>& lowerCp, double leX = 0.0,
    double teGap = 0.0) {
  SurfaceDistribution d;
  d.kind = SurfaceDistributionKind::inviscid;
  std::vector<double> upper = upperInterior;
  std::sort(upper.begin(), upper.end(), std::greater<double>());
  std::vector<double> lower = lowerInterior;
  std::sort(lower.begin(), lower.end());

  d.x.push_back(1.0);
  d.y.push_back(0.5 * teGap);
  d.cp.push_back(upperCp(1.0));
  for (double x : upper) {
    d.x.push_back(x);
    d.y.push_back(thickness(x));
    d.cp.push_back(upperCp(x));
  }
  d.x.push_back(leX);
  d.y.push_back(0.0);
  d.cp.push_back(upperCp(leX));
  for (double x : lower) {
    d.x.push_back(x);
    d.y.push_back(-thickness(x));
    d.cp.push_back(lowerCp(x));
  }
  d.x.push_back(1.0);
  d.y.push_back(-0.5 * teGap);
  d.cp.push_back(lowerCp(1.0));
  return d;
}

std::size_t leadingEdgeIndex(const SurfaceDistribution& d) {
  std::size_t le = 0;
  for (std::size_t i = 1; i < d.x.size(); ++i) {
    if (d.x[i] < d.x[le]) {
      le = i;
    }
  }
  return le;
}

double canonicalSideCp(const SurfaceDistribution& d, bool upper, double x) {
  const std::size_t le = leadingEdgeIndex(d);
  const std::size_t begin = upper ? 0 : le;
  const std::size_t end = upper ? le : d.x.size() - 1;
  std::vector<double> s(d.x.size());
  std::vector<double> xp(d.x.size());
  std::vector<double> cpp(d.x.size());
  xfoil::core::math::scalc(d.x, d.y, s);
  xfoil::core::math::spline(d.x, s, xp);
  xfoil::core::math::spline(d.cp, s, cpp);
  const double teS = upper ? s[begin] : s[end];
  double si = s[le] + x * (teS - s[le]);
  const auto status = xfoil::core::math::sinvrt(si, x, d.x, xp, s);
  CHECK(status == xfoil::core::math::Diagnostic::completed);
  return xfoil::core::math::seval(si, d.cp, cpp, s);
}

double linearSideCp(const SurfaceDistribution& d, bool upper, double x) {
  const std::size_t le = leadingEdgeIndex(d);
  const std::size_t begin = upper ? 0 : le;
  const std::size_t end = upper ? le : d.x.size() - 1;
  for (std::size_t i = begin; i < end; ++i) {
    const double x0 = d.x[i];
    const double x1 = d.x[i + 1];
    const double lo = std::min(x0, x1);
    const double hi = std::max(x0, x1);
    if (x >= lo && x <= hi) {
      const double t = (x - x0) / (x1 - x0);
      return d.cp[i] + t * (d.cp[i + 1] - d.cp[i]);
    }
  }
  return std::numeric_limits<double>::quiet_NaN();
}

void expectError(const xfoil::Result<AddedLoadingDraft>& result,
                 const std::string& code) {
  CHECK(result.isErr());
  if (result.isErr()) {
    CHECK_EQ(result.error().code, code);
  }
}

}  // namespace

TEST(unit, CamberDesignConversionSymmetricLoadingIsZero) {
  const SurfaceDistribution d = makeDistribution(
      {0.8, 0.5, 0.2}, {0.2, 0.5, 0.8},
      [](double) { return -1.25; }, [](double) { return -1.25; });
  const auto result = xfoil::addedLoadingFromSurfaceDistribution(d);
  CHECK(result.isOk());
  if (result.isErr()) {
    return;
  }
  CHECK_EQ(result.value().points.size(), 5u);
  for (const auto& point : result.value().points) {
    CHECK_NEAR(point.deltaCp, 0.0, 0.0, 0.0);
  }
}

TEST(unit, CamberDesignConversionAsymmetricSignAndEndpoints) {
  const SurfaceDistribution d = makeDistribution(
      {0.8, 0.5, 0.2}, {0.2, 0.5, 0.8},
      [](double) { return -2.0; }, [](double) { return -1.0; });
  const auto result = xfoil::addedLoadingFromSurfaceDistribution(d);
  CHECK(result.isOk());
  if (result.isErr()) {
    return;
  }
  const auto& points = result.value().points;
  CHECK_EQ(points.front().x, 0.0);
  CHECK_EQ(points.front().deltaCp, 0.0);
  CHECK_EQ(points.back().x, 1.0);
  CHECK_NEAR(points.back().deltaCp, 1.0, 0.0, 0.0);
  for (std::size_t i = 1; i + 1 < points.size(); ++i) {
    CHECK_NEAR(points[i].deltaCp, 1.0, 1.0e-12, 1.0e-12);
  }
}

TEST(unit, CamberDesignConversionAcceptsViscousKind) {
  SurfaceDistribution d = makeDistribution(
      {0.6, 0.3}, {0.4, 0.7},
      [](double) { return -1.5; }, [](double) { return -0.5; });
  d.kind = SurfaceDistributionKind::viscous;
  const auto result = xfoil::addedLoadingFromSurfaceDistribution(d);
  CHECK(result.isOk());
  if (result.isOk()) {
    CHECK(!result.value().points.empty());
  }
}

TEST(unit, CamberDesignConversionOwnsResultAndLeavesInputUnchanged) {
  SurfaceDistribution d = makeDistribution(
      {0.8, 0.4}, {0.2, 0.6},
      [](double x) { return -1.0 - x; }, [](double x) { return -0.5 - x; });
  const SurfaceDistribution snapshot = d;
  auto result = xfoil::addedLoadingFromSurfaceDistribution(d);
  CHECK(result.isOk());
  if (result.isErr()) {
    return;
  }
  CHECK_EQ(d.x.size(), snapshot.x.size());
  for (std::size_t i = 0; i < d.x.size(); ++i) {
    CHECK_EQ(d.x[i], snapshot.x[i]);
    CHECK_EQ(d.y[i], snapshot.y[i]);
    CHECK_EQ(d.cp[i], snapshot.cp[i]);
  }
  AddedLoadingDraft draft = result.value();
  const auto before = draft.points;
  d.x[0] = 0.25;
  CHECK_EQ(draft.points.size(), before.size());
  CHECK_EQ(draft.points.front().x, 0.0);
  draft.points[0].deltaCp = 99.0;
  CHECK_NEAR(result.value().points[0].deltaCp, 0.0, 0.0, 0.0);
}

TEST(unit, CamberDesignConversionUnionStations) {
  const SurfaceDistribution d = makeDistribution(
      {0.8, 0.6, 0.3}, {0.1, 0.4, 0.9},
      [](double) { return -2.0; }, [](double) { return -1.0; });
  const auto result = xfoil::addedLoadingFromSurfaceDistribution(d);
  CHECK(result.isOk());
  if (result.isErr()) {
    return;
  }
  const std::vector<double> expected = {0.0, 0.1, 0.3, 0.4, 0.6, 0.8, 0.9,
                                        1.0};
  const auto& points = result.value().points;
  CHECK_EQ(points.size(), expected.size());
  if (points.size() == expected.size()) {
    for (std::size_t i = 0; i < points.size(); ++i) {
      CHECK_EQ(points[i].x, expected[i]);
    }
  }
}

TEST(unit, CamberDesignConversionCrossSideDuplicateAndNearDuplicate) {
  const SurfaceDistribution duplicate = makeDistribution(
      {0.5, 0.8}, {0.2, 0.5},
      [](double) { return -2.0; }, [](double) { return -1.0; });
  const auto duplicateResult =
      xfoil::addedLoadingFromSurfaceDistribution(duplicate);
  CHECK(duplicateResult.isOk());
  if (duplicateResult.isOk()) {
    const auto& points = duplicateResult.value().points;
    CHECK_EQ(points.size(), 5u);
    CHECK_EQ(points[2].x, 0.5);
  }

  const SurfaceDistribution nearDuplicate = makeDistribution(
      {0.5000001, 0.8}, {0.2, 0.5},
      [](double) { return -2.0; }, [](double) { return -1.0; });
  const auto nearResult =
      xfoil::addedLoadingFromSurfaceDistribution(nearDuplicate);
  CHECK(nearResult.isOk());
  if (nearResult.isOk()) {
    const auto& points = nearResult.value().points;
    CHECK_EQ(points.size(), 6u);
    bool foundExact = false;
    bool foundNear = false;
    for (const auto& point : points) {
      foundExact = foundExact || point.x == 0.5;
      foundNear = foundNear || point.x == 0.5000001;
    }
    CHECK(foundExact);
    CHECK(foundNear);
  }
}

TEST(unit, CamberDesignConversionPositiveLeadingEdgeStationMapsToZero) {
  const SurfaceDistribution d = makeDistribution(
      {0.5}, {0.5}, [](double) { return -2.0; },
      [](double) { return -1.0; }, 1.0e-5, 0.002);
  const auto result = xfoil::addedLoadingFromSurfaceDistribution(d);
  CHECK(result.isOk());
  if (result.isErr()) {
    return;
  }
  const auto& points = result.value().points;
  CHECK_EQ(points.size(), 3u);
  CHECK_EQ(points.front().x, 0.0);
  CHECK_EQ(points.front().deltaCp, 0.0);
  CHECK_EQ(points[1].x, 0.5);
  CHECK_EQ(points.back().x, 1.0);
}

TEST(unit, CamberDesignConversionOpenAndSharpTrailingEdge) {
  for (double teGap : {0.0, 0.02}) {
    const SurfaceDistribution d = makeDistribution(
        {0.7, 0.3}, {0.2, 0.8},
        [](double x) { return -2.0 - 0.5 * x; },
        [](double x) { return -1.0 + 0.25 * x; }, 1.0e-5, teGap);
    const auto result = xfoil::addedLoadingFromSurfaceDistribution(d);
    CHECK(result.isOk());
    if (result.isOk()) {
      CHECK_EQ(result.value().points.front().x, 0.0);
      CHECK_EQ(result.value().points.back().x, 1.0);
      CHECK_NEAR(result.value().points.back().deltaCp,
                 1.0 + 0.75 * 1.0, 1.0e-12, 1.0e-12);
    }
  }
}

TEST(unit, CamberDesignConversionSplineMatchesCanonicalDcpout) {
  const SurfaceDistribution d = makeDistribution(
      {0.8, 0.6, 0.3}, {0.1, 0.4, 0.9},
      [](double x) { return -2.0 + 1.5 * std::sin(10.0 * x); },
      [](double x) { return -1.0 - 1.0 * std::cos(8.0 * x); });
  const auto result = xfoil::addedLoadingFromSurfaceDistribution(d);
  CHECK(result.isOk());
  if (result.isErr()) {
    return;
  }
  const double upperOnly = 0.4;
  const double lowerOnly = 0.6;
  const double expectedUpper =
      canonicalSideCp(d, true, upperOnly);
  const double expectedLower =
      canonicalSideCp(d, false, lowerOnly);
  bool checked = false;
  for (const auto& point : result.value().points) {
    if (point.x == upperOnly) {
      const double expected =
          canonicalSideCp(d, false, upperOnly) -
          canonicalSideCp(d, true, upperOnly);
      CHECK_NEAR(point.deltaCp, expected, 1.0e-12, 1.0e-12);
      checked = true;
    }
    if (point.x == lowerOnly) {
      const double expected =
          canonicalSideCp(d, false, lowerOnly) -
          canonicalSideCp(d, true, lowerOnly);
      CHECK_NEAR(point.deltaCp, expected, 1.0e-12, 1.0e-12);
      checked = true;
    }
  }
  CHECK(checked);
  const double linearUpper = linearSideCp(d, true, upperOnly);
  CHECK(std::abs(linearUpper - expectedUpper) > 1.0e-8);
  const double linearLower = linearSideCp(d, false, lowerOnly);
  CHECK(std::abs(linearLower - expectedLower) > 1.0e-8);
}

TEST(unit, CamberDesignConversionRealInviscidSurface) {
  xfoil::Session session;
  CHECK(session.setNaca("0012").isOk());
  CHECK(session.generatePanel(xfoil::PanelingOptions{}).isOk());
  xfoil::AnalysisConfig config;
  config.reynoldsNumber = 0.0;
  config.machNumber = 0.0;
  config.viscous = false;
  config.maximumIterations = 20;
  CHECK(session.configure(config).isOk());
  const auto point = session.solveAlpha(xfoil::Degrees{4.0});
  CHECK(point.isOk());
  if (point.isErr() || !point.value().surface.has_value()) {
    return;
  }
  const SurfaceDistribution& surface = *point.value().surface;
  CHECK(surface.x.front() == 1.0);
  CHECK(surface.x.back() == 1.0);
  CHECK(surface.x[leadingEdgeIndex(surface)] > 0.0);
  const auto result = xfoil::addedLoadingFromSurfaceDistribution(surface);
  CHECK(result.isOk());
  if (result.isErr()) {
    return;
  }
  CHECK(result.value().points.size() > 2u);
  CHECK_EQ(result.value().points.front().x, 0.0);
  CHECK_EQ(result.value().points.front().deltaCp, 0.0);
  CHECK_EQ(result.value().points.back().x, 1.0);
}

TEST(unit, CamberDesignConversionValidationErrors) {
  const SurfaceDistribution good = makeDistribution(
      {0.8, 0.4}, {0.2, 0.6},
      [](double) { return -2.0; }, [](double) { return -1.0; });

  {
    SurfaceDistribution bad = good;
    bad.y.pop_back();
    expectError(xfoil::addedLoadingFromSurfaceDistribution(bad),
                "camberConversion.invalidDistribution");
  }

  {
    SurfaceDistribution bad = good;
    bad.cp[2] = std::numeric_limits<double>::quiet_NaN();
    expectError(xfoil::addedLoadingFromSurfaceDistribution(bad),
                "camberConversion.nonFiniteCp");
  }

  {
    SurfaceDistribution bad = good;
    bad.x[1] = 1.1;
    expectError(xfoil::addedLoadingFromSurfaceDistribution(bad),
                "camberConversion.invalidDistribution");
  }

  {
    SurfaceDistribution bad = good;
    bad.x.back() = 0.99;
    expectError(xfoil::addedLoadingFromSurfaceDistribution(bad),
                "camberConversion.incompleteCoverage");
  }

  {
    SurfaceDistribution bad = good;
    bad.x[1] = bad.x[0];
    expectError(xfoil::addedLoadingFromSurfaceDistribution(bad),
                "camberConversion.invalidDistribution");
  }

  {
    SurfaceDistribution bad = good;
    bad.x[2] = bad.x[0];
    expectError(xfoil::addedLoadingFromSurfaceDistribution(bad),
                "camberConversion.invalidDistribution");
  }

  {
    SurfaceDistribution bad = good;
    bad.x = {1.0, 0.8, 0.4};
    bad.y = {0.0, 0.1, 0.0};
    bad.cp = {-1.0, -1.5, -1.0};
    expectError(xfoil::addedLoadingFromSurfaceDistribution(bad),
                "camberConversion.invalidDistribution");
  }
}

TEST(unit, CamberDesignConversionCapacityIsAtomic) {
  SurfaceDistribution d;
  d.kind = SurfaceDistributionKind::inviscid;
  const std::size_t count = xfoil::core::camberTableCapacity + 2;
  const std::size_t leadingEdge = count / 2;
  d.x.reserve(count);
  d.y.reserve(count);
  d.cp.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    double x = 0.0;
    if (i <= leadingEdge) {
      x = 1.0 - static_cast<double>(i) * (1.0 - 1.0e-5) /
                        static_cast<double>(leadingEdge);
    } else {
      x = 1.0e-5 + static_cast<double>(i - leadingEdge) *
                        (1.0 - 1.0e-5) /
                        static_cast<double>(count - 1 - leadingEdge);
    }
    if (i == 0 || i + 1 == count) {
      x = 1.0;
    }
    if (i == leadingEdge) {
      x = 0.0;
    }
    d.x.push_back(x);
    const double y = (i <= leadingEdge ? 1.0 : -1.0) * thickness(x);
    d.y.push_back(y);
    d.cp.push_back(-1.0);
  }
  expectError(xfoil::addedLoadingFromSurfaceDistribution(d),
              "camberConversion.capacityExceeded");
}

TEST(unit, CamberDesignConversionCapacityBoundary) {
  SurfaceDistribution d;
  d.kind = SurfaceDistributionKind::inviscid;
  const std::size_t count = xfoil::core::camberTableCapacity + 1;
  const std::size_t leadingEdge = count / 2;
  const std::size_t sideInterior = leadingEdge - 1;
  d.x.reserve(count);
  d.y.reserve(count);
  d.cp.reserve(count);
  for (std::size_t i = 0; i <= leadingEdge; ++i) {
    double x = 1.0;
    if (i != 0) {
      x = 1.0 - static_cast<double>(i) * (1.0 - 1.0e-5) /
                        static_cast<double>(leadingEdge);
    }
    if (i == leadingEdge) {
      x = 0.0;
    }
    d.x.push_back(x);
    d.y.push_back(thickness(x));
    d.cp.push_back(-1.0);
  }
  const double lowerStep =
      (1.0 - 1.0e-5) / (static_cast<double>(sideInterior) + 0.5);
  for (std::size_t i = leadingEdge + 1; i < count; ++i) {
    double x = 1.0e-5 +
               static_cast<double>(i - leadingEdge) * lowerStep;
    if (i + 1 == count) {
      x = 1.0;
    }
    d.x.push_back(x);
    d.y.push_back(-thickness(x));
    d.cp.push_back(-1.0);
  }
  CHECK_EQ(d.x.size(), count);
  CHECK_EQ(sideInterior + 1, leadingEdge);
  const auto result = xfoil::addedLoadingFromSurfaceDistribution(d);
  CHECK(result.isOk());
  if (result.isOk()) {
    CHECK_EQ(result.value().points.size(),
             xfoil::core::camberTableCapacity);
    CHECK_EQ(result.value().points.front().x, 0.0);
    CHECK_EQ(result.value().points.back().x, 1.0);
  }
}
