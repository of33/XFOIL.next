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

// File: src/gui/XFoilInverseDesignWidget.cpp
// Embeddable Inverse Design shell. A single worker owns both canonical
// workspaces; the widget keeps owning snapshots and presents the Full
// Inverse controls plus the read-only Mixed-Inverse preview.

#include "xfoil/gui/XFoilInverseDesignWidget.h"

#include "xfoil/InverseCpConversion.h"

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QEvent>
#include <QFont>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMetaObject>
#include <QPushButton>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTabWidget>
#include <QThread>
#include <QVBoxLayout>

#include "FullCpDraftDialog.h"
#include "SelectedRegionCpDraftDialog.h"
#include "InverseDesignDialogs.h"
#include "model/FullCpDraft.h"
#include "model/SelectedRegionCpDraft.h"
#include "plots/GeometryDesignPlotView.h"
#include "plots/InverseCpPlotView.h"
#include "plots/InversePlotView.h"
#include "worker/GuiInverseDesignWorker.h"

namespace xfoil::gui {
namespace {

Error busyError() {
  return Error::make(ErrorCategory::invalidState, "gui.busy",
                     "Another inverse design job is active.", "inverse");
}

Error wrongThreadError() {
  return Error::make(ErrorCategory::invalidState, "gui.wrongThread",
                     "The inverse widget must be called from its GUI "
                     "thread.",
                     "inverse");
}

Error workerUnavailableError() {
  return Error::make(ErrorCategory::invalidState, "gui.workerUnavailable",
                     "The inverse design worker is not available.",
                     "inverse.worker");
}

Error workerFailureError() {
  return Error::make(ErrorCategory::internal, "gui.workerFailure",
                     "The inverse design worker did not return a result.",
                     "inverse.worker");
}

Error cpDraftActiveError() {
  return Error::make(ErrorCategory::invalidState, "gui.cpDraftActive",
                     "Finish or cancel the Full Cp draft first.",
                     "inverse");
}

QString geometryName(const geometry::AirfoilGeometry& geometry) {
  const std::string_view name = geometry.name();
  if (name.empty()) {
    return QStringLiteral("\u2014");
  }
  return QString::fromUtf8(name.data(), static_cast<int>(name.size()));
}

QString numberText(double value) {
  return QLocale().toString(value, 'g', 12);
}

bool parseNumber(const QString& text, double& value) {
  const QString trimmed = text.trimmed();
  if (trimmed.isEmpty()) {
    return false;
  }
  bool ok = false;
  value = QLocale::system().toDouble(trimmed, &ok);
  if (!ok) {
    value = QLocale::c().toDouble(trimmed, &ok);
  }
  return ok && std::isfinite(value);
}

QString stateText(const InverseWorkerSnapshot& snapshot) {
  if (!snapshot.hasGeometry) {
    return QStringLiteral("No airfoil");
  }
  if (snapshot.fullHasResult) {
    switch (snapshot.fullDiagnostics.status) {
      case InverseConvergenceStatus::converged:
        return QStringLiteral("Converged");
      case InverseConvergenceStatus::notConverged:
        return QStringLiteral("Not converged");
      case InverseConvergenceStatus::notRun:
        break;
    }
  }
  return snapshot.fullDirty ? QStringLiteral("Modified")
                            : QStringLiteral("Ready");
}

QString mixedStateText(const InverseWorkerSnapshot& snapshot) {
  if (!snapshot.hasGeometry) {
    return QStringLiteral("No airfoil");
  }
  if (snapshot.mixedHasResult) {
    switch (snapshot.mixedDiagnostics.status) {
      case InverseConvergenceStatus::converged:
        return QStringLiteral("Converged");
      case InverseConvergenceStatus::notConverged:
        return QStringLiteral("Not converged");
      case InverseConvergenceStatus::notRun:
        break;
    }
  }
  return snapshot.mixedDirty ? QStringLiteral("Modified")
                             : QStringLiteral("Ready");
}

QColor mixedStateColor(const InverseWorkerSnapshot& snapshot) {
  if (snapshot.mixedHasResult &&
      snapshot.mixedDiagnostics.status ==
          InverseConvergenceStatus::converged) {
    return QColor(27, 94, 32);
  }
  if (snapshot.mixedHasResult &&
      snapshot.mixedDiagnostics.status ==
          InverseConvergenceStatus::notConverged) {
    return QColor(176, 0, 32);
  }
  return QColor(75, 75, 75);
}

QColor stateColor(const InverseWorkerSnapshot& snapshot) {
  if (!snapshot.fullHasResult) {
    return QColor(75, 75, 75);
  }
  if (snapshot.fullDiagnostics.status ==
      InverseConvergenceStatus::converged) {
    return QColor(27, 94, 32);
  }
  if (snapshot.fullDiagnostics.status ==
      InverseConvergenceStatus::notConverged) {
    return QColor(176, 0, 32);
  }
  return QColor(75, 75, 75);
}

QFrame* makePanel(const QString& objectName, const QString& title,
                  QWidget* content, QWidget* parent,
                  QHBoxLayout** headerOut = nullptr) {
  auto* panel = new QFrame(parent);
  panel->setObjectName(objectName);
  panel->setFrameShape(QFrame::StyledPanel);
  panel->setStyleSheet(
      QStringLiteral("QFrame#%1 { background-color: #f4f4f4; "
                     "border: 1px solid #b8b8b8; }")
          .arg(objectName));

  auto* layout = new QVBoxLayout(panel);
  layout->setContentsMargins(4, 3, 4, 4);
  layout->setSpacing(2);
  auto* header = new QHBoxLayout();
  header->setContentsMargins(0, 0, 0, 0);
  header->setSpacing(6);
  auto* titleLabel = new QLabel(title, panel);
  QFont titleFont = titleLabel->font();
  titleFont.setBold(true);
  titleLabel->setFont(titleFont);
  titleLabel->setStyleSheet(QStringLiteral("border: 0;"));
  header->addWidget(titleLabel);
  header->addStretch(1);
  layout->addLayout(header);
  layout->addWidget(content, 1);
  if (headerOut != nullptr) {
    *headerOut = header;
  }
  return panel;
}

}  // namespace

namespace {

Result<InverseCpTarget> withExternalStagnationAnchor(
    const InverseCpTarget& target,
    const InverseCpStagnationAnchor& anchor) {
  return inverseCpTargetWithStagnationAnchor(target, anchor);
}
}  // namespace

class XFoilInverseDesignWidget::Impl {
 public:
  explicit Impl(XFoilInverseDesignWidget* owner) : owner_(owner) {}
  ~Impl() { shutdown(); }

  struct ModePage {
    QWidget* page{};
    QFrame* workspaceBar{};
    QFrame* transferHost{};
    QLabel* airfoilLabel{};
    QLabel* pointsLabel{};
    QLabel* stateLabel{};
    QPushButton* resetButton{};
    QCheckBox* showSourceCheck{};
    QComboBox* scaleModeCombo{};
    QLabel* geometryHint{};
    GeometryDesignPlotView* geometryView{};
    InversePlotView* distributionView{};
    InversePlotView* differenceView{};
    InverseCpPlotView* cpView{};
    InverseCpPlotView* cpDifferenceView{};
    QLabel* cpLegend{};
    QLabel* cpNotice{};
    QLabel* expertInputState{};
    QTabWidget* resultTabs{};
    QWidget* cpDesignPage{};
    QSplitter* cpDesignSplitter{};
    QSplitter* resultSplitter{};
    QSplitter* operationsPlotSplitter{};
    QSplitter* distributionsSplitter{};
    std::unique_ptr<InversePlotAxisLink> axisLink{};
    std::unique_ptr<InverseCpPlotAxisLink> cpAxisLink{};
    bool layoutNormalized{false};
  };

  struct FullControls {
    QFrame* panel{};
    QPushButton* editCpTarget{};
    QPushButton* editCpControlPoints{};
    QPushButton* applyCpTarget{};
    QPushButton* cancelCpEditing{};
    QPushButton* operatingSpec{};
    QPushButton* createCpFromAnalysis{};
    QFrame* targetPanel{};
    QFrame* mappingPanel{};
    QFrame* refinementPanel{};
    QPushButton* editTarget{};
    QPushButton* resetTarget{};
    QCheckBox* symmetry{};
    QCheckBox* slopeMatching{};
    QLineEdit* gapX{};
    QLineEdit* gapY{};
    QPushButton* applyGap{};
    QLineEdit* teAngle{};
    QPushButton* applyAngle{};
    QPushButton* setSegment{};
    QPushButton* clearSegment{};
    QPushButton* smooth{};
    QPushButton* filter{};
    QPushButton* execute{};
    QPushButton* perturb{};
    QPushButton* spectrum{};
    QPushButton* cancel{};
    QLabel* diagnostics{};
    QFrame* executePanel{};
    QWidget* executeSpacer{};
    QGridLayout* grid{};
  };

  struct MixedControls {
    QFrame* panel{};
    QFrame* targetPanel{};
    QFrame* segmentPanel{};
    QFrame* constraintsPanel{};
    QPushButton* editTarget{};
    QPushButton* resetTarget{};
    QPushButton* selectCpRegion{};
    QPushButton* setCpRegion{};
    QPushButton* editCpRegionPoints{};
    QPushButton* applyCpRegion{};
    QPushButton* cancelCpRegion{};
    QPushButton* resetCpTarget{};
    QPushButton* createCpFromAnalysis{};
    QPushButton* markSegment{};
    QPushButton* setSegment{};
    QPushButton* clearSegment{};
    QPushButton* smooth{};
    QCheckBox* slopeMatching{};
    QCheckBox* endpointCurvature{};
    QLineEdit* maxIterations{};
    QPushButton* execute{};
    QPushButton* restore{};
    QPushButton* cancel{};
    QLabel* diagnostics{};
    QFrame* executePanel{};
    QWidget* executeSpacer{};
    QGridLayout* grid{};
  };

  enum class JobKind { none, execute, perturb, mixedExecute };

  void build();
  void buildPage(ModePage& page, const QString& prefix,
                 const QString& distributionTitle, InverseDesignMode mode);
  void buildFullControls(QVBoxLayout* pageLayout);
  void buildMixedControls(QVBoxLayout* pageLayout);
  void startWorker();
  void shutdown();

  Result<void> applySetup(
      InverseDesignWorkflowSetup setup,
      const std::optional<InverseCpTarget>& fullInitialCpTarget =
          std::nullopt,
      const std::optional<InverseCpTarget>& selectedCpBasis = std::nullopt,
      bool analysisCpIsViscous = false);
  Result<void> resetMode(InverseDesignMode mode);
  void refreshAll(bool fit);
  void refreshFull(bool fit);
  void refreshMixed(bool fit);
  void alignModePlotRanges();
  void updateControls();
  void updateExpertPanelVisibility();
  void normalizeModePage(ModePage& page);
  void prepareModePageForShow(ModePage& page);
  [[nodiscard]] ModePage* modePageForWidget(QWidget* widget);
  [[nodiscard]] QWidget* transferActionHost() const {
    return mode_ == InverseDesignMode::fullInverse
               ? fullPage_.transferHost
               : mixedPage_.transferHost;
  }
  void updateCpLegend(ModePage& page, bool viscousTarget);
  void updateFullMappingDefaults();
  void startSelectedRegionPicking();
  void cancelSelectedRegionPicking();
  void handleSelectedRegionPick(InverseCpSide side, double xOverChord);
  void handleSelectedRegionAnchorMoved(InverseCpSide side,
                                       double xOverChord);
  void handleSelectedRegionFixedAnchorDrag(InverseCpSide side,
                                           double originalX,
                                           double xOverChord);
  void cancelSelectedRegionFixedAnchorDrag();
  void openSelectedRegionDialog();
  void startSelectedRegionDraft(
      const InverseCpRegion& requestedRegion,
      const MixedInverseCpRegionMapping& mapping);
  void cancelSelectedRegionDraft();
  void applySelectedRegionDraft();
  void openSelectedRegionControlPointDialog();
  void refreshSelectedRegionDraft(bool fit, bool hasSegment,
                                  double segmentLowerX,
                                  double segmentUpperX);
  void handleSelectedRegionAddNode(InverseCpSide side, double xOverChord);
  void handleSelectedRegionDeleteNode(InverseCpSide side,
                                      std::size_t index);
  void handleSelectedRegionDragStart(InverseCpSide side,
                                     std::size_t index);
  void handleSelectedRegionDragMove(double xOverChord,
                                    double pressureCoefficient);
  void handleSelectedRegionDragEnd();
  void handleSelectedRegionDragCancel();
  bool handleSelectedRegionUndoLastDrag();
  void clearSelectedRegionState();
  void clearExternalCpDraftState();
  Result<MixedInverseCpRegionMapping> resolveMixedCpRegion(
      const InverseCpRegion& region);
  Result<void> checkSelectedRegionSide(
      const InverseCpRegion& region) const;
  void startFullCpEditing();
  void cancelFullCpEditing();
  void applyFullCpTarget();
  void openFullCpControlPointDialog();
  void openFullOperatingDialog();
  void refreshFullCpDraft(bool fit);
  void handleCpAddNode(InverseCpSide side, double xOverChord);
  void handleCpDeleteNode(InverseCpSide side, std::size_t index);
  void handleCpDragStart(InverseCpSide side, std::size_t index);
  void handleCpDragMove(double xOverChord, double pressureCoefficient);
  void handleCpDragEnd();
  void handleCpDragCancel();
  bool handleCpUndoLastDrag();
  void setStatus(const QString& text, const QString& tooltip = {});
  void reportError(const Error& error);
  void reportWarning(const QString& message);
  void setMixedStatus(const QString& text,
                      const QString& tooltip = {});
  void reportMixedError(const Error& error);
  bool mixedIterationLimitValid() const;
  int mixedIterationLimit() const;

  void openTargetDialog();
  void openPerturbDialog();
  void openSegmentDialog();
  void openSpectrumDialog();
  void openMixedTargetDialog();
  void resetMixedTarget();
  void openMixedSegmentDialog();
  void clearMixedSegment();
  void smoothMixedSegment();
  void startMixedMark();
  void stopMixedMark();
  void cancelMixedMark();
  void onMixedPointSelected(std::size_t index);
  void startMixedExecute();
  void restoreMixed();
  void applyGap();
  void applyAngle();
  void startExecute();
  void startPerturb(const InversePerturbRequest& request);
  void cancelJob();
  void onJobProgress(qulonglong jobId, InverseJobProgress progress);
  void onJobFinished(qulonglong jobId, bool success, Error error,
                     InverseWorkerSnapshot snapshot);

  template <typename Function>
  auto invokeWorker(Function&& function)
      -> std::optional<std::decay_t<decltype(function())>> {
    using ResultType = std::decay_t<decltype(function())>;
    if (!workerReady_ || worker_ == nullptr || thread_ == nullptr ||
        !thread_->isRunning() ||
        QThread::currentThread() != owner_->thread()) {
      return std::nullopt;
    }
    std::optional<ResultType> result;
    const bool invoked = QMetaObject::invokeMethod(
        worker_, [&function, &result]() { result.emplace(function()); },
        Qt::BlockingQueuedConnection);
    if (!invoked) {
      return std::nullopt;
    }
    return result;
  }

  template <typename Function>
  Result<void> invokeSync(Function&& function) {
    if (QThread::currentThread() != owner_->thread()) {
      return Result<void>::fail(wrongThreadError());
    }
    if (busy_) {
      return Result<void>::fail(busyError());
    }
    if (!workerReady_) {
      return Result<void>::fail(workerUnavailableError());
    }
    auto result = invokeWorker(std::forward<Function>(function));
    if (!result.has_value()) {
      return Result<void>::fail(workerFailureError());
    }
    if (result->isErr()) {
      return Result<void>::fail(result->error());
    }
    snapshot_ = std::move(result->value());
    refreshAll(true);
    return Result<void>::ok();
  }

  template <typename Function>
  Result<void> runSync(Function&& function, const QString& successText) {
    const Result<void> result =
        invokeSync(std::forward<Function>(function));
    if (result.isErr()) {
      reportError(result.error());
      return result;
    }
    setStatus(successText);
    return Result<void>::ok();
  }

  template <typename Function>
  Result<void> runMixedSync(Function&& function,
                            const QString& successText) {
    const Result<void> result =
        invokeSync(std::forward<Function>(function));
    if (result.isErr()) {
      reportMixedError(result.error());
      return result;
    }
    setMixedStatus(successText);
    return Result<void>::ok();
  }

