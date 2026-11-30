<!--
********************************************************************************
This file is part of the LibreCAD project, a 2D CAD program

Copyright (C) 2026 LibreCAD.org
Copyright (C) 2026 Dongxu Li (github.com/dxli)

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301,
USA.
********************************************************************************
-->
# Editable Offset Curves Closeout Plan (#2961)

Updated 2026-11-30. [Issue #2961][issue] · [PR #3193][pr]

The candidate extends PR head `46137d924d20ce7fba9248c007e6b1ceb4fe6943`
with upstream `b7bd6b692804bb657b050c6a5652a231d3b566b6`, the full-ellipse
DWG correction and the quadratic fit-point DXF correction. The remaining work includes spline interoperability,
acceptance and disposition of unresolved observations. Use the [design and variant ledger][history]
for admitted geometry and refusal boundaries, and the [R01–R15 validation index][validation]
for ownership and existing checks.

## Remaining work

| Gate | Next action | Close when |
| --- | --- | --- |
| Spline interoperability | Preserve the quadratic fit-point source locus and its editable intent across DXF and DWG, with safe treatment of foreign or stale metadata. | Fresh versioned files preserve geometry and editability through independent readers and LibreCAD reopen. |
| Intermittent Trim results | Give the maintainer the original misses and the completed bounded comparisons. Replay the relevant case on recurrence or after a change to its path. | Each unresolved observation has a documented disposition. Any confirmed defect has a regression and affected-suite evidence. |
| Packaged-app walkthrough | Obtain an observable desktop or an operator and stage a package from the acceptance candidate. | The operator records the interactions, screenshots and reopened drawing outcomes below. |
| Independent CAD | Arrange an AutoCAD operator and a viewport comparison using the retained corpus. | Viewport results and AutoCAD open, audit, save/reopen and LibreCAD readback are recorded. |
| macOS release qualification | Arrange a signed and notarized package with the release owner and access to macOS 14.4. | The downloaded, installed package passes signature/staple checks and completes a real worker-backed edit and save/reopen on 14.4. |
| Maintainer acceptance | Ask for the D0 grip decision in parallel. Reconcile upstream, exact-head checks and the acceptance evidence before requesting final review. | The D0 decision, disposition of any blocking findings and final review are recorded. |

## Candidate changes

DXF quadratic fit-point splines now carry their exact control nets and a
versioned fit-intent marker. Import restores the fit representation only when
the marker and regenerated net match exactly. Mixed foreign records retain
their authoritative spline net and metadata, including mixed conic records.
Unsafe or oversized XDATA refuses publication. The direct DWG fit-only path
remains open as described below.

DWG full ellipses now encode the complete `0..2π` interval. Partial arcs,
extrusion and caller geometry remain unchanged. The Linux workflow exercises
the versioned regression.

The R2007–R2018 DWG writer now places dictionary names directly after the
packed numeric fields. Empty dictionaries and VXCONTROL retain their existing
framing. The Linux workflow runs the dictionary bit-boundary regression.

The Properties source chooser shares its missing and ambiguous placeholder
rules across immediate and sliced scans. Its regression exercises both
paths, the placeholder identity, selection enablement and unchanged geometry.

Hyperbola profile 19 and rational degree-6 spline profile 44 have explicit
Trim Two modes. Profile 44 checks both operands, retained SPLINE and LINE
fragments, undo/redo and two R2018 DWG reopens. The profile runner records
the active modes and the Windows x64 workflow runs each mode alongside its
one-sided control. Local receipts are in [historical evidence](#54-historical-candidate-evidence).
The focused Linux, Windows x64 and Windows ARM64 artifacts have been inspected at the candidate head.

## Candidate CI and remaining variant rows

At `46137d924`, the DWG/DXF workflow passed on Linux, Windows x64 and
Windows ARM64, including the focused profile and helper relocation jobs.
The profile artifacts contain the expected modes, nonzero assertions and
unchanged test binaries. Text foundations, Pixi and CodeQL also passed.
The continuous-build Windows ARM64 job passed. Its macOS packaging job was cancelled after the newer head superseded it. The upstream
merge and ellipse correction require new exact-head CI.
See the [candidate DWG/DXF workflow][candidate-ci] and
[continuous build][candidate-build].

Work outward from these three profiles using the [recorded profile requirements][required-profiles]
and the [variant ledger][history]. Match evidence by family, exact geometry
and transform, operation, version, platform and configuration. For an uncovered
row name the selector, runner and expected assertion or refusal. Run only the
missing or invalidated rows. If a pin is missing, add it to the existing case,
cover its endpoint and invalid IDs, and preserve the unpinned inventory and
Catch ordering. Compare partition coverage with the original generators and
nested format loops before excluding a case from a split run.

Credit each existing witness for its operation. The all-family Properties
case checks replacement, highlight transfer and reopen across seven ASCII
DXF and six DWG versions. The all-family worker-client case covers generation
and cache admission. The typed-source Trim file case checks plain fragments
across five lanes. The `high-origin-typed` and conic-cutter action tests cover
different fixtures than the degree-6 profile.

For affected version rows check R2007 membership explicitly and retain
schema-1 ellipse and schema-2 typed carrier compatibility, layer/pen and
supported foreign metadata, malformed-carrier behavior and refused writes.
Native ASCII DXF lanes are R14 and R2000/04/07/10/13/18. Native DWG covers
R2000/04/07/10/13/18, with R13/R14 as fixture-input lanes. R12 DXF is
geometry-only. Binary DXF R14/R2018 has fixture/import coverage. Application
DXF export is ASCII.

If a required Windows profile run exposes the separate parent-exit race,
reproduce it with a started child holding an inherited pipe after its parent
exits. Use the shared [case runner][case-runner] to verify bounded return,
retained output and child termination.

## Disposition of intermittent Trim results

The saved seed-3193 full run and the 12 bounded Release and ASan/UBSan
comparisons passed. The original failures remain unexplained. Keep their
artifacts with the new receipts and review the following observations
individually.

| Original observation | Replay and attribution on recurrence |
| --- | --- |
| Public mouse Trim/Trim Two retry, `Both=true`, missed at 2,009 ms with the second child sampled running. | Replay the exact two-case order in `/private/tmp/offset-3193-stage-retry-20261128/manifest.json`. Compare the action guard with the overall Trim worker and both client outcomes. |
| High-origin typed Trim Two row 0 at frame `1e12`, family 0, cutter first. The preview was empty without a worker warning. | Run `high-origin-typed --profile 0`. Trace the guard, delivered completion, final input/owner checks and overlay staging. |
| Typed ellipse Trim Two row 24, profile 12, cutter first. Overall result was `TimedOut` with last client outcome `Completed`. | Run `ellipse --profile 24`. Compare request submissions, actual child starts and delivered callbacks. If isolated runs pass and the shared failure recurs, replay the saved seed order and preserve the prefix. |
| Historical no-outcome preview and polyline Update failures. A separate ASan attempt reported a Qt/macOS child pre-exec crash. | Record the affected request, helper identity and child exit, reap or crash report. Preserve distinct launch, timeout and crash observations. |

Use `QT_QPA_PLATFORM=offscreen`, the recorded test-only wait
`LIBRECAD_TEST_OFFSET_WORKER_TIMEOUT_MS=30000` for comparable local runs
and `LC_OFFSET_TRIM_DIAGNOSTICS=1` for tracing. Include an untraced control
when comparing timings. Keep the production preview bound at two seconds.
The [action][trim-action] guard starts before snapshotting.
`LC_OffsetTrimWorker` measures preparation and the request sequence.
The [client][trim-client] measures startup, exchange, decode and delivery.
Two submitted requests and one delivered outcome locate a gap in delivery
for the second request. An observed process start establishes launch. If
both completions arrive, inspect final resealing and overlay publication.

Change the narrowest existing owner if a reproducible defect or invariant
violation warrants a fix. Keep exact first-result work accounting before
the reversed second request, stale-input rejection, cancellation and reaping,
atomic publication and the 16-entity cap. Use the deterministic
`[trim-worker-two-stage-diagnostics]` case in `librecad_offset_trim_tests`
and adjacent action and ownership cases. After a change to shared preparation
or publication, run the affected Release and ASan/UBSan suite and reconcile
the complete `librecad_tests '[lc-offsetcurve][trim-action]'` inventory in
declaration order and seed-3193 random order. Clear all profile pins and
the three hyperbola mode variables for the unpinned run. Retain case
identities, generator counts, options, assertions, exit status and raw logs.
Otherwise, submit the bounded evidence and original observations for
maintainer disposition.

## Packaged-app walkthrough

Use an isolated or approved settings profile and disposable native R2018
DXF/DWG drawings. Identify the candidate app and worker by hash and bundle
identifier, and record input hashes, actual window DPR and the OS. An older
ad-hoc package at `/private/tmp/LibreCAD-PR3193-visible.app` can check whether
desktop interaction is observable. Use the final candidate for acceptance.

1. Open offset Properties. Check first show and minimum dialog size for
   clipping and overlap. Tab through **Source type**, **Source curve** and
   **Select in drawing**. Cycle all nine families and **All supported types**
   while observing the accepted source and highlight. Compare a match and a
   missing or ambiguous source in small and large drawings. Exercise
   representative ellipse, generalized source and actual parabola replacements,
   plus a different native offset captured as a spline. Pick a different
   family from **All supported types** and check that the filter follows the
   accepted type and the highlight transfers. Verify drawing selection for
   a visible unlocked match. Check that wrong-family, self/clone, stale and
   cancelled inputs preserve geometry, source and undo state. Verify one-step
   undo/redo on an accepted replacement.
2. Capture live preview and commit in the same viewport for Offset create
   and repeat. Check compact options and context menus, held-grip away/back,
   Escape and a stale peer before publication. In **Update from Source**, change
   the family twice during the canvas pick and check the prompt and eligible
   hover targets. Check Escape and a successful pick of a visible locked
   source as read-only input. Exercise **Restore Original**, Trim and Trim Two,
   including notices, resulting geometry and atomic undo/redo.
3. Save and reopen disposable native DXF/DWG and R12 geometry-only copies.
   Include Restore Original followed by Undo, Redo, Save and Open. Record
   geometry, selection, editability and the undo result where applicable.
   Retain before/preview/commit views and a result per interaction. See the
   [interactive record][interactive] for setup and historical runs.

## Independent CAD and deployed macOS

1. Use disposable copies of the hash-identified all-family corpus and the
   degree-1 SPLINE, degree-3 SPLINE and LINE controls described in the
   [fixture README][fixtures]. The independent reader comparisons are recorded
   below. Retain a viewport comparison for both DXF and DWG including the LINE
   controls, with reader version, input hashes and screenshots. Regenerate
   affected files only if a candidate change invalidates their evidence.
2. In AutoCAD, record the version, open and AUDIT outcomes, then sample
   geometry and attributes, Save As and reopen. Capture saved hashes and the
   resulting metadata and native adoption when read back into LibreCAD.
   Keep FreeCAD's earlier DWG display and DXF exits as separate observations.
   If an independent reader exits again, retain its logs and use another reader
   for the affected comparison.
3. The release owner builds the candidate with [build-osx.sh][mac-build].
   Verify the downloaded artifact using [verify-osx-package.sh][mac-verify]
   with `--dmg "$dmg" --mode notarized --architectures arm64,x86_64 --report "$report"`.
   Run the [DMG runtime check][mac-runtime] as a launch control. Record the
   release source, DMG hash, app/helper architectures, Developer ID and
   notarization and staple results. On actual macOS 14.4, install the same
   DMG, launch the app, run a worker-backed source edit and save/reopen a
   native drawing. Retain the OS build and architecture and the observed
   helper launch path and hash from the installed package.

## Independent viewport findings

The retained all-family files were produced from `cf9c09092884ae16877f38e857979ef2e06b86fe`, before the dictionary fix. The R2000–R2018 DXF/DWG pairs and fresh Release LINE controls were rendered with ezdxf 1.4.5 after LibreDWG 0.14 conversion. Fixed-coordinate side-by-side views, overlays, commands, input/output SHA-256 values, entity counts and diagnostics are in `/private/tmp/offset-3193-visual-comparison/manifest.json` and `attribution.json`. The six LINE pairs rendered identically. Across all six all-family versions, the remaining entities rendered identically after excluding handles `6B` and `6D` in the original DXF and the LibreDWG-converted DWG. This is a visual comparison, not a substitute for the independent geometry checks or AutoCAD acceptance.

- **Full ellipse `6B`:** The original DXF stores parameters `0` and `2π`; LibreDWG reports the corresponding DWG ellipse as `0` and `0`, and its converted DXF renders no ellipse in ezdxf. ODA 27.1 with Audit removed the ellipse from all six DWG-to-DXF conversions. For R2018, the original DWG SHA-256 is `e4b836781a68557058043b8baf1b9d85e05220e3a57b3cb1e7083c389f67949f` and the ODA DXF is `6f700ca22e7b156612a116709425d05fa1839fd62a798d1574548433e7e736ae`. The DWG encoder now normalizes equal endpoints. The regression passed 408 assertions across all six DWG versions, covering full, shifted-full, tilted full and partial intervals and caller immutability. LibreDWG independently read all 24 ellipses (`/private/tmp/offset-3193-ellipse-fixtures/independent-readback.json`). A freshly generated all-family corpus has matching full-ellipse parameters and matching renders for all entities except `6D`; see `/private/tmp/offset-3193-visual-integration/manifest.json` and `isolate.json`. ODA Audit and final-candidate verification remain open.
- **Fit-point spline `6D`:** The source fixture is a quadratic `LC_SplinePoints` curve through five fit points. The application DXF stores degree 2 with fit points only; the application DWG stores the corresponding degree-2 control net. ezdxf constructs fit-only splines as cubic, and ODA's independent DXF-to-DWG conversion changes the retained fit-only entity to degree 3. The ODA and LibreDWG interpretations of the application DWG agree, but their locus differs from ezdxf's source-DXF interpretation by about `0.2` drawing units in the sampled comparison. The input DXF SHA-256 is `dc8908f98abe325b415ede46efbf76989473a36623cbd7253f04e1ff8ac1c12d`; the ODA-converted DWG is `266702f8d510cb26af96b9a3ad85477095eba3f1c60a56d2e0b81367fbbc1e72`. See `spline_analysis.json` in the visual evidence directory for 10,001-point nearest-sample estimates, hashes and limits. The candidate DXF now includes the exact quadratic control net, fit points and an owned marker; the full fast DXF suite passed 484,049 assertions across 911 cases with seven fixture-dependent skips, and the focused spline/conic selection passed 11,073 assertions across 35 cases. A macOS-authored mixed DXF fixture is registered in the Linux and Windows fast lanes. Fresh independent rendering still shows the DWG fit-only interpretation differs in all six versions; see `/private/tmp/offset-3193-visual-spline-candidate/manifest.json`. Preserve the intended quadratic locus and fit editing in DWG, then verify fresh versioned files, independent readers, source editability, attributes and reopen.

The pre-fix all-family R2010–R2018 conversions also report a root-dictionary string overflow, consistent with the subsequently corrected dictionary framing. R2007 reports an unnamed zero-page section; the independently ODA-authored R2007 LINE control produces the same warning. These diagnostics are retained in `trace-{2007,2010,2013,2018}.log` and `oda-2007-trace.log` in the visual evidence directory. Fresh all-family files after the dictionary and ellipse fixes no longer show the R2010–R2018 dictionary overflows. R2007 retains the same zero-page warning. Regenerate affected files after the spline fix and retain any remaining diagnostics separately.


### Remaining DWG fit-point work

DWG spline records store either a control net or fit points. A bounded XDATA-only
sidecar cannot cover the supported fit-point range without rejecting existing
large drawings, so do not ship that restriction as a complete solution.
Investigate an entity extension dictionary with a uniquely named XRECORD for
the original fit intent while keeping the explicit quadratic net authoritative.
On write, allocate and admit handles after entity owner-chain reservation,
merge any existing dictionary and queue owned objects with `writeObjects()`.
On read, resolve the complete graph after OBJECTS import and before document
publication. Promote to fit editing only when a unique, bounded known record
reconstructs the exact current net and knots. Preserve stale, unknown, duplicate
or foreign records and the original spline otherwise. XRECORD coordinates do
not automatically follow external transforms, so validate transformed files
and do not treat unverified metadata as current geometry.

First qualify a codec fixture containing an entity-owned dictionary, a
4,096-point XRECORD and a foreign entry in all six DWG versions. Check handles,
owner links, every point and independent-reader output. Then cover document
reopen, edits, undo/redo, foreign dictionaries, clone and block ownership,
stale external transformations, malformed data, sizes and atomic write refusal.
AutoCAD Save As and large-data acceptance remain external gates.

## Final review

- Ask maintainers to decide D0. The provisional policy uses eligible axis
  vertices and the arc midpoint for distance grips and the centre for snap.
  Include the packaged walkthrough observations with the decision.
- Compare the candidate with current upstream. For source or geometry changes,
  refresh the affected variant, worker and version rows. For UI or transaction
  changes, refresh affected cancellation, undo and visible checks. For codec
  changes, refresh affected version and independent-reader evidence. For
  protocol or packaging changes, verify affected CMake and qmake paths,
  relocation and the installed worker. Document which earlier receipts still
  apply by source and input scope.
- Verify the required GitHub jobs and artifacts at the final pushed head.
  Record passes, skips and cancellations individually. Summarize the
  candidate, evidence, accepted limits and dispositions in the PR, then
  request human review. Resolve any blocking findings and record approval.
  Maintainers own merge and release decisions.

## Retained evidence

### 5.4 Historical Candidate Evidence

- **Trim.** The 2026-11-29 macOS ASan/UBSan seed-3193 run completed
  **594,791 assertions / 104 cases**, with 3,351 duration entries matching
  the previous declaration run's labels and multiplicities. The detached
  child exit code was unrecorded. Leak detection was disabled. Retained
  files are `/private/tmp/offset-3193-stage-full-random-report.txt` and
  `/private/tmp/offset-3193-stage-full-random-output.log`. The earlier
  declaration-order pass was **594,788 / 104** on a different build. The
  earlier random failure completed 83 cases, failed row 24 and left 20 unrun.
  Their reports are `/private/tmp/offset-3193-merged-asan-decl-idle-report.txt`
  and `/private/tmp/offset-3193-merged-asan-rand-idle-report.txt`.
  The **12** traced and untraced comparisons in
  `/private/tmp/offset-3193-triage-20261129/manifest.json` all exited 0
  without matching sanitizer diagnostics. The retry was **593 / 2**,
  high-origin row 0 **92 / 1**, and ellipse row 24 **154 / 1** in each
  configuration. The manifest pins the test and helper hashes.
- **Local candidate changes.** The Properties picker regression reproduced
  two failures before the fix. The final offscreen source-dialog suite passed
  **21,944 / 55** with `--warn NoAssertions`. The eight setup-only sections
  now assert their setup. See `/private/tmp/offset-3193-picker-parity-before.log`
  and `/private/tmp/offset-3193-picker-fixed-group.txt`. Hyperbola row 19
  passed **343 / 1** in macOS Release in both modes and in ASan/UBSan with
  Trim Two. The local manifests are
  `/private/tmp/offset-3193-cov-original.json`,
  `/private/tmp/offset-3193-cov-both.json` and
  `/private/tmp/offset-3193-cov-both-asan.json`. Degree-6 profile 44 passed
  in both modes on macOS Release and ASan/UBSan with LibreDWG enabled.
  Each final Trim Two run passed **1,428 / 1** and each one-sided run passed
  **1,464 / 1**. The manifests are
  `/private/tmp/offset-3193-verified-{release,asan}-{one,both}.json`.
  The mode rejects profile 43.
- **Published CI.** All five workflows succeeded on `8e2b74571`, with 13
  successful jobs and seven skips. Windows x64 ran one-sided `hyperbola/19`, `high-degree-spline/44` and
  `periodic-spline/1079` with **184**, **416** and **54** assertions,
  respectively, using LibreCAD save/reopen. Optional LibreDWG on the
  comparable macOS control added reader assertions. Linux passed the
  deterministic Trim regression (**46 / 1**). Linux and both Windows
  architectures exercised helper relocation. The macOS 15 Intel job passed
  the ad-hoc universal DMG and mounted-app `--help` checks with target 14.4.
  [CI and profiles][ci-format] · [Profile manifests][ci-windows-artifact] ·
  [macOS packaging][ci-macos]
- **DWG dictionary framing.** The candidate format matrix initially failed
  20 LibreDWG checks because R2007–R2018 root dictionaries lost the
  `ACAD_GROUP` name. With the writer correction, LibreDWG 0.14 passed the
  complete matrix (**61,013 / 22**), including 27 R2007 sections. The writer
  dictionary/VX group passed **943 / 17**, and filter round trips passed
  **1,405 / 23**. The new native bit-boundary regression failed in each of
  the four affected versions with the prior writer and passed **174 / 1**
  with the fix. Raw reports, hashes and baseline are retained in
  `/private/tmp/offset-3193-dictionary-final.7cqsO7/`.
- **High-origin ordinary generation.** The worker-client RegionBoundary
  case covers the section 1669 bow-tie at `(1e9,-2e9)`, scale 1000 and
  rotation 0.63, reversed, with both signed distances. It checks ordinary
  closed SPLINE output and refusal of native admission. The focused Release
  case passed twice and the adjacent selector passed **45,750 / 5**. See
  `/private/tmp/offset-3193-bowtie-witness.ll__mn2p/`. The wire request uses
  NonZero fill. The same frame and signs passed the ordinary SPLINE
  round-trip through R14/R2000/R2018 DXF and R2000/R2018 DWG twice, with
  **648 / 1** in Release. See
  `/private/tmp/offset-3193-high-origin-file-witness/final.log`. These tests
  used source-equivalent existing Release libraries and helper.
- **Independent geometry.** ezdxf 1.4.5 and LibreDWG 0.14 compared all six
  retained all-family DXF/DWG version pairs from source `cf9c09092884`.
  Their 18 model-space entities per pair agree in applicable attributes and
  geometry. Twelve explicit SPLINEs per pair match control data and 129
  sampled points each, with maximum sampled distance `6.59e-15`. One
  fit-point source SPLINE was compared at its endpoints. Script, exact
  invocation, hashes and repeated results are in
  `/private/tmp/offset-3193-independent-cad.ERCncj/`. The same directory
  retains a repeated independent check of 24 ODA DWG and six ACadSharp binary
  DXF degree-1, degree-3 and LINE controls, with geometry, pen, layer and
  metadata comparisons. Independent readers also checked 74 freshly
  LibreCAD-written control files per Release and ASan build, with identical
  bytes across builds and 7,869 samples. The receipt is
  `/private/tmp/offset-3193-writer-independent-cad.H4zPvt/results.json`.
  Viewport and AutoCAD acceptance remain open.
- **External readers.** LibreDWG 0.14 was explicitly invoked for all six DWG
  versions in the merged-source picker run (**2,147 / 1**). See
  `/private/tmp/offset-3193-merged-external-manifest.json`. ODA 27.1 with
  Audit converted six DWGs to R2010 ASCII DXF and six ASCII DXFs back to
  their corresponding DWG versions. The LibreCAD codec comparisons passed
  **20,575 / 1** each way. FreeCAD 1.1.4 displayed R2018 DWG without a
  per-entity comparison and exited on the matching DXF attempts.
  [Previous evidence ledger][prior-roadmap]
- **Historical records.** The [previous evidence ledger][prior-roadmap] retains
  the original failed runs, bounded profile partitions, integration, worker
  and qmake runs and their source pins. The [pinned design and variant ledger][history]
  retains the mathematical and format contracts and test inventory.
  The [validation index][validation] and [interactive record][interactive]
  retain the scope of historical checkpoints and UI observations.

[issue]: https://github.com/LibreCAD/LibreCAD/issues/2961
[pr]: https://github.com/LibreCAD/LibreCAD/pull/3193
[history]: https://github.com/LibreCAD/LibreCAD/blob/6a5e702ec643173a715b6f39a4d33169b1b5b90e/docs/plan_offset_curve_2961.md
[prior-roadmap]: https://github.com/LibreCAD/LibreCAD/blob/8e2b745712060af0a891372d4ac1385c729106a6/docs/plan_offset_curve_2961.md
[required-profiles]: https://github.com/LibreCAD/LibreCAD/blob/8e2b745712060af0a891372d4ac1385c729106a6/docs/plan_offset_curve_2961.md#L238-L242
[validation]: offset_curve_2961_validation.md
[interactive]: offset_curve_interactive_smoke.md
[candidate-ci]: https://github.com/LibreCAD/LibreCAD/actions/runs/46364393328
[candidate-build]: https://github.com/LibreCAD/LibreCAD/actions/runs/46364393405
[ci-format]: https://github.com/LibreCAD/LibreCAD/actions/runs/46220859227
[ci-windows-artifact]: https://github.com/LibreCAD/LibreCAD/actions/runs/46220859227/artifacts/15298510166
[ci-macos]: https://github.com/LibreCAD/LibreCAD/actions/runs/46220859138/job/141215057793
[case-runner]: ../scripts/run_offset_trim_case_matrix.py
[trim-action]: ../librecad/src/actions/drawing/modify/lc_action_modify_trim.cpp
[trim-client]: ../librecad/src/lib/offset_worker/lc_offsetworkerclient.cpp
[fixtures]: ../librecad/src/lib/filters/tests/testdata/offsetcurve_independent/README.md
[mac-build]: ../scripts/build-osx.sh
[mac-verify]: ../scripts/verify-osx-package.sh
[mac-runtime]: ../scripts/test-osx-dmg-runtime.sh

## Preserved H6 Refusal Inventory

The developer validation runner reads the marked inventory below.

<!-- lc2961-h6-original-inventory-v1:begin -->
| IDs | Single condition(s), in suffix order | Expected boundary |
|---|---|---|
| H6-CLI-01 | Missing --run | CLI / RUN_MODE_REQUIRED |
| H6-CLI-02 | Unknown option | CLI / ARG_UNKNOWN_OPTION |
| H6-CLI-03 | Duplicate --run | CLI / ARG_DUPLICATE_OPTION |
| H6-CLI-04 | Missing option value | CLI / ARG_MISSING_VALUE |
| H6-CLI-05,06,07 | Zero, one, three receipt paths | CLI / RECEIPT_COUNT |
| H6-CLI-08 | Repeated path | CLI / RECEIPT_PATH_DUPLICATE |
| H6-CLI-09 | Distinct paths with duplicate IDs through real CLI | RECEIPT_JOIN / RECEIPT_ID_DUPLICATE |
| H6-CLI-10 | Reversed expected pair through real CLI | RECEIPT_JOIN / RECEIPT_ORDER_MISMATCH |
| H6-CLI-11 | Relative receipt path | CLI / ARG_RELATIVE_PATH |
| H6-ID-01 | Missing file | RECEIPT_IO / RECEIPT_NOT_FOUND |
| H6-ID-02a..02f | Stale revisions V506,V507,V508,V509,V510,V511 | IDENTITY / REVISION_MISMATCH |
| H6-ID-03a..03c | Synthetic stale candidate tuples V509,V510,V511 | IDENTITY / CANDIDATE_MISMATCH |
| H6-ID-04 | Stale manifest tuple | IDENTITY / MANIFEST_MISMATCH |
| H6-ID-05 | Other candidate field mismatch | IDENTITY / CANDIDATE_MISMATCH |
| H6-ID-06 | Other manifest field mismatch | IDENTITY / MANIFEST_MISMATCH |
| H6-ID-07 | Environment digest mismatch | IDENTITY / ENVIRONMENT_MISMATCH |
| H6-ID-08 | Runtime mismatch | IDENTITY / NODE_MISMATCH |
| H6-ID-09 | Runner source mismatch | IDENTITY / RUNNER_MISMATCH |
| H6-ID-10 | Canonical cwd mismatch | IDENTITY / CWD_MISMATCH |
| H6-ID-11 | Expected output-root mismatch | IDENTITY / RUN_ROOT_MISMATCH |
| H6-TREE-01a..01b | Invalid UTF-8; malformed JSON | RECEIPT_PARSE / REPORT_PARSE_FAILED |
| H6-TREE-02a..02h | Duplicate/reordered/missing/extra key; BOM; CR; double LF; other noncanonical bytes | RECEIPT_CANONICAL / REPORT_NONCANONICAL |
| H6-TREE-03a..03d | Non-PASS; nonzero exit; signal; spawn-error shape | RECEIPT_RESULT / CHILD_NOT_PASS |
| H6-TREE-04a..04c | Zero/multiple/noncanonical stdout line | RECEIPT_STREAM / STDOUT_SHAPE |
| H6-TREE-05a..05c | Persisted genuine report bytes/hash/size binding substitution, H5 owned readback throws | READBACK / MANIFEST_MISMATCH |
| H6-TREE-05d..05f | Stdout/stderr sidecar; basename/ID, H3 receipt binding | RECEIPT_BINDING / FILE_BINDING_MISMATCH |
| H6-TREE-06a..06b | Wrong mode; nonregular file | FILESYSTEM / FILE_METADATA_MISMATCH |
| H6-TREE-07a..07b | Missing/extra tree entry | FILESYSTEM / RECEIPT_TREE_MEMBERSHIP |
| H6-TREE-08a..08c | Symlink; hardlink; alias | FILESYSTEM / PATH_NOT_REGULAR_SINGLE_LINK |
| H6-TREE-09a..09c | Overlap; ancestor/descendant; protected-path overlap | PATH_POLICY / PATH_POLICY_VIOLATION |
| H6-RACE-01 | Parent changes before exclusive creation | ROOT_PREFLIGHT / PARENT_IDENTITY_CHANGED |
| H6-RACE-02a..02b | Report/sidecar changes between validations | REVALIDATION / RECEIPT_CHANGED |
| H6-RACE-03 | Readback differs | REVALIDATION / READBACK_MISMATCH |
| H6-RACE-04 | Output root appears after final check | ROOT_CAS / ROOT_ALREADY_EXISTS |
| H6-JOIN-01 | Same receipt tree/path through exported transaction | CLI / RECEIPT_PATH_DUPLICATE |
| H6-JOIN-02 | Duplicate ID through exported transaction | RECEIPT_JOIN / RECEIPT_ID_DUPLICATE |
| H6-JOIN-03 | Pair order mismatch through exported transaction | RECEIPT_JOIN / RECEIPT_ORDER_MISMATCH |
| H6-JOIN-04 | Self-consistent H3 output digest/bytes disagree with actual persisted prefix; H4 owned join throws | JOIN / OUTPUT_MISMATCH |
<!-- lc2961-h6-original-inventory-v1:end -->
