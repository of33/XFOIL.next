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

// File: src/gui/plots/InversePlotView.cpp
// Q distribution and Target-minus-Current plots. The difference curve is
// shown only when the target and current grids match exactly.

#include "plots/InversePlotView.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <QColor>
#include <QFont>
#include <QKeyEvent>
#include <QGridLayout>
#include <QLabel>
#include <QPen>
#include <QPoint>
#include <QShowEvent>
#include <QSizePolicy>
#include <QTimer>
#include <QVBoxLayout>
#include <QVector>

#include "plots/InteractivePlotController.h"
#include "qcustomplot.h"

namespace xfoil::gui {
namespace {

QColor currentColor() {
  return QColor(32, 78, 121);
}

QColor targetColor() {
  return QColor(213, 94, 0);
}

constexpr double kLineWidth = 1.35;

bool gridMatches(const InverseDistributionSnapshot& snapshot) {
  if (snapshot.current.points.size() != snapshot.target.points.size() ||
      snapshot.current.points.empty()) {
    return false;
  }
  for (std::size_t index = 0;
       index < snapshot.current.points.size(); ++index) {
    const double currentX =
        snapshot.current.points[index].normalizedArcLength;
    const double targetX =
        snapshot.target.points[index].normalizedArcLength;
    const double currentQ =
        snapshot.current.points[index].incompressibleVelocityRatio;
    const double targetQ =
        snapshot.target.points[index].incompressibleVelocityRatio;
    if (!std::isfinite(currentX) || !std::isfinite(targetX) ||
        !std::isfinite(currentQ) || !std::isfinite(targetQ) ||
        currentX != targetX) {
      return false;
    }
  }
  return true;
}

}  // namespace

InversePlotView::InversePlotView(Kind kind, QWidget* parent)
    : QWidget(parent), kind_(kind) {
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);
  outer->setSpacing(0);

