# Changelog

All notable changes to XFOIL.next are documented here. The format follows
a plain release log; this project does not advertise a strict
keep-a-changelog layout.

## 2.3.0 — 2026-12-16

- Added shared owning inverse-design data models for target distributions,
  operating snapshots, iteration progress, execution control, diagnostics and
  results.
- Added the public `xfoil::FullInverseDesignWorkspace` for Cp-based full
  inverse design, including design-input and compiled-state tracking,
  operating specifications, target-segment operations, execution and
  perturbation.
- Added the public `xfoil::MixedInverseDesignWorkspace` for selected-region
  inverse design, including target distributions, segment mapping, restore
  checkpoints and execution.
- Added synchronous cancellation and iteration progress to both inverse
  workspaces, with completed non-converged results reported as valid results.
- Added public Cp-to-Q and Q-to-Cp conversion, inverse Cp target models,
  stagnation-anchor handling and full-profile/selected-region Cp adapters.
- Added pure full-profile and selected-region Cp draft evaluation with smooth
  control-point editing contracts and minimum-spacing rules.
- Added the Cp-primary Inverse Design workflow with `Full cp-Distribution` and
  `Selected cp-Region` modes, current/target/difference Cp views, geometry and
  result views, and explicit execution controls.
- Added full-profile and selected-region Cp editing, including graphical and
  numeric control-point editing, explicit Apply/Cancel, and no automatic
  execute or geometry transfer.
- Added explicit Analysis-to-Inverse and Inverse-to-host workflow transfers,
  with owning result-only transfers and no automatic tab-change execution.
- Added interactive Added-Camber and Added-Loading spline editing, control-node
  editing, live Added Camber previews and ΔCL/ΔCM summaries.
- Added read-only Added Camber and Added Loading value viewers and the shared
  Analysis operating-point picker.
- Added the Windows-only Theme A visual refinement.
- Added the XFOIL.next 2.3.0 library manual and public API reference.

## 2.2.0 — 2026-12-04

- Added the owning `xfoil::CamberDesignWorkspace` for non-interactive Added
  Camber and Added Loading staging, with explicit source/working geometry and
  a clean checkpoint.
- Added Added Camber from the current camber line, editable Added-Camber and
  Added-Loading points, Scale/Clear/Apply operations and explicit Apply to the
  Working Geometry.
- Added the pure `xfoil::addedLoadingFromSurfaceDistribution()` conversion from
  an Analysis surface Cp distribution to an editable loading draft using the
  historical sign `ΔCp = Cp_lower - Cp_upper`.
- Added owning thickness/camber distributions, maxima and staging reports.
- Added `xfoil::gui::XFoilCamberDesignWidget` as the optional embeddable Camber
  Design GUI component.
- Added the Camber Design workflow to the standalone GUI, including Geometry,
  Half thickness/Camber, Added Camber and Added Loading views.
- Added the three production workflows `Analysis`, `Geometry Design` and
  `Camber Design` with explicit owning transfers between them.
- Kept Added Camber application and Analysis start explicit: no automatic ADD
  and no automatic Analysis start; transfers remain explicit user actions.
- Extended the public library manual and API reference for the 2.2.0 library
  additions.

## 2.1.0 — 2026-12-01

- Added the non-interactive `xfoil::GeometryDesignWorkspace` to the public
  library API, including owned source and working geometry, affine
  transformations, shape and refinement operations, flap-hinge metadata,
  name/version handling, owning XCEN/BEND/CANG/CLIS reports and explicit
  clean checkpoints.
- Added the Geometry Design workflow to the standalone Qt GUI, with
  source/working geometry views, transform, shape, flap, refinement and
  report groups, explicit Analysis/GDES host transfer, confirmation and busy
  protection, and a 596-point Analysis input limit.
- Preserved comparison polars across a successful Geometry Design to
  Analysis transfer while replacing the active geometry, paneling and
  current analysis results atomically.
- Added the complete 2.1.0 library manual sources and API coverage for the
  Geometry Design workspace and its 14 stable `geometryDesign.*` error codes.
- Updated the README and screenshots for the 2.1.0 Analysis and Geometry
  Design workflows.

## 2.0.0 — 2026-11-27

- Added the standalone Qt 6.12.0 **XFOIL.next GUI** and its Analysis workflow:
  airfoil import and NACA/NACS geometry, paneling, operating conditions,
  alpha/CL single points and sequences, Cp/Cf and scalar plots, comparison
  polars, operating-point selection and reports.
- Added asynchronous GUI analysis with phase progress, cancellation and
  owning results.
- Consolidated the GUI File menu under **Export Airfoil**, **Export Active
  Plot** and **Recent Airfoils**.
- Added GUI exports for Cp and polar data, airfoil data and DXF, and plot
  images as PNG, PDF and SVG.
- Airfoil data export defaults to `.dat`; the extension is appended when the
  selected name has no `.dat` extension (case-insensitive), and another
  existing extension is preserved.
- Airfoil plots export as PNG, PDF and SVG. PDF page size follows the plot
  area, and open trailing edges are drawn open instead of being closed by an
  artificial line. DXF export remains open.
- Added portable GUI packages: a Linux AppImage and a Windows ZIP with
  portable use and an optional per-user installer and uninstaller.
