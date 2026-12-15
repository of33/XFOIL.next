# Public C++ API

The separate [XFOIL.next Library User Manual](../XFOIL.next-Library-Manual.pdf)
documents the 2.3.0 library baseline. This page is the current public API
reference and includes the earlier public API additions.

The public API is a small, value-typed, session-based interface under the
`xfoil` namespace. It exposes no raw pointers, no public solver arrays, no
internal flags, and no global mutable solver state.

## Public headers

```text
xfoil/XFoil.h                     facade class xfoil::XFoil
xfoil/XFoilSession.h              xfoil::XFoilSession
xfoil/Export.h                    XFOIL_API visibility/import-export macro
xfoil/AnalysisConfig.h            configuration and validation
xfoil/AnalysisResult.h            per-point result and status
xfoil/AnalysisData.h              owning operating-point and surface data
xfoil/Result.h                    Error, ErrorCategory, Result<T>
xfoil/Diagnostic.h                structured diagnostic record
xfoil/SequenceResult.h            owning compact/detailed sequence result
xfoil/PolarData.h                 owning in-memory polar value
xfoil/PolarText.h                 pure PolarText encode/decode
xfoil/SessionOptions.h            PanelingOptions
xfoil/Session.h                   stateful in-memory xfoil::Session
xfoil/AnalysisRequest.h           one-shot request and Alpha/CL targets
xfoil/Analyze.h                   xfoil::analyze one-shot entry point
xfoil/CancellationToken.h         instance-scoped cancellation
xfoil/Progress.h                  optional synchronous progress event/callback
xfoil/SkinFriction.h              owning upper/lower skin-friction distribution
xfoil/SessionTypes.h              GeometrySetResult / GeometrySetError
xfoil/Types.h                     Point2D, Vector2D, Degrees, Radians
xfoil/geometry/AirfoilGeometry.h  owning unpanelled coordinate value type
xfoil/GeometryDesignWorkspace.h   owning GDES geometry-design workspace
xfoil/QuestionableInputPolicy.h   shared TSET confirmation policy value
xfoil/CamberDesignWorkspace.h     owning Camber Design workspace and staging
xfoil/CamberDesignConversion.h    Analysis surface Cp to loading draft
xfoil/InverseCpConversion.h       inverse Cp target and Cp<->Q conversion
xfoil/InverseCpDraft.h            pure full-profile and selected-region Cp drafts
xfoil/InverseDesignData.h         owning shared inverse-design data values
xfoil/FullInverseDesignWorkspace.h owning Full Inverse (MDES) workspace
xfoil/MixedInverseDesignWorkspace.h owning Mixed Inverse (QDES) workspace
xfoil/gui/AnalysisWorkflowSetup.h owning GUI host setup/view value types
xfoil/gui/Export.h                optional GUI visibility/import-export macro
xfoil/gui/GuiState.h              optional GUI workflow state values
xfoil/gui/XFoilAnalysisWidget.h   optional Qt Analysis widget surface
xfoil/gui/XFoilGeometryDesignWidget.h optional Qt GDES widget shell
xfoil/gui/XFoilCamberDesignWidget.h optional Qt Camber Design widget
xfoil/gui/XFoilInverseDesignWidget.h optional Qt Inverse Design widget
xfoil/Limits.h                    canonical capacity constants (no API surface)
```

`xfoil/OneBasedArray.h` and `xfoil/OneBasedMatrix.h` are retained utility
headers (1-based array/matrix helpers). They are not part of the solver
facade.

The session layer (`xfoil/session/...`) and the core (`xfoil/core/...`) are
internal; they are not part of the public API surface.

## `xfoil::XFoil`

A movable, non-copyable Pimpl facade that delegates to a session.

```cpp
xfoil::XFoil xfoil;

xfoil::GeometrySetResult      setGeometry(geometry::AirfoilGeometry geometry);
xfoil::ConfigValidationResult configure(const AnalysisConfig& config);

xfoil::AnalysisResult analyzeAtAlpha(Degrees alpha);
xfoil::AnalysisResult analyzeAtAlpha(Degrees alpha,
                                     const CancellationToken& cancellation);

std::vector<xfoil::AnalysisResult> analyzePolar(Degrees start,
                                                Degrees endExclusive,
                                                Degrees step);
std::vector<xfoil::AnalysisResult> analyzePolar(Degrees start,
                                                Degrees endExclusive,
                                                Degrees step,
                                                const CancellationToken& cancellation);

const geometry::AirfoilGeometry& geometry() const noexcept;
const AnalysisConfig&             config()      const noexcept;
const AnalysisResult&             lastResult()  const noexcept;
bool hasGeometry()      const noexcept;
bool hasConfiguration() const noexcept;
```

`xfoil::XFoilSession` offers the same public operations and is the session
type the facade builds on.

## Setting geometry

`xfoil::geometry::AirfoilGeometry` is an owning value type for unpanelled
coordinates. `assign` reports ordinary validation failures (too few points,
non-finite coordinate) through `GeometryAssignmentResult`, not exceptions.

```cpp
std::vector<xfoil::Point2D> pts = { /* ordered x/y pairs */ };
xfoil::geometry::AirfoilGeometry geom;
auto set = geom.assign("NACA 2412", pts);
if (!set.success()) { /* set.error, set.pointIndex, set.message */ }
```

## Geometry-design workspace

`xfoil::GeometryDesignWorkspace` is an owning, stateful workspace for the
GDES buffer geometry. It is independent of `xfoil::Session`; it owns no
analysis, paneling, file or GUI state.

```cpp
#include "xfoil/GeometryDesignWorkspace.h"

xfoil::GeometryDesignWorkspace design;
xfoil::Result<void> adopted = design.adopt(geometry);
if (adopted.isErr()) { /* adopted.error() */ }

xfoil::Result<void> rotated = design.rotateDegrees(2.5);
if (rotated.isOk()) {
  xfoil::geometry::AirfoilGeometry current = design.workingGeometry();
}
```

The source geometry is an owning copy of the last successfully adopted
geometry. It remains the reset target for `resetToSource()` even after a
successful external transfer. The working geometry is an independent copy
with its own private spline and GDES state. `workingGeometry()` returns an
owning value; the workspace does not expose mutable internal buffers, core
types or session types. `sourceGeometry()` returns a const view that remains
valid while the workspace exists.

`adopt()` copies the supplied `AirfoilGeometry`, including its name and
coordinate order. It does not normalize, reorient, close the trailing edge,
panelize, change the name or apply symmetry. A failed adoption leaves the
previous workspace state unchanged.

`isDirty()` combines the visible working/source difference, the
transfer-relevant symmetry flag, the presence of flap-hinge metadata and a
private design-state marker such as a successful `resplineArcLength()`.
Queries, reports and failed operations do not make the workspace dirty; a
value-preserving geometry operation does not clear an earlier private SINT
change.

`markClean()` is the explicit host-transfer commit. It records the current
complete dirty-relevant workspace state as the clean checkpoint: working
geometry including its name, symmetry, optional hinge metadata, and the
private design/SINT state. The source geometry is not changed and remains the
reset target. Reports, plot axes, view options, widget state and worker state
are not part of the checkpoint. A successful inverse operation can therefore
become clean again only when the complete checkpoint state matches; a
rejected or failed transfer must not call `markClean()`.

`sourceGeometry()` and the clean checkpoint have different roles:

- Source geometry: target of `resetToSource()`; unchanged by `markClean()`.
- Clean checkpoint: last workspace state successfully transferred to Analysis.

`resetToSource()` atomically rebuilds the working geometry and all private
spline/metric state from the source. It clears the symmetry flag, the
flap-hinge metadata and the dirty state. It is a source reset, not an undo
history.

The GDES workspace exposes these buffer transformations:

- `setSymmetry(bool)`: historical `SYMM`; enabling applies the canonical
  zero-camber/symmetrization operation, disabling only clears the flag.
- `rotateDegrees(double)` and `rotateRadians(double)`: historical
  `ADEG`/`ARAD`; both use the same core rotation.
- `translate(double, double)`: historical `TRAN`.
- `scale(double, double)`: historical `SCAL`; a negative factor product can
  reverse the point order.
- `scaleTopBottomY(double, double)`: historical `SYTB`.
- `linearYScale(double, double, double, double)`: historical `LINS`.
- `alignChordLine()`: historical `DERO`.
- `normalizeToUnitChord()`: historical `UNIT`.
- `moveSurfaceNormals(double)`: historical `NMOV`.
- `setTrailingEdgeGap(double gap, double doc, double ftb)`: historical
  `TGAP`. `gap` uses the current geometry length units. `doc` is the
  blending distance in chord fractions and is clamped by the core to
  `[0,1]`. `ftb` is the top/bottom split; `0` is the canonical 6.99 split.
  All three values are explicit; there is no default `ftb`.
- `scaleLeadingEdgeRadius(double radiusFactor, double doc)`: historical
  `LERA`. `radiusFactor` is a relative new/old leading-edge radius factor,
  not an absolute radius; the core clamps `doc` to at least `0.001`.
- `squareTrailingEdge()`: historical `SQTE` against the existing trailing-edge
  bisector. The point count is unchanged and the core determines whether the
  resulting trailing edge is open or closed.
- `addTrailingEdgeCircle(int pointsPerSide)`: historical `CIRC`/`TECIRC`.
  `pointsPerSide` is the number of circle points inserted on each side; `0`
  is the canonical SQTE-only limit. Negative values and capacity overflow are
  rejected before mutation. The core applies its canonical SQTE
  preprocessing.
- `scaleThicknessCamber(double thicknessFactor, double camberFactor)`:
  historical `TFAC`. Both values are relative factors, not percentages.
- `setThicknessCamberTargets(double maxThickness, double maxCamber,
  QuestionableInputPolicy policy)`: historical `TSET`. The values are the
  requested maximum thickness and camber. The policy is explicit:
  - `QuestionableInputPolicy::reject` is the library default policy. If the
    canonical factor check classifies the input as questionable,
    `geometryDesign.confirmationRequired` is returned and the workspace is
    unchanged.
  - `QuestionableInputPolicy::accept` retries the same operation after host
    confirmation. The policy is not stored, has no global effect and creates
    no pending confirmation state.
  A nonzero camber target on a near-symmetric geometry cannot be produced by
  camber scaling; it returns `geometryDesign.symmetricCamberTarget` instead of
  opening a confirmation or applying an extreme factor. The TSET form shows
  a zero-camber hint for this case.
  Numeric or geometry failures after either policy leave the workspace
  unchanged.
- `moveHighPoints(double thicknessHighPoint, double camberHighPoint)`:
  historical `HIGH`. The values are x positions in the current geometry's
  chord coordinate (normally x/c for normalized geometry; the workspace does
  not normalize implicitly). The core's `<= 0` behavior (keep the current
  maximum location) is preserved explicitly.
- `addCornerPoints(double angleToleranceDegrees, CaddSplineMode splineMode,
  double xrf1, double xrf2)`: historical `CADD`. The tolerance is in degrees;
  `xrf1` and `xrf2` are the x-coordinate bounds of the refinement window.
  `CaddSplineMode::uniform` selects the canonical uniform parameterization;
  `CaddSplineMode::arcLength` selects the canonical current arc-length
  parameterization. The core's capacity limit is checked before mutation.
  Overflow returns `geometryDesign.capacityExceeded`; no empty or partial
  contour is synchronized.
- `resplineArcLength()`: historical `SINT`, an expert operation. It rebuilds
  the private arc-length spline state without immediately changing the public
  working coordinates. The source geometry and working coordinates remain
  unchanged, but later operations may use the new parameterization. A
  successful call therefore marks the workspace dirty until
  `resetToSource()` or a new adoption.
- `deflectFlap(double hingeX, double hingeY, double deflectionDegrees)`:
  historical `FLAP`; applies the flap rotation atomically. The hinge uses the
  current working-geometry coordinate units. A non-zero deflection updates the
  optional owning hinge metadata and disables symmetry; a zero deflection is
  the canonical no-op and preserves existing metadata. Hinge metadata is also
  cleared by operations that do not provide a canonical hinge mapping.
- `setName(std::string_view)`: historical `NAME`; canonicalizes the working
  name to the Fortran 48-character field and changes no coordinates.
- `incrementNameVersion()` / `decrementNameVersion()`: historical
  `NINC`/`NDEC` using the confirmed `applyVersionTag` kernel. These methods
  change only the working name.

`output()` returns an owning `GeometryDesignOutput` snapshot containing the
working `AirfoilGeometry` and the optional `FlapHinge`. The caller may destroy
or mutate the workspace afterwards. `flapHinge()` returns an owning copy of
the current optional hinge metadata in working-geometry units. The deflection
angle is not stored: the historical kernel uses it only to generate the
already-deflected contour.

The read-only report methods return owning values and never mutate the
workspace:

- `centerPointReport(double xoc, double yot)`: historical `XCEN`; returns the
  top, middle and bottom surface points including found/converged flags.
- `bendingReport()`: historical `BEND`; returns the `ijsect` section
  properties.
- `cornerAngleReport()`: historical `CANG`; one row per interior contour
  point. `pointIndex` is the 0-based contour vertex; the historical 1-based
  listing index is `pointIndex + 1`.
- `curvatureReport()`: historical `CLIS`; one row per contour point with
  current arc-length parameter, angle and curvature.

Every mutation validates its parameters, applies the confirmed core kernel to
a candidate copy, validates the resulting contour and commits only on success.
A failed operation leaves the source geometry, working geometry, name,
symmetry state, private spline/metric state and dirty state unchanged.
Parameters must be finite. `linearYScale()` rejects equal stations.
`addCornerPoints()` rejects negative tolerances and reversed refinement bounds.
Operation errors use the public `Result`/`Error` contract with stable codes and
messages; no CLI prompt text, local path or core type is part of the contract.

`isDirty()` compares the complete dirty-relevant workspace state with the
clean checkpoint. A successful inverse operation can become clean again only
when the complete checkpoint state matches; a successful `resplineArcLength()`
can set dirty even when public coordinates are unchanged. A failed operation
preserves the previous checkpoint. `resetToSource()` rebuilds both visible and
private state from the source, clears symmetry and the SINT marker, and leaves
the workspace clean. `markClean()` records the current complete dirty-relevant
state as the new checkpoint after a host transfer; it does not change source
or working geometry.

The workspace error codes include `geometryDesign.noGeometry`,
`geometryDesign.emptyGeometry`, `geometryDesign.capacityExceeded`,
`geometryDesign.nonFiniteParameter`, `geometryDesign.invalidStations`,
`geometryDesign.degenerateGeometry`, `geometryDesign.invalidInput`,
`geometryDesign.invalidState`, `geometryDesign.confirmationRequired`,
`geometryDesign.numericalFailure`, `geometryDesign.nonConvergence`,
`geometryDesign.operationFailed` and `geometryDesign.internal`.

The workspace performs no file I/O, console I/O or GUI I/O. It does not depend
on Qt or on an analysis session. It has no preview, undo, paneling or
analysis-transfer API in the library. CAMB, MDES and QDES remain separate
workflows.

## `xfoil::CamberDesignWorkspace`

`CamberDesignWorkspace` is the public owning Camber Design workspace. It owns
the source geometry, an independent working geometry, private CAMB staging
state and a clean checkpoint. It is independent of `GeometryDesignWorkspace`,
`XFoilSession` and the optional Qt widgets. The header is
`xfoil/CamberDesignWorkspace.h`.

```cpp
#include "xfoil/CamberDesignWorkspace.h"

xfoil::CamberDesignWorkspace camber;
xfoil::Result<void> adopted = camber.adopt(geometry);
if (adopted.isErr()) { /* adopted.error() */ }

xfoil::CamberDesignOutput snapshot = camber.output();
```

The source geometry is an owning copy of the last successfully adopted
geometry. It remains the reset target for `resetToSource()` even after a
successful external transfer. The working geometry is an independent copy.
`workingGeometry()` returns an owning value; `sourceGeometry()` returns a const
view that remains valid while the workspace exists. Neither the source nor the
working geometry is normalized, reoriented, closed, panelized or renamed by
adoption.

`output()` returns an owning `CamberDesignOutput` containing the current
working geometry. It contains no panels, analysis results, staged CAMB arrays
or reports. The value remains valid after the workspace is destroyed or moved.

### Public staging values

```cpp
struct xfoil::AddedCamberPoint {
  double x{};  // x/c
  double y{};  // Added Camber y/c
};

struct xfoil::AddedLoadingPoint {
  double x{};       // x/c
  double deltaCp{}; // Cp_lower - Cp_upper
};

struct xfoil::AddedLoadingSummary {
  double deltaLiftCoefficient{};
  double deltaMomentCoefficient{};
};
```

All values are dimensionless and must be finite. Public `x` values must lie in
`[0,1]`; the API rejects values outside that interval instead of clamping or
normalizing them. `AddedLoadingPoint::deltaCp` uses the historical XFOIL
loading sign `Cp_lower - Cp_upper`; it is not a complete Cp distribution and
carries no upper/lower surface data.

### Staging operations

```cpp
Result<void> setAddedCamberFromCurrentCamberline();
Result<void> setAddedCamberFromPoints(
    std::span<const AddedCamberPoint> points);
Result<AddedLoadingSummary> setAddedLoadingFromPoints(
    std::span<const AddedLoadingPoint> points);
Result<std::optional<AddedLoadingSummary>> scaleStagedAddition(double factor);
Result<void> clearStagedAddition();

bool hasStagedAddition() const noexcept;

std::vector<AddedCamberPoint> addedCamberPoints() const;
std::vector<AddedLoadingPoint> addedLoadingPoints() const;
std::optional<AddedLoadingSummary> addedLoadingSummary() const;
```

The `set...` methods replace the active staged definition; they do not append
to an old definition. The historical CLI commands remain cumulative, but this
public value API is deterministic:

- `setAddedCamberFromCurrentCamberline()` is the SETC path and stages the
  current camber line.
- `setAddedCamberFromPoints()` is the INPC path: sort ascending, FIXDUP
  duplicate handling, SEGSPL and interpolation onto the private XCAM grid.
  LE/TE endpoints are not required and incomplete coverage retains the
  historical spline behavior.
- `setAddedLoadingFromPoints()` is the INPP path. It requires exactly one
  `x == 0` and exactly one `x == 1`; endpoint values may be non-zero and are
  used unchanged. Missing or duplicate endpoint stations are rejected. At most
  two identical interior `x` values are allowed as a slope break; more are a
  structured error. The input is sorted with synchronous companion values.
- A new loading definition replaces the old point definition and rebuilds the
  generated Added Camber and `Delta CL` / `Delta CM` from the same CAMB kernels.
- A new camber definition clears the old loading definition. A new loading
  definition replaces the old camber point definition with the generated
  camber.

