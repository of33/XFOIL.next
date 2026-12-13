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

// File: src/gui/XFoilAnalysisWidget.cpp
// G3 widget controller. The widget owns one QThread and one worker-owned
// Session. Programmatic setters are short synchronous worker calls outside
// a job; analysis is queued and all results return as owning values. No
// file system or application ownership is introduced.

#include "xfoil/gui/XFoilAnalysisWidget.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <QAction>
#include <QBuffer>
#include <QButtonGroup>
#include <QByteArray>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFontMetrics>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QGroupBox>
#include <QInputDialog>
#include <QLabel>
#include <QImage>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMetaObject>
#include <QMouseEvent>
#include <QMarginsF>
#include <QPageSize>
#include <QPdfWriter>
#include <QPalette>
#include <QProgressBar>
#include <QProxyStyle>
#include <QVBoxLayout>
#include <QPushButton>
#include <QPainter>
#include <QStackedWidget>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QStyleOptionGroupBox>
#include <QStyleOptionViewItem>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSpinBox>
#include <QString>
#include <QTabBar>
#include <QTabWidget>
#include <QThread>
#include <QTimer>
#include <QSvgGenerator>

#include "model/GuiDefinitionModel.h"
#include "model/GuiPolarManager.h"
#include "model/GuiResultSelectionModel.h"
#include "model/GuiResultSummary.h"
#include "plots/ComparisonStyle.h"
#include "plots/GeometryPlotView.h"
#include "plots/GuiPointPresentation.h"
#include "plots/ResultPlotView.h"
#include "plots/ScalarPlotView.h"
#include "3rdparty/qcustomplot-2.1.1/qcustomplot.h"
#include "ui_XFoilAnalysisWidget.h"
#include "worker/GuiAnalysisWorker.h"
#include "worker/GuiJobTracker.h"
#include "xfoil/Diagnostic.h"
#include "xfoil/Limits.h"

namespace xfoil::gui {
namespace {

void ensureGuiMetaTypes() {
  static const int state =
      qRegisterMetaType<XFoilGuiState>("XFoilGuiState");
  static const int progress =
      qRegisterMetaType<xfoil::ProgressEvent>("xfoil::ProgressEvent");
  static const int point = qRegisterMetaType<xfoil::OperatingPointData>(
      "xfoil::OperatingPointData");
  static const int sequence =
      qRegisterMetaType<xfoil::DetailedSequenceResult>(
          "xfoil::DetailedSequenceResult");
  static const int error = qRegisterMetaType<xfoil::Error>("xfoil::Error");
  static const int finish = qRegisterMetaType<GuiAnalysisFinish>(
      "xfoil::gui::GuiAnalysisFinish");
  (void)state;
  (void)progress;
  (void)point;
  (void)sequence;
  (void)error;
  (void)finish;
}

Error busyError() {
  return Error::make(ErrorCategory::invalidState, "gui.busy",
                     "An analysis is already running or the worker is in use",
                     "worker");
}

Error wrongThreadError() {
  return Error::make(ErrorCategory::invalidState, "gui.wrongThread",
                     "GUI setup calls must run on the widget thread",
                     "worker");
}

Error workerUnavailableError() {
  return Error::make(ErrorCategory::invalidState,
                     "gui.workerUnavailable",
                     "The analysis worker session is not available",
                     "worker");
}

Error geometryCapacityError(std::size_t pointCount) {
  return Error::make(
      ErrorCategory::capacityExceeded, "analysis.geometryCapacityExceeded",
      "The geometry has " + std::to_string(pointCount) +
          " points; Analysis supports at most " +
          std::to_string(limits::abcopyPanelLimit) +
          " input points.",
      "geometry");
}

Result<void> validateGeometryCapacity(
    const geometry::AirfoilGeometry& geometry) {
  if (geometry.pointCount() > limits::abcopyPanelLimit) {
    return Result<void>::fail(geometryCapacityError(geometry.pointCount()));
  }
  return Result<void>::ok();
}

Result<void> validateSetupGeometryCapacity(
    const AnalysisWorkflowSetup& setup) {
  if (const auto* memory = std::get_if<MemoryGeometrySetup>(&setup.geometry)) {
    return validateGeometryCapacity(memory->geometry);
  }
  return Result<void>::ok();
}

QString phaseName(ProgressPhase phase) {
  switch (phase) {
    case ProgressPhase::geometry:
      return QStringLiteral("geometry");
    case ProgressPhase::paneling:
      return QStringLiteral("paneling");
    case ProgressPhase::initialization:
      return QStringLiteral("initialization");
    case ProgressPhase::inviscidSolve:
      return QStringLiteral("inviscid solve");
    case ProgressPhase::viscousIteration:
      return QStringLiteral("viscous iteration");
    case ProgressPhase::sequence:
      return QStringLiteral("alpha sequence");
    case ProgressPhase::none:
      break;
  }
  return QStringLiteral("analysis");
}

QString formatProgress(const ProgressEvent& event) {
  QString text = QStringLiteral("Running: %1").arg(phaseName(event.phase));
  if (event.sequenceIndex.has_value()) {
    text += QStringLiteral(", point %1")
                .arg(static_cast<qulonglong>(*event.sequenceIndex + 1));
  }
  if (event.iteration.has_value()) {
    text += QStringLiteral(", iteration %1")
                .arg(static_cast<qulonglong>(*event.iteration + 1));
  }
  if (event.total.has_value() && *event.total > 0) {
    text += QStringLiteral(" (%1/%2)")
                .arg(static_cast<qulonglong>(event.completed))
                .arg(static_cast<qulonglong>(*event.total));
  } else if (event.completed > 0) {
    text += QStringLiteral(" (%1)")
                .arg(static_cast<qulonglong>(event.completed));
  }
  return text;
}

QString formatIteration(const ProgressEvent& event) {
  if (event.iteration.has_value()) {
    const auto current = static_cast<qulonglong>(*event.iteration + 1);
    if (event.total.has_value() && *event.total > 0) {
      return QStringLiteral("Iteration %1 / %2")
          .arg(current)
          .arg(static_cast<qulonglong>(*event.total));
    }
    return QStringLiteral("Iteration %1").arg(current);
  }
  if (event.phase == ProgressPhase::sequence &&
      event.sequenceIndex.has_value()) {
    if (event.total.has_value() && *event.total > 0) {
      return QStringLiteral("Point %1 / %2")
          .arg(static_cast<qulonglong>(*event.sequenceIndex + 1))
          .arg(static_cast<qulonglong>(*event.total));
    }
    return QStringLiteral("Point %1")
        .arg(static_cast<qulonglong>(*event.sequenceIndex + 1));
  }
  return {};
}

QString formatCurrentPoint(const ProgressEvent& event,
                           const GuiAnalysisRequest& request) {
  const std::size_t sequenceIndex = event.sequenceIndex.value_or(0);
  if (const auto* alpha = std::get_if<AlphaTarget>(&request)) {
    return QStringLiteral("α = %1°")
        .arg(alpha->alpha.value, 0, 'f', 3);
  }
  if (const auto* lift = std::get_if<LiftTarget>(&request)) {
    return QStringLiteral("CL = %1").arg(lift->cl, 0, 'f', 6);
  }
  if (const auto* sequence = std::get_if<AlphaSequence>(&request)) {
    const double alpha =
        sequence->start.value +
        sequence->step.value * static_cast<double>(sequenceIndex);
    return QStringLiteral("α = %1°").arg(alpha, 0, 'f', 3);
  }
  if (const auto* sequence = std::get_if<LiftSequence>(&request)) {
    const double cl =
        sequence->start + sequence->step * static_cast<double>(sequenceIndex);
    return QStringLiteral("CL = %1").arg(cl, 0, 'f', 6);
  }
  return {};
}

QString severityName(DiagnosticSeverity severity) {
  switch (severity) {
    case DiagnosticSeverity::info:
      return QStringLiteral("info");
    case DiagnosticSeverity::warning:
      return QStringLiteral("warning");
    case DiagnosticSeverity::error:
      return QStringLiteral("error");
  }
  return QStringLiteral("info");
}

QString formatDiagnostic(const Diagnostic& diagnostic) {
  QString text = QStringLiteral("[%1]").arg(severityName(diagnostic.severity));
  if (!diagnostic.code.empty()) {
    text += QStringLiteral(" %1")
                .arg(QString::fromStdString(diagnostic.code));
  }
  if (!diagnostic.message.empty()) {
    text += QStringLiteral(": %1")
                .arg(QString::fromStdString(diagnostic.message));
  }
  if (diagnostic.iteration.has_value()) {
    text += QStringLiteral(" (iteration %1)")
                .arg(static_cast<qulonglong>(*diagnostic.iteration + 1));
  }
  return text;
}

QString formatError(const Error& error) {
  const QString code = QString::fromStdString(error.code);
  const QString message = QString::fromStdString(error.message);
  if (code.isEmpty()) {
    return message;
  }
  return QStringLiteral("%1: %2").arg(code, message);
}

PanelingOptions panelingFromControls(const Ui::XFoilAnalysisWidget& ui) {
  PanelingOptions options;
  options.panelCount =
      static_cast<std::size_t>(ui.panelCountSpin->value());
  options.bunchingParameter = ui.bunchingSpin->value();
  options.teToLeDensityRatio = ui.teToLeSpin->value();
  options.refinementDensityRatio = ui.refinementSpin->value();
  options.upperRefinementStart = ui.upperRefinementStartSpin->value();
  options.upperRefinementEnd = ui.upperRefinementEndSpin->value();
  options.lowerRefinementStart = ui.lowerRefinementStartSpin->value();
  options.lowerRefinementEnd = ui.lowerRefinementEndSpin->value();
  return options;
}

AnalysisConfig configurationFromControls(const Ui::XFoilAnalysisWidget& ui) {
  AnalysisConfig configuration;
  configuration.reynoldsNumber = ui.reynoldsSpin->value();
  configuration.machNumber = ui.machSpin->value();
  configuration.viscous = ui.viscousCheck->isChecked();
  configuration.maximumIterations = ui.iterationsSpin->value();
  configuration.transition.nCritical = ui.ncritSpin->value();
  configuration.transition.topTripX = ui.xtrUpperSpin->value();
  configuration.transition.bottomTripX = ui.xtrLowerSpin->value();
  configuration.reynoldsDependency = static_cast<ReynoldsDependency>(
      ui.reynoldsDependencyCombo->currentData().toInt());
  configuration.machDependency = static_cast<MachDependency>(
      ui.machDependencyCombo->currentData().toInt());
  configuration.autoInitializeBoundaryLayer =
      ui.autoInitializeBoundaryLayerCheck->isChecked();
  configuration.viscousAcceleration = ui.viscousAccelerationSpin->value();
  return configuration;
}

AlphaSequence sequenceFromControls(const Ui::XFoilAnalysisWidget& ui) {
  return AlphaSequence{Degrees{ui.sequenceStartSpin->value()},
                       Degrees{ui.sequenceEndSpin->value()},
                       Degrees{ui.sequenceStepSpin->value()}};
}

LiftSequence clSequenceFromControls(const Ui::XFoilAnalysisWidget& ui) {
  return LiftSequence{ui.clSequenceStartSpin->value(),
                      ui.clSequenceEndSpin->value(),
                      ui.clSequenceStepSpin->value()};
}

AnalysisTarget targetFromControls(const Ui::XFoilAnalysisWidget& ui,
                                  AnalysisMode mode) {
  if (mode == AnalysisMode::clPoint) {
    return LiftTarget{ui.clTargetSpin->value()};
  }
  return AlphaTarget{Degrees{ui.alphaTargetSpin->value()}};
}

void setComboData(QComboBox* combo, int data) {
  const QSignalBlocker blocker(combo);
  const int index = combo->findData(data);
  combo->setCurrentIndex(index);
}

void setDoubleValue(QDoubleSpinBox* spin, double value) {
  const QSignalBlocker blocker(spin);
  spin->setValue(value);
}

void setIntegerValue(QSpinBox* spin, int value) {
  const QSignalBlocker blocker(spin);
  spin->setValue(value);
}

void setCheckState(QCheckBox* check, bool checked) {
  const QSignalBlocker blocker(check);
  check->setChecked(checked);
}

int targetTabIndex(AnalysisMode mode) {
  switch (mode) {
    case AnalysisMode::alphaPoint:
      return 0;
    case AnalysisMode::alphaSequence:
      return 1;
    case AnalysisMode::clPoint:
      return 2;
    case AnalysisMode::clSequence:
      return 3;
  }
  return 0;
}

AnalysisMode targetModeForTab(int index) {
  switch (index) {
    case 1:
      return AnalysisMode::alphaSequence;
    case 2:
      return AnalysisMode::clPoint;
    case 3:
      return AnalysisMode::clSequence;
    case 0:
    default:
      return AnalysisMode::alphaPoint;
  }
}


class ComparisonPolarDelegate : public QStyledItemDelegate {
 public:
  explicit ComparisonPolarDelegate(QObject* parent = nullptr)
      : QStyledItemDelegate(parent) {}

  void paint(QPainter* painter, const QStyleOptionViewItem& option,
             const QModelIndex& index) const override {
    QStyleOptionViewItem textOption(option);
    textOption.rect.setRight(std::max(textOption.rect.left(),
                                      textOption.rect.right() - 74));
    QStyledItemDelegate::paint(painter, textOption, index);

    const QVariant styleValue = index.data(kComparisonStyleIndexRole);
    if (!styleValue.isValid()) {
      return;
    }
    const int styleIndex = styleValue.toInt();
    if (styleIndex < 0) {
      return;
    }
    QPen pen(comparisonColor(static_cast<std::size_t>(styleIndex)), 2.0);
    pen.setStyle(
        comparisonPenStyle(static_cast<std::size_t>(styleIndex)));
    pen.setCapStyle(Qt::FlatCap);
    const int right = option.rect.right() - 8;
    const int left = std::max(option.rect.left() + 4, right - 56);
    const int y = option.rect.center().y();
    painter->save();
    painter->setPen(pen);
    painter->drawLine(QPoint(left, y), QPoint(right, y));
    painter->restore();
  }
};

class BoldGeometryTitleStyle : public QProxyStyle {
 public:
  BoldGeometryTitleStyle() {
    setObjectName(QStringLiteral("boldGeometryTitleStyle"));
  }

  void drawComplexControl(ComplexControl control,
                          const QStyleOptionComplex* option,
                          QPainter* painter,
                          const QWidget* widget = nullptr) const override {
    const auto* group =
        qstyleoption_cast<const QStyleOptionGroupBox*>(option);
    if (!isGeometryGroup(control, widget) || group == nullptr) {
      QProxyStyle::drawComplexControl(control, option, painter, widget);
      return;
    }

    QStyleOptionGroupBox frameOption = *group;
    frameOption.subControls &= ~QStyle::SC_GroupBoxLabel;
    QProxyStyle::drawComplexControl(control, &frameOption, painter, widget);

    if (group->subControls & QStyle::SC_GroupBoxLabel) {
      drawGeometryTitle(painter, widget, group);
    }
  }

  QRect subControlRect(ComplexControl control,
                       const QStyleOptionComplex* option,
                       SubControl subControl,
                       const QWidget* widget = nullptr) const override {
    const auto* group =
        qstyleoption_cast<const QStyleOptionGroupBox*>(option);
    QRect rect =
        QProxyStyle::subControlRect(control, option, subControl, widget);
    if (!isGeometryGroup(control, widget) || group == nullptr ||
        subControl != QStyle::SC_GroupBoxLabel) {
      return rect;
    }

    const QFont regularFont = widget->font();
    QFont boldFont = regularFont;
    boldFont.setBold(true);

    const auto [prefix, name] = splitGeometryTitle(group->text);
    const int totalWidth =
        QFontMetrics(regularFont).horizontalAdvance(prefix) +
        QFontMetrics(boldFont).horizontalAdvance(name);
    const int extraWidth = totalWidth - rect.width();
    if (extraWidth <= 0) {
      return rect;
    }

    const Qt::Alignment horizontal =
        static_cast<Qt::Alignment>(group->textAlignment &
                                   Qt::AlignHorizontal_Mask);
    if (horizontal & Qt::AlignRight) {
      rect.setLeft(rect.left() - extraWidth);
    } else if (horizontal & Qt::AlignHCenter) {
      rect.adjust(-extraWidth / 2, 0, extraWidth - extraWidth / 2, 0);
    } else {
      rect.setWidth(totalWidth);
    }
    return rect;
  }