  auto* plotHost = new QWidget(this);
  auto* layout = new QGridLayout(plotHost);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);
  outer->addWidget(plotHost, 1);

  plot_ = new QCustomPlot(plotHost);
  plot_->setObjectName(kind_ == Kind::distribution
                           ? QStringLiteral("inverseDistributionPlot")
                           : QStringLiteral("inverseDifferencePlot"));
  plot_->setMinimumSize(0, 0);
  plot_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  plot_->legend->setVisible(false);
  plot_->xAxis->setLabel(QStringLiteral("Normalized arc length S/S(N)"));
  plot_->yAxis->setLabel(
      kind_ == Kind::distribution
          ? QStringLiteral("Incompr. velocity ratio (Q)")
          : QStringLiteral("\u0394 velocity ratio (Q)"));

  currentGraph_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  currentGraph_->setObjectName(QStringLiteral("inverseCurrentGraph"));
  currentGraph_->setName(QStringLiteral("Current"));
  currentGraph_->setPen(QPen(currentColor(), kLineWidth, Qt::SolidLine));
  currentGraph_->setLineStyle(QCPGraph::lsLine);
  currentGraph_->setScatterStyle(QCPScatterStyle::ssNone);
  currentGraph_->setAdaptiveSampling(false);

  targetGraph_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  targetGraph_->setObjectName(QStringLiteral("inverseTargetGraph"));
  targetGraph_->setName(QStringLiteral("Target"));
  targetGraph_->setPen(QPen(targetColor(), kLineWidth, Qt::SolidLine));
  targetGraph_->setLineStyle(QCPGraph::lsLine);
  targetGraph_->setScatterStyle(QCPScatterStyle::ssNone);
  targetGraph_->setAdaptiveSampling(false);

  differenceGraph_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  differenceGraph_->setObjectName(QStringLiteral("inverseDifferenceGraph"));
  differenceGraph_->setName(QStringLiteral("Target - Current"));
  differenceGraph_->setPen(QPen(currentColor(), kLineWidth, Qt::SolidLine));
  differenceGraph_->setLineStyle(QCPGraph::lsLine);
  differenceGraph_->setScatterStyle(QCPScatterStyle::ssNone);
  differenceGraph_->setAdaptiveSampling(false);

  temporaryMarker_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  temporaryMarker_->setObjectName(
      QStringLiteral("inverseTemporaryTargetMarker"));
  temporaryMarker_->setLineStyle(QCPGraph::lsNone);
  temporaryMarker_->setScatterStyle(
      QCPScatterStyle(QCPScatterStyle::ssDisc,
                      QPen(targetColor(), 1.5), QBrush(targetColor()),
                      9.0));
  temporaryMarker_->setAdaptiveSampling(false);
  temporaryMarker_->setVisible(false);

  segmentZone_ = new QCPItemRect(plot_);
  segmentZone_->setObjectName(QStringLiteral("inverseTargetSegmentZone"));
  segmentZone_->setClipToAxisRect(true);
  segmentZone_->setPen(
      QPen(QColor(128, 128, 128, 120), 1.0, Qt::DotLine));
  segmentZone_->setBrush(QColor(190, 190, 190, 45));
  segmentZone_->topLeft->setType(QCPItemPosition::ptPlotCoords);
  segmentZone_->bottomRight->setType(QCPItemPosition::ptPlotCoords);
  segmentZone_->setVisible(false);

  layout->addWidget(plot_, 0, 0);

  emptyHint_ = new QLabel(QStringLiteral("No inverse data"), plotHost);
  emptyHint_->setObjectName(
      kind_ == Kind::distribution
          ? QStringLiteral("inverseDistributionEmptyHint")
          : QStringLiteral("inverseDifferenceEmptyHint"));
  emptyHint_->setAlignment(Qt::AlignCenter);
  emptyHint_->setAttribute(Qt::WA_TransparentForMouseEvents);
  QFont hintFont = emptyHint_->font();
  hintFont.setItalic(true);
  emptyHint_->setFont(hintFont);
  emptyHint_->setStyleSheet(
      QStringLiteral("color: #666666; background: transparent;"));
  layout->addWidget(emptyHint_, 0, 0, Qt::AlignCenter);

  interaction_ = new InteractivePlotController(plot_, false, true, this);
  interaction_->setPointSelectionEnabled(false);
  interaction_->setClickCallback(
      [this](const QPoint& position) { handlePointSelection(position); });
  interaction_->setMarkerToggleCallback(
      [this]() { setSampleMarkersEnabled(!sampleMarkersEnabled_); });
  fitCallback_ = [this]() { fitVisibleData(); };
  interaction_->setFitCallback([this]() {
    if (fitCallback_) {
      fitCallback_();
    }
  });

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

InversePlotView::~InversePlotView() = default;

void InversePlotView::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  if (firstShow_) {
    firstShow_ = false;
    if (firstShowFitEnabled_) {
      QTimer::singleShot(0, this, [this]() {
        if (hasData_ && fitCallback_) {
          fitCallback_();
        }
      });
    }
  }
}

