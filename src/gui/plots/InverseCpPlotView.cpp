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
#include <limits>
#include <utility>
#include <vector>

#include <QColor>
#include <QEvent>
#include <QFont>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPointF>
#include <QResizeEvent>
#include <QPen>
#include <QShowEvent>
#include <QSizePolicy>
#include <QTimer>
#include <QVBoxLayout>
#include <QVector>

#include "GuiTheme.h"
#include "plots/InteractivePlotController.h"
#include "plots/PlotStyle.h"
#include "qcustomplot.h"

namespace xfoil::gui {
namespace {

QColor upperColor() {
  return QColor(192, 57, 43);
}

QColor lowerColor() {
  return QColor(28, 84, 140);
}

constexpr double kCurrentLineWidth = 2.0;
constexpr double kTargetLineWidth = 1.2;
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

double pointSegmentDistance(const QPoint& point, const QPointF& first,
                            const QPointF& second) {
  const QPointF p(point);
  const QPointF segment = second - first;
  const double lengthSquared = segment.x() * segment.x() +
                               segment.y() * segment.y();
  if (lengthSquared < 1.0e-18) {
    return std::hypot(p.x() - first.x(), p.y() - first.y());
  }
  const double t = std::clamp(
      ((p.x() - first.x()) * segment.x() +
       (p.y() - first.y()) * segment.y()) /
          lengthSquared,
      0.0, 1.0);
  const double x = first.x() + t * segment.x();
  const double y = first.y() + t * segment.y();
  return std::hypot(p.x() - x, p.y() - y);
}

}  // namespace

namespace {

class ViscousLegendWidget final : public QWidget {
 public:
  explicit ViscousLegendWidget(QWidget* parent) : QWidget(parent) {
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAccessibleName(QStringLiteral("Current Q / Viscous Cp"));
  }

  [[nodiscard]] QSize sizeHint() const override {
    const QFontMetrics metrics(font());
    const int textWidth = std::max(
        metrics.horizontalAdvance(QStringLiteral("Current Q")),
        metrics.horizontalAdvance(QStringLiteral("Viscous Cp")));
    return QSize(kLeft + kLineWidth + kGap + textWidth + kRight,
                 kTop + 2 * kRowHeight + kBottom);
  }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF background =
        QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    painter.setPen(QPen(theme::borderColor(), 1.0));
    painter.setBrush(QColor(255, 255, 255, 235));
    painter.drawRect(background);

    const int lineStart = kLeft;
    const int lineEnd = lineStart + kLineWidth;
    const int textLeft = lineEnd + kGap;
    const int firstCenter = kTop + kRowHeight / 2;
    const int secondCenter = firstCenter + kRowHeight;

    painter.setPen(QPen(QColor(QStringLiteral("#333333")), 2.0,
                        Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(lineStart, firstCenter, lineEnd, firstCenter);
    painter.setPen(QPen(QColor(QStringLiteral("#333333")), 1.2,
                        Qt::DashLine, Qt::RoundCap));
    painter.drawLine(lineStart, secondCenter, lineEnd, secondCenter);

    painter.setPen(QColor(QStringLiteral("#333333")));
    painter.drawText(
        QRect(textLeft, kTop, width() - textLeft - kRight, kRowHeight),
        Qt::AlignLeft | Qt::AlignVCenter,
        QStringLiteral("Current Q"));
    painter.drawText(
        QRect(textLeft, kTop + kRowHeight, width() - textLeft - kRight,
              kRowHeight),
        Qt::AlignLeft | Qt::AlignVCenter,
        QStringLiteral("Viscous Cp"));
  }

 private:
  static constexpr int kLeft = 7;
  static constexpr int kRight = 7;
  static constexpr int kTop = 3;
  static constexpr int kBottom = 3;
  static constexpr int kRowHeight = 17;
  static constexpr int kLineWidth = 26;
  static constexpr int kGap = 7;
};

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

  viscousLegend_ = new ViscousLegendWidget(this);
  viscousLegend_->setObjectName(QStringLiteral("inverseCpViscousLegend"));
  viscousLegend_->hide();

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
          : QStringLiteral("\u0394Cp"));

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

  const auto makeBaselineGraph = [this](const QString& name,
                                        const QColor& color) {
    QCPGraph* graph = plot_->addGraph(plot_->xAxis, plot_->yAxis);
    graph->setObjectName(name);
    graph->setName(name);
    QColor subdued = color;
    subdued.setAlpha(150);
    graph->setPen(QPen(subdued, 1.0, Qt::DashLine));
    graph->setLineStyle(QCPGraph::lsLine);
    graph->setScatterStyle(QCPScatterStyle::ssNone);
    graph->setAdaptiveSampling(false);
    graph->setVisible(false);
    return graph;
  };
  baselineUpper_ = makeBaselineGraph(
      QStringLiteral("inverseCpBaselineUpperGraph"), upperColor());
  baselineLower_ = makeBaselineGraph(
      QStringLiteral("inverseCpBaselineLowerGraph"), lowerColor());