- The Linux CLI package is built natively on Ubuntu 24.04 with GCC 13.3.0.
  It requires the GLIBC 2.38 symbols used by that baseline and has no
  GLIBCXX runtime dependency; no older-glibc compatibility is promised.
  Windows packaging is unchanged.
- Adopted the canonical executable names `xfoil.next`/`xfoil.next.exe` for the
  GUI and `xfoil.next-cli`/`xfoil.next-cli.exe` for the CLI.
- Extended the in-memory library with owning polar data, CL-sequence results
  and the GUI analysis workflow setup values.
- The CLI remains a separate console program with its established command and
  batch workflows. The 2.0.0 GUI covers the Analysis workflow only.

## 1.2.1 — 2026-11-20

- Added reproducible portable x86_64 command-line packages for Linux and
  Windows.
- The Linux executable statically links the GCC C++ runtime and requires
  glibc 2.35 or newer.
- The Windows executable statically links the MinGW/GCC runtime and runs
  without MSYS2 or additional runtime DLLs.
- Added deterministic package generation, SHA-256 checksums, binary
  dependency audits and third-party runtime notices.
- No aerodynamic, numerical, command-line, library API or file-format
  behavior changed.

No library SDK binary assets are included.

## 1.2.0

The 1.2.0 release makes the validated XFOIL.next core available as an
installable C++20 in-memory library while preserving the complete native CLI.

- Added the public C++20 library API with the stateful `xfoil::Session`,
  the one-shot `xfoil::analyze()`, owning result values and structured
  diagnostics. The compatibility facades remain available.
- Added optional synchronous progress reporting and a separate
  `CancellationToken`. Callback failure and cancellation are distinct, and
  the host process remains in control.
- Added public Cp and Cf results, the owning `SkinFrictionDistribution`, and
  complete operating-point drag results with canonical `CDF` and owning Cf
  data that remain valid after a one-shot call returns.
- Completed live alpha-sequence `PolarPoint` rows with `CD`, `CDp`, `CDF`,
  XFOIL `CDv`, the executed iteration count and status. Stored polar points
  remain compact and expose the stored CDp/CDv columns without a canonical
  CDF or iteration count.
- Added installable static and shared libraries, public headers, direct
  build-tree linking, local-prefix and staged installation, optional
  pkg-config metadata and static/shared consumer checks on Linux and Windows.
- Added the standalone `library-demo` external consumer and the finished
  XFOIL.next Library User Manual, version 1.2.0.
- Added the public `CITATION.cff` metadata with the Zenodo concept DOI.
- Verified the memory-only contract with isolated sessions, the armed
  static/shared no-I/O proof, library dependency and symbol checks, and the
  concurrency diagnostic. Concurrent use of one session is not supported.
- Preserved full CLI command, batch, file-format and numerical parity with
  the validated product.
- Validated the cumulative Linux and Windows matrix with 2266/2266 tests in
  the full Debug and Release suites.

Limits remain explicit: no stable cross-compiler C++ ABI, no C ABI, no CMake
package, no language bindings, no guaranteed parallel execution, and no
graphical plot backend.

## 1.1.0

Cumulative XFOIL 6.996 integration, based on the validated 1.0.0 product.

- XFOIL 6.996 capacity and workspace limits, geometry primitives and the
  NACA/NACS 399-point contract.
- GDES and geometry commands, updated paneling defaults, and the validated
  geometry normalization behaviour.
- Polar text metadata, dump/element metadata and the BLDUMP2/BLDUMP3 plus
  BLOU file contracts.
- State invalidation and sequence behaviour, text/input capacity alignment,
  and the SMOO target correction.
- DXF R12 export and the hidden top-level `DXF` command.
- Installable static/shared C++ library artifacts, staged install,
  pkg-config metadata, public export annotations, and external consumer
  smoke tests.
- A verified memory-only library contract: isolated sessions, an armed
  static/shared no-I/O proof, library dependency/symbol checks, and a
  diagnostic concurrency/TSan test. Concurrent use of one session is not
  supported, and parallel use of separate sessions is not part of the
  supported public contract.
- Cumulative Linux and Windows validation of the integrated 6.996 scope.

Explicit non-goals remain SVG (`NIMP-02`), NTS/LPPORT/NSPL (`NIMP-01`) and
the deferred headless plot backend (`G-PLOT-HEADLESS`).

## 1.0.0

First public release.

- Complete port of the canonical non-graphical XFOIL 6.99 functionality to
  C++20. The interactive command set, session layer, and numerical core are
  validated directly against the original Fortran sources and the reference
  Fortran binary.
- Modern, session-based public C++ API: `xfoil::XFoil` and
  `xfoil::XFoilSession`, with value-typed configuration, results, geometry,
  and an instance-scoped cancellation token.
- Native interactive XFOIL command-line interface with the canonical menus,
  prompts, file handling, and `xfoil.def` settings semantics.
- Native non-interactive batch mode (`--batch`) that reuses the same command
  interpreter, session layer, and numerical core, with a documented job
  format, CLI options, exit codes, prefix policy, and machine-readable
  `results.dat`.
- Fortran validation infrastructure: SHA-pinned reference sources, 236
  canonical reference cases with verification and determinism checks, and 16
  Fortran harness families.
- The graphical plot and cursor backend is deliberately not included. Plot
  and cursor commands are recognised and report that plotting is not
  available in this build.
