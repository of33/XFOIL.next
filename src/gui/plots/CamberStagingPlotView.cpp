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
// Added-Camber/Added-Loading plots and the Added-Camber absolute draft
// presentation and node interaction.

#include "plots/CamberStagingPlotView.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include <QBrush>
#include <QEvent>
#include <QFont>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLocale>
#include <QMouseEvent>
#include <QPen>
#include <QPointF>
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
    if (graph == nullptr) {
      return;
    }
    const auto data = graph->data();
    for (auto it = data->constBegin(); it != data->constEnd(); ++it) {
      include(it->value);
    }
  }
};

QString valueText(double value) {
  return QLocale().toString(value, 'g', 8);
}

bool insideAxes(QCustomPlot* plot, const QPoint& position) {
  return plot != nullptr && plot->axisRect() != nullptr &&
         plot->axisRect()->rect().contains(position);
}

AddedCamberPoint asPlotPoint(const AddedLoadingPoint& point) {
  return AddedCamberPoint{point.x, point.deltaCp};
}

std::vector<AddedCamberPoint> asPlotPoints(
    const std::vector<AddedLoadingPoint>& points) {
  std::vector<AddedCamberPoint> result;
  result.reserve(points.size());
  for (const AddedLoadingPoint& point : points) {
    result.push_back(asPlotPoint(point));
  }
  return result;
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

  draftLegend_ = new QLabel(this);
  draftLegend_->setObjectName(
      kind_ == Kind::addedLoading
          ? QStringLiteral("addedLoadingDraftLegendLabel")
          : QStringLiteral("addedCamberDraftLegendLabel"));
  draftLegend_->setTextFormat(Qt::RichText);
  draftLegend_->setWordWrap(true);
  draftLegend_->setStyleSheet(
      QStringLiteral("color: #4b4b4b; padding: 1px 3px;"));
  draftLegend_->setAttribute(Qt::WA_TransparentForMouseEvents);
  QFont legendFont = draftLegend_->font();
  legendFont.setPointSizeF(std::max(7.5, legendFont.pointSizeF() - 1.0));
  draftLegend_->setFont(legendFont);
  draftLegend_->setVisible(false);
  outer->addWidget(draftLegend_);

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
                             : QStringLiteral("\u0394Cp"));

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

  setupDraftGraphs();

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
  plot_->installEventFilter(this);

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