None of these operations changes the working geometry, the source geometry,
paneling, analysis state or host transfer state.

`scaleStagedAddition()` scales every active Added-Camber point and every active
Added-Loading point, rebuilds the user splines and recomputes the summary from
the complete active loading prefix. This intentionally differs from the legacy
CLI `SCAL` quirk, which scales only up to `NCADD`. A factor of one is a no-op;
a factor of zero keeps the definition but makes its numerical values neutral.

`clearStagedAddition()` resets the staged definition to neutral. The public
getters then return empty vectors and no loading summary.

The owning getter `addedCamberPoints()` returns the active x/c,y/c point
definition after SETC/INPC. After INPP it returns the generated CAMB Added
Camber sampled on the private uniform XCAM grid (201 points). The getter
`addedLoadingPoints()` returns the canonical active loading input points in
ascending x order. `addedLoadingSummary()` is present only for an active
loading definition.

### Thickness/camber report

```cpp
struct xfoil::CamberDistributionPoint {
  double x{};  // x/c
  double y{};  // camber-line y/c after canonical LE re-origination
};

struct xfoil::ThicknessDistributionPoint {
  double x{};              // x/c
  double halfThickness{};  // GETCAM |y_upper-y_lower|/2
};

struct xfoil::CamberExtremum {
  double value{};  // same units as the distribution
  double x{};      // x/c position
};

struct xfoil::CamberThicknessReport {
  std::vector<xfoil::ThicknessDistributionPoint> thickness;
  std::vector<xfoil::CamberDistributionPoint> camber;
  xfoil::CamberExtremum maximumHalfThickness;
  xfoil::CamberExtremum maximumCamber;
};

Result<xfoil::CamberThicknessReport> camberThicknessReport() const;
```

`camberThicknessReport()` evaluates the current working geometry through the
existing GETCAM/GETMAX kernels. The returned vectors are owning and use the
canonical sorted distributions. Thickness and camber have independent canonical
x grids, so the report keeps separate point types. `maximumHalfThickness.value`
and every `ThicknessDistributionPoint::halfThickness` are the historical
GETCAM half-thickness values, not the full thickness-to-chord ratio. The TSET
target uses the full maximum thickness and is named
`maximumFullThickness` in the method declaration. `maximumCamber.value` is the
camber-line maximum.
The report is read-only: it does not change geometry, staging, dirty state or
the clean checkpoint. Repeated calls return the same values, and the owning
report remains valid after the workspace is destroyed or moved.

### Staging snapshot

```cpp
enum class xfoil::CamberStagingKind {
  none,
  addedCamber,
  addedLoading
};

struct xfoil::CamberStagingReport {
  xfoil::CamberStagingKind kind{xfoil::CamberStagingKind::none};
  std::vector<xfoil::AddedCamberPoint> addedCamber;
  std::vector<xfoil::AddedLoadingPoint> addedLoading;
  std::optional<xfoil::AddedLoadingSummary> loadingSummary;
};

xfoil::CamberStagingReport camberStagingReport() const;
```

The staging report is an owning atomic snapshot. For `addedCamber`,
`addedCamber` contains the active point definition. For `addedLoading`,
`addedCamber` contains the generated Added Camber and `addedLoading` contains
the active loading points. The getters remain available; the snapshot does not
introduce a second mutable state source.

### ADD

```cpp
Result<void> applyStagedAddition();
```

`applyStagedAddition()` is the historical CAMB ADD. It requires an effective
staged Added-Camber or Added-Loading definition; a neutral workspace returns
`camberDesign.noStagedAddition`. The operation applies the staged camber to the
camber line of the current working geometry through the existing core kernel.
The source geometry and name are unchanged. The working point count and the
open-trailing-edge contract are preserved; no extra closure, panelization,
analysis or host transfer is performed. On success the complete staging state
is cleared, the loading summary becomes absent, and the new working geometry is
immediately available through `workingGeometry()` and `output()`. The operation
uses a complete candidate copy, so a failed ADD leaves source, working, staged
definitions, private CAMB state, checkpoint and dirty state unchanged. A
numerically neutral but explicitly staged definition is still a valid ADD
input.

### Canonical evaluation grid and pure spline-draft evaluators

```cpp
struct xfoil::CamberEvaluationGrid {
  std::vector<double> x;       // canonical CAMB XCAM grid
  double xOrigin{};            // CAMB XCAM origin (affine mapping)
  double xChord{};             // CAMB XBCH scale
  double momentReference{};    // CAMB XCMREF, currently 0.25
};

xfoil::CamberEvaluationGrid camberEvaluationGrid() const;
```

```cpp
#include "xfoil/CamberSplineDraft.h"

inline constexpr double xfoil::camberSplineDraftMinimumSpacing = 1.0e-5;

Result<std::vector<xfoil::AddedCamberPoint>>
xfoil::evaluateAddedCamberSplineDraft(
    std::span<const xfoil::AddedCamberPoint> controlPoints,
    const xfoil::CamberEvaluationGrid& grid);

struct xfoil::AddedLoadingDraftEvaluation {
  std::vector<xfoil::AddedLoadingPoint> loading;
  std::vector<xfoil::AddedLoadingPoint> loadingCurve;
  std::vector<xfoil::AddedCamberPoint> addedCamber;
  xfoil::AddedLoadingSummary summary;
};

Result<xfoil::AddedLoadingDraftEvaluation>
xfoil::evaluateAddedLoadingSplineDraft(
    std::span<const xfoil::AddedLoadingPoint> controlPoints,
    const xfoil::CamberEvaluationGrid& grid);
```

`camberEvaluationGrid()` is an owning, read-only snapshot of the canonical CAMB
XCAM sampling and the affine mapping that relates it to public normalized
x/c,y/c values. It contains no spline or derivative arrays, is empty without
geometry and never changes dirty or checkpoint state. The grid is the single
grid later live spline previews use; a preview and the workspace Apply path
therefore share the same canonical kernel and sampling.

The two `evaluate...SplineDraft()` functions are pure, GUI- and
workspace-independent value operations. They apply the canonical SEGSPL
preprocessing, use the shared `camberFromLoading` and trapezoidal Delta CL /
Delta CM kernels, and return owning public x/c,y/c values. They validate the
public station contract, preserve canonical inner slope-break duplicates, do no
file I/O and perform no workspace mutation.
`camberSplineDraftMinimumSpacing` is a semantically own interactive-node
conditioning constant; it is not the inverse-Cp spacing, a grid-comparison
tolerance or a pixel radius. The graphical Added-Camber editor uses these evaluators and the worker
snapshot grid for the graphical absolute Added-Camber editor. `loading` is the
canonical control-point definition, `loadingCurve` samples the canonical
Loading spline on the same grid, and `addedCamber` is derived from that sampled
Loading. The graphical Added-Loading editor uses the same values,
so the displayed Loading curve is the spline rather than straight control-point
segments.

### TFAC, TSET and HIGH

```cpp
Result<void> scaleThicknessCamber(double thicknessFactor,
                                  double camberFactor);

Result<void> setThicknessCamberTargets(
    double maximumFullThickness, double maximumCamber,
    xfoil::QuestionableInputPolicy policy);

Result<void> moveHighPoints(double thicknessHighPoint,
                            double camberHighPoint);
```

These methods use the same confirmed core kernels as
`GeometryDesignWorkspace`; there is no second numerical implementation and the
Camber workspace does not call into or share state with the GDES workspace.
They mutate only the working geometry; source and name stay unchanged.

- `scaleThicknessCamber()` is TFAC. The factors are relative, not percentages.
- `setThicknessCamberTargets()` is TSET. `maximumFullThickness` is the
  requested full maximum thickness and `maximumCamber` the requested maximum
  camber-line ordinate. The report maximum is deliberately half of this
  value. Rejecting a questionable factor returns
  `camberDesign.confirmationRequired` without mutation. Accept retries the same
  operation after host confirmation. A nonzero camber target on a near-symmetric
  geometry returns `camberDesign.symmetricCamberTarget` instead of opening a
  confirmation or applying an extreme factor.
- `moveHighPoints()` is HIGH. Values are x positions in the current
  working-geometry chord coordinate. Non-positive values retain the canonical
  keep-current-maximum behavior.

After a successful TFAC/TSET/HIGH, the CAMB geometry reference, XCAM grid and
spline state are refreshed against the new working geometry while the staged
Added-Camber/Added-Loading definitions remain present, matching the historical
`LCLEAR = false` path. Public getters remain consistent, and an active loading
summary is recomputed from the same complete active loading prefix. Operations
are atomic; invalid or non-finite parameters leave the workspace unchanged.

### Capacity and validation

The public staging capacity is the existing CAMB table capacity, 4808 points.
Lists above that capacity are rejected atomically. Inputs are validated before
the core operation: geometry availability, minimum point count, finite values,
`x/c` range, loading endpoint contract, duplicate contract and capacity.
Failed operations leave source, working geometry, CAMB state, staged
definitions, summary, checkpoint and dirty state unchanged.

The active-length/FIXDUP path is corrected in the shared core: after duplicate
reduction, all subsequent spline evaluation, getters and summary integration
use only the active prefix; stale vector tails are never observed.

### Dirty, checkpoint and reset

`isDirty()` compares the complete dirty-relevant workspace state with the clean
checkpoint, including working geometry/name, the complete private CAMB
evaluation state, staged Added-Camber and Added-Loading definitions, the active
staging identity and the loading summary. `markClean()` records all of that
state as the new checkpoint. ADD, TFAC, TSET and HIGH keep the workspace dirty
until the resulting complete state is committed or equals the checkpoint.
`resetToSource()` rebuilds the working geometry and private CAMB state, clears
the staged definition and establishes a new clean source checkpoint.

### Errors

Implemented stable codes include:

```text
camberDesign.noGeometry
camberDesign.emptyGeometry
camberDesign.nonFiniteGeometry
camberDesign.nonFiniteParameter
camberDesign.capacityExceeded
camberDesign.degenerateGeometry
camberDesign.invalidStations
camberDesign.loadingTooFewPoints
camberDesign.loadingDuplicateX
camberDesign.noStagedAddition
camberDesign.confirmationRequired
camberDesign.symmetricCamberTarget
camberDesign.operationFailed
camberDesign.numericalFailure
camberDesign.internal
```

The workspace performs no file I/O, console I/O or GUI I/O. It does not depend
on Qt or on an analysis session. It has no widget, workflow tab, transfer, ADD,
analysis-Cp conversion or file-based CAMB operation. Those are separate API areas.

## `xfoil::addedLoadingFromSurfaceDistribution`

Header:

```cpp
#include "xfoil/CamberDesignConversion.h"
```

Public values and function:

```cpp
struct xfoil::AddedLoadingDraft {
  std::vector<xfoil::AddedLoadingPoint> points;
};

xfoil::Result<xfoil::AddedLoadingDraft>
xfoil::addedLoadingFromSurfaceDistribution(
    const xfoil::SurfaceDistribution& distribution);
```

This is a pure, no-I/O conversion from an owning Analysis surface Cp
distribution to an owning editable loading draft. It does not read or modify
a session, workspace, GUI selection, file or environment state. The input is
not changed.

Accepted input is the current `SurfaceDistribution` contract:

- `x`, `y` and `cp` have equal length;
- no wake nodes;
- contour order upper TE, upper side, shared LE, lower side, lower TE;
- finite normalized x/y/cp;
- `x/c` in `[0,1]`;
- at least one usable station on each side;
- exact TE endpoints at `x/c = 1`;
- exactly one leading-edge separation point.

Both `SurfaceDistributionKind::inviscid` and
`SurfaceDistributionKind::viscous` are accepted. The function does not inspect
analysis convergence, selection, busy state or geometry identity.

The output is the sorted exact union of the upper/lower interior `x/c` stations,
with explicit endpoints. The shared LE station is represented by the mandated
endpoint `x/c = 0`, `deltaCp = 0`; an analysis panel LE node may have a small
positive `x` and is not emitted as a second interior point. The TE is one point
at `x/c = 1` with `deltaCp = Cp_lower_TE - Cp_upper_TE`. Exact cross-side
duplicates are included once; near-duplicates remain separate. There is no
uniform resampling or 201-point XCAM table.

Interior Cp values use the historical XFOIL Cp-along-contour spline and
separate upper/lower `SINVRT` inversion (`SPLINE`/`SPLINA`, `SINVRT`, `SEVAL`).
No extrapolation or end-segment continuation is allowed. A failed inversion,
non-finite Cp, missing coverage or inconsistent contour is a structured error.
The public capacity is the existing CAMB table capacity, 4808 points.

Implemented error codes:

```text
camberConversion.invalidDistribution
camberConversion.nonFiniteCp
camberConversion.missingSide
camberConversion.incompleteCoverage
camberConversion.interpolationFailed
camberConversion.capacityExceeded
camberConversion.numericalFailure
```

The returned draft is fully owned by the caller. It can be edited and later
applied explicitly through
`CamberDesignWorkspace::setAddedLoadingFromPoints()`. The conversion itself
does not apply the draft, change the working geometry, run `ADD`, or perform
any GUI/host action.

## `xfoil::InverseCpConversion`

Header:

```cpp
#include "xfoil/InverseCpConversion.h"
```

Public values and functions:

```cpp
enum class xfoil::InverseCpSide { upper, lower };

struct xfoil::InverseCpPoint {
  double xOverChord{};
  double pressureCoefficient{};
};

struct xfoil::InverseCpTarget {
  std::vector<xfoil::InverseCpPoint> upper;
  std::vector<xfoil::InverseCpPoint> lower;
};

struct xfoil::InverseCpRegion {
  xfoil::InverseCpSide side{xfoil::InverseCpSide::upper};
  double startXOverChord{};
  double endXOverChord{};
};

struct xfoil::InverseCpConversionContext {
  double machNumber{};
};

enum class xfoil::InverseQSign { positive, negative, stagnation };

struct xfoil::InverseCpSampleLocation {
  double normalizedArcLength{};
  double xOverChord{};
  xfoil::InverseCpSide side{xfoil::InverseCpSide::upper};
  xfoil::InverseQSign qSign{xfoil::InverseQSign::positive};
};

struct xfoil::InverseCpStagnationAnchor {
  double normalizedArcLength{};
  double xOverChord{};
  xfoil::InverseCpSide side{xfoil::InverseCpSide::upper};
  double stagnationPressureCoefficient{};
};

inline constexpr std::size_t xfoil::inverseCpSplineBoundary = 2500;
inline constexpr std::size_t xfoil::maxInverseCpSamplingPoints = 2500;

xfoil::Result<double> xfoil::incompressibleQMagnitudeFromCp(
    double pressureCoefficient,
    const xfoil::InverseCpConversionContext& context);
xfoil::Result<double> xfoil::pressureCoefficientFromIncompressibleQ(
    double signedIncompressibleQ,
    const xfoil::InverseCpConversionContext& context);
xfoil::Result<void> xfoil::validateInverseCpTarget(
    const xfoil::InverseCpTarget& target,
    const xfoil::InverseCpConversionContext& context);
xfoil::Result<void> xfoil::validateInverseCpTargetStructure(
    const xfoil::InverseCpTarget& target);
xfoil::Result<xfoil::InverseCpStagnationAnchor>
xfoil::validateInverseCpSamplingGrid(
    std::span<const xfoil::InverseCpSampleLocation> samplingGrid,
    const xfoil::InverseCpConversionContext& context);
xfoil::Result<xfoil::InverseTargetDistribution>
xfoil::inverseCpTargetToQ(
    const xfoil::InverseCpTarget& target,
    std::span<const xfoil::InverseCpSampleLocation> samplingGrid,
    const xfoil::InverseCpConversionContext& context);
xfoil::Result<std::vector<double>>
xfoil::resampleInverseCpTargetCp(
    const xfoil::InverseCpTarget& target,
    std::span<const xfoil::InverseCpSampleLocation> samplingGrid,
    const xfoil::InverseCpConversionContext& context);
xfoil::Result<xfoil::InverseCpTarget>
xfoil::inverseCpTargetFromSurfaceDistribution(
    const xfoil::SurfaceDistribution& distribution);
xfoil::Result<xfoil::InverseCpTarget>
xfoil::inverseQToCpTarget(
    const xfoil::InverseTargetDistribution& distribution,
    std::span<const xfoil::InverseCpSampleLocation> samplingGrid,
    const xfoil::InverseCpConversionContext& context);
```

`pressureCoefficient` is the **compressible** CPCALC-domain Cp, exactly the
domain of `SurfaceDistribution::cp`, `CPI`, `CPV` and the CPDUMP export. It is
not `-Cp`. `InverseCpTarget` keeps `upper` and `lower` separate; each side is
stored in ascending `x/c` order and has no wrap-around contour order. The target
carries no Mach number, geometry, workspace reference, control points or spline
state. `InverseCpRegion` is one selected upper or lower `x/c` range for a
workspace adapter; the endpoints are canonicalized to their min/max and no Cp
values are carried. `resampleInverseCpTargetCp` evaluates a full target's side
splines at the sampling-grid `x/c` stations without the Q conversion or the
stagnation anchor; `inverseCpTargetToQ` remains the strict conversion contract.

`inverseCpTargetFromSurfaceDistribution` accepts the owning TE-upper → LE →
TE-lower Analysis contour, canonicalizes the leading-edge `x/c` to zero, and
returns separate upper/lower targets in ascending order. Geometry import and
re-paneling can leave a TE or LE `x/c` a few 1e-8 outside `[0,1]`; the function
clamps such chord roundoff to the endpoints within `1e-6` and rejects a larger
excursion with `inverseCp.invalidSurfaceDistribution`. Cp values are copied
unchanged; the function performs no Mach conversion, stagnation correction,
workspace mutation, file I/O or GUI action. `InverseCpConversionContext` makes
the Mach number explicit. `QINF` remains the
canonical internal value `1`. There is no hidden Mach default and no analysis
configuration, Reynolds number, Ncrit, transition or viscous flag.

The scalar conversion is the exact inverse of the canonical CPCALC relation.
`COMSET` defines `BETA = sqrt(1 - M^2)` and `BFAC = 0.5*M^2/(1 + BETA)`; with
`CPINC = 1 - Q^2` and `CPCOM = CPINC/(BETA + BFAC*CPINC)`:

```text
CPINC = BETA*CPCOM / (1 - BFAC*CPCOM)
|Q|   = sqrt(1 - CPINC)
```

`QCOMP`/`QINCOM` are **not** used for Cp conversion. `incompressibleQMagnitudeFromCp`
returns the magnitude only; `pressureCoefficientFromIncompressibleQ` accepts a
signed Q and uses `Q^2`. A Cp above the Mach-dependent stagnation value
`1/(BETA + BFAC)` is rejected; Q outside the valid Karman-Tsien range is
rejected.

