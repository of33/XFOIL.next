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

// File: src/gui/plots/GeometryDesignPlotView.cpp
// Source/working contour and hinge display for the embeddable GDES widget.

#include "plots/GeometryDesignPlotView.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <QColor>
#include <QFont>
#include <QGridLayout>
#include <QLabel>
#include <QPen>
#include <QShowEvent>
#include <QSizePolicy>
#include <QTimer>
#include <QVector>

#include "plots/InteractivePlotController.h"
#include "plots/PlotStyle.h"
#include "qcustomplot.h"

namespace xfoil::gui {
namespace {

struct Bounds {
  double xMinimum{0.0};
  double xMaximum{0.0};
  double yMinimum{0.0};
  double yMaximum{0.0};
  bool valid{false};

  void include(double x, double y) {
    if (!std::isfinite(x) || !std::isfinite(y)) {
      return;
    }
    if (!valid) {
      xMinimum = x;
      xMaximum = x;
      yMinimum = y;
      yMaximum = y;
      valid = true;
      return;
    }
    xMinimum = std::min(xMinimum, x);
    xMaximum = std::max(xMaximum, x);
    yMinimum = std::min(yMinimum, y);
    yMaximum = std::max(yMaximum, y);
  }

  void include(const FlapHinge& hinge) {
    include(hinge.x, hinge.y);
  }
};

QVector<double> contourX(const geometry::AirfoilGeometry& geometry) {
  QVector<double> values;
  values.reserve(static_cast<int>(geometry.pointCount()));
  for (const Point2D& point : geometry.coordinates()) {
    values.push_back(point.x);
  }
  return values;
}

QVector<double> contourY(const geometry::AirfoilGeometry& geometry) {
  QVector<double> values;
  values.reserve(static_cast<int>(geometry.pointCount()));
  for (const Point2D& point : geometry.coordinates()) {
    values.push_back(point.y);
  }
  return values;
}

void setCurveData(QCPCurve* curve,
                  const geometry::AirfoilGeometry& geometry) {
  QVector<double> x = contourX(geometry);
  QVector<double> y = contourY(geometry);
  QVector<double> t;
  t.reserve(x.size());
  for (int index = 0; index < x.size(); ++index) {
    t.push_back(index);
  }
  curve->setData(t, x, y, true);
}

bool finiteHinge(const std::optional<FlapHinge>& hinge) {
  return hinge.has_value() && std::isfinite(hinge->x) &&
         std::isfinite(hinge->y);
}

}  // namespace

GeometryDesignPlotView::GeometryDesignPlotView(QWidget* parent)
    : QWidget(parent) {
  auto* layout = new QGridLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);

  plot_ = new QCustomPlot(this);
  plot_->setObjectName(QStringLiteral("geometryDesignPlot"));
  plot_->setMinimumSize(0, 0);
  plot_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  plot_->xAxis->setLabel(QStringLiteral("x/c"));
  plot_->yAxis->setLabel(QStringLiteral("y/c"));

  plot_->addLayer(QStringLiteral("sourceOverlay"),
                  plot_->layer(QStringLiteral("main")),
                  QCustomPlot::limAbove);
  sourceContour_ = new QCPCurve(plot_->xAxis, plot_->yAxis);
  sourceContour_->setObjectName(QStringLiteral("sourceGeometryContour"));
  sourceContour_->setName(QStringLiteral("Source airfoil"));
  QPen sourcePen(QColor(70, 70, 70), 1.5);
  sourcePen.setStyle(Qt::CustomDashLine);
  sourcePen.setDashPattern(QList<qreal>{6.0, 4.0});
  sourceContour_->setPen(sourcePen);
  sourceContour_->setLineStyle(QCPCurve::lsLine);
  sourceContour_->setScatterStyle(QCPScatterStyle::ssNone);
  // Keep the unchanged source visibly above the working/result contour. The
  // two curves are nearly coincident after a selected-region execute, so the
  // default insertion order would hide the dashed reference.
  sourceContour_->setLayer(QStringLiteral("sourceOverlay"));