void CamberStagingPlotView::setupDraftGraphs() {
  const bool loading = kind_ == Kind::addedLoading;
  const QString prefix = loading ? QStringLiteral("addedLoading")
                                 : QStringLiteral("addedCamber");
  const auto graphName = [&prefix](const char* suffix) {
    return prefix + QString::fromLatin1(suffix);
  };
  const QColor baselineColor(128, 128, 128);
  const QColor nodeColor(32, 78, 121);
  const QColor lockedColor(178, 106, 0);
  const QColor endpointColor(32, 121, 78);
  const QColor activeColor(213, 94, 0);
  const QColor curveColor =
      loading ? addedLoadingColor() : camberCurveColor();

  baselineGraph_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  baselineGraph_->setObjectName(graphName("BaselineGraph"));
  baselineGraph_->setName(QStringLiteral("Baseline"));
  baselineGraph_->setPen(QPen(baselineColor, 1.0, Qt::DashLine));
  baselineGraph_->setLineStyle(QCPGraph::lsLine);
  baselineGraph_->setScatterStyle(QCPScatterStyle::ssNone);
  baselineGraph_->setAdaptiveSampling(false);
  baselineGraph_->setVisible(false);

  editedGraph_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  editedGraph_->setObjectName(graphName("EditedGraph"));
  editedGraph_->setName(QStringLiteral("Edited"));
  editedGraph_->setPen(
      QPen(curveColor, kCamberPrimaryLineWidth, Qt::SolidLine));
  editedGraph_->setLineStyle(QCPGraph::lsLine);
  editedGraph_->setScatterStyle(QCPScatterStyle::ssNone);
  editedGraph_->setAdaptiveSampling(false);
  editedGraph_->setVisible(false);

  comparisonGraph_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  comparisonGraph_->setObjectName(graphName("ComparisonGraph"));
  comparisonGraph_->setName(QStringLiteral("Previous baseline"));
  comparisonGraph_->setPen(QPen(baselineColor, 1.0, Qt::DashLine));
  comparisonGraph_->setLineStyle(QCPGraph::lsLine);
  comparisonGraph_->setScatterStyle(QCPScatterStyle::ssNone);
  comparisonGraph_->setAdaptiveSampling(false);
  comparisonGraph_->setVisible(false);

  nodeGraph_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  nodeGraph_->setObjectName(graphName("NodeGraph"));
  nodeGraph_->setName(QStringLiteral("Control points"));
  nodeGraph_->setLineStyle(QCPGraph::lsNone);
  nodeGraph_->setScatterStyle(QCPScatterStyle(
      QCPScatterStyle::ssCircle, QPen(nodeColor, 1.0),
      QBrush(nodeColor), 7.0));
  nodeGraph_->setAdaptiveSampling(false);
  nodeGraph_->setVisible(false);

  lockedNodeGraph_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  lockedNodeGraph_->setObjectName(graphName("SlopeBreakGraph"));
  lockedNodeGraph_->setName(QStringLiteral("Slope break"));
  lockedNodeGraph_->setLineStyle(QCPGraph::lsNone);
  lockedNodeGraph_->setScatterStyle(QCPScatterStyle(
      QCPScatterStyle::ssDiamond, QPen(lockedColor, 1.0),
      QBrush(lockedColor), 8.0));
  lockedNodeGraph_->setAdaptiveSampling(false);
  lockedNodeGraph_->setVisible(false);

  endpointNodeGraph_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  endpointNodeGraph_->setObjectName(graphName("EndpointGraph"));
  endpointNodeGraph_->setName(QStringLiteral("LE/TE"));
  endpointNodeGraph_->setLineStyle(QCPGraph::lsNone);
  endpointNodeGraph_->setScatterStyle(QCPScatterStyle(
      QCPScatterStyle::ssSquare, QPen(endpointColor, 1.0),
      QBrush(endpointColor), 8.0));
  endpointNodeGraph_->setAdaptiveSampling(false);
  endpointNodeGraph_->setVisible(false);

  activeNodeGraph_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  activeNodeGraph_->setObjectName(graphName("ActiveNodeGraph"));
  activeNodeGraph_->setName(QStringLiteral("Active node"));
  activeNodeGraph_->setLineStyle(QCPGraph::lsNone);
  activeNodeGraph_->setScatterStyle(QCPScatterStyle(
      QCPScatterStyle::ssCircle, QPen(Qt::white, 1.5),
      QBrush(activeColor), 11.0));
  activeNodeGraph_->setAdaptiveSampling(false);
  activeNodeGraph_->setVisible(false);

  appliedNodeGraph_ = plot_->addGraph(plot_->xAxis, plot_->yAxis);
  appliedNodeGraph_->setObjectName(graphName("AppliedNodeGraph"));
  appliedNodeGraph_->setName(QStringLiteral("Applied control points"));
  appliedNodeGraph_->setLineStyle(QCPGraph::lsNone);
  appliedNodeGraph_->setScatterStyle(QCPScatterStyle(
      QCPScatterStyle::ssCircle, QPen(nodeColor, 1.0),
      Qt::NoBrush, 6.0));
  appliedNodeGraph_->setAdaptiveSampling(false);
  appliedNodeGraph_->setVisible(false);
}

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
  const bool reportHasData = !x.isEmpty();
  if (!draftActive_ && !appliedComparisonActive_) {
    hasData_ = reportHasData;
    graph_->setVisible(true);
    if (baselineGraph_ != nullptr) {
      baselineGraph_->setVisible(false);
      editedGraph_->setVisible(false);
      comparisonGraph_->setVisible(false);
      nodeGraph_->setVisible(false);
      lockedNodeGraph_->setVisible(false);
      endpointNodeGraph_->setVisible(false);
      activeNodeGraph_->setVisible(false);
      appliedNodeGraph_->setVisible(false);
    }
    if (draftLegend_ != nullptr) {
      draftLegend_->setVisible(false);
    }
  }
  if (!draftActive_) {
    updateSummary(report);
  }
  updateEmptyHint();
  if (fit) {
    fitVisibleData();
  } else {
    plot_->replot();
  }
}

void CamberStagingPlotView::setDraft(
    const std::vector<AddedCamberPoint>& baseline,
    const std::vector<AddedCamberPoint>& edited,
    const std::vector<AddedCamberPoint>& controlPoints,
    const std::vector<bool>& lockedX, std::optional<std::size_t> active,
    bool fit) {
  if (kind_ != Kind::addedCamber) {
    return;
  }
  draftBaseline_ = baseline;
  draftEdited_ = edited;
  draftControl_ = controlPoints;
  draftLocked_ = lockedX;
  if (draftLocked_.size() != draftControl_.size()) {
    draftLocked_.assign(draftControl_.size(), false);
  }
  draftEndpoint_.assign(draftControl_.size(), false);
  draftNotice_.clear();
  activeNode_ = active;
  draftActive_ = true;
  appliedComparisonActive_ = false;
  applyDraftGraphs();
  updateDraftLegend();
  updateEmptyHint();
  if (fit) {
    fitVisibleData();
  } else {
    plot_->replot();
  }
}

