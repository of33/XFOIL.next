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

// File: src/gui/plots/InverseCpPlotView.cpp
// Cp presentation plots. The main plot negates Cp only on the visible y axis;
// the difference plot keeps Cp_target - Cp_current. Different snapshot grids
// are compared on the exact x/c union with the canonical Cp side splines.

#include "plots/InverseCpPlotView.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include <QColor>
#include <QFont>
#include <QGridLayout>
#include <QLabel>
#include <QPen>
#include <QShowEvent>
#include <QSizePolicy>
#include <QTimer>
#include <QVBoxLayout>
#include <QVector>

#include "plots/InteractivePlotController.h"
#include "plots/PlotStyle.h"
#include "qcustomplot.h"

namespace xfoil::gui {
namespace {

QColor upperColor() {
  return QColor(28, 84, 140);
}

QColor lowerColor() {
  return QColor(198, 93, 27);
}

constexpr double kCurrentLineWidth = 1.25;
constexpr double kTargetLineWidth = 1.70;
constexpr double kDifferenceLineWidth = 1.25;

bool finitePoint(const InverseCpPoint& point) {
  return std::isfinite(point.xOverChord) &&
         std::isfinite(point.pressureCoefficient);
}

bool gridsMatchSide(const std::vector<InverseCpPoint>& current,
                    const std::vector<InverseCpPoint>& target) {
  if (current.empty() || current.size() != target.size()) {
    return false;
  }
  for (std::size_t index = 0; index < current.size(); ++index) {
    if (!finitePoint(current[index]) || !finitePoint(target[index]) ||
        current[index].xOverChord != target[index].xOverChord) {
      return false;
    }
  }
  return true;
}

std::vector<double> unionX(const std::vector<InverseCpPoint>& first,
                           const std::vector<InverseCpPoint>& second) {
  std::vector<double> values;
  values.reserve(first.size() + second.size());
  for (const InverseCpPoint& point : first) {
    if (finitePoint(point)) {
      values.push_back(point.xOverChord);
    }
  }
  for (const InverseCpPoint& point : second) {
    if (finitePoint(point)) {
      values.push_back(point.xOverChord);
    }
  }
  std::sort(values.begin(), values.end());
  values.erase(std::unique(values.begin(), values.end()), values.end());
  return values;
}

std::vector<InverseCpSampleLocation> makeSideGrid(
    const std::vector<double>& x, InverseCpSide side) {
  std::vector<InverseCpSampleLocation> grid;
  grid.reserve(x.size());
  for (const double value : x) {
    InverseCpSampleLocation sample;
    sample.normalizedArcLength = value;
    sample.xOverChord = value;
    sample.side = side;
    sample.qSign = side == InverseCpSide::upper ? InverseQSign::positive
                                                : InverseQSign::negative;
    grid.push_back(sample);
  }
  return grid;
}

double clamp01(double value) {
  return std::min(1.0, std::max(0.0, value));
}

}  // namespace

InverseCpPlotView::InverseCpPlotView(Kind kind, QWidget* parent)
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
                           ? QStringLiteral("inverseCpDistributionPlot")
                           : QStringLiteral("inverseCpDifferencePlot"));
  plot_->setMinimumSize(0, 0);
  plot_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  plot_->legend->setVisible(false);
  plot_->xAxis->setLabel(QStringLiteral("x/c"));
  plot_->yAxis->setLabel(
      kind_ == Kind::distribution
          ? QStringLiteral("-Cp")
          : QStringLiteral("Target Cp - Current Cp"));

  const auto makeGraph = [this](const QString& objectName,
                                const QString& name, const QColor& color,
                                Qt::PenStyle style, double width) {
    QCPGraph* graph = plot_->addGraph(plot_->xAxis, plot_->yAxis);
    graph->setObjectName(objectName);
    graph->setName(name);
    graph->setPen(QPen(color, width, style));
    graph->setLineStyle(QCPGraph::lsLine);
    graph->setScatterStyle(QCPScatterStyle::ssNone);
    graph->setAdaptiveSampling(false);
    graph->setVisible(false);
    return graph;
  };

  currentUpper_ = makeGraph(QStringLiteral("inverseCpCurrentUpperGraph"),
                            QStringLiteral("Current upper"), upperColor(),
                            Qt::SolidLine, kCurrentLineWidth);
  currentLower_ = makeGraph(QStringLiteral("inverseCpCurrentLowerGraph"),
                            QStringLiteral("Current lower"), lowerColor(),
                            Qt::SolidLine, kCurrentLineWidth);
  targetUpper_ = makeGraph(QStringLiteral("inverseCpTargetUpperGraph"),
                           QStringLiteral("Target upper"), upperColor(),
                           Qt::DashLine, kTargetLineWidth);
  targetLower_ = makeGraph(QStringLiteral("inverseCpTargetLowerGraph"),
                           QStringLiteral("Target lower"), lowerColor(),
                           Qt::DashLine, kTargetLineWidth);
  differenceUpper_ = makeGraph(QStringLiteral("inverseCpDifferenceUpperGraph"),
                               QStringLiteral("Upper difference"), upperColor(),
                               Qt::SolidLine, kDifferenceLineWidth);
  differenceLower_ = makeGraph(QStringLiteral("inverseCpDifferenceLowerGraph"),
                               QStringLiteral("Lower difference"), lowerColor(),
                               Qt::SolidLine, kDifferenceLineWidth);

  segmentZone_ = new QCPItemRect(plot_);
  segmentZone_->setObjectName(QStringLiteral("inverseCpTargetSegmentZone"));
  segmentZone_->setClipToAxisRect(true);
  segmentZone_->setPen(
      QPen(QColor(128, 128, 128, 120), 1.0, Qt::DotLine));
  segmentZone_->setBrush(QColor(190, 190, 190, 45));
  segmentZone_->topLeft->setType(QCPItemPosition::ptPlotCoords);
  segmentZone_->bottomRight->setType(QCPItemPosition::ptPlotCoords);
  segmentZone_->setVisible(false);

  layout->addWidget(plot_, 0, 0);

  emptyHint_ = new QLabel(QStringLiteral("No Cp data"), plotHost);
  emptyHint_->setObjectName(
      kind_ == Kind::distribution
          ? QStringLiteral("inverseCpDistributionEmptyHint")
          : QStringLiteral("inverseCpDifferenceEmptyHint"));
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