  workingContour_ = new QCPCurve(plot_->xAxis, plot_->yAxis);
  workingContour_->setObjectName(QStringLiteral("workingGeometryContour"));
  workingContour_->setName(QStringLiteral("Working airfoil"));
  workingContour_->setPen(
      QPen(QColor(32, 78, 121), 1.60, Qt::SolidLine));
  workingContour_->setLineStyle(QCPCurve::lsLine);
  workingContour_->setScatterStyle(QCPScatterStyle::ssNone);

  hingeMarker_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  hingeMarker_->setObjectName(QStringLiteral("flapHingeMarker"));
  hingeMarker_->setName(QStringLiteral("Flap hinge"));
  hingeMarker_->setLineStyle(QCPGraph::lsNone);
  hingeMarker_->setScatterStyle(QCPScatterStyle(
      QCPScatterStyle::ssDisc,
      QPen(QColor(174, 91, 18), 1.0),
      QBrush(QColor(240, 176, 90)),
      7.0));
  hingeMarker_->setAdaptiveSampling(false);

  layout->addWidget(plot_, 0, 0);

  emptyHint_ = new QLabel(QStringLiteral("No airfoil loaded"), this);
  emptyHint_->setObjectName(QStringLiteral("emptyGeometryHint"));
  emptyHint_->setAlignment(Qt::AlignCenter);
  emptyHint_->setAttribute(Qt::WA_TransparentForMouseEvents);
  QFont hintFont = emptyHint_->font();
  hintFont.setItalic(true);
  emptyHint_->setFont(hintFont);
  emptyHint_->setStyleSheet(
      QStringLiteral("color: #666666; background: transparent;"));
  layout->addWidget(emptyHint_, 0, 0, Qt::AlignCenter);

  interaction_ = new InteractivePlotController(plot_, true, true, this);
  interaction_->setFitCallback([this]() { fitVisibleData(); });
  interaction_->setMarkerToggleCallback(
      [this]() { setSampleMarkersEnabled(!sampleMarkersEnabled_); });
  interaction_->setPointSelectionEnabled(false);

  clear();
}

GeometryDesignPlotView::~GeometryDesignPlotView() = default;

void GeometryDesignPlotView::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  if (firstShow_) {
    firstShow_ = false;
    if (firstShowFitEnabled_) {
      QTimer::singleShot(0, this, [this]() { fitVisibleData(); });
    }
  }
}

void GeometryDesignPlotView::setFirstShowFitEnabled(bool enabled) {
  firstShowFitEnabled_ = enabled;
}

void GeometryDesignPlotView::setAxisRanges(double xLower, double xUpper,
                                           double yLower, double yUpper) {
  if (!std::isfinite(xLower) || !std::isfinite(xUpper) ||
      !std::isfinite(yLower) || !std::isfinite(yUpper) ||
      xLower >= xUpper || yLower >= yUpper) {
    return;
  }
  plot_->xAxis->setRange(xLower, xUpper);
  plot_->yAxis->setRange(yLower, yUpper);
  plot_->replot();
}

double GeometryDesignPlotView::axisAspectRatio() const noexcept {
  const QRect axisRect = plot_->axisRect()->rect();
  if (axisRect.width() <= 0 || axisRect.height() <= 0) {
    return 0.0;
  }
  return static_cast<double>(axisRect.width()) /
         static_cast<double>(axisRect.height());
}

bool GeometryDesignPlotView::dataBounds(double& xLower, double& xUpper,
                                        double& yLower,
                                        double& yUpper) const noexcept {
  Bounds bounds;
  const auto includeCurve = [&bounds](QCPCurve* curve) {
    const auto data = curve->data();
    for (auto it = data->constBegin(); it != data->constEnd(); ++it) {
      if (std::isfinite(it->key) && std::isfinite(it->value)) {
        bounds.include(it->key, it->value);
      }
    }
  };
  if (showSourceAirfoil_ && hasSourceGeometry_) {
    includeCurve(sourceContour_);
  }
  if (hasWorkingGeometry_) {
    includeCurve(workingContour_);
  }
  if (hingeVisible_) {
    bounds.include(*hinge_);
  }
  if (!bounds.valid) {
    return false;
  }
  xLower = bounds.xMinimum;
  xUpper = bounds.xMaximum;
  yLower = bounds.yMinimum;
  yUpper = bounds.yMaximum;
  return true;
}

