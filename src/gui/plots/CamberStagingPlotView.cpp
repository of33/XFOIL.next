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

// File: src/gui/plots/CamberStagingPlotView.cpp
// Added-Camber/Added-Loading plots and their independent y-axis, linked-x
// presentation.

#include "plots/CamberStagingPlotView.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <QFont>
#include <QGridLayout>
#include <QLabel>
#include <QLocale>
#include <QPen>
#include <QShowEvent>
#include <QSizePolicy>
#include <QTimer>
#include <QVBoxLayout>
#include <QVector>

#include "plots/CamberPlotStyle.h"
#include "plots/InteractivePlotController.h"
#include "qcustomplot.h"

namespace xfoil::gui {
namespace {

struct YBounds {
  double minimum{0.0};
  double maximum{0.0};
  bool valid{false};

  void include(double value) {
    if (!std::isfinite(value)) {
      return;
    }
    if (!valid) {
      minimum = value;
      maximum = value;
      valid = true;
      return;
    }
    minimum = std::min(minimum, value);
    maximum = std::max(maximum, value);
  }

  void include(const QCPGraph* graph) {
    const auto data = graph->data();
    for (auto it = data->constBegin(); it != data->constEnd(); ++it) {
      include(it->value);
    }
  }
};

QString valueText(double value) {
  return QLocale().toString(value, 'g', 8);
}

}  // namespace

CamberStagingPlotView::CamberStagingPlotView(Kind kind, QWidget* parent)
    : QWidget(parent), kind_(kind) {
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);
  outer->setSpacing(0);

  if (kind_ == Kind::addedLoading) {
    summaryLabel_ = new QLabel(this);
    summaryLabel_->setObjectName(
        QStringLiteral("addedLoadingSummaryLabel"));
    summaryLabel_->setStyleSheet(
        QStringLiteral("color: #4b4b4b; padding: 1px 3px;"));
    QFont summaryFont = summaryLabel_->font();
    summaryFont.setPointSizeF(std::max(7.5, summaryFont.pointSizeF() - 1.0));
    summaryLabel_->setFont(summaryFont);
    summaryLabel_->setVisible(false);
    outer->addWidget(summaryLabel_);
  }

  auto* plotHost = new QWidget(this);
  auto* layout = new QGridLayout(plotHost);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);
  outer->addWidget(plotHost, 1);

  plot_ = new QCustomPlot(plotHost);
  plot_->setObjectName(kind_ == Kind::addedCamber
                           ? QStringLiteral("addedCamberPlot")
                           : QStringLiteral("addedLoadingPlot"));
  plot_->setMinimumSize(0, 0);
  plot_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  plot_->xAxis->setLabel(QStringLiteral("x/c"));
  plot_->yAxis->setLabel(kind_ == Kind::addedCamber
                             ? QStringLiteral("Added camber y/c")
                             : QStringLiteral(
                                   "\u0394Cp = Cp_lower - Cp_upper"));

  graph_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  graph_->setObjectName(kind_ == Kind::addedCamber
                            ? QStringLiteral("addedCamberGraph")
                            : QStringLiteral("addedLoadingGraph"));
  graph_->setName(kind_ == Kind::addedCamber
                      ? QStringLiteral("Added camber")
                      : QStringLiteral("Added loading"));
  graph_->setPen(QPen(kind_ == Kind::addedCamber ? camberCurveColor()
                                                : addedLoadingColor(),
                      kCamberPrimaryLineWidth, Qt::SolidLine));
  graph_->setLineStyle(QCPGraph::lsLine);
  graph_->setScatterStyle(QCPScatterStyle::ssNone);
  graph_->setAdaptiveSampling(false);

  layout->addWidget(plot_, 0, 0);

  emptyHint_ = new QLabel(
      kind_ == Kind::addedCamber ? QStringLiteral("No added camber")
                                 : QStringLiteral("No added loading"),
      plotHost);
  emptyHint_->setObjectName(
      kind_ == Kind::addedCamber
          ? QStringLiteral("addedCamberEmptyHint")
          : QStringLiteral("addedLoadingEmptyHint"));
  emptyHint_->setAlignment(Qt::AlignCenter);
  emptyHint_->setAttribute(Qt::WA_TransparentForMouseEvents);
  QFont hintFont = emptyHint_->font();
  hintFont.setItalic(true);
  emptyHint_->setFont(hintFont);
  emptyHint_->setStyleSheet(
      QStringLiteral("color: #666666; background: transparent;"));
  layout->addWidget(emptyHint_, 0, 0, Qt::AlignCenter);

  interaction_ = new InteractivePlotController(plot_, false, true, this);
  interaction_->setMarkerToggleCallback(
      [this]() { setSampleMarkersEnabled(!sampleMarkersEnabled_); });
  fitCallback_ = [this]() { fitVisibleData(); };
  interaction_->setFitCallback([this]() {
    if (fitCallback_) {
      fitCallback_();
    }
  });
  interaction_->setPointSelectionEnabled(false);

  QObject::connect(
      plot_->xAxis,
      static_cast<void (QCPAxis::*)(const QCPRange&)>(
          &QCPAxis::rangeChanged),
      this, [this](const QCPRange& range) {
        if (xRangeChanged_) {
          xRangeChanged_(range.lower, range.upper);
        }
      });

  clear();
}

