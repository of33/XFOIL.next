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

// File: tests/gui/GuiTestMain.cpp
// One QApplication for the GUI test binary. The test classes are run
// sequentially and own no global application object.

#include <QApplication>

int runGuiThemeTests(int argc, char** argv);
int runQCustomPlotSmoke(int argc, char** argv);
int runGeometryPlotViewTests(int argc, char** argv);
int runGuiDefinitionModelTests(int argc, char** argv);
int runGuiPolarManagerTests(int argc, char** argv);
int runGuiResultSelectionModelTests(int argc, char** argv);
int runGuiResultSummaryTests(int argc, char** argv);
int runGuiResultWorkspaceTests(int argc, char** argv);
int runGuiScalarPlotTests(int argc, char** argv);
int runGuiDistributionPlotTests(int argc, char** argv);
int runGuiPlotInteractionTests(int argc, char** argv);
int runGuiDetailedSequenceContractTests(int argc, char** argv);
int runGuiSessionBackendTests(int argc, char** argv);
int runXFoilAnalysisWidgetG2Tests(int argc, char** argv);
int runXFoilAnalysisWidgetG3Tests(int argc, char** argv);
int runXFoilAnalysisWidgetG4Tests(int argc, char** argv);
int runGuiAnalysisWorkerTests(int argc, char** argv);
int runXFoilAnalysisWidgetG6bTests(int argc, char** argv);
int runXFoilAnalysisWidgetG6cTests(int argc, char** argv);
int runXFoilAnalysisWidgetG6dTests(int argc, char** argv);
int runXFoilAnalysisWidgetShellTests(int argc, char** argv);
int runXFoilGeometryDesignWidgetTests(int argc, char** argv);
int runXFoilGeometryDesignWidgetG5Tests(int argc, char** argv);
int runXFoilCamberDesignWidgetTests(int argc, char** argv);
int runXFoilCamberDesignWidgetOpsTests(int argc, char** argv);
int runXFoilInverseDesignWidgetTests(int argc, char** argv);
int runXFoilInverseDesignWidgetCpTests(int argc, char** argv);
int runFullCpDraftTests(int argc, char** argv);
int runSelectedRegionCpDraftTests(int argc, char** argv);
int runXFoilInverseDesignWidgetCpRegionTests(int argc, char** argv);
int runXFoilInverseDesignWidgetCpEditingTests(int argc, char** argv);
int runInversePlotViewTests(int argc, char** argv);
int runInverseCpPlotViewTests(int argc, char** argv);
int runInverseDesignDialogsTests(int argc, char** argv);
int runXFoilInverseDesignWidgetOperationsTests(int argc, char** argv);
int runXFoilInverseDesignWidgetMixedOperationsTests(int argc, char** argv);
int runCamberPlotViewTests(int argc, char** argv);
int runCamberDraftDialogTests(int argc, char** argv);
int runCamberValuesDialogTests(int argc, char** argv);
int runAddedCamberSplineDraftTests(int argc, char** argv);
int runAddedLoadingSplineDraftTests(int argc, char** argv);
int runCamberSplineControlPointDialogTests(int argc, char** argv);
int runAddedCamberSplineEditingTests(int argc, char** argv);
int runAddedLoadingSplineEditingTests(int argc, char** argv);
int runGuiFileAdaptersTests(int argc, char** argv);
int runApplicationMetadataTests(int argc, char** argv);
int runMainWindowTests(int argc, char** argv);
int runCDES6WorkflowTests(int argc, char** argv);

int main(int argc, char** argv) {
  QApplication application(argc, argv);

  int failures = 0;
  failures += runGuiThemeTests(argc, argv);
  failures += runQCustomPlotSmoke(argc, argv);
  failures += runGeometryPlotViewTests(argc, argv);
  failures += runGuiDefinitionModelTests(argc, argv);
  failures += runGuiPolarManagerTests(argc, argv);
  failures += runGuiResultSelectionModelTests(argc, argv);
  failures += runGuiResultSummaryTests(argc, argv);
  failures += runGuiResultWorkspaceTests(argc, argv);
  failures += runGuiScalarPlotTests(argc, argv);
  failures += runGuiDistributionPlotTests(argc, argv);
  failures += runGuiPlotInteractionTests(argc, argv);
  failures += runGuiDetailedSequenceContractTests(argc, argv);
  failures += runGuiSessionBackendTests(argc, argv);
  failures += runXFoilAnalysisWidgetG2Tests(argc, argv);
  failures += runXFoilAnalysisWidgetG3Tests(argc, argv);
  failures += runXFoilAnalysisWidgetG4Tests(argc, argv);
  failures += runGuiAnalysisWorkerTests(argc, argv);
  failures += runXFoilAnalysisWidgetG6bTests(argc, argv);
  failures += runXFoilAnalysisWidgetG6cTests(argc, argv);
  failures += runXFoilAnalysisWidgetG6dTests(argc, argv);
  failures += runXFoilAnalysisWidgetShellTests(argc, argv);
  failures += runXFoilGeometryDesignWidgetTests(argc, argv);
  failures += runXFoilGeometryDesignWidgetG5Tests(argc, argv);
  failures += runXFoilCamberDesignWidgetTests(argc, argv);
  failures += runXFoilCamberDesignWidgetOpsTests(argc, argv);
  failures += runXFoilInverseDesignWidgetTests(argc, argv);
  failures += runXFoilInverseDesignWidgetCpTests(argc, argv);
  failures += runFullCpDraftTests(argc, argv);
  failures += runSelectedRegionCpDraftTests(argc, argv);
  failures += runXFoilInverseDesignWidgetCpRegionTests(argc, argv);
  failures += runXFoilInverseDesignWidgetCpEditingTests(argc, argv);
  failures += runInversePlotViewTests(argc, argv);
  failures += runInverseCpPlotViewTests(argc, argv);
  failures += runInverseDesignDialogsTests(argc, argv);
  failures += runXFoilInverseDesignWidgetOperationsTests(argc, argv);
  failures += runXFoilInverseDesignWidgetMixedOperationsTests(argc, argv);
  failures += runCamberPlotViewTests(argc, argv);
  failures += runCamberDraftDialogTests(argc, argv);
  failures += runCamberValuesDialogTests(argc, argv);
  failures += runAddedCamberSplineDraftTests(argc, argv);
  failures += runAddedLoadingSplineDraftTests(argc, argv);
  failures += runCamberSplineControlPointDialogTests(argc, argv);
  failures += runAddedCamberSplineEditingTests(argc, argv);
  failures += runAddedLoadingSplineEditingTests(argc, argv);
  failures += runGuiFileAdaptersTests(argc, argv);
  failures += runApplicationMetadataTests(argc, argv);
  failures += runMainWindowTests(argc, argv);
  failures += runCDES6WorkflowTests(argc, argv);
  return failures == 0 ? 0 : 1;
}

// End: tests/gui/GuiTestMain.cpp