double GeometryDesignPlotView::xRangeLower() const {
  return plot_->xAxis->range().lower;
}

double GeometryDesignPlotView::xRangeUpper() const {
  return plot_->xAxis->range().upper;
}

double GeometryDesignPlotView::yRangeLower() const {
  return plot_->yAxis->range().lower;
}

double GeometryDesignPlotView::yRangeUpper() const {
  return plot_->yAxis->range().upper;
}

void GeometryDesignPlotView::setGeometryData(
    const geometry::AirfoilGeometry& source,
    const geometry::AirfoilGeometry& working,
    std::optional<FlapHinge> hinge, bool fit) {
  sourcePointCount_ = source.pointCount();
  workingPointCount_ = working.pointCount();
  hasSourceGeometry_ = !source.empty();
  hasWorkingGeometry_ = !working.empty();

  setCurveData(sourceContour_, source);
  setCurveData(workingContour_, working);
  sourceContour_->setVisible(showSourceAirfoil_ && hasSourceGeometry_);
  workingContour_->setVisible(hasWorkingGeometry_);
  setHingeData(std::move(hinge));
  applySampleMarkers();
  updateEmptyHint();
  updateVisibility();
  if (fit) {
    fitVisibleData();
  } else {
    plot_->replot();
  }
}

void GeometryDesignPlotView::clear() {
  sourcePointCount_ = 0;
  workingPointCount_ = 0;
  hasSourceGeometry_ = false;
  hasWorkingGeometry_ = false;
  hinge_.reset();
  hingeVisible_ = false;
  sourceContour_->data()->clear();
  workingContour_->data()->clear();
  hingeMarker_->data()->clear();
  sourceContour_->setVisible(false);
  workingContour_->setVisible(false);
  hingeMarker_->setVisible(false);
  updateEmptyHint();
  plot_->xAxis->setRange(0.0, 1.0);
  plot_->yAxis->setRange(-0.01, 0.01);
  plot_->replot();
}

void GeometryDesignPlotView::setScaleMode(ScaleMode mode) {
  if (scaleMode_ == mode) {
    return;
  }
  scaleMode_ = mode;
  interaction_->setEqualAspect(mode == ScaleMode::proportional);
  fitVisibleData();
}

void GeometryDesignPlotView::setSampleMarkersEnabled(bool enabled) {
  sampleMarkersEnabled_ = enabled;
  applySampleMarkers();
}

void GeometryDesignPlotView::applySampleMarkers() {
  workingContour_->setScatterStyle(
      sampleMarkersEnabled_
          ? QCPScatterStyle(QCPScatterStyle::ssCircle,
                            QPen(workingContour_->pen().color(), 1.0),
                            Qt::NoBrush, kSampleMarkerSize)
          : QCPScatterStyle::ssNone);
  plot_->replot();
}

void GeometryDesignPlotView::setShowSourceAirfoil(bool visible) {
  if (showSourceAirfoil_ == visible) {
    updateVisibility();
    return;
  }
  showSourceAirfoil_ = visible;
  updateVisibility();
  if (visible && hasSourceGeometry_ && sourceOutsideCurrentRange()) {
    fitVisibleData();
  } else {
    plot_->replot();
  }
}

void GeometryDesignPlotView::setHingeData(
    const std::optional<FlapHinge>& hinge) {
  hinge_ = hinge;
  hingeVisible_ = finiteHinge(hinge_);
  if (!hingeVisible_) {
    hingeMarker_->data()->clear();
    hingeMarker_->setVisible(false);
    return;
  }
  QVector<double> x{hinge_->x};
  QVector<double> y{hinge_->y};
  hingeMarker_->setData(x, y, true);
  hingeMarker_->setVisible(true);
}