void InversePlotView::setSnapshot(
    const InverseDistributionSnapshot& snapshot, bool hasSegment,
    InverseTargetSegment segment, bool fit) {
  currentPointCount_ = snapshot.current.points.size();
  targetPointCount_ = snapshot.target.points.size();
  targetPoints_ = snapshot.target.points;
  setTemporaryPoint(std::nullopt);

  currentGraph_->data()->clear();
  targetGraph_->data()->clear();
  differenceGraph_->data()->clear();

  const bool gridsMatch = gridMatches(snapshot);
  gridMismatch_ = currentPointCount_ > 0 && targetPointCount_ > 0 &&
                  !gridsMatch;

  if (kind_ == Kind::distribution) {
    QVector<double> currentX;
    QVector<double> currentY;
    currentX.reserve(static_cast<int>(currentPointCount_));
    currentY.reserve(static_cast<int>(currentPointCount_));
    for (const InverseTargetPoint& point : snapshot.current.points) {
      currentX.push_back(point.normalizedArcLength);
      currentY.push_back(point.incompressibleVelocityRatio);
    }
    currentGraph_->setData(currentX, currentY, true);

    QVector<double> targetX;
    QVector<double> targetY;
    targetX.reserve(static_cast<int>(targetPointCount_));
    targetY.reserve(static_cast<int>(targetPointCount_));
    for (const InverseTargetPoint& point : snapshot.target.points) {
      targetX.push_back(point.normalizedArcLength);
      targetY.push_back(point.incompressibleVelocityRatio);
    }
    targetGraph_->setData(targetX, targetY, true);

    hasTargetData_ = targetPointCount_ > 0;
    hasDifferenceData_ = false;
    hasData_ = currentPointCount_ > 0 || targetPointCount_ > 0;
    currentGraph_->setVisible(currentPointCount_ > 0);
    targetGraph_->setVisible(hasTargetData_);
    differenceGraph_->setVisible(false);
  } else {
    hasTargetData_ = false;
    hasDifferenceData_ = false;
    if (gridsMatch) {
      QVector<double> x;
      QVector<double> y;
      x.reserve(static_cast<int>(currentPointCount_));
      y.reserve(static_cast<int>(currentPointCount_));
      for (std::size_t index = 0;
           index < snapshot.current.points.size(); ++index) {
        x.push_back(snapshot.current.points[index].normalizedArcLength);
        y.push_back(snapshot.target.points[index]
                        .incompressibleVelocityRatio -
                    snapshot.current.points[index]
                        .incompressibleVelocityRatio);
      }
      differenceGraph_->setData(x, y, true);
      hasDifferenceData_ = true;
    }
    hasData_ = hasDifferenceData_;
    currentGraph_->setVisible(false);
    targetGraph_->setVisible(false);
    differenceGraph_->setVisible(hasDifferenceData_);
  }

  bool segmentValid = false;
  double segmentLower = 0.0;
  double segmentUpper = 0.0;
  if (hasSegment) {
    const std::size_t count = kind_ == Kind::distribution
                                  ? targetPointCount_
                                  : currentPointCount_;
    if (count > 0 && segment.firstIndex <= segment.lastIndex &&
        segment.lastIndex < count &&
        !(kind_ == Kind::difference && !hasDifferenceData_)) {
      const std::vector<InverseTargetPoint>& points =
          kind_ == Kind::distribution ? snapshot.target.points
                                      : snapshot.current.points;
      segmentLower = points[segment.firstIndex].normalizedArcLength;
      segmentUpper = points[segment.lastIndex].normalizedArcLength;
      if (std::isfinite(segmentLower) && std::isfinite(segmentUpper)) {
        if (segmentUpper < segmentLower) {
          std::swap(segmentLower, segmentUpper);
        }
        if (segmentUpper - segmentLower < 1e-9) {
          segmentLower -= 0.002;
          segmentUpper += 0.002;
        }
        segmentValid = true;
      }
    }
  }
  applySegmentX(segmentValid, segmentLower, segmentUpper);
  updateEmptyHint();

  if (fit && hasData_) {
    fitVisibleData();
  } else {
    plot_->replot();
  }
}

void InversePlotView::clear() {
  currentPointCount_ = 0;
  targetPointCount_ = 0;
  hasData_ = false;
  hasTargetData_ = false;
  hasDifferenceData_ = false;
  gridMismatch_ = false;
  segmentVisible_ = false;
  currentGraph_->data()->clear();
  targetGraph_->data()->clear();
  differenceGraph_->data()->clear();
  currentGraph_->setVisible(false);
  targetGraph_->setVisible(false);
  differenceGraph_->setVisible(false);
  segmentZone_->setVisible(false);
  setTemporaryPoint(std::nullopt);
  targetPoints_.clear();
  updateEmptyHint();
  plot_->xAxis->setRange(0.0, 1.0);
  plot_->yAxis->setRange(0.0, 1.0);
  plot_->replot();
}