CamberStagingPlotView::~CamberStagingPlotView() = default;

void CamberStagingPlotView::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  if (firstShow_) {
    firstShow_ = false;
    QTimer::singleShot(0, this, [this]() {
      if (hasData_ && fitCallback_) {
        fitCallback_();
      }
    });
  }
}

void CamberStagingPlotView::setReport(const CamberStagingReport& report,
                                      bool fit) {
  QVector<double> x;
  QVector<double> y;
  if (kind_ == Kind::addedCamber) {
    x.reserve(static_cast<int>(report.addedCamber.size()));
    y.reserve(static_cast<int>(report.addedCamber.size()));
    for (const AddedCamberPoint& point : report.addedCamber) {
      x.push_back(point.x);
      y.push_back(point.y);
    }
  } else if (report.kind == CamberStagingKind::addedLoading) {
    x.reserve(static_cast<int>(report.addedLoading.size()));
    y.reserve(static_cast<int>(report.addedLoading.size()));
    for (const AddedLoadingPoint& point : report.addedLoading) {
      x.push_back(point.x);
      y.push_back(point.deltaCp);
    }
  }

  graph_->setData(x, y, true);
  hasData_ = !x.isEmpty();
  updateSummary(report);
  updateEmptyHint();
  if (fit) {
    fitVisibleData();
  } else {
    plot_->replot();
  }
}

void CamberStagingPlotView::setSampleMarkersEnabled(bool enabled) {
  sampleMarkersEnabled_ = enabled;
  applySampleMarkers();
}

void CamberStagingPlotView::applySampleMarkers() {
  graph_->setScatterStyle(
      sampleMarkersEnabled_
          ? QCPScatterStyle(QCPScatterStyle::ssCircle,
                            QPen(graph_->pen().color(), 1.0),
                            Qt::NoBrush, kCamberMarkerSize)
          : QCPScatterStyle::ssNone);
  plot_->replot();
}

void CamberStagingPlotView::clear() {
  graph_->data()->clear();
  hasData_ = false;
  if (summaryLabel_ != nullptr) {
    summaryLabel_->clear();
    summaryLabel_->setVisible(false);
  }
  hasSummary_ = false;
  updateEmptyHint();
  plot_->xAxis->setRange(0.0, 1.0);
  plot_->yAxis->setRange(-0.01, 0.01);
  plot_->replot();
}

void CamberStagingPlotView::fitVisibleData() {
  double lower = 0.0;
  double upper = 1.0;
  if (dataXBounds(lower, upper)) {
    const double span = upper - lower;
    const double padding =
        std::max(kCamberMinimumFitPadding, 0.03 * span);
    if (!(lower >= 0.0 && upper <= 1.0)) {
      lower -= padding;
      upper += padding;
    } else {
      lower = 0.0;
      upper = 1.0;
    }
  }
  fitWithXRange(lower, upper);
}

void CamberStagingPlotView::fitWithXRange(double lower, double upper) {
  if (!std::isfinite(lower) || !std::isfinite(upper) ||
      !(lower < upper)) {
    lower = 0.0;
    upper = 1.0;
  }

  YBounds bounds;
  bounds.include(graph_);
  if (!bounds.valid) {
    plot_->xAxis->setRange(lower, upper);
    plot_->yAxis->setRange(-0.01, 0.01);
    plot_->replot();
    return;
  }

  bounds.include(0.0);
  const double span = bounds.maximum - bounds.minimum;
  const double padding =
      std::max(kCamberMinimumFitPadding, 0.10 * span);
  plot_->xAxis->setRange(lower, upper);
  plot_->yAxis->setRange(bounds.minimum - padding,
                         bounds.maximum + padding);
  plot_->replot();
}

void CamberStagingPlotView::setXRange(double lower, double upper) {
  if (!std::isfinite(lower) || !std::isfinite(upper) ||
      !(lower < upper)) {
    return;
  }
  plot_->xAxis->setRange(lower, upper);
  plot_->replot();
}

