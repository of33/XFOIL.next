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

// File: tests/gui/XFoilGeometryDesignWidgetG5Tests.cpp
// GDES-5 operation controls, worker, report and confirmation contracts.

#include <cmath>
#include <cstddef>
#include <vector>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QGuiApplication>
#include <QGroupBox>
#include <QInputDialog>
#include <QLabel>
#include <QCoreApplication>
#include <QColor>
#include <QLineEdit>
#include <QPalette>
#include <QLocale>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabWidget>
#include <QThread>
#include <QTimer>
#include <QtTest/QTest>

#include "GuiTheme.h"
#include "qcustomplot.h"
#include "xfoil/core/geometry/Naca.h"
#include "xfoil/geometry/AirfoilGeometry.h"
#include "xfoil/gui/XFoilGeometryDesignWidget.h"

namespace {

using xfoil::geometry::AirfoilGeometry;
using xfoil::gui::XFoilGeometryDesignWidget;

AirfoilGeometry nacaProfile(int designation) {
  const auto result = xfoil::core::geometry::nacaAirfoil(
      designation, false, 123);
  if (result.isErr()) {
    return {};
  }
  const auto& buffer = result.value().buffer;
  std::vector<xfoil::Point2D> points;
  points.reserve(buffer.x.size());
  for (std::size_t index = 0; index < buffer.x.size(); ++index) {
    points.push_back({buffer.x[index], buffer.y[index]});
  }
  AirfoilGeometry geometry;
  if (!geometry.assign(buffer.name, points).success()) {
    return {};
  }
  return geometry;
}

AirfoilGeometry naca0012() { return nacaProfile(12); }
AirfoilGeometry naca2412() { return nacaProfile(2412); }

template <typename T>
T* child(QWidget& widget, const char* name) {
  T* value = widget.findChild<T*>(QString::fromLatin1(name));
  Q_ASSERT(value != nullptr);
  return value;
}

QTabWidget* reports(XFoilGeometryDesignWidget& widget) {
  return child<QTabWidget>(widget, "reportTabs");
}

QLineEdit* field(XFoilGeometryDesignWidget& widget, const char* name) {
  return child<QLineEdit>(widget, name);
}

QPushButton* button(XFoilGeometryDesignWidget& widget, const char* name) {
  return child<QPushButton>(widget, name);
}

QString status(XFoilGeometryDesignWidget& widget) {
  return widget.statusMessage();
}

bool waitStatus(XFoilGeometryDesignWidget& widget,
                const QString& text, int timeoutMs = 3000) {
  const int deadline = timeoutMs / 5;
  for (int attempt = 0; attempt < deadline; ++attempt) {
    QCoreApplication::processEvents();
    if (status(widget).contains(text)) {
      return true;
    }
    QTest::qWait(5);
  }
  return false;
}

void setText(XFoilGeometryDesignWidget& widget, const char* name,
             const char* value) {
  QString text = QString::fromLatin1(value);
  text.replace(QLatin1Char('.'), QLocale().decimalPoint());
  field(widget, name)->setText(text);
}

void select(XFoilGeometryDesignWidget& widget, const char* comboName,
            int /*group*/, int operation) {
  QComboBox* combo = child<QComboBox>(widget, comboName);
  combo->setCurrentIndex(operation);
  QCoreApplication::processEvents();
}

void click(XFoilGeometryDesignWidget& widget, const char* name) {
  button(widget, name)->click();
  QCoreApplication::processEvents();
}

bool pageIsEmpty(QWidget& widget, const char* emptyName) {
  auto* empty = widget.findChild<QLabel*>(QString::fromLatin1(emptyName));
  if (empty == nullptr) {
    return false;
  }
  auto* stack = qobject_cast<QStackedWidget*>(empty->parentWidget());
  return stack != nullptr && stack->currentWidget() == empty;
}

void sendCtrlRight(QWidget* widget, const QPoint& position) {
  QMouseEvent press(QEvent::MouseButtonPress, QPointF(position),
                    QPointF(widget->mapToGlobal(position)),
                    Qt::RightButton, Qt::RightButton,
                    Qt::ControlModifier);
  QApplication::sendEvent(widget, &press);
  QMouseEvent release(QEvent::MouseButtonRelease, QPointF(position),
                      QPointF(widget->mapToGlobal(position)),
                      Qt::RightButton, Qt::NoButton,
                      Qt::ControlModifier);
  QApplication::sendEvent(widget, &release);
}

void pollTsetAnswer(QMessageBox::StandardButton answer, int attempts) {
  if (attempts > 240) {
    return;
  }
  QTimer::singleShot(25, [answer, attempts]() {
    auto* dialog = qobject_cast<QMessageBox*>(
        QApplication::activeModalWidget());
    if (dialog == nullptr) {
      for (QWidget* widget : QApplication::allWidgets()) {
        auto* candidate = qobject_cast<QMessageBox*>(widget);
        if (candidate != nullptr && candidate->isVisible()) {
          dialog = candidate;
          break;
        }
      }
    }
    if (dialog != nullptr) {
      dialog->done(answer);
      return;
    }
    pollTsetAnswer(answer, attempts + 1);
  });
}

void scheduleTsetAnswer(QMessageBox::StandardButton answer) {
  pollTsetAnswer(answer, 0);
}

void scheduleNameAnswer(const QString& name, bool accept = true) {
  auto* timer = new QTimer(QApplication::instance());
  timer->setInterval(25);
  QObject::connect(timer, &QTimer::timeout, timer,
                   [timer, name, accept]() {
    auto* dialog = qobject_cast<QInputDialog*>(
        QApplication::activeModalWidget());
    if (dialog == nullptr) {
      return;
    }
    if (auto* edit = dialog->findChild<QLineEdit*>()) {
      edit->setText(name);
    }
    if (accept) {
      dialog->accept();
    } else {
      dialog->reject();
    }
    timer->stop();
    timer->deleteLater();
  });
  timer->start();
}

}  // namespace

