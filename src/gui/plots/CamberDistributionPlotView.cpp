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

// File: src/gui/plots/CamberDistributionPlotView.cpp
// Half-thickness/camber plot for the embeddable camber-design widget.

#include "plots/CamberDistributionPlotView.h"

#include <algorithm>
#include <cmath>

#include <QFont>
#include <QGridLayout>
#include <QLabel>
#include <QPen>
#include <QShowEvent>
#include <QSizePolicy>
#include <QTimer>
#include <QVector>

#include "plots/CamberPlotStyle.h"
#include "plots/InteractivePlotController.h"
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

  void include(const QCPGraph* graph) {
    const auto data = graph->data();
    for (auto it = data->constBegin(); it != data->constEnd(); ++it) {
      include(it->key, it->value);
    }
  }
};

}  // namespace

CamberDistributionPlotView::CamberDistributionPlotView(QWidget* parent)
    : QWidget(parent) {
  auto* layout = new QGridLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);

  plot_ = new QCustomPlot(this);
  plot_->setObjectName(QStringLiteral("camberThicknessPlot"));
  plot_->setMinimumSize(0, 0);
  plot_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  plot_->xAxis->setLabel(QStringLiteral("x/c"));
  plot_->yAxis->setLabel(QStringLiteral("Half thickness / Camber"));

  halfThickness_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  halfThickness_->setObjectName(QStringLiteral("halfThicknessGraph"));
  halfThickness_->setName(QStringLiteral("Half thickness"));
  halfThickness_->setPen(QPen(camberHalfThicknessColor(),
                              kCamberPrimaryLineWidth, Qt::SolidLine));
  halfThickness_->setLineStyle(QCPGraph::lsLine);
  halfThickness_->setScatterStyle(QCPScatterStyle::ssNone);
  halfThickness_->setAdaptiveSampling(false);

  camber_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  camber_->setObjectName(QStringLiteral("camberGraph"));
  camber_->setName(QStringLiteral("Camber"));
  camber_->setPen(QPen(camberCurveColor(), kCamberPrimaryLineWidth,
                       Qt::SolidLine));
  camber_->setLineStyle(QCPGraph::lsLine);
  camber_->setScatterStyle(QCPScatterStyle::ssNone);
  camber_->setAdaptiveSampling(false);

  const auto maximumStyle = [](const QColor& color) {
    return QCPScatterStyle(QCPScatterStyle::ssDisc,
                           QPen(color, 0.8), QBrush(color),
                           kCamberMarkerSize);
  };
  halfThicknessMaximum_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  halfThicknessMaximum_->setObjectName(
      QStringLiteral("halfThicknessMaximumMarker"));
  halfThicknessMaximum_->setName(QStringLiteral("Maximum half thickness"));
  halfThicknessMaximum_->setLineStyle(QCPGraph::lsNone);
  halfThicknessMaximum_->setScatterStyle(
      maximumStyle(camberHalfThicknessColor()));
  halfThicknessMaximum_->setAdaptiveSampling(false);

  camberMaximum_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  camberMaximum_->setObjectName(QStringLiteral("camberMaximumMarker"));
  camberMaximum_->setName(QStringLiteral("Maximum camber"));
  camberMaximum_->setLineStyle(QCPGraph::lsNone);
  camberMaximum_->setScatterStyle(maximumStyle(camberCurveColor()));
  camberMaximum_->setAdaptiveSampling(false);

  emptyHint_ = new QLabel(QStringLiteral("No airfoil loaded"), this);
  emptyHint_->setObjectName(
      QStringLiteral("camberThicknessEmptyHint"));
  emptyHint_->setAlignment(Qt::AlignCenter);
  emptyHint_->setAttribute(Qt::WA_TransparentForMouseEvents);
  QFont hintFont = emptyHint_->font();
  hintFont.setItalic(true);
  emptyHint_->setFont(hintFont);
  emptyHint_->setStyleSheet(
      QStringLiteral("color: #666666; background: transparent;"));

  layout->addWidget(plot_, 0, 0);
  layout->addWidget(emptyHint_, 0, 0, Qt::AlignCenter);

  interaction_ = new InteractivePlotController(plot_, false, true, this);
  interaction_->setFitCallback([this]() { fitVisibleData(); });
  interaction_->setMarkerToggleCallback(
      [this]() { setSampleMarkersEnabled(!sampleMarkersEnabled_); });
  interaction_->setPointSelectionEnabled(false);

  clear();
}

CamberDistributionPlotView::~CamberDistributionPlotView() = default;

void CamberDistributionPlotView::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  if (firstShow_) {
    firstShow_ = false;
    QTimer::singleShot(0, this, [this]() {
      if (hasData_) {
        fitVisibleData();
      }
    });
  }
}