  const auto makeMarkerGraph = [this](const QString& name,
                                      const QColor& color,
                                      bool fixed) {
    QCPGraph* graph = plot_->addGraph(plot_->xAxis, plot_->yAxis);
    graph->setObjectName(name);
    graph->setName(name);
    graph->setLineStyle(QCPGraph::lsNone);
    if (fixed) {
      graph->setScatterStyle(QCPScatterStyle(
          QCPScatterStyle::ssSquare, QPen(QColor(90, 90, 90), 1.0),
          QBrush(QColor(210, 210, 210)), 8.0));
    } else {
      graph->setScatterStyle(QCPScatterStyle(
          QCPScatterStyle::ssCircle, QPen(color, 1.5),
          QBrush(color.lighter(160)), 8.0));
    }
    graph->setAdaptiveSampling(false);
    graph->setVisible(false);
    return graph;
  };
  fixedUpper_ = makeMarkerGraph(QStringLiteral("inverseCpFixedUpperGraph"),
                                QColor(90, 90, 90), true);
  fixedLower_ = makeMarkerGraph(QStringLiteral("inverseCpFixedLowerGraph"),
                                QColor(90, 90, 90), true);
  userUpper_ = makeMarkerGraph(QStringLiteral("inverseCpUserUpperGraph"),
                               upperColor(), false);
  userLower_ = makeMarkerGraph(QStringLiteral("inverseCpUserLowerGraph"),
                               lowerColor(), false);
  activeNode_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  activeNode_->setObjectName(QStringLiteral("inverseCpActiveNodeGraph"));
  activeNode_->setName(QStringLiteral("Active node"));
  activeNode_->setLineStyle(QCPGraph::lsNone);
  activeNode_->setScatterStyle(QCPScatterStyle(
      QCPScatterStyle::ssCircle, QPen(QColor(25, 25, 25), 2.0),
      QBrush(QColor(255, 210, 0)), 12.0));
  activeNode_->setAdaptiveSampling(false);
  activeNode_->setVisible(false);

  segmentZone_ = new QCPItemRect(plot_);
  segmentZone_->setObjectName(QStringLiteral("inverseCpTargetSegmentZone"));
  segmentZone_->setClipToAxisRect(true);
  segmentZone_->setPen(
      QPen(QColor(128, 128, 128, 120), 1.0, Qt::DotLine));
  segmentZone_->setBrush(QColor(190, 190, 190, 45));
  segmentZone_->topLeft->setType(QCPItemPosition::ptPlotCoords);
  segmentZone_->bottomRight->setType(QCPItemPosition::ptPlotCoords);
  segmentZone_->setVisible(false);

  draftZone_ = new QCPItemRect(plot_);
  draftZone_->setObjectName(QStringLiteral("inverseCpDraftRegionZone"));
  draftZone_->setClipToAxisRect(true);
  draftZone_->setPen(
      QPen(QColor(28, 108, 160, 140), 1.0, Qt::DashLine));
  draftZone_->setBrush(QColor(120, 180, 220, 30));
  draftZone_->topLeft->setType(QCPItemPosition::ptPlotCoords);
  draftZone_->bottomRight->setType(QCPItemPosition::ptPlotCoords);
  draftZone_->setVisible(false);

  regionPickMarker_ = new QCPItemLine(plot_);
  regionPickMarker_->setObjectName(
      QStringLiteral("inverseCpRegionPickMarker"));
  regionPickMarker_->setClipToAxisRect(true);
  regionPickMarker_->setPen(
      QPen(QColor(0, 120, 200), 1.5, Qt::DashLine));
  regionPickMarker_->start->setType(QCPItemPosition::ptPlotCoords);
  regionPickMarker_->end->setType(QCPItemPosition::ptPlotCoords);
  regionPickMarker_->setVisible(false);

  regionPickCursorLine_ = new QCPItemLine(plot_);
  regionPickCursorLine_->setObjectName(
      QStringLiteral("inverseCpRegionPickCursorLine"));
  regionPickCursorLine_->setClipToAxisRect(true);
  regionPickCursorLine_->setPen(
      QPen(QColor(0, 120, 200), 1.0, Qt::DashLine));
  regionPickCursorLine_->start->setType(QCPItemPosition::ptPlotCoords);
  regionPickCursorLine_->end->setType(QCPItemPosition::ptPlotCoords);
  regionPickCursorLine_->setVisible(false);

  pickZone_ = new QCPItemRect(plot_);
  pickZone_->setObjectName(QStringLiteral("inverseCpPickRegionZone"));
  pickZone_->setClipToAxisRect(true);
  pickZone_->setPen(
      QPen(QColor(128, 128, 128, 100), 1.0, Qt::DotLine));
  pickZone_->setBrush(QColor(190, 190, 190, 45));
  pickZone_->topLeft->setType(QCPItemPosition::ptPlotCoords);
  pickZone_->bottomRight->setType(QCPItemPosition::ptPlotCoords);
  pickZone_->setVisible(false);