The Q sign is not part of Cp. It is defined by an explicit sampling grid,
`InverseCpSampleLocation`, derived from an initialized inverse current-Q
distribution: `positive` before the stagnation point, `stagnation` at it
(`Q = 0`), `negative` after it. The sign is never inferred from Cp or from the
geometric leading edge, and a point on the lower side that lies ahead of the
stagnation point is still `positive`. `validateInverseCpSamplingGrid` requires
finite strictly increasing SSPEC and `x/c` in `[0,1]`, exactly one stagnation
location and the positive/stagnation/negative pattern; it returns the owning
`InverseCpStagnationAnchor`.

`validateInverseCpTarget` requires both sides, at least two points per side,
finite values, `x/c` in `[0,1]`, strictly increasing `x/c` per side, full `[0,1]`
coverage per side (endpoints exactly `0` and `1`), and Cp not above the
stagnation Cp. Upper and lower may use different `x/c` grids.

`inverseCpTargetToQ` evaluates each side's Cp at the sample `x/c` with the
canonical neutral spline, converts to `|Q|`, applies the sampling-grid sign and
returns an owning `InverseTargetDistribution` on the given `SSPEC` stations. At
the stagnation sample the Cp is evaluated on the explicitly given side at the
anchor `x/c` and must equal the Mach-dependent stagnation Cp
`1/(BETA + BFAC)` within the canonical inverse convergence tolerance
`5.0e-7` (`QCCALC AEPS` / `SCINIT SEPS`). A mismatch fails with
`inverseCp.stagnationMismatch`; a valid anchor sets `Q = 0` exactly. The
conversion does not extrapolate, mutate a workspace, apply a MDES/QDES target
or execute. `inverseQToCpTarget` is the reverse projection: each distribution
point must correspond index-wise to the sampling grid (same `SSPEC`), Cp is
produced by CPCALC, and each side is sorted by ascending `x/c`. The sampling
`stagnation` sample is emitted with the canonical Mach-dependent stagnation Cp
rather than CPCALC applied to a roundoff/relocated nonzero Q, so a following
target round trip still satisfies the anchor. The Full Cp draft likewise
restores the fixed stagnation anchor (and the leading-edge point on its side)
after additive editing, so distant edits cannot move it. It performs no GUI
`-Cp` negation.

Implemented error codes:

```text
inverseCp.invalidTarget
inverseCp.missingSide
inverseCp.tooFewPoints
inverseCp.nonMonotonic
inverseCp.nonFiniteCp
inverseCp.cpOutOfRange
inverseCp.invalidMach
inverseCp.invalidSamplingGrid
inverseCp.stagnationAmbiguous
inverseCp.stagnationMismatch
inverseCp.incompleteCoverage
inverseCp.interpolationFailed
inverseCp.capacityExceeded
inverseCp.numericalFailure
```

All conversions are pure: inputs are unchanged, all returned data is owned by
the caller, and there is no file, console, environment or Qt dependency. A Cp
target side is interpolated with the neutral SPLIND up to
`inverseCpSplineBoundary = 2500` points and with the canonical non-oscillating
SPLINA above it; there is no artificial per-side point cap, so upper and lower
are independent and their combined point count may exceed 2500. The sampling
grid and its output distribution are validated separately against
`maxInverseCpSamplingPoints = 2500`, the canonical target-distribution spline
capacity; that is not a cap on the Cp target side point counts. Workspace
adapters that build the sampling grid from a Full or Mixed Inverse workspace,
QDES segment selection, analysis/host integration, file import and any Cp GUI
are outside the adapter scope. Analysis busy/convergence/viscous/geometry-mismatch warnings
are host concerns and are not part of this conversion.

## `xfoil::InverseCpDraft`

Header:

```cpp
#include "xfoil/InverseCpDraft.h"
```

Public values and functions:

```cpp
struct xfoil::InverseCpCurveDraft {
  std::vector<xfoil::InverseCpPoint> controlPoints;
};

struct xfoil::FullProfileInverseCpDraft {
  xfoil::InverseCpCurveDraft upper;
  xfoil::InverseCpCurveDraft lower;
};

struct xfoil::InverseCpDeltaPoint {
  double xOverChord{};
  double deltaPressureCoefficient{};
};

inline constexpr double xfoil::inverseCpDraftMinimumSpacing = 1.0e-5;

struct xfoil::SelectedRegionInverseCpDraft {
  xfoil::InverseCpSide side{xfoil::InverseCpSide::upper};
  double startXOverChord{};
  double endXOverChord{};
  std::vector<xfoil::InverseCpDeltaPoint> controlPoints;
};

xfoil::Result<xfoil::InverseCpTarget> xfoil::evaluateFullProfileCpDraft(
    const xfoil::FullProfileInverseCpDraft& draft,
    std::span<const double> upperEvaluationGrid,
    std::span<const double> lowerEvaluationGrid);

xfoil::Result<xfoil::InverseCpTarget> xfoil::applySelectedRegionCpDraft(
    const xfoil::InverseCpTarget& source,
    const xfoil::SelectedRegionInverseCpDraft& draft,
    std::span<const double> upperEvaluationGrid,
    std::span<const double> lowerEvaluationGrid);
```

Drafts are owning, pure value types. They carry control points but no Mach
number, workspace/session reference, GUI selection, stagnation knowledge,
origin information or spline state. Upper and lower sides are independent.
Control points are the actual interpolated curve points; the library never
reduces, generates, clamps or otherwise changes them. The later GUI decides
which existing Cp points it offers as initial control points.

A full-profile control-point curve requires at least two points, finite
`x/c` and Cp, `x/c` in `[0,1]`, strictly increasing `x/c`, and explicit
`x/c = 0` and `x/c = 1` endpoints. The evaluation grids are explicit; there is
no hidden standard resolution and no sampling on an MDES/QDES grid in this
contract. Each grid requires at least two points, finite values, `[0,1]`,
strictly increasing values, explicit `0` and `1` endpoints and at most
`maxInverseCpSamplingPoints = 2500` points. Upper and lower may use different
grids. Evaluation uses the canonical neutral `SPLIND`/`SEVAL` path with the
`-999.0` end conditions; control points are interpolated exactly and there is
no extrapolation. The draft path never uses the non-interpolating `SPLINA`
fallback: more than `inverseCpSplineBoundary = 2500` control points fail with
`inverseCp.capacityExceeded`. The result is owning and no workspace is
touched.

Draft control points are additionally separated by at least
`inverseCpDraftMinimumSpacing = 1.0e-5` in `x/c`; exact equality is valid and a
smaller gap fails with `inverseCp.minimumSpacing`. The value is derived from
the canonical inverse `x/c` inversion tolerance (the `sinvrt` reproduction
accuracy used by the camber conversion), is independent of zoom, DPI and the
pixel selection radius, and is not a Cp-sample merge tolerance, a comparison
tolerance for unrelated `x/c` grids or a spacing requirement for Analysis
source points or workspace sampling grids.

The full-profile draft has no Mach context and therefore no stagnation-Cp
knowledge. It never inserts, moves or clamps a stagnation Cp; a formally
smooth draft can still be rejected later by `setCpDesignTarget` with
`inverseCp.stagnationMismatch`.

A selected-region draft applies

```text
Cp_target(x) = Cp_source(x) + ΔCp(x)   inside [start,end]
Cp_target(x) = Cp_source(x)            outside
```

on exactly one side. `start`/`end` may be given in either order and are
canonicalized to min/max; they must be finite, in `[0,1]` and distinct. The
ΔCp control points must lie inside the closed region, be strictly increasing,
include the two boundary points exactly, and carry ΔCp = 0 at both boundaries.
The ΔCp spline uses the canonical `SPLIND`/`SEVAL` path with explicitly
specified zero first derivatives at both boundaries, so the additive change
attaches value- and slope-continuously (C1). C2 at the boundary is not part of
the public contract. Outside the region the evaluated source Cp is preserved
exactly; the other side is the evaluated source Cp. The function performs no Q
conversion, no QDES segment mapping and no workspace mutation. The source must
be a structurally valid full Cp target; the source is not checked against a
Mach-dependent stagnation Cp.

Chaining is explicit: a full-profile draft evaluated with
`evaluateFullProfileCpDraft` can be passed to
`FullInverseDesignWorkspace::setCpDesignTarget`; a selected-region draft
evaluated with `applySelectedRegionCpDraft` can be passed to
`MixedInverseDesignWorkspace::setCpTargetRegion`. Neither chain executes a
design automatically, transfers geometry, edits a GUI draft, reads a file or
uses a Qt type.

Implemented draft error codes are `inverseCp.tooFewControlPoints`,
`inverseCp.invalidControlPoints`, `inverseCp.invalidRegion`,
`inverseCp.endpointConstraint`, `inverseCp.invalidEvaluationGrid` and
`inverseCp.splineFailed`, plus the reused `inverseCp.missingSide`,
`inverseCp.nonFiniteCp`, `inverseCp.nonMonotonic`,
`inverseCp.incompleteCoverage`, `inverseCp.capacityExceeded` and
`inverseCp.numericalFailure`.

## Inverse-design data models

Header:

```cpp
#include "xfoil/InverseDesignData.h"
```

This header introduces the shared, owning value types for inverse design. It
defines data models only. It does not expose a workspace, a numeric inverse
algorithm, a cursor operation, a widget, a worker, cancellation, transfers or
file I/O. The Full Inverse and Mixed Inverse point grids and their distinct
semantics remain separate.

Public capacities that a caller may check before a later workspace call:

```cpp
inline constexpr std::size_t xfoil::maxFullInverseOperatingValues = 5;
inline constexpr std::size_t xfoil::maxMixedInversePanels = 596;
```

Target distribution values:

```cpp
struct xfoil::InverseTargetPoint {
  double normalizedArcLength{};
  double incompressibleVelocityRatio{};
};

struct xfoil::InverseTargetDistribution {
  std::vector<xfoil::InverseTargetPoint> points;
};
```

`normalizedArcLength` is the normalized arc length `S/S(N)` along the contour,
in the range `[0,1]`. `incompressibleVelocityRatio` is the dimensionless
incompressible target surface velocity `Q` on that normalized coordinate. It
is not raw `V/Vinf`, not `Cp`, not `-Cp` and not a `Cp` difference; no separate
compressibility conversion is applied by the caller. The historical plot
coordinate `1 - SSPEC` is a view transform and is not a public data value. The
point count is `points.size()`; there is no separate active length. The
distribution owns its points and contains no spline values, mapping
coefficients, circle-plane data or file-origin metadata.

Full Inverse design definition:

```cpp
enum class xfoil::InverseOperatingSpecificationKind {
  alpha,
  liftCoefficient
};

enum class xfoil::FullInverseDesignInputState {
  active,
  supersededByCompiledState
};

struct xfoil::FullInverseDesignDefinition {
  xfoil::InverseTargetDistribution designDistribution;
  xfoil::InverseOperatingSpecificationKind operatingKind{
      xfoil::InverseOperatingSpecificationKind::alpha};
  std::vector<double> operatingValues;
};

struct xfoil::FullInverseOperatingDistribution {
  double operatingValue{};
  xfoil::InverseTargetDistribution distribution;
};

struct xfoil::FullInverseOperatingSnapshot {
  xfoil::InverseOperatingSpecificationKind kind{
      xfoil::InverseOperatingSpecificationKind::alpha};
  std::vector<xfoil::FullInverseOperatingDistribution> distributions;
};
```

MDES has exactly one authoritative design distribution (the shared `Cn` shape
input) and one global operating-specification kind with one to
`maxFullInverseOperatingValues` numeric operating values. Every value uses the
same kind; mixing alpha and lift coefficient in one definition is not
representable and multiple independent input distributions are not accepted.
For `alpha`, each operating value is the angle of attack in degrees (the public
convention). For `liftCoefficient`, each operating value is the dimensionless
lift coefficient. The internal core keeps angles in radians; that boundary is
not part of this public value. Smoothing and filter settings are not part of
the design definition.

The Full Inverse state has three separate levels:

- the design input, which is the `CNCALC` input while its state is `active`;
- the compiled `Cn`/`PIQ`/mapping state produced from that input;
- the derived operating distributions produced by `QSPCIR` from the compiled
  state and the alpha/CL values.

`FullInverseDesignInputState::active` means the stored design distribution is
the authoritative input that produced the current compiled state.
`supersededByCompiledState` means `FILT`, `SYMM` or `PERT` changed the
compiled state; the stored design is retained as user history, but it is no
longer the effective target. It is not invalid, deleted or automatically
reused.

`FullInverseOperatingSnapshot` is an owning read-only view of the derived
operating distributions. It is not an independent design input: changing an
alpha/CL value regenerates these distributions but does not change the compiled
shape state or the result geometry. A genuine design-Q change recompiles the
`Cn` state and can change the `execute` geometry. No arbitrary Qspec column is
treated as the authoritative design input.

Mixed Inverse target segment:

```cpp
struct xfoil::InverseTargetSegment {
  std::size_t firstIndex{};
  std::size_t lastIndex{};
};
```

Indices are 0-based and both bounds are inclusive. They refer to the Mixed
Inverse target distribution and the panel contour. The stagnation-point
exclusion is a later Mixed Inverse workspace validation and is not modelled
here. No pointer, iterator or second coordinate form is present.

Snapshot:

```cpp
struct xfoil::InverseDistributionSnapshot {
  xfoil::InverseTargetDistribution target;
  xfoil::InverseTargetDistribution current;
};
```

Target and current use the same coordinate and `Q` semantics. The snapshot is
read-only by value, owns both distributions, contains no workspace or session
reference, no plot colors and no view state, and stays valid after the
producing workspace is destroyed.

Convergence, diagnostics and results:

```cpp
enum class xfoil::InverseConvergenceStatus {
  notRun,
  converged,
  notConverged
};

struct xfoil::FullInverseDiagnostics {
  std::size_t iterations{};
  double maxCoefficientIncrement{};
  xfoil::InverseConvergenceStatus status{
      xfoil::InverseConvergenceStatus::notRun};
};

struct xfoil::MixedInverseDiagnostics {
  std::size_t iterations{};
  xfoil::InverseConvergenceStatus status{
      xfoil::InverseConvergenceStatus::notRun};
};

struct xfoil::FullInverseDesignResult {
  xfoil::geometry::AirfoilGeometry geometry;
  xfoil::FullInverseDiagnostics diagnostics;
};

struct xfoil::MixedInverseDesignResult {
  xfoil::geometry::AirfoilGeometry geometry;
  xfoil::MixedInverseDiagnostics diagnostics;
};
```

`FullInverseDiagnostics::iterations` is the number of executed MAPGEN
iterations; `maxCoefficientIncrement` is the final recorded maximum coefficient
increment. `MixedInverseDiagnostics::iterations` is the number of fully
completed MIXED iterations (zero when cancelled before the first completed
iteration). Full Inverse and Mixed Inverse do not share a comparable residual,
so only the Full Inverse carries one; no placeholder MIXED residual is
invented. Cancellation is reported as a structured cancellation error, not as
an `InverseConvergenceStatus` value.

The result values own their geometry and diagnostics. A result may exist for a
`notConverged` run; the status is carried in the diagnostics. A result contains
no panel geometry, no analysis configuration, no comparison polars, no
workspace or session reference and no file I/O.

Inverse iteration progress and cancellation control:

```cpp
enum class xfoil::InverseDesignPhase {
  fullInverseIteration,
  mixedInverseIteration
};

struct xfoil::InverseIterationProgress {
  xfoil::InverseDesignPhase phase{
      xfoil::InverseDesignPhase::fullInverseIteration};
  std::size_t iteration{};
  std::optional<std::size_t> iterationLimit;
  std::optional<double> residual;
  xfoil::InverseConvergenceStatus status{
      xfoil::InverseConvergenceStatus::notRun};
};

using xfoil::InverseProgressCallback =
    std::function<void(const xfoil::InverseIterationProgress&)>;

struct xfoil::InverseExecutionControl {
  const xfoil::CancellationToken* cancellation{nullptr};
  xfoil::InverseProgressCallback progress;
};
```

`iteration` is the 1-based index of the fully completed iteration.
`iterationLimit` is present only when the caller explicitly supplied a limit
(the Mixed Inverse `maxIterations`); the Full Inverse MAPGEN limit is fixed and
is not reported as a caller limit. `residual` is the canonical Full Inverse
`dcnMax` and is absent for the Mixed Inverse. `status` is `converged` only for
the iteration that reached the convergence criterion. There is no percentage
and no global total-progress promise. The callback runs synchronously on the
executing thread, must not re-enter the workspace, and exceptions are converted
to the existing `progress.callbackFailure` error at the public boundary. The
`CancellationToken` is non-owning and must stay alive for the synchronous call.

The data models are owning values, are independent of Qt and the session and
core layers, and perform no file, console or GUI I/O. This API introduces no
workspace, no widget, no automatic Full/Mixed target transfer, no resampling
between the two point grids and no analysis-Cp-to-target conversion.

## `xfoil::FullInverseDesignWorkspace`

Header:

```cpp
#include "xfoil/FullInverseDesignWorkspace.h"
```

`FullInverseDesignWorkspace` is the public owning Full Inverse (MDES)
workspace. It owns the source geometry, the explicit paneling options, an
independent internal panel contour, the canonical MDES mapping state, the
design definition, the optional result geometry and a clean checkpoint. It is
independent of `XFoilSession`, `GeometryDesignWorkspace`,
`CamberDesignWorkspace` and the optional Qt widgets. It is move-only.

```cpp
struct xfoil::FullInverseDesignSetup {
  xfoil::geometry::AirfoilGeometry geometry;
  xfoil::PanelingOptions paneling;
};

xfoil::FullInverseDesignWorkspace workspace;
xfoil::FullInverseDesignSetup setup;
setup.geometry = geometry;          // unpaneled, owning
setup.paneling.panelCount = 160;    // explicit paneling options
xfoil::Result<void> adopted = workspace.adopt(std::move(setup));
```

`adopt` copies the caller's geometry and paneling options, validates them,
generates an independent panel contour with exactly the requested options,
initializes the canonical MDES mapping state and initializes the design
distribution to the current Q. On success no result exists, the diagnostics
are `notRun`, and the workspace is clean. On failure the previous workspace
state is unchanged. The workspace never normalizes, reorients, closes the
trailing edge or runs an analysis.

The source geometry remains the reset target. The internal panel contour and
the MDES mapping state are private. `execute` produces an owning result
geometry equivalent to the historical MDES buffer result; the source is never
changed automatically and the result is never re-paneled or transferred.

Queries (all owning except the lifetime-bound `sourceGeometry()` view):