 private:
  void drawGeometryTitle(QPainter* painter, const QWidget* widget,
                         const QStyleOptionGroupBox* option) const {
    QStyleOptionGroupBox labelOption = *option;
    labelOption.subControls = QStyle::SC_GroupBoxLabel;
    const QRect labelRect =
        QProxyStyle::subControlRect(QStyle::CC_GroupBox, &labelOption,
                                    QStyle::SC_GroupBoxLabel, widget);
    if (!labelRect.isValid()) {
      return;
    }

    const auto [prefix, name] = splitGeometryTitle(option->text);
    if (prefix.isEmpty() && name.isEmpty()) {
      return;
    }

    const QFont regularFont = widget->font();
    QFont boldFont = regularFont;
    boldFont.setBold(true);

    const QFontMetrics regularMetrics(regularFont);
    const QFontMetrics boldMetrics(boldFont);
    const int prefixWidth = regularMetrics.horizontalAdvance(prefix);
    const int nameWidth = boldMetrics.horizontalAdvance(name);
    const int totalWidth = prefixWidth + nameWidth;

    int x = labelRect.left();
    const Qt::Alignment horizontal =
        static_cast<Qt::Alignment>(option->textAlignment &
                                   Qt::AlignHorizontal_Mask);
    if (horizontal & Qt::AlignRight) {
      x = labelRect.right() - totalWidth + 1;
    } else if (horizontal & Qt::AlignHCenter) {
      x = labelRect.center().x() - totalWidth / 2;
    }

    const QPalette::ColorGroup colorGroup =
        (option->state & QStyle::State_Enabled) ? QPalette::Normal
                                                : QPalette::Disabled;
    const QColor color =
        option->palette.color(colorGroup, QPalette::WindowText);

    painter->save();
    painter->setPen(color);
    painter->setFont(regularFont);
    painter->drawText(QRect(x, labelRect.top(), prefixWidth, labelRect.height()),
                      Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                      prefix);

    if (!name.isEmpty()) {
      painter->setFont(boldFont);
      painter->drawText(
          QRect(x + prefixWidth, labelRect.top(), nameWidth,
                labelRect.height()),
          Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, name);
    }
    painter->restore();
  }

  static std::pair<QString, QString> splitGeometryTitle(const QString& title) {
    const QString prefix = QStringLiteral("Airfoil: ");
    if (title.startsWith(prefix)) {
      return {prefix, title.mid(prefix.size())};
    }
    return {title, QString()};
  }

  static bool isGeometryGroup(ComplexControl control,
                              const QWidget* widget) {
    return control == QStyle::CC_GroupBox && widget != nullptr &&
           widget->objectName() == QStringLiteral("geometryGroup");
  }
};

class GeometryTitleActivationFilter : public QObject {
 public:
  explicit GeometryTitleActivationFilter(QObject* parent) : QObject(parent) {}

  std::function<void()> activate;

  bool eventFilter(QObject* watched, QEvent* event) override {
    if (event->type() != QEvent::MouseButtonDblClick) {
      return QObject::eventFilter(watched, event);
    }
    auto* group = qobject_cast<QGroupBox*>(watched);
    auto* mouse = static_cast<QMouseEvent*>(event);
    if (group == nullptr || mouse->button() != Qt::LeftButton ||
        group->title().isEmpty()) {
      return QObject::eventFilter(watched, event);
    }
    QStyleOptionGroupBox option;
    option.initFrom(group);
    option.subControls = QStyle::SC_GroupBoxFrame | QStyle::SC_GroupBoxLabel;
    option.text = group->title();
    option.textAlignment = group->alignment();
    const QRect titleRect = group->style()->subControlRect(
        QStyle::CC_GroupBox, &option, QStyle::SC_GroupBoxLabel, group);
    if (!titleRect.contains(mouse->position().toPoint())) {
      return QObject::eventFilter(watched, event);
    }
    if (activate) {
      activate();
    }
    return true;
  }
};

class GeometryDraftDiscardFilter : public QObject {
 public:
  explicit GeometryDraftDiscardFilter(QObject* parent) : QObject(parent) {}

  std::function<void()> scheduleDiscard;

  bool eventFilter(QObject* watched, QEvent* event) override {
    if (event->type() == QEvent::FocusOut && scheduleDiscard) {
      scheduleDiscard();
    }
    return QObject::eventFilter(watched, event);
  }
};

}  // namespace

class XFoilAnalysisWidget::Impl {
 public:
  explicit Impl(XFoilAnalysisWidget* owner) : owner_(owner) {
    ensureGuiMetaTypes();
    ui.setupUi(owner_);
    connectXAxisSync();
    geometrySourceButtonGroup_ = new QButtonGroup(owner_);
    geometrySourceButtonGroup_->setObjectName(
        QStringLiteral("geometrySourceButtonGroup"));
    geometrySourceButtonGroup_->setExclusive(true);
    geometrySourceButtonGroup_->addButton(ui.geometryImportRadio);
    geometrySourceButtonGroup_->addButton(ui.geometryNacaRadio);
    geometrySourceButtonGroup_->addButton(ui.geometryNacsRadio);
    nameFilter_ = new GeometryTitleActivationFilter(owner_);
    nameFilter_->activate = [this]() { startNameEdit(); };
    ui.geometryGroup->installEventFilter(nameFilter_);
    geometryDraftFilter_ = new GeometryDraftDiscardFilter(owner_);
    geometryDraftFilter_->scheduleDiscard = [this]() {
      scheduleGeometryDraftDiscard();
    };
    ui.nacaDesignationEdit->installEventFilter(geometryDraftFilter_);
    ui.applyGeometryButton->installEventFilter(geometryDraftFilter_);
    ui.analyzeButton->setProperty("analysisState", "disabled");
    ui.polarListView->setItemDelegate(
        new ComparisonPolarDelegate(ui.polarListView));
    ui.polarListView->setTextElideMode(Qt::ElideRight);
    ui.polarListView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    populateChoiceControls();
    initializeControlValues();
    connectControls();
    createActions();
    buildWorkspaceHeader();
    applyDefinitionPalette();
    startWorker();
  }

  ~Impl() {
    if (ui.geometryGroup != nullptr) {
      ui.geometryGroup->setStyle(nullptr);
    }
    delete geometryTitleStyle_;
    geometryTitleStyle_ = nullptr;
    delete geometryDraftFilter_;
    geometryDraftFilter_ = nullptr;
    delete nameFilter_;
    shutdown();
  }

  void applyDefinitionPalette() {
    const auto paint = [](QWidget* widget, const QColor& color,
                          bool paintBase) {
      if (widget == nullptr) {
        return;
      }
      QPalette palette = widget->palette();
      palette.setColor(QPalette::Window, color);
      if (paintBase) {
        palette.setColor(QPalette::Base, color);
      } else {
        palette.setColor(QPalette::Base, QColor(Qt::white));
      }
      widget->setPalette(palette);
      widget->setAutoFillBackground(true);
    };
    const QColor canvas(QStringLiteral("#ececec"));
    const QColor group(QStringLiteral("#fbfbfb"));
    paint(ui.definitionsFrame, canvas, true);
    paint(ui.definitionsRow, canvas, true);
    paint(ui.definitionsScrollArea->viewport(), canvas, true);
    for (QGroupBox* box : {ui.geometryGroup, ui.panelingGroup,
                           ui.operatingGroup, ui.targetGroup}) {
      paint(box, group, false);
    }
  }

  void initialize() {
    configureResultViews();
    QObject::connect(
        ui.resultPlotTabs, &QTabWidget::currentChanged, owner_,
        [this](int) {
          for (ScalarPlotView* view :
               {ui.clAlphaPlot, ui.clCdPlot, ui.cmAlphaPlot, ui.cmClPlot,
                ui.efficiencyClPlot}) {
            view->fitVisibleData();
          }
          Q_EMIT owner_->activePlotChanged();
        });
    updateResultMatrix();
    ui.airfoilPlot->setShowPaneling(viewOptions_.showPaneling);
    ui.airfoilPlot->showPanelNodes(viewOptions_.showPanelNodes);
    if (workerReady_) {
      (void)owner_->setConfiguration(configurationFromControls(ui));
    }
    refreshPointSelection();
    refreshPolarManager();
    ui.resultSplitter->setSizes({448, 448, 384});
    ui.resultSplitter->setStretchFactor(0, 35);
    ui.resultSplitter->setStretchFactor(1, 35);
    ui.resultSplitter->setStretchFactor(2, 30);
    ui.leftPlotSplitter->setSizes({300, 200});
    ui.leftPlotSplitter->setStretchFactor(0, 3);
    ui.leftPlotSplitter->setStretchFactor(1, 2);
    ui.mainSplitter->setSizes({270, 430});
    ui.mainSplitter->setStretchFactor(0, 0);
    ui.mainSplitter->setStretchFactor(1, 1);
    compactDefinitionLayouts();
    ui.definitionsRowLayout->setStretch(0, 100);
    ui.definitionsRowLayout->setStretch(1, 85);
    ui.definitionsRowLayout->setStretch(2, 100);
    ui.definitionsRowLayout->setStretch(3, 100);
    configureGeometryControlWidths();
    adjustDefinitionTabHeights();
    if (geometryTitleStyle_ == nullptr) {
      geometryTitleStyle_ = new BoldGeometryTitleStyle();
    }
    ui.geometryGroup->setStyle(geometryTitleStyle_);
    updateTargetControls();
    equalizeDefinitionGroupHeights();
    refreshUi();
  }

  [[nodiscard]]
  Result<void> setGeometry(const geometry::AirfoilGeometry& geometry) {
    if (const Result<void> validation = validateSetupCall();
        validation.isErr()) {
      return validation;
    }
    if (const Result<void> capacity = validateGeometryCapacity(geometry);
        capacity.isErr()) {
      return capacity;
    }
    geometryImportNotice_ = false;
    invalidateAnalysis();
    const std::optional<Result<void>> invoked =
        invokeWorker([this, &geometry]() {
          return worker_->setGeometry(geometry);
        });
    if (!invoked.has_value()) {
      return failUnavailable(workerUnavailableError());
    }
    const Result<void> result = *invoked;
    if (result.isErr()) {
      model_.fail(result.error());
      refreshUi();
      return result;
    }

    const bool hadPanel = model_.panel().has_value();
    model_.acceptGeometry(geometry);
    updateGeometryControls();
    ui.airfoilPlot->setGeometry(geometry);
    ui.airfoilPlot->clearPanel();
    refreshUi();
    Q_EMIT owner_->geometryChanged();
    if (hadPanel) {
      Q_EMIT owner_->panelingChanged();
    }
    return Result<void>::ok();
  }

  [[nodiscard]]
  Result<void> applyImportedGeometry(
      const geometry::AirfoilGeometry& geometry, bool clockwiseReversed) {
    AnalysisWorkflowSetup setup;
    setup.geometry = MemoryGeometrySetup{geometry};
    setup.paneling = model_.panelingOptions();
    setup.configuration = model_.configuration();
    switch (model_.mode()) {
      case AnalysisMode::alphaPoint:
        setup.request = std::get<AlphaTarget>(model_.target());
        break;
      case AnalysisMode::clPoint:
        setup.request = std::get<LiftTarget>(model_.target());
        break;
      case AnalysisMode::alphaSequence:
        setup.request = model_.sequence();
        break;
      case AnalysisMode::clSequence:
        setup.request = model_.clSequence();
        break;
    }
    const Result<void> applied = applySetup(setup);
    if (applied.isErr()) {
      return applied;
    }
    geometryImportNotice_ = clockwiseReversed;
    refreshUi();
    return Result<void>::ok();
  }

  void cancelAirfoilImportRequest() {
    updateGeometryControls();
    refreshUi();
  }

  [[nodiscard]]
  Result<void> setNaca(std::string_view designation,
                       bool sharpTrailingEdge) {
    if (const Result<void> validation = validateSetupCall();
        validation.isErr()) {
      return validation;
    }
    invalidateAnalysis();
    geometryImportNotice_ = false;
    const std::optional<Result<geometry::AirfoilGeometry>> invoked =
        invokeWorker([this, designation, sharpTrailingEdge]() {
          return worker_->setNaca(designation, sharpTrailingEdge);
        });
    if (!invoked.has_value()) {
      return failUnavailable(workerUnavailableError());
    }
    const Result<geometry::AirfoilGeometry> result = *invoked;
    if (result.isErr()) {
      model_.fail(result.error());
      refreshUi();
      return Result<void>::fail(result.error());
    }

    geometry::AirfoilGeometry geometry = result.value();
    const bool hadPanel = model_.panel().has_value();
    model_.acceptNaca(geometry, std::string(designation),
                      sharpTrailingEdge);
    updateGeometryControls();
    ui.airfoilPlot->setGeometry(geometry);
    ui.airfoilPlot->clearPanel();
    refreshUi();
    Q_EMIT owner_->geometryChanged();
    if (hadPanel) {
      Q_EMIT owner_->panelingChanged();
    }
    const Result<SurfaceGeometry> panel =
        generatePanel(panelingFromControls(ui));
    if (panel.isErr()) {
      return Result<void>::fail(panel.error());
    }
    return Result<void>::ok();
  }

  void setPanelingOptions(const PanelingOptions& options) {
    if (validateSetupCall().isErr()) {
      return;
    }
    invalidateAnalysis();
    model_.setPanelingOptions(options);
    updatePanelingControls(options);
    ui.airfoilPlot->clearPanel();
    refreshUi();
    Q_EMIT owner_->panelingChanged();
  }

  [[nodiscard]]
  Result<SurfaceGeometry> generatePanel(const PanelingOptions& options) {
    if (const Result<void> validation = validateSetupCall();
        validation.isErr()) {
      return Result<SurfaceGeometry>::fail(validation.error());
    }
    invalidateAnalysis();
    const std::optional<Result<SurfaceGeometry>> invoked =
        invokeWorker([this, &options]() {
          return worker_->generatePanel(options);
        });
    if (!invoked.has_value()) {
      return failUnavailable<SurfaceGeometry>(workerUnavailableError());
    }
    const Result<SurfaceGeometry> result = *invoked;
    if (result.isErr()) {
      model_.fail(result.error());
      refreshUi();
      return result;
    }

    const SurfaceGeometry panel = result.value();
    model_.acceptPanel(panel, options);
    updatePanelingControls(options);
    ui.airfoilPlot->setPanelGeometry(panel);
    ui.airfoilPlot->showPanelNodes(viewOptions_.showPanelNodes);
    refreshUi();
    Q_EMIT owner_->panelingChanged();
    return Result<SurfaceGeometry>::ok(panel);
  }

  [[nodiscard]]
  Result<void> setConfiguration(const AnalysisConfig& configuration) {
    if (const Result<void> validation = validateSetupCall();
        validation.isErr()) {
      return validation;
    }
    invalidateAnalysis();
    const std::optional<Result<void>> invoked =
        invokeWorker([this, &configuration]() {
          return worker_->setConfiguration(configuration);
        });
    if (!invoked.has_value()) {
      return failUnavailable(workerUnavailableError());
    }
    const Result<void> result = *invoked;
    if (result.isErr()) {
      model_.fail(result.error());
      refreshUi();
      return result;
    }

    model_.acceptConfiguration(configuration);
    updateConfigurationControls(configuration);
    refreshUi();
    Q_EMIT owner_->configurationChanged();
    return Result<void>::ok();
  }

  void setTarget(const AnalysisTarget& target) {
    if (validateSetupCall().isErr()) {
      return;
    }
    const Result<void> result = model_.setTarget(target);
    if (result.isOk()) {
      updateTargetControls();
      resetActiveAnalysisKeepingResults();
    }
    refreshUi();
    Q_EMIT owner_->targetChanged();
  }

  void setSequence(const AlphaSequence& sequence) {
    if (validateSetupCall().isErr()) {
      return;
    }
    const Result<void> result = model_.setSequence(sequence);
    if (result.isOk()) {
      updateTargetControls();
      resetActiveAnalysisKeepingResults();
    }
    refreshUi();
    Q_EMIT owner_->targetChanged();
  }

  void setClSequence(const LiftSequence& sequence) {
    if (validateSetupCall().isErr()) {
      return;
    }
    const Result<void> result = model_.setClSequence(sequence);
    if (result.isOk()) {
      updateTargetControls();
      resetActiveAnalysisKeepingResults();
    }
    refreshUi();
    Q_EMIT owner_->targetChanged();
  }