  regionPickPoint_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  regionPickPoint_->setObjectName(
      QStringLiteral("inverseCpRegionPickPointGraph"));
  regionPickPoint_->setName(QStringLiteral("Region boundary"));
  regionPickPoint_->setLineStyle(QCPGraph::lsNone);
  regionPickPoint_->setScatterStyle(QCPScatterStyle(
      QCPScatterStyle::ssCircle, QPen(QColor(0, 100, 170), 2.0),
      QBrush(QColor(190, 225, 250)), 10.0));
  regionPickPoint_->setAdaptiveSampling(false);
  regionPickPoint_->setVisible(false);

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
  plot_->installEventFilter(this);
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
  positionViscousLegend();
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

void InverseCpPlotView::resizeEvent(QResizeEvent* event) {
  QWidget::resizeEvent(event);
  positionViscousLegend();
}

void InverseCpPlotView::positionViscousLegend() {
  if (viscousLegend_ == nullptr || viscousLegend_->isHidden()) {
    return;
  }
  viscousLegend_->adjustSize();
  const int margin = 8;
  const int x = std::max(margin, width() - viscousLegend_->width() - margin);
  viscousLegend_->move(x, margin);
  viscousLegend_->raise();
}

void InverseCpPlotView::setViscousTargetLegend(bool enabled) {
  if (viscousLegend_ == nullptr) {
    return;
  }
  viscousLegend_->setVisible(enabled);
  if (enabled) {
    positionViscousLegend();
  }
}

void InverseCpPlotView::setSnapshot(const InverseCpTarget& current,
                                    const InverseCpTarget& target,
                                    bool hasSegment, double segmentLowerX,
                                    double segmentUpperX, bool fit) {
  applyNormalTargetPens();
  clearDraftMarkers();
  baselineUpper_->setVisible(false);
  baselineLower_->setVisible(false);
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
  applyDraftZone(false, 0.0, 0.0);
  updateEmptyHint();

  if (fit && hasData_) {
    fitVisibleData();
  } else {
    plot_->replot();
  }
}


void InverseCpPlotView::applyNormalTargetPens() {
  const double width = thinViscousTarget_ ? 1.0 : kTargetLineWidth;
  targetUpper_->setPen(QPen(upperColor(), width, Qt::DashLine));
  targetLower_->setPen(QPen(lowerColor(), width, Qt::DashLine));
}

void InverseCpPlotView::applyEditedTargetPens() {
  targetUpper_->setPen(QPen(upperColor(), 1.2, Qt::SolidLine));
  targetLower_->setPen(QPen(lowerColor(), 1.2, Qt::SolidLine));
}

void InverseCpPlotView::clearDraftMarkers() {
  markers_.clear();
  for (QCPGraph* graph :
       {fixedUpper_, fixedLower_, userUpper_, userLower_, activeNode_}) {
    graph->data()->clear();
    graph->setVisible(false);
  }
}

void InverseCpPlotView::setMarkerGraphData(
    QCPGraph* graph, const std::vector<InverseCpMarkerView>& markers,
    InverseCpSide side, bool fixed) {
  QVector<double> x;
  QVector<double> y;
  for (const InverseCpMarkerView& marker : markers) {
    if (marker.side != side || marker.fixed != fixed) {
      continue;
    }
    x.push_back(marker.xOverChord);
    y.push_back(-marker.pressureCoefficient);
  }
  graph->setData(x, y, true);
  graph->setVisible(!x.isEmpty());
}

void InverseCpPlotView::setDraftSnapshot(
    const InverseCpTarget& current, const InverseCpTarget& baseline,
    const InverseCpTarget& edited,
    const std::vector<InverseCpMarkerView>& markers,
    std::optional<std::pair<InverseCpSide, std::size_t>> active,
    bool fit,
    std::optional<std::pair<double, double>> existingSegment,
    std::optional<std::pair<double, double>> draftRegion) {
  markers_ = markers;
  if (kind_ == Kind::difference) {
    setSnapshot(baseline, edited, false, 0.0, 0.0, fit);
    return;
  }

  applyEditedTargetPens();
  const auto setGraph = [](QCPGraph* graph,
                           const std::vector<InverseCpPoint>& side) {
    QVector<double> x;
    QVector<double> y;
    x.reserve(static_cast<int>(side.size()));
    y.reserve(static_cast<int>(side.size()));
    for (const InverseCpPoint& point : side) {
      if (!finitePoint(point)) {
        continue;
      }
      x.push_back(point.xOverChord);
      y.push_back(-point.pressureCoefficient);
    }
    graph->setData(x, y, true);
    graph->setVisible(!x.isEmpty());
  };
  setGraph(currentUpper_, current.upper);
  setGraph(currentLower_, current.lower);
  setGraph(baselineUpper_, baseline.upper);
  setGraph(baselineLower_, baseline.lower);
  setGraph(targetUpper_, edited.upper);
  setGraph(targetLower_, edited.lower);
  baselineUpper_->setVisible(!baseline.upper.empty());
  baselineLower_->setVisible(!baseline.lower.empty());

  currentPointCount_ = std::max(current.upper.size(), current.lower.size());
  targetPointCount_ = std::max(edited.upper.size(), edited.lower.size());
  hasTargetData_ = true;
  hasDifferenceData_ = false;
  gridMismatch_ = false;
  hasData_ = !current.upper.empty() || !current.lower.empty() ||
             !edited.upper.empty() || !edited.lower.empty();
  setMarkerGraphData(fixedUpper_, markers, InverseCpSide::upper, true);
  setMarkerGraphData(fixedLower_, markers, InverseCpSide::lower, true);
  setMarkerGraphData(userUpper_, markers, InverseCpSide::upper, false);
  setMarkerGraphData(userLower_, markers, InverseCpSide::lower, false);
  activeNode_->data()->clear();
  activeNode_->setVisible(false);
  if (active.has_value()) {
    for (const InverseCpMarkerView& marker : markers) {
      if (!marker.fixed && marker.side == active->first &&
          marker.userIndex == active->second) {
        QVector<double> x;
        QVector<double> y;
        x.push_back(marker.xOverChord);
        y.push_back(-marker.pressureCoefficient);
        activeNode_->setData(x, y, true);
        activeNode_->setVisible(true);
        break;
      }
    }
  }
  applySegmentX(existingSegment.has_value(),
                existingSegment.has_value() ? existingSegment->first : 0.0,
                existingSegment.has_value() ? existingSegment->second : 0.0);
  applyDraftZone(draftRegion.has_value(),
                 draftRegion.has_value() ? draftRegion->first : 0.0,
                 draftRegion.has_value() ? draftRegion->second : 0.0);
  updateEmptyHint();
  if (fit && hasData_) {
    fitVisibleData();
  } else {
    plot_->replot();
  }
}

void InverseCpPlotView::setRegionPickEnabled(bool enabled) {
  regionPickEnabled_ = enabled;
  regionPickPressed_ = false;
  regionPickMovingAnchor_ = false;
  regionPickCandidate_ = false;
  regionPickHasCursor_ = false;
  regionPickAnchor_.reset();
  if (regionPickMarker_ != nullptr) {
    regionPickMarker_->setVisible(false);
  }
  if (regionPickCursorLine_ != nullptr) {
    regionPickCursorLine_->setVisible(false);
  }
  if (pickZone_ != nullptr) {
    pickZone_->setVisible(false);
  }
  if (regionPickPoint_ != nullptr) {
    regionPickPoint_->data()->clear();
    regionPickPoint_->setVisible(false);
  }
  if (enabled) {
    plot_->setFocusPolicy(Qt::StrongFocus);
    plot_->setFocus(Qt::MouseFocusReason);
  }
  plot_->replot();
}

void InverseCpPlotView::setRegionPickCallback(RegionPickCallback callback) {
  regionPickCallback_ = std::move(callback);
}

void InverseCpPlotView::setRegionCancelCallback(
    RegionCancelCallback callback) {
  regionCancelCallback_ = std::move(callback);
}

void InverseCpPlotView::setRegionAnchorCallback(
    RegionAnchorCallback callback) {
  regionAnchorCallback_ = std::move(callback);
}

void InverseCpPlotView::setFixedAnchorDragCallback(
    FixedAnchorDragCallback callback) {
  fixedAnchorDragCallback_ = std::move(callback);
}

void InverseCpPlotView::setFixedAnchorDragCancelCallback(
    FixedAnchorDragCancelCallback callback) {
  fixedAnchorDragCancelCallback_ = std::move(callback);
}

void InverseCpPlotView::setRegionPickAnchor(
    std::optional<std::pair<InverseCpSide, double>> anchor) {
  regionPickAnchor_ = anchor;
  regionPickHasCursor_ = false;
  regionPickCandidate_ = false;
  if (regionPickPoint_ != nullptr) {
    regionPickPoint_->data()->clear();
    regionPickPoint_->setVisible(false);
  }
  if (!regionPickAnchor_.has_value()) {
    if (regionPickMarker_ != nullptr) {
      regionPickMarker_->setVisible(false);
    }
    if (regionPickCursorLine_ != nullptr) {
      regionPickCursorLine_->setVisible(false);
    }
    if (pickZone_ != nullptr) {
      pickZone_->setVisible(false);
    }
    plot_->replot();
    return;
  }
  updateRegionPickPreview();
}

void InverseCpPlotView::updateRegionPickPreview() {
  if (regionPickMarker_ == nullptr || regionPickCursorLine_ == nullptr ||
      pickZone_ == nullptr || regionPickPoint_ == nullptr) {
    return;
  }
  const auto targetCpAt = [this](InverseCpSide side, double x) {
    QCPGraph* graph =
        side == InverseCpSide::upper ? targetUpper_ : targetLower_;
    if (graph == nullptr || graph->dataCount() == 0) {
      return std::optional<double>{};
    }
    const auto data = graph->data();
    const auto first = data->constBegin();
    const auto last = data->constEnd();
    if (x < first->key || x > (last - 1)->key) {
      return std::optional<double>{};
    }
    auto upper = first;
    for (auto it = first; it != last; ++it) {
      if (it->key >= x) {
        upper = it;
        break;
      }
    }
    if (upper == first) {
      return std::optional<double>{upper->value};
    }
    const auto lower = upper - 1;
    const double span = upper->key - lower->key;
    if (!(span > 0.0)) {
      return std::optional<double>{upper->value};
    }
    const double t = (x - lower->key) / span;
    return std::optional<double>{lower->value + t * (upper->value - lower->value)};
  };
  const auto setPoint = [this, &targetCpAt](InverseCpSide side, double x) {
    const std::optional<double> cp = targetCpAt(side, x);
    if (!cp.has_value() || !std::isfinite(cp.value())) {
      regionPickPoint_->data()->clear();
      regionPickPoint_->setVisible(false);
      return;
    }
    QVector<double> xs{x};
    QVector<double> ys{cp.value()};
    regionPickPoint_->setData(xs, ys, true);
    regionPickPoint_->setVisible(true);
  };
  if (!regionPickAnchor_.has_value()) {
    if (regionPickCandidate_ && std::isfinite(regionPickCandidateX_)) {
      regionPickMarker_->setVisible(true);
      regionPickMarker_->start->setCoords(regionPickCandidateX_, -1.0e6);
      regionPickMarker_->end->setCoords(regionPickCandidateX_, 1.0e6);
      setPoint(regionPickCandidateSide_, regionPickCandidateX_);
    } else {
      regionPickMarker_->setVisible(false);
      regionPickPoint_->setVisible(false);
    }
    regionPickCursorLine_->setVisible(false);
    pickZone_->setVisible(false);
    plot_->replot();
    return;
  }
  const InverseCpSide anchorSide = regionPickAnchor_->first;
  const double anchorX = regionPickAnchor_->second;
  regionPickMarker_->setVisible(true);
  regionPickMarker_->start->setCoords(anchorX, -1.0e6);
  regionPickMarker_->end->setCoords(anchorX, 1.0e6);
  setPoint(anchorSide, anchorX);
  if (!regionPickHasCursor_ || regionPickCursorSide_ != anchorSide ||
      !std::isfinite(regionPickCursorX_)) {
    regionPickCursorLine_->setVisible(false);
    pickZone_->setVisible(false);
    plot_->replot();
    return;
  }
  regionPickCursorLine_->setVisible(true);
  regionPickCursorLine_->start->setCoords(regionPickCursorX_, -1.0e6);
  regionPickCursorLine_->end->setCoords(regionPickCursorX_, 1.0e6);
  const double lower = std::min(anchorX, regionPickCursorX_);
  const double upper = std::max(anchorX, regionPickCursorX_);
  const bool usable = upper > lower;
  pickZone_->setVisible(usable);
  if (usable) {
    pickZone_->topLeft->setCoords(lower, 1.0e6);
    pickZone_->bottomRight->setCoords(upper, -1.0e6);
  }
  plot_->replot();
}

void InverseCpPlotView::setEditingEnabled(bool enabled) {
  if (!enabled && dragging_) {
    finishDrag(true);
  }
  if (!enabled && fixedAnchorDragging_) {
    fixedAnchorDragging_ = false;
    if (regionPickMarker_ != nullptr) {
      regionPickMarker_->setVisible(false);
    }
    if (regionPickCursorLine_ != nullptr) {
      regionPickCursorLine_->setVisible(false);
    }
    if (pickZone_ != nullptr) {
      pickZone_->setVisible(false);
    }
    if (fixedAnchorDragCancelCallback_) {
      fixedAnchorDragCancelCallback_();
    }
  }
  editingEnabled_ = enabled;
  if (enabled) {
    plot_->setFocusPolicy(Qt::StrongFocus);
    plot_->setFocus(Qt::OtherFocusReason);
  } else {
    plot_->setCursor(Qt::ArrowCursor);
  }
}

void InverseCpPlotView::setThinViscousTarget(bool enabled) {
  if (thinViscousTarget_ == enabled) {
    return;
  }
  thinViscousTarget_ = enabled;
  const double currentWidth = enabled ? 2.2 : kCurrentLineWidth;
  currentUpper_->setPen(
      QPen(upperColor(), currentWidth, Qt::SolidLine));
  currentLower_->setPen(
      QPen(lowerColor(), currentWidth, Qt::SolidLine));
  applyNormalTargetPens();
  plot_->replot();
}

void InverseCpPlotView::setDifferenceLabel(const QString& label) {
  plot_->yAxis->setLabel(label);
  plot_->replot();
}

void InverseCpPlotView::setAddNodeCallback(AddNodeCallback callback) {
  addNodeCallback_ = std::move(callback);
}

void InverseCpPlotView::setDeleteNodeCallback(
    DeleteNodeCallback callback) {
  deleteNodeCallback_ = std::move(callback);
}

void InverseCpPlotView::setDragStartCallback(DragStartCallback callback) {
  dragStartCallback_ = std::move(callback);
}

void InverseCpPlotView::setDragMoveCallback(DragMoveCallback callback) {
  dragMoveCallback_ = std::move(callback);
}

void InverseCpPlotView::setDragEndCallback(DragEndCallback callback) {
  dragEndCallback_ = std::move(callback);
}

void InverseCpPlotView::setDragCancelCallback(
    DragCancelCallback callback) {
  dragCancelCallback_ = std::move(callback);
}

void InverseCpPlotView::setDragUndoCallback(DragUndoCallback callback) {
  dragUndoCallback_ = std::move(callback);
}

bool InverseCpPlotView::nearestUserMarker(const QPoint& position,
                                          InverseCpSide& side,
                                          std::size_t& index) const {
  const double radius =
      InteractivePlotController::selectionRadiusPixels();
  bool found = false;
  double best = 0.0;
  for (const InverseCpMarkerView& marker : markers_) {
    if (marker.fixed) {
      continue;
    }
    const double px =
        plot_->xAxis->coordToPixel(marker.xOverChord);
    const double py =
        plot_->yAxis->coordToPixel(-marker.pressureCoefficient);
    const double distance =
        std::hypot(px - position.x(), py - position.y());
    if (distance <= radius && (!found || distance < best)) {
      found = true;
      best = distance;
      side = marker.side;
      index = marker.userIndex;
    }
  }
  return found;
}

bool InverseCpPlotView::nearestFixedMarker(const QPoint& position,
                                           InverseCpSide& side,
                                           double& xOverChord) const {
  constexpr double radius = 12.0;
  bool found = false;
  double best = 0.0;
  for (const InverseCpMarkerView& marker : markers_) {
    if (!marker.fixed) {
      continue;
    }
    const double px =
        plot_->xAxis->coordToPixel(marker.xOverChord);
    const double py =
        plot_->yAxis->coordToPixel(-marker.pressureCoefficient);
    const double distance =
        std::hypot(px - position.x(), py - position.y());
    if (distance <= radius && (!found || distance < best)) {
      found = true;
      best = distance;
      side = marker.side;
      xOverChord = marker.xOverChord;
    }
  }
  return found;
}

void InverseCpPlotView::updateFixedDragMarker(
    InverseCpSide side, double originalX, double xOverChord) {
  QCPGraph* graph =
      side == InverseCpSide::upper ? fixedUpper_ : fixedLower_;
  if (graph == nullptr || graph->dataCount() == 0) {
    return;
  }
  const auto data = graph->data();
  QVector<double> xs;
  QVector<double> ys;
  xs.reserve(data->size());
  ys.reserve(data->size());
  for (auto it = data->constBegin(); it != data->constEnd(); ++it) {
    xs.push_back(std::abs(it->key - originalX) < 1.0e-12 ? xOverChord
                                                         : it->key);
    ys.push_back(it->value);
  }
  graph->setData(xs, ys, true);
  plot_->replot();
}

void InverseCpPlotView::updateFixedAnchorPreview() {
  if (!fixedAnchorDragging_ || !fixedAnchorHasOther_ ||
      regionPickMarker_ == nullptr || regionPickCursorLine_ == nullptr ||
      pickZone_ == nullptr) {
    return;
  }
  regionPickMarker_->setVisible(true);
  regionPickMarker_->start->setCoords(fixedAnchorOtherX_, -1.0e6);
  regionPickMarker_->end->setCoords(fixedAnchorOtherX_, 1.0e6);
  regionPickCursorLine_->setVisible(true);
  regionPickCursorLine_->start->setCoords(fixedAnchorCurrentX_, -1.0e6);
  regionPickCursorLine_->end->setCoords(fixedAnchorCurrentX_, 1.0e6);
  const double lower = std::min(fixedAnchorOtherX_, fixedAnchorCurrentX_);
  const double upper = std::max(fixedAnchorOtherX_, fixedAnchorCurrentX_);
  const bool usable = upper > lower;
  pickZone_->setVisible(usable);
  if (usable) {
    pickZone_->topLeft->setCoords(lower, 1.0e6);
    pickZone_->bottomRight->setCoords(upper, -1.0e6);
  }
  plot_->replot();
}

bool InverseCpPlotView::nearestTargetSide(const QPoint& position,
                                          InverseCpSide& side) const {
  const double radius =
      InteractivePlotController::selectionRadiusPixels();
  const double upperDistance =
      graphDistancePixels(targetUpper_, position);
  const double lowerDistance =
      graphDistancePixels(targetLower_, position);
  if (upperDistance > radius && lowerDistance > radius) {
    return false;
  }
  side = upperDistance <= lowerDistance ? InverseCpSide::upper
                                        : InverseCpSide::lower;
  return true;
}

double InverseCpPlotView::graphDistancePixels(
    QCPGraph* graph, const QPoint& position) const {
  if (graph == nullptr || !graph->visible() || graph->dataCount() == 0) {
    return std::numeric_limits<double>::infinity();
  }
  const auto data = graph->data();
  bool hasPrevious = false;
  QPointF previous;
  double best = std::numeric_limits<double>::infinity();
  for (auto it = data->constBegin(); it != data->constEnd(); ++it) {
    const QPointF current(
        plot_->xAxis->coordToPixel(it->key),
        plot_->yAxis->coordToPixel(it->value));
    if (hasPrevious) {
      best = std::min(best,
                      pointSegmentDistance(position, previous, current));
    }
    previous = current;
    hasPrevious = true;
  }
  if (!hasPrevious) {
    return best;
  }
  if (graph->dataCount() == 1) {
    return std::hypot(previous.x() - position.x(),
                      previous.y() - position.y());
  }
  return best;
}

void InverseCpPlotView::finishDrag(bool cancelled) {
  if (!dragging_) {
    return;
  }
  dragging_ = false;
  plot_->setCursor(Qt::ArrowCursor);
  if (cancelled) {
    if (dragCancelCallback_) {
      dragCancelCallback_();
    }
  } else if (dragEndCallback_) {
    dragEndCallback_();
  }
}

bool InverseCpPlotView::eventFilter(QObject* watched, QEvent* event) {
  if (watched != plot_) {
    return QWidget::eventFilter(watched, event);
  }
  if (regionPickEnabled_) {
    const auto anchorPixel = [this]() {
      if (!regionPickAnchor_.has_value() || targetUpper_ == nullptr ||
          targetLower_ == nullptr) {
        return QPoint{-10000, -10000};
      }
      QCPGraph* graph = regionPickAnchor_->first == InverseCpSide::upper
                            ? targetUpper_
                            : targetLower_;
      if (graph == nullptr || graph->dataCount() == 0) {
        return QPoint{-10000, -10000};
      }
      const auto data = graph->data();
      const auto first = data->constBegin();
      const auto last = data->constEnd();
      const double x = regionPickAnchor_->second;
      if (x < first->key || x > (last - 1)->key) {
        return QPoint{-10000, -10000};
      }
      auto upper = first;
      for (auto it = first; it != last; ++it) {
        if (it->key >= x) {
          upper = it;
          break;
        }
      }
      const auto lower = upper == first ? upper : upper - 1;
      double y = upper->value;
      const double span = upper->key - lower->key;
      if (span > 0.0) {
        y = lower->value + (x - lower->key) / span *
                               (upper->value - lower->value);
      }
      return QPoint(
          static_cast<int>(plot_->xAxis->coordToPixel(x)),
          static_cast<int>(plot_->yAxis->coordToPixel(y)));
    };
    const auto updateCursor = [this](const QPoint& position) {
      InverseCpSide side = InverseCpSide::upper;
      if (!nearestTargetSide(position, side)) {
        return;
      }
      double x = plot_->xAxis->pixelToCoord(position.x());
      x = std::min(1.0, std::max(0.0, x));
      regionPickHasCursor_ = true;
      regionPickCursorSide_ = side;
      regionPickCursorX_ = x;
      if (regionPickPressed_) {
        regionPickCandidate_ = true;
        regionPickCandidateSide_ = side;
        regionPickCandidateX_ = x;
      }
      updateRegionPickPreview();
    };
    if (event->type() == QEvent::MouseButtonPress) {
      auto* mouse = static_cast<QMouseEvent*>(event);
      if (mouse->button() != Qt::LeftButton) {
        return false;
      }
      plot_->setFocus(Qt::MouseFocusReason);
      regionPickPressed_ = true;
      if (regionPickAnchor_.has_value()) {
        const QPoint anchor = anchorPixel();
        if ((mouse->pos() - anchor).manhattanLength() <= 12) {
          regionPickMovingAnchor_ = true;
          regionPickCandidate_ = false;
          regionPickHasCursor_ = false;
          updateRegionPickPreview();
          return true;
        }
      }
      regionPickMovingAnchor_ = false;
      updateCursor(mouse->pos());
      return true;
    }
    if (event->type() == QEvent::MouseMove) {
      if (regionPickPressed_) {
        const QPoint position = static_cast<QMouseEvent*>(event)->pos();
        if (regionPickMovingAnchor_ && regionPickAnchor_.has_value()) {
          double x = plot_->xAxis->pixelToCoord(position.x());
          x = std::min(1.0, std::max(0.0, x));
          regionPickAnchor_->second = x;
          regionPickHasCursor_ = false;
          updateRegionPickPreview();
          return true;
        }
        updateCursor(position);
        return true;
      }
      if (regionPickAnchor_.has_value()) {
        updateCursor(static_cast<QMouseEvent*>(event)->pos());
      }
      return false;
    }
    if (event->type() == QEvent::MouseButtonRelease) {
      auto* mouse = static_cast<QMouseEvent*>(event);
      if (mouse->button() != Qt::LeftButton) {
        return false;
      }
      if (regionPickPressed_) {
        regionPickPressed_ = false;
        if (regionPickMovingAnchor_ && regionPickAnchor_.has_value()) {
          regionPickMovingAnchor_ = false;
          double x = plot_->xAxis->pixelToCoord(mouse->pos().x());
          x = std::min(1.0, std::max(0.0, x));
          regionPickAnchor_->second = x;
          const InverseCpSide side = regionPickAnchor_->first;
          regionPickHasCursor_ = false;
          if (regionAnchorCallback_) {
            regionAnchorCallback_(side, x);
          }
          updateRegionPickPreview();
          return true;
        }
        updateCursor(mouse->pos());
        const bool haveCandidate = regionPickCandidate_;
        const InverseCpSide side = regionPickCandidateSide_;
        const double x = regionPickCandidateX_;
        regionPickCandidate_ = false;
        regionPickHasCursor_ = false;
        if (haveCandidate && regionPickCallback_) {
          regionPickCallback_(side, x);
        }
        updateRegionPickPreview();
      }
      return true;
    }
    if (event->type() == QEvent::KeyPress &&
        static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
      regionPickPressed_ = false;
      regionPickMovingAnchor_ = false;
      regionPickCandidate_ = false;
      regionPickHasCursor_ = false;
      if (regionPickMarker_ != nullptr) {
        regionPickMarker_->setVisible(false);
      }
      if (regionPickCursorLine_ != nullptr) {
        regionPickCursorLine_->setVisible(false);
      }
      if (pickZone_ != nullptr) {
        pickZone_->setVisible(false);
      }
      if (regionCancelCallback_) {
        regionCancelCallback_();
      }
      return true;
    }
    if (event->type() == QEvent::Wheel) {
      return false;
    }
  }
  if (event->type() == QEvent::MouseButtonPress) {
    auto* mouse = static_cast<QMouseEvent*>(event);
    if (dragging_) {
      return true;
    }
    if (!editingEnabled_ || mouse->button() != Qt::LeftButton) {
      return false;
    }
    // The plot accepts mouse focus on a normal click.  The press is consumed
    // by this filter, so set focus explicitly; otherwise Escape after a drag
    // would be delivered to an unrelated widget.
    plot_->setFocus(Qt::MouseFocusReason);
    const QPoint position = mouse->pos();
    if (plot_->axisRect() == nullptr ||
        !plot_->axisRect()->rect().contains(position)) {
      return false;
    }
    const Qt::KeyboardModifiers modifiers = mouse->modifiers();
    if ((modifiers & Qt::ControlModifier) != 0) {
      InverseCpSide side = InverseCpSide::upper;
      if (nearestTargetSide(position, side)) {
        double x = plot_->xAxis->pixelToCoord(position.x());
        x = std::min(1.0, std::max(0.0, x));
        if (addNodeCallback_) {
          addNodeCallback_(side, x);
        }
      }
      return true;
    }
    if ((modifiers & Qt::AltModifier) != 0) {
      InverseCpSide side = InverseCpSide::upper;
      std::size_t index = 0;
      if (nearestUserMarker(position, side, index) &&
          deleteNodeCallback_) {
        deleteNodeCallback_(side, index);
      }
      return true;
    }
    {
      InverseCpSide fixedSide = InverseCpSide::upper;
      double fixedX = 0.0;
      if (nearestFixedMarker(position, fixedSide, fixedX)) {
        fixedAnchorDragging_ = true;
        fixedAnchorDragSide_ = fixedSide;
        fixedAnchorDragOriginalX_ = fixedX;
        fixedAnchorCurrentX_ = fixedX;
        fixedAnchorHasOther_ = false;
        for (const InverseCpMarkerView& marker : markers_) {
          if (marker.fixed && marker.side == fixedSide &&
              std::abs(marker.xOverChord - fixedX) > 1.0e-12) {
            fixedAnchorOtherX_ = marker.xOverChord;
            fixedAnchorHasOther_ = true;
            break;
          }
        }
        updateFixedAnchorPreview();
        plot_->setCursor(Qt::SizeHorCursor);
        return true;
      }
    }
    InverseCpSide side = InverseCpSide::upper;
    std::size_t index = 0;
    if (nearestUserMarker(position, side, index)) {
      dragging_ = true;
      dragSide_ = side;
      dragIndex_ = index;
      plot_->setCursor(Qt::SizeAllCursor);
      if (dragStartCallback_) {
        dragStartCallback_(side, index);
      }
      return true;
    }
    return false;
  }
  if (event->type() == QEvent::MouseMove && fixedAnchorDragging_) {
    auto* mouse = static_cast<QMouseEvent*>(event);
    double x = plot_->xAxis->pixelToCoord(mouse->pos().x());
    x = std::min(1.0, std::max(0.0, x));
    fixedAnchorCurrentX_ = x;
    updateFixedDragMarker(fixedAnchorDragSide_,
                          fixedAnchorDragOriginalX_, x);
    updateFixedAnchorPreview();
    return true;
  }
  if (event->type() == QEvent::MouseButtonRelease && fixedAnchorDragging_ &&
      static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
    auto* mouse = static_cast<QMouseEvent*>(event);
    double x = plot_->xAxis->pixelToCoord(mouse->pos().x());
    x = std::min(1.0, std::max(0.0, x));
    fixedAnchorDragging_ = false;
    plot_->setCursor(Qt::ArrowCursor);
    if (regionPickMarker_ != nullptr) {
      regionPickMarker_->setVisible(false);
    }
    if (regionPickCursorLine_ != nullptr) {
      regionPickCursorLine_->setVisible(false);
    }
    if (pickZone_ != nullptr) {
      pickZone_->setVisible(false);
    }
    if (fixedAnchorDragCallback_) {
      fixedAnchorDragCallback_(fixedAnchorDragSide_,
                               fixedAnchorDragOriginalX_, x);
    } else {
      plot_->replot();
    }
    return true;
  }
  if (event->type() == QEvent::MouseMove && dragging_) {
    auto* mouse = static_cast<QMouseEvent*>(event);
    double x = plot_->xAxis->pixelToCoord(mouse->pos().x());
    x = std::min(1.0, std::max(0.0, x));
    const double cp = -plot_->yAxis->pixelToCoord(mouse->pos().y());
    if (std::isfinite(x) && std::isfinite(cp) && dragMoveCallback_) {
      dragMoveCallback_(x, cp);
    }
    return true;
  }
  if (event->type() == QEvent::MouseButtonRelease && dragging_ &&
      static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
    finishDrag(false);
    return true;
  }
  if (event->type() == QEvent::KeyPress &&
      static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
    if (dragging_) {
      finishDrag(true);
      return true;
    }
    if (fixedAnchorDragging_) {
      fixedAnchorDragging_ = false;
      plot_->setCursor(Qt::ArrowCursor);
      if (regionPickMarker_ != nullptr) {
        regionPickMarker_->setVisible(false);
      }
      if (regionPickCursorLine_ != nullptr) {
        regionPickCursorLine_->setVisible(false);
      }
      if (pickZone_ != nullptr) {
        pickZone_->setVisible(false);
      }
      if (fixedAnchorDragCancelCallback_) {
        fixedAnchorDragCancelCallback_();
      } else {
        plot_->replot();
      }
      return true;
    }
    if (editingEnabled_ && dragUndoCallback_ && dragUndoCallback_()) {
      return true;
    }
  }
  if (event->type() == QEvent::Wheel &&
      (dragging_ || fixedAnchorDragging_)) {
    return true;
  }
  return false;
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
  if (viscousLegend_ != nullptr) {
    viscousLegend_->hide();
  }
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
  if (draftZone_ != nullptr) {
    draftZone_->setVisible(false);
  }
  if (regionPickMarker_ != nullptr) {
    regionPickMarker_->setVisible(false);
  }
  clearDraftMarkers();
  baselineUpper_->setVisible(false);
  baselineLower_->setVisible(false);
  dragging_ = false;
  fixedAnchorDragging_ = false;
  fixedAnchorHasOther_ = false;
  plot_->setCursor(Qt::ArrowCursor);
  updateEmptyHint();
  plot_->xAxis->setRange(0.0, 1.0);
  plot_->yAxis->setRange(-1.0, 1.0);
  plot_->replot();
}

void InverseCpPlotView::applyDraftZone(bool valid, double lower,
                                        double upper) {
  if (draftZone_ == nullptr) {
    return;
  }
  const bool usable = valid && std::isfinite(lower) && std::isfinite(upper) &&
                      upper > lower;
  draftZone_->setVisible(usable);
  if (!usable) {
    return;
  }
  draftZone_->topLeft->setCoords(lower, 1.0e6);
  draftZone_->bottomRight->setCoords(upper, -1.0e6);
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

void InverseCpPlotView::setYRange(double lower, double upper) {
  if (!std::isfinite(lower) || !std::isfinite(upper) || lower >= upper) {
    return;
  }
  plot_->yAxis->setRange(lower, upper);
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

bool InverseCpPlotView::dataYBounds(double& lower,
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

void InverseCpPlotView::setFirstShowFitEnabled(bool enabled) {
  firstShowFitEnabled_ = enabled;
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