```cpp
bool hasGeometry() const noexcept;
const xfoil::geometry::AirfoilGeometry& sourceGeometry() const noexcept;
xfoil::PanelingOptions panelingOptions() const;
xfoil::InverseTargetDistribution currentDistribution() const;
xfoil::FullInverseDesignDefinition designDefinition() const;
xfoil::FullInverseOperatingSnapshot derivedOperatingDistributions() const;
xfoil::FullInverseDesignInputState designInputState() const noexcept;
std::optional<xfoil::FullInverseOperatingDistribution>
effectiveOperatingDistribution() const;
xfoil::InverseTargetSegment targetSegment() const;
bool hasResult() const noexcept;
std::optional<xfoil::FullInverseDesignResult> result() const;
xfoil::FullInverseDiagnostics diagnostics() const;
bool isDirty() const;
```

`currentDistribution` is the captured current Q on the internal `SSPEC` grid.
`designDefinition` returns the stored design input, the global operating kind
and one to five canonical operating values. It never returns a QSPCIR-derived
operating column. `derivedOperatingDistributions` returns the owning QSPCIR
snapshot for the same compiled state; those values are read-only derivations
and are not accepted as design input. `effectiveOperatingDistribution` is the
first derived operating column (`Alpha <value> deg` or `CL <value>`), and is
absent for an empty workspace.

The atomic design-definition setter replaces the complete definition:

```cpp
xfoil::Result<void> setDesignDefinition(
    const xfoil::FullInverseDesignDefinition& definition);
```

MDES has exactly one design distribution (one shared `Cn` shape state) and one
global operating kind. The definition must contain one to five operating values
of the same kind; every value is either alpha in degrees or a dimensionless
lift coefficient. Multiple independent input distributions and mixed alpha/CL
entries are not accepted. The design distribution uses normalized arc length
`S/S(N)` and the dimensionless incompressible target Q; it must contain a
stagnation point (both signs) and is resampled onto the internal grid with the
existing canonical spline primitives only. No GETVOV raw-arc normalization and
no `QINCOM` compressibility conversion is applied by the caller.

The compilation order is: validate input, store the design distribution,
compile `CNCALC` from it, set the operating kind and values, run `QSPCIR` for
all derived columns, then commit atomically. On failure none of the design,
operating, compiled, derived, result, diagnostics, segment, checkpoint or dirty
state changes. A genuine design-Q change invalidates the previous result. An
operating-only alpha/CL change regenerates only derived operating
distributions and preserves CN, mapping and result geometry. The target-Q
editor edits the design distribution only while the input is `active`; the
alpha/CL list may also update operating values while the input is
`supersededByCompiledState`. `execute` consumes the compiled `Cn`/mapping
state, never an arbitrary Qspec column.

The operating-only API is:

```cpp
xfoil::Result<void> setOperatingSpecification(
    xfoil::InverseOperatingSpecificationKind kind,
    std::span<const double> values);

xfoil::Result<void> useEffectiveOperatingDistributionAsDesign();
```

`setOperatingSpecification` validates one to five finite values, runs QSPCIR
against the existing compiled Cn state and leaves design input, CN, mapping and
result unchanged. The input state is preserved.

`useEffectiveOperatingDistributionAsDesign` is the only explicit adoption of
the effective distribution as a new design target. It keeps the effective
first operating value, recompiles CN, regenerates all derived columns, sets the
input state to `active` and invalidates the result. It is never automatic and
may introduce the documented small QSPCIR-to-CNCALC roundtrip difference.

### Full-profile Cp snapshot and target

Owning snapshot value and the two Cp-adapter methods:

```cpp
struct xfoil::FullInverseCpSnapshot {
  xfoil::InverseCpTarget current;
  xfoil::InverseCpTarget effectiveTarget;
  xfoil::InverseCpStagnationAnchor stagnation;
  xfoil::FullInverseDesignInputState designInputState;
};

xfoil::Result<xfoil::FullInverseCpSnapshot> cpSnapshot(
    const xfoil::InverseCpConversionContext& context) const;

xfoil::Result<void> setCpDesignTarget(
    const xfoil::InverseCpTarget& target,
    const xfoil::InverseCpConversionContext& context);
```

`cpSnapshot` builds the canonical MDES Cp sampling grid from the captured
current Q (`QGAMM` on `SSPEC`), the chord-projected `XSPOC` and the geometric
leading-edge arc `SSPLE`. The single stagnation point comes from the canonical
`STFIND` sign change; if it lies between grid points it is inserted with its
geometry-projected `x/c`. The shared geometric leading-edge node (`SSPLE`,
`x/c = 0`) is inserted and presented at `x/c = 0` on both side curves; the
contour TE endpoints are represented at `x/c = 1`. `current` is the Cp of the
captured current Q. `effectiveTarget` is the Cp of the active design
distribution or, while the input is `supersededByCompiledState`, of the
effective operating column. Both are compressible CPCALC-domain Cp curves with
separate ascending upper/lower sides. The snapshot is read-only with respect to
dirty, result, CN and mapping state, owns all data and uses the explicit Mach
context.

`setCpDesignTarget` validates the workspace and the Cp target, converts it to
signed incompressible Q on the canonical sampling grid with the public Cp conversion
contract, preserves the current operating kind and one to five operating
values, and compiles through the same atomic path as `setDesignDefinition`.
The canonical Cp spline is used unchanged, preserving exact reproduction. Only
when it would leave the stagnation Cp near the leading edge, making a
non-stagnation sample evaluate to `Q = 0`, does the adapter switch to a
linear resample on the exact sampling `x/c` stations. This keeps the evaluated
Cp at or below the analysis value, so a leading-edge overshoot cannot create a
second `Q = 0` sample besides the physical stagnation (which made edited
low-CL nose targets singular or non-finite). The structural target validation
runs first, so invalid targets keep their original atomic error. On
success the design input state is `active`, the result and diagnostics are
invalidated, the derived/effective columns are regenerated and dirty is
re-evaluated. It does not execute, transfer geometry, edit a GUI draft or touch
file state. The target must reach the stagnation Cp at the canonical anchor
(public Cp conversion contract); a mismatch or an invalid target is atomic. The existing Q-based
`useEffectiveOperatingDistributionAsDesign` remains the only explicit
derived-to-design adoption; there is no automatic Cp-to-design path.

The adapter reuses the `inverseCp.*` errors and adds
`fullInverse.cpSamplingFailed` and `fullInverse.cpSnapshotUnavailable` for the
MDES grid/snapshot construction. Analysis busy/convergence/viscous/geometry
warnings, file import, GUI drafts and host transfers are not part of this
adapter.

The remaining operations are atomic:

```cpp
xfoil::Result<void> resetDesignDistributionToCurrent();  // QSET
xfoil::Result<void> setSymmetry(bool enabled);           // SYMM
xfoil::Result<void> setTrailingEdgeGap(double dx, double dy); // TGAP
xfoil::Result<void> setTrailingEdgeAngle(double degrees); // TANG
xfoil::Result<void> setTargetSegment(std::size_t firstIndex,
                                     std::size_t lastIndex); // MARK
xfoil::Result<void> clearTargetSegment();
xfoil::Result<void> smoothTargetSegment();               // SMOO
xfoil::Result<void> applyTargetFilter();                 // FILT
xfoil::Result<void> setSlopeMatching(bool enabled);      // SLOP
```

`setTargetSegment` uses 0-based inclusive bounds on the internal target grid;
`clearTargetSegment` restores the full-range default. `setSlopeMatching`
affects later modified-target work and does not invalidate the current result.
The trailing-edge gap components are in chord units; the trailing-edge angle is
in degrees. `resetDesignDistributionToCurrent` stores the current Q as the new
authoritative design distribution, recompiles `Cn` and regenerates all derived
columns. `smoothTargetSegment` smooths the stored design distribution before
recompiling and sets the input state to `active`. `resetDesignDistributionToCurrent`
also sets `active`. `applyTargetFilter` and an effective `setSymmetry(true)`
invalidate the previous result and set `supersededByCompiledState`; they keep
the stored design input unchanged. `setTrailingEdgeGap` and
`setTrailingEdgeAngle` change mapping/TE settings without changing the design
input or its active/superseded status, and invalidate the previous result.

The historical DUMP is available as an owning read-only report:

```cpp
struct xfoil::FullInverseCoefficientRow {
  std::size_t mode{};
  double cnReal{};
  double cnImag{};
  double piqReal{};
  double piqImag{};
};

xfoil::Result<std::vector<xfoil::FullInverseCoefficientRow>>
coefficientSpectrum() const;
```

It does not change dirty state and contains no file text.

PERT followed by execution is one atomic operation:

```cpp
xfoil::Result<xfoil::FullInverseDesignResult> perturbAndExecute(
    std::size_t modeIndex, double realIncrement, double imaginaryIncrement);
```

`modeIndex` is the public 0-based coefficient index. On any failure the
coefficient state, result and workspace are unchanged.

Execution:

```cpp
xfoil::Result<xfoil::FullInverseDesignResult> execute();
```

`execute` runs the canonical MAPGEN path on a candidate state, owns the
generated geometry, stores and returns the result. A converged and a complete
not-converged run both produce a result; the convergence status is carried in
the diagnostics. No PANE, re-paneling, analysis start or host transfer occurs.
If the core does not produce a complete geometry, the call fails and the
previous workspace state is kept.

Cancellable execution:

```cpp
xfoil::Result<xfoil::FullInverseDesignResult> execute(
    const xfoil::InverseExecutionControl& control);
xfoil::Result<xfoil::FullInverseDesignResult> perturbAndExecute(
    std::size_t modeIndex, double realIncrement, double imaginaryIncrement,
    const xfoil::InverseExecutionControl& control);
```

The cancellable form preserves the existing synchronous methods (an empty
control is equivalent to them). Cancellation is checked before the first
iteration, between fully completed MAPGEN iterations and immediately before the
final workspace commit; it is never checked in the middle of a linear solve or
matrix update. A cancelled call returns the structured
`ErrorCategory::cancelled` / `analysis.cancelled` error and leaves the complete
workspace unchanged (source, design definition, mapping state, result,
diagnostics, checkpoint and dirty state). Cancellation is distinct from
non-convergence: a complete non-converged run still commits its result.
Progress is reported after each completed iteration with
`InverseDesignPhase::fullInverseIteration`, the iteration index, the `dcnMax`
residual and the convergence state; `iterationLimit` is absent because the
MAPGEN limit is fixed. For `perturbAndExecute`, cancellation before the first
iteration also discards the perturbation; the PERT TE-gap Newton consumes
cancellation only, so progress events stay monotonic and describe the final
MAPGEN pass.

Dirty and checkpoint:

```cpp
bool isDirty() const;
xfoil::Result<void> markClean();
xfoil::Result<void> resetToSource();
```

`isDirty` compares the complete dirty-relevant workspace state with the clean
checkpoint. `markClean` records the current state as the checkpoint without
changing source, design definition or result. `resetToSource` rebuilds the
panel contour, mapping state and initial target from the unchanged source and
stored paneling options, removes the result and establishes a clean checkpoint.

All mutations operate on a complete candidate state and commit only on success;
on failure the source, paneling options, panel contour, design definition,
settings, segment, mapping state, result, diagnostics, checkpoint and dirty
state are unchanged. Normal input errors are returned as values, not
exceptions. Error codes use the stable `fullInverse.*` prefix (for example
`fullInverse.noGeometry`, `fullInverse.invalidGeometry`,
`fullInverse.invalidPaneling`, `fullInverse.panelingFailed`,
`fullInverse.notInitialized`, `fullInverse.invalidDefinition`,
`fullInverse.nonFiniteParameter`, `fullInverse.invalidDistribution`,
`fullInverse.invalidSegment`, `fullInverse.invalidCoefficientIndex`,
`fullInverse.capacityExceeded`, `fullInverse.numericalFailure`,
`fullInverse.operationFailed` and `fullInverse.internal`).

The workspace performs no file, console or GUI I/O, depends on no Qt type and
uses no global mutable state. It exposes no raw circle arrays, mapping
coefficients, session state or file paths. No Mixed Inverse API, widget,
worker or host transfer is part of this type; cancellation and progress are
provided only through the explicit execution controls described above. The
source geometry and the owning result value carry no analysis configuration,
comparison polars or panelling of the result.

## `xfoil::MixedInverseDesignWorkspace`

Header:

```cpp
#include "xfoil/MixedInverseDesignWorkspace.h"
```

`MixedInverseDesignWorkspace` is the public owning Mixed Inverse (QDES)
workspace. It owns the source geometry, the explicit paneling options and
alpha, an independent internal panel contour, the canonical QDES/SPECAL state,
one target Q distribution, the working geometry, a one-step execute-restore
checkpoint and a clean checkpoint. It is independent of `XFoilSession`, the
Geometry Design, Camber Design and Full Inverse workspaces and the optional Qt
widgets. It is move-only.

```cpp
struct xfoil::MixedInverseDesignSetup {
  xfoil::geometry::AirfoilGeometry geometry;
  xfoil::PanelingOptions paneling;
  double alphaDegrees{};
};

xfoil::MixedInverseDesignWorkspace workspace;
xfoil::MixedInverseDesignSetup setup;
setup.geometry = geometry;          // unpaneled, owning
setup.paneling.panelCount = 160;    // explicit paneling options
setup.alphaDegrees = 2.0;           // explicit angle of attack in degrees
xfoil::Result<void> adopted = workspace.adopt(std::move(setup));
```

`adopt` copies and validates the setup, generates an independent panel contour
with exactly the requested options, sets alpha and runs the canonical inviscid
SPECAL/QDES initialization. The target distribution is initialized to the
current Q. No segment, result or restore point exists and the workspace is
clean. On failure the previous workspace state is unchanged. No analysis
configuration, Reynolds number, Ncrit, transition setting, target distribution
or file origin is part of the setup.

The source geometry remains the reset target. The internal panel contour and
the QDES state are private. `execute` updates the working geometry atomically;
the source is never changed automatically and the result is never re-paneled or
transferred.

Queries (owning except the lifetime-bound `sourceGeometry()` view):

```cpp
bool hasGeometry() const noexcept;
const xfoil::geometry::AirfoilGeometry& sourceGeometry() const noexcept;
xfoil::geometry::AirfoilGeometry workingGeometry() const;
xfoil::PanelingOptions panelingOptions() const;
double alphaDegrees() const noexcept;
xfoil::InverseTargetDistribution currentDistribution() const;
xfoil::InverseTargetDistribution targetDistribution() const;
std::optional<xfoil::InverseTargetSegment> targetSegment() const;
bool hasResult() const noexcept;
std::optional<xfoil::MixedInverseDesignResult> result() const;
xfoil::MixedInverseDiagnostics diagnostics() const;
bool canRestore() const noexcept;
bool isDirty() const;
```

`currentDistribution` is the current inviscid Q on the current panel grid.
`targetDistribution` is the one QDES target distribution. `targetSegment` is
present only while a target segment is marked.

Target distribution:

```cpp
xfoil::Result<void> setTargetDistribution(
    const xfoil::InverseTargetDistribution& target);
```

The target is replaced atomically and owns its points. It must use exactly the
workspace's current target grid: the point count and normalized-arc-length
values obtained from `targetDistribution()` (after adoption this equals the
current QDES/panel grid). The values are the dimensionless incompressible Q and
must be finite. There is no resampling and no Analysis-Cp conversion. A
successful change invalidates the previous result and the restore checkpoint.

The remaining operations are atomic:

```cpp
xfoil::Result<void> resetTargetToCurrentDistribution();  // QSET
xfoil::Result<void> setTargetSegment(std::size_t firstIndex,
                                     std::size_t lastIndex); // MARK
xfoil::Result<void> clearTargetSegment();
xfoil::Result<void> smoothTargetSegment();               // SMOO
xfoil::Result<void> setSlopeMatching(bool enabled);      // SLOP
xfoil::Result<void> setEndpointCurvatureConstraint(bool enabled); // CPXX
```

`setTargetSegment` uses 0-based inclusive bounds on the current QDES/panel grid
and requires distinct bounds; the canonical stagnation point must not lie in
the segment. Execute is rejected while no segment is marked. `clearTargetSegment`
keeps the target distribution and working geometry. `smoothTargetSegment`
smooths inside the marked segment, or the full distribution when no segment is
marked. `setSlopeMatching` controls tangent endpoint matching for a later
modified target segment. `setEndpointCurvatureConstraint` is the historical
CPXX second-difference (curvature) endpoint constraint of the target segment in
the mixed-inverse solve. These design-affecting changes invalidate the previous
result and the restore checkpoint.

#### Selected-region Cp snapshot and target

Owning snapshot/mapping values and the three adapter methods:

```cpp
struct xfoil::MixedInverseCpRegionMapping {
  xfoil::InverseCpRegion requestedRegion;
  xfoil::InverseTargetSegment targetSegment;
  double resolvedStartXOverChord{};
  double resolvedEndXOverChord{};
};

struct xfoil::MixedInverseCpSnapshot {
  xfoil::InverseCpTarget current;
  xfoil::InverseCpTarget target;
  xfoil::InverseCpStagnationAnchor stagnation;
  std::optional<xfoil::InverseTargetSegment> targetSegment;
  std::optional<xfoil::InverseCpSide> targetSegmentSide;
};

xfoil::Result<xfoil::MixedInverseCpSnapshot> cpSnapshot(
    const xfoil::InverseCpConversionContext& context) const;

xfoil::Result<xfoil::MixedInverseCpRegionMapping> cpRegionMapping(
    const xfoil::InverseCpRegion& region) const;

xfoil::Result<xfoil::MixedInverseCpRegionMapping> setCpTargetRegion(
    const xfoil::InverseCpTarget& target,
    const xfoil::InverseCpRegion& region,
    const xfoil::InverseCpConversionContext& context);

xfoil::Result<xfoil::MixedInverseCpRegionMapping> extendCpTargetRegion(
    const xfoil::InverseCpTarget& target,
    const xfoil::InverseCpRegion& region,
    const xfoil::InverseCpConversionContext& context);

xfoil::Result<void> resetCpTargetToCurrentDistribution();
```

`cpSnapshot` builds the same canonical mixed Cp sampling grid as the Full
adapter: current QDES `QGAMM` on `SSPEC`, the chord-projected `XSPOC`, the
geometric leading-edge arc `SSPLE`, the `STFIND` stagnation node and the shared
leading-edge node at `x/c = 0` on both sides. `current` is the Cp of the current
Q and `target` is the Cp of the one QDES target distribution. Both are
compressible CPCALC-domain Cp curves with ascending upper/lower sides. The
snapshot is pure and owns all data; `targetSegment` is present only while a
target segment is marked.