void CamberStagingPlotView::setAppliedComparison(
    const std::vector<AddedCamberPoint>& applied,
    const std::vector<AddedCamberPoint>& previousBaseline,
    const std::vector<AddedCamberPoint>& controlPoints, bool fit) {
  if (kind_ != Kind::addedCamber) {
    return;
  }
  draftBaseline_ = previousBaseline;
  draftEdited_ = applied;
  draftControl_ = controlPoints;
  draftLocked_.assign(draftControl_.size(), false);
  draftEndpoint_.assign(draftControl_.size(), false);
  draftNotice_.clear();
  activeNode_.reset();
  draftActive_ = false;
  appliedComparisonActive_ = true;
  draftEditingEnabled_ = false;
  draggingNode_ = false;
  interaction_->setPanEnabled(true);
  plot_->setCursor(Qt::CrossCursor);

  graph_->setVisible(false);
  baselineGraph_->setVisible(false);
  const auto setCurve = [](QCPGraph* graph,
                           const std::vector<AddedCamberPoint>& points,
                           bool visible) {
    QVector<double> x;
    QVector<double> y;
    x.reserve(static_cast<int>(points.size()));
    y.reserve(static_cast<int>(points.size()));
    for (const AddedCamberPoint& point : points) {
      x.push_back(point.x);
      y.push_back(point.y);
    }
    graph->setData(x, y, true);
    graph->setVisible(visible && !x.isEmpty());
  };
  setCurve(editedGraph_, applied, true);
  setCurve(comparisonGraph_, previousBaseline, true);

  QVector<double> nodeX;
  QVector<double> nodeY;
  nodeX.reserve(static_cast<int>(controlPoints.size()));
  nodeY.reserve(static_cast<int>(controlPoints.size()));
  for (const AddedCamberPoint& point : controlPoints) {
    nodeX.push_back(point.x);
    nodeY.push_back(point.y);
  }
  appliedNodeGraph_->setData(nodeX, nodeY, true);
  appliedNodeGraph_->setVisible(!nodeX.isEmpty());
  nodeGraph_->setVisible(false);
  lockedNodeGraph_->setVisible(false);
  endpointNodeGraph_->setVisible(false);
  activeNodeGraph_->setVisible(false);

  hasData_ = !applied.empty();
  updateDraftLegend();
  updateEmptyHint();
  if (fit) {
    fitVisibleData();
  } else {
    plot_->replot();
  }
}

void CamberStagingPlotView::setLoadingDraft(
    const std::vector<AddedLoadingPoint>& baseline,
    const std::vector<AddedLoadingPoint>& editedCurve,
    const std::vector<AddedLoadingPoint>& controlPoints,
    const std::vector<bool>& lockedX,
    const std::vector<bool>& endpoint,
    std::optional<std::size_t> active,
    const AddedLoadingSummary& summary, bool fit) {
  if (kind_ != Kind::addedLoading) {
    return;
  }
  draftBaseline_ = asPlotPoints(baseline);
  draftEdited_ = asPlotPoints(editedCurve);
  draftControl_ = asPlotPoints(controlPoints);
  draftLocked_ = lockedX;
  if (draftLocked_.size() != draftControl_.size()) {
    draftLocked_.assign(draftControl_.size(), false);
  }
  draftEndpoint_ = endpoint;
  if (draftEndpoint_.size() != draftControl_.size()) {
    draftEndpoint_.assign(draftControl_.size(), false);
  }
  draftNotice_.clear();
  activeNode_ = active;
  draftActive_ = true;
  appliedComparisonActive_ = false;
  applyDraftGraphs();
  setLoadingDraftSummary(summary);
  updateDraftLegend();
  updateEmptyHint();
  if (fit) {
    fitVisibleData();
  } else {
    plot_->replot();
  }
}