class XFoilGeometryDesignWidgetG5Tests : public QObject {
  Q_OBJECT

 private slots:
  void init() {
    QVERIFY(QApplication::instance() != nullptr);
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
  }

  void allFiveGroupsExposeTheirOperations() {
    XFoilGeometryDesignWidget widget;
    const QList<QGroupBox*> frames = widget.findChildren<QGroupBox*>();
    QCOMPARE(frames.size(), 5);
    QSet<QString> titles;
    for (const QGroupBox* frame : frames) {
      titles.insert(frame->title());
    }
    QVERIFY(titles.contains(QStringLiteral("Transform")));
    QVERIFY(titles.contains(QStringLiteral("Shape")));
    QVERIFY(titles.contains(QStringLiteral("Flap")));
    QVERIFY(titles.contains(QStringLiteral("Refinement")));
    QVERIFY(titles.contains(QStringLiteral("Reports")));
    QCOMPARE(reports(widget)->count(), 2);
    QCOMPARE(child<QComboBox>(widget, "transformOperationCombo")->count(), 9);
    QCOMPARE(child<QComboBox>(widget, "shapeOperationCombo")->count(), 7);
    QCOMPARE(child<QComboBox>(widget, "flapOperationCombo")->count(), 1);
    QVERIFY(child<QComboBox>(widget, "flapOperationCombo")->isHidden());
    QVERIFY(child<QLineEdit>(widget, "singleOperationDisplay") != nullptr);
    QCOMPARE(child<QComboBox>(widget, "refinementOperationCombo")->count(), 2);
    QCOMPARE(child<QComboBox>(widget, "reportOperationCombo")->count(), 2);
    QCOMPARE(child<QComboBox>(widget, "scaleModeCombo")->count(), 2);
    QCOMPARE(child<QComboBox>(widget, "scaleModeCombo")->currentIndex(), 0);
    QVERIFY(child<QLabel>(widget, "tsetSymmetricHint") != nullptr);
    QTabWidget* resultTabs =
        child<QTabWidget>(widget, "resultTabs");
    QCOMPARE(resultTabs->count(), 3);
    QCOMPARE(resultTabs->tabText(0), QStringLiteral("Geometry"));
    QCOMPARE(resultTabs->tabText(1), QStringLiteral("Corner Angles"));
    QCOMPARE(resultTabs->tabText(2), QStringLiteral("Curvature"));
    QCOMPARE(widget.findChildren<QGroupBox*>().size(), 5);
    QVERIFY(widget.findChild<QTabWidget*>(
                QStringLiteral("operationsTabs")) == nullptr);
    QVERIFY(widget.findChild<QWidget*>(
                QStringLiteral("operationsRow")) != nullptr);
    QCOMPARE(widget.minimumSize(), QSize(960, 620));
    QFrame* workspacePanel = child<QFrame>(widget, "workspacePanel");
    QVERIFY(workspacePanel->autoFillBackground());
    QCOMPARE(workspacePanel->palette().color(QPalette::Window),
             xfoil::gui::theme::workspaceBackgroundColor());
    for (QGroupBox* frame : frames) {
      QVERIFY(frame->autoFillBackground());
      QCOMPARE(frame->palette().color(QPalette::Window),
               xfoil::gui::theme::groupBackgroundColor());
    }
    QVERIFY(field(widget, "translateDxEdit")->maximumWidth() <= 95);
    QVERIFY(button(widget, "transformApplyButton")->maximumWidth() <= 64);
    QVERIFY(child<QComboBox>(widget, "transformOperationCombo")
                ->maximumWidth() > 1000);
    for (QGroupBox* frame : frames) {
      QVERIFY(frame->sizePolicy().horizontalPolicy() ==
              QSizePolicy::Expanding);
      QVERIFY(frame->maximumWidth() > 1000);
    }
    QVERIFY(child<QFrame>(widget, "reportPanel")
                ->styleSheet()
                .contains(xfoil::gui::theme::panelBackground()));
    QVERIFY(child<QLabel>(widget, "centerTopXValue")
                ->styleSheet()
                .contains(xfoil::gui::theme::panelBackground()));
    QVERIFY(!button(widget, "transformApplyButton")->isEnabled());
    QVERIFY(!button(widget, "reportCalculateButton")->isEnabled());
    QVERIFY(pageIsEmpty(widget, "centerPointReportEmpty"));
    QVERIFY(pageIsEmpty(widget, "bendingReportEmpty"));
    QVERIFY(child<QCPGraph>(widget, "cornerAnglesCurve")->dataCount() == 0);
    QVERIFY(child<QCPGraph>(widget, "curvatureCurve")->dataCount() == 0);
  }