`cpRegionMapping` resolves one `InverseCpRegion` against the **existing** current
panel points. Only points on the requested side whose canonical `x/c` is inside
the closed region are selected, the endpoints may be given in either order, and
the selected points form one contiguous index range. It creates no point and
does not mutate the workspace. The result carries the requested region, the
0-based inclusive segment and the resolved `x/c` range. Fewer than two selected
points fail with `mixedInverse.segmentTooShort`; non-finite or out-of-range
endpoints fail with `mixedInverse.invalidRegion`.

`setCpTargetRegion` takes a full owning Cp target, keeps the current Q exactly
outside the resolved segment and uses the target only inside it. It resamples
the current and target Cp on the canonical mixed sampling grid, composes the
selected-region Cp with the current Cp elsewhere, converts the composite with
the public Cp conversion contract and atomically applies the target distribution and the
resolved segment to one candidate QDES state. Outside the segment the target Q
is bit-exact `QGAMM`; no panel point is created. Stagnation in the resolved
segment fails with `mixedInverse.stagnationInTarget`; an invalid Cp target, a
grid failure or any conversion failure leaves the workspace unchanged. No GUI
draft, file I/O, execute, geometry transfer or resampling of the QDES grid
occurs.

`extendCpTargetRegion` is the explicit cumulative QDES operation. Without an
existing target segment it behaves exactly like `setCpTargetRegion`. With an
existing segment on the same canonical surface it keeps the existing target Q
outside the new resolved region, uses only the new region's Cp target inside
it, and extends the segment to
`[min(old.first,new.first), max(old.last,new.last)]`. Values between two
separated edited regions therefore remain the previously applied target; no
automatic smoothing or reset is inserted. The existing target segment side is
derived from the canonical `SSPEC`/`SSPLE` panel sampling state and is exposed
as `MixedInverseCpSnapshot::targetSegmentSide`; a segment that crosses the
surface boundary or has no unambiguous side fails with
`mixedInverse.targetSegmentSideAmbiguous`. A new region on the other surface
fails with `mixedInverse.targetSideLocked` and a message that asks the user to
reset the target to current Q; it does not reset or switch surfaces
automatically. A successful cumulative apply invalidates the previous result
and restore checkpoint, leaves the working geometry unchanged, does no execute
and commits only after the complete candidate target/segment validation.

`resetCpTargetToCurrentDistribution` is the explicit Cp-workflow reset: it
sets the target to the current Q, clears the target segment and its side lock,
and invalidates the result and restore checkpoint. The historical
`resetTargetToCurrentDistribution` keeps its segment-retention contract.

The adapter reuses `inverseCp.*`, adds `mixedInverse.cpSamplingFailed` for the
grid construction and adds `mixedInverse.invalidRegion`,
`mixedInverse.segmentTooShort`, `mixedInverse.regionNotContiguous`,
`mixedInverse.targetSegmentSideAmbiguous` and
`mixedInverse.targetSideLocked` for region and side-lock resolution.

Execution and one-step restore:

```cpp
xfoil::Result<xfoil::MixedInverseDesignResult> execute(
    std::size_t maxIterations);

xfoil::Result<void> restoreBeforeLastExecute();
```

`execute` requires a marked target segment and an explicit iteration limit,
runs the canonical MIXED solve on a candidate state, owns the generated working
geometry as the result and stores it. A converged and a complete not-converged
run both produce a result; the convergence status is carried in the
diagnostics. A complete not-converged result updates the working geometry and
records the restore point; a structural or numerical failure commits nothing.
No PANE, re-paneling, analysis start or host transfer occurs.

Cancellable execution:

```cpp
xfoil::Result<xfoil::MixedInverseDesignResult> execute(
    std::size_t maxIterations, const xfoil::InverseExecutionControl& control);
```

The cancellable form preserves the existing synchronous method. Cancellation is
checked before the first iteration, between fully completed MIXED iterations
and immediately before the final workspace commit. A cancelled call returns the
structured `ErrorCategory::cancelled` / `analysis.cancelled` error and leaves
the complete workspace unchanged, including any existing result and one-step
restore point. Cancellation is not non-convergence: a complete non-converged
run still commits its result and records the restore point. Progress is
reported after each completed iteration with
`InverseDesignPhase::mixedInverseIteration`, the iteration index, the explicit
`maxIterations` limit and no residual (MIXED has no comparable residual).
`MixedInverseDiagnostics::iterations` reports the number of fully completed
iterations.

`restoreBeforeLastExecute` restores the working geometry to the state directly
before the last successful execute. The target distribution and segment are
retained (historical REST); the result and diagnostics are removed and the
restore point is consumed. A second restore without a new execute fails. A
later successful execute replaces the previous restore point. `canRestore`
reports whether a one-step restore is available.

Dirty and checkpoint:

```cpp
bool isDirty() const;
xfoil::Result<void> markClean();
xfoil::Result<void> resetToSource();
```

`isDirty` compares the complete dirty-relevant workspace state with the clean
checkpoint (working geometry, alpha, target distribution, segment, slope
matching, CPXX, result/diagnostics, restore availability and the
restore-relevant buffer). `markClean` records the current state as the
checkpoint without changing source, working geometry, target, result or
restore point. `resetToSource` rebuilds the panel contour, QDES state and
initial target from the unchanged source, paneling options and alpha, clears
the segment, result, diagnostics and restore point and establishes a clean
checkpoint. It is a source reset, not a checkpoint reset or undo.

All mutations operate on a complete candidate state and commit only on success;
on failure the source, working geometry, paneling options, alpha, panel
contour, current Q, target, segment, settings, result, diagnostics, restore
point, checkpoint and dirty state are unchanged. Normal input errors are
returned as values, not exceptions. Error codes use the stable `mixedInverse.*`
prefix (for example `mixedInverse.noGeometry`, `mixedInverse.invalidGeometry`,
`mixedInverse.invalidPaneling`, `mixedInverse.panelingFailed`,
`mixedInverse.notInitialized`, `mixedInverse.invalidTarget`,
`mixedInverse.invalidSegment`, `mixedInverse.targetNotMarked`,
`mixedInverse.stagnationInTarget`, `mixedInverse.nonFiniteParameter`,
`mixedInverse.capacityExceeded`, `mixedInverse.noRestorePoint`,
`mixedInverse.bufferTooSmall`, `mixedInverse.numericalFailure`,
`mixedInverse.operationFailed` and `mixedInverse.internal`).

The workspace performs no file, console or GUI I/O, depends on no Qt type and
uses no global mutable state. It exposes no Jacobian/matrix arrays, qdof/psio,
session state or file paths. Cancellation and progress are exposed only through
the cancellable execution overload; no widget, worker or host transfer is part
of this type. Unlike the Full Inverse workspace, this
workspace holds exactly one target distribution and has no circle-mapping
`Cn`/QSPCIR semantics; unlike a GUI editor, it exposes no cursor interaction.
No Analysis-Cp-to-Qspec conversion is part of this type.

## Configuration

`AnalysisConfig` is a plain value type. Invalid values are reported through
`ConfigValidationResult`; there is no automatic correction.

```cpp
xfoil::AnalysisConfig cfg;
cfg.reynoldsNumber = 100000.0;   // default
cfg.machNumber     = 0.0;        // default
cfg.viscous        = true;       // default
cfg.maximumIterations = 100;     // default
cfg.viscousAcceleration = 0.01;  // default
cfg.transition.nCritical = 9.0;  // default
cfg.transition.topTripX = 1.0;   // default
cfg.transition.bottomTripX = 1.0;// default
cfg.reynoldsDependency = xfoil::ReynoldsDependency::constant;
cfg.machDependency     = xfoil::MachDependency::constant;

auto ok = xfoil.configure(cfg);
if (!ok.success()) { /* ok.error, ok.message */ }
```

## Single point and polar

`analyzeAtAlpha` runs one operating point. `analyzePolar` runs a sequence
from `start` to `endExclusive` in `step` increments and returns one result
per point.

## In-memory session API

`xfoil::Session` is the stateful, in-memory interface.
It owns one isolated session state and accepts only memory objects. It
performs no file or console I/O and never terminates the host process.

```cpp
xfoil::Session session;

auto set = session.setGeometry(geom);
if (set.isErr()) { /* set.error() */ }

xfoil::PanelingOptions paneling;   // defaults: 240 nodes, canonical INIT
auto panel = session.generatePanel(paneling);
if (panel.isErr()) { /* panel.error() */ }

xfoil::AnalysisConfig config;      // the only analysis configuration source
auto configured = session.configure(config);
if (configured.isErr()) { /* configured.error() */ }

auto point = session.solveAlpha(xfoil::Degrees{4.0});
// or: auto point = session.solveCl(0.5);
```

Additional read-only projections:

```cpp
session.currentPanel();
session.currentSurfaceDistribution();
session.currentSkinFriction();
session.lastOperatingPoint();
session.activePolar();
```

`Session` is move-only and not thread-safe. Separate sessions have
isolated state. Compact scalar sequences remain available through
`Session::solveAlphaSequence`. A detailed owning alpha sequence is
available through `Session::solveDetailedAlphaSequence`.

## Operating-point drag results

`OperatingPointData` carries the scalar drag results of the current
successful point:

- `dragCoefficient`: total drag coefficient `CD` from the existing
  solver result.
- `dragCoefficientPressure`: optional pressure/form-drag coefficient
  `CDp` when the viscous VISCAL completion provides it.
- `dragCoefficientFriction`: optional friction-drag coefficient `CDF`
  from the canonical viscous state. It is copied from the solver value,
  never reconstructed as `CD - CDp`.
- `skinFriction`: optional owning `SkinFrictionDistribution` for the same
  valid viscous point.
- `pressureExport`: optional owning `PressureExportData` when the session has
  a complete panel/GAM state for the canonical CPDUMP input. It can also be
  present for an inviscid point; it is not tied to the viscous Cf fields.

The two optional drag fields and `skinFriction` are present together for
a successful viscous point with a valid final VISCAL state, including a
successful but unconverged point. They are absent for an inviscid point.
A cancelled or failed point returns an error instead of exposing stale
values from a previous point.

The Cf distribution uses boundary-layer stations and is separate from the
panel-node `SurfaceDistribution` Cp data. Cp and Cf are never mixed in one
vector type. Wake stations are excluded.

### Pressure export data

`PressureExportData` is the owning public projection of the canonical CPDUMP
input for a point:

```cpp
struct PressureExportData {
  double machNumber{0.0};
  double qinf{0.0};
  std::vector<double> x;
  std::vector<double> gam;
};
```

- `machNumber` is the existing CPDUMP flow value (Fortran `MINF`),
  dimensionless.
- `qinf` is the dimensionless freestream speed scale (Fortran `QINF`), not a
  dimensional dynamic pressure.
- `x` contains the panel-node normalized chord coordinates in panel order.
- `gam` contains the aligned panel GAM values; it has the same length as `x`.
- `pressureExport` is present when the successful operating point has a
  complete panel/GAM state with matching non-empty arrays. It can be present
  for an inviscid point and is not tied to `skinFriction` or CDF.
- The vectors own their data and remain valid after the session changes. The
  value contains no file path, stream, dialog or file-write operation. The
  application layer decides whether and where to encode or write it.
- This is the CPDUMP input value, not a public file API and not a Cf,
  BLDUMP3 or boundary-layer export. Those remain outside the public library
  surface.

`pressureExport` is not carried by compact `PolarPoint` or `SequenceResult`
rows. A detailed sequence exposes it only through the owning
`DetailedSequencePoint::operatingPoint` when that point has the complete
state.

`xfoil::analyze(request)` returns these owning values directly, so Cf is
available after the temporary one-shot session has been destroyed.
`Session::currentSkinFriction()` remains available for stateful callers
and uses the same projection as `OperatingPointData::skinFriction`.

Compact sequence and polar points remain scalar rows. They carry `CD`,
optional `CDp`, optional friction-only `CDF`, optional XFOIL `CDv`, the
canonical iteration count when available, and the convergence status.
`SequenceResult` and `PolarPoint` do not carry Cp or Cf distributions,
boundary-layer station arrays or wake data. The full Cp/Cf detail remains
in `OperatingPointData`, in the session projections
`currentSurfaceDistribution()` and `currentSkinFriction()`, and in the
detailed sequence result described below.

For a live `Session::solveAlphaSequence` point, `PolarPoint` fills these
scalars from the point's completed solver state:

- `dragCoefficientPressure`: direct CDp value; present for a successful
  inviscid or viscous point.
- `dragCoefficientFriction`: direct canonical friction `CDF` from the final
  VISCAL state; present only for a successful viscous point. It is never
  reconstructed as `CD - CDp` and is never integrated from Cf.
- `dragCoefficientViscous`: the existing XFOIL `CDv` total viscous drag
  column, not the friction-only `CDF`.
- `iterations`: the executed point iteration count; `0` for a successful
  inviscid point and absent for failed or cancelled points.

A successful but unconverged viscous point keeps its canonical scalar
values. Cancelled and failed points leave the optional scalars empty; no
value is carried over from a previous point. Stored-polar points exposed
through `activePolar()` carry the stored CDp/CDv columns but do not carry
CDF or an iteration count because the stored polar model has no canonical
fields for them.

`PolarPoint` is a scalar sequence row, not an owning surface-detail result.
Do not expect a `surface` or `skinFriction` member on it.

The legacy `AnalysisResult` compatibility type remains unchanged and does
not gain the optional detail fields. The legacy `analyzePolar` path returns
`AnalysisResult` values as before; callers that need the compact complete
point should use `Session::solveAlphaSequence`.

## Detailed alpha sequence

`Session::solveDetailedAlphaSequence` runs the same alpha sequence path as
`solveAlphaSequence` and additionally keeps the full owning detail of every
executed point:

```cpp
struct DetailedSequencePoint {
  PolarPoint polar;
  std::optional<OperatingPointData> operatingPoint;
};

struct DetailedSequenceResult {
  std::vector<DetailedSequencePoint> points;
  SequenceStopReason stopReason{SequenceStopReason::notRun};
  std::optional<std::size_t> stoppedAtIndex;
  std::vector<Diagnostic> diagnostics;
};

xfoil::Result<xfoil::DetailedSequenceResult> result =
    session.solveDetailedAlphaSequence(sequence, nullptr, progress);
```

The two overloads match the compact method:

```cpp
Result<DetailedSequenceResult> solveDetailedAlphaSequence(
    const AlphaSequence& sequence,
    const CancellationToken* cancellation = nullptr);
Result<DetailedSequenceResult> solveDetailedAlphaSequence(
    const AlphaSequence& sequence,
    const CancellationToken* cancellation,
    const ProgressCallback& progress);
```

`points` follows the requested sequence order. `stoppedAtIndex` is the
zero-based index of the point that ended the sequence. The stop reasons are
the same as for `SequenceResult`; there is no separate stop contract.

For every point that was actually executed, `polar` contains the same
compact scalar values, diagnostics and status as the compact result. The
optional `operatingPoint` owns the full Cp surface and, for a valid viscous
point, the Cf distribution and friction coefficient `CDF`. It is present
for a successful point, including a successful but unconverged point with a
consistent final state. It is absent for a point cancelled before a valid
result, for a failed point without a consistent result, and for a point
that was not executed. No detail value is carried over from a previous
point.

An inviscid detail point has `surface` but no `skinFriction` and no
`dragCoefficientFriction`. A viscous detail point with a valid final VISCAL
state has `surface`, `skinFriction` and `dragCoefficientFriction`. The Cf
data uses boundary-layer stations, excludes wake stations, preserves the
sign and is never interpolated onto Cp/panel nodes. Cp and Cf remain
separate owning vector sets. The operating point can also carry
`pressureExport` when its completed panel/GAM state is complete, as described
above.

The detailed result is deliberately more memory-intensive than the compact
result. It is intended for GUI distribution views and detailed host
evaluation. It has no lower point limit than the existing sequence limit
and no hidden compression, decimation or interpolation. All data remains
valid after the session is changed or destroyed. The compact
`SequenceResult` remains the normal choice for scalar polar work; the
library does not choose between the two forms automatically.

The detailed method performs no second solver run, no re-solve of a
selected point, no warm-start duplication and no text/CLI parsing. It
shares the canonical sequence loop, warm start, end-point handling,
cancellation and progress events with the compact method. The callback
receives the same sequence events.

## CL sequence

`xfoil::LiftSequence` is the public lift-coefficient sequence request:

```cpp
struct LiftSequence {
  double start{};
  double endExclusive{};
  double step{};
};
```

`start` and `endExclusive` are dimensionless lift coefficients. `step` must
be non-zero and its sign must agree with `start -> endExclusive`. The end is
exclusive, matching the public alpha sequence and `analyzePolar`; an interval
with fewer than one step still executes its start point. At most 100000 points
are run. The request is an owning value type and has no file, GUI or CLI
dependency.

```cpp
xfoil::LiftSequence lift;
lift.start = 0.4;
lift.endExclusive = 0.8;
lift.step = 0.2;

auto compact = session.solveClSequence(lift, nullptr, progress);
auto detailed = session.solveDetailedClSequence(lift, nullptr, progress);
```

The corresponding signatures are:

```cpp
Result<SequenceResult> solveClSequence(
    const LiftSequence& sequence,
    const CancellationToken* cancellation = nullptr);
Result<SequenceResult> solveClSequence(
    const LiftSequence& sequence,
    const CancellationToken* cancellation,
    const ProgressCallback& progress);
Result<DetailedSequenceResult> solveDetailedClSequence(
    const LiftSequence& sequence,
    const CancellationToken* cancellation = nullptr);
Result<DetailedSequenceResult> solveDetailedClSequence(
    const LiftSequence& sequence,
    const CancellationToken* cancellation,
    const ProgressCallback& progress);
```

Both forms use the same canonical specified-CL point path as `solveCl()` and
the established public Session sequence policy. The first point starts its
SPECCL at alpha 0.0; the alpha reached by a successful point is carried to the
next point within the run. This is the library sequence policy, not the
separate CLI CSEQ OPER policy. CLI CSEQ output, warm start, NSEQEX behavior and
rounding are unchanged.

The compact result contains scalar `PolarPoint` rows. The detailed result
additionally owns `OperatingPointData` for every executed point, including the
Cp surface and, for a valid viscous point, the Cf distribution and CDF. Both
forms share the same internal sequence run; the detailed form does not run a
second solver and does not call the CLI. The two forms emit the same progress
events.

Cancellation may occur before the first point, between points or at a safe
VISCAL iteration boundary. Partial owning results are returned with
`SequenceStopReason::cancelled`; a cancelled point carries no stale Cp, Cf,
CDF or iteration value. The session remains reusable after cancellation. A
progress callback failure stops the run with
`progress.callbackFailure`. Non-converged but executed points remain present
and continue the run, as in the public alpha sequence.

## In-memory polar data