void CamberStagingPlotView::setLoadingAppliedComparison(
    const std::vector<AddedLoadingPoint>& appliedCurve,
    const std::vector<AddedLoadingPoint>& previousBaseline,
    const std::vector<AddedLoadingPoint>& controlPoints,
    const AddedLoadingSummary& summary, bool fit) {
  if (kind_ != Kind::addedLoading) {
    return;
  }
  draftBaseline_ = asPlotPoints(previousBaseline);
  draftEdited_ = asPlotPoints(appliedCurve);
  draftControl_ = asPlotPoints(controlPoints);
  draftLocked_.assign(draftControl_.size(), false);
  draftEndpoint_.assign(draftControl_.size(), false);
  draftNotice_.clear();
  activeNode_.reset();
  draftActive_ = false;
  appliedComparisonActive_ = true;
  draftEditingEnabled_ = false;
  draggingNode_ = false;
  interaction_->setPanEnabled(true);
  plot_->setCursor(Qt::CrossCursor);

  graph_->setVisible(false);
  baselineGraph_->setVisible(false);
  const auto setCurve = [](QCPGraph* graph,
                           const std::vector<AddedCamberPoint>& points,
                           bool visible) {
    QVector<double> x;
    QVector<double> y;
    x.reserve(static_cast<int>(points.size()));
    y.reserve(static_cast<int>(points.size()));
    for (const AddedCamberPoint& point : points) {
      x.push_back(point.x);
      y.push_back(point.y);
    }
    graph->setData(x, y, true);
    graph->setVisible(visible && !x.isEmpty());
  };
  setCurve(editedGraph_, draftEdited_, true);
  setCurve(comparisonGraph_, draftBaseline_, true);

  QVector<double> nodeX;
  QVector<double> nodeY;
  nodeX.reserve(static_cast<int>(draftControl_.size()));
  nodeY.reserve(static_cast<int>(draftControl_.size()));
  for (const AddedCamberPoint& point : draftControl_) {
    nodeX.push_back(point.x);
    nodeY.push_back(point.y);
  }
  appliedNodeGraph_->setData(nodeX, nodeY, true);
  appliedNodeGraph_->setVisible(!nodeX.isEmpty());
  nodeGraph_->setVisible(false);
  lockedNodeGraph_->setVisible(false);
  endpointNodeGraph_->setVisible(false);
  activeNodeGraph_->setVisible(false);

  hasData_ = !draftEdited_.empty();
  setLoadingDraftSummary(summary);
  updateDraftLegend();
  updateEmptyHint();
  if (fit) {
    fitVisibleData();
  } else {
    plot_->replot();
  }
}

void CamberStagingPlotView::setDerivedCamberDraft(
    const std::vector<AddedCamberPoint>& baseline,
    const std::vector<AddedCamberPoint>& edited,
    const QString& notice, bool fit) {
  if (kind_ != Kind::addedCamber) {
    return;
  }
  draftBaseline_ = baseline;
  draftEdited_ = edited;
  draftControl_.clear();
  draftLocked_.clear();
  draftEndpoint_.clear();
  draftNotice_ = notice;
  activeNode_.reset();
  draftActive_ = true;
  appliedComparisonActive_ = false;
  draftEditingEnabled_ = false;
  draggingNode_ = false;
  interaction_->setPanEnabled(true);
  plot_->setCursor(Qt::ArrowCursor);
  applyDraftGraphs();
  updateDraftLegend();
  updateEmptyHint();
  if (fit) {
    fitVisibleData();
  } else {
    plot_->replot();
  }
}

void CamberStagingPlotView::clearDerivedCamberDraft() {
  if (kind_ == Kind::addedCamber && draftActive_ &&
      draftControl_.empty()) {
    clearDraft();
  }
}

void CamberStagingPlotView::clearLoadingDraft() {
  if (kind_ == Kind::addedLoading && draftActive_) {
    clearDraft();
  }
}

void CamberStagingPlotView::setLoadingDraftSummary(
    const AddedLoadingSummary& summary) {
  if (kind_ != Kind::addedLoading) {
    return;
  }
  showSummary(std::optional<AddedLoadingSummary>{summary});
}

void CamberStagingPlotView::clearDraft() {
  draftActive_ = false;
  appliedComparisonActive_ = false;
  draftEditingEnabled_ = false;
  draggingNode_ = false;
  activeNode_.reset();
  draftBaseline_.clear();
  draftEdited_.clear();
  draftControl_.clear();
  draftLocked_.clear();
  draftEndpoint_.clear();
  draftNotice_.clear();
  interaction_->setPanEnabled(true);
  plot_->setCursor(Qt::CrossCursor);
  if (baselineGraph_ != nullptr) {
    baselineGraph_->setVisible(false);
    editedGraph_->setVisible(false);
    comparisonGraph_->setVisible(false);
    nodeGraph_->setVisible(false);
    lockedNodeGraph_->setVisible(false);
    endpointNodeGraph_->setVisible(false);
    activeNodeGraph_->setVisible(false);
    appliedNodeGraph_->setVisible(false);
  }
  graph_->setVisible(true);
  sampleMarkersEnabled_ = false;
  applySampleMarkers();
  hasData_ = graph_->dataCount() > 0;
  if (draftLegend_ != nullptr) {
    draftLegend_->setVisible(false);
  }
  updateEmptyHint();
  plot_->replot();
}

void CamberStagingPlotView::clearAppliedComparison() {
  if (!appliedComparisonActive_) {
    return;
  }
  appliedComparisonActive_ = false;
  comparisonGraph_->setVisible(false);
  appliedNodeGraph_->setVisible(false);
  endpointNodeGraph_->setVisible(false);
  editedGraph_->setVisible(false);
  graph_->setVisible(true);
  hasData_ = graph_->dataCount() > 0;
  if (draftLegend_ != nullptr) {
    draftLegend_->setVisible(false);
  }
  updateEmptyHint();
  plot_->replot();
}