  [[nodiscard]]
  Result<void> applySetup(const AnalysisWorkflowSetup& setup) {
    if (const Result<void> validation = validateSetupCall();
        validation.isErr()) {
      return validation;
    }
    if (const Result<void> capacity = validateSetupGeometryCapacity(setup);
        capacity.isErr()) {
      return capacity;
    }
    const std::optional<Result<GuiAppliedSetup>> invoked =
        invokeWorker([this, &setup]() {
          return worker_->applySetup(setup);
        });
    if (!invoked.has_value()) {
      return failUnavailable(workerUnavailableError());
    }
    const Result<GuiAppliedSetup> applied = *invoked;
    if (applied.isErr()) {
      setupError_ = applied.error();
      refreshUi();
      Q_EMIT owner_->setupFailed(applied.error());
      return Result<void>::fail(applied.error());
    }

    invalidateAnalysis();
    setupError_.reset();
    geometryImportNotice_ = false;
    model_.reset();
    if (const auto* memory =
            std::get_if<MemoryGeometrySetup>(&setup.geometry)) {
      model_.acceptGeometry(memory->geometry);
    } else if (const auto* naca =
                   std::get_if<NacaGeometrySetup>(&setup.geometry)) {
      model_.acceptNaca(applied.value().geometry, naca->designation, false);
    } else if (const auto* nacs =
                   std::get_if<NacsGeometrySetup>(&setup.geometry)) {
      model_.acceptNaca(applied.value().geometry, nacs->designation, true);
    }
    model_.acceptPanel(applied.value().panel, setup.paneling);
    model_.acceptConfiguration(setup.configuration);
    if (const auto* alpha = std::get_if<AlphaTarget>(&setup.request)) {
      (void)model_.setTarget(*alpha);
    } else if (const auto* lift = std::get_if<LiftTarget>(&setup.request)) {
      (void)model_.setTarget(*lift);
    } else if (const auto* sequence =
                   std::get_if<AlphaSequence>(&setup.request)) {
      (void)model_.setSequence(*sequence);
    } else if (const auto* sequence =
                   std::get_if<LiftSequence>(&setup.request)) {
      (void)model_.setClSequence(*sequence);
    }

    updateGeometryControls();
    updatePanelingControls(setup.paneling);
    updateConfigurationControls(setup.configuration);
    updateTargetControls();
    ui.airfoilPlot->setGeometry(applied.value().geometry);
    ui.airfoilPlot->setPanelGeometry(applied.value().panel);
    ui.airfoilPlot->setShowPaneling(viewOptions_.showPaneling);
    ui.airfoilPlot->showPanelNodes(viewOptions_.showPanelNodes);

    Q_EMIT owner_->geometryChanged();
    Q_EMIT owner_->panelingChanged();
    Q_EMIT owner_->configurationChanged();
    Q_EMIT owner_->targetChanged();
    Q_EMIT owner_->setupApplied();
    refreshUi();
    return Result<void>::ok();
  }

  [[nodiscard]]
  Result<void> resetWorkflow() {
    if (const Result<void> validation = validateSetupCall();
        validation.isErr()) {
      return validation;
    }
    const std::optional<Result<void>> invoked =
        invokeWorker([this]() { return worker_->resetSession(); });
    if (!invoked.has_value()) {
      return failUnavailable(workerUnavailableError());
    }
    if (invoked->isErr()) {
      return *invoked;
    }

    invalidateAnalysis();
    setupError_.reset();
    geometryImportNotice_ = false;
    model_.reset();
    polarManager_.clear();
    polarManagerMessage_.clear();
    refreshPolarManager();
    ui.airfoilPlot->clear();
    updateGeometryControls();
    updatePanelingControls(model_.panelingOptions());
    updateConfigurationControls(model_.configuration());
    updateTargetControls();
    ui.airfoilPlot->setShowPaneling(viewOptions_.showPaneling);
    ui.airfoilPlot->showPanelNodes(viewOptions_.showPanelNodes);

    Q_EMIT owner_->geometryChanged();
    Q_EMIT owner_->panelingChanged();
    Q_EMIT owner_->configurationChanged();
    Q_EMIT owner_->targetChanged();
    refreshUi();
    return Result<void>::ok();
  }

  void setViewOptions(const AnalysisWorkflowViewOptions& options) {
    if (QThread::currentThread() != owner_->thread()) {
      return;
    }
    viewOptions_ = options;
    updatingControls_ = true;
    setCheckState(ui.showPanelingCheckBox, options.showPaneling);
    updatingControls_ = false;
    ui.airfoilPlot->setShowPaneling(options.showPaneling);
    ui.airfoilPlot->showPanelNodes(options.showPanelNodes);
  }

  [[nodiscard]]
  AnalysisWorkflowViewOptions viewOptions() const {
    return viewOptions_;
  }

  [[nodiscard]]
  std::optional<AnalysisWorkflowSetup> currentSetup() const {
    if (!model_.isReady() || !model_.geometry().has_value()) {
      return std::nullopt;
    }
    AnalysisWorkflowSetup setup;
    switch (model_.geometrySource()) {
      case GeometrySource::memory:
        setup.geometry = MemoryGeometrySetup{*model_.geometry()};
        break;
      case GeometrySource::naca:
        setup.geometry = NacaGeometrySetup{model_.designation()};
        break;
      case GeometrySource::nacs:
        setup.geometry = NacsGeometrySetup{model_.designation()};
        break;
      case GeometrySource::none:
        return std::nullopt;
    }
    setup.paneling = model_.panelingOptions();
    setup.configuration = model_.configuration();
    switch (model_.mode()) {
      case AnalysisMode::alphaPoint:
        setup.request = std::get<AlphaTarget>(model_.target());
        break;
      case AnalysisMode::clPoint:
        setup.request = std::get<LiftTarget>(model_.target());
        break;
      case AnalysisMode::alphaSequence:
        setup.request = model_.sequence();
        break;
      case AnalysisMode::clSequence:
        setup.request = model_.clSequence();
        break;
    }
    return setup;
  }

  [[nodiscard]]
  std::optional<PolarData> currentPolar() const {
    PolarData polar;
    const AnalysisConfig& configuration = model_.configuration();
    polar.metadata.name =
        model_.geometry().has_value() &&
                !model_.geometry()->name().empty()
            ? std::string(model_.geometry()->name())
            : (model_.designation().empty()
                   ? std::string("Current")
                   : model_.designation());
    polar.metadata.reynoldsDependency = configuration.reynoldsDependency;
    polar.metadata.machDependency = configuration.machDependency;
    polar.metadata.referenceReynoldsNumber =
        configuration.reynoldsNumber;
    polar.metadata.referenceMachNumber = configuration.machNumber;
    polar.metadata.nCritical = {configuration.transition.nCritical,
                                configuration.transition.nCritical};
    polar.metadata.tripX = {configuration.transition.topTripX,
                            configuration.transition.bottomTripX};
    polar.metadata.elementCount = 1;
    polar.layout.baseColumns = {
        PolarColumn::alpha, PolarColumn::liftCoefficient,
        PolarColumn::dragCoefficient, PolarColumn::dragCoefficientPressure,
        PolarColumn::momentCoefficient};

    if (currentSequence_.has_value()) {
      polar.points.reserve(currentSequence_->points.size());
      for (const DetailedSequencePoint& point : currentSequence_->points) {
        polar.points.push_back(point.polar);
      }
    } else if (currentOperatingPoint_.has_value()) {
      const OperatingPointData& point = *currentOperatingPoint_;
      PolarPoint row;
      row.alpha = point.alpha;
      row.liftCoefficient = point.liftCoefficient;
      row.dragCoefficient = point.dragCoefficient;
      row.momentCoefficient = point.momentCoefficient;
      row.dragCoefficientPressure = point.dragCoefficientPressure;
      row.dragCoefficientFriction = point.dragCoefficientFriction;
      row.convergence = point.convergence;
      row.diagnostics = point.diagnostics;
      polar.points.push_back(std::move(row));
    } else {
      return std::nullopt;
    }

    for (PolarPoint& point : polar.points) {
      if (!point.dragCoefficientPressure.has_value()) {
        point.dragCoefficientPressure = 0.0;
      }
    }
    return polar;
  }

  [[nodiscard]]
  std::vector<ScalarComparisonSeries> comparisonSeriesFor(
      GuiScalarPlotKind kind) const {
    std::vector<ScalarComparisonSeries> result;
    const auto& entries = polarManager_.entries();
    for (const GuiStoredPolar& entry : entries) {
      if (!entry.visible) {
        continue;
      }
      ScalarComparisonSeries series;
      series.name = entry.name;
      series.styleIndex = comparisonStyleIndexForId(entry.id);
      series.points.reserve(entry.polar.points.size());
      for (const PolarPoint& point : entry.polar.points) {
        if (point.convergence != ConvergenceStatus::converged) {
          continue;
        }
        const double alpha = point.alpha.value;
        const double cl = point.liftCoefficient;
        const double cd = point.dragCoefficient;
        const double cm = point.momentCoefficient;
        double x = 0.0;
        double y = 0.0;
        switch (kind) {
          case GuiScalarPlotKind::clAlpha:
            x = alpha;
            y = cl;
            break;
          case GuiScalarPlotKind::clCd:
            x = cd;
            y = cl;
            break;
          case GuiScalarPlotKind::cmAlpha:
            x = alpha;
            y = cm;
            break;
          case GuiScalarPlotKind::cmCl:
            x = cl;
            y = cm;
            break;
          case GuiScalarPlotKind::efficiencyCl:
            if (std::abs(cd) <= 1.0e-30) {
              continue;
            }
            x = cl;
            y = cl / cd;
            break;
        }
        if (std::isfinite(x) && std::isfinite(y)) {
          series.points.emplace_back(x, y);
        }
      }
      if (!series.points.empty()) {
        result.push_back(std::move(series));
      }
    }
    return result;
  }

  void refreshComparisonPlots(bool fitData) {
    for (ScalarPlotView* view :
         {ui.clAlphaPlot, ui.clCdPlot, ui.cmAlphaPlot, ui.cmClPlot,
          ui.efficiencyClPlot}) {
      view->setComparisons(comparisonSeriesFor(view->kind()), fitData);
    }
  }

  void connectXAxisSync() {
    cpPlotCanvas_ =
        ui.cpPlot->findChild<QCustomPlot*>(QStringLiteral("plotCanvas"));
    airfoilPlotCanvas_ = ui.airfoilPlot->findChild<QCustomPlot*>(
        QStringLiteral("geometryPlot"));
    if (cpPlotCanvas_ == nullptr || airfoilPlotCanvas_ == nullptr) {
      return;
    }
    QObject::connect(
        cpPlotCanvas_->xAxis,
        QOverload<const QCPRange&>::of(&QCPAxis::rangeChanged), owner_,
        [this](const QCPRange& range) {
          if (syncingXAxis_) {
            return;
          }
          syncingXAxis_ = true;
          ui.airfoilPlot->setXRange(range.lower, range.upper);
          syncingXAxis_ = false;
        });
    QObject::connect(
        airfoilPlotCanvas_->xAxis,
        QOverload<const QCPRange&>::of(&QCPAxis::rangeChanged), owner_,
        [this](const QCPRange& range) {
          if (syncingXAxis_ || ui.airfoilPlot->isAdjustingAxes()) {
            return;
          }
          syncingXAxis_ = true;
          cpPlotCanvas_->xAxis->setRange(range);
          syncingXAxis_ = false;
          cpPlotCanvas_->replot(QCustomPlot::rpQueuedReplot);
        });
  }

  void refreshPolarManager() {
    updatingPolarList_ = true;
    {
      const QSignalBlocker blocker(ui.polarListView);
      ui.polarListView->clear();
      const auto& entries = polarManager_.entries();
      for (const GuiStoredPolar& entry : entries) {
        auto* item = new QListWidgetItem(
            QString::fromStdString(entry.name), ui.polarListView);
        item->setData(Qt::UserRole,
                      QVariant::fromValue<qulonglong>(entry.id));
        item->setData(kComparisonStyleIndexRole,
                      static_cast<int>(comparisonStyleIndexForId(entry.id)));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable |
                       Qt::ItemIsEditable);
        item->setCheckState(entry.visible ? Qt::Checked : Qt::Unchecked);
      }
      const std::optional<std::uint64_t> selected =
          polarManager_.selectedId();
      if (selected.has_value()) {
        for (int row = 0; row < ui.polarListView->count(); ++row) {
          if (ui.polarListView->item(row)->data(Qt::UserRole)
                  .toULongLong() == *selected) {
            ui.polarListView->setCurrentRow(row);
            break;
          }
        }
      }
    }
    const bool enabled = polarManager_.selected() != nullptr;
    ui.renamePolarButton->setEnabled(enabled);
    ui.removePolarButton->setEnabled(enabled);
    ui.movePolarUpButton->setEnabled(enabled);
    ui.movePolarDownButton->setEnabled(enabled);
    ui.clearPolarsButton->setEnabled(!polarManager_.entries().empty());
    updatingPolarList_ = false;

    QString status = QStringLiteral("%1 / %2 comparisons")
                         .arg(static_cast<qulonglong>(
                             polarManager_.entries().size()))
                         .arg(static_cast<qulonglong>(
                             GuiPolarManager::maxComparisons));
    if (!polarManagerMessage_.isEmpty()) {
      status = polarManagerMessage_;
    }
    ui.polarManagerStatusLabel->setText(status);
    ui.addCurrentPolarButton->setEnabled(
        !tracker_.isRunning() &&
        (currentOperatingPoint_.has_value() ||
         currentSequence_.has_value()));
    polarManagerMessage_.clear();
    refreshComparisonPlots(true);
    refreshReportView();
    Q_EMIT owner_->comparisonPolarsChanged();
  }

  void selectedPolarChanged(QListWidgetItem* current) {
    if (updatingPolarList_ || current == nullptr) {
      return;
    }
    const std::uint64_t id = current->data(Qt::UserRole).toULongLong();
    if (polarManager_.select(id).isErr()) {
      return;
    }
    refreshPolarManager();
  }

  void polarItemChanged(QListWidgetItem* item) {
    if (updatingPolarList_ || item == nullptr ||
        !(item->flags() & Qt::ItemIsUserCheckable)) {
      return;
    }
    const std::uint64_t id = item->data(Qt::UserRole).toULongLong();
    const auto& entries = polarManager_.entries();
    const auto entry = std::find_if(
        entries.begin(), entries.end(),
        [id](const GuiStoredPolar& value) { return value.id == id; });
    if (entry != entries.end()) {
      const std::string name = item->text().trimmed().toStdString();
      if (name != entry->name) {
        const Result<void> renamed = polarManager_.rename(id, name);
        polarManagerMessage_ =
            renamed.isErr()
                ? QString::fromStdString(renamed.error().message)
                : QString();
      }
    }
    (void)polarManager_.setVisible(id, item->checkState() == Qt::Checked);
    refreshPolarManager();
  }

  void editSelectedPolarName() {
    QListWidgetItem* item = ui.polarListView->currentItem();
    if (item != nullptr) {
      ui.polarListView->editItem(item);
    }
  }

  void moveSelectedPolar(bool up) {
    const GuiStoredPolar* selected = polarManager_.selected();
    if (selected == nullptr) {
      return;
    }
    (void)(up ? polarManager_.moveUp(selected->id)
              : polarManager_.moveDown(selected->id));
    refreshPolarManager();
  }

  void removeSelectedPolar() {
    const GuiStoredPolar* selected = polarManager_.selected();
    if (selected == nullptr) {
      return;
    }
    (void)polarManager_.remove(selected->id);
    refreshPolarManager();
  }

  void clearComparisons() {
    polarManager_.clear();
    polarManagerMessage_.clear();
    refreshPolarManager();
  }

  [[nodiscard]]
  Result<std::uint64_t> addComparisonPolar(PolarData polar,
                                           GuiPolarOrigin origin) {
    if (QThread::currentThread() != owner_->thread()) {
      return Result<std::uint64_t>::fail(wrongThreadError());
    }
    Result<std::uint64_t> added =
        polarManager_.add(std::move(polar), origin);
    if (added.isErr()) {
      polarManagerMessage_ = QString::fromStdString(added.error().message);
      refreshPolarManager();
      return added;
    }
    polarManagerMessage_.clear();
    refreshPolarManager();
    return added;
  }

  [[nodiscard]]
  Result<std::uint64_t> addCurrentAsComparison() {
    const std::optional<PolarData> current = currentPolar();
    if (!current.has_value()) {
      return Result<std::uint64_t>::fail(Error::make(
          ErrorCategory::invalidState, "gui.noCurrentPolar",
          "No current analysis result is available", "polar.manager"));
    }
    return addComparisonPolar(*current, GuiPolarOrigin::currentSnapshot);
  }

  [[nodiscard]]
  std::optional<PolarData> selectedComparisonPolar() const {
    const GuiStoredPolar* selected = polarManager_.selected();
    return selected == nullptr ? std::nullopt
                               : std::optional<PolarData>{selected->polar};
  }

  void analyze() {
    if (QThread::currentThread() != owner_->thread() ||
        !workerReady_ || worker_ == nullptr || thread_ == nullptr ||
        !thread_->isRunning() || tracker_.isRunning() ||
        !model_.isReady()) {
      return;
    }

    const Result<GuiRunSpec> spec = model_.makeRunSpec();
    if (spec.isErr()) {
      return;
    }
    const std::optional<GuiJobKey> key = tracker_.begin();
    if (!key.has_value()) {
      return;
    }

    analysisOutcome_ = AnalysisOutcome::running;
    analysisStatusText_ = QStringLiteral("Starting");
    analysisDiagnostics_.clear();
    currentOperatingPoint_.reset();
    currentSequence_.reset();
    currentAnalysisRequest_ = spec.value().target();
    progressFraction_.reset();
    analysisIterationText_.clear();
    analysisCurrentPointText_.clear();
    clearResultData();
    activeToken_ = std::make_shared<CancellationToken>();

    GuiAnalysisJob job{std::move(spec.value()), key->jobId,
                       key->generationId, activeToken_, {}};
    if (!queueJob(std::move(job))) {
      tracker_.finish(key->jobId, key->generationId);
      activeToken_.reset();
      analysisOutcome_ = AnalysisOutcome::error;
      analysisStatusText_ = QStringLiteral("Analysis failed");
      analysisDiagnostics_.push_back(formatError(workerUnavailableError()));
      refreshUi();
      Q_EMIT owner_->analysisFailed(workerUnavailableError());
      return;
    }

    refreshUi();
    Q_EMIT owner_->analysisStarted();
  }