bool CamberStagingPlotView::dataXBounds(double& lower,
                                        double& upper) const noexcept {
  if (!hasData_) {
    return false;
  }
  const auto data = graph_->data();
  bool valid = false;
  for (auto it = data->constBegin(); it != data->constEnd(); ++it) {
    if (!std::isfinite(it->key)) {
      continue;
    }
    if (!valid) {
      lower = it->key;
      upper = it->key;
      valid = true;
    } else {
      lower = std::min(lower, it->key);
      upper = std::max(upper, it->key);
    }
  }
  return valid;
}

std::size_t CamberStagingPlotView::pointCount() const noexcept {
  return static_cast<std::size_t>(graph_->dataCount());
}

double CamberStagingPlotView::xRangeLower() const {
  return plot_->xAxis->range().lower;
}

double CamberStagingPlotView::xRangeUpper() const {
  return plot_->xAxis->range().upper;
}

double CamberStagingPlotView::yRangeLower() const {
  return plot_->yAxis->range().lower;
}

double CamberStagingPlotView::yRangeUpper() const {
  return plot_->yAxis->range().upper;
}

void CamberStagingPlotView::setXRangeChangedCallback(
    XRangeCallback callback) {
  xRangeChanged_ = std::move(callback);
}

void CamberStagingPlotView::setFitCallback(FitCallback callback) {
  fitCallback_ = std::move(callback);
}

void CamberStagingPlotView::updateEmptyHint() {
  emptyHint_->setVisible(!hasData_);
}

void CamberStagingPlotView::updateSummary(
    const CamberStagingReport& report) {
  if (summaryLabel_ == nullptr) {
    hasSummary_ = false;
    return;
  }
  if (report.kind == CamberStagingKind::addedLoading &&
      report.loadingSummary.has_value()) {
    const AddedLoadingSummary& summary = *report.loadingSummary;
    summaryLabel_->setText(
        QStringLiteral("\u0394CL = %1   \u0394CM = %2")
            .arg(valueText(summary.deltaLiftCoefficient),
                 valueText(summary.deltaMomentCoefficient)));
    summaryLabel_->setVisible(true);
    hasSummary_ = true;
  } else {
    summaryLabel_->clear();
    summaryLabel_->setVisible(false);
    hasSummary_ = false;
  }
}

CamberStagingAxisLink::CamberStagingAxisLink(
    CamberStagingPlotView* first, CamberStagingPlotView* second)
    : first_(first), second_(second) {
  if (first_ != nullptr && second_ != nullptr) {
    first_->setXRangeChangedCallback(
        [this](double lower, double upper) {
          propagate(second_, lower, upper);
        });
    second_->setXRangeChangedCallback(
        [this](double lower, double upper) {
          propagate(first_, lower, upper);
        });
    first_->setFitCallback([this]() { fitBoth(); });
    second_->setFitCallback([this]() { fitBoth(); });
  }
}

CamberStagingAxisLink::~CamberStagingAxisLink() {
  if (first_ != nullptr) {
    first_->setXRangeChangedCallback({});
    first_->setFitCallback([first = first_]() {
      first->fitVisibleData();
    });
  }
  if (second_ != nullptr) {
    second_->setXRangeChangedCallback({});
    second_->setFitCallback([second = second_]() {
      second->fitVisibleData();
    });
  }
}

void CamberStagingAxisLink::fitBoth() {
  if (first_ == nullptr || second_ == nullptr) {
    return;
  }

  double lower = 0.0;
  double upper = 1.0;
  double firstLower = 0.0;
  double firstUpper = 0.0;
  double secondLower = 0.0;
  double secondUpper = 0.0;
  const bool hasFirst =
      first_->dataXBounds(firstLower, firstUpper);
  const bool hasSecond =
      second_->dataXBounds(secondLower, secondUpper);
  if (hasFirst || hasSecond) {
    lower = hasFirst ? firstLower : secondLower;
    upper = hasFirst ? firstUpper : secondUpper;
    if (hasFirst && hasSecond) {
      lower = std::min(firstLower, secondLower);
      upper = std::max(firstUpper, secondUpper);
    }
    if (!(lower >= 0.0 && upper <= 1.0)) {
      const double padding =
          std::max(kCamberMinimumFitPadding, 0.03 * (upper - lower));
      lower -= padding;
      upper += padding;
    } else {
      lower = 0.0;
      upper = 1.0;
    }
  }

  syncing_ = true;
  first_->fitWithXRange(lower, upper);
  second_->fitWithXRange(lower, upper);
  syncing_ = false;
}

void CamberStagingAxisLink::propagate(
    CamberStagingPlotView* target, double lower, double upper) {
  if (syncing_ || target == nullptr) {
    return;
  }
  syncing_ = true;
  target->setXRange(lower, upper);
  syncing_ = false;
}

}  // namespace xfoil::gui

// End: src/gui/plots/CamberStagingPlotView.cpp