void InversePlotView::applySegmentX(bool valid, double lower,
                                    double upper) {
  segmentVisible_ = valid;
  segmentZone_->setVisible(valid);
  if (!valid) {
    return;
  }
  segmentZone_->topLeft->setCoords(lower, 1.0e6);
  segmentZone_->bottomRight->setCoords(upper, -1.0e6);
}

void InversePlotView::updateEmptyHint() {
  emptyHint_->setVisible(!hasData_);
  if (kind_ == Kind::difference && gridMismatch_) {
    emptyHint_->setText(QStringLiteral("Target and current grids differ"));
  } else {
    emptyHint_->setText(QStringLiteral("No inverse data"));
  }
  emptyHint_->raise();
}

void InversePlotView::fitVisibleData() {
  QCPGraph* const graphs[] = {currentGraph_, targetGraph_, differenceGraph_};
  bool any = false;
  double xMinimum = 0.0;
  double xMaximum = 0.0;
  double yMinimum = 0.0;
  double yMaximum = 0.0;
  for (QCPGraph* graph : graphs) {
    if (!graph->visible() || graph->dataCount() == 0) {
      continue;
    }
    const auto data = graph->data();
    for (auto it = data->constBegin(); it != data->constEnd(); ++it) {
      if (!std::isfinite(it->key) || !std::isfinite(it->value)) {
        continue;
      }
      if (!any) {
        xMinimum = xMaximum = it->key;
        yMinimum = yMaximum = it->value;
        any = true;
      } else {
        xMinimum = std::min(xMinimum, it->key);
        xMaximum = std::max(xMaximum, it->key);
        yMinimum = std::min(yMinimum, it->value);
        yMaximum = std::max(yMaximum, it->value);
      }
    }
  }
  if (!any) {
    return;
  }

  double xSpan = xMaximum - xMinimum;
  if (xSpan < 1e-9) {
    xSpan = 0.02;
  }
  const double xPadding = std::max(0.005, 0.03 * xSpan);
  plot_->xAxis->setRange(xMinimum - xPadding, xMaximum + xPadding);

  double ySpan = yMaximum - yMinimum;
  if (ySpan < 1e-9) {
    ySpan = 0.05;
  }
  const double yPadding = std::max(0.005, 0.08 * ySpan);
  plot_->yAxis->setRange(yMinimum - yPadding, yMaximum + yPadding);
  plot_->replot();
}

void InversePlotView::fitYVisibleData() {
  QCPGraph* const graphs[] = {currentGraph_, targetGraph_, differenceGraph_};
  bool any = false;
  double yMinimum = 0.0;
  double yMaximum = 0.0;
  for (QCPGraph* graph : graphs) {
    if (!graph->visible() || graph->dataCount() == 0) {
      continue;
    }
    const auto data = graph->data();
    for (auto it = data->constBegin(); it != data->constEnd(); ++it) {
      if (!std::isfinite(it->value)) {
        continue;
      }
      if (!any) {
        yMinimum = yMaximum = it->value;
        any = true;
      } else {
        yMinimum = std::min(yMinimum, it->value);
        yMaximum = std::max(yMaximum, it->value);
      }
    }
  }
  if (!any) {
    return;
  }
  double ySpan = yMaximum - yMinimum;
  if (ySpan < 1e-9) {
    ySpan = 0.05;
  }
  const double yPadding = std::max(0.005, 0.08 * ySpan);
  plot_->yAxis->setRange(yMinimum - yPadding, yMaximum + yPadding);
  plot_->replot();
}

void InversePlotView::setXRange(double lower, double upper) {
  if (!std::isfinite(lower) || !std::isfinite(upper) || lower >= upper) {
    return;
  }
  plot_->xAxis->setRange(lower, upper);
  plot_->replot();
}

