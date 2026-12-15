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

// File: src/gui/GuiTheme.h
// Windows-only surface, tab and button theme. Linux keeps the canonical
// native colours and receives no application stylesheet from this module.

#pragma once

#include <QColor>
#include <QString>
#include <QtGlobal>

namespace xfoil::gui::theme {

inline bool windowsThemeActive() noexcept {
#if defined(Q_OS_WIN)
  return true;
#else
  return false;
#endif
}

inline QString workspaceBackground(bool windows = windowsThemeActive()) {
  return windows ? QStringLiteral("#d9d9d9")
                 : QStringLiteral("#ececec");
}
inline QString panelBackground(bool windows = windowsThemeActive()) {
  return windows ? QStringLiteral("#dedede")
                 : QStringLiteral("#f4f4f4");
}
inline QString groupBackground(bool windows = windowsThemeActive()) {
  return windows ? QStringLiteral("#e8e8e8")
                 : QStringLiteral("#fbfbfb");
}
inline QString border(bool windows = windowsThemeActive()) {
  return windows ? QStringLiteral("#a3a3a3")
                 : QStringLiteral("#b8b8b8");
}
inline QColor workspaceBackgroundColor(
    bool windows = windowsThemeActive()) {
  return QColor(workspaceBackground(windows));
}
inline QColor panelBackgroundColor(
    bool windows = windowsThemeActive()) {
  return QColor(panelBackground(windows));
}
inline QColor groupBackgroundColor(
    bool windows = windowsThemeActive()) {
  return QColor(groupBackground(windows));
}
inline QColor borderColor(bool windows = windowsThemeActive()) {
  return QColor(border(windows));
}

inline QString frameStyle(const QString& selector,
                          bool windows = windowsThemeActive()) {
  return QStringLiteral(
             "QFrame#%1 { background-color: %2; border: 1px solid %3; }")
      .arg(selector, panelBackground(windows), border(windows));
}

inline QString reportTabsPageRule(bool windows = windowsThemeActive()) {
  return windows ? QString()
                 : QStringLiteral(
                       "QTabWidget#reportTabs QWidget { "
                       "background-color: #ffffff; }");
}

inline QString applicationStyleSheet(
    bool windows = windowsThemeActive()) {
  if (!windows) {
    return QString();
  }
  return QStringLiteral(
      "QTabBar::tab {"
      "  background-color: #cccccc;"
      "  color: #202020;"
      "  border: 1px solid #a3a3a3;"
      "  border-bottom: none;"
      "  padding: 3px 8px;"
      "}"
      "QTabBar::tab:selected {"
      "  background-color: #ededed;"
      "  border-bottom-color: #ededed;"
      "}"
      "QTabBar::tab:!selected:hover {"
      "  background-color: #d9d9d9;"
      "}"
      "QPushButton {"
      "  background-color: #ffffff;"
      "  color: #202020;"
      "  border: 1px solid #a3a3a3;"
      "  border-radius: 2px;"
      "}"
      "QPushButton:hover {"
      "  background-color: #f2f2f2;"
      "}"
      "QPushButton:pressed {"
      "  background-color: #e2e2e2;"
      "}"
      "QPushButton:disabled {"
      "  background-color: #e6e6e6;"
      "  color: #777777;"
      "}"
      "QPushButton:checked {"
      "  background-color: #e2e2e2;"
      "}");
}

}  // namespace xfoil::gui::theme