  void cancel() {
    if (QThread::currentThread() != owner_->thread() ||
        !tracker_.isRunning() || !activeToken_) {
      return;
    }
    activeToken_->requestCancellation();
    analysisStatusText_ = QStringLiteral("Cancelling");
    refreshUi();
  }

  [[nodiscard]]
  bool isRunning() const {
    return tracker_.isRunning();
  }

  [[nodiscard]]
  QAction* analyzeAction() { return analyzeAction_; }

  [[nodiscard]]
  QAction* cancelAction() { return cancelAction_; }

  [[nodiscard]]
  std::optional<geometry::AirfoilGeometry> geometry() const {
    return model_.geometry();
  }

  [[nodiscard]]
  std::optional<SurfaceGeometry> panelGeometry() const {
    return model_.panel();
  }

  [[nodiscard]]
  PanelingOptions panelingOptions() const {
    return model_.panelingOptions();
  }

  [[nodiscard]]
  AnalysisConfig configuration() const {
    return model_.configuration();
  }

  [[nodiscard]]
  AnalysisTarget target() const {
    return model_.target();
  }

  [[nodiscard]]
  AlphaSequence sequence() const {
    return model_.sequence();
  }

  [[nodiscard]]
  LiftSequence clSequence() const {
    return model_.clSequence();
  }

  [[nodiscard]]
  XFoilGuiState state() const {
    if (tracker_.isRunning()) {
      return XFoilGuiState::running;
    }
    switch (analysisOutcome_) {
      case AnalysisOutcome::none:
        return model_.state();
      case AnalysisOutcome::running:
        return XFoilGuiState::running;
      case AnalysisOutcome::results:
        return XFoilGuiState::results;
      case AnalysisOutcome::cancelled:
        return XFoilGuiState::cancelled;
      case AnalysisOutcome::error:
        return XFoilGuiState::error;
    }
    return model_.state();
  }

  [[nodiscard]]
  bool isReadyToAnalyze() const {
    return model_.isReady();
  }

  [[nodiscard]]
  std::optional<OperatingPointData> currentOperatingPoint() const {
    return currentOperatingPoint_;
  }

  [[nodiscard]]
  std::optional<DetailedSequenceResult> currentSequence() const {
    return currentSequence_;
  }

  void shutdown() {
    if (shutdown_) {
      return;
    }
    shutdown_ = true;
    if (activeToken_) {
      activeToken_->requestCancellation();
    }
    if (worker_ != nullptr) {
      QObject::disconnect(worker_, nullptr, nullptr, nullptr);
    }
    if (thread_ != nullptr) {
      thread_->quit();
      thread_->wait();
    }
    delete worker_;
    worker_ = nullptr;
    delete thread_;
    thread_ = nullptr;
    workerReady_ = false;
    activeToken_.reset();
  }

 private:
  enum class AnalysisOutcome {
    none,
    running,
    results,
    cancelled,
    error
  };

  template <typename Function>
  [[nodiscard]]
  auto invokeWorker(Function&& function)
      -> std::optional<decltype(function())> {
    if (!workerReady_ || worker_ == nullptr || thread_ == nullptr ||
        !thread_->isRunning() ||
        QThread::currentThread() != owner_->thread()) {
      return std::nullopt;
    }
    std::optional<decltype(function())> result;
    const bool invoked = QMetaObject::invokeMethod(
        worker_,
        [&function, &result]() { result.emplace(function()); },
        Qt::BlockingQueuedConnection);
    if (!invoked) {
      return std::nullopt;
    }
    return result;
  }

  template <typename T>
  [[nodiscard]]
  Result<T> failUnavailable(Error error) {
    model_.fail(error);
    refreshUi();
    return Result<T>::fail(std::move(error));
  }

  [[nodiscard]]
  Result<void> failUnavailable(Error error) {
    model_.fail(error);
    refreshUi();
    return Result<void>::fail(std::move(error));
  }

  [[nodiscard]]
  Result<void> validateSetupCall() const {
    if (QThread::currentThread() != owner_->thread()) {
      return Result<void>::fail(wrongThreadError());
    }
    if (!workerReady_ || worker_ == nullptr || thread_ == nullptr ||
        !thread_->isRunning()) {
      return Result<void>::fail(workerUnavailableError());
    }
    if (tracker_.isRunning()) {
      return Result<void>::fail(busyError());
    }
    return Result<void>::ok();
  }

  [[nodiscard]]
  bool queueJob(GuiAnalysisJob job) {
    if (worker_ == nullptr) {
      return false;
    }
    GuiAnalysisWorker* const worker = worker_;
    return QMetaObject::invokeMethod(
        worker_,
        [worker, job = std::move(job)]() mutable {
          worker->run(std::move(job));
        },
        Qt::QueuedConnection);
  }

  void invalidateAnalysis() {
    tracker_.invalidate();
    setupError_.reset();
    analysisOutcome_ = AnalysisOutcome::none;
    currentOperatingPoint_.reset();
    currentSequence_.reset();
    currentAnalysisRequest_.reset();
    analysisDiagnostics_.clear();
    progressFraction_.reset();
    analysisIterationText_.clear();
    analysisCurrentPointText_.clear();
    activeToken_.reset();
    analysisStatusText_ = QStringLiteral("Idle");
    clearResultData();
  }

  [[nodiscard]]
  bool hasResultData() const {
    return !selectionModel_.points().empty();
  }

  void resetActiveAnalysisKeepingResults() {
    tracker_.invalidate();
    activeToken_.reset();
    progressFraction_.reset();
    analysisIterationText_.clear();
    currentAnalysisRequest_.reset();
    analysisCurrentPointText_.clear();
    if (!hasResultData()) {
      setupError_.reset();
      analysisOutcome_ = AnalysisOutcome::none;
      currentOperatingPoint_.reset();
      currentSequence_.reset();
      analysisDiagnostics_.clear();
      analysisStatusText_ = QStringLiteral("Idle");
    } else if (analysisOutcome_ == AnalysisOutcome::running) {
      analysisOutcome_ = AnalysisOutcome::results;
    }
  }

  void startWorker() {
    thread_ = new QThread(owner_);
    worker_ = new GuiAnalysisWorker();
    worker_->moveToThread(thread_);

    QObject::connect(
        worker_, &GuiAnalysisWorker::progressReady, owner_,
        [this](qulonglong jobId, quint64 generationId,
               const ProgressEvent& event) {
          onProgress(jobId, generationId, event);
        },
        Qt::QueuedConnection);
    QObject::connect(
        worker_, &GuiAnalysisWorker::operatingPointReady, owner_,
        [this](qulonglong jobId, quint64 generationId,
               const OperatingPointData& point) {
          onOperatingPoint(jobId, generationId, point);
        },
        Qt::QueuedConnection);
    QObject::connect(
        worker_, &GuiAnalysisWorker::sequenceReady, owner_,
        [this](qulonglong jobId, quint64 generationId,
               const DetailedSequenceResult& sequence) {
          onSequence(jobId, generationId, sequence);
        },
        Qt::QueuedConnection);
    QObject::connect(
        worker_, &GuiAnalysisWorker::finished, owner_,
        [this](qulonglong jobId, quint64 generationId,
               GuiAnalysisFinish finish, Error error) {
          onFinished(jobId, generationId, finish, std::move(error));
        },
        Qt::QueuedConnection);

    thread_->start();
    workerReady_ = true;
    const std::optional<Result<void>> initialized =
        invokeWorker([this]() { return worker_->initialize(); });
    if (!initialized.has_value()) {
      workerReady_ = false;
      model_.fail(workerUnavailableError());
      return;
    }
    if (initialized->isErr()) {
      workerReady_ = false;
      model_.fail(initialized->error());
    }
  }

  void onProgress(qulonglong jobId, quint64 generationId,
                  const ProgressEvent& event) {
    if (!tracker_.accepts(jobId, generationId)) {
      return;
    }
    updateProgress(event);
    Q_EMIT owner_->progressChanged(event);
  }

  void onOperatingPoint(qulonglong jobId, quint64 generationId,
                        const OperatingPointData& point) {
    if (!tracker_.accepts(jobId, generationId)) {
      return;
    }
    currentOperatingPoint_ = point;
    currentSequence_.reset();
    Q_EMIT owner_->operatingPointReady(point);
  }

  void onSequence(qulonglong jobId, quint64 generationId,
                  const DetailedSequenceResult& sequence) {
    if (!tracker_.accepts(jobId, generationId)) {
      return;
    }
    currentSequence_ = sequence;
    currentOperatingPoint_.reset();
    Q_EMIT owner_->sequenceReady(sequence);
  }

  void onFinished(qulonglong jobId, quint64 generationId,
                  GuiAnalysisFinish finish, Error error) {
    if (!tracker_.accepts(jobId, generationId)) {
      return;
    }
    tracker_.finish(jobId, generationId);
    activeToken_.reset();
    currentAnalysisRequest_.reset();
    progressFraction_.reset();
    analysisIterationText_.clear();
    analysisCurrentPointText_.clear();

    const bool havePoint = currentOperatingPoint_.has_value();
    const bool haveSequence =
        currentSequence_.has_value() &&
        !currentSequence_->points.empty();
    if (finish == GuiAnalysisFinish::completed && !havePoint &&
        !haveSequence) {
      finish = GuiAnalysisFinish::failed;
      error = Error::make(ErrorCategory::internal,
                          "gui.emptyAnalysisResult",
                          "The analysis completed without a result",
                          "analysis");
    }

    if (finish == GuiAnalysisFinish::completed) {
      analysisOutcome_ = AnalysisOutcome::results;
      analysisDiagnostics_.clear();
      appendResultDiagnostics();
      if (havePoint) {
        analysisStatusText_ =
            QStringLiteral("Analysis complete (alpha %1°)")
                .arg(currentOperatingPoint_->alpha.value, 0, 'g', 8);
      } else {
        analysisStatusText_ =
            QStringLiteral("Sequence complete (%1 points)")
                .arg(static_cast<qulonglong>(
                    currentSequence_->points.size()));
      }
      populateResultsFromCurrent();
      return;
    }

    if (finish == GuiAnalysisFinish::cancelled) {
      analysisOutcome_ = AnalysisOutcome::cancelled;
      analysisStatusText_ = QStringLiteral("Cancelled");
      appendResultDiagnostics();
      analysisDiagnostics_.push_back(QStringLiteral("Analysis cancelled."));
      populateResultsFromCurrent();
      Q_EMIT owner_->analysisCancelled();
      return;
    }

    analysisOutcome_ = AnalysisOutcome::error;
    analysisStatusText_ = QStringLiteral("Analysis failed");
    appendResultDiagnostics();
    analysisDiagnostics_.push_back(formatError(error));
    populateResultsFromCurrent();
    Q_EMIT owner_->analysisFailed(error);
  }

  void appendResultDiagnostics() {
    if (currentOperatingPoint_.has_value()) {
      for (const Diagnostic& diagnostic :
           currentOperatingPoint_->diagnostics) {
        analysisDiagnostics_.push_back(formatDiagnostic(diagnostic));
      }
    }
    if (currentSequence_.has_value()) {
      for (const Diagnostic& diagnostic :
           currentSequence_->diagnostics) {
        analysisDiagnostics_.push_back(formatDiagnostic(diagnostic));
      }
    }
  }

  void updateProgress(const ProgressEvent& event) {
    analysisStatusText_ = formatProgress(event);
    analysisIterationText_ = formatIteration(event);
    analysisCurrentPointText_ = currentAnalysisRequest_.has_value()
                                    ? formatCurrentPoint(
                                          event, *currentAnalysisRequest_)
                                    : QString{};
    if (event.total.has_value() && *event.total > 0) {
      const double fraction =
          event.fraction.has_value()
              ? std::clamp(*event.fraction, 0.0, 1.0)
              : std::clamp(static_cast<double>(event.completed) /
                               static_cast<double>(*event.total),
                           0.0, 1.0);
      progressFraction_ = fraction;
    } else {
      progressFraction_.reset();
    }
    refreshProgressBar();
    ui.analysisStatusLabel->setText(analysisStatusText_);
    ui.analysisCurrentPointLabel->setText(analysisCurrentPointText_);
    ui.analysisIterationLabel->setText(analysisIterationText_);
  }

  void refreshProgressBar() {
    const bool running = tracker_.isRunning();
    ui.analysisProgressBar->setVisible(true);
    if (!running) {
      ui.analysisProgressBar->setRange(0, 100);
      ui.analysisProgressBar->setValue(0);
      ui.analysisProgressBar->setFormat(QStringLiteral("%p%"));
      ui.analysisIterationLabel->clear();
      ui.analysisCurrentPointLabel->clear();
      ui.analysisProgressBar->setToolTip(
          QStringLiteral("Progress of the current analysis phase"));
      ui.analysisProgressBar->setAccessibleDescription(analysisStatusText_);
      return;
    }
    ui.analysisProgressBar->setToolTip(
        QStringLiteral("Progress of the current analysis phase"));
    ui.analysisProgressBar->setAccessibleDescription(analysisStatusText_);
    if (progressFraction_.has_value()) {
      ui.analysisProgressBar->setRange(0, 100);
      ui.analysisProgressBar->setValue(
          static_cast<int>(std::lround(*progressFraction_ * 100.0)));
      ui.analysisProgressBar->setFormat(QStringLiteral("%p%"));
    } else {
      ui.analysisProgressBar->setRange(0, 0);
      ui.analysisProgressBar->setFormat(QStringLiteral("Working…"));
    }
  }

  void createActions() {
    analyzeAction_ = new QAction(QStringLiteral("Analyze"), owner_);
    analyzeAction_->setObjectName(QStringLiteral("analyzeAction"));
    analyzeAction_->setToolTip(
        QStringLiteral("Starts one analysis in the widget worker."));
    cancelAction_ = new QAction(QStringLiteral("Cancel"), owner_);
    cancelAction_->setObjectName(QStringLiteral("cancelAction"));
    cancelAction_->setToolTip(
        QStringLiteral("Requests cancellation of the active analysis."));
    QObject::connect(analyzeAction_, &QAction::triggered, owner_,
                     [this](bool) { analyze(); });
    QObject::connect(cancelAction_, &QAction::triggered, owner_,
                     [this](bool) { cancel(); });
  }

  void populateChoiceControls() {
    ui.reynoldsDependencyCombo->addItem(
        QStringLiteral("Constant"),
        static_cast<int>(ReynoldsDependency::constant));
    ui.reynoldsDependencyCombo->addItem(
        QStringLiteral("Inverse sqrt(CL)"),
        static_cast<int>(ReynoldsDependency::inverseSquareRootLift));
    ui.reynoldsDependencyCombo->addItem(
        QStringLiteral("Inverse CL"),
        static_cast<int>(ReynoldsDependency::inverseLift));
    ui.machDependencyCombo->addItem(
        QStringLiteral("Constant"),
        static_cast<int>(MachDependency::constant));
    ui.machDependencyCombo->addItem(
        QStringLiteral("Inverse sqrt(CL)"),
        static_cast<int>(MachDependency::inverseSquareRootLift));
    ui.machDependencyCombo->addItem(
        QStringLiteral("Inverse CL"),
        static_cast<int>(MachDependency::inverseLift));
  }