void InversePlotView::setYRange(double lower, double upper) {
  if (!std::isfinite(lower) || !std::isfinite(upper) || lower >= upper) {
    return;
  }
  plot_->yAxis->setRange(lower, upper);
  plot_->replot();
}

bool InversePlotView::dataXBounds(double& lower,
                                  double& upper) const noexcept {
  QCPGraph* const graphs[] = {currentGraph_, targetGraph_, differenceGraph_};
  bool any = false;
  for (QCPGraph* graph : graphs) {
    if (!graph->visible() || graph->dataCount() == 0) {
      continue;
    }
    const auto data = graph->data();
    for (auto it = data->constBegin(); it != data->constEnd(); ++it) {
      if (!std::isfinite(it->key)) {
        continue;
      }
      if (!any) {
        lower = upper = it->key;
        any = true;
      } else {
        lower = std::min(lower, it->key);
        upper = std::max(upper, it->key);
      }
    }
  }
  return any;
}

bool InversePlotView::dataYBounds(double& lower,
                                  double& upper) const noexcept {
  QCPGraph* const graphs[] = {currentGraph_, targetGraph_, differenceGraph_};
  bool any = false;
  for (QCPGraph* graph : graphs) {
    if (!graph->visible() || graph->dataCount() == 0) {
      continue;
    }
    const auto data = graph->data();
    for (auto it = data->constBegin(); it != data->constEnd(); ++it) {
      if (!std::isfinite(it->value)) {
        continue;
      }
      if (!any) {
        lower = upper = it->value;
        any = true;
      } else {
        lower = std::min(lower, it->value);
        upper = std::max(upper, it->value);
      }
    }
  }
  return any;
}

double InversePlotView::xRangeLower() const {
  return plot_->xAxis->range().lower;
}

double InversePlotView::xRangeUpper() const {
  return plot_->xAxis->range().upper;
}

double InversePlotView::yRangeLower() const {
  return plot_->yAxis->range().lower;
}

double InversePlotView::yRangeUpper() const {
  return plot_->yAxis->range().upper;
}

void InversePlotView::setPointSelectionCallback(
    PointSelectionCallback callback) {
  pointSelectionCallback_ = std::move(callback);
}

void InversePlotView::setSelectionCancelledCallback(
    std::function<void()> callback) {
  selectionCancelledCallback_ = std::move(callback);
}

void InversePlotView::setMarkerSelectionMode(bool enabled) {
  markerSelectionMode_ = enabled;
  if (interaction_ != nullptr) {
    interaction_->setPointSelectionEnabled(enabled);
    interaction_->setPanEnabled(!enabled);
  }
  if (enabled) {
    setFocusPolicy(Qt::StrongFocus);
    setFocus(Qt::OtherFocusReason);
    plot_->setCursor(Qt::CrossCursor);
  } else {
    setTemporaryPoint(std::nullopt);
    plot_->setCursor(Qt::ArrowCursor);
  }
}

void InversePlotView::setSampleMarkersEnabled(bool enabled) {
  sampleMarkersEnabled_ = enabled;
  applySampleMarkers();
}

void InversePlotView::applySampleMarkers() {
  const auto styleFor = [this](const QCPGraph* graph) {
    return sampleMarkersEnabled_
               ? QCPScatterStyle(QCPScatterStyle::ssCircle,
                                 QPen(graph->pen().color(), 1.0),
                                 Qt::NoBrush, 5.0)
               : QCPScatterStyle(QCPScatterStyle::ssNone);
  };
  currentGraph_->setScatterStyle(styleFor(currentGraph_));
  targetGraph_->setScatterStyle(styleFor(targetGraph_));
  differenceGraph_->setScatterStyle(styleFor(differenceGraph_));
  plot_->replot();
}