  XFoilInverseDesignWidget* owner_{};
  QTabWidget* modeTabs_{};
  ModePage fullPage_{};
  ModePage mixedPage_{};
  FullControls fullControls_{};
  MixedControls mixedControls_{};
  QThread* thread_{};
  GuiInverseDesignWorker* worker_{};
  bool workerReady_{false};
  bool shutdown_{false};
  bool busy_{false};
  bool cancelling_{false};
  JobKind activeJobKind_{JobKind::none};
  qulonglong lastJobId_{0};
  qulonglong activeJobId_{0};
  std::optional<InverseWorkerSnapshot> snapshot_;
  InverseDesignMode mode_{InverseDesignMode::fullInverse};
  bool showSource_{true};
  bool firstShow_{true};
  bool syncingOperationsSplit_{false};
  bool geometryRangesInitialized_{false};
  bool symmetryState_{false};
  bool slopeMatchingState_{false};
  InversePerturbRequest lastPerturb_{};
  bool mixedMarkActive_{false};
  std::optional<std::size_t> mixedMarkFirst_;
  std::unique_ptr<FullCpDraft> cpDraft_;
  bool cpEditing_{false};
  bool cpComparison_{false};
  std::optional<std::pair<InverseCpSide, std::size_t>> cpActiveNode_;
  struct CpDragUndo {
    InverseCpSide side{InverseCpSide::upper};
    std::size_t index{0};
    FullCpDraftNode node{};
  };
  FullCpDraftNode cpDragOriginal_{};
  InverseCpSide cpDragSide_{InverseCpSide::upper};
  std::size_t cpDragIndex_{0};
  bool cpDragActive_{false};
  std::optional<CpDragUndo> cpUndoDrag_;
  std::unique_ptr<SelectedRegionCpDraft> cpRegionDraft_;
  bool cpRegionEditing_{false};
  bool cpRegionComparison_{false};
  bool cpRegionPicking_{false};
  bool cpRegionHasFirst_{false};
  InverseCpSide cpRegionPickSide_{InverseCpSide::upper};
  double cpRegionPickFirstX_{};
  SelectedRegionCpNode cpRegionDragOriginal_{};
  std::size_t cpRegionDragIndex_{0};
  bool cpRegionDragActive_{false};
  struct CpRegionDragUndo {
    std::size_t index{0};
    SelectedRegionCpNode node{};
  };
  std::optional<CpRegionDragUndo> cpRegionUndo_;
  std::optional<InverseCpTarget> externalSelectedCpBasis_;
  QString externalSelectedCpBasisHint_;
  bool externalSelectedCpBasisViscous_{false};
  bool fullTargetFromViscousCp_{false};
  bool cpDraftFromExternal_{false};
};

void XFoilInverseDesignWidget::Impl::startWorker() {
  thread_ = new QThread(owner_);
  thread_->setObjectName(QStringLiteral("inverseWorkerThread"));
  worker_ = new GuiInverseDesignWorker();
  worker_->setObjectName(QStringLiteral("inverseDesignWorker"));
  worker_->moveToThread(thread_);
  qRegisterMetaType<InverseWorkerSnapshot>(
      "xfoil::gui::InverseWorkerSnapshot");
  qRegisterMetaType<InverseJobProgress>(
      "xfoil::gui::InverseJobProgress");
  QObject::connect(
      worker_, &GuiInverseDesignWorker::jobFinished, owner_,
      [this](qulonglong jobId, bool success, Error error,
             InverseWorkerSnapshot snapshot) {
        onJobFinished(jobId, success, std::move(error),
                      std::move(snapshot));
      },
      Qt::QueuedConnection);
  QObject::connect(
      worker_, &GuiInverseDesignWorker::jobProgress, owner_,
      [this](qulonglong jobId, InverseJobProgress progress) {
        onJobProgress(jobId, std::move(progress));
      },
      Qt::QueuedConnection);
  thread_->start();
  workerReady_ = true;
}

void XFoilInverseDesignWidget::Impl::shutdown() {
  if (shutdown_) {
    return;
  }
  shutdown_ = true;
  stopMixedMark();
  if (worker_ != nullptr && busy_) {
    worker_->requestCancellation();
  }
  if (thread_ != nullptr) {
    thread_->quit();
    thread_->wait();
  }
  if (worker_ != nullptr) {
    QObject::disconnect(worker_, nullptr, nullptr, nullptr);
    delete worker_;
    worker_ = nullptr;
  }
  delete thread_;
  thread_ = nullptr;
  workerReady_ = false;
}

void XFoilInverseDesignWidget::Impl::build() {
  startWorker();
  auto* root = new QVBoxLayout(owner_);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  modeTabs_ = new QTabWidget(owner_);
  modeTabs_->setObjectName(QStringLiteral("inverseModeTabs"));

  buildPage(fullPage_, QStringLiteral("fullInverse"),
            QStringLiteral("Current / Target Q"),
            InverseDesignMode::fullInverse);
  buildPage(mixedPage_, QStringLiteral("mixedInverse"),
            QStringLiteral("Current / Target Q"),
            InverseDesignMode::mixedInverse);

  const auto syncSplitter = [this](QSplitter* source, QSplitter* target) {
    QObject::connect(source, &QSplitter::splitterMoved, owner_,
                     [this, source, target](int, int) {
                       if (syncingOperationsSplit_ || target == nullptr) {
                         return;
                       }
                       syncingOperationsSplit_ = true;
                       target->setSizes(source->sizes());
                       syncingOperationsSplit_ = false;
                     });
  };
  syncSplitter(fullPage_.operationsPlotSplitter,
               mixedPage_.operationsPlotSplitter);
  syncSplitter(mixedPage_.operationsPlotSplitter,
               fullPage_.operationsPlotSplitter);

  modeTabs_->addTab(fullPage_.page,
                    QStringLiteral("Full cp-Distribution"));
  modeTabs_->addTab(mixedPage_.page,
                    QStringLiteral("Selected cp-Region"));
  modeTabs_->setTabToolTip(
      0, QStringLiteral("Full cp-Distribution \u2014 MDES"));
  modeTabs_->setTabToolTip(
      1, QStringLiteral("Selected cp-Region \u2014 QDES"));
  modeTabs_->setCurrentIndex(0);

  root->addWidget(modeTabs_);

  QObject::connect(modeTabs_, &QTabWidget::currentChanged, owner_,
                   [this](int index) {
                     if (cpRegionPicking_) {
                       cancelSelectedRegionPicking();
                     }
                     mode_ = index == 1 ? InverseDesignMode::mixedInverse
                                         : InverseDesignMode::fullInverse;
                     alignModePlotRanges();
                     Q_EMIT owner_->headerHostChanged();
                     normalizeModePage(mode_ == InverseDesignMode::mixedInverse
                                           ? mixedPage_
                                           : fullPage_);
                   });
  updateControls();
  updateExpertPanelVisibility();
}

void XFoilInverseDesignWidget::Impl::buildPage(
    ModePage& page, const QString& prefix,
    const QString& distributionTitle, InverseDesignMode mode) {
  page.page = new QWidget(owner_);
  auto* pageLayout = new QVBoxLayout(page.page);
  pageLayout->setContentsMargins(4, 4, 4, 4);
  pageLayout->setSpacing(4);

  auto* headerRow = new QWidget(page.page);
  headerRow->setObjectName(prefix + QStringLiteral("WorkspaceHeaderRow"));
  auto* headerLayout = new QHBoxLayout(headerRow);
  headerLayout->setContentsMargins(0, 0, 0, 0);
  headerLayout->setSpacing(4);

  page.workspaceBar = new QFrame(headerRow);
  const QString barName = prefix + QStringLiteral("WorkspaceBar");
  page.workspaceBar->setObjectName(barName);
  page.workspaceBar->setFrameShape(QFrame::StyledPanel);
  page.workspaceBar->setStyleSheet(
      QStringLiteral("QFrame#%1 { background-color: #f4f4f4; "
                     "border: 1px solid #b8b8b8; }")
          .arg(barName));
  page.workspaceBar->setFixedHeight(36);
  auto* barLayout = new QHBoxLayout(page.workspaceBar);
  barLayout->setContentsMargins(6, 4, 6, 4);
  barLayout->setSpacing(10);

  auto* airfoilTitle =
      new QLabel(QStringLiteral("Airfoil:"), page.workspaceBar);
  airfoilTitle->setStyleSheet(QStringLiteral("border: 0;"));
  barLayout->addWidget(airfoilTitle);
  page.airfoilLabel = new QLabel(QStringLiteral("\u2014"),
                                 page.workspaceBar);
  page.airfoilLabel->setObjectName(prefix +
                                   QStringLiteral("AirfoilLabel"));
  page.airfoilLabel->setStyleSheet(QStringLiteral("border: 0;"));
  QFont nameFont = page.airfoilLabel->font();
  nameFont.setBold(true);
  page.airfoilLabel->setFont(nameFont);
  barLayout->addWidget(page.airfoilLabel);

  barLayout->addStretch(1);

  auto* pointsTitle =
      new QLabel(QStringLiteral("Points:"), page.workspaceBar);
  pointsTitle->setStyleSheet(QStringLiteral("border: 0;"));
  barLayout->addWidget(pointsTitle);
  page.pointsLabel = new QLabel(QStringLiteral("\u2014"),
                                page.workspaceBar);
  page.pointsLabel->setObjectName(prefix + QStringLiteral("PointsLabel"));
  page.pointsLabel->setStyleSheet(QStringLiteral("border: 0;"));
  page.pointsLabel->setMinimumWidth(42);
  barLayout->addWidget(page.pointsLabel);

  auto* stateTitle =
      new QLabel(QStringLiteral("State:"), page.workspaceBar);
  stateTitle->setStyleSheet(QStringLiteral("border: 0;"));
  barLayout->addWidget(stateTitle);
  page.stateLabel = new QLabel(QStringLiteral("No airfoil"),
                               page.workspaceBar);
  page.stateLabel->setObjectName(prefix + QStringLiteral("StateLabel"));
  page.stateLabel->setStyleSheet(QStringLiteral("border: 0;"));
  barLayout->addWidget(page.stateLabel);

  barLayout->addStretch(1);

  page.resetButton =
      new QPushButton(QStringLiteral("Reset to source"),
                      page.workspaceBar);
  page.resetButton->setObjectName(prefix + QStringLiteral("ResetButton"));
  page.resetButton->setToolTip(
      QStringLiteral("Restore this inverse mode from the source."));
  page.resetButton->setEnabled(false);
  barLayout->addWidget(page.resetButton);

  page.showSourceCheck =
      new QCheckBox(QStringLiteral("Show source airfoil"),
                    page.workspaceBar);
  page.showSourceCheck->setObjectName(prefix +
                                      QStringLiteral("ShowSourceCheck"));
  page.showSourceCheck->setChecked(true);
  page.showSourceCheck->setToolTip(
      QStringLiteral("Show the unchanged source contour behind the "
                     "working airfoil."));
  barLayout->addWidget(page.showSourceCheck);

  page.scaleModeCombo = new QComboBox(page.workspaceBar);
  page.scaleModeCombo->setObjectName(prefix +
                                     QStringLiteral("ScaleModeCombo"));
  page.scaleModeCombo->addItem(QStringLiteral("Proportional"));
  page.scaleModeCombo->addItem(QStringLiteral("Maximum Y scale"));
  page.scaleModeCombo->setCurrentIndex(0);
  page.scaleModeCombo->setMinimumWidth(120);
  page.scaleModeCombo->setMaximumWidth(150);
  page.scaleModeCombo->setMaximumHeight(22);
  page.scaleModeCombo->setToolTip(
      QStringLiteral("Y-axis view: keep X and Y proportional, or maximize "
                     "the Y range for detail."));
  barLayout->addWidget(page.scaleModeCombo);
  headerLayout->addWidget(page.workspaceBar, 1);

  page.transferHost = new QFrame(headerRow);
  page.transferHost->setObjectName(prefix + QStringLiteral("TransferHost"));
  page.transferHost->setFrameShape(QFrame::StyledPanel);
  page.transferHost->setStyleSheet(
      QStringLiteral("QFrame#%1 { background-color: #f4f4f4; "
                     "border: 1px solid #b8b8b8; }")
          .arg(prefix + QStringLiteral("TransferHost")));
  page.transferHost->setFixedHeight(36);
  auto* transferLayout = new QHBoxLayout(page.transferHost);
  transferLayout->setContentsMargins(2, 0, 2, 0);
  transferLayout->setSpacing(2);
  headerLayout->addWidget(page.transferHost);

  pageLayout->addWidget(headerRow);

  page.operationsPlotSplitter = new QSplitter(Qt::Vertical, page.page);
  page.operationsPlotSplitter->setObjectName(
      prefix + QStringLiteral("OperationsPlotSplitter"));
  page.operationsPlotSplitter->setChildrenCollapsible(false);

  if (mode == InverseDesignMode::fullInverse) {
    buildFullControls(pageLayout);
  } else {
    buildMixedControls(pageLayout);
  }

  page.resultSplitter = new QSplitter(Qt::Horizontal, page.page);
  page.resultSplitter->setObjectName(prefix +
                                     QStringLiteral("ResultSplitter"));
  page.resultSplitter->setChildrenCollapsible(false);

  page.geometryView = new GeometryDesignPlotView(page.resultSplitter);
  page.geometryView->setObjectName(prefix + QStringLiteral("GeometryView"));
  page.geometryView->setFirstShowFitEnabled(false);
  QHBoxLayout* geometryHeader = nullptr;
  QWidget* geometryPanel = makePanel(
      prefix + QStringLiteral("GeometryPanel"), QStringLiteral("Geometry"),
      page.geometryView, page.resultSplitter, &geometryHeader);
  page.geometryHint =
      new QLabel(QStringLiteral("No inverse result"), geometryPanel);
  page.geometryHint->setObjectName(prefix + QStringLiteral("GeometryHint"));
  page.geometryHint->setStyleSheet(
      QStringLiteral("color: #666666; border: 0;"));
  QFont hintFont = page.geometryHint->font();
  hintFont.setItalic(true);
  page.geometryHint->setFont(hintFont);
  page.geometryHint->setVisible(false);
  geometryHeader->addWidget(page.geometryHint);
  page.resultSplitter->addWidget(geometryPanel);

  page.resultTabs = new QTabWidget(page.resultSplitter);
  page.resultTabs->setObjectName(prefix + QStringLiteral("ResultTabs"));
  page.resultTabs->setDocumentMode(true);

  page.cpDesignPage = new QWidget(page.resultTabs);
  auto* cpDesignLayout = new QVBoxLayout(page.cpDesignPage);
  cpDesignLayout->setContentsMargins(2, 2, 2, 2);
  cpDesignLayout->setSpacing(2);

  page.cpNotice = new QLabel(
      QStringLiteral("Compiled target differs from the last design input"),
      page.cpDesignPage);
  page.cpNotice->setObjectName(prefix + QStringLiteral("CpNotice"));
  page.cpNotice->setStyleSheet(
      QStringLiteral("color: #7a5b00; border: 0;"));
  QFont noticeFont = page.cpNotice->font();
  noticeFont.setItalic(true);
  page.cpNotice->setFont(noticeFont);
  page.cpNotice->setVisible(false);
  cpDesignLayout->addWidget(page.cpNotice);

  if (mode == InverseDesignMode::fullInverse) {
    auto* cpEditBar = new QWidget(page.cpDesignPage);
    auto* cpEditLayout = new QHBoxLayout(cpEditBar);
    cpEditLayout->setContentsMargins(0, 0, 0, 0);
    cpEditLayout->setSpacing(4);
    fullControls_.editCpTarget = new QPushButton(
        QStringLiteral("Edit Cp Target"), cpEditBar);
    fullControls_.editCpTarget->setObjectName(
        QStringLiteral("fullInverseEditCpTargetButton"));
    fullControls_.editCpTarget->setToolTip(
        QStringLiteral("Start a local additive Full Cp editing round."));
    fullControls_.editCpControlPoints = new QPushButton(
        QStringLiteral("Control points\u2026"), cpEditBar);
    fullControls_.editCpControlPoints->setObjectName(
        QStringLiteral("fullInverseEditCpControlPointsButton"));
    fullControls_.applyCpTarget = new QPushButton(
        QStringLiteral("Apply"), cpEditBar);
    fullControls_.applyCpTarget->setObjectName(
        QStringLiteral("fullInverseApplyCpTargetButton"));
    fullControls_.cancelCpEditing = new QPushButton(
        QStringLiteral("Cancel"), cpEditBar);
    fullControls_.cancelCpEditing->setObjectName(
        QStringLiteral("fullInverseCancelCpEditingButton"));
    fullControls_.operatingSpec = new QPushButton(
        QStringLiteral("Alpha / CL\u2026"), cpEditBar);
    fullControls_.operatingSpec->setObjectName(
        QStringLiteral("fullInverseOperatingSpecButton"));
    fullControls_.operatingSpec->setToolTip(
        QStringLiteral(
            "Set the design alpha or lift coefficient without leaving "
            "Cp Design."));
    fullControls_.createCpFromAnalysis = new QPushButton(
        QStringLiteral("Create Cp from different operating point…"),
        cpEditBar);
    fullControls_.createCpFromAnalysis->setObjectName(
        QStringLiteral("fullInverseCreateCpFromAnalysisButton"));
    fullControls_.createCpFromAnalysis->setToolTip(
        QStringLiteral("Load the selected Analysis Cp from a different "
                       "operating point as this draft's baseline."));
    cpEditLayout->addWidget(fullControls_.editCpTarget);
    cpEditLayout->addWidget(fullControls_.editCpControlPoints);
    cpEditLayout->addWidget(fullControls_.applyCpTarget);
    cpEditLayout->addWidget(fullControls_.cancelCpEditing);
    cpEditLayout->addWidget(fullControls_.createCpFromAnalysis);
    cpEditLayout->addStretch(1);
    cpEditLayout->addWidget(fullControls_.operatingSpec);
    cpDesignLayout->addWidget(cpEditBar);

    QObject::connect(fullControls_.editCpTarget, &QPushButton::clicked,
                     owner_, [this]() { startFullCpEditing(); });
    QObject::connect(fullControls_.editCpControlPoints,
                     &QPushButton::clicked, owner_,
                     [this]() { openFullCpControlPointDialog(); });
    QObject::connect(fullControls_.applyCpTarget,
                     &QPushButton::clicked, owner_,
                     [this]() { applyFullCpTarget(); });
    QObject::connect(fullControls_.cancelCpEditing,
                     &QPushButton::clicked, owner_,
                     [this]() { cancelFullCpEditing(); });
    QObject::connect(fullControls_.operatingSpec,
                     &QPushButton::clicked, owner_,
                     [this]() { openFullOperatingDialog(); });
    QObject::connect(fullControls_.createCpFromAnalysis,
                     &QPushButton::clicked, owner_, [this]() {
                       Q_EMIT owner_->createCpTargetFromAnalysisRequested();
                     });
  } else if (mode == InverseDesignMode::mixedInverse) {
    auto* cpEditBar = new QWidget(page.cpDesignPage);
    auto* cpEditLayout = new QHBoxLayout(cpEditBar);
    cpEditLayout->setContentsMargins(0, 0, 0, 0);
    cpEditLayout->setSpacing(4);
    mixedControls_.selectCpRegion = new QPushButton(
        QStringLiteral("Select Cp Region"), cpEditBar);
    mixedControls_.selectCpRegion->setObjectName(
        QStringLiteral("mixedInverseSelectCpRegionButton"));
    mixedControls_.selectCpRegion->setCheckable(true);
    mixedControls_.selectCpRegion->setToolTip(
        QStringLiteral("Pick the two x/c boundaries on one Cp surface."));
    mixedControls_.setCpRegion = new QPushButton(
        QStringLiteral("Set Cp Region…"), cpEditBar);
    mixedControls_.setCpRegion->setObjectName(
        QStringLiteral("mixedInverseSetCpRegionButton"));
    mixedControls_.editCpRegionPoints = new QPushButton(
        QStringLiteral("Control points…"), cpEditBar);
    mixedControls_.editCpRegionPoints->setObjectName(
        QStringLiteral("mixedInverseEditCpRegionPointsButton"));
    mixedControls_.applyCpRegion = new QPushButton(
        QStringLiteral("Apply Cp Region"), cpEditBar);
    mixedControls_.applyCpRegion->setObjectName(
        QStringLiteral("mixedInverseApplyCpRegionButton"));
    mixedControls_.cancelCpRegion = new QPushButton(
        QStringLiteral("Cancel"), cpEditBar);
    mixedControls_.cancelCpRegion->setObjectName(
        QStringLiteral("mixedInverseCancelCpRegionButton"));
    mixedControls_.resetCpTarget = new QPushButton(
        QStringLiteral("Reset target and release side"), cpEditBar);
    mixedControls_.resetCpTarget->setObjectName(
        QStringLiteral("mixedInverseResetCpTargetButton"));
    mixedControls_.resetCpTarget->setToolTip(
        QStringLiteral("Set the target to the current Cp, remove the applied "
                       "region and unlock the other side."));
    mixedControls_.createCpFromAnalysis = new QPushButton(
        QStringLiteral("Create Cp from different operating point…"),
        cpEditBar);
    mixedControls_.createCpFromAnalysis->setObjectName(
        QStringLiteral("mixedInverseCreateCpFromAnalysisButton"));
    mixedControls_.createCpFromAnalysis->setToolTip(
        QStringLiteral("Load the selected Analysis Cp from a different "
                       "operating point as the local region editing basis."));
    cpEditLayout->addWidget(mixedControls_.selectCpRegion);
    cpEditLayout->addWidget(mixedControls_.setCpRegion);
    cpEditLayout->addWidget(mixedControls_.editCpRegionPoints);
    cpEditLayout->addWidget(mixedControls_.applyCpRegion);
    cpEditLayout->addWidget(mixedControls_.cancelCpRegion);
    cpEditLayout->addWidget(mixedControls_.createCpFromAnalysis);
    cpEditLayout->addStretch(1);
    cpEditLayout->addWidget(mixedControls_.resetCpTarget);
    cpDesignLayout->addWidget(cpEditBar);

    QObject::connect(
        mixedControls_.selectCpRegion, &QPushButton::clicked, owner_,
        [this]() { startSelectedRegionPicking(); });
    QObject::connect(mixedControls_.setCpRegion,
                     &QPushButton::clicked, owner_,
                     [this]() { openSelectedRegionDialog(); });
    QObject::connect(mixedControls_.editCpRegionPoints,
                     &QPushButton::clicked, owner_,
                     [this]() { openSelectedRegionControlPointDialog(); });
    QObject::connect(mixedControls_.applyCpRegion,
                     &QPushButton::clicked, owner_,
                     [this]() { applySelectedRegionDraft(); });
    QObject::connect(mixedControls_.cancelCpRegion,
                     &QPushButton::clicked, owner_,
                     [this]() { cancelSelectedRegionDraft(); });
    QObject::connect(mixedControls_.resetCpTarget,
                     &QPushButton::clicked, owner_,
                     [this]() { resetMixedTarget(); });
    QObject::connect(mixedControls_.createCpFromAnalysis,
                     &QPushButton::clicked, owner_, [this]() {
                       Q_EMIT owner_->createCpTargetFromAnalysisRequested();
                     });
  }

  page.cpDesignSplitter = new QSplitter(Qt::Vertical, page.cpDesignPage);
  page.cpDesignSplitter->setObjectName(prefix +
                                       QStringLiteral("CpDesignSplitter"));
  page.cpDesignSplitter->setChildrenCollapsible(false);

  page.cpView = new InverseCpPlotView(
      InverseCpPlotView::Kind::distribution, page.cpDesignSplitter);
  page.cpView->setObjectName(prefix + QStringLiteral("CpView"));
  page.cpView->setFirstShowFitEnabled(false);
  if (mode == InverseDesignMode::fullInverse) {
    page.cpView->setAddNodeCallback(
        [this](InverseCpSide side, double x) { handleCpAddNode(side, x); });
    page.cpView->setDeleteNodeCallback(
        [this](InverseCpSide side, std::size_t index) {
          handleCpDeleteNode(side, index);
        });
    page.cpView->setDragStartCallback(
        [this](InverseCpSide side, std::size_t index) {
          handleCpDragStart(side, index);
        });
    page.cpView->setDragMoveCallback(
        [this](double x, double cp) { handleCpDragMove(x, cp); });
    page.cpView->setDragEndCallback([this]() { handleCpDragEnd(); });
    page.cpView->setDragCancelCallback(
        [this]() { handleCpDragCancel(); });
    page.cpView->setDragUndoCallback(
        [this]() { return handleCpUndoLastDrag(); });
  } else if (mode == InverseDesignMode::mixedInverse) {
    page.cpView->setRegionPickCallback(
        [this](InverseCpSide side, double x) {
          handleSelectedRegionPick(side, x);
        });
    page.cpView->setRegionCancelCallback([this]() {
      cancelSelectedRegionPicking();
      setMixedStatus(QStringLiteral("Cp region selection cancelled"));
    });
    page.cpView->setRegionAnchorCallback(
        [this](InverseCpSide side, double x) {
          handleSelectedRegionAnchorMoved(side, x);
        });
    page.cpView->setFixedAnchorDragCallback(
        [this](InverseCpSide side, double originalX, double x) {
          handleSelectedRegionFixedAnchorDrag(side, originalX, x);
        });
    page.cpView->setFixedAnchorDragCancelCallback(
        [this]() { cancelSelectedRegionFixedAnchorDrag(); });
    page.cpView->setAddNodeCallback(
        [this](InverseCpSide side, double x) {
          handleSelectedRegionAddNode(side, x);
        });
    page.cpView->setDeleteNodeCallback(
        [this](InverseCpSide side, std::size_t index) {
          handleSelectedRegionDeleteNode(side, index);
        });
    page.cpView->setDragStartCallback(
        [this](InverseCpSide side, std::size_t index) {
          handleSelectedRegionDragStart(side, index);
        });
    page.cpView->setDragMoveCallback(
        [this](double x, double cp) {
          handleSelectedRegionDragMove(x, cp);
        });
    page.cpView->setDragEndCallback(
        [this]() { handleSelectedRegionDragEnd(); });
    page.cpView->setDragCancelCallback(
        [this]() { handleSelectedRegionDragCancel(); });
    page.cpView->setDragUndoCallback(
        [this]() { return handleSelectedRegionUndoLastDrag(); });
  }
  QHBoxLayout* cpHeader = nullptr;
  QWidget* cpPanel = makePanel(
      prefix + QStringLiteral("CpPanel"),
      QStringLiteral("Current / Target Cp"), page.cpView,
      page.cpDesignSplitter, &cpHeader);
  auto* cpLegend = new QLabel(
      QStringLiteral(
          "<span style='color:#c0392b'>\u25a0</span> Upper"
          "&nbsp;&nbsp;"
          "<span style='color:#1c548c'>\u25a0</span> Lower"
          "&nbsp;&nbsp; solid = Current&nbsp; dashed = Target"),
      cpPanel);
  cpLegend->setObjectName(prefix + QStringLiteral("CpLegend"));
  cpLegend->setTextFormat(Qt::RichText);
  page.cpLegend = cpLegend;
  cpHeader->addWidget(cpLegend);
  updateCpLegend(page, false);

  page.cpDifferenceView = new InverseCpPlotView(
      InverseCpPlotView::Kind::difference, page.cpDesignSplitter);
  page.cpDifferenceView->setObjectName(
      prefix + QStringLiteral("CpDifferenceView"));
  page.cpDifferenceView->setFirstShowFitEnabled(false);
  QWidget* cpDifferencePanel = makePanel(
      prefix + QStringLiteral("CpDifferencePanel"),
      QStringLiteral("Cp Difference (Target - Current)"),
      page.cpDifferenceView, page.cpDesignSplitter);

  page.cpDesignSplitter->addWidget(cpPanel);
  page.cpDesignSplitter->addWidget(cpDifferencePanel);
  page.cpDesignSplitter->setStretchFactor(0, 67);
  page.cpDesignSplitter->setStretchFactor(1, 33);
  page.cpDesignSplitter->setSizes({660, 330});
  cpDesignLayout->addWidget(page.cpDesignSplitter, 1);
  page.resultTabs->addTab(page.cpDesignPage, QStringLiteral("Cp Design"));

  auto* expertPage = new QWidget(page.resultTabs);
  auto* expertLayout = new QVBoxLayout(expertPage);
  expertLayout->setContentsMargins(2, 2, 2, 2);
  expertLayout->setSpacing(2);
  page.expertInputState =
      new QLabel(QStringLiteral("Design input: active"), expertPage);
  page.expertInputState->setObjectName(
      prefix + QStringLiteral("ExpertInputState"));
  page.expertInputState->setStyleSheet(
      QStringLiteral("color: #4b4b4b; border: 0;"));
  expertLayout->addWidget(page.expertInputState);

  page.distributionsSplitter =
      new QSplitter(Qt::Vertical, expertPage);
  page.distributionsSplitter->setObjectName(
      prefix + QStringLiteral("DistributionsSplitter"));
  page.distributionsSplitter->setChildrenCollapsible(false);

  page.distributionView = new InversePlotView(
      InversePlotView::Kind::distribution, page.distributionsSplitter);
  page.distributionView->setObjectName(prefix +
                                       QStringLiteral("DistributionView"));
  page.distributionView->setFirstShowFitEnabled(false);
  QHBoxLayout* distributionHeader = nullptr;
  QWidget* distributionPanel = makePanel(
      prefix + QStringLiteral("DistributionPanel"), distributionTitle,
      page.distributionView, page.distributionsSplitter,
      &distributionHeader);
  auto* legend = new QLabel(
      QStringLiteral(
          "<span style='color:#204e79'>\u25a0</span> Current"
          "&nbsp;&nbsp;&nbsp;"
          "<span style='color:#d55e00'>\u25a0</span> Target"),
      distributionPanel);
  legend->setObjectName(prefix + QStringLiteral("DistributionLegend"));
  legend->setTextFormat(Qt::RichText);
  legend->setStyleSheet(QStringLiteral("color: #4b4b4b; border: 0;"));
  distributionHeader->addWidget(legend);

  page.differenceView = new InversePlotView(
      InversePlotView::Kind::difference, page.distributionsSplitter);
  page.differenceView->setObjectName(prefix +
                                     QStringLiteral("DifferenceView"));
  page.differenceView->setFirstShowFitEnabled(false);
  QWidget* differencePanel = makePanel(
      prefix + QStringLiteral("DifferencePanel"),
      QStringLiteral("Target Q - Current Q"),
      page.differenceView, page.distributionsSplitter);

  page.distributionsSplitter->addWidget(distributionPanel);
  page.distributionsSplitter->addWidget(differencePanel);
  page.distributionsSplitter->setStretchFactor(0, 3);
  page.distributionsSplitter->setStretchFactor(1, 2);
  page.distributionsSplitter->setSizes({260, 180});
  expertLayout->addWidget(page.distributionsSplitter, 1);
  page.resultTabs->addTab(expertPage, QStringLiteral("Expert"));
  page.resultTabs->setCurrentIndex(0);
  QObject::connect(page.resultTabs, &QTabWidget::currentChanged, owner_,
                   [this](int) { updateExpertPanelVisibility(); });

  page.resultSplitter->addWidget(page.resultTabs);
  page.resultSplitter->setStretchFactor(0, 40);
  page.resultSplitter->setStretchFactor(1, 60);
  page.resultSplitter->setSizes({400, 600});

  page.operationsPlotSplitter->addWidget(page.resultSplitter);
  page.operationsPlotSplitter->setStretchFactor(0, 0);
  page.operationsPlotSplitter->setStretchFactor(1, 1);
  pageLayout->addWidget(page.operationsPlotSplitter, 1);

  page.cpAxisLink = std::make_unique<InverseCpPlotAxisLink>(
      page.cpView, page.cpDifferenceView);
  page.axisLink = std::make_unique<InversePlotAxisLink>(
      page.distributionView, page.differenceView);

  page.geometryView->setScaleMode(
      GeometryDesignPlotView::ScaleMode::proportional);
  QObject::connect(
      page.scaleModeCombo,
      QOverload<int>::of(&QComboBox::currentIndexChanged), owner_,
      [view = page.geometryView](int index) {
        view->setScaleMode(
            index == 0
                ? GeometryDesignPlotView::ScaleMode::proportional
                : GeometryDesignPlotView::ScaleMode::maximizeY);
      });

  if (mode == InverseDesignMode::mixedInverse) {
    page.distributionView->setPointSelectionCallback(
        [this](std::size_t index) { onMixedPointSelected(index); });
    page.distributionView->setSelectionCancelledCallback(
        [this]() { cancelMixedMark(); });
  }

  QObject::connect(page.showSourceCheck, &QCheckBox::toggled, owner_,
                   [this](bool checked) {
                     owner_->setShowSourceAirfoil(checked);
                   });
  QObject::connect(page.resetButton, &QPushButton::clicked, owner_,
                   [this, mode]() { (void)resetMode(mode); });

  // QTabWidget shows and paints a page before it emits currentChanged.
  // The Show event is the last point to prepare the page before that
  // first paint, so the header host and the result split are already
  // laid out when the page appears.
  page.page->installEventFilter(owner_);
}

void XFoilInverseDesignWidget::Impl::buildFullControls(
    QVBoxLayout* pageLayout) {
  auto* controls = new QWidget(fullPage_.page);
  controls->setObjectName(QStringLiteral("fullInverseControls"));
  auto* grid = new QGridLayout(controls);
  grid->setContentsMargins(0, 0, 0, 0);
  grid->setHorizontalSpacing(4);
  grid->setVerticalSpacing(4);
  grid->setColumnStretch(0, 1);
  grid->setColumnStretch(1, 1);
  fullControls_.grid = grid;

  auto* targetContent = new QWidget(controls);
  auto* targetLayout = new QHBoxLayout(targetContent);
  targetLayout->setContentsMargins(2, 0, 2, 0);
  targetLayout->setSpacing(4);
  fullControls_.editTarget =
      new QPushButton(QStringLiteral("Edit target Q\u2026"),
                      targetContent);
  fullControls_.editTarget->setObjectName(
      QStringLiteral("fullInverseEditTargetButton"));
  fullControls_.resetTarget = new QPushButton(
      QStringLiteral("Reset target to current Q"), targetContent);
  fullControls_.resetTarget->setObjectName(
      QStringLiteral("fullInverseResetTargetButton"));
  targetLayout->addWidget(fullControls_.editTarget);
  targetLayout->addWidget(fullControls_.resetTarget);
  targetLayout->addStretch(1);
  fullControls_.targetPanel = makePanel(
      QStringLiteral("fullInverseTargetPanel"), QStringLiteral("Target Q"),
      targetContent, controls);
  grid->addWidget(fullControls_.targetPanel, 0, 0);

  auto* mappingContent = new QWidget(controls);
  auto* mapping = new QGridLayout(mappingContent);
  mapping->setContentsMargins(2, 0, 2, 0);
  mapping->setHorizontalSpacing(4);
  mapping->setVerticalSpacing(2);
  fullControls_.symmetry =
      new QCheckBox(QStringLiteral("Symmetry"), mappingContent);
  fullControls_.symmetry->setObjectName(
      QStringLiteral("fullInverseSymmetryCheck"));
  fullControls_.symmetry->setToolTip(
      QStringLiteral("Force the target mapping symmetry (SYMM)."));
  fullControls_.slopeMatching =
      new QCheckBox(QStringLiteral("Slope matching"), mappingContent);
  fullControls_.slopeMatching->setObjectName(
      QStringLiteral("fullInverseSlopeMatchingCheck"));
  fullControls_.slopeMatching->setToolTip(
      QStringLiteral("Match the target-segment endpoint slopes (SLOP)."));
  mapping->addWidget(fullControls_.symmetry, 0, 0);
  mapping->addWidget(fullControls_.slopeMatching, 0, 1);
  mapping->addWidget(new QLabel(QStringLiteral("TE gap X"), mappingContent),
                     1, 0);
  fullControls_.gapX = new QLineEdit(QStringLiteral("0"),
                                     mappingContent);
  fullControls_.gapX->setObjectName(QStringLiteral("fullInverseGapXEdit"));
  fullControls_.gapX->setMaximumWidth(70);
  mapping->addWidget(fullControls_.gapX, 1, 1);
  mapping->addWidget(new QLabel(QStringLiteral("Y"), mappingContent),
                     1, 2);
  fullControls_.gapY = new QLineEdit(QStringLiteral("0"),
                                     mappingContent);
  fullControls_.gapY->setObjectName(QStringLiteral("fullInverseGapYEdit"));
  fullControls_.gapY->setMaximumWidth(70);
  mapping->addWidget(fullControls_.gapY, 1, 3);
  fullControls_.applyGap =
      new QPushButton(QStringLiteral("Apply gap"), mappingContent);
  fullControls_.applyGap->setObjectName(
      QStringLiteral("fullInverseApplyGapButton"));
  mapping->addWidget(fullControls_.applyGap, 1, 4);
  mapping->addWidget(new QLabel(QStringLiteral("TE angle [deg]"),
                                mappingContent),
                     2, 0);
  fullControls_.teAngle = new QLineEdit(QStringLiteral("0"),
                                        mappingContent);
  fullControls_.teAngle->setObjectName(
      QStringLiteral("fullInverseTeAngleEdit"));
  fullControls_.teAngle->setMaximumWidth(70);
  mapping->addWidget(fullControls_.teAngle, 2, 1);
  fullControls_.applyAngle =
      new QPushButton(QStringLiteral("Apply angle"), mappingContent);
  fullControls_.applyAngle->setObjectName(
      QStringLiteral("fullInverseApplyAngleButton"));
  mapping->addWidget(fullControls_.applyAngle, 2, 2, 1, 3);
  fullControls_.mappingPanel = makePanel(
      QStringLiteral("fullInverseMappingPanel"), QStringLiteral("Mapping"),
      mappingContent, controls);
  grid->addWidget(fullControls_.mappingPanel, 0, 1);

  auto* refinementContent = new QWidget(controls);
  auto* refinement = new QGridLayout(refinementContent);
  refinement->setContentsMargins(2, 0, 2, 0);
  refinement->setHorizontalSpacing(4);
  refinement->setVerticalSpacing(2);
  fullControls_.setSegment = new QPushButton(
      QStringLiteral("Set smoothing segment\u2026"), refinementContent);
  fullControls_.setSegment->setObjectName(
      QStringLiteral("fullInverseSetSegmentButton"));
  fullControls_.clearSegment = new QPushButton(
      QStringLiteral("Clear segment"), refinementContent);
  fullControls_.clearSegment->setObjectName(
      QStringLiteral("fullInverseClearSegmentButton"));
  fullControls_.smooth = new QPushButton(
      QStringLiteral("Smooth target segment"), refinementContent);
  fullControls_.smooth->setObjectName(
      QStringLiteral("fullInverseSmoothButton"));
  fullControls_.filter = new QPushButton(
      QStringLiteral("Apply target filter"), refinementContent);
  fullControls_.filter->setObjectName(
      QStringLiteral("fullInverseFilterButton"));
  refinement->addWidget(fullControls_.setSegment, 0, 0);
  refinement->addWidget(fullControls_.clearSegment, 0, 1);
  refinement->addWidget(fullControls_.smooth, 1, 0);
  refinement->addWidget(fullControls_.filter, 1, 1);
  fullControls_.refinementPanel = makePanel(
      QStringLiteral("fullInverseRefinementPanel"),
      QStringLiteral("Refinement"), refinementContent, controls);
  grid->addWidget(fullControls_.refinementPanel, 1, 0);

  auto* executeContent = new QWidget(controls);
  auto* execute = new QGridLayout(executeContent);
  execute->setContentsMargins(2, 0, 2, 0);
  execute->setHorizontalSpacing(4);
  execute->setVerticalSpacing(2);
  fullControls_.execute = new QPushButton(
      QStringLiteral("Execute Full Inverse"), executeContent);
  fullControls_.execute->setObjectName(
      QStringLiteral("fullInverseExecuteButton"));
  fullControls_.perturb = new QPushButton(
      QStringLiteral("Perturb and Execute\u2026"), executeContent);
  fullControls_.perturb->setObjectName(
      QStringLiteral("fullInversePerturbButton"));
  fullControls_.spectrum = new QPushButton(
      QStringLiteral("Coefficient overview\u2026"), executeContent);
  fullControls_.spectrum->setObjectName(
      QStringLiteral("fullInverseSpectrumButton"));
  fullControls_.cancel =
      new QPushButton(QStringLiteral("Cancel"), executeContent);
  fullControls_.cancel->setObjectName(
      QStringLiteral("fullInverseCancelButton"));
  fullControls_.cancel->setVisible(false);
  fullControls_.diagnostics = new QLabel(executeContent);
  fullControls_.diagnostics->setObjectName(
      QStringLiteral("fullInverseDiagnosticsLabel"));
  fullControls_.diagnostics->setStyleSheet(
      QStringLiteral("color: #4b4b4b;"));
  execute->addWidget(fullControls_.execute, 0, 0);
  execute->addWidget(fullControls_.perturb, 0, 1);
  execute->addWidget(fullControls_.spectrum, 0, 2);
  execute->addWidget(fullControls_.cancel, 1, 0);
  execute->addWidget(fullControls_.diagnostics, 1, 1, 1, 2);
  fullControls_.executePanel =
      makePanel(QStringLiteral("fullInverseExecutePanel"),
                QStringLiteral("Execute"), executeContent, controls);
  fullControls_.executeSpacer = new QWidget(controls);
  fullControls_.executeSpacer->setObjectName(
      QStringLiteral("fullInverseExecuteSpacer"));
  fullControls_.executeSpacer->setSizePolicy(QSizePolicy::Expanding,
                                             QSizePolicy::Preferred);
  fullControls_.executeSpacer->hide();
  grid->addWidget(fullControls_.executeSpacer, 0, 1);
  grid->addWidget(fullControls_.executePanel, 1, 1);

  (void)pageLayout;
  fullPage_.operationsPlotSplitter->addWidget(controls);
  fullPage_.operationsPlotSplitter->setStretchFactor(0, 0);
  fullPage_.operationsPlotSplitter->setStretchFactor(1, 1);

  QObject::connect(fullControls_.editTarget, &QPushButton::clicked,
                   owner_, [this]() { openTargetDialog(); });
  QObject::connect(fullControls_.resetTarget, &QPushButton::clicked,
                   owner_, [this]() {
                     const Result<void> result = runSync(
                         [this]() {
                           return worker_->resetFullTargetToCurrent();
                         },
                         QStringLiteral("Applied"));
                     if (result.isErr()) {
                       updateControls();
                     }
                   });
  QObject::connect(fullControls_.symmetry, &QCheckBox::toggled, owner_,
                   [this](bool checked) {
                     const bool previous = symmetryState_;
                     const Result<void> result = runSync(
                         [this, checked]() {
                           return worker_->setFullSymmetry(checked);
                         },
                         QStringLiteral("Applied"));
                     if (result.isErr()) {
                       QSignalBlocker blocker(fullControls_.symmetry);
                       fullControls_.symmetry->setChecked(previous);
                     } else {
                       symmetryState_ = checked;
                     }
                   });
  QObject::connect(fullControls_.slopeMatching, &QCheckBox::toggled,
                   owner_, [this](bool checked) {
                     const bool previous = slopeMatchingState_;
                     const Result<void> result = runSync(
                         [this, checked]() {
                           return worker_->setFullSlopeMatching(checked);
                         },
                         QStringLiteral("Applied"));
                     if (result.isErr()) {
                       QSignalBlocker blocker(
                           fullControls_.slopeMatching);
                       fullControls_.slopeMatching->setChecked(previous);
                     } else {
                       slopeMatchingState_ = checked;
                     }
                   });
  QObject::connect(fullControls_.applyGap, &QPushButton::clicked, owner_,
                   [this]() { applyGap(); });
  QObject::connect(fullControls_.applyAngle, &QPushButton::clicked,
                   owner_, [this]() { applyAngle(); });
  QObject::connect(fullControls_.setSegment, &QPushButton::clicked,
                   owner_, [this]() { openSegmentDialog(); });
  QObject::connect(fullControls_.clearSegment, &QPushButton::clicked,
                   owner_, [this]() {
                     (void)runSync(
                         [this]() {
                           return worker_->clearFullTargetSegment();
                         },
                         QStringLiteral("Applied"));
                   });
  QObject::connect(fullControls_.smooth, &QPushButton::clicked, owner_,
                   [this]() {
                     (void)runSync(
                         [this]() {
                           return worker_->smoothFullTargetSegment();
                         },
                         QStringLiteral("Applied"));
                   });
  QObject::connect(fullControls_.filter, &QPushButton::clicked, owner_,
                   [this]() {
                     (void)runSync(
                         [this]() {
                           return worker_->applyFullTargetFilter();
                         },
                         QStringLiteral("Applied"));
                   });
  QObject::connect(fullControls_.execute, &QPushButton::clicked, owner_,
                   [this]() { startExecute(); });
  QObject::connect(fullControls_.perturb, &QPushButton::clicked, owner_,
                   [this]() { openPerturbDialog(); });
  QObject::connect(fullControls_.spectrum, &QPushButton::clicked,
                   owner_, [this]() { openSpectrumDialog(); });
  QObject::connect(fullControls_.cancel, &QPushButton::clicked, owner_,
                   [this]() { cancelJob(); });
}

void XFoilInverseDesignWidget::Impl::buildMixedControls(
    QVBoxLayout* pageLayout) {
  auto* controls = new QWidget(mixedPage_.page);
  controls->setObjectName(QStringLiteral("mixedInverseControls"));
  auto* grid = new QGridLayout(controls);
  grid->setContentsMargins(0, 0, 0, 0);
  grid->setHorizontalSpacing(4);
  grid->setVerticalSpacing(4);
  grid->setColumnStretch(0, 1);
  grid->setColumnStretch(1, 1);
  mixedControls_.grid = grid;

  auto* targetContent = new QWidget(controls);
  auto* targetLayout = new QHBoxLayout(targetContent);
  targetLayout->setContentsMargins(2, 0, 2, 0);
  targetLayout->setSpacing(4);
  mixedControls_.editTarget =
      new QPushButton(QStringLiteral("Edit target Q\u2026"),
                      targetContent);
  mixedControls_.editTarget->setObjectName(
      QStringLiteral("mixedInverseEditTargetButton"));
  mixedControls_.resetTarget = new QPushButton(
      QStringLiteral("Reset target to current Q"), targetContent);
  mixedControls_.resetTarget->setObjectName(
      QStringLiteral("mixedInverseResetTargetButton"));
  targetLayout->addWidget(mixedControls_.editTarget);
  targetLayout->addWidget(mixedControls_.resetTarget);
  targetLayout->addStretch(1);
  mixedControls_.targetPanel = makePanel(
      QStringLiteral("mixedInverseTargetPanel"), QStringLiteral("Target Q"),
      targetContent, controls);
  grid->addWidget(mixedControls_.targetPanel, 0, 0);

  auto* segmentContent = new QWidget(controls);
  auto* segment = new QGridLayout(segmentContent);
  segment->setContentsMargins(2, 0, 2, 0);
  segment->setHorizontalSpacing(4);
  segment->setVerticalSpacing(2);
  mixedControls_.markSegment = new QPushButton(
      QStringLiteral("Mark target segment"), segmentContent);
  mixedControls_.markSegment->setObjectName(
      QStringLiteral("mixedInverseMarkSegmentButton"));
  mixedControls_.markSegment->setCheckable(true);
  mixedControls_.markSegment->setToolTip(
      QStringLiteral("Select the first and second target-Q support points "
                     "in the Q plot."));
  mixedControls_.setSegment = new QPushButton(
      QStringLiteral("Set segment by index\u2026"), segmentContent);
  mixedControls_.setSegment->setObjectName(
      QStringLiteral("mixedInverseSetSegmentButton"));
  mixedControls_.clearSegment = new QPushButton(
      QStringLiteral("Clear segment"), segmentContent);
  mixedControls_.clearSegment->setObjectName(
      QStringLiteral("mixedInverseClearSegmentButton"));
  mixedControls_.smooth = new QPushButton(
      QStringLiteral("Smooth target segment"), segmentContent);
  mixedControls_.smooth->setObjectName(
      QStringLiteral("mixedInverseSmoothButton"));
  mixedControls_.smooth->setToolTip(
      QStringLiteral("Smooth the marked segment, or the full target "
                     "distribution when no segment is marked."));
  segment->addWidget(mixedControls_.markSegment, 0, 0);
  segment->addWidget(mixedControls_.setSegment, 0, 1);
  segment->addWidget(mixedControls_.clearSegment, 1, 0);
  segment->addWidget(mixedControls_.smooth, 1, 1);
  mixedControls_.segmentPanel = makePanel(
      QStringLiteral("mixedInverseSegmentPanel"),
      QStringLiteral("Target Segment"), segmentContent, controls);
  grid->addWidget(mixedControls_.segmentPanel, 0, 1);

  auto* constraintsContent = new QWidget(controls);
  auto* constraints = new QVBoxLayout(constraintsContent);
  constraints->setContentsMargins(2, 0, 2, 0);
  constraints->setSpacing(2);
  mixedControls_.slopeMatching =
      new QCheckBox(QStringLiteral("Slope matching"),
                    constraintsContent);
  mixedControls_.slopeMatching->setObjectName(
      QStringLiteral("mixedInverseSlopeMatchingCheck"));
  mixedControls_.slopeMatching->setToolTip(
      QStringLiteral("Match the target-segment endpoint slopes (SLOP)."));
  mixedControls_.endpointCurvature = new QCheckBox(
      QStringLiteral("Endpoint curvature constraint"),
      constraintsContent);
  mixedControls_.endpointCurvature->setObjectName(
      QStringLiteral("mixedInverseEndpointCurvatureCheck"));
  mixedControls_.endpointCurvature->setToolTip(
      QStringLiteral("Historical QDES CPXX endpoint curvature condition."));
  constraints->addWidget(mixedControls_.slopeMatching);
  constraints->addWidget(mixedControls_.endpointCurvature);
  constraints->addStretch(1);
  mixedControls_.constraintsPanel = makePanel(
      QStringLiteral("mixedInverseConstraintsPanel"),
      QStringLiteral("Constraints"), constraintsContent, controls);
  grid->addWidget(mixedControls_.constraintsPanel, 1, 0);

  auto* executeContent = new QWidget(controls);
  auto* execute = new QGridLayout(executeContent);
  execute->setContentsMargins(2, 0, 2, 0);
  execute->setHorizontalSpacing(4);
  execute->setVerticalSpacing(2);
  execute->addWidget(new QLabel(QStringLiteral("Max iterations"),
                                executeContent),
                     0, 0);
  mixedControls_.maxIterations = new QLineEdit(
      QStringLiteral("7"), executeContent);
  mixedControls_.maxIterations->setObjectName(
      QStringLiteral("mixedInverseMaxIterationsEdit"));
  mixedControls_.maxIterations->setPlaceholderText(
      QStringLiteral("Required"));
  mixedControls_.maxIterations->setMaximumWidth(80);
  execute->addWidget(mixedControls_.maxIterations, 0, 1);
  mixedControls_.execute = new QPushButton(
      QStringLiteral("Execute Mixed Inverse"), executeContent);
  mixedControls_.execute->setObjectName(
      QStringLiteral("mixedInverseExecuteButton"));
  mixedControls_.restore = new QPushButton(
      QStringLiteral("Restore before last Execute"), executeContent);
  mixedControls_.restore->setObjectName(
      QStringLiteral("mixedInverseRestoreButton"));
  mixedControls_.cancel =
      new QPushButton(QStringLiteral("Cancel"), executeContent);
  mixedControls_.cancel->setObjectName(
      QStringLiteral("mixedInverseCancelButton"));
  mixedControls_.cancel->setVisible(false);
  mixedControls_.diagnostics = new QLabel(executeContent);
  mixedControls_.diagnostics->setObjectName(
      QStringLiteral("mixedInverseDiagnosticsLabel"));
  mixedControls_.diagnostics->setStyleSheet(
      QStringLiteral("color: #4b4b4b;"));
  execute->addWidget(mixedControls_.execute, 0, 2);
  execute->addItem(new QSpacerItem(0, 0, QSizePolicy::Expanding,
                                  QSizePolicy::Minimum),
                   0, 3);
  execute->setColumnStretch(3, 1);
  execute->addWidget(mixedControls_.restore, 1, 0, 1, 2);
  execute->addWidget(mixedControls_.cancel, 1, 2);
  QHBoxLayout* executeHeader = nullptr;
  mixedControls_.executePanel = makePanel(
      QStringLiteral("mixedInverseExecutePanel"), QStringLiteral("Execute"),
      executeContent, controls, &executeHeader);
  executeHeader->addWidget(mixedControls_.diagnostics);
  mixedControls_.executeSpacer = new QWidget(controls);
  mixedControls_.executeSpacer->setObjectName(
      QStringLiteral("mixedInverseExecuteSpacer"));
  mixedControls_.executeSpacer->setSizePolicy(QSizePolicy::Expanding,
                                              QSizePolicy::Preferred);
  mixedControls_.executeSpacer->hide();
  grid->addWidget(mixedControls_.executeSpacer, 0, 1);
  grid->addWidget(mixedControls_.executePanel, 1, 1);

  (void)pageLayout;
  mixedPage_.operationsPlotSplitter->addWidget(controls);
  mixedPage_.operationsPlotSplitter->setStretchFactor(0, 0);
  mixedPage_.operationsPlotSplitter->setStretchFactor(1, 1);

  QObject::connect(mixedControls_.editTarget, &QPushButton::clicked,
                   owner_, [this]() { openMixedTargetDialog(); });
  QObject::connect(mixedControls_.resetTarget, &QPushButton::clicked,
                   owner_, [this]() { resetMixedTarget(); });
  QObject::connect(mixedControls_.markSegment, &QPushButton::clicked,
                   owner_, [this]() { startMixedMark(); });
  QObject::connect(mixedControls_.setSegment, &QPushButton::clicked,
                   owner_, [this]() { openMixedSegmentDialog(); });
  QObject::connect(mixedControls_.clearSegment, &QPushButton::clicked,
                   owner_, [this]() { clearMixedSegment(); });
  QObject::connect(mixedControls_.smooth, &QPushButton::clicked,
                   owner_, [this]() { smoothMixedSegment(); });
  QObject::connect(mixedControls_.slopeMatching, &QCheckBox::toggled,
                   owner_, [this](bool checked) {
                     const bool previous =
                         snapshot_.has_value()
                             ? snapshot_->mixedSlopeMatching
                             : false;
                     const Result<void> result = runMixedSync(
                         [this, checked]() {
                           return worker_->setMixedSlopeMatching(checked);
                         },
                         QStringLiteral("Constraints updated"));
                     if (result.isErr()) {
                       QSignalBlocker blocker(
                           mixedControls_.slopeMatching);
                       mixedControls_.slopeMatching->setChecked(previous);
                     }
                   });
  QObject::connect(
      mixedControls_.endpointCurvature, &QCheckBox::toggled, owner_,
      [this](bool checked) {
        const bool previous =
            snapshot_.has_value()
                ? snapshot_->mixedEndpointCurvature
                : false;
        const Result<void> result = runMixedSync(
            [this, checked]() {
              return worker_->setMixedEndpointCurvatureConstraint(checked);
            },
            QStringLiteral("Constraints updated"));
        if (result.isErr()) {
          QSignalBlocker blocker(mixedControls_.endpointCurvature);
          mixedControls_.endpointCurvature->setChecked(previous);
        }
      });
  QObject::connect(mixedControls_.maxIterations, &QLineEdit::textChanged,
                   owner_, [this](const QString&) {
                     updateControls();
                   });
  QObject::connect(mixedControls_.execute, &QPushButton::clicked,
                   owner_, [this]() { startMixedExecute(); });
  QObject::connect(mixedControls_.restore, &QPushButton::clicked,
                   owner_, [this]() { restoreMixed(); });
  QObject::connect(mixedControls_.cancel, &QPushButton::clicked,
                   owner_, [this]() { cancelJob(); });
}

void XFoilInverseDesignWidget::Impl::updateFullMappingDefaults() {
  if (fullControls_.symmetry == nullptr) {
    return;
  }
  symmetryState_ = false;
  slopeMatchingState_ = false;
  {
    QSignalBlocker symmetryBlocker(fullControls_.symmetry);
    QSignalBlocker slopeBlocker(fullControls_.slopeMatching);
    fullControls_.symmetry->setChecked(false);
    fullControls_.slopeMatching->setChecked(false);
  }
  fullControls_.gapX->setText(QStringLiteral("0"));
  fullControls_.gapY->setText(QStringLiteral("0"));
  fullControls_.teAngle->setText(QStringLiteral("0"));
}

Result<void> XFoilInverseDesignWidget::Impl::applySetup(
    InverseDesignWorkflowSetup setup,
    const std::optional<InverseCpTarget>& fullInitialCpTarget,
    const std::optional<InverseCpTarget>& selectedCpBasis,
    bool analysisCpIsViscous) {
  if (QThread::currentThread() != owner_->thread()) {
    return Result<void>::fail(wrongThreadError());
  }
  if (busy_) {
    return Result<void>::fail(busyError());
  }
  if (cpEditing_) {
    return Result<void>::fail(cpDraftActiveError());
  }
  const bool transferredTarget =
      fullInitialCpTarget.has_value() &&
      setup.fullInitialTarget == InverseFullInitialTarget::transferredCp;
  stopMixedMark();
  auto result = invokeWorker(
      [this, setup = std::move(setup), fullInitialCpTarget]() mutable {
        return worker_->adoptSetup(
            InverseWorkerSetup{std::move(setup.geometry),
                               setup.paneling,
                               setup.mixedInverseAlphaDegrees,
                               setup.fullInverseOperatingAlphaDegrees,
                               fullInitialCpTarget,
                               setup.fullInitialTarget ==
                                       InverseFullInitialTarget::transferredCp
                                   ? FullInverseInitialTarget::transferredCp
                                   : FullInverseInitialTarget::currentQspec,
                               setup.cpConversionMachNumber});
      });
  if (!result.has_value()) {
    return Result<void>::fail(workerFailureError());
  }
  if (result->isErr()) {
    return Result<void>::fail(result->error());
  }
  snapshot_ = std::move(result->value());
  cpDraft_.reset();
  cpEditing_ = false;
  cpComparison_ = false;
  cpActiveNode_.reset();
  cpUndoDrag_.reset();
  clearExternalCpDraftState();
  clearSelectedRegionState();
  fullTargetFromViscousCp_ = analysisCpIsViscous && transferredTarget;
  if (selectedCpBasis.has_value() && snapshot_->mixedCpSnapshot.has_value()) {
    const Result<InverseCpTarget> normalized = withExternalStagnationAnchor(
        *selectedCpBasis, snapshot_->mixedCpSnapshot->stagnation);
    if (normalized.isOk()) {
      externalSelectedCpBasis_ = normalized.value();
      externalSelectedCpBasisHint_ =
          QStringLiteral("Analysis Cp loaded as Selected-region basis");
      externalSelectedCpBasisViscous_ = analysisCpIsViscous;
    }
  }
  fullPage_.cpView->setEditingEnabled(false);
  updateFullMappingDefaults();
  geometryRangesInitialized_ = false;
  refreshAll(true);
  setStatus(QStringLiteral("Geometry adopted"));
  return Result<void>::ok();
}

Result<void> XFoilInverseDesignWidget::Impl::resetMode(
    InverseDesignMode mode) {
  if (QThread::currentThread() != owner_->thread()) {
    return Result<void>::fail(wrongThreadError());
  }
  if (busy_) {
    return Result<void>::fail(busyError());
  }
  if (mode == InverseDesignMode::fullInverse && cpEditing_) {
    return Result<void>::fail(cpDraftActiveError());
  }
  stopMixedMark();
  auto result = invokeWorker([this, mode]() {
    return worker_->resetMode(mode == InverseDesignMode::fullInverse
                                  ? 0
                                  : 1);
  });
  if (!result.has_value()) {
    return Result<void>::fail(workerFailureError());
  }
  if (result->isErr()) {
    return Result<void>::fail(result->error());
  }
  snapshot_ = std::move(result->value());
  clearExternalCpDraftState();
  clearSelectedRegionState();
  if (mode == InverseDesignMode::fullInverse) {
    cpDraft_.reset();
    cpEditing_ = false;
    cpComparison_ = false;
    cpActiveNode_.reset();
    cpUndoDrag_.reset();
    fullTargetFromViscousCp_ = false;
    fullPage_.cpView->setEditingEnabled(false);
    updateFullMappingDefaults();
  }
  refreshAll(true);
  setStatus(QStringLiteral("Reset to source"));
  return Result<void>::ok();
}

void XFoilInverseDesignWidget::Impl::refreshAll(bool fit) {
  if (!snapshot_.has_value()) {
    updateControls();
    return;
  }
  refreshFull(fit);
  refreshMixed(fit);
  alignModePlotRanges();
  if (snapshot_.has_value() && snapshot_->hasGeometry) {
    const double aspect = fullPage_.geometryView->isVisible()
                              ? fullPage_.geometryView->axisAspectRatio()
                              : mixedPage_.geometryView->axisAspectRatio();
    if (aspect > 0.0) {
      geometryRangesInitialized_ = true;
    }
  }
  updateControls();
}

void XFoilInverseDesignWidget::Impl::refreshFull(bool fit) {
  if (!snapshot_.has_value()) {
    return;
  }
  const InverseWorkerSnapshot& snapshot = *snapshot_;
  fullPage_.airfoilLabel->setText(geometryName(snapshot.fullSource));
  fullPage_.pointsLabel->setText(
      QString::number(snapshot.fullSource.pointCount()));
  fullPage_.stateLabel->setText(stateText(snapshot));
  fullPage_.stateLabel->setStyleSheet(
      QStringLiteral("border: 0; color: %1;")
          .arg(stateColor(snapshot).name()));

  const geometry::AirfoilGeometry working =
      snapshot.fullHasResult ? snapshot.fullResult
                             : geometry::AirfoilGeometry{};
  fullPage_.geometryView->setGeometryData(snapshot.fullSource, working,
                                          std::nullopt, fit);
  fullPage_.geometryView->setShowSourceAirfoil(showSource_);
  fullPage_.geometryHint->setVisible(!snapshot.fullHasResult);

  InverseDistributionSnapshot distribution;
  distribution.target = snapshot.fullDefinition.designDistribution;
  distribution.current = snapshot.fullCurrent;
  const bool hasSegment = snapshot.fullHasSegment;
  const InverseTargetSegment segment = snapshot.fullSegment;
  fullPage_.distributionView->setSnapshot(distribution, hasSegment,
                                          segment, fit);
  fullPage_.differenceView->setSnapshot(distribution, hasSegment,
                                        segment, fit);

  const bool superseded =
      snapshot.fullInputState ==
      FullInverseDesignInputState::supersededByCompiledState;
  fullPage_.cpView->setThinViscousTarget(fullTargetFromViscousCp_);
  fullPage_.cpView->setViscousTargetLegend(fullTargetFromViscousCp_);
  const bool draftDisplay = cpDraft_ && (cpEditing_ || cpComparison_);
  if (draftDisplay) {
    refreshFullCpDraft(fit);
    fullPage_.cpNotice->setVisible(false);
  } else if (snapshot.fullCpSnapshot.has_value()) {
    const FullInverseCpSnapshot& cp = *snapshot.fullCpSnapshot;
    fullPage_.cpView->setSnapshot(cp.current, cp.effectiveTarget, false, 0.0,
                                  0.0, fit);
    fullPage_.cpDifferenceView->setSnapshot(cp.current, cp.effectiveTarget,
                                            false, 0.0, 0.0, fit);
    fullPage_.cpDifferenceView->setDifferenceLabel(
        QStringLiteral("\u0394Cp"));
    fullPage_.cpNotice->setVisible(superseded);
  } else {
    fullPage_.cpView->clear();
    fullPage_.cpDifferenceView->clear();
    fullPage_.cpDifferenceView->setDifferenceLabel(
        QStringLiteral("\u0394Cp"));
    fullPage_.cpNotice->setVisible(false);
  }
  updateCpLegend(fullPage_, fullTargetFromViscousCp_);
  if (fullPage_.expertInputState != nullptr) {
    fullPage_.expertInputState->setText(
        superseded ? QStringLiteral(
                         "Design input: superseded (compiled state)")
                   : QStringLiteral("Design input: active"));
  }

  if (fullControls_.diagnostics != nullptr) {
    if (snapshot.fullDiagnostics.status ==
        InverseConvergenceStatus::notRun) {
      fullControls_.diagnostics->clear();
    } else {
      fullControls_.diagnostics->setText(
          QStringLiteral("Iterations: %1   Max coefficient increment: %2")
              .arg(snapshot.fullDiagnostics.iterations)
              .arg(numberText(
                  snapshot.fullDiagnostics.maxCoefficientIncrement)));
    }
  }
  alignModePlotRanges();
}

void XFoilInverseDesignWidget::Impl::refreshMixed(bool fit) {
  if (!snapshot_.has_value()) {
    return;
  }
  const InverseWorkerSnapshot& snapshot = *snapshot_;
  mixedPage_.airfoilLabel->setText(geometryName(snapshot.mixedSource));
  mixedPage_.pointsLabel->setText(
      QString::number(snapshot.mixedSource.pointCount()));
  mixedPage_.stateLabel->setText(mixedStateText(snapshot));
  mixedPage_.stateLabel->setStyleSheet(
      QStringLiteral("border: 0; color: %1;")
          .arg(mixedStateColor(snapshot).name()));
  const geometry::AirfoilGeometry mixedWorking =
      snapshot.mixedHasResult ? snapshot.mixedResult
                              : geometry::AirfoilGeometry{};
  mixedPage_.geometryView->setGeometryData(
      snapshot.mixedSource, mixedWorking, std::nullopt, fit);
  mixedPage_.geometryView->setShowSourceAirfoil(showSource_);

  InverseDistributionSnapshot distribution;
  distribution.target = snapshot.mixedTarget;
  distribution.current = snapshot.mixedCurrent;
  mixedPage_.distributionView->setSnapshot(
      distribution, snapshot.mixedSegment.has_value(),
      snapshot.mixedSegment.value_or(InverseTargetSegment{}), fit);
  mixedPage_.differenceView->setSnapshot(
      distribution, snapshot.mixedSegment.has_value(),
      snapshot.mixedSegment.value_or(InverseTargetSegment{}), fit);

  bool hasSegmentX = false;
  double segmentLowerX = 0.0;
  double segmentUpperX = 0.0;
  if (snapshot.mixedCpSnapshot.has_value()) {
    const MixedInverseCpSnapshot& cp = *snapshot.mixedCpSnapshot;
    if (cp.targetSegment.has_value()) {
      const auto coordinates = snapshot.mixedWorking.coordinates();
      const std::size_t first = cp.targetSegment->firstIndex;
      const std::size_t last = cp.targetSegment->lastIndex;
      if (first <= last && last < coordinates.size()) {
        segmentLowerX =
            std::min(coordinates[first].x, coordinates[last].x);
        segmentUpperX =
            std::max(coordinates[first].x, coordinates[last].x);
        hasSegmentX = std::isfinite(segmentLowerX) &&
                      std::isfinite(segmentUpperX);
      }
    }
    const bool showExternalBasis =
        externalSelectedCpBasis_.has_value() &&
        !cp.targetSegment.has_value();
    const InverseCpTarget& displayTarget =
        showExternalBasis ? *externalSelectedCpBasis_ : cp.target;
    mixedPage_.cpView->setThinViscousTarget(
        showExternalBasis && externalSelectedCpBasisViscous_);
    mixedPage_.cpView->setViscousTargetLegend(
        showExternalBasis && externalSelectedCpBasisViscous_);
    if (cpRegionDraft_ != nullptr &&
        (cpRegionEditing_ || cpRegionComparison_)) {
      refreshSelectedRegionDraft(fit, hasSegmentX, segmentLowerX,
                                 segmentUpperX);
      updateCpLegend(
          mixedPage_,
          showExternalBasis && externalSelectedCpBasisViscous_);
    } else {
      mixedPage_.cpView->setSnapshot(cp.current, displayTarget, hasSegmentX,
                                     segmentLowerX, segmentUpperX, fit);
      mixedPage_.cpDifferenceView->setSnapshot(
          cp.current, displayTarget, hasSegmentX, segmentLowerX, segmentUpperX,
          fit);
      mixedPage_.cpDifferenceView->setDifferenceLabel(
          QStringLiteral("\u0394Cp"));
      mixedPage_.cpDifferenceView->fitYVisibleData();
      updateCpLegend(
          mixedPage_,
          showExternalBasis && externalSelectedCpBasisViscous_);
    }
  } else {
    mixedPage_.cpView->clear();
    mixedPage_.cpDifferenceView->clear();
    mixedPage_.cpView->setViscousTargetLegend(false);
    updateCpLegend(mixedPage_, false);
  }
  mixedPage_.cpNotice->setVisible(false);
  if (mixedPage_.expertInputState != nullptr) {
    mixedPage_.expertInputState->setText(
        snapshot.mixedSegment.has_value()
            ? QStringLiteral("QDES target segment: set")
            : QStringLiteral("QDES target segment: not set"));
  }

  if (mixedControls_.diagnostics != nullptr) {
    if (snapshot.mixedDiagnostics.status ==
        InverseConvergenceStatus::notRun) {
      mixedControls_.diagnostics->clear();
    } else {
      mixedControls_.diagnostics->setText(
          QStringLiteral("Iterations: %1")
              .arg(snapshot.mixedDiagnostics.iterations));
    }
  }
  if (mixedControls_.slopeMatching != nullptr) {
    QSignalBlocker slopeBlocker(mixedControls_.slopeMatching);
    QSignalBlocker endpointBlocker(mixedControls_.endpointCurvature);
    mixedControls_.slopeMatching->setChecked(
        snapshot.mixedSlopeMatching);
    mixedControls_.endpointCurvature->setChecked(
        snapshot.mixedEndpointCurvature);
  }
  alignModePlotRanges();
}


void XFoilInverseDesignWidget::Impl::startFullCpEditing() {
  if (cpEditing_ || busy_ || !snapshot_.has_value() ||
      !snapshot_->hasGeometry || !snapshot_->fullCpSnapshot.has_value()) {
    return;
  }
  const FullInverseCpSnapshot& cp = *snapshot_->fullCpSnapshot;
  auto draft = std::make_unique<FullCpDraft>();
  std::string error;
  if (!draft->begin(cp.effectiveTarget, cp.stagnation, error)) {
    reportWarning(QStringLiteral("Cannot start Cp editing: %1")
                      .arg(QString::fromStdString(error)));
    return;
  }
  cpDraft_ = std::move(draft);
  cpDraftFromExternal_ = false;
  cpEditing_ = true;
  cpComparison_ = false;
  cpActiveNode_.reset();
  cpUndoDrag_.reset();
  fullTargetFromViscousCp_ = false;
  fullPage_.cpView->setEditingEnabled(true);
  refreshFull(false);
  updateControls();
  setStatus(
      QStringLiteral("Editing Full Cp target"));
}

void XFoilInverseDesignWidget::Impl::cancelFullCpEditing() {
  if (!cpEditing_ && !cpComparison_) {
    return;
  }
  cpDraft_.reset();
  cpEditing_ = false;
  cpComparison_ = false;
  cpActiveNode_.reset();
  cpDragActive_ = false;
  cpUndoDrag_.reset();
  fullPage_.cpView->setEditingEnabled(false);
  refreshFull(true);
  updateControls();
  setStatus(
      QStringLiteral("Full Cp editing cancelled"));
}

void XFoilInverseDesignWidget::Impl::applyFullCpTarget() {
  if (!cpEditing_ || !cpDraft_ || busy_) {
    return;
  }
  std::string error;
  if (!cpDraft_->reevaluate(error)) {
    reportWarning(QString::fromStdString(error));
    return;
  }
  const InverseCpTarget target = cpDraft_->editedTarget();
  auto result = invokeWorker([this, target]() {
    return worker_->setFullCpDesignTarget(target);
  });
  if (!result.has_value()) {
    reportWarning(QStringLiteral("The inverse worker is not available."));
    return;
  }
  if (result->isErr()) {
    reportError(result->error());
    return;
  }
  snapshot_ = std::move(result->value());
  cpEditing_ = false;
  cpComparison_ = true;
  cpDraftFromExternal_ = false;
  cpActiveNode_.reset();
  cpDragActive_ = false;
  cpUndoDrag_.reset();
  fullPage_.cpView->setEditingEnabled(false);
  refreshFull(false);
  updateControls();
  setStatus(QStringLiteral(
      "Cp target applied; execute again to update the geometry"));
}

void XFoilInverseDesignWidget::Impl::openFullCpControlPointDialog() {
  if (!cpEditing_ || !cpDraft_) {
    return;
  }
  FullCpDraftDialog dialog(*cpDraft_, owner_);
  if (dialog.exec() != QDialog::Accepted) {
    return;
  }
  std::string error;
  if (!cpDraft_->setUserNodes(dialog.upperNodes(), dialog.lowerNodes(),
                              error)) {
    reportWarning(QString::fromStdString(error));
    return;
  }
  cpActiveNode_.reset();
  cpUndoDrag_.reset();
  refreshFull(false);
  setStatus(
      QStringLiteral("Control points updated"));
}

void XFoilInverseDesignWidget::Impl::openFullOperatingDialog() {
  if (!snapshot_.has_value() || busy_) {
    return;
  }
  InverseOperatingDialog dialog(snapshot_->fullDefinition, owner_);
  if (dialog.exec() != QDialog::Accepted) {
    return;
  }
  const Result<InverseOperatingSpecification> specification =
      dialog.specification();
  if (specification.isErr()) {
    reportWarning(QString::fromStdString(specification.error().message));
    return;
  }
  const InverseOperatingSpecification operating = specification.value();
  auto result = invokeWorker([this, operating]() {
    return worker_->setFullOperatingSpecification(
        operating.kind, operating.values);
  });
  if (!result.has_value()) {
    reportWarning(QStringLiteral("The inverse worker is not available."));
    return;
  }
  if (result->isErr()) {
    reportError(result->error());
    return;
  }
  snapshot_ = std::move(result->value());
  refreshFull(false);
  updateControls();
  setStatus(cpEditing_
                ? QStringLiteral(
                      "Operating point updated; Cp draft unchanged")
                : QStringLiteral("Operating point updated"));
}

void XFoilInverseDesignWidget::Impl::refreshFullCpDraft(bool fit) {
  if (!cpDraft_ || !snapshot_.has_value()) {
    return;
  }
  InverseCpTarget current;
  if (snapshot_->fullCpSnapshot.has_value()) {
    current = snapshot_->fullCpSnapshot->current;
  }
  std::vector<InverseCpMarkerView> views;
  for (const FullCpDraftMarker& marker : cpDraft_->markers()) {
    InverseCpMarkerView view;
    view.side = marker.side;
    view.userIndex = marker.userIndex;
    view.xOverChord = marker.xOverChord;
    view.pressureCoefficient = marker.pressureCoefficient;
    view.fixed = marker.fixed;
    views.push_back(view);
  }
  fullPage_.cpView->setDraftSnapshot(
      current, cpDraft_->baselineOnGrid(), cpDraft_->editedTarget(),
      views, cpActiveNode_, fit);
  fullPage_.cpDifferenceView->setSnapshot(
      cpDraft_->baselineOnGrid(), cpDraft_->editedTarget(), false, 0.0,
      0.0, fit);
  fullPage_.cpDifferenceView->setDifferenceLabel(
      QStringLiteral("\u0394Cp"));
  // Node edits can move the difference curve outside the current y range.
  // Keep the x zoom/pan and rescale only the value axis.
  fullPage_.cpDifferenceView->fitYVisibleData();
}

void XFoilInverseDesignWidget::Impl::handleCpAddNode(
    InverseCpSide side, double xOverChord) {
  if (!cpEditing_ || !cpDraft_) {
    return;
  }
  std::string error;
  if (!cpDraft_->addNode(side, xOverChord, error)) {
    reportWarning(QString::fromStdString(error));
    return;
  }
  cpActiveNode_.reset();
  cpUndoDrag_.reset();
  refreshFull(false);
  setStatus(
      QStringLiteral("Full Cp control point added"));
}

void XFoilInverseDesignWidget::Impl::handleCpDeleteNode(
    InverseCpSide side, std::size_t index) {
  if (!cpEditing_ || !cpDraft_) {
    return;
  }
  if (!cpDraft_->removeNode(side, index)) {
    reportWarning(
        QStringLiteral("The control point could not be removed."));
    return;
  }
  cpActiveNode_.reset();
  cpUndoDrag_.reset();
  refreshFull(false);
  setStatus(
      QStringLiteral("Full Cp control point removed"));
}

void XFoilInverseDesignWidget::Impl::handleCpDragStart(
    InverseCpSide side, std::size_t index) {
  if (!cpEditing_ || !cpDraft_) {
    return;
  }
  const auto& nodes = cpDraft_->userNodes(side);
  if (index >= nodes.size()) {
    return;
  }
  cpDragSide_ = side;
  cpDragIndex_ = index;
  cpDragOriginal_ = nodes[index];
  cpDragActive_ = true;
  cpActiveNode_ = std::make_pair(side, index);
  cpUndoDrag_.reset();
  refreshFull(false);
  setStatus(
      QStringLiteral("Dragging control point; Escape restores its start"));
}

void XFoilInverseDesignWidget::Impl::handleCpDragMove(
    double xOverChord, double pressureCoefficient) {
  if (!cpDragActive_ || !cpEditing_ || !cpDraft_) {
    return;
  }
  const double x = cpDraft_->clampedNodeX(
      cpDragSide_, cpDragIndex_, xOverChord);
  const double baseline = cpDraft_->baselineCpAt(cpDragSide_, x);
  if (!std::isfinite(baseline) || !std::isfinite(pressureCoefficient)) {
    return;
  }
  std::string error;
  if (!cpDraft_->moveNode(cpDragSide_, cpDragIndex_, x,
                          pressureCoefficient - baseline, error)) {
    reportWarning(QString::fromStdString(error));
  }
  refreshFull(false);
}

void XFoilInverseDesignWidget::Impl::handleCpDragEnd() {
  if (!cpDragActive_) {
    return;
  }
  cpUndoDrag_ = CpDragUndo{cpDragSide_, cpDragIndex_, cpDragOriginal_};
  cpDragActive_ = false;
  cpActiveNode_.reset();
  refreshFull(false);
  setStatus(
      QStringLiteral("Full Cp control point moved"));
}

bool XFoilInverseDesignWidget::Impl::handleCpUndoLastDrag() {
  if (!cpEditing_ || !cpDraft_ || !cpUndoDrag_) {
    return false;
  }
  const CpDragUndo undo = *cpUndoDrag_;
  cpUndoDrag_.reset();
  std::string error;
  if (!cpDraft_->moveNode(undo.side, undo.index, undo.node.xOverChord,
                          undo.node.deltaCp, error)) {
    reportWarning(QString::fromStdString(error));
    return false;
  }
  cpDragActive_ = false;
  cpActiveNode_.reset();
  refreshFull(false);
  setStatus(QStringLiteral("Last Cp drag undone"));
  return true;
}

void XFoilInverseDesignWidget::Impl::handleCpDragCancel() {
  if (!cpDragActive_ || !cpDraft_) {
    return;
  }
  std::string error;
  (void)cpDraft_->moveNode(cpDragSide_, cpDragIndex_,
                           cpDragOriginal_.xOverChord,
                           cpDragOriginal_.deltaCp, error);
  cpDragActive_ = false;
  cpActiveNode_.reset();
  cpUndoDrag_.reset();
  refreshFull(false);
  setStatus(
      QStringLiteral("Full Cp drag cancelled"));
}

Result<void> XFoilInverseDesignWidget::Impl::checkSelectedRegionSide(
    const InverseCpRegion& region) const {
  if (!snapshot_.has_value() || !snapshot_->mixedCpSnapshot.has_value()) {
    return Result<void>::ok();
  }
  const MixedInverseCpSnapshot& cp = *snapshot_->mixedCpSnapshot;
  if (!cp.targetSegment.has_value()) {
    return Result<void>::ok();
  }
  if (!cp.targetSegmentSide.has_value()) {
    return Result<void>::fail(Error::make(
        ErrorCategory::invalidState,
        "mixedInverse.targetSegmentSideAmbiguous",
        "The current QDES target segment side is not unambiguous. Reset "
        "the target to current Q before editing.",
        "inverse.cpRegion"));
  }
  if (cp.targetSegmentSide.value() != region.side) {
    return Result<void>::fail(Error::make(
        ErrorCategory::invalidArgument, "mixedInverse.targetSideLocked",
        "The current QDES target segment is on the other airfoil surface. "
        "Reset the target to current Q before editing the other airfoil "
        "surface.",
        "inverse.cpRegion"));
  }
  return Result<void>::ok();
}

Result<MixedInverseCpRegionMapping>
XFoilInverseDesignWidget::Impl::resolveMixedCpRegion(
    const InverseCpRegion& region) {
  auto result = invokeWorker([this, region]() {
    return worker_->mixedCpRegionMapping(region);
  });
  if (!result.has_value()) {
    return Result<MixedInverseCpRegionMapping>::fail(Error::make(
        ErrorCategory::invalidState, "gui.workerUnavailable",
        "The inverse worker is not available.", "inverse.cpRegion"));
  }
  if (result->isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(result->error());
  }
  const Result<void> side = checkSelectedRegionSide(region);
  if (side.isErr()) {
    return Result<MixedInverseCpRegionMapping>::fail(side.error());
  }
  return Result<MixedInverseCpRegionMapping>::ok(result->value());
}

void XFoilInverseDesignWidget::Impl::startSelectedRegionPicking() {
  if (busy_ || cpRegionEditing_) {
    return;
  }
  if (cpRegionPicking_) {
    cancelSelectedRegionPicking();
    setMixedStatus(QStringLiteral("Cp region selection cancelled"));
    return;
  }
  if (cpRegionComparison_) {
    cancelSelectedRegionDraft();
  }
  cpRegionPicking_ = true;
  cpRegionHasFirst_ = false;
  if (mixedControls_.selectCpRegion != nullptr) {
    mixedControls_.selectCpRegion->setChecked(true);
    mixedControls_.selectCpRegion->setText(
        QStringLiteral("Cancel Selection"));
  }
  if (mixedPage_.cpView != nullptr) {
    mixedPage_.cpView->setRegionPickEnabled(true);
    mixedPage_.cpView->setRegionPickAnchor(std::nullopt);
  }
  setMixedStatus(
      QStringLiteral("Select the first boundary on the target Cp surface"));
  updateControls();
}

void XFoilInverseDesignWidget::Impl::cancelSelectedRegionPicking() {
  cpRegionPicking_ = false;
  cpRegionHasFirst_ = false;
  if (mixedControls_.selectCpRegion != nullptr) {
    mixedControls_.selectCpRegion->setChecked(false);
    mixedControls_.selectCpRegion->setText(
        QStringLiteral("Select Cp Region"));
  }
  if (mixedPage_.cpView != nullptr) {
    mixedPage_.cpView->setRegionPickEnabled(false);
    mixedPage_.cpView->setRegionPickAnchor(std::nullopt);
  }
  // Re-evaluate the action buttons: Set Cp Region is disabled while picking,
  // so leaving picking via Esc / the toggle / a mode switch must re-enable it.
  updateControls();
}

void XFoilInverseDesignWidget::Impl::handleSelectedRegionPick(
    InverseCpSide side, double xOverChord) {
  if (!cpRegionPicking_ || busy_) {
    return;
  }
  if (!cpRegionHasFirst_) {
    cpRegionHasFirst_ = true;
    cpRegionPickSide_ = side;
    cpRegionPickFirstX_ = xOverChord;
    if (mixedPage_.cpView != nullptr) {
      mixedPage_.cpView->setRegionPickAnchor(
          std::make_pair(side, xOverChord));
    }
    setMixedStatus(
        QStringLiteral("Select the second boundary on the same surface"));
    return;
  }
  if (side != cpRegionPickSide_) {
    cancelSelectedRegionPicking();
    reportWarning(
        QStringLiteral("The second boundary must lie on the same surface."));
    return;
  }
  InverseCpRegion region;
  region.side = side;
  region.startXOverChord = std::min(cpRegionPickFirstX_, xOverChord);
  region.endXOverChord = std::max(cpRegionPickFirstX_, xOverChord);
  const Result<MixedInverseCpRegionMapping> mapping =
      resolveMixedCpRegion(region);
  if (mapping.isErr()) {
    cancelSelectedRegionPicking();
    reportMixedError(mapping.error());
    return;
  }
  cancelSelectedRegionPicking();
  startSelectedRegionDraft(region, mapping.value());
}

void XFoilInverseDesignWidget::Impl::handleSelectedRegionAnchorMoved(
    InverseCpSide side, double xOverChord) {
  if (!cpRegionPicking_ || !cpRegionHasFirst_) {
    return;
  }
  cpRegionPickSide_ = side;
  cpRegionPickFirstX_ = xOverChord;
  setMixedStatus(
      QStringLiteral("Region boundary moved; select the second boundary"));
}

void XFoilInverseDesignWidget::Impl::handleSelectedRegionFixedAnchorDrag(
    InverseCpSide side, double originalX, double xOverChord) {
  if (!cpRegionEditing_ || cpRegionDraft_ == nullptr) {
    return;
  }
  if (side != cpRegionDraft_->side()) {
    refreshMixed(false);
    return;
  }
  const bool firstBoundary =
      std::abs(originalX - cpRegionDraft_->startXOverChord()) <=
      std::abs(originalX - cpRegionDraft_->endXOverChord());
  InverseCpRegion region = cpRegionDraft_->requestedRegion();
  if (firstBoundary) {
    region.startXOverChord = xOverChord;
  } else {
    region.endXOverChord = xOverChord;
  }
  const Result<MixedInverseCpRegionMapping> mapping =
      resolveMixedCpRegion(region);
  if (mapping.isErr()) {
    reportMixedError(mapping.error());
    refreshMixed(false);
    return;
  }
  const bool hadNodes = !cpRegionDraft_->userNodes().empty();
  auto draft = std::make_unique<SelectedRegionCpDraft>();
  std::string error;
  if (!draft->begin(cpRegionDraft_->baselineTarget(), region,
                    mapping.value(), error)) {
    setMixedStatus(QString::fromStdString(error));
    refreshMixed(false);
    return;
  }
  cpRegionDraft_ = std::move(draft);
  cpRegionDragActive_ = false;
  cpRegionUndo_.reset();
  refreshMixed(false);
  updateControls();
  setMixedStatus(hadNodes
                     ? QStringLiteral("Region boundary updated; control "
                                      "points cleared")
                     : QStringLiteral("Region boundary updated"));
}

void XFoilInverseDesignWidget::Impl::cancelSelectedRegionFixedAnchorDrag() {
  if (cpRegionEditing_ && cpRegionDraft_ != nullptr) {
    refreshMixed(false);
  }
}

void XFoilInverseDesignWidget::Impl::openSelectedRegionDialog() {
  if (busy_ || cpRegionEditing_ || !snapshot_.has_value()) {
    return;
  }
  InverseCpRegion initial;
  initial.side = InverseCpSide::upper;
  initial.startXOverChord = 0.3;
  initial.endXOverChord = 0.7;
  if (snapshot_->mixedCpSnapshot.has_value() &&
      snapshot_->mixedCpSnapshot->targetSegmentSide.has_value()) {
    initial.side = *snapshot_->mixedCpSnapshot->targetSegmentSide;
  }
  InverseCpRegionDialog dialog(initial, owner_);
  dialog.setMappingCallback(
      [this](const InverseCpRegion& region) {
        return resolveMixedCpRegion(region);
      });
  if (dialog.exec() != QDialog::Accepted) {
    return;
  }
  const Result<InverseCpRegion> region = dialog.region();
  const Result<MixedInverseCpRegionMapping> mapping = dialog.mapping();
  if (region.isErr() || mapping.isErr()) {
    return;
  }
  startSelectedRegionDraft(region.value(), mapping.value());
}

void XFoilInverseDesignWidget::Impl::startSelectedRegionDraft(
    const InverseCpRegion& requestedRegion,
    const MixedInverseCpRegionMapping& mapping) {
  if (busy_ || cpRegionEditing_ || !snapshot_.has_value() ||
      !snapshot_->mixedCpSnapshot.has_value()) {
    return;
  }
  const Result<void> side = checkSelectedRegionSide(requestedRegion);
  if (side.isErr()) {
    reportMixedError(side.error());
    return;
  }
  const MixedInverseCpSnapshot& cp = *snapshot_->mixedCpSnapshot;
  const InverseCpTarget& baseline =
      cp.targetSegment.has_value()
          ? cp.target
          : (externalSelectedCpBasis_.has_value()
                 ? *externalSelectedCpBasis_
                 : cp.current);
  auto draft = std::make_unique<SelectedRegionCpDraft>();
  std::string error;
  if (!draft->begin(baseline, requestedRegion, mapping, error)) {
    reportWarning(QStringLiteral("Cannot start Selected Cp editing: %1")
                      .arg(QString::fromStdString(error)));
    return;
  }
  cpRegionDraft_ = std::move(draft);
  cpRegionEditing_ = true;
  cpRegionComparison_ = false;
  cpRegionPicking_ = false;
  cpRegionHasFirst_ = false;
  cpRegionDragActive_ = false;
  cpRegionUndo_.reset();
  if (mixedControls_.selectCpRegion != nullptr) {
    mixedControls_.selectCpRegion->setChecked(false);
    mixedControls_.selectCpRegion->setText(
        QStringLiteral("Select Cp Region"));
  }
  if (mixedPage_.cpView != nullptr) {
    mixedPage_.cpView->setRegionPickEnabled(false);
    mixedPage_.cpView->setRegionPickAnchor(std::nullopt);
    mixedPage_.cpView->setEditingEnabled(true);
  }
  refreshMixed(false);
  updateControls();
  setMixedStatus(QStringLiteral("Selected Cp region draft active"));
}

void XFoilInverseDesignWidget::Impl::clearExternalCpDraftState() {
  externalSelectedCpBasis_.reset();
  externalSelectedCpBasisHint_.clear();
  externalSelectedCpBasisViscous_ = false;
  if (cpDraftFromExternal_) {
    cpDraftFromExternal_ = false;
    if (cpEditing_ || cpComparison_) {
      cancelFullCpEditing();
    }
  }
}

void XFoilInverseDesignWidget::Impl::clearSelectedRegionState() {
  cpRegionDraft_.reset();
  cpRegionEditing_ = false;
  cpRegionComparison_ = false;
  cpRegionDragActive_ = false;
  cpRegionUndo_.reset();
  cancelSelectedRegionPicking();
  if (mixedPage_.cpView != nullptr) {
    mixedPage_.cpView->setEditingEnabled(false);
  }
}

void XFoilInverseDesignWidget::Impl::cancelSelectedRegionDraft() {
  const bool hadDraft = cpRegionDraft_ != nullptr;
  clearSelectedRegionState();
  refreshMixed(true);
  updateControls();
  if (hadDraft) {
    setMixedStatus(QStringLiteral("Selected Cp region draft cancelled"));
  }
}

void XFoilInverseDesignWidget::Impl::applySelectedRegionDraft() {
  if (!cpRegionEditing_ || cpRegionDraft_ == nullptr || busy_) {
    return;
  }
  std::string error;
  if (!cpRegionDraft_->reevaluate(error)) {
    reportWarning(QString::fromStdString(error));
    return;
  }
  const InverseCpTarget target = cpRegionDraft_->editedTarget();
  const InverseCpRegion region = cpRegionDraft_->requestedRegion();
  const bool cumulative = snapshot_.has_value() &&
                          snapshot_->mixedCpSnapshot.has_value() &&
                          snapshot_->mixedCpSnapshot->targetSegment.has_value();
  auto result = invokeWorker([this, target, region, cumulative]() {
    return cumulative ? worker_->extendMixedCpTargetRegion(target, region)
                      : worker_->setMixedCpTargetRegion(target, region);
  });
  if (!result.has_value()) {
    reportWarning(QStringLiteral("The inverse worker is not available."));
    return;
  }
  if (result->isErr()) {
    reportMixedError(result->error());
    return;
  }
  snapshot_ = std::move(result->value());
  cpRegionEditing_ = false;
  cpRegionComparison_ = true;
  cpRegionDragActive_ = false;
  cpRegionUndo_.reset();
  if (mixedPage_.cpView != nullptr) {
    mixedPage_.cpView->setEditingEnabled(false);
  }
  refreshMixed(false);
  updateControls();
  setMixedStatus(QStringLiteral(
      "Cp region applied; execute again to update the geometry"));
}

void XFoilInverseDesignWidget::Impl::openSelectedRegionControlPointDialog() {
  if (!cpRegionEditing_ || cpRegionDraft_ == nullptr) {
    return;
  }
  SelectedRegionCpDraftDialog dialog(*cpRegionDraft_, owner_);
  if (dialog.exec() != QDialog::Accepted) {
    return;
  }
  std::string error;
  if (!cpRegionDraft_->setUserNodes(dialog.userNodes(), error)) {
    reportWarning(QString::fromStdString(error));
    return;
  }
  cpRegionDragActive_ = false;
  cpRegionUndo_.reset();
  refreshMixed(false);
  setMixedStatus(QStringLiteral("Selected Cp control points updated"));
}

void XFoilInverseDesignWidget::Impl::handleSelectedRegionAddNode(
    InverseCpSide side, double xOverChord) {
  if (!cpRegionEditing_ || cpRegionDraft_ == nullptr ||
      side != cpRegionDraft_->side()) {
    return;
  }
  std::string error;
  if (!cpRegionDraft_->addNode(xOverChord, error)) {
    reportWarning(QString::fromStdString(error));
    return;
  }
  cpRegionUndo_.reset();
  refreshMixed(false);
  setMixedStatus(QStringLiteral("Selected Cp control point added"));
}

void XFoilInverseDesignWidget::Impl::handleSelectedRegionDeleteNode(
    InverseCpSide side, std::size_t index) {
  if (!cpRegionEditing_ || cpRegionDraft_ == nullptr ||
      side != cpRegionDraft_->side()) {
    return;
  }
  if (!cpRegionDraft_->removeNode(index)) {
    return;
  }
  cpRegionUndo_.reset();
  refreshMixed(false);
  setMixedStatus(QStringLiteral("Selected Cp control point removed"));
}

void XFoilInverseDesignWidget::Impl::handleSelectedRegionDragStart(
    InverseCpSide side, std::size_t index) {
  if (!cpRegionEditing_ || cpRegionDraft_ == nullptr ||
      side != cpRegionDraft_->side() ||
      index >= cpRegionDraft_->userNodes().size()) {
    return;
  }
  cpRegionDragIndex_ = index;
  cpRegionDragOriginal_ = cpRegionDraft_->userNodes()[index];
  cpRegionDragActive_ = true;
  cpRegionUndo_.reset();
  refreshMixed(false);
  setMixedStatus(
      QStringLiteral("Dragging control point; Escape restores its start"));
}

void XFoilInverseDesignWidget::Impl::handleSelectedRegionDragMove(
    double xOverChord, double pressureCoefficient) {
  if (!cpRegionDragActive_ || !cpRegionEditing_ ||
      cpRegionDraft_ == nullptr) {
    return;
  }
  const double x =
      cpRegionDraft_->clampedNodeX(cpRegionDragIndex_, xOverChord);
  const double baseline = cpRegionDraft_->baselineCpAt(x);
  if (!std::isfinite(baseline) || !std::isfinite(pressureCoefficient)) {
    return;
  }
  std::string error;
  if (!cpRegionDraft_->moveNode(cpRegionDragIndex_, x,
                                pressureCoefficient - baseline, error)) {
    reportWarning(QString::fromStdString(error));
  }
  refreshMixed(false);
}

void XFoilInverseDesignWidget::Impl::handleSelectedRegionDragEnd() {
  if (!cpRegionDragActive_ || cpRegionDraft_ == nullptr) {
    return;
  }
  cpRegionUndo_ = CpRegionDragUndo{cpRegionDragIndex_,
                                   cpRegionDragOriginal_};
  cpRegionDragActive_ = false;
  refreshMixed(false);
  setMixedStatus(QStringLiteral("Selected Cp control point moved"));
}

bool XFoilInverseDesignWidget::Impl::handleSelectedRegionUndoLastDrag() {
  if (!cpRegionEditing_ || cpRegionDraft_ == nullptr ||
      !cpRegionUndo_.has_value()) {
    return false;
  }
  const CpRegionDragUndo undo = *cpRegionUndo_;
  cpRegionUndo_.reset();
  std::string error;
  if (!cpRegionDraft_->moveNode(undo.index, undo.node.xOverChord,
                                undo.node.deltaCp, error)) {
    reportWarning(QString::fromStdString(error));
    return false;
  }
  cpRegionDragActive_ = false;
  refreshMixed(false);
  setMixedStatus(QStringLiteral("Last Selected Cp drag undone"));
  return true;
}

void XFoilInverseDesignWidget::Impl::handleSelectedRegionDragCancel() {
  if (!cpRegionDragActive_ || cpRegionDraft_ == nullptr) {
    return;
  }
  std::string error;
  (void)cpRegionDraft_->moveNode(cpRegionDragIndex_,
                                 cpRegionDragOriginal_.xOverChord,
                                 cpRegionDragOriginal_.deltaCp, error);
  cpRegionDragActive_ = false;
  cpRegionUndo_.reset();
  refreshMixed(false);
  setMixedStatus(QStringLiteral("Selected Cp drag cancelled"));
}

void XFoilInverseDesignWidget::Impl::refreshSelectedRegionDraft(
    bool fit, bool hasSegment, double segmentLowerX,
    double segmentUpperX) {
  if (cpRegionDraft_ == nullptr || !snapshot_.has_value() ||
      !snapshot_->mixedCpSnapshot.has_value()) {
    return;
  }
  const MixedInverseCpSnapshot& cp = *snapshot_->mixedCpSnapshot;
  std::vector<InverseCpMarkerView> views;
  for (const SelectedRegionCpMarker& marker : cpRegionDraft_->markers()) {
    InverseCpMarkerView view;
    view.side = marker.side;
    view.userIndex = marker.userIndex;
    view.xOverChord = marker.xOverChord;
    view.pressureCoefficient = marker.pressureCoefficient;
    view.fixed = marker.fixed;
    views.push_back(view);
  }
  std::optional<std::pair<InverseCpSide, std::size_t>> active;
  if (cpRegionDragActive_) {
    active = std::make_pair(cpRegionDraft_->side(), cpRegionDragIndex_);
  }
  std::optional<std::pair<double, double>> existing;
  if (hasSegment) {
    existing = std::make_pair(segmentLowerX, segmentUpperX);
  }
  const std::pair<double, double> draftRegion{
      cpRegionDraft_->startXOverChord(),
      cpRegionDraft_->endXOverChord()};
  mixedPage_.cpView->setDraftSnapshot(
      cp.current, cpRegionDraft_->baselineOnGrid(),
      cpRegionDraft_->editedTarget(), views, active, fit, existing,
      draftRegion);
  mixedPage_.cpDifferenceView->setSnapshot(
      cpRegionDraft_->baselineOnGrid(), cpRegionDraft_->editedTarget(),
      false, 0.0, 0.0, fit);
  mixedPage_.cpDifferenceView->setDifferenceLabel(
      QStringLiteral("\u0394Cp"));
  mixedPage_.cpDifferenceView->fitYVisibleData();
}

void XFoilInverseDesignWidget::Impl::alignModePlotRanges() {
  const auto align = [](auto* first, auto* second) {
    if (first == nullptr || second == nullptr) {
      return;
    }
    double firstLower = 0.0;
    double firstUpper = 0.0;
    double secondLower = 0.0;
    double secondUpper = 0.0;
    if (!first->dataYBounds(firstLower, firstUpper) ||
        !second->dataYBounds(secondLower, secondUpper)) {
      return;
    }
    double lower = std::min(firstLower, secondLower);
    double upper = std::max(firstUpper, secondUpper);
    double span = upper - lower;
    if (span < 1.0e-9) {
      span = 0.05;
    }
    const double padding = std::max(0.005, 0.08 * span);
    lower -= padding;
    upper += padding;
    first->setYRange(lower, upper);
    second->setYRange(lower, upper);
  };
  align(fullPage_.cpView, mixedPage_.cpView);
  align(fullPage_.cpDifferenceView, mixedPage_.cpDifferenceView);
  align(fullPage_.distributionView, mixedPage_.distributionView);
  align(fullPage_.differenceView, mixedPage_.differenceView);

  const auto alignGeometry = [this](GeometryDesignPlotView* first,
                                    GeometryDesignPlotView* second) {
    if (geometryRangesInitialized_ ||
        first == nullptr || second == nullptr ||
        first->scaleMode() != second->scaleMode()) {
      return;
    }
    double firstXLower = 0.0;
    double firstXUpper = 0.0;
    double firstYLower = 0.0;
    double firstYUpper = 0.0;
    double secondXLower = 0.0;
    double secondXUpper = 0.0;
    double secondYLower = 0.0;
    double secondYUpper = 0.0;
    if (!first->dataBounds(firstXLower, firstXUpper,
                           firstYLower, firstYUpper) ||
        !second->dataBounds(secondXLower, secondXUpper,
                            secondYLower, secondYUpper)) {
      return;
    }
    const double xLower = std::min(firstXLower, secondXLower);
    const double xUpper = std::max(firstXUpper, secondXUpper);
    const double yLower = std::min(firstYLower, secondYLower);
    const double yUpper = std::max(firstYUpper, secondYUpper);
    const double xSpan = xUpper - xLower;
    const double ySpan = yUpper - yLower;
    const double xPad = std::max(0.01, 0.03 * xSpan);
    const double yPad = std::max(0.01, 0.03 * ySpan);
    const bool insideUnitX = xLower >= 0.0 && xUpper <= 1.0;
    double xMinimum = insideUnitX ? 0.0 : xLower - xPad;
    double xMaximum = insideUnitX ? 1.0 : xUpper + xPad;
    double yMinimum = yLower - yPad;
    double yMaximum = yUpper + yPad;
    const double aspect = first->isVisible()
                              ? first->axisAspectRatio()
                              : second->axisAspectRatio();
    if (first->scaleMode() ==
            GeometryDesignPlotView::ScaleMode::proportional &&
        aspect > 0.0) {
      const double xCenter = 0.5 * (xMinimum + xMaximum);
      const double yCenter = 0.5 * (yMinimum + yMaximum);
      double xSpan = xMaximum - xMinimum;
      double ySpan = yMaximum - yMinimum;
      if (xSpan / ySpan < aspect) {
        xSpan = ySpan * aspect;
        xMinimum = xCenter - 0.5 * xSpan;
        xMaximum = xCenter + 0.5 * xSpan;
      } else {
        ySpan = xSpan / aspect;
        yMinimum = yCenter - 0.5 * ySpan;
        yMaximum = yCenter + 0.5 * ySpan;
      }
    }
    first->setAxisRanges(xMinimum, xMaximum, yMinimum, yMaximum);
    second->setAxisRanges(xMinimum, xMaximum, yMinimum, yMaximum);
  };
  alignGeometry(fullPage_.geometryView, mixedPage_.geometryView);
}

void XFoilInverseDesignWidget::Impl::updateExpertPanelVisibility() {
  const bool fullExpert = fullPage_.resultTabs != nullptr &&
                          fullPage_.resultTabs->currentIndex() == 1;
  for (QWidget* panel : {fullControls_.targetPanel,
                         fullControls_.mappingPanel,
                         fullControls_.refinementPanel}) {
    if (panel != nullptr) {
      panel->setVisible(fullExpert);
    }
  }
  const bool mixedExpert = mixedPage_.resultTabs != nullptr &&
                           mixedPage_.resultTabs->currentIndex() == 1;
  for (QWidget* panel : {mixedControls_.targetPanel,
                         mixedControls_.segmentPanel,
                         mixedControls_.constraintsPanel}) {
    if (panel != nullptr) {
      panel->setVisible(mixedExpert);
    }
  }
  const auto placeExecutePanel = [](QFrame* panel, QWidget* spacer,
                                    QGridLayout* grid, bool expert) {
    if (panel == nullptr || grid == nullptr) {
      return;
    }
    if (spacer != nullptr) {
      spacer->setVisible(!expert);
    }
    grid->addWidget(panel, expert ? 1 : 0, expert ? 1 : 0,
                    expert ? 1 : 1, expert ? 1 : 1);
  };
  placeExecutePanel(fullControls_.executePanel,
                    fullControls_.executeSpacer, fullControls_.grid,
                    fullExpert);
  placeExecutePanel(mixedControls_.executePanel,
                    mixedControls_.executeSpacer, mixedControls_.grid,
                    mixedExpert);
}

XFoilInverseDesignWidget::Impl::ModePage*
XFoilInverseDesignWidget::Impl::modePageForWidget(QWidget* widget) {
  if (widget == fullPage_.page) {
    return &fullPage_;
  }
  if (widget == mixedPage_.page) {
    return &mixedPage_;
  }
  return nullptr;
}

void XFoilInverseDesignWidget::Impl::prepareModePageForShow(ModePage& page) {
  const InverseDesignMode pageMode =
      &page == &mixedPage_ ? InverseDesignMode::mixedInverse
                           : InverseDesignMode::fullInverse;
  mode_ = pageMode;
  // Move the shared transfer bar into this page's header before the page
  // children are shown and painted; the host handler is idempotent.
  Q_EMIT owner_->headerHostChanged();
  normalizeModePage(page);
}

void XFoilInverseDesignWidget::Impl::normalizeModePage(ModePage& page) {
  if (page.layoutNormalized || page.page == nullptr) {
    return;
  }
  owner_->ensurePolished();
  // Style-sheet-driven margins and size hints only exist after polish. The
  // deferred polish of a first-shown page would otherwise re-layout after
  // this normalization, so polish the whole subtree first.
  page.page->ensurePolished();
  const QList<QWidget*> descendants = page.page->findChildren<QWidget*>();
  for (QWidget* descendant : descendants) {
    descendant->ensurePolished();
  }
  if (owner_->layout() != nullptr) {
    owner_->layout()->activate();
  }
  if (modeTabs_->layout() != nullptr) {
    modeTabs_->layout()->activate();
  }
  QWidget* stack = page.page->parentWidget();
  page.page->resize(stack != nullptr ? stack->size() : modeTabs_->size());
  if (page.page->layout() != nullptr) {
    page.page->layout()->activate();
  }
  const int pageWidth = std::max(page.page->width(), modeTabs_->width());
  if (pageWidth <= 0) {
    return;
  }
  const int left = pageWidth * 40 / 100;
  if (page.resultSplitter != nullptr) {
    page.resultSplitter->setSizes({left, pageWidth - left});
  }
  if (page.cpDesignSplitter != nullptr) {
    page.cpDesignSplitter->setSizes({660, 330});
  }
  if (page.distributionsSplitter != nullptr) {
    page.distributionsSplitter->setSizes({260, 180});
  }
  const auto controlsHeight = [](QSplitter* splitter) {
    if (splitter == nullptr || splitter->count() == 0) {
      return 0;
    }
    return splitter->widget(0)->minimumSizeHint().height();
  };
  const int commonControlsHeight = std::max(
      {controlsHeight(fullPage_.operationsPlotSplitter),
       controlsHeight(mixedPage_.operationsPlotSplitter)});
  if (page.operationsPlotSplitter != nullptr) {
    int total = page.operationsPlotSplitter->height();
    if (total <= 0) {
      total = std::max(1, page.page->height() - 160);
    }
    const int top =
        std::min(commonControlsHeight, std::max(1, total - 1));
    page.operationsPlotSplitter->setSizes(
        {top, std::max(1, total - top)});
  }
  page.layoutNormalized = true;
}

void XFoilInverseDesignWidget::Impl::updateCpLegend(
    ModePage& page, bool viscousTarget) {
  if (page.cpLegend == nullptr) {
    return;
  }
  // The header only identifies the upper/lower colours. Line style and the
  // current-vs-viscous distinction live in the in-plot legend so the two can
  // never disagree.
  Q_UNUSED(viscousTarget);
  page.cpLegend->setText(QStringLiteral(
      "<span style='color:#c0392b'>\u25a0</span> Upper&nbsp; "
      "<span style='color:#1c548c'>\u25a0</span> Lower"));
  page.cpLegend->setStyleSheet(
      QStringLiteral("color: #333333; border: 1px solid #c8c8c8; "
                     "background: #ffffff; padding: 1px 4px;"));
}

void XFoilInverseDesignWidget::Impl::updateControls() {
  const bool has = snapshot_.has_value() && snapshot_->hasGeometry;
  const bool idle = has && !busy_;
  const auto setEnabled = [](QWidget* widget, bool enabled) {
    if (widget != nullptr) {
      widget->setEnabled(enabled);
    }
  };

  const bool cpDraft = cpEditing_;
  if (fullControls_.editCpTarget != nullptr) {
    fullControls_.editCpTarget->setVisible(!cpDraft);
  }
  for (QWidget* widget : {fullControls_.editCpControlPoints,
                          fullControls_.applyCpTarget,
                          fullControls_.cancelCpEditing}) {
    if (widget != nullptr) {
      widget->setVisible(cpDraft);
    }
  }
  setEnabled(fullControls_.editCpTarget, idle && !cpDraft);
  setEnabled(fullControls_.editCpControlPoints, idle && cpDraft);
  setEnabled(fullControls_.applyCpTarget, idle && cpDraft);
  setEnabled(fullControls_.cancelCpEditing, idle && cpDraft);
  setEnabled(fullControls_.editTarget, idle && !cpDraft);
  setEnabled(fullControls_.resetTarget, idle && !cpDraft);
  setEnabled(fullControls_.symmetry, idle && !cpDraft);
  setEnabled(fullControls_.slopeMatching, idle && !cpDraft);
  setEnabled(fullControls_.gapX, idle && !cpDraft);
  setEnabled(fullControls_.gapY, idle && !cpDraft);
  setEnabled(fullControls_.applyGap, idle && !cpDraft);
  setEnabled(fullControls_.teAngle, idle && !cpDraft);
  setEnabled(fullControls_.applyAngle, idle && !cpDraft);
  setEnabled(fullControls_.setSegment, idle && !cpDraft);
  setEnabled(fullControls_.clearSegment, idle && !cpDraft);
  setEnabled(fullControls_.smooth, idle && !cpDraft);
  setEnabled(fullControls_.filter, idle && !cpDraft);
  setEnabled(fullControls_.execute, idle && !cpDraft);
  setEnabled(fullControls_.perturb, idle && !cpDraft);
  setEnabled(fullControls_.spectrum, idle);
  setEnabled(fullControls_.operatingSpec, idle);
  setEnabled(fullControls_.createCpFromAnalysis, idle);
  const bool fullJob =
      busy_ && (activeJobKind_ == JobKind::execute ||
                activeJobKind_ == JobKind::perturb);
  setEnabled(fullControls_.cancel, fullJob && !cancelling_);
  if (fullControls_.cancel != nullptr) {
    fullControls_.cancel->setVisible(fullJob);
    fullControls_.cancel->setText(
        cancelling_ ? QStringLiteral("Cancelling\u2026")
                    : QStringLiteral("Cancel"));
  }

  const bool cpRegionDraft = cpRegionEditing_;
  if (mixedControls_.selectCpRegion != nullptr) {
    mixedControls_.selectCpRegion->setVisible(!cpRegionDraft);
  }
  if (mixedControls_.setCpRegion != nullptr) {
    mixedControls_.setCpRegion->setVisible(!cpRegionDraft);
  }
  for (QWidget* widget : {mixedControls_.editCpRegionPoints,
                          mixedControls_.applyCpRegion,
                          mixedControls_.cancelCpRegion}) {
    if (widget != nullptr) {
      widget->setVisible(cpRegionDraft);
    }
  }
  setEnabled(mixedControls_.selectCpRegion, idle && !cpRegionDraft);
  setEnabled(mixedControls_.setCpRegion,
             idle && !cpRegionDraft && !cpRegionPicking_);
  setEnabled(mixedControls_.editCpRegionPoints, idle && cpRegionDraft);
  setEnabled(mixedControls_.applyCpRegion, idle && cpRegionDraft);
  setEnabled(mixedControls_.cancelCpRegion, idle && cpRegionDraft);
  setEnabled(mixedControls_.resetCpTarget, idle);
  setEnabled(mixedControls_.createCpFromAnalysis, idle);
  setEnabled(mixedControls_.editTarget, idle && !cpRegionDraft);
  setEnabled(mixedControls_.resetTarget, idle);
  setEnabled(mixedControls_.markSegment,
             idle && !cpRegionDraft && !cpRegionPicking_);
  setEnabled(mixedControls_.setSegment, idle && !cpRegionDraft);
  setEnabled(mixedControls_.clearSegment, idle && !cpRegionDraft);
  setEnabled(mixedControls_.smooth, idle && !cpRegionDraft);
  setEnabled(mixedControls_.slopeMatching, idle && !cpRegionDraft);
  setEnabled(mixedControls_.endpointCurvature, idle && !cpRegionDraft);
  setEnabled(mixedControls_.maxIterations, idle && !cpRegionDraft);
  const bool mixedSegment =
      snapshot_.has_value() && snapshot_->mixedSegment.has_value();
  setEnabled(mixedControls_.execute,
             idle && mixedSegment && !cpRegionDraft &&
                 mixedIterationLimitValid());
  setEnabled(mixedControls_.restore,
             idle && !cpRegionDraft && snapshot_.has_value() &&
                 snapshot_->mixedCanRestore);
  const bool mixedJob =
      busy_ && activeJobKind_ == JobKind::mixedExecute;
  setEnabled(mixedControls_.cancel, mixedJob && !cancelling_);
  if (mixedControls_.cancel != nullptr) {
    mixedControls_.cancel->setVisible(mixedJob);
    mixedControls_.cancel->setText(
        cancelling_ ? QStringLiteral("Cancelling\u2026")
                    : QStringLiteral("Cancel"));
  }
  if (mixedControls_.execute != nullptr) {
    mixedControls_.execute->setText(
        busy_ && activeJobKind_ == JobKind::mixedExecute
            ? QStringLiteral("Executing\u2026")
            : QStringLiteral("Execute Mixed Inverse"));
  }
  fullPage_.resetButton->setEnabled(
      idle && !cpDraft && snapshot_.has_value() &&
      snapshot_->fullDirty);
  mixedPage_.resetButton->setEnabled(
      idle && !cpRegionDraft && snapshot_.has_value() &&
      snapshot_->mixedDirty);

  if (fullControls_.execute != nullptr) {
    if (busy_ && activeJobKind_ == JobKind::execute) {
      fullControls_.execute->setText(
          QStringLiteral("Executing\u2026"));
    } else {
      fullControls_.execute->setText(
          QStringLiteral("Execute Full Inverse"));
    }
  }
  if (fullControls_.perturb != nullptr) {
    if (busy_ && activeJobKind_ == JobKind::perturb) {
      fullControls_.perturb->setText(
          QStringLiteral("Executing\u2026"));
    } else {
      fullControls_.perturb->setText(
          QStringLiteral("Perturb and Execute\u2026"));
    }
  }
}

void XFoilInverseDesignWidget::Impl::setStatus(const QString& text,
                                               const QString& tooltip) {
  (void)tooltip;
  Q_EMIT owner_->statusMessageChanged(text);
}

void XFoilInverseDesignWidget::Impl::reportError(const Error& error) {
  const QString message = QString::fromStdString(error.message);
  Q_EMIT owner_->errorOccurred(message);
}

void XFoilInverseDesignWidget::Impl::reportWarning(const QString& message) {
  Q_EMIT owner_->errorOccurred(message);
}

void XFoilInverseDesignWidget::Impl::setMixedStatus(
    const QString& text, const QString& tooltip) {
  (void)tooltip;
  Q_EMIT owner_->statusMessageChanged(text);
}

void XFoilInverseDesignWidget::Impl::reportMixedError(
    const Error& error) {
  const QString message = QString::fromStdString(error.message);
  Q_EMIT owner_->errorOccurred(message);
}

bool XFoilInverseDesignWidget::Impl::mixedIterationLimitValid() const {
  return mixedIterationLimit() > 0;
}

int XFoilInverseDesignWidget::Impl::mixedIterationLimit() const {
  if (mixedControls_.maxIterations == nullptr) {
    return -1;
  }
  const QString text =
      mixedControls_.maxIterations->text().trimmed();
  if (text.isEmpty()) {
    return -1;
  }
  bool ok = false;
  int value = text.toInt(&ok);
  if (!ok) {
    value = QLocale::system().toInt(text, &ok);
  }
  if (!ok) {
    value = QLocale::c().toInt(text, &ok);
  }
  return ok ? value : -1;
}

void XFoilInverseDesignWidget::Impl::openMixedTargetDialog() {
  if (busy_ || cpRegionEditing_ || cpRegionPicking_ ||
      !snapshot_.has_value()) {
    return;
  }
  InverseMixedTargetDialog dialog(snapshot_->mixedTarget,
                                    snapshot_->mixedSegment, owner_);
  dialog.setApplyCallback(
      [this](const InverseTargetDistribution& target) {
        const Result<void> result = invokeSync([this, target]() {
          return worker_->setMixedTargetDistribution(target);
        });
        if (result.isOk()) {
          setMixedStatus(QStringLiteral("Target Q updated"));
        }
        return result;
      });
  dialog.exec();
}

void XFoilInverseDesignWidget::Impl::resetMixedTarget() {
  clearSelectedRegionState();
  externalSelectedCpBasis_.reset();
  externalSelectedCpBasisHint_.clear();
  externalSelectedCpBasisViscous_ = false;
  (void)runMixedSync(
      [this]() { return worker_->resetMixedCpTargetToCurrent(); },
      QStringLiteral("Target reset to current Q; segment cleared"));
}

void XFoilInverseDesignWidget::Impl::openMixedSegmentDialog() {
  if (busy_ || !snapshot_.has_value()) {
    return;
  }
  const std::size_t count = snapshot_->mixedTarget.points.size();
  if (count == 0) {
    return;
  }
  InverseSegmentDialog dialog(count, owner_);
  if (snapshot_->mixedSegment.has_value()) {
    dialog.setSegment(*snapshot_->mixedSegment);
  } else {
    dialog.setSegment(InverseTargetSegment{0, count - 1});
  }
  dialog.setApplyCallback(
      [this](const InverseTargetSegment& segment) {
        const Result<void> result = invokeSync([this, segment]() {
          return worker_->setMixedTargetSegment(segment.firstIndex,
                                                segment.lastIndex);
        });
        if (result.isOk()) {
          setMixedStatus(QStringLiteral("Target segment set"));
        }
        return result;
      });
  dialog.exec();
}

void XFoilInverseDesignWidget::Impl::clearMixedSegment() {
  stopMixedMark();
  (void)runMixedSync(
      [this]() { return worker_->clearMixedTargetSegment(); },
      QStringLiteral("Target segment cleared"));
}

void XFoilInverseDesignWidget::Impl::smoothMixedSegment() {
  stopMixedMark();
  (void)runMixedSync(
      [this]() { return worker_->smoothMixedTargetSegment(); },
      QStringLiteral("Target smoothed"));
}

void XFoilInverseDesignWidget::Impl::startMixedMark() {
  if (busy_ || cpRegionEditing_ || cpRegionPicking_ ||
      !snapshot_.has_value()) {
    if (mixedControls_.markSegment != nullptr) {
      mixedControls_.markSegment->setChecked(false);
    }
    return;
  }
  if (mixedMarkActive_) {
    cancelMixedMark();
    return;
  }
  mixedMarkActive_ = true;
  mixedMarkFirst_.reset();
  if (mixedControls_.markSegment != nullptr) {
    mixedControls_.markSegment->setChecked(true);
  }
  mixedPage_.distributionView->setTemporaryPoint(std::nullopt);
  mixedPage_.distributionView->setMarkerSelectionMode(true);
  setMixedStatus(QStringLiteral("Select first target point"));
}

void XFoilInverseDesignWidget::Impl::stopMixedMark() {
  if (mixedControls_.markSegment != nullptr) {
    mixedControls_.markSegment->setChecked(false);
  }
  if (!mixedMarkActive_) {
    return;
  }
  mixedMarkActive_ = false;
  mixedMarkFirst_.reset();
  if (mixedPage_.distributionView != nullptr) {
    mixedPage_.distributionView->setMarkerSelectionMode(false);
    mixedPage_.distributionView->setTemporaryPoint(std::nullopt);
  }
}

void XFoilInverseDesignWidget::Impl::cancelMixedMark() {
  if (!mixedMarkActive_) {
    return;
  }
  stopMixedMark();
  setMixedStatus(QStringLiteral("Selection cancelled"));
}

void XFoilInverseDesignWidget::Impl::onMixedPointSelected(
    std::size_t index) {
  if (!mixedMarkActive_ || busy_ || !snapshot_.has_value()) {
    return;
  }
  if (!mixedMarkFirst_.has_value()) {
    mixedMarkFirst_ = index;
    mixedPage_.distributionView->setTemporaryPoint(index);
    setMixedStatus(QStringLiteral("Select second target point"));
    return;
  }
  std::size_t first = *mixedMarkFirst_;
  std::size_t last = index;
  if (first > last) {
    std::swap(first, last);
  }
  stopMixedMark();
  const Result<void> result = invokeSync([this, first, last]() {
    return worker_->setMixedTargetSegment(first, last);
  });
  if (result.isOk()) {
    setMixedStatus(QStringLiteral("Target segment set"));
  } else {
    reportMixedError(result.error());
  }
}

void XFoilInverseDesignWidget::Impl::startMixedExecute() {
  if (busy_ || cpRegionEditing_ || cpRegionPicking_ ||
      !snapshot_.has_value() || !snapshot_->mixedSegment.has_value()) {
    return;
  }
  if (!mixedIterationLimitValid()) {
    reportWarning(
        QStringLiteral("Enter a positive maximum iteration count."));
    return;
  }
  const int limit = mixedIterationLimit();
  stopMixedMark();
  busy_ = true;
  cancelling_ = false;
  activeJobKind_ = JobKind::mixedExecute;
  activeJobId_ = ++lastJobId_;
  Q_EMIT owner_->busyChanged(true);
  setMixedStatus(QStringLiteral("Executing Mixed Inverse\u2026"));
  updateControls();
  const qulonglong jobId = activeJobId_;
  const bool invoked = QMetaObject::invokeMethod(
      worker_,
      [this, jobId, limit]() {
        worker_->runMixedExecute(jobId,
                                 static_cast<std::size_t>(limit));
      },
      Qt::QueuedConnection);
  if (!invoked) {
    busy_ = false;
    activeJobKind_ = JobKind::none;
    Q_EMIT owner_->busyChanged(false);
    reportMixedError(workerFailureError());
    updateControls();
  }
}

void XFoilInverseDesignWidget::Impl::restoreMixed() {
  (void)runMixedSync(
      [this]() { return worker_->restoreMixedBeforeLastExecute(); },
      QStringLiteral("Geometry restored"));
}

void XFoilInverseDesignWidget::Impl::openTargetDialog() {
  if (busy_ || !snapshot_.has_value()) {
    return;
  }
  InverseTargetDialog dialog(snapshot_->fullDefinition, owner_);
  dialog.setApplyCallback(
      [this](const FullInverseDesignDefinition& definition) {
        const Result<void> result = invokeSync([this, definition]() {
          return worker_->setFullDesignDefinition(definition);
        });
        if (result.isOk()) {
          setStatus(QStringLiteral("Applied"));
        }
        return result;
      });
  dialog.exec();
}

void XFoilInverseDesignWidget::Impl::openPerturbDialog() {
  if (busy_ || !snapshot_.has_value()) {
    return;
  }
  InversePerturbDialog dialog(owner_);
  dialog.setRequest(lastPerturb_);
  if (dialog.exec() != QDialog::Accepted) {
    return;
  }
  const Result<InversePerturbRequest> request = dialog.request();
  if (request.isErr()) {
    reportError(request.error());
    return;
  }
  lastPerturb_ = request.value();
  startPerturb(request.value());
}

void XFoilInverseDesignWidget::Impl::openSegmentDialog() {
  if (busy_ || !snapshot_.has_value()) {
    return;
  }
  const std::size_t count =
      snapshot_->fullDefinition.designDistribution.points.size();
  if (count == 0) {
    return;
  }
  InverseSegmentDialog dialog(count, owner_);
  if (snapshot_->fullHasSegment) {
    dialog.setSegment(snapshot_->fullSegment);
  } else {
    dialog.setSegment(InverseTargetSegment{0, count - 1});
  }
  dialog.setApplyCallback(
      [this](const InverseTargetSegment& segment) {
        const Result<void> result = invokeSync([this, segment]() {
          return worker_->setFullTargetSegment(segment.firstIndex,
                                               segment.lastIndex);
        });
        if (result.isOk()) {
          setStatus(QStringLiteral("Applied"));
        }
        return result;
      });
  dialog.exec();
}

void XFoilInverseDesignWidget::Impl::openSpectrumDialog() {
  if (busy_ || !snapshot_.has_value()) {
    return;
  }
  auto result = invokeWorker(
      [this]() { return worker_->coefficientSpectrum(); });
  if (!result.has_value()) {
    reportError(workerFailureError());
    return;
  }
  if (result->isErr()) {
    reportError(result->error());
    return;
  }
  InverseSpectrumDialog dialog(result->value(), owner_);
  dialog.exec();
}

void XFoilInverseDesignWidget::Impl::applyGap() {
  double dx = 0.0;
  double dy = 0.0;
  if (!parseNumber(fullControls_.gapX->text(), dx) ||
      !parseNumber(fullControls_.gapY->text(), dy)) {
    reportWarning(QStringLiteral("TE gap values must be finite numbers."));
    return;
  }
  (void)runSync(
      [this, dx, dy]() {
        return worker_->setFullTrailingEdgeGap(dx, dy);
      },
      QStringLiteral("Applied"));
}

void XFoilInverseDesignWidget::Impl::applyAngle() {
  double degrees = 0.0;
  if (!parseNumber(fullControls_.teAngle->text(), degrees)) {
    reportWarning(QStringLiteral("TE angle must be a finite number."));
    return;
  }
  (void)runSync(
      [this, degrees]() {
        return worker_->setFullTrailingEdgeAngle(degrees);
      },
      QStringLiteral("Applied"));
}

void XFoilInverseDesignWidget::Impl::startExecute() {
  if (busy_ || !snapshot_.has_value() || !snapshot_->hasGeometry) {
    return;
  }
  stopMixedMark();
  busy_ = true;
  cancelling_ = false;
  activeJobKind_ = JobKind::execute;
  activeJobId_ = ++lastJobId_;
  Q_EMIT owner_->busyChanged(true);
  setStatus(QStringLiteral("Executing\u2026"));
  updateControls();
  const qulonglong jobId = activeJobId_;
  const bool invoked = QMetaObject::invokeMethod(
      worker_, [this, jobId]() { worker_->runFullExecute(jobId); },
      Qt::QueuedConnection);
  if (!invoked) {
    busy_ = false;
    activeJobKind_ = JobKind::none;
    Q_EMIT owner_->busyChanged(false);
    reportError(workerFailureError());
    updateControls();
  }
}

void XFoilInverseDesignWidget::Impl::startPerturb(
    const InversePerturbRequest& request) {
  if (busy_ || !snapshot_.has_value() || !snapshot_->hasGeometry) {
    return;
  }
  stopMixedMark();
  busy_ = true;
  cancelling_ = false;
  activeJobKind_ = JobKind::perturb;
  activeJobId_ = ++lastJobId_;
  Q_EMIT owner_->busyChanged(true);
  setStatus(QStringLiteral("Executing\u2026"));
  updateControls();
  const qulonglong jobId = activeJobId_;
  const std::size_t modeIndex = request.modeIndex;
  const double realIncrement = request.realIncrement;
  const double imaginaryIncrement = request.imaginaryIncrement;
  const bool invoked = QMetaObject::invokeMethod(
      worker_,
      [this, jobId, modeIndex, realIncrement, imaginaryIncrement]() {
        worker_->runFullPerturbAndExecute(
            jobId, modeIndex, realIncrement, imaginaryIncrement);
      },
      Qt::QueuedConnection);
  if (!invoked) {
    busy_ = false;
    activeJobKind_ = JobKind::none;
    Q_EMIT owner_->busyChanged(false);
    reportError(workerFailureError());
    updateControls();
  }
}

void XFoilInverseDesignWidget::Impl::cancelJob() {
  if (!busy_ || cancelling_) {
    return;
  }
  cancelling_ = true;
  worker_->requestCancellation();
  setStatus(QStringLiteral("Cancelling\u2026"));
  updateControls();
}

void XFoilInverseDesignWidget::Impl::onJobProgress(
    qulonglong jobId, InverseJobProgress progress) {
  if (!busy_ || jobId != activeJobId_) {
    return;
  }
  if (activeJobKind_ == JobKind::mixedExecute) {
    if (progress.progress.iterationLimit.has_value()) {
      setMixedStatus(
          QStringLiteral("Mixed Inverse \u2014 Iteration %1 of %2")
              .arg(progress.progress.iteration)
              .arg(*progress.progress.iterationLimit));
    } else {
      setMixedStatus(
          QStringLiteral("Mixed Inverse \u2014 Iteration %1")
              .arg(progress.progress.iteration));
    }
    return;
  }
  QString text = QStringLiteral("Full Inverse \u2014 Iteration %1")
                     .arg(progress.progress.iteration);
  if (progress.progress.residual.has_value()) {
    text += QStringLiteral(
                " \u2014 Max coefficient increment: %1")
                .arg(numberText(*progress.progress.residual));
  }
  setStatus(text);
}

void XFoilInverseDesignWidget::Impl::onJobFinished(
    qulonglong jobId, bool success, Error error,
    InverseWorkerSnapshot snapshot) {
  if (jobId != activeJobId_) {
    return;
  }
  const JobKind finishedKind = activeJobKind_;
  busy_ = false;
  cancelling_ = false;
  activeJobKind_ = JobKind::none;
  snapshot_ = std::move(snapshot);
  refreshAll(success);
  if (finishedKind == JobKind::mixedExecute) {
    if (success) {
      if (snapshot_->mixedDiagnostics.status ==
          InverseConvergenceStatus::converged) {
        setMixedStatus(QStringLiteral("Mixed Inverse completed"));
      } else if (snapshot_->mixedDiagnostics.status ==
                 InverseConvergenceStatus::notConverged) {
        reportWarning(QStringLiteral("Mixed Inverse did not converge"));
      } else {
        setMixedStatus(QStringLiteral("Mixed Inverse completed"));
      }
    } else if (error.category == ErrorCategory::cancelled) {
      setMixedStatus(QStringLiteral("Mixed Inverse cancelled"),
                     QString::fromStdString(error.code));
    } else {
      reportMixedError(error);
    }
  } else if (success) {
    if (snapshot_->fullDiagnostics.status ==
        InverseConvergenceStatus::converged) {
      setStatus(QStringLiteral("Full inverse completed"));
    } else if (snapshot_->fullDiagnostics.status ==
               InverseConvergenceStatus::notConverged) {
      reportWarning(QStringLiteral("Full inverse did not converge"));
    } else {
      setStatus(QStringLiteral("Full inverse completed"));
    }
  } else if (error.category == ErrorCategory::cancelled) {
    setStatus(QStringLiteral("Full inverse cancelled"),
              QString::fromStdString(error.code));
  } else {
    reportError(error);
  }
  updateControls();
  Q_EMIT owner_->busyChanged(false);
}

XFoilInverseDesignWidget::XFoilInverseDesignWidget(QWidget* parent)
    : QWidget(parent), impl_(std::make_unique<Impl>(this)) {
  setObjectName(QStringLiteral("inverseDesignWidget"));
  setMinimumSize(640, 420);
  impl_->build();
}

XFoilInverseDesignWidget::~XFoilInverseDesignWidget() = default;

Result<void> XFoilInverseDesignWidget::applySetup(
    InverseDesignWorkflowSetup setup) {
  return impl_->applySetup(std::move(setup));
}

Result<void> XFoilInverseDesignWidget::applySetupWithAnalysisCp(
    InverseDesignWorkflowSetup setup,
    const SurfaceDistribution& distribution) {
  if (QThread::currentThread() != thread()) {
    return Result<void>::fail(wrongThreadError());
  }
  if (impl_->busy_) {
    return Result<void>::fail(busyError());
  }
  const double mach = setup.cpConversionMachNumber;
  const Result<InverseCpTarget> converted =
      inverseCpTargetFromSurfaceDistribution(distribution);
  if (converted.isErr()) {
    return Result<void>::fail(converted.error());
  }
  InverseCpConversionContext context;
  context.machNumber = mach;
  const Result<void> range =
      validateInverseCpTarget(converted.value(), context);
  if (range.isErr()) {
    return Result<void>::fail(range.error());
  }
  const bool viscous =
      distribution.kind == SurfaceDistributionKind::viscous;
  std::optional<InverseCpTarget> selectedBasis;
  if (!viscous ||
      setup.fullInitialTarget == InverseFullInitialTarget::transferredCp) {
    selectedBasis = converted.value();
  }
  return impl_->applySetup(std::move(setup), converted.value(),
                           selectedBasis, viscous);
}

bool XFoilInverseDesignWidget::hasGeometry() const noexcept {
  return impl_->snapshot_.has_value() && impl_->snapshot_->hasGeometry;
}

std::optional<geometry::AirfoilGeometry>
XFoilInverseDesignWidget::sourceGeometry() const {
  if (!impl_->snapshot_.has_value() || !impl_->snapshot_->hasGeometry) {
    return std::nullopt;
  }
  return impl_->snapshot_->fullSource;
}

std::optional<double> XFoilInverseDesignWidget::cpMachNumber() const {
  if (!impl_->snapshot_.has_value()) {
    return std::nullopt;
  }
  return impl_->snapshot_->cpMachNumber;
}

bool XFoilInverseDesignWidget::hasLocalCpDraft() const noexcept {
  return impl_->cpEditing_ || impl_->cpComparison_ ||
         impl_->cpRegionEditing_ || impl_->cpRegionPicking_ ||
         impl_->cpRegionDraft_ != nullptr;
}

InverseDesignMode XFoilInverseDesignWidget::currentMode() const noexcept {
  return impl_->mode_;
}

QWidget* XFoilInverseDesignWidget::transferActionHost() const {
  return impl_ != nullptr ? impl_->transferActionHost() : nullptr;
}

void XFoilInverseDesignWidget::setCurrentMode(InverseDesignMode mode) {
  impl_->cancelMixedMark();
  const int index = mode == InverseDesignMode::mixedInverse ? 1 : 0;
  if (impl_->modeTabs_->currentIndex() != index) {
    impl_->modeTabs_->setCurrentIndex(index);
  }
  impl_->mode_ = mode;
}

bool XFoilInverseDesignWidget::fullInverseDirty() const noexcept {
  return impl_->snapshot_.has_value() && impl_->snapshot_->fullDirty;
}

bool XFoilInverseDesignWidget::mixedInverseDirty() const noexcept {
  return impl_->snapshot_.has_value() && impl_->snapshot_->mixedDirty;
}

bool XFoilInverseDesignWidget::isDirty() const noexcept {
  if (impl_->mode_ == InverseDesignMode::fullInverse) {
    return fullInverseDirty();
  }
  return mixedInverseDirty();
}

std::optional<geometry::AirfoilGeometry>
XFoilInverseDesignWidget::activeOutputGeometry() const {
  if (!impl_->snapshot_.has_value() ||
      !impl_->snapshot_->hasGeometry) {
    return std::nullopt;
  }
  if (impl_->mode_ == InverseDesignMode::fullInverse) {
    return impl_->snapshot_->fullHasResult
               ? impl_->snapshot_->fullResult
               : impl_->snapshot_->fullSource;
  }
  return impl_->snapshot_->mixedWorking;
}

Result<void> XFoilInverseDesignWidget::resetActiveModeToSource() {
  return impl_->resetMode(impl_->mode_);
}

void XFoilInverseDesignWidget::setShowSourceAirfoil(bool visible) {
  impl_->showSource_ = visible;
  QSignalBlocker fullBlocker(impl_->fullPage_.showSourceCheck);
  QSignalBlocker mixedBlocker(impl_->mixedPage_.showSourceCheck);
  impl_->fullPage_.showSourceCheck->setChecked(visible);
  impl_->mixedPage_.showSourceCheck->setChecked(visible);
  impl_->fullPage_.geometryView->setShowSourceAirfoil(visible);
  impl_->mixedPage_.geometryView->setShowSourceAirfoil(visible);
}

bool XFoilInverseDesignWidget::showSourceAirfoil() const {
  return impl_->showSource_;
}

bool XFoilInverseDesignWidget::isBusy() const noexcept {
  return impl_->busy_;
}

bool XFoilInverseDesignWidget::activeModeHasResult() const noexcept {
  if (!impl_->snapshot_.has_value()) {
    return false;
  }
  return impl_->mode_ == InverseDesignMode::fullInverse
             ? impl_->snapshot_->fullHasResult
             : impl_->snapshot_->mixedHasResult;
}

std::optional<InverseWorkflowResultSnapshot>
XFoilInverseDesignWidget::activeExecuteResult() const {
  if (!impl_->snapshot_.has_value()) {
    return std::nullopt;
  }
  const InverseWorkerSnapshot& snapshot = *impl_->snapshot_;
  InverseWorkflowResultSnapshot result;
  if (impl_->mode_ == InverseDesignMode::fullInverse) {
    if (!snapshot.fullHasResult) {
      return std::nullopt;
    }
    result.mode = InverseDesignMode::fullInverse;
    result.geometry = snapshot.fullResult;
    result.status =
        snapshot.fullDiagnostics.status ==
                InverseConvergenceStatus::converged
            ? InverseWorkflowResultStatus::converged
            : (snapshot.fullDiagnostics.status ==
                       InverseConvergenceStatus::notConverged
                   ? InverseWorkflowResultStatus::notConverged
                   : InverseWorkflowResultStatus::notRun);
    result.iterations = snapshot.fullDiagnostics.iterations;
    return result;
  }
  if (!snapshot.mixedHasResult) {
    return std::nullopt;
  }
  result.mode = InverseDesignMode::mixedInverse;
  result.geometry = snapshot.mixedResult;
  result.status =
      snapshot.mixedDiagnostics.status ==
              InverseConvergenceStatus::converged
          ? InverseWorkflowResultStatus::converged
          : (snapshot.mixedDiagnostics.status ==
                     InverseConvergenceStatus::notConverged
                 ? InverseWorkflowResultStatus::notConverged
                 : InverseWorkflowResultStatus::notRun);
  result.iterations = snapshot.mixedDiagnostics.iterations;
  return result;
}

Result<void>
XFoilInverseDesignWidget::markActiveModeTransferredClean() {
  if (QThread::currentThread() != thread()) {
    return Result<void>::fail(wrongThreadError());
  }
  if (impl_->busy_) {
    return Result<void>::fail(busyError());
  }
  auto result = impl_->invokeWorker([this]() {
    return impl_->worker_->markCleanMode(
        impl_->mode_ == InverseDesignMode::fullInverse ? 0 : 1);
  });
  if (!result.has_value()) {
    return Result<void>::fail(workerFailureError());
  }
  if (result->isErr()) {
    return Result<void>::fail(result->error());
  }
  impl_->snapshot_ = std::move(result->value());
  impl_->refreshAll(false);
  return Result<void>::ok();
}

Result<void> XFoilInverseDesignWidget::openFullCpDraftFromExternalTarget(
    const InverseCpTarget& target,
    const InverseCpConversionContext& context,
    const QString& originHint) {
  if (QThread::currentThread() != thread()) {
    return Result<void>::fail(wrongThreadError());
  }
  if (impl_->busy_) {
    return Result<void>::fail(busyError());
  }
  if (impl_->mode_ != InverseDesignMode::fullInverse) {
    return Result<void>::fail(Error::make(
        ErrorCategory::invalidState, "gui.wrongInverseMode",
        "The Full cp draft requires Full cp-Distribution mode.",
        "inverse.cpDraft"));
  }
  if (!impl_->snapshot_.has_value() || !impl_->snapshot_->hasGeometry ||
      !impl_->snapshot_->fullCpSnapshot.has_value()) {
    return Result<void>::fail(Error::make(
        ErrorCategory::invalidState, "gui.cpDraftUnavailable",
        "No inverse geometry is available for a Full cp draft.",
        "inverse.cpDraft"));
  }
  if (!std::isfinite(context.machNumber) || context.machNumber < 0.0 ||
      context.machNumber >= 1.0 ||
      std::abs(context.machNumber - impl_->snapshot_->cpMachNumber) >
          1.0e-12) {
    return Result<void>::fail(Error::make(
        ErrorCategory::invalidArgument, "gui.cpMachMismatch",
        "The Cp conversion Mach number does not match the Inverse setup.",
        "inverse.cpDraft"));
  }
  const FullInverseCpSnapshot& cp = *impl_->snapshot_->fullCpSnapshot;
  const Result<InverseCpTarget> normalized =
      withExternalStagnationAnchor(target, cp.stagnation);
  if (normalized.isErr()) {
    return Result<void>::fail(normalized.error());
  }
  const Result<void> range =
      validateInverseCpTarget(normalized.value(), context);
  if (range.isErr()) {
    return Result<void>::fail(range.error());
  }
  auto draft = std::make_unique<FullCpDraft>();
  std::string error;
  if (!draft->begin(normalized.value(), cp.stagnation, error)) {
    return Result<void>::fail(Error::make(
        ErrorCategory::invalidArgument, "gui.invalidExternalCpTarget",
        error.c_str(), "inverse.cpDraft"));
  }
  if (impl_->cpEditing_ || impl_->cpComparison_) {
    impl_->cancelFullCpEditing();
  }
  impl_->cpDraftFromExternal_ = false;
  impl_->cpDraft_ = std::move(draft);
  impl_->cpDraftFromExternal_ = true;
  impl_->cpEditing_ = true;
  impl_->cpComparison_ = false;
  impl_->cpActiveNode_.reset();
  impl_->cpUndoDrag_.reset();
  impl_->fullPage_.cpView->setEditingEnabled(true);
  impl_->refreshFull(false);
  impl_->updateControls();
  impl_->setStatus(originHint.isEmpty()
                       ? QStringLiteral("External Cp target opened")
                       : originHint);
  return Result<void>::ok();
}

Result<void> XFoilInverseDesignWidget::setSelectedCpEditingBasis(
    const InverseCpTarget& target,
    const InverseCpConversionContext& context,
    const QString& originHint) {
  if (QThread::currentThread() != thread()) {
    return Result<void>::fail(wrongThreadError());
  }
  if (impl_->busy_) {
    return Result<void>::fail(busyError());
  }
  if (impl_->mode_ != InverseDesignMode::mixedInverse) {
    return Result<void>::fail(Error::make(
        ErrorCategory::invalidState, "gui.wrongInverseMode",
        "The Selected cp basis requires Selected cp-Region mode.",
        "inverse.cpDraft"));
  }
  if (!impl_->snapshot_.has_value() || !impl_->snapshot_->hasGeometry ||
      !impl_->snapshot_->mixedCpSnapshot.has_value()) {
    return Result<void>::fail(Error::make(
        ErrorCategory::invalidState, "gui.cpDraftUnavailable",
        "No inverse geometry is available for a Selected cp basis.",
        "inverse.cpDraft"));
  }
  if (!std::isfinite(context.machNumber) || context.machNumber < 0.0 ||
      context.machNumber >= 1.0 ||
      std::abs(context.machNumber - impl_->snapshot_->cpMachNumber) >
          1.0e-12) {
    return Result<void>::fail(Error::make(
        ErrorCategory::invalidArgument, "gui.cpMachMismatch",
        "The Cp conversion Mach number does not match the Inverse setup.",
        "inverse.cpDraft"));
  }
  const Result<void> structure =
      validateInverseCpTargetStructure(target);
  if (structure.isErr()) {
    return Result<void>::fail(structure.error());
  }
  const Result<InverseCpTarget> normalized =
      withExternalStagnationAnchor(
          target,
          impl_->snapshot_->fullCpSnapshot.has_value()
              ? impl_->snapshot_->fullCpSnapshot->stagnation
              : impl_->snapshot_->mixedCpSnapshot->stagnation);
  if (normalized.isErr()) {
    return Result<void>::fail(normalized.error());
  }
  const Result<void> range =
      validateInverseCpTarget(normalized.value(), context);
  if (range.isErr()) {
    return Result<void>::fail(range.error());
  }
  if (impl_->cpRegionEditing_ || impl_->cpRegionPicking_ ||
      impl_->cpRegionDraft_ != nullptr) {
    impl_->clearSelectedRegionState();
  }
  impl_->externalSelectedCpBasis_ = normalized.value();
  impl_->externalSelectedCpBasisHint_ = originHint;
  impl_->externalSelectedCpBasisViscous_ = false;
  impl_->refreshMixed(false);
  impl_->updateControls();
  const bool hasSegment =
      impl_->snapshot_->mixedCpSnapshot->targetSegment.has_value();
  impl_->setMixedStatus(
      hasSegment
          ? QStringLiteral("Analysis Cp loaded; the existing workspace "
                           "target takes precedence")
          : QStringLiteral("Analysis Cp loaded as region-editing basis"));
  return Result<void>::ok();
}

Result<void> XFoilInverseDesignWidget::openAnalysisCpTarget(
    const SurfaceDistribution& distribution,
    double machNumber) {
  if (QThread::currentThread() != thread()) {
    return Result<void>::fail(wrongThreadError());
  }
  if (impl_->busy_) {
    return Result<void>::fail(busyError());
  }
  const Result<InverseCpTarget> converted =
      inverseCpTargetFromSurfaceDistribution(distribution);
  if (converted.isErr()) {
    return Result<void>::fail(converted.error());
  }
  InverseCpConversionContext context;
  context.machNumber = machNumber;
  if (impl_->mode_ == InverseDesignMode::fullInverse) {
    return openFullCpDraftFromExternalTarget(
        converted.value(), context,
        QStringLiteral("Analysis Cp opened as Full cp target"));
  }
  const Result<void> loaded = setSelectedCpEditingBasis(
      converted.value(), context,
      QStringLiteral("Analysis Cp loaded as Selected-region basis"));
  if (loaded.isOk()) {
    impl_->externalSelectedCpBasisViscous_ =
        distribution.kind == SurfaceDistributionKind::viscous;
    impl_->refreshMixed(false);
  }
  return loaded;
}

void XFoilInverseDesignWidget::clearExternalCpDrafts() {
  if (QThread::currentThread() != thread() || impl_->busy_) {
    return;
  }
  impl_->clearExternalCpDraftState();
  impl_->externalSelectedCpBasis_.reset();
  impl_->externalSelectedCpBasisHint_.clear();
  impl_->refreshMixed(false);
  impl_->updateControls();
}

void XFoilInverseDesignWidget::cancelLocalCpDrafts() {
  if (QThread::currentThread() != thread() || impl_->busy_) {
    return;
  }
  if (impl_->cpEditing_ || impl_->cpComparison_) {
    impl_->cancelFullCpEditing();
  }
  impl_->clearSelectedRegionState();
  impl_->clearExternalCpDraftState();
  impl_->externalSelectedCpBasis_.reset();
  impl_->externalSelectedCpBasisHint_.clear();
  impl_->refreshAll(false);
  impl_->updateControls();
}

void XFoilInverseDesignWidget::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  if (!impl_->firstShow_) {
    return;
  }
  impl_->firstShow_ = false;
  impl_->normalizeModePage(impl_->mode_ == InverseDesignMode::mixedInverse
                               ? impl_->mixedPage_
                               : impl_->fullPage_);
  impl_->refreshAll(true);
}

bool XFoilInverseDesignWidget::eventFilter(QObject* watched, QEvent* event) {
  if (event->type() == QEvent::Show && impl_ != nullptr) {
    Impl::ModePage* page = impl_->modePageForWidget(
        qobject_cast<QWidget*>(watched));
    if (page != nullptr) {
      impl_->prepareModePageForShow(*page);
    }
  }
  return QWidget::eventFilter(watched, event);
}

}  // namespace xfoil::gui

// End: src/gui/XFoilInverseDesignWidget.cpp