void CamberStagingPlotView::setDraftEditingEnabled(bool enabled) {
  draftEditingEnabled_ = enabled;
  if (enabled) {
    plot_->setFocusPolicy(Qt::StrongFocus);
    plot_->setFocus(Qt::OtherFocusReason);
    plot_->setCursor(Qt::CrossCursor);
  } else {
    if (draggingNode_) {
      finishDraftDrag(true);
    }
    interaction_->setPanEnabled(true);
    plot_->setCursor(Qt::ArrowCursor);
  }
}

void CamberStagingPlotView::cancelDraftDrag() {
  if (!draggingNode_) {
    return;
  }
  finishDraftDrag(true);
}

void CamberStagingPlotView::setDraftAddCallback(
    DraftAddCallback callback) {
  draftAddCallback_ = std::move(callback);
}

void CamberStagingPlotView::setDraftDeleteCallback(
    DraftDeleteCallback callback) {
  draftDeleteCallback_ = std::move(callback);
}

void CamberStagingPlotView::setDraftDragStartCallback(
    DraftDragStartCallback callback) {
  draftDragStartCallback_ = std::move(callback);
}

void CamberStagingPlotView::setDraftDragMoveCallback(
    DraftDragMoveCallback callback) {
  draftDragMoveCallback_ = std::move(callback);
}

void CamberStagingPlotView::setDraftDragEndCallback(
    DraftDragEndCallback callback) {
  draftDragEndCallback_ = std::move(callback);
}

void CamberStagingPlotView::setDraftDragCancelCallback(
    DraftDragCancelCallback callback) {
  draftDragCancelCallback_ = std::move(callback);
}

void CamberStagingPlotView::setDraftEscapeCallback(
    DraftEscapeCallback callback) {
  draftEscapeCallback_ = std::move(callback);
}

void CamberStagingPlotView::applyDraftGraphs() {
  if (baselineGraph_ == nullptr) {
    return;
  }
  const auto setCurve = [](QCPGraph* graph,
                           const std::vector<AddedCamberPoint>& points,
                           bool visible) {
    QVector<double> x;
    QVector<double> y;
    x.reserve(static_cast<int>(points.size()));
    y.reserve(static_cast<int>(points.size()));
    for (const AddedCamberPoint& point : points) {
      x.push_back(point.x);
      y.push_back(point.y);
    }
    graph->setData(x, y, true);
    graph->setVisible(visible && !x.isEmpty());
  };
  setCurve(baselineGraph_, draftBaseline_, true);
  setCurve(editedGraph_, draftEdited_, true);
  comparisonGraph_->data()->clear();
  comparisonGraph_->setVisible(false);
  graph_->setVisible(false);

  QVector<double> nodeX;
  QVector<double> nodeY;
  QVector<double> lockedX;
  QVector<double> lockedY;
  QVector<double> endpointX;
  QVector<double> endpointY;
  for (std::size_t index = 0; index < draftControl_.size(); ++index) {
    const bool locked =
        index < draftLocked_.size() && draftLocked_[index];
    const bool endpoint =
        index < draftEndpoint_.size() && draftEndpoint_[index];
    if (endpoint) {
      endpointX.push_back(draftControl_[index].x);
      endpointY.push_back(draftControl_[index].y);
    } else if (locked) {
      lockedX.push_back(draftControl_[index].x);
      lockedY.push_back(draftControl_[index].y);
    } else {
      nodeX.push_back(draftControl_[index].x);
      nodeY.push_back(draftControl_[index].y);
    }
  }
  nodeGraph_->setData(nodeX, nodeY, true);
  nodeGraph_->setVisible(!nodeX.isEmpty());
  lockedNodeGraph_->setData(lockedX, lockedY, true);
  lockedNodeGraph_->setVisible(!lockedX.isEmpty());
  endpointNodeGraph_->setData(endpointX, endpointY, true);
  endpointNodeGraph_->setVisible(!endpointX.isEmpty());

  if (activeNode_.has_value() &&
      *activeNode_ < draftControl_.size()) {
    QVector<double> x;
    QVector<double> y;
    x.push_back(draftControl_[*activeNode_].x);
    y.push_back(draftControl_[*activeNode_].y);
    activeNodeGraph_->setData(x, y, true);
    activeNodeGraph_->setVisible(true);
  } else {
    activeNodeGraph_->data()->clear();
    activeNodeGraph_->setVisible(false);
  }
  appliedNodeGraph_->data()->clear();
  appliedNodeGraph_->setVisible(false);
  hasData_ = !draftEdited_.empty();
}