  void initializeControlValues() {
    const PanelingOptions paneling;
    ui.panelCountSpin->setRange(
        2, static_cast<int>(xfoil::limits::getpanPanelLimit));
    ui.panelCountSpin->setKeyboardTracking(false);
    ui.bunchingSpin->setRange(0.0, 1000.0);
    ui.bunchingSpin->setDecimals(4);
    ui.bunchingSpin->setKeyboardTracking(false);
    ui.teToLeSpin->setRange(0.0, 1000.0);
    ui.teToLeSpin->setDecimals(4);
    ui.teToLeSpin->setKeyboardTracking(false);
    ui.refinementSpin->setRange(0.0, 1000.0);
    ui.refinementSpin->setDecimals(4);
    ui.refinementSpin->setKeyboardTracking(false);
    for (QDoubleSpinBox* spin :
         {ui.upperRefinementStartSpin, ui.upperRefinementEndSpin,
          ui.lowerRefinementStartSpin, ui.lowerRefinementEndSpin}) {
      spin->setRange(0.0, 1.0);
      spin->setDecimals(4);
      spin->setSingleStep(0.05);
      spin->setKeyboardTracking(false);
    }
    setIntegerValue(ui.panelCountSpin,
                    static_cast<int>(paneling.panelCount));
    setDoubleValue(ui.bunchingSpin, paneling.bunchingParameter);
    setDoubleValue(ui.teToLeSpin, paneling.teToLeDensityRatio);
    setDoubleValue(ui.refinementSpin, paneling.refinementDensityRatio);
    setDoubleValue(ui.upperRefinementStartSpin,
                   paneling.upperRefinementStart);
    setDoubleValue(ui.upperRefinementEndSpin, paneling.upperRefinementEnd);
    setDoubleValue(ui.lowerRefinementStartSpin,
                   paneling.lowerRefinementStart);
    setDoubleValue(ui.lowerRefinementEndSpin, paneling.lowerRefinementEnd);

    AnalysisConfig configuration;
    configuration.reynoldsNumber = 500000.0;
    ui.reynoldsSpin->setRange(0.0, 1.0e12);
    ui.reynoldsSpin->setDecimals(0);
    ui.reynoldsSpin->setSingleStep(1000.0);
    ui.reynoldsSpin->setKeyboardTracking(false);
    ui.machSpin->setRange(0.0, 0.999999);
    ui.machSpin->setDecimals(6);
    ui.machSpin->setSingleStep(0.01);
    ui.machSpin->setKeyboardTracking(false);
    ui.iterationsSpin->setRange(1, 1000000);
    ui.iterationsSpin->setKeyboardTracking(false);
    ui.ncritSpin->setRange(0.001, 100.0);
    ui.ncritSpin->setDecimals(3);
    ui.ncritSpin->setSingleStep(0.1);
    ui.ncritSpin->setKeyboardTracking(false);
    ui.xtrUpperSpin->setRange(0.0, 1.0);
    ui.xtrUpperSpin->setDecimals(6);
    ui.xtrUpperSpin->setSingleStep(0.05);
    ui.xtrUpperSpin->setKeyboardTracking(false);
    ui.xtrLowerSpin->setRange(0.0, 1.0);
    ui.xtrLowerSpin->setDecimals(6);
    ui.xtrLowerSpin->setSingleStep(0.05);
    ui.xtrLowerSpin->setKeyboardTracking(false);
    ui.viscousAccelerationSpin->setRange(0.0, 100.0);
    ui.viscousAccelerationSpin->setDecimals(6);
    ui.viscousAccelerationSpin->setSingleStep(0.01);
    ui.viscousAccelerationSpin->setKeyboardTracking(false);
    setDoubleValue(ui.reynoldsSpin, configuration.reynoldsNumber);
    setDoubleValue(ui.machSpin, configuration.machNumber);
    setCheckState(ui.viscousCheck, configuration.viscous);
    setIntegerValue(ui.iterationsSpin, configuration.maximumIterations);
    setDoubleValue(ui.ncritSpin, configuration.transition.nCritical);
    setDoubleValue(ui.xtrUpperSpin, configuration.transition.topTripX);
    setDoubleValue(ui.xtrLowerSpin, configuration.transition.bottomTripX);
    setDoubleValue(ui.viscousAccelerationSpin,
                   configuration.viscousAcceleration);
    setCheckState(ui.autoInitializeBoundaryLayerCheck,
                  configuration.autoInitializeBoundaryLayer);
    setComboData(ui.reynoldsDependencyCombo,
                 static_cast<int>(configuration.reynoldsDependency));
    setComboData(ui.machDependencyCombo,
                 static_cast<int>(configuration.machDependency));

    ui.alphaTargetSpin->setRange(-360.0, 360.0);
    ui.alphaTargetSpin->setDecimals(6);
    ui.alphaTargetSpin->setSingleStep(1.0);
    ui.alphaTargetSpin->setKeyboardTracking(false);
    ui.clTargetSpin->setRange(-100.0, 100.0);
    ui.clTargetSpin->setDecimals(6);
    ui.clTargetSpin->setSingleStep(0.1);
    ui.clTargetSpin->setKeyboardTracking(false);
    ui.sequenceStartSpin->setRange(-360.0, 360.0);
    ui.sequenceStartSpin->setDecimals(6);
    ui.sequenceStartSpin->setSingleStep(1.0);
    ui.sequenceStartSpin->setKeyboardTracking(false);
    ui.sequenceEndSpin->setRange(-360.0, 360.0);
    ui.sequenceEndSpin->setDecimals(6);
    ui.sequenceEndSpin->setSingleStep(1.0);
    ui.sequenceEndSpin->setKeyboardTracking(false);
    ui.sequenceStepSpin->setRange(-360.0, 360.0);
    ui.sequenceStepSpin->setDecimals(6);
    ui.sequenceStepSpin->setSingleStep(0.5);
    ui.sequenceStepSpin->setKeyboardTracking(false);

    for (QDoubleSpinBox* spin :
         {ui.clSequenceStartSpin, ui.clSequenceEndSpin,
          ui.clSequenceStepSpin}) {
      spin->setRange(-100.0, 100.0);
      spin->setDecimals(6);
      spin->setSingleStep(0.1);
      spin->setKeyboardTracking(false);
    }

    const AlphaSequence& sequence = model_.sequence();
    const LiftSequence& clSequence = model_.clSequence();
    setDoubleValue(ui.alphaTargetSpin, 0.0);
    setDoubleValue(ui.clTargetSpin, 0.0);
    setDoubleValue(ui.sequenceStartSpin, sequence.start.value);
    setDoubleValue(ui.sequenceEndSpin, sequence.endExclusive.value);
    setDoubleValue(ui.sequenceStepSpin, sequence.step.value);
    setDoubleValue(ui.clSequenceStartSpin, clSequence.start);
    setDoubleValue(ui.clSequenceEndSpin, clSequence.endExclusive);
    setDoubleValue(ui.clSequenceStepSpin, clSequence.step);
    setCheckState(ui.showPanelingCheckBox, false);
    setGeometrySourceRadios(GeometrySource::memory);
    updateGeometrySourceControls();
    updateTargetControlState();
  }

  void connectControls() {
    QObject::connect(ui.loadAirfoilButton, &QPushButton::clicked, owner_,
            [this]() { Q_EMIT owner_->airfoilImportRequested(); });
    QObject::connect(ui.geometryImportRadio, &QRadioButton::clicked, owner_,
            [this](bool checked) {
              if (!checked) {
                return;
              }
              updateGeometrySourceControls();
              Q_EMIT owner_->airfoilImportRequested();
            });
    for (QRadioButton* radio :
         {ui.geometryNacaRadio, ui.geometryNacsRadio}) {
      QObject::connect(radio, &QRadioButton::toggled, owner_,
              [this](bool checked) {
                if (checked) {
                  updateGeometrySourceControls();
                }
              });
    }
    QObject::connect(ui.applyGeometryButton, &QPushButton::clicked, owner_,
            [this]() { applyGeometryFromControls(); });
    QObject::connect(ui.nacaDesignationEdit, &QLineEdit::textEdited, owner_,
            [this]() { geometryDraftDirty_ = true; });
    QObject::connect(ui.nacaDesignationEdit, &QLineEdit::returnPressed,
            owner_, [this]() { applyGeometryFromControls(); });

    for (QDoubleSpinBox* spin :
         {ui.bunchingSpin, ui.teToLeSpin, ui.refinementSpin,
          ui.upperRefinementStartSpin, ui.upperRefinementEndSpin,
          ui.lowerRefinementStartSpin, ui.lowerRefinementEndSpin}) {
      connect(spin, &QDoubleSpinBox::valueChanged, owner_,
              [this](double) { panelingControlsChanged(); });
    }
    QObject::connect(ui.panelCountSpin, &QSpinBox::valueChanged, owner_,
            [this](int) { panelingControlsChanged(); });
    QObject::connect(ui.generatePanelButton, &QPushButton::clicked, owner_,
            [this]() { generatePanelFromControls(); });
    QObject::connect(ui.showPanelingCheckBox, &QCheckBox::toggled, owner_,
            [this](bool checked) {
              AnalysisWorkflowViewOptions options = viewOptions_;
              options.showPaneling = checked;
              owner_->setViewOptions(options);
            });

    for (QDoubleSpinBox* spin :
         {ui.reynoldsSpin, ui.machSpin, ui.ncritSpin, ui.xtrUpperSpin,
          ui.xtrLowerSpin, ui.viscousAccelerationSpin}) {
      connect(spin, &QDoubleSpinBox::valueChanged, owner_,
              [this](double) { configurationControlsChanged(); });
    }
    QObject::connect(ui.iterationsSpin, &QSpinBox::valueChanged, owner_,
            [this](int) { configurationControlsChanged(); });
    QObject::connect(ui.viscousCheck, &QCheckBox::toggled, owner_,
            [this](bool) { configurationControlsChanged(); });
    QObject::connect(ui.autoInitializeBoundaryLayerCheck,
            &QCheckBox::toggled, owner_,
            [this](bool) { configurationControlsChanged(); });
    for (QComboBox* combo :
         {ui.reynoldsDependencyCombo, ui.machDependencyCombo}) {
      QObject::connect(combo, &QComboBox::currentIndexChanged, owner_,
              [this](int) { configurationControlsChanged(); });
    }

    QObject::connect(ui.analysisTargetTabs, &QTabWidget::currentChanged,
            owner_, [this](int) { targetModeChanged(); });
    for (QDoubleSpinBox* spin :
         {ui.alphaTargetSpin, ui.clTargetSpin, ui.sequenceStartSpin,
          ui.sequenceEndSpin, ui.sequenceStepSpin, ui.clSequenceStartSpin,
          ui.clSequenceEndSpin, ui.clSequenceStepSpin}) {
      connect(spin, &QDoubleSpinBox::valueChanged, owner_,
              [this](double) { targetFieldsChanged(); });
    }
    QObject::connect(ui.polarListView, &QListWidget::currentItemChanged,
            owner_, [this](QListWidgetItem* current, QListWidgetItem*) {
              selectedPolarChanged(current);
            });
    QObject::connect(ui.polarListView, &QListWidget::itemChanged, owner_,
            [this](QListWidgetItem* item) { polarItemChanged(item); });
    QObject::connect(ui.addCurrentPolarButton, &QPushButton::clicked, owner_,
            [this]() {
              const Result<std::uint64_t> added = addCurrentAsComparison();
              if (added.isErr()) {
                polarManagerMessage_ =
                    QString::fromStdString(added.error().message);
                refreshPolarManager();
              }
            });
    QObject::connect(ui.renamePolarButton, &QPushButton::clicked, owner_,
            [this]() { editSelectedPolarName(); });
    QObject::connect(ui.removePolarButton, &QPushButton::clicked, owner_,
            [this]() { removeSelectedPolar(); });
    QObject::connect(ui.movePolarUpButton, &QPushButton::clicked, owner_,
            [this]() { moveSelectedPolar(true); });
    QObject::connect(ui.movePolarDownButton, &QPushButton::clicked, owner_,
            [this]() { moveSelectedPolar(false); });
    QObject::connect(ui.clearPolarsButton, &QPushButton::clicked, owner_,
            [this]() { clearComparisons(); });
    QObject::connect(ui.analyzeButton, &QPushButton::clicked, owner_,
            [this]() {
              if (tracker_.isRunning()) {
                cancel();
              } else {
                analyze();
              }
            });

    QObject::connect(ui.operatingPointCombo,
            &QComboBox::currentIndexChanged, owner_,
            [this](int index) { operatingPointChanged(index); });
    QObject::connect(ui.deactivatePointCombo,
            &QComboBox::currentIndexChanged, owner_,
            [this](int index) { deactivatePointChanged(index); });
    QObject::connect(ui.activatePointCombo,
            &QComboBox::currentIndexChanged, owner_,
            [this](int index) { activatePointChanged(index); });
  }

  void startNameEdit() {
    if (!model_.geometry().has_value()) {
      return;
    }
    const QString current = QString::fromStdString(
        std::string(model_.geometry()->name()));
    bool accepted = false;
    const QString name = QInputDialog::getText(
        owner_, QStringLiteral("Rename geometry"),
        QStringLiteral("Airfoil name:"), QLineEdit::Normal, current,
        &accepted);
    if (!accepted) {
      return;
    }
    const QString trimmed = name.trimmed();
    if (trimmed == current) {
      return;
    }
    model_.renameGeometry(trimmed.toStdString());
    refreshUi();
    Q_EMIT owner_->geometryChanged();
  }

  void compactDefinitionLayouts() {
    for (QFormLayout* form :
         {ui.panelingBasicForm, ui.panelingExpertForm,
          ui.conditionBasicForm, ui.conditionExpertForm,
          ui.alphaPointPageForm, ui.alphaSequencePageForm,
          ui.clPointPageForm, ui.clSequencePageForm}) {
      form->setContentsMargins(2, 2, 2, 2);
      form->setVerticalSpacing(2);
      form->setHorizontalSpacing(6);
    }
    for (QVBoxLayout* layout :
         {ui.panelingGroupLayout, ui.operatingGroupLayout,
          ui.targetGroupLayout, ui.geometryGroupLayout}) {
      layout->setContentsMargins(4, 4, 4, 4);
      layout->setSpacing(3);
      layout->addStretch(1);
    }
    ui.definitionsFrameLayout->setContentsMargins(4, 4, 4, 4);
    ui.definitionsFrameLayout->setSpacing(3);
    for (QGroupBox* group :
         {ui.geometryGroup, ui.panelingGroup, ui.operatingGroup,
          ui.targetGroup}) {
      QSizePolicy policy = group->sizePolicy();
      policy.setVerticalPolicy(QSizePolicy::Maximum);
      group->setSizePolicy(policy);
      ui.definitionsRowLayout->setAlignment(group, Qt::AlignTop);
    }
    ui.geometryBodyLayout->setStretch(0, 0);
    ui.geometryBodyLayout->setStretch(1, 1);
    const auto limitVertical = [](QWidget* widget) {
      QSizePolicy policy = widget->sizePolicy();
      policy.setVerticalPolicy(QSizePolicy::Maximum);
      widget->setSizePolicy(policy);
    };
    limitVertical(ui.definitionsFrame);
    limitVertical(ui.definitionsScrollArea);
    limitVertical(ui.definitionsRow);
    ui.resultsColumnLayout->setContentsMargins(2, 2, 2, 2);
    ui.resultsColumnLayout->setSpacing(4);
    ui.resultMatrixLayout->setContentsMargins(2, 2, 2, 2);
    ui.resultsColumn->setMinimumHeight(0);
    ui.resultsColumn->setSizePolicy(QSizePolicy::Preferred,
                                    QSizePolicy::Ignored);
  }

 public:
  void updateDefinitionHeightLimits() {
    const int definitionsHeight = ui.definitionsRow->sizeHint().height();
    if (definitionsHeight <= 0) {
      return;
    }
    ui.definitionsRow->setMaximumHeight(definitionsHeight);
    ui.definitionsScrollArea->setMaximumHeight(definitionsHeight);
    const QMargins frameMargins =
        ui.definitionsFrameLayout->contentsMargins();
    const int frameHeight =
        definitionsHeight + frameMargins.top() + frameMargins.bottom() +
        2 * ui.definitionsFrame->frameWidth();
    ui.definitionsFrame->setMaximumHeight(frameHeight);
    const QList<int> sizes = ui.mainSplitter->sizes();
    if (sizes.size() == 2) {
      const int total = sizes.at(0) + sizes.at(1);
      ui.mainSplitter->setSizes(
          {frameHeight, std::max(0, total - frameHeight)});
    }
  }

 private:
  void configureGeometryControlWidths() {
    const QFontMetrics metrics(ui.nacaDesignationEdit->font());
    const int width =
        metrics.horizontalAdvance(QStringLiteral("NACA 00000")) + 18;
    ui.nacaDesignationEdit->setMinimumWidth(width);
    ui.nacaDesignationEdit->setMaximumWidth(width + 12);
  }

  void equalizeDefinitionGroupHeights() {
    const QList<QGroupBox*> groups = {
        ui.geometryGroup, ui.panelingGroup, ui.operatingGroup,
        ui.targetGroup};
    int height = 0;
    for (QGroupBox* group : groups) {
      height = std::max(height, group->sizeHint().height());
    }
    if (height <= 0) {
      return;
    }
    for (QGroupBox* group : groups) {
      group->setFixedHeight(height);
    }
  }

  void adjustDefinitionTabHeights() {
    const auto heightForPage = [](QTabWidget* tabs, int page) {
      const int bar = tabs->tabBar()->sizeHint().height();
      const int frame = 2 * tabs->style()->pixelMetric(
                                  QStyle::PM_DefaultFrameWidth, nullptr, tabs);
      return bar + tabs->widget(page)->sizeHint().height() + frame + 2;
    };
    const auto heightForTabs = [&heightForPage](QTabWidget* tabs) {
      int content = 0;
      for (int index = 0; index < tabs->count(); ++index) {
        content = std::max(content, heightForPage(tabs, index));
      }
      return std::max(tabs->sizeHint().height(), content);
    };
    const int panelingHeight =
        heightForPage(ui.panelingSettingsTabs, 1);
    const int conditionHeight = heightForTabs(ui.conditionSettingsTabs);
    const int targetHeight = conditionHeight;
    ui.panelingSettingsTabs->setFixedHeight(panelingHeight);
    ui.conditionSettingsTabs->setFixedHeight(conditionHeight);
    ui.analysisTargetTabs->setFixedHeight(targetHeight);
  }

  void applyGeometryFromControls() {
    geometryDraftDirty_ = false;
    const GeometrySource source = geometrySourceFromControls();
    if (source != GeometrySource::naca &&
        source != GeometrySource::nacs) {
      return;
    }

    const std::string designation =
        ui.nacaDesignationEdit->text().trimmed().toStdString();
    (void)setNaca(designation, source == GeometrySource::nacs);
  }