`xfoil/PolarData.h` defines the owning scalar polar value and its layout
types. It contains no session, file, path, Qt, Cp or Cf data. The public
capacity constants are:

```cpp
maxPolarTextPoints          = 800
maxPolarTextElements        = 5
polarTextSideCount          = 2
polarTextElementColumnCount = 4
```

The column selectors are:

```cpp
enum class PolarColumn {
  alpha, liftCoefficient, dragCoefficient, momentCoefficient,
  dragCoefficientWave, dragCoefficientViscous,
  dragCoefficientPressure, machNumber, reynoldsNumber, hingeMoment,
  minimumPressureCoefficient, hingeDragCoefficient,
  momentCoefficientDerivative
};

enum class PolarSideColumn {
  nCritical, tripX, transitionX, transitionIndex
};

enum class PolarElementQuantity { cx, cy, cm, cdVisc };
```

`PolarMetadata` carries the stored polar header:

```cpp
struct PolarMetadata {
  std::string name;
  std::string code{"XFOIL"};
  double version{6.99};
  ReynoldsDependency reynoldsDependency{ReynoldsDependency::constant};
  MachDependency machDependency{MachDependency::constant};
  double referenceReynoldsNumber{0.0};
  double referenceMachNumber{0.0};
  std::array<double, polarTextSideCount> nCritical{};
  std::array<double, polarTextSideCount> tripX{};
  double pressureParameter{0.0};
  double etaParameter{0.0};
  std::size_t elementCount{1};
};
```

`PolarSideData` contains `nCritical`, `tripX`, `transitionX` and
`transitionIndex` for one side. `PolarElementData` contains `cx`, `cy`, `cm`
and `cdVisc` for one element. `PolarElementSelection` selects up to four
element quantities in order: `columns` has four optional slots, and `count`
is the number of leading slots in use. The count is 0 to 4, every used slot
must be present, and quantities may not repeat.

`PolarColumnLayout` combines `baseColumns`, `sideColumns` and
`elementSelection`. `PolarData` owns:

```cpp
struct PolarData {
  PolarMetadata metadata;
  std::vector<PolarPoint> points;
  std::vector<std::array<PolarSideData, polarTextSideCount>> sideData;
  std::vector<std::array<PolarElementData, maxPolarTextElements>>
      elementData;
  PolarColumnLayout layout;
};
```

`points` is the scalar row set. `sideData` is aligned with `points` when side
columns are selected; `elementData` is aligned with `points` when an element
selection is present. Element rows always have capacity for five elements;
`metadata.elementCount` records how many are in use and must be 1 to 5.
`PolarText` has no separate convergence column; decoded points are accepted
stored points and carry `ConvergenceStatus::converged`.

`xfoil/PolarText.h` provides pure in-memory conversion:

```cpp
enum class PolarTextCompatibility {
  canonical,
  xfoil6996BrokenSideOrder,
};

Result<PolarData> decodePolarText(
    std::string_view text,
    PolarTextCompatibility compatibility =
        PolarTextCompatibility::canonical);
Result<std::string> encodePolarText(const PolarData& polar);
```

`canonical` is the normal format. `xfoil6996BrokenSideOrder` is a targeted
read compatibility mode for the known XFOIL 6.996 side-order defect; it is
not a general tolerance or alternate file format.

Decoding validates the text and returns a structured `Result` error without a
partial value. Encoding validates the layout, the 800-point limit, element
count, side/element alignment and the presence of every selected optional
column value. It preserves the base/side column order and element selection
on roundtrip. Neither function accesses the filesystem, dialogs, environment
or process-global locale. Numeric parsing and formatting are
locale-independent: decimal points and Fortran D exponents are handled
explicitly and no process-global `LC_NUMERIC` mutation is performed.

## Skin-friction distribution

`xfoil/SkinFriction.h` provides owning upper/lower boundary-layer station
data for the current valid viscous point:

```cpp
#include "xfoil/SkinFriction.h"

auto cf = session.currentSkinFriction();
if (cf.isErr()) {
  // cf.error().code
} else {
  const xfoil::SkinFrictionDistribution& distribution = cf.value();
  // distribution.upper and distribution.lower are independent
  // SkinFrictionSide values with x, y, s and cf arrays.
}
```

`SkinFrictionSide` contains `side`, `x`, `y`, `s` and `cf`. All four
arrays on a side have the same length; upper and lower lengths may
differ. The station order runs from the leading-edge region toward the
trailing edge, with increasing `s`. `x` is not required to be monotonic.
Wake stations are excluded.

`cf` is dimensionless and uses the existing BLDUMP definition:

```text
cf = tau / (0.5 * qinf^2)
```

`tau` comes from the final existing VISCAL state and `qinf` from the
operating point. `qinf` is the dimensionless freestream speed scale
(Fortran `QINF`, normally unity), not the dynamic pressure; the reference
dynamic-pressure scale is `QUE = 0.5*qinf^2`. In dimensional variables
the definition is `cf = tau_w/(0.5*rho_inf*U_inf^2)`. The sign is
preserved; there is no absolute value, clamping, interpolation or
rounding. The Cf stations are boundary-layer stations, not the
Cp/panel-node discretization. The result owns all vectors and remains
valid after later session changes.

A successful but unconverged viscous point may return the last complete
VISCAL state. Check the operating point's convergence status separately.
An inviscid last point returns `skinFriction.notViscous`. A missing
analysis returns `skinFriction.noAnalyzedPoint`. A cancelled or
callback-failed point never exposes the previous point's Cf as the
current result; it returns `skinFriction.noValidViscousState`. Malformed
internal station data returns `skinFriction.inconsistentState`.
`currentSkinFriction()` is a const, non-mutating projection: it runs no
solver, initializes no boundary layer and performs no file or console
I/O. One-shot callers receive the same owning Cf distribution through
`OperatingPointData::skinFriction`. There is no Cf distribution in
`PolarPoint` or `SequenceResult`.

## One-shot analysis API

`xfoil::analyze(request)` is the stateless convenience layer. Every call creates a fresh call-local `xfoil::Session`, sets the
geometry, generates the panel, applies the configuration, runs exactly one
alpha or CL point, and returns an owning `Result<OperatingPointData>`.

```cpp
#include "xfoil/Analyze.h"
#include "xfoil/AnalysisRequest.h"

xfoil::AnalysisRequest request;
request.geometry = geom;            // owning AirfoilGeometry
request.paneling = {};              // PanelingOptions defaults
request.configuration = config;     // AnalysisConfig
request.target = xfoil::AlphaTarget{xfoil::Degrees{4.0}};
// or: request.target = xfoil::LiftTarget{0.5};

auto result = xfoil::analyze(request);
if (result.isErr()) {
  // result.error().category, result.error().code, result.error().message
} else {
  const xfoil::OperatingPointData& point = result.value();
  // point.liftCoefficient, point.dragCoefficient,
  // point.dragCoefficientPressure, point.dragCoefficientFriction,
  // point.surface, point.skinFriction, ...
}
```

The request contains exactly one target through
`std::variant<AlphaTarget, LiftTarget>`. It contains no filenames, paths,
streams, callbacks or session state. A default request has an empty
geometry and therefore fails at the geometry step.

Error order follows execution order: geometry, paneling, configuration,
target value, solver.

A non-converged but executed point is a successful value with
`ConvergenceStatus::unconverged`; diagnostics and available values are
preserved. A cancellation returns the same structured error as the
session API. `analyze` performs no file or console I/O, uses no global or
hidden session cache, and does not mutate the request.

## Result and error status

`AnalysisResult` is a copyable value type. `successful` is true when the
analysis ran to a domain conclusion (including a non-converged point);
`converged` is true only for `AnalysisStatus::converged`. Initialization,
configuration, cancellation, and compressibility failures set `successful`
to false.

```cpp
xfoil::AnalysisResult r = xfoil.analyzeAtAlpha(xfoil::Degrees{4.0});
if (r.successful && r.converged) {
  // r.liftCoefficient, r.dragCoefficient, r.momentCoefficient,
  // r.centerOfPressureX, r.iterations, r.rmsResidual, r.maximumResidual
}
// r.status is one of: notAnalyzed, converged, unconverged, cancelled,
// progressCallbackFailure, missingGeometry, missingConfiguration,
// invalidConfiguration, geometryTooLarge, geometryInitializationFailed,
// analysisInitializationFailed, invalidAnalysisSettings,
// compressibilityFailure, finalizationFailed
```

## Optional progress reporting

`xfoil/Progress.h` defines an optional, synchronous observer. It is
separate from cancellation and is not a global sink.

```cpp
#include "xfoil/Progress.h"
#include "xfoil/Session.h"

void onProgress(const xfoil::ProgressEvent& event) {
  // event.phase, event.completed, event.total, event.fraction,
  // event.sequenceIndex, event.iteration
}

xfoil::ProgressCallback progress = onProgress;

xfoil::Session session;
session.setGeometry(geometry, progress);
session.generatePanel(paneling, progress);
session.solveAlpha(xfoil::Degrees{4.0}, nullptr, progress);
```

`ProgressPhase` distinguishes geometry, paneling, initialization,
inviscid solve, viscous iteration and sequence phases. Geometry and
paneling report a coarse 0/1 and 1/1 pair. A successful inviscid solve
reports initialization and inviscid phase boundaries. Viscous iterations
are reported after each fully completed iteration with a zero-based
`iteration`, `completed == iteration + 1`, and the effective iteration
limit as `total`. Sequence points additionally carry a zero-based
`sequenceIndex`. `fraction` is present only when `total` is positive.
Nested phase fractions are local to their phase; there is no global
fraction promise.

The callback runs synchronously on the calling thread. The library starts
no worker thread. The number of callback invocations is not guaranteed.
`configure` has no progress event. A one-shot `analyze(request,
cancellation, progress)` passes the same callback through geometry,
paneling and the selected solver; it does not introduce a second event
source.

A callback may copy the event, update host state or request the separate
`CancellationToken`. Do not call the same session recursively from its
callback. If a callback throws, the exception is caught inside the
library, the operation stops at the last completed safe checkpoint and
returns `ErrorCategory::invalidArgument` with code
`progress.callbackFailure`. No transactional rollback is promised, but
the session remains reusable. Callback failure is not reported as
cancellation. Progress reporting performs no library file, console,
environment, working-directory or process operation.

## Cancellation

`CancellationToken` is instance-scoped and non-copyable. Pass it to an
analysis to request cancellation from another thread; a cancelled run returns
`AnalysisStatus::cancelled`.

```cpp
xfoil::CancellationToken token;
// token.requestCancellation();   // from another thread
xfoil::AnalysisResult r = xfoil.analyzeAtAlpha(xfoil::Degrees{4.0}, token);
```

The cancellation flag is observed before a point, between sequence points
and at safe boundaries between completed viscous iterations. A token set
during an in-flight viscous iteration takes effect after that iteration
finishes; no further iteration starts and the point is reported as
cancelled, not as a converged partial point.

## Sessions are independent

Each `XFoil` / `XFoilSession` instance owns its state. Two instances are
independent; running an analysis in one does not affect the other. There are
no global solver states.

## Threading contract

A single session instance is not thread-safe: do not call into the same
`XFoil` / `XFoilSession` from multiple threads concurrently. Use one session
per thread. The `CancellationToken` flag itself is atomic and may be observed
from another thread.

## Result lifetime

`AnalysisResult` is a value type and stays valid after further calls on the
same session. `lastResult()` returns the most recent result held by the
session.

## Optional GUI component

The `xfoil/gui/` headers declare the optional Qt Analysis component.
`XFoilAnalysisWidget` is the Analysis widget, and `AnalysisWorkflowSetup`
groups one geometry source, paneling options, an `AnalysisConfig` and one
request (`AlphaTarget`, `LiftTarget`, `AlphaSequence` or `LiftSequence`).
`AnalysisWorkflowViewOptions` contains view-only paneling options.
`selectedOperatingPoint()` returns an owning copy of the explicitly selected,
enabled result point, including its `SurfaceDistribution` when present. It is
the current SelectionModel point, not a fallback to the last computed point;
no selection or a disabled point returns `std::nullopt`. Existing
`selectedPressureExport()` and `currentOperatingPoint()` remain unchanged.

`xfoil::gui::XFoilGeometryDesignWidget` is the optional GDES widget:

```cpp
#include "xfoil/gui/XFoilGeometryDesignWidget.h"

xfoil::gui::XFoilGeometryDesignWidget design;
auto adopted = design.setGeometry(std::move(geometry));
if (adopted.isErr()) { /* adopted.error() */ }
auto renamed = design.setName("NACA 0012 modified");
```

It is an embeddable `QWidget` with one worker thread and one canonical
`GeometryDesignWorkspace` owned by that worker. It has no direct analysis
session and no file I/O; the host owns any Analysis transfer. Construction is
cheap; the worker thread is started by the widget and stopped by its
destructor. The public methods are thread-affine: call them on the widget's
owning thread. If a mutation or report is active, a synchronous public call
returns `gui.busy`; no second job is queued or run concurrently.
`isBusy()` exposes that state for host transfer decisions.

`setGeometry` takes and owns an `AirfoilGeometry` value through the worker's
workspace adoption path; a success leaves source and working geometry equal.
`hasGeometry()`, `geometry()`, `output()` and `isDirty()` are snapshot
queries. `isBusy()` reports an active mutation or report.
`markTransferredClean()` records the current complete dirty-relevant
workspace state as the clean checkpoint only after a host transfer has
succeeded; a rejected transfer leaves the checkpoint and dirty state
unchanged. The reset action remains available whenever the working geometry
differs from the source, even if the transfer checkpoint is clean.
`resetToSource()` is an atomic source reset without a dialog or operation
start; it reconstructs the private state from the unchanged source and
installs a new clean source checkpoint. `setName()`,
`incrementNameVersion()` and `decrementNameVersion()` change only the working
name. A name difference participates in the dirty state; no coordinate is
changed by a name operation.

The widget operations UI exposes `Transform`, `Shape`, `Flap`, `Refinement`
and `Reports` in separate, equally stretched and equal-height framed groups
in one horizontal row, analogous to the Analysis widget groups. The frames
expand with the host width instead of staying at a fixed maximum. The
operation surface uses the Analysis-style light-gray area (`#ececec`) with
light operation frames (`#fbfbfb`). There is no tab widget or local scroll
area in the upper operations area; all five frames are visible at the minimum
widget size. Flap has one operation and therefore shows
a read-only white field with a thin border instead of a one-entry drop-down.
Numeric fields use the host `QLocale` decimal separator and validators, as in
the Analysis widget. The working point count, state, reset and
source-view controls share the header row with the airfoil name. Each operation form is explicit and compact; no parameter default is
invented by the widget. One operation or report job can run at a time. While
it runs, operation/reset/name controls are disabled, the current geometry and
existing reports stay visible, and the active button reports `Applying…` or
`Calculating…`. There is no cancel, progress percentage or hidden background
delay. A successful mutation clears the manually calculated reports and
regenerates the automatic report curves; a failed mutation preserves the
previous geometry and reports. A successful report replaces only that report
and never changes geometry or the dirty state.

The lower result area has a tab view with the working/source geometry and
automatically generated `Corner Angles` and `Curvature` curves. The curves use
point index as the abscissa and update after every successful geometry
change, adoption or reset. All lower plots show no sample points by default;
Ctrl+right-click toggles the sample markers, matching the Analysis plots. The `Reports` group calculates the tabulated
`Center point` and `Bending properties` reports into the adjacent report
panel; that panel contains no editable fields. The center-point report
requires explicit `x/c` and `y/t` inputs. The current operation status is
reported through `statusMessageChanged()` and `statusMessage()` so the host
can show it in its own status bar; the widget has no internal footer label.

The TSET operation (`setThicknessCamberTargets`) first uses the workspace
reject policy. If the canonical check returns
`geometryDesign.confirmationRequired`, the widget asks the host user through
a modal Yes/No dialog. Yes starts one new explicit job with the accept policy;
No leaves geometry, reports and dirty state unchanged. No confirmation state
is stored after either answer.

The workspace header displays `Airfoil: <name>` above the operations and
uses the same rename dialog as the Analysis widget: double-click the title to
enter a trimmed name. Name, working point count, clean/modified state, reset
and the view-only source-airfoil checkbox share one row. The widget minimum
is 960 × 620, matching the Analysis widget. The
programmatic `incrementNameVersion()`/`decrementNameVersion()` methods remain
available for historical NAME-suffix workflows, but the widget no longer has
`Name +1`/`Name -1` buttons. Cancelling the rename dialog leaves name, reports
and dirty state unchanged. The report panel uses the Analysis results palette
(`#f4f4f4` borders/values and a white report surface); the source contour is a
thin gray dashed overlay and the working contour remains the dominant blue
solid contour. The view option affects only the plot and never the workspace
or dirty state. Hinge metadata from `GeometryDesignOutput` is rendered when
present. Pan, wheel zoom and right-click fit use the shared plot interaction
contract.

`xfoil::gui::XFoilCamberDesignWidget` is the optional embeddable Camber
Design shell:

```cpp
#include "xfoil/gui/XFoilCamberDesignWidget.h"

xfoil::gui::XFoilCamberDesignWidget camber;
auto adopted = camber.setGeometry(std::move(geometry));
if (adopted.isErr()) { /* adopted.error() */ }
```

It is an owning `QWidget` with one worker thread and one canonical
`CamberDesignWorkspace` owned by that worker. It has no analysis or GDES
session, MainWindow integration or file I/O. The worker starts with the
widget and is stopped by its destructor. Public synchronous calls are
thread-affine; a call while a job is active returns `gui.busy`, and
`isBusy()` exposes that state. `setGeometry()` adopts an owning geometry value
through the worker workspace; success leaves source and working geometry equal
and the workspace clean. `hasGeometry()`, `geometry()`, `output()` and
`isDirty()` are snapshot queries. `resetToSource()` follows the workspace
reset contract and keeps the view-only source option and splitter positions.
`setShowSourceAirfoil()` and `showSourceAirfoil()` control only the source
overlay; they never change the workspace, dirty state or source geometry.

The compact upper header shows the airfoil name, working point count,
`Clean`/`Modified`/`No airfoil` state, `Added camber` (`None`, `Camber`,
`Loading`), reset and the source overlay option. Four compact operation groups
expose the existing workspace API:

- Added Camber: `SETC`, the graphical absolute Added-Camber spline editor
  (`Edit Added Camber`), its numeric `Control points…` editor for `INPC`, and
  the read-only `Show Added Camber Values…` viewer;
- Added Loading: the graphical absolute Added-Loading editor (`Edit Loading`)
  for `INPP` with the explicit `Delta Cp = Cp lower - Cp upper` sign
  convention, its numeric `Control points…` editor, the read-only
  `Show Loading Values…` viewer, and `Create from Analysis Cp…`;
