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

// File: src/gui/plots/GeometryDesignReportPlotView.cpp
// Report curve rendering for corner angles and curvature.

#include "plots/GeometryDesignReportPlotView.h"

#include <algorithm>
#include <cmath>

#include <QColor>
#include <QFont>
#include <QGridLayout>
#include <QLabel>
#include <QPen>
#include <QSizePolicy>
#include <QVector>

#include "plots/InteractivePlotController.h"
#include "plots/PlotStyle.h"
#include "qcustomplot.h"

namespace xfoil::gui {
namespace {

QString plotObjectName(GeometryDesignReportPlotView::Kind kind) {
  return kind == GeometryDesignReportPlotView::Kind::cornerAngles
             ? QStringLiteral("cornerAnglesPlot")
             : QStringLiteral("curvaturePlot");
}

QString emptyText(GeometryDesignReportPlotView::Kind kind) {
  return kind == GeometryDesignReportPlotView::Kind::cornerAngles
             ? QStringLiteral("No corner-angle report")
             : QStringLiteral("No curvature report");
}

QString yLabel(GeometryDesignReportPlotView::Kind kind) {
  return kind == GeometryDesignReportPlotView::Kind::cornerAngles
             ? QStringLiteral("Corner angle [deg]")
             : QStringLiteral("Curvature");
}

}  // namespace

GeometryDesignReportPlotView::GeometryDesignReportPlotView(Kind kind,
                                                           QWidget* parent)
    : QWidget(parent), kind_(kind) {
  auto* layout = new QGridLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);

  plot_ = new QCustomPlot(this);
  plot_->setObjectName(plotObjectName(kind_));
  plot_->setMinimumSize(0, 0);
  plot_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  plot_->setBackground(QBrush(QColor(255, 255, 255)));
  plot_->xAxis->setLabel(QStringLiteral("Point index (0-based)"));
  plot_->yAxis->setLabel(yLabel(kind_));

  graph_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  graph_->setObjectName(kind_ == Kind::cornerAngles
                            ? QStringLiteral("cornerAnglesCurve")
                            : QStringLiteral("curvatureCurve"));
  graph_->setPen(QPen(QColor(32, 78, 121), 1.7, Qt::SolidLine));
  graph_->setLineStyle(QCPGraph::lsLine);
  graph_->setScatterStyle(QCPScatterStyle::ssNone);
  graph_->setAdaptiveSampling(false);
  graph_->setVisible(false);

  layout->addWidget(plot_, 0, 0);

  emptyHint_ = new QLabel(emptyText(kind_), this);
  emptyHint_->setObjectName(
      kind_ == Kind::cornerAngles
          ? QStringLiteral("cornerAnglesPlotEmpty")
          : QStringLiteral("curvaturePlotEmpty"));
  emptyHint_->setAlignment(Qt::AlignCenter);
  emptyHint_->setAttribute(Qt::WA_TransparentForMouseEvents);
  QFont hintFont = emptyHint_->font();
  hintFont.setItalic(true);
  emptyHint_->setFont(hintFont);
  emptyHint_->setStyleSheet(
      QStringLiteral("color: #666666; background: transparent;"));
  layout->addWidget(emptyHint_, 0, 0, Qt::AlignCenter);

  interaction_ = new InteractivePlotController(plot_, false, true, this);
  interaction_->setFitCallback([this]() { fitVisibleData(); });
  interaction_->setMarkerToggleCallback(
      [this]() { setSampleMarkersEnabled(!sampleMarkersEnabled_); });
  interaction_->setPointSelectionEnabled(false);

  clear();
}

GeometryDesignReportPlotView::~GeometryDesignReportPlotView() = default;

void GeometryDesignReportPlotView::setCornerAngles(
    const GeometryDesignCangReport& report) {
  if (kind_ != Kind::cornerAngles) {
    return;
  }
  QVector<double> x;
  QVector<double> y;
  x.reserve(static_cast<int>(report.rows.size()));
  y.reserve(static_cast<int>(report.rows.size()));
  for (const auto& row : report.rows) {
    x.push_back(static_cast<double>(row.pointIndex));
    y.push_back(row.angleDegrees);
  }
  setData(x, y);
}

void GeometryDesignReportPlotView::setCurvature(
    const GeometryDesignCurvatureReport& report) {
  if (kind_ != Kind::curvature) {
    return;
  }
  QVector<double> x;
  QVector<double> y;
  x.reserve(static_cast<int>(report.rows.size()));
  y.reserve(static_cast<int>(report.rows.size()));
  for (const auto& row : report.rows) {
    x.push_back(static_cast<double>(row.pointIndex));
    y.push_back(row.curvature);
  }
  setData(x, y);
}

void GeometryDesignReportPlotView::setData(const QVector<double>& x,
                                           const QVector<double>& y) {
  pointCount_ = static_cast<std::size_t>(std::min(x.size(), y.size()));
  graph_->setData(x, y, true);
  graph_->setVisible(pointCount_ > 0);
  applySampleMarkers();
  updateEmptyHint();
  fitVisibleData();
}

void GeometryDesignReportPlotView::setSampleMarkersEnabled(bool enabled) {
  sampleMarkersEnabled_ = enabled;
  applySampleMarkers();
}

void GeometryDesignReportPlotView::applySampleMarkers() {
  graph_->setScatterStyle(
      sampleMarkersEnabled_
          ? QCPScatterStyle(QCPScatterStyle::ssCircle,
                            QPen(graph_->pen().color(), 1.0),
                            Qt::NoBrush, kSampleMarkerSize)
          : QCPScatterStyle::ssNone);
  plot_->replot();
}

void GeometryDesignReportPlotView::clear() {
  pointCount_ = 0;
  graph_->data()->clear();
  graph_->setVisible(false);
  updateEmptyHint();
  plot_->xAxis->setRange(0.0, 1.0);
  plot_->yAxis->setRange(0.0, 1.0);
  plot_->replot();
}

void GeometryDesignReportPlotView::fitVisibleData() {
  if (pointCount_ == 0) {
    plot_->xAxis->setRange(0.0, 1.0);
    plot_->yAxis->setRange(0.0, 1.0);
    plot_->replot();
    return;
  }
  plot_->rescaleAxes();
  plot_->yAxis->scaleRange(1.08, plot_->yAxis->range().center());
  plot_->replot();
}

void GeometryDesignReportPlotView::updateEmptyHint() {
  emptyHint_->setVisible(pointCount_ == 0);
}

}  // namespace xfoil::gui

// End: src/gui/plots/GeometryDesignReportPlotView.cpp