  void discardGeometryDraft() {
    if (!geometryDraftDirty_) {
      return;
    }

    const QSignalBlocker blocker(ui.nacaDesignationEdit);
    ui.nacaDesignationEdit->setText(
        QString::fromStdString(model_.designation()));
    geometryDraftDirty_ = false;
  }

  void scheduleGeometryDraftDiscard() {
    if (!geometryDraftDirty_ || geometryDraftDiscardCheckPending_) {
      return;
    }

    geometryDraftDiscardCheckPending_ = true;
    QMetaObject::invokeMethod(
        owner_,
        [this]() {
          geometryDraftDiscardCheckPending_ = false;
          discardGeometryDraftUnlessActiveFocus();
        },
        Qt::QueuedConnection);
  }

  void discardGeometryDraftUnlessActiveFocus() {
    if (!geometryDraftDirty_) {
      return;
    }

    QWidget* focus = owner_->focusWidget();
    if (focus == ui.nacaDesignationEdit || focus == ui.applyGeometryButton) {
      return;
    }
    discardGeometryDraft();
  }

  void panelingControlsChanged() {
    if (updatingControls_) {
      return;
    }
    owner_->setPanelingOptions(panelingFromControls(ui));
  }

  void generatePanelFromControls() {
    (void)owner_->generatePanel(panelingFromControls(ui));
  }

  void configurationControlsChanged() {
    if (updatingControls_) {
      return;
    }
    (void)owner_->setConfiguration(configurationFromControls(ui));
  }

  void targetModeChanged() {
    if (updatingControls_) {
      return;
    }
    const AnalysisMode mode =
        targetModeForTab(ui.analysisTargetTabs->currentIndex());
    if (mode == AnalysisMode::alphaSequence) {
      owner_->setSequence(sequenceFromControls(ui));
      return;
    }
    if (mode == AnalysisMode::clSequence) {
      owner_->setClSequence(clSequenceFromControls(ui));
      return;
    }
    owner_->setTarget(targetFromControls(ui, mode));
  }

  void targetFieldsChanged() {
    if (updatingControls_) {
      return;
    }
    const AnalysisMode mode =
        targetModeForTab(ui.analysisTargetTabs->currentIndex());
    if (mode == AnalysisMode::alphaSequence) {
      owner_->setSequence(sequenceFromControls(ui));
      return;
    }
    if (mode == AnalysisMode::clSequence) {
      owner_->setClSequence(clSequenceFromControls(ui));
      return;
    }
    owner_->setTarget(targetFromControls(ui, mode));
  }

  [[nodiscard]]
  GeometrySource geometrySourceFromControls() const {
    if (ui.geometryImportRadio->isChecked()) {
      return GeometrySource::memory;
    }
    if (ui.geometryNacsRadio->isChecked()) {
      return GeometrySource::nacs;
    }
    return GeometrySource::naca;
  }

  void setGeometrySourceRadios(GeometrySource source) {
    const QSignalBlocker blocker(geometrySourceButtonGroup_);
    const auto set = [](QRadioButton* radio, bool checked) {
      const QSignalBlocker radioBlocker(radio);
      radio->setChecked(checked);
    };
    set(ui.geometryImportRadio,
        source == GeometrySource::memory || source == GeometrySource::none);
    set(ui.geometryNacaRadio, source == GeometrySource::naca);
    set(ui.geometryNacsRadio, source == GeometrySource::nacs);
  }

  void updateGeometrySourceControls() {
    const bool textual = geometrySourceFromControls() != GeometrySource::memory;
    ui.loadAirfoilButton->setEnabled(!textual);
    ui.nacaDesignationLabel->setEnabled(textual);
    ui.nacaDesignationEdit->setEnabled(textual);
    ui.applyGeometryButton->setEnabled(textual);
  }

  void updateTargetControlState() {
    const AnalysisMode mode = model_.mode();
    const QSignalBlocker blocker(ui.analysisTargetTabs);
    ui.analysisTargetTabs->setCurrentIndex(targetTabIndex(mode));
    ui.alphaTargetSpin->setEnabled(true);
    ui.clTargetSpin->setEnabled(true);
  }

  void updateGeometryControls() {
    updatingControls_ = true;
    const GeometrySource source = model_.geometrySource();
    setGeometrySourceRadios(source);
    {
      const QSignalBlocker blocker(ui.nacaDesignationEdit);
      ui.nacaDesignationEdit->setText(
          QString::fromStdString(model_.designation()));
    }
    updatingControls_ = false;
    geometryDraftDirty_ = false;
    updateGeometrySourceControls();
  }

  void updatePanelingControls(const PanelingOptions& options) {
    updatingControls_ = true;
    setIntegerValue(ui.panelCountSpin,
                    static_cast<int>(options.panelCount));
    setDoubleValue(ui.bunchingSpin, options.bunchingParameter);
    setDoubleValue(ui.teToLeSpin, options.teToLeDensityRatio);
    setDoubleValue(ui.refinementSpin, options.refinementDensityRatio);
    setDoubleValue(ui.upperRefinementStartSpin,
                   options.upperRefinementStart);
    setDoubleValue(ui.upperRefinementEndSpin, options.upperRefinementEnd);
    setDoubleValue(ui.lowerRefinementStartSpin,
                   options.lowerRefinementStart);
    setDoubleValue(ui.lowerRefinementEndSpin, options.lowerRefinementEnd);
    updatingControls_ = false;
  }

  void updateConfigurationControls(
      const AnalysisConfig& configuration) {
    updatingControls_ = true;
    setDoubleValue(ui.reynoldsSpin, configuration.reynoldsNumber);
    setDoubleValue(ui.machSpin, configuration.machNumber);
    setCheckState(ui.viscousCheck, configuration.viscous);
    setIntegerValue(ui.iterationsSpin,
                    configuration.maximumIterations);
    setDoubleValue(ui.ncritSpin, configuration.transition.nCritical);
    setDoubleValue(ui.xtrUpperSpin,
                   configuration.transition.topTripX);
    setDoubleValue(ui.xtrLowerSpin,
                   configuration.transition.bottomTripX);
    setDoubleValue(ui.viscousAccelerationSpin,
                   configuration.viscousAcceleration);
    setCheckState(ui.autoInitializeBoundaryLayerCheck,
                  configuration.autoInitializeBoundaryLayer);
    setComboData(ui.reynoldsDependencyCombo,
                 static_cast<int>(configuration.reynoldsDependency));
    setComboData(ui.machDependencyCombo,
                 static_cast<int>(configuration.machDependency));
    updatingControls_ = false;
  }

  void updateTargetControls() {
    updatingControls_ = true;
    const AnalysisMode mode = model_.mode();
    {
      const QSignalBlocker blocker(ui.analysisTargetTabs);
      ui.analysisTargetTabs->setCurrentIndex(targetTabIndex(mode));
    }
    if (std::holds_alternative<AlphaTarget>(model_.target())) {
      setDoubleValue(ui.alphaTargetSpin,
                     std::get<AlphaTarget>(model_.target()).alpha.value);
    }
    if (std::holds_alternative<LiftTarget>(model_.target())) {
      setDoubleValue(ui.clTargetSpin,
                     std::get<LiftTarget>(model_.target()).cl);
    }
    const AlphaSequence& sequence = model_.sequence();
    setDoubleValue(ui.sequenceStartSpin, sequence.start.value);
    setDoubleValue(ui.sequenceEndSpin, sequence.endExclusive.value);
    setDoubleValue(ui.sequenceStepSpin, sequence.step.value);
    const LiftSequence& clSequence = model_.clSequence();
    setDoubleValue(ui.clSequenceStartSpin, clSequence.start);
    setDoubleValue(ui.clSequenceEndSpin, clSequence.endExclusive);
    setDoubleValue(ui.clSequenceStepSpin, clSequence.step);
    updatingControls_ = false;
    updateTargetControlState();
  }

  void configureResultViews() {
    ui.cpPlot->setAxisTitles(QStringLiteral("x/c"), QStringLiteral("-Cp"));
    ui.cpAlphaPlot->setAxisTitles(QStringLiteral("x/c"),
                                  QStringLiteral("-Cp"));
    ui.cfAlphaPlot->setAxisTitles(QStringLiteral("s"),
                                  QStringLiteral("Cf"));

    ui.clAlphaPlot->setKind(GuiScalarPlotKind::clAlpha);
    ui.clCdPlot->setKind(GuiScalarPlotKind::clCd);
    ui.cmAlphaPlot->setKind(GuiScalarPlotKind::cmAlpha);
    ui.cmClPlot->setKind(GuiScalarPlotKind::cmCl);
    ui.efficiencyClPlot->setKind(GuiScalarPlotKind::efficiencyCl);

    for (ScalarPlotView* view :
         {ui.clAlphaPlot, ui.clCdPlot, ui.cmAlphaPlot, ui.cmClPlot,
          ui.efficiencyClPlot}) {
      view->setSelectionCallback(
          [this](std::size_t sourceIndex) {
            selectPointFromPlot(sourceIndex);
          });
    }
  }

  void updateResultMatrix() {
    ui.cdValue->setText(QString::fromStdString(
        formatResultValue(summary_.cd)));
    ui.cdfValue->setText(QString::fromStdString(
        formatResultValue(summary_.cdf)));
    ui.cdpValue->setText(QString::fromStdString(
        formatResultValue(summary_.cdp)));
    ui.clValue->setText(QString::fromStdString(
        formatResultValue(summary_.cl)));
    ui.cmValue->setText(QString::fromStdString(
        formatResultValue(summary_.cm)));
    ui.efficiencyValue->setText(QString::fromStdString(
        formatResultValue(summary_.efficiency)));
    ui.cd0Value->setText(QString::fromStdString(
        formatResultValue(summary_.cd0)));
    ui.cl0Value->setText(QString::fromStdString(
        formatResultValue(summary_.cl0)));
    ui.cm0Value->setText(QString::fromStdString(
        formatResultValue(summary_.cm0)));
    ui.alpha0Value->setText(QString::fromStdString(
        formatResultValue(summary_.alpha0)));
    ui.clMaxValue->setText(QString::fromStdString(
        formatResultValue(summary_.clMaximum)));
    ui.efficiencyMaxValue->setText(QString::fromStdString(
        formatResultValue(summary_.efficiencyMaximum)));

    const QString clHint =
        summary_.clMaximumProvisional && summary_.clMaximum.has_value()
            ? QString::fromStdString(std::string(kProvisionalClMaxHint))
            : QString();
    const QString efficiencyHint =
        summary_.efficiencyMaximumProvisional &&
                summary_.efficiencyMaximum.has_value()
            ? QString::fromStdString(
                  std::string(kProvisionalEfficiencyMaxHint))
            : QString();
    ui.cd0Value->setToolTip(QStringLiteral(
        "Minimum finite CD over enabled converged points."));
    ui.cl0Value->setToolTip(QStringLiteral(
        "CL at alpha = 0 (exact or interpolated)."));
    ui.cm0Value->setToolTip(QStringLiteral(
        "CM at zero lift, using the same interpolation pair as alpha0."));
    ui.alpha0Value->setToolTip(QStringLiteral(
        "Alpha where CL = 0, using the same pair as CM0; smallest "
        "absolute crossing when several exist."));
    ui.clMaxValue->setToolTip(
        clHint.isEmpty()
            ? QStringLiteral("Quadratic CL maximum between bounded "
                             "falling-flank samples.")
            : clHint);
    ui.efficiencyMaxValue->setToolTip(
        efficiencyHint.isEmpty()
            ? QStringLiteral("Quadratic (CL/CD) maximum between bounded "
                             "falling-flank samples.")
            : efficiencyHint);
  }

  void refreshPointSelection() {
    const QSignalBlocker operatingBlocker(ui.operatingPointCombo);
    const QSignalBlocker deactivateBlocker(ui.deactivatePointCombo);
    const QSignalBlocker activateBlocker(ui.activatePointCombo);
    ui.operatingPointCombo->clear();
    ui.deactivatePointCombo->clear();
    ui.activatePointCombo->clear();

    for (const GuiPointEntry& point : selectionModel_.enabledPoints()) {
      ui.operatingPointCombo->addItem(
          QString::fromStdString(formatOperatingPointLabel(point)),
          static_cast<qulonglong>(point.sourceIndex));
      ui.deactivatePointCombo->addItem(
          QString::fromStdString(formatOperatingPointLabel(point)),
          static_cast<qulonglong>(point.sourceIndex));
    }
    for (const GuiPointEntry& point : selectionModel_.disabledPoints()) {
      ui.activatePointCombo->addItem(
          QString::fromStdString(formatOperatingPointLabel(point)),
          static_cast<qulonglong>(point.sourceIndex));
    }

    ui.operatingPointCombo->setEnabled(
        ui.operatingPointCombo->count() > 0);
    ui.deactivatePointCombo->setEnabled(
        ui.deactivatePointCombo->count() > 0);
    ui.activatePointCombo->setEnabled(
        ui.activatePointCombo->count() > 0);

    const std::optional<GuiPointEntry> current =
        selectionModel_.currentPoint();
    if (current.has_value()) {
      const int index = ui.operatingPointCombo->findData(
          static_cast<qulonglong>(current->sourceIndex));
      if (index >= 0) {
        ui.operatingPointCombo->setCurrentIndex(index);
      }
    } else {
      ui.operatingPointCombo->setCurrentIndex(-1);
    }
    ui.deactivatePointCombo->setCurrentIndex(-1);
    ui.activatePointCombo->setCurrentIndex(-1);
    updatePointConvergence(current);
  }

  void updatePointConvergence(
      const std::optional<GuiPointEntry>& point) {
    GuiConvergenceState state = GuiConvergenceState::noPoint;
    if (point.has_value()) {
      switch (point->convergenceStatus) {
        case ConvergenceStatus::converged:
          state = GuiConvergenceState::converged;
          break;
        case ConvergenceStatus::cancelled:
          state = GuiConvergenceState::cancelled;
          break;
        case ConvergenceStatus::failed:
          state = GuiConvergenceState::failed;
          break;
        case ConvergenceStatus::notRun:
        case ConvergenceStatus::unconverged:
          state = point->converged
                      ? GuiConvergenceState::converged
                      : GuiConvergenceState::notConverged;
          break;
      }
    }
    const GuiConvergenceText convergence = formatConvergence(state);
    QString color = QStringLiteral("#777777");
    switch (state) {
      case GuiConvergenceState::converged:
        color = QStringLiteral("#2e7d32");
        break;
      case GuiConvergenceState::notConverged:
      case GuiConvergenceState::failed:
        color = QStringLiteral("#c62828");
        break;
      case GuiConvergenceState::cancelled:
        color = QStringLiteral("#e65100");
        break;
      case GuiConvergenceState::noPoint:
        break;
    }
    ui.currentPointConvergenceIcon->setText(
        QString::fromStdString(convergence.icon));
    ui.currentPointConvergenceIcon->setStyleSheet(
        QStringLiteral("QLabel { color: %1; font-size: 18pt; font-weight: 700; }")
            .arg(color));
    ui.currentPointConvergenceLabel->setText(
        QString::fromStdString(convergence.label));
  }

  [[nodiscard]]
  GuiPointEntry pointEntryFromOperatingPoint(
      const OperatingPointData& point, std::size_t sourceIndex) const {
    GuiPointEntry entry;
    entry.sourceIndex = sourceIndex;
    entry.alpha = point.alpha.value;
    entry.converged = point.convergence == ConvergenceStatus::converged;
    entry.enabled = true;
    entry.convergenceStatus = point.convergence;
    entry.operatingPoint = point;
    entry.polar.alpha = point.alpha;
    entry.polar.liftCoefficient = point.liftCoefficient;
    entry.polar.dragCoefficient = point.dragCoefficient;
    entry.polar.dragCoefficientPressure = point.dragCoefficientPressure;
    entry.polar.momentCoefficient = point.momentCoefficient;
    entry.polar.convergence = point.convergence;
    entry.polar.diagnostics = point.diagnostics;
    entry.polar.dragCoefficientFriction =
        point.dragCoefficientFriction;
    return entry;
  }

  [[nodiscard]]
  GuiPointEntry pointEntryFromSequencePoint(
      const DetailedSequencePoint& point, std::size_t sourceIndex) const {
    GuiPointEntry entry;
    entry.sourceIndex = sourceIndex;
    entry.alpha = point.polar.alpha.value;
    entry.converged =
        point.polar.convergence == ConvergenceStatus::converged;
    entry.enabled = true;
    entry.convergenceStatus = point.polar.convergence;
    if (point.operatingPoint.has_value() &&
        point.operatingPoint->convergence != ConvergenceStatus::notRun) {
      entry.convergenceStatus = point.operatingPoint->convergence;
      entry.converged = entry.convergenceStatus ==
                        ConvergenceStatus::converged;
    }
    entry.polar = point.polar;
    entry.operatingPoint = point.operatingPoint;
    return entry;
  }

 public:
  [[nodiscard]]
  QCustomPlot* activePlot() const {
    QWidget* page = ui.resultPlotTabs->currentWidget();
    return page != nullptr ? page->findChild<QCustomPlot*>() : nullptr;
  }