- Geometry: `TFAC`, `TSET` and `HIGH`;
- Apply Added Camber: `Scale Added Camber`, `Clear Added Camber` and
  `Apply to Working Geometry` for `SCAL`, `CLR` and `ADD`.

The graphical and numeric staging editors edit only an owning local point list.
Editing does not touch the workspace, plots or dirty state; `Cancel` discards
the local list and `Finish editing` starts exactly one worker job. Invalid
cells, missing Loading endpoints, duplicate endpoint rules, interior duplicate
limits and the 4808-point capacity disable the finish action. Added Loading is
an explicit manual `ΔCp` definition and does not require an Analysis run;
endpoint-only values are valid but produce zero added loading, so an interior
node is needed to see a distribution. Positive `ΔCp = Cp lower - Cp upper` is
positive loading. The added camber is reconstructed with the canonical
thin-airfoil Cauchy integral and integrated from the leading edge, so a loading
input concentrated near the leading edge mainly raises the camber downstream;
it is not a local camber edit. Numeric text uses `QLocale` parsing with a
C-locale fallback.
A failed workspace operation leaves the last successful snapshot visible and
keeps the draft available. `TSET` starts with the reject policy; a
`camberDesign.confirmationRequired` result opens a modal Yes/No confirmation,
and Yes retries exactly the same values with the accept policy. A symmetric
camber target is reported without opening a confirmation.

One worker job runs at a time. While busy, adoption, reset, draft apply and all
operation controls are disabled; no second job is queued, and there is no
cancel, progress percentage or hidden background delay. The current operation
status is reported through `statusMessageChanged()` and `statusMessage()` so
the host can show it in its own status bar; the widget has no internal footer
label. Successful operations refit the affected plot axes: staging operations
refit the Added Camber/Added Loading pair, and Geometry operations refit the
working geometry plus the Thickness/Camber report. The lower result area shows
Geometry on the left, Thickness/Camber at the upper right, and a
`stagingTabs` widget with `Added Camber` and `Added Loading` tabs at the lower
right. Only the active staging plot is visible and it receives the full former
staging height; each tab keeps its own pan/zoom/fit state. A tab change does
not fit, transfer axes, mutate the workspace or change dirty state. Geometry
reuses the GDES source/working plot convention. Thickness/Camber is derived
only from `CamberThicknessReport`; the plotted `Half thickness` is the GETCAM
half-thickness, not the TSET full maximum. The Added Camber/Loading plots
consume only `CamberStagingReport`; the Added Loading view shows the existing
`Delta CL`/`Delta CM` summary when present. The Geometry view header provides
the same view-only `Proportional` / `Maximum Y scale` selector as Geometry
Design. It changes only the plot axis scaling and never the workspace or dirty
state. All right-hand plots support Ctrl+right-click to toggle sample markers
without changing the axes or workspace; right-click without Ctrl still fits.

The public host workflow adds explicit coordination for the product workflow
pages `Analysis`, `Geometry Design`, `Camber Design` and `Inverse Design`. MainWindow owns the
non-owning page pointers and performs only explicit, owning transfers:
Analysis or Geometry Design to Camber Design, and Camber Design to Analysis
or Geometry Design. Transfers reject busy source/target workflows, confirm a
dirty destination, switch tabs only after success, and preserve the source
workflow except for the existing successful-transfer clean checkpoints.
Camber Design to Analysis uses the current Analysis paneling options,
preserves Comparison Polars, invalidates existing Analysis results only after
confirmation, and accepts at most 596 unpaneled points without truncation or
resampling. It never starts an analysis. Camber Design staging and reports
are not transferred; GDES hinge metadata is not transferred. No transfer
starts on a tab change.

`XFoilCamberDesignWidget::markTransferredClean()` updates only the
dirty-relevant clean checkpoint. A clean transfer checkpoint does not hide a
working-vs-source difference or staged camber/loading: the reset action stays
available in those cases. `hasStagedAddition()` is a read-only staging
query. The Added-Loading group exposes `Create from Analysis Cp…`, which
emits `createLoadingFromAnalysisRequested()`; the widget holds no Analysis
pointer. The host selects the owning Analysis point and geometry, warns for an
unconverged point, different geometry, and replacement of existing staging,
then calls the public `addedLoadingFromSurfaceDistribution()` conversion and
passes the owning draft to `openAddedLoadingDraft()`, which starts the
graphical Added-Loading draft directly. Opening the draft does not change the
workspace; Cancel preserves old staging; `Finish editing` uses the normal
`setAddedLoadingFromPoints()` worker path. No automatic geometry adoption,
loading apply, ADD, analysis start or file I/O is performed. The public host workflow adds no cursor operation, preview, undo/redo or
packaging.

The public staging view replaces the two permanently simultaneous staging plots with the
`stagingTabs` widget and adds the read-only `CamberValuesDialog` viewers for
Added Camber and Loading. Both viewers show canonical workspace values outside
a draft and reserve a draft mode that reports `Draft values — not yet applied`;
they have no editable cells, add/delete/sort actions, apply action or file I/O.
The Analysis operating-point chooser is now one internal shared component used
by both Inverse Design and the Camber `Create from Analysis Cp…` action; the
Camber workflow keeps its own last-selection memory and its existing
nonconvergence, geometry-mismatch and staging-replacement confirmations, and it
does not add a viscous-Cp warning. The old Added-Loading modal table editor is
replaced by the graphical Added-Loading editor; the numeric
`Control points…` dialog remains a local sub-editor of that draft. The worker
snapshot carries the owning `CamberEvaluationGrid`, and the public pure
`evaluateAddedCamberSplineDraft()` / `evaluateAddedLoadingSplineDraft()`
functions use the same canonical kernels and grid for later live previews.
The public staging view adds no automatic ADD or analysis start and no new file I/O.

The graphical absolute Added-Camber editor provides the interactive draft. `Edit Added Camber`
starts from explicit `(0,0)`/`(1,0)` points for `None`, the canonical Added
Camber definition for `addedCamber`, or the generated line for `addedLoading`
after a No/Yes confirmation that editing replaces the Loading definition only
when applied. A dense generated baseline (for example after `Use current
camberline`) opens in seedless mode: the distribution is shown without user
control points, and the user defines nodes on the curve. The editor shows a
dashed baseline, solid live curve, normal nodes and preserve-only slope-break
pairs. Ctrl+left-click inserts on the curve,
Alt+left-click removes a normal node, and left-drag moves nodes. Existing exact
inner duplicate x/c pairs keep their x fixed; only y is editable, and they
cannot be deleted individually. Normal distinct x nodes use
`camberSplineDraftMinimumSpacing`. Every change is evaluated through
`evaluateAddedCamberSplineDraft()` on the worker snapshot grid, so the live curve
matches Apply. `Control points…` edits the same absolute draft numerically;
`Finish editing` uses `setAddedCamberFromPoints()` and never calls ADD, and
`Cancel` discards the local draft. The read-only viewer shows the draft control
points with `Draft values — not yet applied` until the edit is finished.

The graphical absolute Added-Loading editor provides the corresponding draft.
`Edit Loading` starts from the current canonical Loading definition, a neutral
`(0,0)`/`(1,0)` distribution, or a neutral distribution after the explicit
Added-Camber-to-Loading confirmation. The x/c = 0 and x/c = 1 endpoints are
always present and x-fixed while their ΔCp values remain editable; inner nodes
use Ctrl+left-click, Alt+left-click and left-drag, and preserve-only inner
duplicate x/c pairs keep their x fixed and can only move vertically. Every
change is evaluated through `evaluateAddedLoadingSplineDraft()` on the worker
snapshot grid, producing the live Loading curve, the derived Added Camber line
and the canonical ΔCL/ΔCM summary. The numeric `Control points…` editor edits
the same absolute draft, the Added Camber tab shows the live derived curve
read-only, and `Show Loading Values…` / `Show Added Camber Values…` remain
strictly read-only. `Create from Analysis Cp…` starts this graphical draft
directly. A dense Analysis-Cp conversion keeps its dense Loading baseline for
comparison and opens in seedless mode: no user control points are invented, and
the user defines nodes on the displayed curve. The same seedless behavior is
used for a dense Current-Camberline baseline. `Use current camberline` returns
to the Added Camber tab after the worker finishes. `Finish editing` uses
`setAddedLoadingFromPoints()` and never calls ADD; `Cancel` discards only the
local draft. No automatic analysis start or file I/O is added.

The public host transfer adds explicit transfer between Analysis and Geometry Design. The
host takes an owning `output()` snapshot, rejects a transfer while Analysis is
busy, preserves comparison polars, repanels with the current Analysis options,
and only calls `markTransferredClean()` after the atomic Analysis replacement
succeeds. Analysis input is limited to 596 unpaneled points; a larger GDES
geometry returns `analysis.geometryCapacityExceeded` without changing either
workflow. Hinge metadata remains a GDES value and is not transferred. The
host preserves the exact GDES name. No transfer starts automatically.
The Geometry Design transfer contract does not include inverse execution,
preview/undo, cursor operations, file I/O or packaging. Construction, host
integration, widget tutorials and file/dialog adapters remain outside the
public library documentation. The library and session API above remains the
supported non-GUI embedding surface.

### `xfoil::gui::XFoilInverseDesignWidget`

`xfoil::gui::XFoilInverseDesignWidget` is the optional embeddable Inverse
Design shell for the public Full Inverse and Mixed Inverse workspaces:

```cpp
#include "xfoil/gui/XFoilInverseDesignWidget.h"

xfoil::gui::XFoilInverseDesignWidget inverse;
xfoil::gui::InverseDesignWorkflowSetup setup;
setup.geometry = std::move(geometry);
setup.paneling = options;
setup.mixedInverseAlphaDegrees = 4.0;
setup.cpConversionMachNumber = 0.3;  // explicit Cp conversion Mach
auto adopted = inverse.applySetup(std::move(setup));
if (adopted.isErr()) { /* adopted.error() */ }
```

`InverseDesignWorkflowSetup` is an owning host value with the source
`geometry`, `PanelingOptions`, the Mixed Inverse angle of attack in degrees,
an optional Full-inverse operating alpha, the initial Full target choice and
the explicit Cp conversion Mach number. The optional Full alpha is set only by
the Analysis transfer: it seeds the Full Inverse operating state so that
workspace's current/target Cp reflects the selected Analysis point instead of
the canonical default. The initial target defaults to
`InverseFullInitialTarget::currentQspec`, which uses the workspace's own
initialized source Qspec so an unchanged Cp reproduces the source. The
`transferredCp` choice validates the supplied Analysis Cp and uses it as the
target, leaving the current Qspec untouched; this is used only for the explicit
viscous-Cp option. Neither choice converts a viscous distribution. The Mach number is
supplied by the host, must be finite and inside the
`InverseCpConversionContext` domain; it is not inferred from an analysis
configuration and has no hidden default. `applySetup()` adopts the geometry,
paneling, Mixed alpha, optional Full operating alpha and Cp context atomically
in one Full Inverse `Workspace` and one Mixed Inverse `Workspace`; if either
adoption or the Mach validation fails, the previous setup, Mach context and all
workspace state remain unchanged.

The visible mode names are `Full cp-Distribution` and `Selected cp-Region`
(tooltips `Full cp-Distribution — MDES` and `Selected cp-Region — QDES`). The
internal `InverseDesignMode` values, `fullInverse`/`mixedInverse`, and the
public workspace names are unchanged. Full mode is the initial mode. A mode
switch only changes the visible page and never transfers a target, resets a
workspace, changes a dirty state, prompts or starts a job.
`currentMode()` and `setCurrentMode()` select the active page.
`hasGeometry()` reports a committed setup. `fullInverseDirty()`,
`mixedInverseDirty()` and `isDirty()` expose the active mode's dirty state.
`activeOutputGeometry()` returns the active Full result geometry when one
exists, otherwise the active source; for Mixed Inverse it returns the working
geometry. `resetActiveModeToSource()` resets only the active workspace to its
adopted source. `setShowSourceAirfoil()` and `showSourceAirfoil()` control only
the view-only source overlay and never change a workspace, dirty state or
target.

The widget owns one private `QThread` and one internal
`GuiInverseDesignWorker`; that worker alone owns the canonical workspaces and
publishes owning snapshots with the current/target Q, the Full/Mixed Cp
snapshots and the explicit Cp Mach number. The layout keeps Geometry
permanently on the left (40%) and puts a result-tab area on the right
(60%): `Cp Design` is the default tab and `Expert` is inactive by
default. No action switches the result tab automatically. `Cp Design` contains
a vertical splitter with `Current / Target Cp` above `Cp Difference` (about
67/33); `Expert` retains the existing `Current / Target Q` and
`Target Q - Current Q` plots, the Full input status, the effective operating
controls, the coefficient overview and the diagnostics. The compact name/points
header exposes `transferActionHost()`; the host moves its `Use in …`/`Edit in …`
frame there instead of placing those buttons beside the workflow tabs. Analysis,
Geometry Design and Camber Design expose the same host and draw the header in a
consistent frame. The expert ordinate is
labelled `Incompr. velocity ratio (Q)`; the difference ordinate is
`Δ velocity ratio (Q)`.

#### Cp Design and Expert

The primary Cp plot shows four curves with `x/c` on the x axis and `-Cp` on
the visible y axis: current upper/lower and target upper/lower. Upper and
lower use red for the upper side and blue for the lower side; current is solid and target is
dashed and slightly emphasized. With a transferred viscous target the current
Q curve is emphasized and the target is thinner in every state (the viscous
case uses the strongest contrast), matching the small top-right Cp legend. The
panel header is only an upper/lower colour key; it makes no line-style claim.
The product Cp values are not negated
internally: only the visible main-plot y axis displays `-Cp`. There is no
artificial upper/lower connection, no trailing-edge closure and no large
QCustomPlot legend; the panel header carries the compact style key.

For `Full cp-Distribution` the plot uses
`FullInverseDesignWorkspace::cpSnapshot(context)` with `current` and
`effectiveTarget`; while the input is `active` the effective target is the
design Cp, and while it is `supersededByCompiledState` the plot keeps showing
the effective compiled target and displays the quiet notice
`Compiled target differs from the last design input`. The old design-Q input
is not presented as the currently effective Cp target. For
`Selected cp-Region` the plot uses
`MixedInverseDesignWorkspace::cpSnapshot(context)` with `current` and
`target`, and the current QDES target segment is drawn as a subtle zone in
both the current/target Cp and Cp-difference plots. The zone uses the
canonical panel x/c values and cannot be edited from the plot.

The Cp difference plot keeps the mathematical sign
`Cp_target - Cp_current` (no negation for the `-Cp` convention) and shows
upper and lower separately. When the current/target snapshot grids match
exactly, the values are compared index-wise; otherwise the exact `x/c` union
is evaluated with the canonical Cp side splines. There is no extrapolation and
no new linear interpolation; incompatible or unavailable data shows
`Current and target Cp grids are incompatible` or `No Cp data` and draws no
dummy curve.

The Cp views share their x range; pan, wheel zoom, right-click fit and
Ctrl+right-click sample markers use the shared plot interaction contract.
Empty states are `No airfoil loaded`, `No Cp data`, `No inverse data` and
`No inverse result`. The Cp snapshots are refreshed after setup, reset, target
changes, FILT/SYMM/PERT, QSET/SMOO, execute, restore and every relevant state
commit; a snapshot failure keeps the last valid Cp snapshot visible and leaves
the workspace unchanged. The public Cp widget adds no Cp control-point editing, no
`setCpDesignTarget` or `setCpTargetRegion` call, no draft application, no
execute from a plot action, no host transfer and no file I/O.

#### Full Cp target editing

`Edit Cp Target` starts a local GUI draft from the currently effective Full
target Cp (`FullInverseCpSnapshot::effectiveTarget`) and the canonical
`FullInverseCpSnapshot::stagnation` anchor. The edit bar initially shows only
`Edit Cp Target`; while a draft is active it shows `Control points…`, `Apply`
and `Cancel` instead, and returns to `Edit Cp Target` after Apply or Cancel.
The draft is owned by the widget, not by the worker workspace; it does not
change dirty, result or diagnostics state until `Apply`, and it is discarded
by `Cancel` or a new setup.
Upper and lower are independent. Each side has fixed, non-movable and
non-deletable LE (`x/c = 0`, ΔCp = 0) and TE (`x/c = 1`, ΔCp = 0) anchors; the
canonical stagnation anchor is a fixed zero-ΔCp anchor on its documented side
unless it coincides with LE/TE within `inverseCpDraftMinimumSpacing`. Fixed
anchors are not counted as user nodes.

`Alpha / CL…` at the right of the Cp edit bar opens a focused operating-
specification dialog independent of Expert. It accepts Alpha in degrees or
Lift coefficient (dimensionless), one to five finite values, and applies the
selection immediately through
`FullInverseDesignWorkspace::setOperatingSpecification`; it does not alter the
Cp design distribution. The selection is a separate workspace setting, not
part of the Cp draft: it is available while a Cp draft is active, keeps the
draft and its user nodes, and is not reverted by `Cancel` of that draft. The
same setting remains available in the Expert target dialog.

In the primary `Current / Target Cp` plot:

- `Ctrl + left click` adds a user node with ΔCp = 0 on the nearest visible
  target-baseline side inside the existing pixel selection radius;
- `Alt + left click` removes the nearest user node; fixed anchors are never
  removed;
- a plain left drag on a user node moves it. The `x/c` is clamped to
  `[previous.x + inverseCpDraftMinimumSpacing, next.x - inverseCpDraftMinimumSpacing]`;
  vertical motion sets
  `Cp_new = -plotY` and
  `ΔCp_new = Cp_new - Cp_baseline(x_new)`;
- `Escape` during a drag restores exactly the pre-drag node position; after a
  completed node drag, `Escape` restores the last committed drag position.
  Fixed anchors and the current-Cp curve are never edited;
- outside a node drag, left drag pans, the wheel zooms, right click fits and
  Ctrl+right click toggles sample markers; Ctrl/Alt clicks do not start pan.

A node is inserted only when the minimum spacing remains to both neighbours;
an insufficient interval is rejected without merging, deleting or reordering
near points. The plot shows the current Cp, the dashed baseline target, the
prominent edited target and distinct fixed/user markers; the active drag node
is highlighted. `Cp_edited = Cp_baseline + ΔCp` is evaluated live through the
canonical additive-Cp draft path; user nodes are exact, LE/TE and the fixed
stagnation anchor keep ΔCp = 0, and the draft never clamps Cp. The
difference plot rescales its value axis to the current difference extrema on
node changes while preserving the x zoom/pan. While editing (or after a
successful apply) the difference plot shows
`Cp_edited - Cp_baseline` with the axis label
`ΔCp` or `ΔCp`, not
`Cp_target - Cp_current`. The widget has no separate in-frame status row;
routine progress is reported through the host status bar, while validation
warnings and errors are emitted via `errorOccurred` for a modal host popup.