InverseCpPlotView::~InverseCpPlotView() = default;

void InverseCpPlotView::showEvent(QShowEvent* event) {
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

void InverseCpPlotView::setSnapshot(const InverseCpTarget& current,
                                    const InverseCpTarget& target,
                                    bool hasSegment, double segmentLowerX,
                                    double segmentUpperX, bool fit) {
  currentPointCount_ = std::max(current.upper.size(), current.lower.size());
  targetPointCount_ = std::max(target.upper.size(), target.lower.size());

  const auto clearGraph = [](QCPGraph* graph) {
    graph->data()->clear();
    graph->setVisible(false);
  };
  clearGraph(currentUpper_);
  clearGraph(currentLower_);
  clearGraph(targetUpper_);
  clearGraph(targetLower_);
  clearGraph(differenceUpper_);
  clearGraph(differenceLower_);

  const auto setDistributionGraph =
      [](QCPGraph* graph, const std::vector<InverseCpPoint>& points,
         bool negateY) {
        QVector<double> x;
        QVector<double> y;
        x.reserve(static_cast<int>(points.size()));
        y.reserve(static_cast<int>(points.size()));
        for (const InverseCpPoint& point : points) {
          if (!finitePoint(point)) {
            continue;
          }
          x.push_back(point.xOverChord);
          y.push_back(negateY ? -point.pressureCoefficient
                              : point.pressureCoefficient);
        }
        graph->setData(x, y, true);
        graph->setVisible(!x.isEmpty());
      };

  if (kind_ == Kind::distribution) {
    setDistributionGraph(currentUpper_, current.upper, true);
    setDistributionGraph(currentLower_, current.lower, true);
    setDistributionGraph(targetUpper_, target.upper, true);
    setDistributionGraph(targetLower_, target.lower, true);
    hasTargetData_ = !target.upper.empty() || !target.lower.empty();
    hasDifferenceData_ = false;
    gridMismatch_ = false;
    hasData_ = !current.upper.empty() || !current.lower.empty() ||
               hasTargetData_;
  } else {
    const bool ok = computeDifference(current, target);
    const bool currentHas =
        !current.upper.empty() || !current.lower.empty();
    const bool targetHas =
        !target.upper.empty() || !target.lower.empty();
    hasTargetData_ = false;
    hasDifferenceData_ = ok;
    hasData_ = ok;
    gridMismatch_ = !ok && currentHas && targetHas;
  }

  bool segmentValid = false;
  double segmentLower = 0.0;
  double segmentUpper = 0.0;
  if (hasSegment && std::isfinite(segmentLowerX) &&
      std::isfinite(segmentUpperX)) {
    segmentLower = clamp01(std::min(segmentLowerX, segmentUpperX));
    segmentUpper = clamp01(std::max(segmentLowerX, segmentUpperX));
    segmentValid = segmentUpper >= segmentLower;
  }
  applySegmentX(segmentValid, segmentLower, segmentUpper);
  updateEmptyHint();

  if (fit && hasData_) {
    fitVisibleData();
  } else {
    plot_->replot();
  }
}

bool InverseCpPlotView::computeDifference(const InverseCpTarget& current,
                                          const InverseCpTarget& target) {
  const auto sideDifference =
      [&](const std::vector<InverseCpPoint>& currentSide,
          const std::vector<InverseCpPoint>& targetSide,
          InverseCpSide side, QCPGraph* graph) {
        if (currentSide.empty() || targetSide.empty()) {
          return false;
        }
        QVector<double> x;
        QVector<double> y;
        if (gridsMatchSide(currentSide, targetSide)) {
          x.reserve(static_cast<int>(currentSide.size()));
          y.reserve(static_cast<int>(currentSide.size()));
          for (std::size_t index = 0; index < currentSide.size(); ++index) {
            x.push_back(currentSide[index].xOverChord);
            y.push_back(targetSide[index].pressureCoefficient -
                        currentSide[index].pressureCoefficient);
          }
        } else {
          const std::vector<double> unionXs =
              unionX(currentSide, targetSide);
          if (unionXs.size() < 2) {
            return false;
          }
          const std::vector<InverseCpSampleLocation> grid =
              makeSideGrid(unionXs, side);
          InverseCpConversionContext context;
          context.machNumber = 0.0;
          const auto currentRes =
              resampleInverseCpTargetCp(current, grid, context);
          const auto targetRes =
              resampleInverseCpTargetCp(target, grid, context);
          if (currentRes.isErr() || targetRes.isErr()) {
            return false;
          }
          x.reserve(static_cast<int>(grid.size()));
          y.reserve(static_cast<int>(grid.size()));
          for (std::size_t index = 0; index < grid.size(); ++index) {
            x.push_back(grid[index].xOverChord);
            y.push_back(targetRes.value()[index] -
                        currentRes.value()[index]);
          }
        }
        graph->setData(x, y, true);
        graph->setVisible(!x.isEmpty());
        return !x.isEmpty();
      };

  const bool upperOk = sideDifference(current.upper, target.upper,
                                      InverseCpSide::upper, differenceUpper_);
  const bool lowerOk = sideDifference(current.lower, target.lower,
                                      InverseCpSide::lower, differenceLower_);
  return upperOk && lowerOk;
}

void InverseCpPlotView::clear() {
  currentPointCount_ = 0;
  targetPointCount_ = 0;
  hasData_ = false;
  hasTargetData_ = false;
  hasDifferenceData_ = false;
  gridMismatch_ = false;
  segmentVisible_ = false;
  for (QCPGraph* graph :
       {currentUpper_, currentLower_, targetUpper_, targetLower_,
        differenceUpper_, differenceLower_}) {
    graph->data()->clear();
    graph->setVisible(false);
  }
  segmentZone_->setVisible(false);
  updateEmptyHint();
  plot_->xAxis->setRange(0.0, 1.0);
  plot_->yAxis->setRange(-1.0, 1.0);
  plot_->replot();
}

void InverseCpPlotView::applySegmentX(bool valid, double lower,
                                      double upper) {
  segmentVisible_ = valid;
  segmentZone_->setVisible(valid);
  if (!valid) {
    return;
  }
  segmentZone_->topLeft->setCoords(lower, 1.0e6);
  segmentZone_->bottomRight->setCoords(upper, -1.0e6);
}

void InverseCpPlotView::updateEmptyHint() {
  emptyHint_->setVisible(!hasData_);
  if (kind_ == Kind::difference && gridMismatch_) {
    emptyHint_->setText(
        QStringLiteral("Current and target Cp grids are incompatible"));
  } else {
    emptyHint_->setText(QStringLiteral("No Cp data"));
  }
  emptyHint_->raise();
}

void InverseCpPlotView::fitVisibleData() {
  QCPGraph* const graphs[] = {
      currentUpper_, currentLower_, targetUpper_, targetLower_,
      differenceUpper_, differenceLower_};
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

  double xLower = 0.0;
  double xUpper = 1.0;
  if (xMinimum < 0.0 || xMaximum > 1.0) {
    double xSpan = xMaximum - xMinimum;
    if (xSpan < 1e-9) {
      xSpan = 0.02;
    }
    const double xPadding = std::max(0.005, 0.03 * xSpan);
    xLower = xMinimum - xPadding;
    xUpper = xMaximum + xPadding;
  }

  double ySpan = yMaximum - yMinimum;
  if (ySpan < 1e-9) {
    ySpan = 0.05;
  }
  const double yPadding = std::max(0.005, 0.08 * ySpan);
  plot_->xAxis->setRange(xLower, xUpper);
  plot_->yAxis->setRange(yMinimum - yPadding, yMaximum + yPadding);
  plot_->replot();
}

void InverseCpPlotView::fitYVisibleData() {
  QCPGraph* const graphs[] = {
      currentUpper_, currentLower_, targetUpper_, targetLower_,
      differenceUpper_, differenceLower_};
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

void InverseCpPlotView::setXRange(double lower, double upper) {
  if (!std::isfinite(lower) || !std::isfinite(upper) || lower >= upper) {
    return;
  }
  plot_->xAxis->setRange(lower, upper);
  plot_->replot();
}

bool InverseCpPlotView::dataXBounds(double& lower,
                                    double& upper) const noexcept {
  QCPGraph* const graphs[] = {
      currentUpper_, currentLower_, targetUpper_, targetLower_,
      differenceUpper_, differenceLower_};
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

double InverseCpPlotView::xRangeLower() const {
  return plot_->xAxis->range().lower;
}

double InverseCpPlotView::xRangeUpper() const {
  return plot_->xAxis->range().upper;
}

double InverseCpPlotView::yRangeLower() const {
  return plot_->yAxis->range().lower;
}

double InverseCpPlotView::yRangeUpper() const {
  return plot_->yAxis->range().upper;
}

void InverseCpPlotView::setXRangeChangedCallback(XRangeCallback callback) {
  xRangeChanged_ = std::move(callback);
}

void InverseCpPlotView::setFitCallback(FitCallback callback) {
  fitCallback_ = std::move(callback);
}

void InverseCpPlotView::setSampleMarkersEnabled(bool enabled) {
  sampleMarkersEnabled_ = enabled;
  applySampleMarkers();
}

void InverseCpPlotView::applySampleMarkers() {
  const auto styleFor = [this](const QCPGraph* graph) {
    return sampleMarkersEnabled_
               ? QCPScatterStyle(QCPScatterStyle::ssCircle,
                                 QPen(graph->pen().color(), 1.0),
                                 Qt::NoBrush, kSampleMarkerSize)
               : QCPScatterStyle(QCPScatterStyle::ssNone);
  };
  for (QCPGraph* graph :
       {currentUpper_, currentLower_, targetUpper_, targetLower_,
        differenceUpper_, differenceLower_}) {
    graph->setScatterStyle(styleFor(graph));
  }
  plot_->replot();
}

InverseCpPlotAxisLink::InverseCpPlotAxisLink(InverseCpPlotView* first,
                                             InverseCpPlotView* second)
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

InverseCpPlotAxisLink::~InverseCpPlotAxisLink() {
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

void InverseCpPlotAxisLink::propagate(InverseCpPlotView* target,
                                      double lower, double upper) {
  if (updating_ || target == nullptr) {
    return;
  }
  updating_ = true;
  target->setXRange(lower, upper);
  updating_ = false;
}

void InverseCpPlotAxisLink::fitBoth() {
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
  if (lower >= 0.0 && upper <= 1.0) {
    lower = 0.0;
    upper = 1.0;
  } else {
    double span = upper - lower;
    if (span < 1e-9) {
      span = 0.02;
    }
    const double padding = std::max(0.005, 0.03 * span);
    lower -= padding;
    upper += padding;
  }
  updating_ = true;
  first_->setXRange(lower, upper);
  second_->setXRange(lower, upper);
  updating_ = false;
  first_->fitYVisibleData();
  second_->fitYVisibleData();
}

}  // namespace xfoil::gui

// End: src/gui/plots/InverseCpPlotView.cpp