  [[nodiscard]]
  std::optional<OperatingPointData> selectedOperatingPoint() const {
    const std::optional<GuiPointEntry> selected =
        selectionModel_.currentPoint();
    if (!selected.has_value() || !selected->enabled ||
        !selected->operatingPoint.has_value()) {
      return std::nullopt;
    }
    return selected->operatingPoint;
  }

  [[nodiscard]]
  std::vector<OperatingPointData> operatingPoints() const {
    std::vector<OperatingPointData> points;
    for (const GuiPointEntry& entry : selectionModel_.points()) {
      if (entry.enabled && entry.operatingPoint.has_value() &&
          entry.operatingPoint->surface.has_value()) {
        points.push_back(*entry.operatingPoint);
      }
    }
    return points;
  }

  [[nodiscard]]
  std::optional<PressureExportData> selectedPressureExport() const {
    const std::optional<GuiPointEntry> selected =
        selectionModel_.currentPoint();
    if (!selected.has_value() || !selected->operatingPoint.has_value() ||
        !selected->operatingPoint->pressureExport.has_value()) {
      return std::nullopt;
    }
    return selected->operatingPoint->pressureExport;
  }

  [[nodiscard]]
  bool pressureExportUsable(const PressureExportData& data) const {
    if (data.x.empty() || data.x.size() != data.gam.size() ||
        !std::isfinite(data.machNumber) || !std::isfinite(data.qinf) ||
        data.qinf == 0.0) {
      return false;
    }
    for (std::size_t i = 0; i < data.x.size(); ++i) {
      if (!std::isfinite(data.x[i]) || !std::isfinite(data.gam[i])) {
        return false;
      }
    }
    return true;
  }

  [[nodiscard]]
  bool hasCurrentCp() const noexcept {
    const std::optional<PressureExportData> data = selectedPressureExport();
    return data.has_value() && pressureExportUsable(*data);
  }

  [[nodiscard]]
  QCustomPlot* airfoilPlot() const {
    return ui.airfoilPlot != nullptr
               ? ui.airfoilPlot->findChild<QCustomPlot*>(
                     QStringLiteral("geometryPlot"))
               : nullptr;
  }

  [[nodiscard]]
  bool hasActivePlot() const noexcept { return activePlot() != nullptr; }

  [[nodiscard]]
  Result<std::string> activePlotPng() const {
    return renderPlotPng(activePlot(),
                         "No active result plot is available");
  }

  [[nodiscard]]
  Result<std::string> activePlotPdf() const {
    return renderPlotPdf(activePlot(),
                         "No active result plot is available",
                         QStringLiteral("XFOIL.next plot"));
  }

  [[nodiscard]]
  Result<std::string> activePlotSvg() const {
    return renderPlotSvg(
        activePlot(), "No active result plot is available",
        QStringLiteral("XFOIL.next analysis plot"),
        QStringLiteral("Vector export of the active result plot"));
  }

  [[nodiscard]]
  Result<std::string> airfoilPlotPng() const {
    return renderPlotPng(airfoilPlot(), "No airfoil plot is available");
  }

  [[nodiscard]]
  Result<std::string> airfoilPlotPdf() const {
    return renderPlotPdf(airfoilPlot(), "No airfoil plot is available",
                         QStringLiteral("XFOIL.next airfoil"));
  }

  [[nodiscard]]
  Result<std::string> airfoilPlotSvg() const {
    return renderPlotSvg(
        airfoilPlot(), "No airfoil plot is available",
        QStringLiteral("XFOIL.next airfoil plot"),
        QStringLiteral("Vector export of the airfoil plot"));
  }

  [[nodiscard]]
  Result<std::string> renderPlotPng(QCustomPlot* plot,
                                    const char* noneMessage) const {
    if (plot == nullptr) {
      return Result<std::string>::fail(Error::make(
          ErrorCategory::invalidState, "gui.export.plot.none",
          noneMessage, "export"));
    }
    constexpr int width = 1200;
    constexpr int height = 800;
    QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    QCPPainter painter(&image);
    plot->toPainter(&painter, width, height);
    painter.end();
    QBuffer buffer;
    if (!buffer.open(QIODevice::WriteOnly) ||
        !image.save(&buffer, "PNG")) {
      return Result<std::string>::fail(Error::make(
          ErrorCategory::internal, "gui.export.png.failed",
          "PNG rendering failed", "export"));
    }
    QByteArray bytes = buffer.data();
    if (!bytes.startsWith("\x89PNG\r\n\x1a\n")) {
      return Result<std::string>::fail(Error::make(
          ErrorCategory::internal, "gui.export.png.invalid",
          "PNG encoder produced an invalid image", "export"));
    }
    return Result<std::string>::ok(
        std::string(bytes.constData(), static_cast<std::size_t>(bytes.size())));
  }

  [[nodiscard]]
  Result<std::string> renderPlotPdf(QCustomPlot* plot,
                                    const char* noneMessage,
                                    const QString& title) const {
    if (plot == nullptr) {
      return Result<std::string>::fail(Error::make(
          ErrorCategory::invalidState, "gui.export.plot.none",
          noneMessage, "export"));
    }
    constexpr int width = 1200;
    constexpr int height = 800;
    QByteArray bytes;
    {
      QBuffer buffer(&bytes);
      if (!buffer.open(QIODevice::WriteOnly)) {
        return Result<std::string>::fail(Error::make(
            ErrorCategory::internal, "gui.export.pdf.failed",
            "PDF buffer could not be opened", "export"));
      }
      QPdfWriter writer(&buffer);
      writer.setResolution(96);
      writer.setPageSize(
          QPageSize(QSizeF(width / 96.0, height / 96.0), QPageSize::Inch,
                    title, QPageSize::ExactMatch));
      writer.setPageMargins(QMarginsF(0.0, 0.0, 0.0, 0.0));
      QCPPainter painter(&writer);
      plot->toPainter(&painter, width, height);
      painter.end();
    }
    if (!bytes.startsWith("%PDF")) {
      return Result<std::string>::fail(Error::make(
          ErrorCategory::internal, "gui.export.pdf.invalid",
          "PDF encoder produced an invalid document", "export"));
    }
    return Result<std::string>::ok(
        std::string(bytes.constData(), static_cast<std::size_t>(bytes.size())));
  }

  [[nodiscard]]
  Result<std::string> renderPlotSvg(QCustomPlot* plot,
                                    const char* noneMessage,
                                    const QString& title,
                                    const QString& description) const {
    if (plot == nullptr) {
      return Result<std::string>::fail(Error::make(
          ErrorCategory::invalidState, "gui.export.plot.none",
          noneMessage, "export"));
    }
    constexpr int width = 1200;
    constexpr int height = 800;
    QByteArray bytes;
    {
      QBuffer buffer(&bytes);
      if (!buffer.open(QIODevice::WriteOnly)) {
        return Result<std::string>::fail(Error::make(
            ErrorCategory::internal, "gui.export.svg.failed",
            "SVG buffer could not be opened", "export"));
      }
      QSvgGenerator generator;
      generator.setOutputDevice(&buffer);
      generator.setSize(QSize(width, height));
      generator.setViewBox(QRect(0, 0, width, height));
      generator.setTitle(title);
      generator.setDescription(description);
      QCPPainter painter(&generator);
      plot->toPainter(&painter, width, height);
      painter.end();
    }
    if (!bytes.contains("<svg") || bytes.contains("<image")) {
      return Result<std::string>::fail(Error::make(
          ErrorCategory::internal, "gui.export.svg.invalid",
          "SVG encoder did not produce a vector document", "export"));
    }
    return Result<std::string>::ok(
        std::string(bytes.constData(), static_cast<std::size_t>(bytes.size())));
  }

 private:
  void refreshReportView() {
    if (ui.reportView == nullptr) {
      return;
    }
    QString text;
    text += QStringLiteral("XFOIL.next ANALYSIS REPORT\n");
    text += QStringLiteral("=========================\n");
    text += QStringLiteral("Read-only view; this report is not a file format.\n\n");

    const std::optional<GuiPointEntry> selected =
        selectionModel_.currentPoint();
    text += QStringLiteral("OPERATING POINT\n");
    if (!selected.has_value()) {
      text += QStringLiteral("No operating point selected.\n");
    } else {
      const GuiPointEntry& point = *selected;
      text += QStringLiteral("Alpha: %1 deg\n")
                  .arg(QString::number(point.alpha, 'f', 4));
      if (point.operatingPoint.has_value()) {
        const OperatingPointData& op = *point.operatingPoint;
        text += QStringLiteral("CL: %1\n")
                    .arg(QString::fromStdString(
                        formatResultValue(op.liftCoefficient)));
        text += QStringLiteral("CD: %1\n")
                    .arg(QString::fromStdString(
                        formatResultValue(op.dragCoefficient)));
        text += QStringLiteral("CDF: %1\n")
                    .arg(QString::fromStdString(
                        formatResultValue(op.dragCoefficientFriction)));
        text += QStringLiteral("CDP: %1\n")
                    .arg(QString::fromStdString(
                        formatResultValue(op.dragCoefficientPressure)));
        text += QStringLiteral("CM: %1\n")
                    .arg(QString::fromStdString(
                        formatResultValue(op.momentCoefficient)));
        text += QStringLiteral("Convergence: %1\n")
                    .arg(QString::fromLatin1(
                        convergenceLabel(op.convergence).data()));
        text += QStringLiteral("Cf distribution: %1\n")
                    .arg(op.skinFriction.has_value() ? QStringLiteral("available")
                                                    : QStringLiteral("unavailable"));
        text += QStringLiteral("Pressure (Cp) export: %1\n")
                    .arg(op.pressureExport.has_value()
                             ? QStringLiteral("available")
                             : QStringLiteral("unavailable"));
        text += QStringLiteral("Diagnostics:\n");
        if (op.diagnostics.empty()) {
          text += QStringLiteral("  none\n");
        } else {
          for (const Diagnostic& diagnostic : op.diagnostics) {
            text += QStringLiteral("  %1\n")
                        .arg(QString::fromStdString(diagnostic.message));
          }
        }
      } else {
        text += QStringLiteral("No owning operating-point data.\n");
      }
    }

    text += QStringLiteral("\nSEQUENCE / POLAR\n");
    if (selectionModel_.empty()) {
      text += QStringLiteral("No sequence result.\n");
    } else {
      const auto& points = selectionModel_.points();
      std::size_t converged = 0;
      double alphaMin = points.front().alpha;
      double alphaMax = points.front().alpha;
      for (const GuiPointEntry& point : points) {
        if (point.convergenceStatus == ConvergenceStatus::converged) {
          ++converged;
        }
        alphaMin = std::min(alphaMin, point.alpha);
        alphaMax = std::max(alphaMax, point.alpha);
      }
      text += QStringLiteral("Points: %1 (enabled: %2, converged: %3)\n")
                  .arg(points.size())
                  .arg(selectionModel_.enabledPoints().size())
                  .arg(converged);
      text += QStringLiteral("Alpha range: %1 to %2 deg\n")
                  .arg(QString::number(alphaMin, 'f', 4))
                  .arg(QString::number(alphaMax, 'f', 4));
      text += QStringLiteral("CL max: %1%2\n")
                  .arg(QString::fromStdString(
                      formatResultValue(summary_.clMaximum)))
                  .arg(summary_.clMaximumProvisional
                           ? QStringLiteral(" (provisional)")
                           : QString());
      text += QStringLiteral("CL/CD max: %1%2\n")
                  .arg(QString::fromStdString(
                      formatResultValue(summary_.efficiencyMaximum)))
                  .arg(summary_.efficiencyMaximumProvisional
                           ? QStringLiteral(" (provisional)")
                           : QString());
    }

    text += QStringLiteral("\nCOMPARISON POLARS\n");
    const auto& comparisons = polarManager_.entries();
    text += QStringLiteral("Stored: %1\n").arg(comparisons.size());
    for (const GuiStoredPolar& entry : comparisons) {
      text += QStringLiteral("  %1: %2 points, %3\n")
                  .arg(QString::fromStdString(entry.name))
                  .arg(entry.polar.points.size())
                  .arg(entry.visible ? QStringLiteral("visible")
                                     : QStringLiteral("hidden"));
    }

    ui.reportView->setPlainText(text);
  }

  [[nodiscard]]
  static std::string_view convergenceLabel(ConvergenceStatus status) {
    switch (status) {
      case ConvergenceStatus::converged:
        return "converged";
      case ConvergenceStatus::unconverged:
        return "not converged";
      case ConvergenceStatus::notRun:
        return "not run";
      case ConvergenceStatus::cancelled:
        return "cancelled";
      case ConvergenceStatus::failed:
        return "failed";
    }
    return "unknown";
  }

  void populateResultsFromCurrent() {
    std::vector<GuiPointEntry> points;
    if (currentOperatingPoint_.has_value()) {
      points.push_back(
          pointEntryFromOperatingPoint(*currentOperatingPoint_, 0));
    } else if (currentSequence_.has_value()) {
      points.reserve(currentSequence_->points.size());
      for (std::size_t index = 0;
           index < currentSequence_->points.size(); ++index) {
        points.push_back(pointEntryFromSequencePoint(
            currentSequence_->points[index], index));
      }
    }
    selectionModel_.setPoints(std::move(points));
    refreshResultPresentation(true);
  }

  void clearResultData() {
    selectionModel_.clear();
    summary_ = GuiResultSummary{};
    updateResultMatrix();
    refreshPointSelection();
    for (ScalarPlotView* view :
         {ui.clAlphaPlot, ui.clCdPlot, ui.cmAlphaPlot, ui.cmClPlot,
          ui.efficiencyClPlot}) {
      view->setPoints({}, std::nullopt, false);
    }
    ui.cpPlot->clear();
    ui.cpAlphaPlot->clear();
    ui.cfAlphaPlot->clear();
    refreshComparisonPlots(false);
    refreshReportView();
    Q_EMIT owner_->resultSelectionChanged();
  }

  void refreshResultPresentation(bool fitPlots) {
    const std::optional<GuiPointEntry> selected =
        selectionModel_.currentPoint();
    summary_ =
        computeGuiResultSummary(selectionModel_.points(), selected);
    updateResultMatrix();
    refreshPointSelection();

    const std::optional<std::size_t> selectedIndex =
        selectionModel_.currentSourceIndex();
    for (ScalarPlotView* view :
         {ui.clAlphaPlot, ui.clCdPlot, ui.cmAlphaPlot, ui.cmClPlot,
          ui.efficiencyClPlot}) {
      view->setPoints(selectionModel_.points(), selectedIndex, fitPlots);
    }

    if (selected.has_value() && selected->operatingPoint.has_value()) {
      const OperatingPointData& point = *selected->operatingPoint;
      if (point.surface.has_value()) {
        ui.cpPlot->setCpDistribution(*point.surface);
        ui.cpAlphaPlot->setCpDistribution(*point.surface);
      } else {
        ui.cpPlot->clear();
        ui.cpAlphaPlot->clear();
      }

      if (point.viscous && point.skinFriction.has_value()) {
        ui.cfAlphaPlot->setCfDistribution(*point.skinFriction);
      } else {
        ui.cfAlphaPlot->clear();
        if (!point.viscous) {
          ui.cfAlphaPlot->setMessage(
              QStringLiteral(
                  "No skin-friction distribution for inviscid point"));
        }
      }
    } else {
      ui.cpPlot->clear();
      ui.cpAlphaPlot->clear();
      ui.cfAlphaPlot->clear();
    }
    refreshComparisonPlots(fitPlots);
    refreshReportView();
    refreshUi();
    Q_EMIT owner_->resultSelectionChanged();
  }

  void selectPointFromPlot(std::size_t sourceIndex) {
    if (!selectionModel_.select(sourceIndex)) {
      return;
    }
    refreshResultPresentation(true);
  }

  void operatingPointChanged(int index) {
    if (index < 0) {
      return;
    }
    const std::size_t sourceIndex = static_cast<std::size_t>(
        ui.operatingPointCombo->itemData(index).toULongLong());
    if (selectionModel_.select(sourceIndex)) {
      refreshResultPresentation(true);
    }
  }

  void deactivatePointChanged(int index) {
    if (index < 0) {
      return;
    }
    const std::size_t sourceIndex = static_cast<std::size_t>(
        ui.deactivatePointCombo->itemData(index).toULongLong());
    if (selectionModel_.deactivate(sourceIndex)) {
      refreshResultPresentation(true);
    } else {
      refreshPointSelection();
    }
  }

  void activatePointChanged(int index) {
    if (index < 0) {
      return;
    }
    const std::size_t sourceIndex = static_cast<std::size_t>(
        ui.activatePointCombo->itemData(index).toULongLong());
    if (selectionModel_.activate(sourceIndex)) {
      refreshResultPresentation(true);
    } else {
      refreshPointSelection();
    }
  }