void GeometryDesignPlotView::updateVisibility() {
  sourceContour_->setVisible(showSourceAirfoil_ && hasSourceGeometry_);
  workingContour_->setVisible(hasWorkingGeometry_);
  hingeMarker_->setVisible(hingeVisible_);
}

void GeometryDesignPlotView::updateEmptyHint() {
  emptyHint_->setVisible(!hasSourceGeometry_ && !hasWorkingGeometry_);
}

bool GeometryDesignPlotView::sourceOutsideCurrentRange() const {
  if (!hasSourceGeometry_) {
    return false;
  }
  const QCPRange xRange = plot_->xAxis->range();
  const QCPRange yRange = plot_->yAxis->range();
  const double xEpsilon = std::max(1.0e-12, 1.0e-9 * xRange.size());
  const double yEpsilon = std::max(1.0e-12, 1.0e-9 * yRange.size());
  const auto data = sourceContour_->data();
  for (auto it = data->constBegin(); it != data->constEnd(); ++it) {
    if (!std::isfinite(it->key) || !std::isfinite(it->value)) {
      continue;
    }
    if (it->key < xRange.lower - xEpsilon ||
        it->key > xRange.upper + xEpsilon ||
        it->value < yRange.lower - yEpsilon ||
        it->value > yRange.upper + yEpsilon) {
      return true;
    }
  }
  return false;
}

void GeometryDesignPlotView::fitVisibleData() {
  Bounds bounds;
  const auto includeCurve = [&bounds](QCPCurve* curve) {
    const auto data = curve->data();
    for (auto it = data->constBegin(); it != data->constEnd(); ++it) {
      bounds.include(it->key, it->value);
    }
  };

  if (showSourceAirfoil_ && hasSourceGeometry_) {
    includeCurve(sourceContour_);
  }
  if (hasWorkingGeometry_) {
    includeCurve(workingContour_);
  }
  if (hingeVisible_) {
    bounds.include(*hinge_);
  }

  if (!bounds.valid) {
    plot_->xAxis->setRange(0.0, 1.0);
    plot_->yAxis->setRange(-0.01, 0.01);
    plot_->replot();
    return;
  }

  constexpr double kMinimumPad = 0.01;
  const double xSpan = bounds.xMaximum - bounds.xMinimum;
  const double ySpan = bounds.yMaximum - bounds.yMinimum;
  const double xPad = std::max(kMinimumPad, 0.03 * xSpan);
  const double yPad = std::max(kMinimumPad, 0.03 * ySpan);
  const bool insideUnitX =
      bounds.xMinimum >= 0.0 && bounds.xMaximum <= 1.0;
  double xMinimum = insideUnitX ? 0.0 : bounds.xMinimum - xPad;
  double xMaximum = insideUnitX ? 1.0 : bounds.xMaximum + xPad;
  double yMinimum = bounds.yMinimum - yPad;
  double yMaximum = bounds.yMaximum + yPad;

  if (scaleMode_ == ScaleMode::proportional) {
    const QRect axisRect = plot_->axisRect()->rect();
    if (axisRect.width() > 0 && axisRect.height() > 0) {
      const double pixelAspect =
          static_cast<double>(axisRect.width()) /
          static_cast<double>(axisRect.height());
      const double xCenter = 0.5 * (xMinimum + xMaximum);
      const double yCenter = 0.5 * (yMinimum + yMaximum);
      double xSpan = xMaximum - xMinimum;
      double ySpan = yMaximum - yMinimum;
      if (xSpan / ySpan < pixelAspect) {
        xSpan = ySpan * pixelAspect;
        xMinimum = xCenter - 0.5 * xSpan;
        xMaximum = xCenter + 0.5 * xSpan;
      } else {
        ySpan = xSpan / pixelAspect;
        yMinimum = yCenter - 0.5 * ySpan;
        yMaximum = yCenter + 0.5 * ySpan;
      }
    }
  }
  plot_->xAxis->setRange(xMinimum, xMaximum);
  plot_->yAxis->setRange(yMinimum, yMaximum);
  plot_->replot();
}

}  // namespace xfoil::gui

// End: src/gui/plots/GeometryDesignPlotView.cpp
