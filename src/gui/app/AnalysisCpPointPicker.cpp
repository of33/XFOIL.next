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

// File: src/gui/app/AnalysisCpPointPicker.cpp
// Shared Analysis operating-point picker dialog. The label and preselect
// contract is identical for the Inverse and Camber workflows.

#include "app/AnalysisCpPointPicker.h"

#include <cstddef>
#include <utility>

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QVBoxLayout>

namespace xfoil::gui::app {

QString analysisOperatingPointLabel(const xfoil::OperatingPointData& point) {
  QString label = QStringLiteral("alpha %1\u00b0   CL %2")
                      .arg(point.alpha.value, 0, 'f', 3)
                      .arg(point.liftCoefficient, 0, 'f', 4);
  if (point.convergence == xfoil::ConvergenceStatus::unconverged) {
    label += QStringLiteral("   (not converged)");
  } else if (point.convergence == xfoil::ConvergenceStatus::notRun) {
    label += QStringLiteral("   (not run)");
  }
  if (point.surface.has_value() &&
      point.surface->kind == xfoil::SurfaceDistributionKind::viscous) {
    label += QStringLiteral("   (viscous)");
  }
  return label;
}

std::optional<xfoil::OperatingPointData> chooseAnalysisCpPoint(
    QWidget* parent, const std::vector<xfoil::OperatingPointData>& points,
    const std::optional<xfoil::OperatingPointData>& preferred,
    const AnalysisCpPointPickerOptions& options) {
  if (points.empty()) {
    return std::nullopt;
  }
  QDialog dialog(parent);
  dialog.setObjectName(options.dialogObjectName);
  dialog.setWindowTitle(options.title);
  auto* layout = new QVBoxLayout(&dialog);
  auto* prompt = new QLabel(options.prompt, &dialog);
  prompt->setWordWrap(true);
  layout->addWidget(prompt);
  auto* combo = new QComboBox(&dialog);
  combo->setObjectName(options.comboObjectName);
  int preferredIndex = 0;
  for (int index = 0; index < static_cast<int>(points.size()); ++index) {
    combo->addItem(
        analysisOperatingPointLabel(points[static_cast<std::size_t>(index)]));
    if (preferred.has_value() &&
        points[static_cast<std::size_t>(index)].alpha.value ==
            preferred->alpha.value &&
        points[static_cast<std::size_t>(index)].liftCoefficient ==
            preferred->liftCoefficient) {
      preferredIndex = index;
    }
  }
  combo->setCurrentIndex(preferredIndex);
  layout->addWidget(combo);
  auto* buttons = new QDialogButtonBox(
      QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
  layout->addWidget(buttons);
  QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog,
                   &QDialog::accept);
  QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog,
                   &QDialog::reject);
  if (dialog.exec() != QDialog::Accepted) {
    return std::nullopt;
  }
  const int index = combo->currentIndex();
  if (index < 0 || index >= static_cast<int>(points.size())) {
    return std::nullopt;
  }
  return points[static_cast<std::size_t>(index)];
}

}  // namespace xfoil::gui::app

// End: src/gui/app/AnalysisCpPointPicker.cpp