  void buildWorkspaceHeader() {
    auto* headerRow = new QWidget(owner_);
    headerRow->setObjectName(QStringLiteral("analysisWorkspaceHeaderRow"));
    auto* headerLayout = new QHBoxLayout(headerRow);
    headerLayout->setContentsMargins(0, 0, 0, 0);
    headerLayout->setSpacing(4);

    auto* nameFrame = new QFrame(headerRow);
    nameFrame->setObjectName(QStringLiteral("analysisWorkspaceHeader"));
    nameFrame->setFrameShape(QFrame::StyledPanel);
    nameFrame->setStyleSheet(
        QStringLiteral("QFrame#analysisWorkspaceHeader { "
                       "background-color: #f4f4f4; "
                       "border: 1px solid #b8b8b8; }"));
    nameFrame->setFixedHeight(36);
    auto* nameRow = new QHBoxLayout(nameFrame);
    nameRow->setContentsMargins(4, 2, 4, 2);
    nameRow->setSpacing(6);
    auto* airfoilTitle =
        new QLabel(QStringLiteral("Airfoil:"), nameFrame);
    airfoilTitle->setObjectName(
        QStringLiteral("analysisHeaderAirfoilTitle"));
    nameRow->addWidget(airfoilTitle);
    headerAirfoilName_ = new QLabel(QStringLiteral("none"), nameFrame);
    headerAirfoilName_->setObjectName(
        QStringLiteral("analysisHeaderAirfoilName"));
    QFont nameFont = headerAirfoilName_->font();
    nameFont.setBold(true);
    headerAirfoilName_->setFont(nameFont);
    nameRow->addWidget(headerAirfoilName_);
    nameRow->addWidget(new QLabel(QStringLiteral("Points:"), nameFrame));
    headerPoints_ = new QLabel(QStringLiteral("0"), nameFrame);
    headerPoints_->setObjectName(QStringLiteral("analysisHeaderPoints"));
    headerPoints_->setMinimumWidth(42);
    nameRow->addWidget(headerPoints_);
    nameRow->addStretch(1);
    headerLayout->addWidget(nameFrame, 1);

    transferHost_ = new QFrame(headerRow);
    transferHost_->setObjectName(QStringLiteral("analysisTransferHost"));
    transferHost_->setFrameShape(QFrame::StyledPanel);
    transferHost_->setStyleSheet(
        QStringLiteral("QFrame#analysisTransferHost { "
                       "background-color: #f4f4f4; "
                       "border: 1px solid #b8b8b8; }"));
    transferHost_->setFixedHeight(36);
    auto* hostLayout = new QHBoxLayout(transferHost_);
    hostLayout->setContentsMargins(2, 0, 2, 0);
    hostLayout->setSpacing(2);
    headerLayout->addWidget(transferHost_);

    ui.mainLayout->insertWidget(0, headerRow);
    updateWorkspaceHeader();
  }

  void updateWorkspaceHeader() {
    const std::optional<geometry::AirfoilGeometry>& geometry =
        model_.geometry();
    if (geometry.has_value()) {
      QString name = QString::fromStdString(
          std::string{geometry->name()});
      if (name.isEmpty()) {
        name = QStringLiteral("unnamed");
      }
      headerAirfoilName_->setText(name);
      headerPoints_->setText(
          QString::number(geometry->pointCount()));
    } else {
      headerAirfoilName_->setText(QStringLiteral("none"));
      headerPoints_->setText(QStringLiteral("0"));
    }
  }

 public:
  [[nodiscard]] QWidget* transferActionHost() const {
    return transferHost_;
  }

 private:

  void refreshUi() {
    updateWorkspaceHeader();
    const XFoilGuiState state = this->state();
    const bool ready = model_.isReady();
    const bool running = tracker_.isRunning();

    ui.analysisStatusLabel->setText(analysisStatusText_);
    ui.analysisCurrentPointLabel->setText(analysisCurrentPointText_);
    ui.analysisIterationLabel->setText(analysisIterationText_);
    ui.analysisProgressBar->setAccessibleDescription(analysisStatusText_);

    QString diagnostics;
    if (setupError_.has_value()) {
      diagnostics = formatError(*setupError_);
    } else if (model_.error().has_value()) {
      diagnostics = formatError(*model_.error());
    }
    const auto appendDiagnostic = [&diagnostics](const QString& line) {
      if (line.isEmpty()) {
        return;
      }
      if (!diagnostics.isEmpty()) {
        diagnostics += QLatin1Char('\n');
      }
      diagnostics += line;
    };
    for (const QString& line : analysisDiagnostics_) {
      appendDiagnostic(line);
    }
    const std::optional<GuiPointEntry> selectedPoint =
        selectionModel_.currentPoint();
    if (selectedPoint.has_value() &&
        selectedPoint->convergenceStatus != ConvergenceStatus::converged) {
      appendDiagnostic(QStringLiteral(
          "Selected point is not converged. Direct values are shown; "
          "derived summary values exclude it."));
    }
    if (summary_.clMaximumProvisional &&
        summary_.clMaximum.has_value()) {
      appendDiagnostic(
          QString::fromStdString(std::string(kProvisionalClMaxHint)));
    }
    if (summary_.efficiencyMaximumProvisional &&
        summary_.efficiencyMaximum.has_value()) {
      appendDiagnostic(QString::fromStdString(
          std::string(kProvisionalEfficiencyMaxHint)));
    }
    ui.setupDiagnosticsView->setPlainText(diagnostics);

    const bool cancelling =
        running && activeToken_ != nullptr &&
        activeToken_->isCancellationRequested();
    QString buttonText;
    QString buttonAccessible;
    QString buttonToolTip;
    QString buttonState = QStringLiteral("disabled");
    bool buttonEnabled = false;
    if (cancelling) {
      buttonText = QStringLiteral("Cancelling…");
      buttonAccessible = QStringLiteral("Cancelling analysis");
      buttonToolTip = QStringLiteral("Cancellation has been requested.");
      buttonState = QStringLiteral("cancelling");
    } else if (running) {
      buttonText = QStringLiteral("Cancel");
      buttonAccessible = QStringLiteral("Cancel analysis");
      buttonToolTip = QStringLiteral("Requests cancellation of the active analysis.");
      buttonState = QStringLiteral("running");
      buttonEnabled = true;
    } else if (ready) {
      buttonText = QStringLiteral("Analyze");
      buttonAccessible = QStringLiteral("Analyze");
      buttonToolTip = QStringLiteral("Starts one analysis in the widget worker.");
      buttonState = QStringLiteral("ready");
      buttonEnabled = true;
    } else {
      buttonText = QStringLiteral("Analyze");
      buttonAccessible = QStringLiteral("Analyze");
      buttonToolTip = QStringLiteral("Analysis is not ready.");
    }
    ui.analyzeButton->setText(buttonText);
    ui.analyzeButton->setAccessibleName(buttonAccessible);
    ui.analyzeButton->setToolTip(buttonToolTip);
    if (ui.analyzeButton->property("analysisState").toString() != buttonState) {
      ui.analyzeButton->setProperty("analysisState", buttonState);
      ui.analyzeButton->style()->unpolish(ui.analyzeButton);
      ui.analyzeButton->style()->polish(ui.analyzeButton);
      ui.analyzeButton->update();
    }
    ui.analyzeButton->setEnabled(buttonEnabled);
    ui.addCurrentPolarButton->setEnabled(
        !running && (currentOperatingPoint_.has_value() ||
                     currentSequence_.has_value()));
    ui.definitionsScrollArea->setEnabled(!running);
    if (analyzeAction_ != nullptr) {
      analyzeAction_->setEnabled(ready && !running);
    }
    if (cancelAction_ != nullptr) {
      cancelAction_->setEnabled(running);
    }
    refreshProgressBar();

    ui.geometryGroup->setTitle(QStringLiteral("Geometry"));
    if (geometryImportNotice_) {
      ui.geometryImportNoticeLabel->setText(QStringLiteral(
          "Clockwise point order detected and reversed to "
          "counter-clockwise."));
      ui.geometryImportNoticeLabel->setVisible(true);
    } else {
      ui.geometryImportNoticeLabel->clear();
      ui.geometryImportNoticeLabel->setVisible(false);
    }
    if (model_.panel().has_value()) {
      ui.panelingGroup->setTitle(
          QStringLiteral("Paneling: %1 panel points")
              .arg(static_cast<qulonglong>(model_.panel()->points.size())));
    } else {
      ui.panelingGroup->setTitle(QStringLiteral("Paneling: no panel"));
    }

    updateTargetControlState();

    if (state != lastState_) {
      lastState_ = state;
      Q_EMIT owner_->stateChanged(state);
    }
    if (ready != lastReady_) {
      lastReady_ = ready;
      Q_EMIT owner_->validationChanged(ready);
    }
  }

  XFoilAnalysisWidget* owner_{};
  Ui::XFoilAnalysisWidget ui;
  QButtonGroup* geometrySourceButtonGroup_{nullptr};
  GeometryTitleActivationFilter* nameFilter_{nullptr};
  GeometryDraftDiscardFilter* geometryDraftFilter_{nullptr};
  QStyle* geometryTitleStyle_{nullptr};
  QFrame* transferHost_{nullptr};
  QLabel* headerAirfoilName_{nullptr};
  QLabel* headerPoints_{nullptr};
  GuiDefinitionModel model_;
  GuiResultSelectionModel selectionModel_;
  GuiResultSummary summary_;
  QThread* thread_{nullptr};
  GuiAnalysisWorker* worker_{nullptr};
  GuiJobTracker tracker_;
  QAction* analyzeAction_{nullptr};
  QAction* cancelAction_{nullptr};
  std::shared_ptr<CancellationToken> activeToken_;
  std::optional<OperatingPointData> currentOperatingPoint_;
  std::optional<DetailedSequenceResult> currentSequence_;
  std::optional<GuiAnalysisRequest> currentAnalysisRequest_;
  std::vector<QString> analysisDiagnostics_;
  std::optional<double> progressFraction_;
  std::optional<Error> setupError_;
  AnalysisWorkflowViewOptions viewOptions_;
  GuiPolarManager polarManager_;
  QString polarManagerMessage_;
  QCustomPlot* cpPlotCanvas_{nullptr};
  QCustomPlot* airfoilPlotCanvas_{nullptr};
  bool syncingXAxis_{false};
  bool updatingPolarList_{false};
  AnalysisOutcome analysisOutcome_{AnalysisOutcome::none};
  QString analysisStatusText_{QStringLiteral("Idle")};
  QString analysisIterationText_;
  QString analysisCurrentPointText_;
  bool updatingControls_{false};
  bool geometryDraftDirty_{false};
  bool geometryDraftDiscardCheckPending_{false};
  bool geometryImportNotice_{false};
  bool workerReady_{false};
  bool shutdown_{false};
  XFoilGuiState lastState_{XFoilGuiState::empty};
  bool lastReady_{false};
};

XFoilAnalysisWidget::XFoilAnalysisWidget(QWidget* parent)
    : QWidget(parent), impl_(std::make_unique<Impl>(this)) {
  impl_->initialize();
}

XFoilAnalysisWidget::~XFoilAnalysisWidget() = default;

void XFoilAnalysisWidget::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  QTimer::singleShot(0, this,
                     [this]() { impl_->updateDefinitionHeightLimits(); });
}

Result<void> XFoilAnalysisWidget::setGeometry(
    const geometry::AirfoilGeometry& geometry) {
  return impl_->setGeometry(geometry);
}

Result<void> XFoilAnalysisWidget::applyImportedGeometry(
    const geometry::AirfoilGeometry& geometry, bool clockwiseReversed) {
  return impl_->applyImportedGeometry(geometry, clockwiseReversed);
}

void XFoilAnalysisWidget::cancelAirfoilImportRequest() {
  impl_->cancelAirfoilImportRequest();
}

Result<void> XFoilAnalysisWidget::setNaca(std::string_view designation) {
  return impl_->setNaca(designation, false);
}

Result<void> XFoilAnalysisWidget::setNacs(std::string_view designation) {
  return impl_->setNaca(designation, true);
}

void XFoilAnalysisWidget::setPanelingOptions(const PanelingOptions& options) {
  impl_->setPanelingOptions(options);
}

Result<SurfaceGeometry> XFoilAnalysisWidget::generatePanel(
    const PanelingOptions& options) {
  return impl_->generatePanel(options);
}

Result<void> XFoilAnalysisWidget::setConfiguration(
    const AnalysisConfig& configuration) {
  return impl_->setConfiguration(configuration);
}

void XFoilAnalysisWidget::setTarget(const AnalysisTarget& target) {
  impl_->setTarget(target);
}

void XFoilAnalysisWidget::setSequence(const AlphaSequence& sequence) {
  impl_->setSequence(sequence);
}

void XFoilAnalysisWidget::setClSequence(const LiftSequence& sequence) {
  impl_->setClSequence(sequence);
}

Result<void> XFoilAnalysisWidget::applySetup(const AnalysisWorkflowSetup& setup) {
  return impl_->applySetup(setup);
}

Result<void> XFoilAnalysisWidget::resetWorkflow() {
  return impl_->resetWorkflow();
}

void XFoilAnalysisWidget::setViewOptions(
    const AnalysisWorkflowViewOptions& options) {
  impl_->setViewOptions(options);
}

AnalysisWorkflowViewOptions XFoilAnalysisWidget::viewOptions() const {
  return impl_->viewOptions();
}

std::optional<AnalysisWorkflowSetup> XFoilAnalysisWidget::currentSetup() const {
  return impl_->currentSetup();
}

Result<std::uint64_t> XFoilAnalysisWidget::addComparisonPolar(
    const PolarData& polar) {
  return impl_->addComparisonPolar(polar, GuiPolarOrigin::imported);
}

Result<std::uint64_t> XFoilAnalysisWidget::addCurrentComparisonPolar() {
  return impl_->addCurrentAsComparison();
}

std::optional<PolarData> XFoilAnalysisWidget::currentPolar() const {
  return impl_->currentPolar();
}

std::optional<PolarData> XFoilAnalysisWidget::selectedComparisonPolar() const {
  return impl_->selectedComparisonPolar();
}

std::optional<PressureExportData> XFoilAnalysisWidget::selectedPressureExport() const {
  return impl_->selectedPressureExport();
}

std::optional<OperatingPointData>
XFoilAnalysisWidget::selectedOperatingPoint() const {
  return impl_->selectedOperatingPoint();
}

bool XFoilAnalysisWidget::hasCurrentCp() const noexcept {
  return impl_->hasCurrentCp();
}

bool XFoilAnalysisWidget::hasActivePlot() const noexcept {
  return impl_->hasActivePlot();
}

Result<std::string> XFoilAnalysisWidget::activePlotPng() const {
  return impl_->activePlotPng();
}

Result<std::string> XFoilAnalysisWidget::activePlotPdf() const {
  return impl_->activePlotPdf();
}

Result<std::string> XFoilAnalysisWidget::activePlotSvg() const {
  return impl_->activePlotSvg();
}

Result<std::string> XFoilAnalysisWidget::airfoilPlotPng() const {
  return impl_->airfoilPlotPng();
}

Result<std::string> XFoilAnalysisWidget::airfoilPlotPdf() const {
  return impl_->airfoilPlotPdf();
}

Result<std::string> XFoilAnalysisWidget::airfoilPlotSvg() const {
  return impl_->airfoilPlotSvg();
}

std::optional<geometry::AirfoilGeometry> XFoilAnalysisWidget::geometry() const {
  return impl_->geometry();
}

std::optional<SurfaceGeometry> XFoilAnalysisWidget::panelGeometry() const {
  return impl_->panelGeometry();
}

PanelingOptions XFoilAnalysisWidget::panelingOptions() const {
  return impl_->panelingOptions();
}

AnalysisConfig XFoilAnalysisWidget::configuration() const {
  return impl_->configuration();
}

AnalysisTarget XFoilAnalysisWidget::target() const {
  return impl_->target();
}

AlphaSequence XFoilAnalysisWidget::sequence() const {
  return impl_->sequence();
}

LiftSequence XFoilAnalysisWidget::clSequence() const {
  return impl_->clSequence();
}

XFoilGuiState XFoilAnalysisWidget::state() const {
  return impl_->state();
}

bool XFoilAnalysisWidget::isReadyToAnalyze() const {
  return impl_->isReadyToAnalyze();
}

void XFoilAnalysisWidget::analyze() {
  impl_->analyze();
}

void XFoilAnalysisWidget::cancel() {
  impl_->cancel();
}

bool XFoilAnalysisWidget::isRunning() const {
  return impl_->isRunning();
}

QAction* XFoilAnalysisWidget::analyzeAction() {
  return impl_->analyzeAction();
}

QAction* XFoilAnalysisWidget::cancelAction() {
  return impl_->cancelAction();
}

std::optional<OperatingPointData> XFoilAnalysisWidget::currentOperatingPoint() const {
  return impl_->currentOperatingPoint();
}

std::vector<OperatingPointData> XFoilAnalysisWidget::operatingPoints() const {
  return impl_->operatingPoints();
}

QWidget* XFoilAnalysisWidget::transferActionHost() const {
  return impl_->transferActionHost();
}

std::optional<DetailedSequenceResult> XFoilAnalysisWidget::currentSequence() const {
  return impl_->currentSequence();
}

}  // namespace xfoil::gui

// End: src/gui/XFoilAnalysisWidget.cpp