void CamberDistributionPlotView::setReport(
    const CamberThicknessReport& report, bool fit) {
  QVector<double> thicknessX;
  QVector<double> thicknessY;
  thicknessX.reserve(static_cast<int>(report.thickness.size()));
  thicknessY.reserve(static_cast<int>(report.thickness.size()));
  for (const ThicknessDistributionPoint& point : report.thickness) {
    thicknessX.push_back(point.x);
    thicknessY.push_back(point.halfThickness);
  }

  QVector<double> camberX;
  QVector<double> camberY;
  camberX.reserve(static_cast<int>(report.camber.size()));
  camberY.reserve(static_cast<int>(report.camber.size()));
  for (const CamberDistributionPoint& point : report.camber) {
    camberX.push_back(point.x);
    camberY.push_back(point.y);
  }

  halfThickness_->setData(thicknessX, thicknessY, true);
  camber_->setData(camberX, camberY, true);

  const bool thicknessMaximumFinite =
      std::isfinite(report.maximumHalfThickness.x) &&
      std::isfinite(report.maximumHalfThickness.value);
  const bool camberMaximumFinite =
      std::isfinite(report.maximumCamber.x) &&
      std::isfinite(report.maximumCamber.value);
  if (thicknessMaximumFinite) {
    halfThicknessMaximum_->setData(
        QVector<double>{report.maximumHalfThickness.x},
        QVector<double>{report.maximumHalfThickness.value}, true);
  } else {
    halfThicknessMaximum_->data()->clear();
  }
  if (camberMaximumFinite) {
    camberMaximum_->setData(QVector<double>{report.maximumCamber.x},
                            QVector<double>{report.maximumCamber.value},
                            true);
  } else {
    camberMaximum_->data()->clear();
  }

  hasData_ = !report.thickness.empty() || !report.camber.empty();
  updateEmptyHint();
  if (fit) {
    fitVisibleData();
  } else {
    plot_->replot();
  }
}

void CamberDistributionPlotView::clear() {
  halfThickness_->data()->clear();
  camber_->data()->clear();
  halfThicknessMaximum_->data()->clear();
  camberMaximum_->data()->clear();
  hasData_ = false;
  updateEmptyHint();
  plot_->xAxis->setRange(0.0, 1.0);
  plot_->yAxis->setRange(-0.01, 0.01);
  plot_->replot();
}

void CamberDistributionPlotView::fitVisibleData() {
  Bounds bounds;
  bounds.include(halfThickness_);
  bounds.include(camber_);
  bounds.include(halfThicknessMaximum_);
  bounds.include(camberMaximum_);

  if (!bounds.valid) {
    plot_->xAxis->setRange(0.0, 1.0);
    plot_->yAxis->setRange(-0.01, 0.01);
    plot_->replot();
    return;
  }

  const double xSpan = bounds.xMaximum - bounds.xMinimum;
  const double ySpan = bounds.yMaximum - bounds.yMinimum;
  const double xPadding =
      std::max(kCamberMinimumFitPadding, 0.03 * xSpan);
  const double yPadding =
      std::max(kCamberMinimumFitPadding, 0.10 * ySpan);
  const bool insideUnitX =
      bounds.xMinimum >= 0.0 && bounds.xMaximum <= 1.0;
  const double xMinimum = insideUnitX ? 0.0 : bounds.xMinimum - xPadding;
  const double xMaximum = insideUnitX ? 1.0 : bounds.xMaximum + xPadding;
  const double yMinimum = bounds.yMinimum - yPadding;
  const double yMaximum = bounds.yMaximum + yPadding;

  plot_->xAxis->setRange(xMinimum, xMaximum);
  plot_->yAxis->setRange(yMinimum, yMaximum);
  plot_->replot();
}

std::size_t CamberDistributionPlotView::halfThicknessPointCount()
    const noexcept {
  return static_cast<std::size_t>(halfThickness_->dataCount());
}

std::size_t CamberDistributionPlotView::camberPointCount() const noexcept {
  return static_cast<std::size_t>(camber_->dataCount());
}

void CamberDistributionPlotView::setSampleMarkersEnabled(bool enabled) {
  sampleMarkersEnabled_ = enabled;
  applySampleMarkers();
}

void CamberDistributionPlotView::applySampleMarkers() {
  const auto styleFor = [](const QCPGraph* graph) {
    return QCPScatterStyle(QCPScatterStyle::ssCircle,
                           QPen(graph->pen().color(), 1.0),
                           Qt::NoBrush, kCamberMarkerSize);
  };
  halfThickness_->setScatterStyle(
      sampleMarkersEnabled_ ? styleFor(halfThickness_)
                            : QCPScatterStyle::ssNone);
  camber_->setScatterStyle(
      sampleMarkersEnabled_ ? styleFor(camber_)
                            : QCPScatterStyle::ssNone);
  plot_->replot();
}

void CamberDistributionPlotView::updateEmptyHint() {
  emptyHint_->setVisible(!hasData_);
}

}  // namespace xfoil::gui

// End: src/gui/plots/CamberDistributionPlotView.cpp