  void operationFramesExpandWithWidgetWidth() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.setGeometry(naca2412()).isOk());
    widget.resize(960, 620);
    widget.show();
    QCoreApplication::processEvents();
    const QList<QGroupBox*> frames = widget.findChildren<QGroupBox*>();
    QCOMPARE(frames.size(), 5);
    QList<int> narrow;
    for (QGroupBox* frame : frames) {
      narrow.push_back(frame->width());
    }
    const int comboWidth =
        child<QComboBox>(widget, "transformOperationCombo")->width();
    const int applyWidth =
        button(widget, "transformApplyButton")->width();
    widget.resize(1280, 720);
    QCoreApplication::processEvents();
    for (int index = 0; index < frames.size(); ++index) {
      QVERIFY(frames.at(index)->width() > narrow.at(index));
    }
    QVERIFY(child<QComboBox>(widget, "transformOperationCombo")->width() >
            comboWidth);
    QCOMPARE(button(widget, "transformApplyButton")->width(), applyWidth);
    QWidget* operationsRow = child<QWidget>(widget, "operationsRow");
    const int rowWidth = operationsRow->width();
    const int frameWidth = frames.first()->width();
    widget.resize(1600, 720);
    QCoreApplication::processEvents();
    QVERIFY(operationsRow->width() > rowWidth);
    QVERIFY(frames.first()->width() > frameWidth);
    widget.close();
  }

  void firstShowFitsProportionalScale() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.setGeometry(naca0012()).isOk());
    widget.resize(960, 620);
    widget.show();
    QCoreApplication::processEvents();
    QTest::qWait(20);
    QCustomPlot* plot = child<QCustomPlot>(widget, "geometryDesignPlot");
    const QCPAxisRect* rect = plot->axisRect();
    const double dataAspect =
        plot->xAxis->range().size() / plot->yAxis->range().size();
    const double pixelAspect = static_cast<double>(rect->width()) /
                               static_cast<double>(rect->height());
    QVERIFY(qAbs(dataAspect - pixelAspect) < 0.02 * pixelAspect);
    widget.close();
  }

  void scaleModeIsViewOnlyAndDefaultsToProportional() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.setGeometry(naca0012()).isOk());
    QComboBox* mode = child<QComboBox>(widget, "scaleModeCombo");
    QCOMPARE(mode->currentIndex(), 0);
    QVERIFY(!widget.isDirty());
    const auto before = widget.geometry();
    mode->setCurrentIndex(1);
    QCoreApplication::processEvents();
    QVERIFY(!widget.isDirty());
    QCOMPARE(widget.geometry()->coordinates().front().x,
             before->coordinates().front().x);
    mode->setCurrentIndex(0);
    QVERIFY(!widget.isDirty());
  }

  void rotationPreservesSelectedScaleMode() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.setGeometry(naca0012()).isOk());
    QComboBox* mode = child<QComboBox>(widget, "scaleModeCombo");
    QCOMPARE(mode->currentIndex(), 0);
    mode->setCurrentIndex(1);
    select(widget, "transformOperationCombo", 0, 1);
    setText(widget, "rotateAngleEdit", "15");
    click(widget, "transformApplyButton");
    QVERIFY(waitStatus(widget, QStringLiteral("Applied")));
    QCOMPARE(mode->currentIndex(), 1);
    QVERIFY(widget.isDirty());
  }

  void transformApplyUpdatesGeometryAndResetClearsReports() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.setGeometry(naca0012()).isOk());
    select(widget, "transformOperationCombo", 0, 2);
    setText(widget, "translateDxEdit", "0.02");
    setText(widget, "translateDyEdit", "0.01");
    QVERIFY(button(widget, "transformApplyButton")->isEnabled());
    const auto before = widget.geometry();
    click(widget, "transformApplyButton");
    QVERIFY(waitStatus(widget, QStringLiteral("Applied")));
    QVERIFY(widget.isDirty());
    QVERIFY(widget.geometry().has_value());
    QCOMPARE(widget.geometry()->pointCount(), before->pointCount());
    QVERIFY(widget.geometry()->coordinates().front().x !=
            before->coordinates().front().x);

    QVERIFY(widget.resetToSource().isOk());
    QVERIFY(!widget.isDirty());
    QCOMPARE(widget.geometry()->coordinates().front().x,
             before->coordinates().front().x);
  }

  void flapShapeAndReportLifecycle() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.setGeometry(naca0012()).isOk());
    select(widget, "flapOperationCombo", 2, 0);
    setText(widget, "flapHingeXEdit", "0.7");
    setText(widget, "flapHingeYEdit", "0.0");
    setText(widget, "flapDeflectionEdit", "10");
    click(widget, "flapApplyButton");
    QVERIFY(waitStatus(widget, QStringLiteral("Applied")));
    QVERIFY(widget.output().flapHinge.has_value());
    QVERIFY(child<QCPGraph>(widget, "flapHingeMarker")->visible());

    select(widget, "shapeOperationCombo", 1, 2);
    click(widget, "shapeApplyButton");
    QVERIFY(waitStatus(widget, QStringLiteral("Applied")));
    QVERIFY(!widget.output().flapHinge.has_value());
    QVERIFY(!child<QCPGraph>(widget, "flapHingeMarker")->visible());

    select(widget, "reportOperationCombo", 4, 0);
    setText(widget, "reportCenterXocEdit", "0.5");
    setText(widget, "reportCenterYotEdit", "0.5");
    click(widget, "reportCalculateButton");
    QVERIFY(waitStatus(widget, QStringLiteral("Calculated")));
    QVERIFY(reports(widget)->currentIndex() == 0);
    QVERIFY(!pageIsEmpty(widget, "centerPointReportEmpty"));
    QVERIFY(widget.isDirty());

    const QString currentName =
        child<QLabel>(widget, "airfoilNameLabel")->text();
    QVERIFY(widget.setName(currentName.toStdString()).isOk());
    QVERIFY(!pageIsEmpty(widget, "centerPointReportEmpty"));

    select(widget, "transformOperationCombo", 0, 2);
    setText(widget, "translateDxEdit", "0.01");
    setText(widget, "translateDyEdit", "0");
    click(widget, "transformApplyButton");
    QVERIFY(waitStatus(widget, QStringLiteral("Applied")));
    QVERIFY(pageIsEmpty(widget, "centerPointReportEmpty"));

    QVERIFY(child<QCPGraph>(widget, "cornerAnglesCurve")->dataCount() > 0);
    QVERIFY(child<QCPGraph>(widget, "curvatureCurve")->dataCount() > 0);
    QVERIFY(child<QCPGraph>(widget, "cornerAnglesCurve")->visible());
    QVERIFY(child<QCPGraph>(widget, "curvatureCurve")->visible());

    QVERIFY(widget.resetToSource().isOk());
    QVERIFY(!widget.isDirty());
    QVERIFY(child<QCPGraph>(widget, "cornerAnglesCurve")->dataCount() > 0);
    QVERIFY(child<QCPGraph>(widget, "curvatureCurve")->dataCount() > 0);
  }

  void shapeClampsDocAndFtbToRanges() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.setGeometry(naca0012()).isOk());
    select(widget, "shapeOperationCombo", 1, 0);
    setText(widget, "tgapGapEdit", "0.02");
    setText(widget, "tgapDocEdit", "2");
    setText(widget, "tgapFtbEdit", "-3");
    click(widget, "shapeApplyButton");
    QVERIFY(waitStatus(widget, QStringLiteral("Applied")));
    QCOMPARE(field(widget, "tgapDocEdit")->text(),
             QLocale().toString(1.0, 'g', 12));
    QCOMPARE(field(widget, "tgapFtbEdit")->text(),
             QLocale().toString(-1.0, 'g', 12));

    select(widget, "shapeOperationCombo", 1, 1);
    setText(widget, "leraRadiusFactorEdit", "1");
    setText(widget, "leraDocEdit", "0");
    click(widget, "shapeApplyButton");
    QVERIFY(waitStatus(widget, QStringLiteral("Applied")));
    QCOMPARE(field(widget, "leraDocEdit")->text(),
             QLocale().toString(0.001, 'g', 12));
    QVERIFY(field(widget, "tgapDocEdit")->toolTip().contains(
        QStringLiteral("clamp"), Qt::CaseInsensitive));
    QVERIFY(child<QComboBox>(widget, "caddSplineModeCombo")
                ->toolTip()
                .contains(QStringLiteral("Spline")));
  }

  void scaleThicknessCamberChangesGeometry() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.setGeometry(naca0012()).isOk());
    const auto before = widget.geometry();
    select(widget, "shapeOperationCombo", 1, 4);
    setText(widget, "tfacThicknessEdit", "1.1");
    setText(widget, "tfacCamberEdit", "0.9");
    click(widget, "shapeApplyButton");
    QVERIFY(waitStatus(widget, QStringLiteral("Applied")));
    QVERIFY(widget.isDirty());
    QVERIFY(widget.geometry()->coordinates().front().y !=
            before->coordinates().front().y);
  }

  void parameterlessAndRefinementOperations() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.setGeometry(naca0012()).isOk());
    select(widget, "transformOperationCombo", 0, 7);
    click(widget, "transformApplyButton");
    QVERIFY(waitStatus(widget, QStringLiteral("Applied")));

    select(widget, "refinementOperationCombo", 3, 0);
    setText(widget, "caddAngleEdit", "15");
    setText(widget, "caddXrf1Edit", "0");
    setText(widget, "caddXrf2Edit", "1");
    click(widget, "refinementApplyButton");
    QVERIFY(waitStatus(widget, QStringLiteral("Applied")));
    QVERIFY(widget.geometry()->pointCount() >= 245);

    select(widget, "refinementOperationCombo", 3, 1);
    click(widget, "refinementApplyButton");
    QVERIFY(waitStatus(widget, QStringLiteral("Applied")));
    QVERIFY(widget.isDirty());
  }

  void nameEditingAndVersionActions() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.setGeometry(naca0012()).isOk());
    QLabel* name = child<QLabel>(widget, "airfoilNameLabel");
    const auto before = widget.geometry();

    scheduleNameAnswer(QStringLiteral("Renamed"));
    QTest::mouseDClick(name, Qt::LeftButton);
    QVERIFY(waitStatus(widget, QStringLiteral("Name updated")));
    QCOMPARE(name->text(), QStringLiteral("Renamed"));

    scheduleNameAnswer(QStringLiteral("discard me"), false);
    QTest::mouseDClick(name, Qt::LeftButton);
    QCOMPARE(name->text(), QStringLiteral("Renamed"));
    QVERIFY(widget.isDirty());
    QCOMPARE(widget.geometry()->coordinates().front().x,
             before->coordinates().front().x);

    QVERIFY(widget.findChild<QPushButton*>(
                QStringLiteral("nameIncrementButton")) == nullptr);
    QVERIFY(widget.findChild<QPushButton*>(
                QStringLiteral("nameDecrementButton")) == nullptr);
  }

  void automaticReportsTrackGeometry() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.setGeometry(naca0012()).isOk());
    QCPGraph* angles = child<QCPGraph>(widget, "cornerAnglesCurve");
    QCPGraph* curvature = child<QCPGraph>(widget, "curvatureCurve");
    QVERIFY(angles->dataCount() > 0);
    QVERIFY(curvature->dataCount() > 0);
    QVERIFY(angles->visible());
    QVERIFY(curvature->visible());
    QCOMPARE(angles->scatterStyle().shape(), QCPScatterStyle::ssNone);
    auto* cornerPlot = child<QCustomPlot>(widget, "cornerAnglesPlot");
    const QPoint samplePoint = cornerPlot->axisRect()->rect().center();
    sendCtrlRight(cornerPlot, samplePoint);
    QVERIFY(angles->scatterStyle().shape() != QCPScatterStyle::ssNone);
    sendCtrlRight(cornerPlot, samplePoint);
    QCOMPARE(angles->scatterStyle().shape(), QCPScatterStyle::ssNone);
    QVERIFY(!widget.isDirty());

    select(widget, "transformOperationCombo", 0, 2);
    setText(widget, "translateDxEdit", "0.01");
    setText(widget, "translateDyEdit", "0");
    click(widget, "transformApplyButton");
    QVERIFY(waitStatus(widget, QStringLiteral("Applied")));
    QVERIFY(angles->dataCount() > 0);
    QVERIFY(curvature->dataCount() > 0);
  }

  void failedMutationKeepsReportsAndGeometry() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.setGeometry(naca2412()).isOk());
    select(widget, "reportOperationCombo", 4, 1);
    click(widget, "reportCalculateButton");
    QVERIFY(waitStatus(widget, QStringLiteral("Calculated")));
    QVERIFY(!pageIsEmpty(widget, "bendingReportEmpty"));
    const auto before = widget.geometry();
    select(widget, "shapeOperationCombo", 1, 5);
    setText(widget, "tsetThicknessEdit", "30");
    setText(widget, "tsetCamberEdit", "0.03");
    scheduleTsetAnswer(QMessageBox::No);
    click(widget, "shapeApplyButton");
    QVERIFY(waitStatus(widget, QStringLiteral("TSET cancelled")));
    QVERIFY(!pageIsEmpty(widget, "bendingReportEmpty"));
    QVERIFY(widget.geometry().has_value());
    QCOMPARE(widget.geometry()->coordinates().front().x,
             before->coordinates().front().x);
  }

  void symmetricCamberTargetIsRejected() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.setGeometry(naca0012()).isOk());
    select(widget, "shapeOperationCombo", 1, 5);
    setText(widget, "tsetThicknessEdit", "0.15");
    setText(widget, "tsetCamberEdit", "0.03");
    const auto before = widget.geometry();
    click(widget, "shapeApplyButton");
    QVERIFY(waitStatus(widget, QStringLiteral("nonzero camber target"), 10000));
    QVERIFY(!widget.isDirty());
    QCOMPARE(widget.geometry()->coordinates().front().y,
             before->coordinates().front().y);
  }

  void tsetConfirmationAcceptsAndRejectsExplicitly() {
    XFoilGeometryDesignWidget widget;
    QVERIFY(widget.setGeometry(naca2412()).isOk());
    select(widget, "shapeOperationCombo", 1, 5);
    setText(widget, "tsetThicknessEdit", "30");
    setText(widget, "tsetCamberEdit", "0.03");

    scheduleTsetAnswer(QMessageBox::No);
    click(widget, "shapeApplyButton");
    QVERIFY(waitStatus(widget, QStringLiteral("TSET cancelled")));
    QVERIFY(!widget.isDirty());

    scheduleTsetAnswer(QMessageBox::Yes);
    click(widget, "shapeApplyButton");
    QVERIFY(waitStatus(widget, QStringLiteral("Applied")));
    QVERIFY(widget.isDirty());
  }

  void workerAndDestructionAreSafe() {
    {
      auto* widget = new XFoilGeometryDesignWidget;
      QPointer<XFoilGeometryDesignWidget> guard(widget);
      QCOMPARE(widget->findChildren<QThread*>().size(), 1);
      QVERIFY(widget->setGeometry(naca0012()).isOk());
      select(*widget, "transformOperationCombo", 0, 2);
      setText(*widget, "translateDxEdit", "0.01");
      setText(*widget, "translateDyEdit", "0");
      click(*widget, "transformApplyButton");
      delete widget;
      QVERIFY(guard.isNull());
    }
  }
};

int runXFoilGeometryDesignWidgetG5Tests(int argc, char** argv) {
  XFoilGeometryDesignWidgetG5Tests tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "XFoilGeometryDesignWidgetG5Tests.moc"

// End: tests/gui/XFoilGeometryDesignWidgetG5Tests.cpp