void InversePlotView::setTemporaryPoint(
    std::optional<std::size_t> index) {
  if (temporaryMarker_ == nullptr) {
    return;
  }
  if (!index.has_value() || *index >= targetPoints_.size()) {
    temporaryMarker_->data()->clear();
    temporaryMarker_->setVisible(false);
    plot_->replot();
    return;
  }
  const InverseTargetPoint& point = targetPoints_[*index];
  QVector<double> x;
  QVector<double> y;
  x.push_back(point.normalizedArcLength);
  y.push_back(point.incompressibleVelocityRatio);
  temporaryMarker_->setData(x, y, true);
  temporaryMarker_->setVisible(true);
  plot_->replot();
}

void InversePlotView::handlePointSelection(const QPoint& position) {
  if (!markerSelectionMode_ || targetPoints_.empty() ||
      !pointSelectionCallback_) {
    return;
  }
  const double radius =
      InteractivePlotController::selectionRadiusPixels();
  bool found = false;
  double bestDistance = 0.0;
  std::size_t bestIndex = 0;
  for (std::size_t index = 0; index < targetPoints_.size(); ++index) {
    const double px =
        plot_->xAxis->coordToPixel(
            targetPoints_[index].normalizedArcLength);
    const double py =
        plot_->yAxis->coordToPixel(
            targetPoints_[index].incompressibleVelocityRatio);
    const double dx = px - position.x();
    const double dy = py - position.y();
    const double distance = std::hypot(dx, dy);
    if (distance <= radius &&
        (!found || distance < bestDistance)) {
      found = true;
      bestDistance = distance;
      bestIndex = index;
    }
  }
  if (found) {
    pointSelectionCallback_(bestIndex);
  }
}

void InversePlotView::keyPressEvent(QKeyEvent* event) {
  if (event->key() == Qt::Key_Escape && markerSelectionMode_) {
    if (selectionCancelledCallback_) {
      selectionCancelledCallback_();
    }
    event->accept();
    return;
  }
  QWidget::keyPressEvent(event);
}

void InversePlotView::setXRangeChangedCallback(XRangeCallback callback) {
  xRangeChanged_ = std::move(callback);
}

void InversePlotView::setFitCallback(FitCallback callback) {
  fitCallback_ = std::move(callback);
}

void InversePlotView::setFirstShowFitEnabled(bool enabled) {
  firstShowFitEnabled_ = enabled;
}

InversePlotAxisLink::InversePlotAxisLink(InversePlotView* first,
                                         InversePlotView* second)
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

InversePlotAxisLink::~InversePlotAxisLink() {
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

void InversePlotAxisLink::propagate(InversePlotView* target, double lower,
                                    double upper) {
  if (updating_ || target == nullptr) {
    return;
  }
  updating_ = true;
  target->setXRange(lower, upper);
  updating_ = false;
}

void InversePlotAxisLink::fitBoth() {
  if (first_ == nullptr || second_ == nullptr) {
    return;
  }

  double firstLower = 0.0;
  double firstUpper = 0.0;
  double secondLower = 0.0;
  double secondUpper = 0.0;
  const bool hasFirst = first_->dataXBounds(firstLower, firstUpper);
  const bool hasSecond = second_->dataXBounds(secondLower, secondUpper);
  if (!hasFirst && !hasSecond) {
    return;
  }

  double lower = hasFirst ? firstLower : secondLower;
  double upper = hasFirst ? firstUpper : secondUpper;
  if (hasFirst && hasSecond) {
    lower = std::min(firstLower, secondLower);
    upper = std::max(firstUpper, secondUpper);
  }
  double span = upper - lower;
  if (span < 1e-9) {
    span = 0.02;
  }
  const double padding = std::max(0.005, 0.03 * span);
  updating_ = true;
  first_->setXRange(lower - padding, upper + padding);
  second_->setXRange(lower - padding, upper + padding);
  updating_ = false;
  first_->fitYVisibleData();
  second_->fitYVisibleData();
}

}  // namespace xfoil::gui

// End: src/gui/plots/InversePlotView.cpp