void CamberStagingPlotView::updateDraftLegend() {
  if (draftLegend_ == nullptr) {
    return;
  }
  if (draftActive_) {
    const QString baselineEdited = QStringLiteral(
        "<span style='color:#808080'>\u2014 \u2014</span> Baseline"
        "&nbsp;&nbsp;&nbsp;"
        "<span style='color:#d55e00'>\u2014</span> Edited");
    if (!draftNotice_.isEmpty()) {
      draftLegend_->setText(
          draftNotice_.toHtmlEscaped() + QStringLiteral("<br/>") +
          baselineEdited);
    } else if (kind_ == Kind::addedLoading) {
      draftLegend_->setText(
          baselineEdited +
          QStringLiteral(
              "&nbsp;&nbsp;&nbsp;"
              "<span style='color:#1f5f99'>\u25cf</span> Node"
              "&nbsp;&nbsp;&nbsp;"
              "<span style='color:#20794e'>\u25a0</span> LE/TE"
              "&nbsp;&nbsp;&nbsp;"
              "<span style='color:#b26a00'>\u25c6</span> Slope break"));
    } else {
      draftLegend_->setText(
          baselineEdited +
          QStringLiteral(
              "&nbsp;&nbsp;&nbsp;"
              "<span style='color:#1f5f99'>\u25cf</span> Node"
              "&nbsp;&nbsp;&nbsp;"
              "<span style='color:#b26a00'>\u25c6</span> Slope break"));
    }
    draftLegend_->setVisible(true);
    return;
  }
  if (appliedComparisonActive_) {
    draftLegend_->setText(
        QStringLiteral(
            "<span style='color:#808080'>\u2014 \u2014</span> Previous "
            "baseline&nbsp;&nbsp;&nbsp;"
            "<span style='color:#d55e00'>\u2014</span> Applied"
            "&nbsp;&nbsp;&nbsp;"
            "<span style='color:#1f5f99'>\u25cb</span> Control points"));
    draftLegend_->setVisible(true);
    return;
  }
  draftLegend_->setVisible(false);
}

std::vector<QCPGraph*> CamberStagingPlotView::visibleCurveGraphs() const {
  std::vector<QCPGraph*> result;
  if (draftActive_) {
    if (baselineGraph_ != nullptr) {
      result.push_back(baselineGraph_);
    }
    if (editedGraph_ != nullptr) {
      result.push_back(editedGraph_);
    }
  } else if (appliedComparisonActive_) {
    if (editedGraph_ != nullptr) {
      result.push_back(editedGraph_);
    }
    if (comparisonGraph_ != nullptr) {
      result.push_back(comparisonGraph_);
    }
  } else {
    result.push_back(graph_);
  }
  return result;
}

void CamberStagingPlotView::setSampleMarkersEnabled(bool enabled) {
  sampleMarkersEnabled_ = enabled;
  applySampleMarkers();
}

void CamberStagingPlotView::applySampleMarkers() {
  const auto apply = [this](QCPGraph* graph) {
    if (graph == nullptr) {
      return;
    }
    graph->setScatterStyle(
        sampleMarkersEnabled_
            ? QCPScatterStyle(QCPScatterStyle::ssCircle,
                              QPen(graph->pen().color(), 1.0),
                              Qt::NoBrush, kCamberMarkerSize)
            : QCPScatterStyle::ssNone);
  };
  apply(graph_);
  apply(baselineGraph_);
  apply(editedGraph_);
  apply(comparisonGraph_);
  plot_->replot();
}

void CamberStagingPlotView::clear() {
  graph_->data()->clear();
  if (baselineGraph_ != nullptr) {
    baselineGraph_->data()->clear();
    editedGraph_->data()->clear();
    comparisonGraph_->data()->clear();
    nodeGraph_->data()->clear();
    lockedNodeGraph_->data()->clear();
    endpointNodeGraph_->data()->clear();
    activeNodeGraph_->data()->clear();
    appliedNodeGraph_->data()->clear();
    baselineGraph_->setVisible(false);
    editedGraph_->setVisible(false);
    comparisonGraph_->setVisible(false);
    nodeGraph_->setVisible(false);
    lockedNodeGraph_->setVisible(false);
    endpointNodeGraph_->setVisible(false);
    activeNodeGraph_->setVisible(false);
    appliedNodeGraph_->setVisible(false);
  }
  graph_->setVisible(true);
  hasData_ = false;
  hasSummary_ = false;
  draftActive_ = false;
  appliedComparisonActive_ = false;
  draftEditingEnabled_ = false;
  draggingNode_ = false;
  activeNode_.reset();
  draftBaseline_.clear();
  draftEdited_.clear();
  draftControl_.clear();
  draftLocked_.clear();
  draftEndpoint_.clear();
  draftNotice_.clear();
  if (summaryLabel_ != nullptr) {
    summaryLabel_->clear();
    summaryLabel_->setVisible(false);
  }
  if (draftLegend_ != nullptr) {
    draftLegend_->setVisible(false);
  }
  interaction_->setPanEnabled(true);
  plot_->setCursor(Qt::CrossCursor);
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
  if (draftActive_) {
    bounds.include(baselineGraph_);
    bounds.include(editedGraph_);
    bounds.include(nodeGraph_);
    bounds.include(lockedNodeGraph_);
    bounds.include(endpointNodeGraph_);
    bounds.include(activeNodeGraph_);
  } else if (appliedComparisonActive_) {
    bounds.include(editedGraph_);
    bounds.include(comparisonGraph_);
    bounds.include(appliedNodeGraph_);
  } else {
    bounds.include(graph_);
  }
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
  bool valid = false;
  const auto include = [&valid, &lower, &upper](QCPGraph* graph) {
    if (graph == nullptr || !graph->visible()) {
      return;
    }
    const auto data = graph->data();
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
  };
  if (draftActive_) {
    include(baselineGraph_);
    include(editedGraph_);
  } else if (appliedComparisonActive_) {
    include(editedGraph_);
    include(comparisonGraph_);
  } else {
    include(graph_);
  }
  return valid;
}