`Control points…` opens the numeric Upper/Lower table alternative:
fixed LE/TE/stagnation rows are read-only, user rows are editable, Type is
`Fixed`, `User` or `Stagnation`, and the dialog offers Add row, Delete
selected, Sort rows, Apply to draft and Cancel. Numbers accept the system
locale with a C-locale fallback; the same minimum spacing, sorted-order and
finite-value contract applies, and the dialog returns the same local draft
(no second independent draft).

`Apply` converts the local draft to a full owning `InverseCpTarget`
and calls `FullInverseDesignWorkspace::setCpDesignTarget(target, context)` with
the explicit Cp conversion Mach through the existing worker. It does not
execute, transfer geometry, use the effective operating distribution
automatically or add a host/file path. On success the design input is
`active`, the result and diagnostics are invalidated (the geometry shows
`No inverse result` until a new execute), the workspace is dirty, the Cp
target becomes effective, and the baseline/applied comparison and read-only
nodes remain visible. A subsequent `Edit Cp Target` starts a new round with
the applied target as baseline, empty user nodes and ΔCp = 0. `Cancel`
before apply discards every node and live curve, restores the normal
`ΔCp` difference and leaves the workspace, dirty state and
result unchanged except for a separately applied `Alpha / CL` operating point.
Apply errors such as `inverseCp.stagnationMismatch`,
`inverseCp.cpOutOfRange` or `inverseCp.invalidMach` keep the draft editable and
the workspace unchanged. No Full Cp editing exists in the Selected
cp-Region mode; Analysis-Cp import, file I/O, automatic execute and host
transfers remain outside this widget contract.

#### Selected cp-Region editing

The `Selected cp-Region`/Mixed `Cp Design` page exposes `Select Cp Region`,
`Set Cp Region…`, `Control points…`, `Apply Cp Region`, `Cancel` and
`Reset target and release side`. Outside a draft only the
selection/setup/reset
actions are visible; while the local draft is active the edit/apply/cancel
actions replace them, with the reset action still available.

`Select Cp Region` activates a local two-click picker on the current Target Cp
curve. The first left click fixes the surface and the first x/c boundary; the
second left click must be on the same surface and establishes the other
boundary. Drags do not count as clicks, left pan is disabled during selection,
wheel zoom and right-click fit remain available, and `Escape` or a second
button click cancels the local selection. The requested boundaries are resolved
to existing panel points through `cpRegionMapping`; the actual resolved
boundaries and inclusive panel indices are shown. A click sequence on another
surface is rejected with a clear message. `Set Cp Region…` is the numeric
alternative with Upper/Lower, start/end x/c, locale plus C-locale fallback,
read-only resolved boundaries/indices, and the same side-lock check.

A selected-region draft owns only local data: the baseline target Cp, the
chosen side, the requested and resolved region, fixed zero-ΔCp boundary
anchors, user nodes, the evaluated ΔCp/edited target and the existing
cumulative segment. It touches no workspace until Apply. With no existing
segment the baseline is the current Cp; with an existing segment on the same
side it is the current workspace Target Cp, so earlier edits remain visible.
`Ctrl + left click` adds a node inside the resolved region, `Alt + left click`
removes a user node, a left drag moves it (x/c clamped between the neighbouring
controls), and `Escape` restores the drag start or the last completed drag.
Fixed region boundaries are not movable or deletable. All spacing uses
`inverseCpDraftMinimumSpacing`; points outside the region, crossing boundaries
or below the minimum are rejected without silent merging. `Control points…`
edits the same draft through a one-side numeric table with read-only fixed
boundaries and the same spacing/sorted-order contract.

The draft evaluates only through `applySelectedRegionCpDraft`, so the result is
`Cp_edited = Cp_baseline + ΔCp` inside the resolved region and exactly the
baseline outside. The ΔCp spline has zero value and zero first derivative at
both resolved boundaries (C1); fixed boundary anchors remain at zero. The main
Cp plot shows current Cp, the dashed baseline target, the solid edited target,
the existing segment zone and the new draft region as two distinguishable
zones, plus fixed/user markers. The difference plot shows
`ΔCp` live and rescales its value axis to the current
extremes while preserving x zoom/pan.

`Apply Cp Region` converts the local draft to a full owning `InverseCpTarget`
and calls the existing worker/Mixed workspace path. With no existing segment it
uses `setCpTargetRegion`; with an existing segment on the same side it uses
`extendCpTargetRegion`, producing the cumulative segment union and preserving
the old target outside the new region. It never executes, transfers geometry,
reads a file or changes the working geometry. On success the workspace target
and segment are updated, the result/diagnostics/restore checkpoint are
invalidated, the workspace becomes dirty, the applied comparison
`ΔCp` and read-only nodes remain visible, and no automatic
execute occurs. Apply errors leave the workspace, target and segment unchanged
and keep the draft editable. `Cancel` discards only the local draft/selection
and restores the normal `ΔCp` view; it starts no worker job.

After a successful apply, the segment's side remains locked for further
cumulative edits. A new round on the same side uses the applied workspace
target as its new baseline, clears user nodes and starts ΔCp at zero while the
existing union remains visible. A different surface is rejected with a message
to reset the target. `Reset target and release side` uses the explicit
`resetCpTargetToCurrentDistribution` operation: target becomes current,
segment and side lock are removed, result/restore are invalidated, the draft is
discarded and either surface can be edited again. A successful Mixed-Inverse
execute retains target and segment and therefore does not release the lock;
the user must reset explicitly. Expert remains available and after apply shows
the updated target Q/segment without automatic tab switching or execute.

#### Full Inverse operations

The widget owns one private `QThread` and one internal
`GuiInverseDesignWorker`; that worker alone owns the canonical Full Inverse
and Mixed Inverse workspaces. The GUI thread keeps only owning snapshots and
never owns a second mutable workspace. Both workspaces are initialized
atomically by `applySetup()`; a repeated setup keeps the selected mode and the
read-only view state. One queued job may run at a time. While it runs,
setup, reset and all mutating operation controls are rejected.

The Full Inverse page adds the public workspace operations:

- `Target Q`: modal editor for the normalized arc length `S/S(N)` and
  incompressible `Q` table, a single Alpha/Lift-coefficient specification and
  one to five operating values, plus `Reset target to current Q`;
- `Mapping`: symmetry, trailing-edge gap X/Y and trailing-edge angle with
  explicit apply actions, and slope matching;
- `Refinement`: a 0-based inclusive smoothing-segment dialog, clear segment,
  smooth target segment and the canonical target filter;
- `Execute`: `Execute Full Inverse`, `Perturb and Execute...` with a 0-based
  coefficient index and real/imaginary increments, and a read-only
  Coefficient overview report.

`Execute` and PERT use the public `InverseExecutionControl` cancellation token
and iteration callback. The compact status line shows `Full Inverse`,
the iteration index and, when present, the maximum coefficient increment; it
never shows a percentage. `Cancel` only requests the token. A cancelled or
failed job leaves the last valid snapshot visible and does not commit a
partial result. A complete not-converged run remains visible with a red
`Not converged` state and the iteration diagnostics. The Coefficient overview
is read-only and changes no workspace or dirty state.

#### Mixed Inverse operations

The Mixed Inverse page uses the same worker and busy contract. Its groups are:

- `Target Q`: modal editor for the fixed current QDES grid. `S/S(N)` is
  read-only, only `Q` is editable, and the dialog never adds, deletes, sorts
  or resamples rows. When a target segment is marked, the editor shows only
  that segment's rows and preserves the rest of the fixed grid on Apply.
  `Reset target to current Q` calls the canonical QSET path.
- `Target Segment`: interactive `Mark target segment` in the Q plot or a
  0-based inclusive index dialog. The first click is a local draft marker;
  the second click commits the sorted range to the worker. Escape, the button,
  a mode switch, setup/reset or a job start cancels the local marking.
- `Constraints`: `Slope matching` and `Endpoint curvature constraint`
  (historical QDES CPXX), applied atomically through the worker.
- `Execute`: explicit maximum iteration input, `Execute Mixed Inverse`,
  `Restore before last Execute` and `Cancel`.

Mixed execution uses the existing `InverseExecutionControl` cancellation
token and iteration callback. Progress is `Mixed Inverse - Iteration N of M`
without a residual or percentage. A complete not-converged run remains
visible with a red `Not converged` state and the actual iteration count. The
one-step restore is available only while the workspace reports a restore
checkpoint; after a successful restore the target and segment remain, the
result and diagnostics are cleared, and the button is disabled. Cancellation
or failure leaves the last valid snapshot visible and creates no new result
or restore checkpoint.

No host transfer, analysis start, file I/O, READ/DUMP export, MainWindow tab,
general undo/redo or packaging is part of the Mixed operation surface.

#### Host workflow integration

The application host exposes four productive tabs in this order: `Analysis`,
`Geometry Design`, `Camber Design`, `Inverse Design`. Analysis remains the
initial tab. `MainWindow` owns exactly one inverse widget and uses the
contextual transfer bar; no transfer starts on a tab change.

Incoming transfers use the Analysis geometry, the current Analysis
`PanelingOptions` and, for Analysis, the explicitly selected active operating
point alpha and `AnalysisConfig::machNumber`. The Analysis alpha and the
selected point's Cp seed the Full Inverse operating state: the transferred Cp
is validated against the workspace stagnation anchor, and the workspace's own
initialized source Qspec becomes the initial design target. Both Current and
Target therefore show the same Analysis-point Cp with a clean checkpoint and no
Execute, and an unchanged Cp reproduces the source geometry exactly (also for
CL ≤ 0). This reflects the uniqueness of a geometry's Cp at that operating
point rather than a second design guess. Geometry Design and Camber Design additionally use a modal host
setup dialog with separate Mixed alpha and Cp-conversion Mach fields, locale/C
parsing, an empty first use and no invented default. Successful dialog values
are remembered instance-locally only. The Analysis surface is never converted
to Qspec; Analysis results, hinge metadata, staging and reports are not
transferred. A dirty Inverse destination is confirmed as
`Full cp-Distribution`, `Selected cp-Region` or `both modes` before any setup;
busy sources and destinations are rejected atomically.

Analysis-to-Inverse requires an active selected operating point that owns a
`SurfaceDistribution`; without a selected point the transfer action is
unavailable, and a selected point without a surface fails with
`The selected Analysis operating point has no pressure distribution.` No
workspace mutation occurs on failure. Hosts call
`applySetupWithAnalysisCp(const InverseDesignWorkflowSetup&,
const SurfaceDistribution&)` for this path; `applySetup()` remains for Geometry
Design and Camber Design.

The Inverse Cp Design modes also expose `Create Cp from different operating
point…`. The host lists every enabled Analysis result that owns a
`SurfaceDistribution` through `XFoilAnalysisWidget::operatingPoints()`, labels
each by alpha and CL (plus unconverged/viscous hints) and preselects the last
point chosen from this picker (falling back to the current Analysis selection
when it is no longer present). Choosing a point re-adopts both Inverse
workspaces with that
point's alpha and seeds the Full initial target from the workspace's own
initialized source Qspec after validating the converted Cp, so an unchanged
target reproduces the source (Current == Target, clean checkpoint, no Execute).
This is the same `applySetupWithAnalysisCp()` path as the Analysis transfer.
Checks run in this order: busy/data availability, nonconvergence, viscous choice,
geometry mismatch, local Cp draft or dirty design work, then Mach/context. For a
viscous point the three choices are cancel, continue with the current inviscid
inverse Cp/Q (`Use Current Inviscid Cp`), or use the original viscous Cp as the
target (`Use Viscous Cp`); the latter sets
`InverseFullInitialTarget::transferredCp`. Cancel or a
failed check leaves both workspaces untouched; no operating point at all fails
before the picker. The local draft APIs
(`openFullCpDraftFromExternalTarget()`, `setSelectedCpEditingBasis()`,
`clearExternalCpDrafts()`) remain available for hosts that explicitly want a
non-destructive draft, but the application button uses the reseed path. For a
viscous transfer with `Use Viscous Cp`, the transferred Cp is also installed as
the Selected-region editing basis and shown there as the thin target curve
(legend draws solid `Current Q` and dashed `Viscous Cp` swatches); an existing
workspace target segment still takes precedence. The seed
canonicalizes the panel-based Cp to the workspace's own leading-edge stagnation
anchor with the pure `inverseCpTargetWithStagnationAnchor(const InverseCpTarget&,
const InverseCpStagnationAnchor&)` helper; all other Cp values are preserved.
Hosts that already own an `InverseCpTarget` and want the draft behavior call
`openAnalysisCpTarget(const SurfaceDistribution&, double)`.
Outgoing transfers use only a real execute result of the active Inverse mode
through `activeExecuteResult()`; source/working geometry is never a fallback.
`markActiveModeTransferredClean()` marks only the active mode after a
successful host adoption. A not-converged result requires an explicit host
warning before use. Inverse-to-Analysis checks the 596-point limit before
mutation, uses the current Analysis paneling options and preserves Comparison
Polars. Geometry Design and Camber Design receive only the owning result
geometry, with their existing dirty confirmations and no automatic operations.

No automatic transfer, automatic analysis start, Analysis-Cp-to-Qspec
conversion, MDES/QDES target transfer, file I/O, packaging or manual update is
part of this host integration.

## Minimal example

```cpp
#include <vector>
#include "xfoil/XFoil.h"
#include "xfoil/geometry/AirfoilGeometry.h"

int main() {
  std::vector<xfoil::Point2D> pts = {
    {1.0, 0.0}, {0.5, 0.06}, {0.0, 0.0}, {0.5, -0.06}, {1.0, 0.0}
  };

  xfoil::geometry::AirfoilGeometry geom;
  if (!geom.assign("symmetric", pts).success()) {
    return 1;
  }

  xfoil::XFoil xfoil;
  if (!xfoil.setGeometry(std::move(geom)).success()) {
    return 1;
  }

  xfoil::AnalysisConfig cfg;
  cfg.reynoldsNumber = 1.0e6;
  cfg.viscous = true;
  if (!xfoil.configure(cfg).success()) {
    return 1;
  }

  xfoil::AnalysisResult r = xfoil.analyzeAtAlpha(xfoil::Degrees{2.0});
  return (r.successful && r.converged) ? 0 : 1;
}
```

## Library artifacts and installation

The library build uses the same Makefile as the CLI. The application and
CLI objects are not part of the library archive.

```sh
make library                 # release static and shared library
make library-static          # static only
make library-shared          # shared/DLL only
make install DESTDIR=/tmp/stage PREFIX=/usr
```

Artifacts:

```text
Linux static          build/<mode>/lib/libxfoil_next.a
Linux shared          build/<mode>/lib/libxfoil_next.so
Windows static        build/<mode>/lib/libxfoil_next_static.a
Windows DLL           build/<mode>/lib/xfoil_next.dll
Windows import lib    build/<mode>/lib/libxfoil_next.dll.a
```

`make install` installs the complete `include/xfoil/**` tree (the public
and internal include roots), the selected static/shared library, the CLI,
`LICENSE`, `NOTICE`, and `lib/pkgconfig/xfoil-next.pc` below `DESTDIR`.
The installed include tree is physically complete because the public
headers reference session value types; the internal `xfoil/session`,
`xfoil/core` and `xfoil/io` headers are not additional public API.

A static consumer links the archive directly:

```sh
g++ -std=c++20 -I"$PREFIX/include" example.cpp \
    "$PREFIX/lib/libxfoil_next.a" -o example
```

A shared consumer links `-lxfoil_next`. On Windows, define
`XFOIL_NEXT_USE_SHARED` when compiling a DLL consumer; a static consumer
defines neither `XFOIL_NEXT_USE_SHARED` nor `XFOIL_NEXT_BUILD_SHARED`.

```sh
g++ -std=c++20 -DXFOIL_NEXT_USE_SHARED -I"$PREFIX/include" \
    example.cpp -L"$PREFIX/lib" -lxfoil_next -o example
```

The product version is 2.3.0. There is no CMake package and no stable C++
ABI promise in the current public API. Consumers must use a
compatible C++ standard library and compiler/ABI. The pkg-config file is
`xfoil-next.pc`; `make test-consumers` builds static and shared consumers
against a staged install only and prints one `LibraryConsumer PASS` per
consumer.

## Standalone consumer demo

`library-demo/` is a complete external consumer. It uses only installed
public headers and pkg-config metadata, reads a two-column profile file
in the application, and passes the coordinates to `xfoil::Session`
through `xfoil::geometry::AirfoilGeometry`. The analysis workflow is an
alpha sequence followed by a specified-CL point in the same session.

```sh
PKG_CONFIG_PATH=/usr/local/lib/pkgconfig make -C library-demo
xfoil-next-lib-demo \
  --airfoil library-demo/profiles/naca0012.dat \
  --re 1000000 \
  --alpha-start -2 \
  --alpha-end 8 \
  --alpha-step 1 \
  --cl 0.6
```

The required arguments are `--airfoil`, `--re`, `--alpha-start`,
`--alpha-end`, `--alpha-step`, and `--cl`. `--mach`, `--iterations`, and
`--panels` are optional and otherwise use `xfoil::AnalysisConfig{}` and
`xfoil::PanelingOptions{}` defaults. `--re 0` selects inviscid analysis;
positive `--re` selects viscous analysis. `--alpha-end` is exclusive.
The demo application owns profile file I/O; the library performs no file
or console I/O. `make test-library-demo` builds and runs the static and shared
demo against a staged install.

## No-I/O, isolation and concurrency contract

During library API calls the implementation performs no application file,
console, environment, working-directory or process operation. Construction,
analysis, projection, reset and destruction operate on memory and owned
values only. The loader and runtime initialization are outside this
contract; memory allocation is allowed. `xfoil::analyze` creates only a
call-local session and returns an owning result.

Different `Session` instances have isolated logical state. Resetting,
cancelling, failing or destroying one instance does not change another.
A single `Session` is move-only and is not thread-safe; do not call into
the same instance concurrently.

Independent sessions have passed diagnostic parallel execution and
ThreadSanitizer checks, but concurrent use of separate sessions is not part
of the supported public contract. Use one session per thread and synchronize
host access.

The Linux test targets `make test-library-isolation`,
`make test-library-progress`, `make test-library-noio` and
`make test-library-concurrency` exercise these contracts. The no-I/O proof is Linux-only; the Windows check uses
source/dependency, import-table, directory, cwd and stdout/stderr evidence
rather than libc interposition.