std::size_t CamberStagingPlotView::pointCount() const noexcept {
  if (draftActive_ || appliedComparisonActive_) {
    return draftEdited_.size();
  }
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

bool CamberStagingPlotView::nearestNode(const QPoint& position,
                                        std::size_t& index,
                                        bool includeLocked) const {
  if (!draftActive_) {
    return false;
  }
  double best = static_cast<double>(
      InteractivePlotController::selectionRadiusPixels());
  bool found = false;
  for (std::size_t candidate = 0; candidate < draftControl_.size();
       ++candidate) {
    const bool endpoint =
        candidate < draftEndpoint_.size() && draftEndpoint_[candidate];
    if (!includeLocked &&
        ((candidate < draftLocked_.size() && draftLocked_[candidate]) ||
         endpoint)) {
      continue;
    }
    const QPointF pixel(plot_->xAxis->coordToPixel(
                            draftControl_[candidate].x),
                        plot_->yAxis->coordToPixel(
                            draftControl_[candidate].y));
    const double distance =
        std::hypot(pixel.x() - position.x(), pixel.y() - position.y());
    if (distance <= best) {
      best = distance;
      index = candidate;
      found = true;
    }
  }
  return found;
}

bool CamberStagingPlotView::nearestCurveHit(
    const QPoint& position) const {
  return graphDistancePixels(editedGraph_, position) <=
         static_cast<double>(
             InteractivePlotController::selectionRadiusPixels());
}

double CamberStagingPlotView::graphDistancePixels(
    QCPGraph* graph, const QPoint& position) const {
  if (graph == nullptr) {
    return std::numeric_limits<double>::infinity();
  }
  const auto data = graph->data();
  if (data->isEmpty()) {
    return std::numeric_limits<double>::infinity();
  }
  const QPointF point(position);
  const auto pixelOf = [this](double x, double y) {
    return QPointF(plot_->xAxis->coordToPixel(x),
                   plot_->yAxis->coordToPixel(y));
  };
  auto iterator = data->constBegin();
  QPointF previous = pixelOf(iterator->key, iterator->value);
  if (data->size() == 1) {
    return std::hypot(previous.x() - point.x(),
                      previous.y() - point.y());
  }
  double best = std::numeric_limits<double>::infinity();
  for (++iterator; iterator != data->constEnd(); ++iterator) {
    const QPointF current = pixelOf(iterator->key, iterator->value);
    const QPointF segment = current - previous;
    const double lengthSquared = segment.x() * segment.x() +
                                 segment.y() * segment.y();
    double fraction = 0.0;
    if (lengthSquared > 0.0) {
      fraction = ((point.x() - previous.x()) * segment.x() +
                  (point.y() - previous.y()) * segment.y()) /
                 lengthSquared;
      fraction = std::min(1.0, std::max(0.0, fraction));
    }
    const QPointF projection = previous + fraction * segment;
    best = std::min(best,
                    std::hypot(point.x() - projection.x(),
                               point.y() - projection.y()));
    previous = current;
  }
  return best;
}

double CamberStagingPlotView::curveYAt(double x) const {
  if (draftEdited_.empty() || !std::isfinite(x)) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  if (x <= draftEdited_.front().x) {
    return draftEdited_.front().y;
  }
  if (x >= draftEdited_.back().x) {
    return draftEdited_.back().y;
  }
  const auto upper = std::lower_bound(
      draftEdited_.begin(), draftEdited_.end(), x,
      [](const AddedCamberPoint& point, double value) {
        return point.x < value;
      });
  const AddedCamberPoint& high = *upper;
  const AddedCamberPoint& low = *(upper - 1);
  const double span = high.x - low.x;
  if (!(span > 0.0)) {
    return high.y;
  }
  return low.y + (x - low.x) / span * (high.y - low.y);
}

void CamberStagingPlotView::finishDraftDrag(bool cancelled) {
  if (!draggingNode_) {
    return;
  }
  draggingNode_ = false;
  interaction_->setPanEnabled(true);
  plot_->setCursor(Qt::CrossCursor);
  if (cancelled) {
    if (draftDragCancelCallback_) {
      draftDragCancelCallback_();
    }
  } else if (draftDragEndCallback_) {
    draftDragEndCallback_();
  }
}

bool CamberStagingPlotView::eventFilter(QObject* watched, QEvent* event) {
  if (watched != plot_ || !draftEditingEnabled_) {
    return QWidget::eventFilter(watched, event);
  }

  switch (event->type()) {
    case QEvent::MouseButtonPress: {
      auto* mouse = static_cast<QMouseEvent*>(event);
      if (mouse->button() != Qt::LeftButton) {
        return false;
      }
      const QPoint position = mouse->position().toPoint();
      if (draggingNode_) {
        return true;
      }
      if (!draftActive_ || !insideAxes(plot_, position)) {
        return false;
      }
      plot_->setFocus(Qt::MouseFocusReason);
      const Qt::KeyboardModifiers modifiers = mouse->modifiers();
      if ((modifiers & Qt::ControlModifier) != 0) {
        if (nearestCurveHit(position)) {
          const double x = std::min(
              1.0, std::max(0.0, plot_->xAxis->pixelToCoord(
                                     position.x())));
          const double y = curveYAt(x);
          if (std::isfinite(y) && draftAddCallback_) {
            (void)draftAddCallback_(x, y);
          }
        }
        return true;
      }
      if ((modifiers & Qt::AltModifier) != 0) {
        std::size_t index = 0;
        if (nearestNode(position, index, false) &&
            draftDeleteCallback_) {
          (void)draftDeleteCallback_(index);
        }
        return true;
      }
      std::size_t index = 0;
      if (nearestNode(position, index, true) &&
          draftDragStartCallback_ &&
          draftDragStartCallback_(index)) {
        draggingNode_ = true;
        dragIndex_ = index;
        interaction_->setPanEnabled(false);
        const bool locked =
            index < draftLocked_.size() && draftLocked_[index];
        plot_->setCursor(locked ? Qt::SizeVerCursor : Qt::SizeAllCursor);
        return true;
      }
      return false;
    }
    case QEvent::MouseMove: {
      if (!draggingNode_) {
        return false;
      }
      auto* mouse = static_cast<QMouseEvent*>(event);
      const QPoint position = mouse->position().toPoint();
      const double x = plot_->xAxis->pixelToCoord(position.x());
      const double y = plot_->yAxis->pixelToCoord(position.y());
      if (std::isfinite(x) && std::isfinite(y) &&
          draftDragMoveCallback_) {
        (void)draftDragMoveCallback_(dragIndex_, x, y);
      }
      return true;
    }
    case QEvent::MouseButtonRelease: {
      auto* mouse = static_cast<QMouseEvent*>(event);
      if (mouse->button() == Qt::LeftButton && draggingNode_) {
        finishDraftDrag(false);
        return true;
      }
      return false;
    }
    case QEvent::KeyPress: {
      auto* key = static_cast<QKeyEvent*>(event);
      if (key->key() != Qt::Key_Escape) {
        return false;
      }
      if (draggingNode_) {
        finishDraftDrag(true);
        return true;
      }
      if (draftActive_ && draftEscapeCallback_) {
        (void)draftEscapeCallback_();
        return true;
      }
      return false;
    }
    case QEvent::Wheel:
      return draggingNode_;
    default:
      break;
  }
  return false;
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

void CamberStagingPlotView::showSummary(
    const std::optional<AddedLoadingSummary>& summary) {
  if (summaryLabel_ == nullptr) {
    hasSummary_ = false;
    return;
  }
  if (!summary.has_value()) {
    summaryLabel_->clear();
    summaryLabel_->setVisible(false);
    hasSummary_ = false;
    return;
  }
  summaryLabel_->setText(
      QStringLiteral("\u0394CL = %1   \u0394CM = %2")
          .arg(valueText(summary->deltaLiftCoefficient),
               valueText(summary->deltaMomentCoefficient)));
  summaryLabel_->setVisible(true);
  hasSummary_ = true;
}

void CamberStagingPlotView::updateSummary(
    const CamberStagingReport& report) {
  if (kind_ != Kind::addedLoading) {
    hasSummary_ = false;
    return;
  }
  if (report.kind == CamberStagingKind::addedLoading &&
      report.loadingSummary.has_value()) {
    showSummary(report.loadingSummary);
  } else {
    showSummary(std::nullopt);
  }
}

}  // namespace xfoil::gui

// End: src/gui/plots/CamberStagingPlotView.cpp
