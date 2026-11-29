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
# Editable Offset Curves: Closeout Plan (#2961)

Updated: 2026-11-28. Scope: **LibreCAD** and [PR #3193](https://github.com/LibreCAD/LibreCAD/pull/3193).

## Baseline and Completeness

The detailed audit was pinned to PR head `6a5e702ec643173a715b6f39a4d33169b1b5b90e`.
Merge `de72cb7313b69acf65fed3c79c8451536e6ed756` integrates upstream
`master` `7fb90e338687619dcde4de33b8d8f5aae96d0eea`. The latest recorded
candidate before this roadmap edit is `2cdeb91eb025197f7f9b16e423f5da0ef3f0b629`;
the latest product-affecting change predates the test-only timeout regression
`caeb3034e`. Documentation and test-only changes do not by themselves
invalidate product receipts, but use the exact build and test identities below.
Merged
head `3685cc55ec7b4d2863310208239014f2273d3753` completed CI with **19
successful checks, 7 skipped, 3 superseded duplicate cancellations and 0
failures**. Exact-head CI must be checked after the last push; skipped and
cancelled jobs are not passes. The PR remains draft and requires review.
Receipts apply only to their stated source, cases and environment.

| Area | Status and remaining work |
| --- | --- |
| S0, A/B/C, E: reconciliation, geometry, checker, entity and transforms | Implemented. Keep the existing kernel, proofs, ownership and work accounting; reopen only for a concrete failure. |
| W0-W2, G, U: isolated worker, staged import, preview/create/repeat, grips and Properties | Implemented in both build paths. Relocated-helper CI is not signed deployment or visible GUI evidence. X-H1-H7 is the separate developer runner, not the shipped worker. |
| U4/O: source replacement, highlight, Update from Source and Restore Original | Implemented. Full offscreen Properties suite: 54,599 assertions / 112 cases in source-equivalent CMake Release and ASan/UBSan, leak detection off. Visible packaged-app acceptance is pending. |
| F/T: DXF/DWG, clipboard, Trim and Trim Two | Implemented. Scoped file, independent-reader and Trim receipts exist. The broad Release Trim inventory passed at its source pin; exhaustive sanitizer runs for individual profile families do not close the full sanitizer/order lane. |
| R: integrated acceptance and delivery | **Open.** Implemented modules are not a claim that every input or acceptance gate is complete. Close the gates below or fix the specific defect they expose. Do not restart implemented phases. |

### Invariants

- One Properties selector, populated from `LC_OffsetSourceGeometry::SupportedKinds`:
  line, arc, circle, ellipse, spline, spline-points/Bezier, **distinct parabola**,
  bounded hyperbola and polyline. Each filter and **All supported types** browse
  candidates without changing the committed source/cache or its highlight.
  The edited offset cannot select itself, including via its dialog clone.
  A different native offset may be captured as a spline.
- Worker-validated replacement adopts the real typed source and moves the
  highlight to the exact selected entity. No persistent live source link.
  Cancel, no-op, invalid/stale input and failed or late work preserve geometry,
  metadata, selection and undo. Retain one-step undo/redo, atomic Trim Two,
  bounded computation and explicit ordinary fallback or refusal.
- Schema-1 ellipse compatibility and schema-2 typed SPLINE carriers retain
  registered APPID/EED and supported foreign metadata. ASCII DXF read/write:
  R14 and R2000/04/07/10/13/18; native DWG read/write: R2000/04/07/10/13/18;
  R13/R14 DWG fixture input only; R12 DXF geometry-only; binary DXF R14/R2018
  at codec level only. Keep degree 1/3, both conversion directions for common
  versions, second save/reopen, clipboard, malformed-carrier and refused-write
  coverage. Do not infer R2007 membership from an enum range.
- Qualify the recorded admitted variants through independent geometry checks,
  worker/cache, edits, Trim where eligible and applicable file lanes. Picker
  presence does not qualify arbitrary knots, conic domains or polyline topology.
  Record unqualified boundaries and explicit atomic refusals; no silent loss.
- Out of scope: live links, Extend/Fillet, LibreCAD_3, Vulkan/Metal or other new
  rendering, generic text/image work and unrelated codec/build refactors. The
  [pinned plan][history] retains the detailed geometry/transaction requirements.

## Execution Order

Work the ready local slice first; schedule independent external gates in
parallel. A row is complete only on its stated evidence, not merely because its
implementation exists. See the slice queue below for the next concrete action.

| Step | Readiness | Acceptance |
| --- | --- | --- |
| **1. Complete the automated matrix** | **Investigation required**: merged-source macOS Release integration is 20/20 and worker CTest is 38/38; the idle declaration-order sanitizer rerun passed, but the seeded-random run failed on a timed-out ellipse preview. Missing nonlocal rows need their corresponding runner. | Match receipts by source, case/profile, platform and configuration. Investigate the new failure and earlier intermittent Trim failures before rerunning the affected shared-process lane. Run missing portable family/variant rows and refresh integration evidence when affected code changes. |
| **2. Run the packaged-app walkthrough** | **Blocked** on observable desktop control or a human operator. The fixed copy launched and sampled in the normal event loop, but desktop control could not attach. | Use the candidate artifact, disposable fixtures and an isolated or approved profile. Complete the walkthrough below; an older build, app launch or offscreen test does not close it. Do not re-sign a working artifact just to retry access. |
| **3. Validate independent CAD** | **Partial**: bounded ODA and LibreDWG evidence and one FreeCAD DWG viewport observation exist; the matching DXF attempt ended in reader crashes, and AutoCAD acceptance remains open. | Compare the generated corpus, including degree 1/3 carriers and LINE controls. Verify geometry, layer/pen and metadata across the applicable round trips. Retain repeatable independent viewport evidence and record AutoCAD open/audit, sampled geometry and save/reopen; check retained offset metadata and native adoption back in LibreCAD. Do not expect AutoCAD to edit LibreCAD's native offset definition. |
| **4. Qualify deployed macOS** | **Blocked** on an authorized release owner, Developer ID/notarization and macOS 14.4 access. | CI uses an ad-hoc universal DMG on `macos-15-intel` with deployment target 14.4; that is not runtime on 14.4. Reuse `scripts/build-osx.sh` and `scripts/test-osx-{package,dmg-runtime}.sh`; retain artifact hash, architecture, signature/notarization/staple verification and actual OS. Check app/worker launch, a worker-backed edit and save/reopen on 14.4. Retain Linux/Windows relocation evidence separately. |
| **5. Review and close out** | **Depends on 1-4 and maintainer review**. D0 grip-policy approval is not recorded. | Resolve the provisional distance grips (eligible axis vertices and arc midpoint; centre snap). Recheck the final diff against current master, rerun affected integration checks, wait for exact-head CI and update the PR with evidence and limits. Leave release, review and merge decisions under maintainer control. |

### Implementation-Ready Slice Queue

Execute each ready slice once, in order within a dependency chain. Preserve
failed artifacts and do not restart a completed matrix just because a later
documentation-only commit changed the head. Each slice ends with its result,
source/build identity and next action recorded here; commit focused changes,
then update the plan and push to the PR in batches that let CI finish.

| Slice | State / dependency | Smallest next action and done evidence |
| --- | --- | --- |
| A. Merged random-order sanitizer | **Failed** at ellipse profile 12, cutter first (row 24); 20 of 104 cases were not reached. Three isolated samples of the row passed. | Preserve the report and logs below. Investigate with B, then run the full `[lc-offsetcurve][trim-action]` selector with seed 3193 after any justified fix; reconcile all 104 discovered identities, generator counts, binary hashes and sanitizer logs. A passing rerun does not erase either failure or enable leak claims. |
| B. Intermittent worker failures | **In progress**: the retry timeout was reproduced with the second worker still observed running at the overall deadline; later shortened runs passed, but high-origin and ellipse failures remain separately unresolved. | Preserve the reports and deterministic cancellation regression below. Assess whether the two sequential worker exchanges can be shortened without weakening limits, isolation, accounting or atomic publication; compare Release and sanitizer behavior on supported configurations. The eight- and 13-case diagnostic reruns below omitted 71 earlier cases and cannot close the full lane. For a demonstrated product defect, add a failing regression, fix the responsible existing owner, and rerun focused plus affected matrix rows. Do not infer the ultimate cause from a passing retry, treat sanitizer timing as Release performance, or raise production deadlines. |
| C. Coverage reconciliation | **In progress**: representative rows and shared test coverage are reconciled below; A and nonlocal evidence remain. | Compare the documented admitted variants and applicable file/Trim rows against existing source-pinned receipts by identity and configuration. List exact uncovered tuples, their test selector and runner; execute only missing or invalidated rows, including a nonzero-assertion check. Preserve explicit refusal boundaries. If no rows are missing, record the reconciliation rather than inventing new product work. |
| D. Candidate GUI | **External dependency:** observable desktop control or operator, fixed candidate artifact and disposable fixtures. | Run the walkthrough below, especially changing source across all nine families including parabola, source highlight, cancel/stale/self-selection and undo/redo. Retain paired screenshots and artifact/profile identities. Log each unavailable interaction as open, not a pass. |
| E. Independent CAD and deployment | **External dependencies:** independent CAD/AutoCAD operator, release signing authority and macOS 14.4. | Run Steps 3-4 independently against identified artifacts. Record audit, visual geometry and save/reopen, then signature/notarization and real 14.4 worker-backed edit. ODA conversion, ad-hoc packaging and current-host execution do not substitute for those checks. |
| F. Final review | **Depends on A-E**, resolved offset P1/P2 findings, D0 maintainer decision and exact-head CI. | Recheck upstream/base and final diff; rerun only gates affected by intervening changes, update the PR with receipts and outstanding scope, and request maintainer review. Record skipped/cancelled jobs separately. Leave merge and release to maintainers. |

### Next Handoff: Smallest Executable Work

Use these steps as a decision tree, not a mandate to add speculative code.
Keep the current source pin and the original failing reports available throughout.

1. **Establish a comparable baseline (ready locally).** Record the current
   product/test/worker hashes, Qt and OS versions, sanitizer options, available
   memory and load. Use the original `3193` seed and the 104-case identity
   inventory; first verify the test binary and sibling worker correspond to the
   recorded source and that discovery yields the same ordered identities.
   The merged failure was row 24 of the ellipse profile, with the cutter picked
   first. Do not substitute the earlier source-equivalent passing random run.
2. **Triage one failure at a time (ready locally).** Reproduce the retry,
   high-origin and ellipse cases with the existing bounded diagnostics and
   unchanged two-second product deadline. Compare Release and sanitizer runs
   under recorded, reasonably comparable load; capture each child start/finish,
   status, enclosing deadline and assertion. If existing samples cannot locate
   an observed failure, add the smallest test-only probe and its own test. A
   measured sanitizer deadline miss is not, on its own, proof of a Release bug.
3. **Fix only demonstrated behavior (conditional).** For a reproducible product
   defect, add a regression at its existing owner, implement the narrowest fix,
   and run its focused test and affected worker, action and ownership tests in
   Release and sanitizer configurations. Preserve work accounting, process
   isolation, cancellation, stale-result rejection and atomic publication.
   Any protocol batching requires its own protocol, bounds, failure and
   cross-version tests; do not assume it is a safe timing-only change.
4. **Close the shared-process lane (after triage/fix).** Run the full
   `[lc-offsetcurve][trim-action]` inventory in declaration and random order
   with seed 3193, without pinning profile rows. Record discovered and completed
   identities, nonzero assertions, binary hashes, options and complete logs.
   Reconcile failures and not-reached rows individually. A later pass records
   a new observation, not an explanation for a previous intermittent failure.
5. **Finish coverage reconciliation (independent of 1-4).** For each admitted
   variant in the pinned ledger, make a concise list keyed by family, variant,
   operation, format, platform and configuration. Link the matching source-pin
   receipt or name the exact existing selector, profile and runner needed;
   explicitly mark unsupported variants and refusals. Run only missing or
   invalidated tuples, checking discovery and nonzero assertions. The current
   representative family table is not this complete tuple inventory.
6. **Prepare external handoffs now; execute when available.** Give the GUI/CAD
   operator the candidate hash, disposable input hashes, walkthrough and expected
   observations; ask the release owner for an identified signed/notarized build
   and real 14.4 machine. Record each action, artifact and outcome separately.
   An unavailable operator or device blocks that gate, not the local work.
7. **Deliver each slice.** Review the focused diff, run its named checks and
   `git diff --check`, commit it, update this roadmap with the actual receipt,
   and push to PR #3193. Batch documentation-only receipts where practical;
   after the final push, check exact-head CI, update the PR and leave incomplete
   gates and the D0 decision explicit. Do not call a plan or PR complete solely
   because its implementation queue is empty.

**Receipt impact:** geometry or source model changes require affected variant,
worker and file rows; transaction/preview changes require action, cancellation,
undo and visible walkthrough rows; codec changes require affected version and
independent-reader rows; worker protocol or packaging changes require both
builds, relocation and deployed-worker checks. A test-only change requires its
own checks and any changed test inventory, but does not automatically expire
unchanged product evidence. Documentation-only changes require roadmap checks
and exact-head CI; none of these rules replaces review of the actual diff.

**Readiness rules:** a missing external operator is a blocked acceptance gate,
not a reason to rewrite product code. If a product defect is demonstrated,
the smallest safe fix below is a new test-and-commit slice; return to the queue
afterward. Changes to geometry, transaction, picker, codecs, worker protocol or
packaging invalidate their dependent receipts; determine impact by diff and
rerun those checks. Never attribute a result from an earlier source or platform
to the final candidate without recording why it is equivalent.

For slice B, distinguish `LC_OffsetTrimWorker`'s overall deadline (including
detach, preparation and scheduling) from the nested `LC_OffsetWorkerClient`
outcome and its process start/finish. The same `TimedOut` status can originate
at several checks in `lc_offsetworkerclient.cpp`; an absent client outcome is
not proof that a child was launched. First reproduce with existing diagnostics;
if those cannot locate the phase, add bounded test-only timing/status probes
and a regression for their attribution. Capture host load, Qt/macOS versions,
sanitizer configuration and child crash evidence separately for each failure.
Remove or confine probes to test builds, and compare against a Release control.

### Family Reconciliation

The `Native source picker filters and replaces every supported source family`
case derives its nine rows from `SupportedKinds`, validates replacement and
highlight transfer, then reopens each representative in seven ASCII DXF and
six DWG lanes. The merged-source offscreen Properties receipt includes this
case; its CMake test target has `DWGSUPPORT` enabled. The separate
`Worker client joins typed source generation for every modeled source family`
case covers generation and cache admission, and `I trimmed every typed source
family to plain fragments` exercises all nine kinds through five file lanes.
These tests exercise different fixtures and are not a Cartesian proof over all
variants, file versions, platforms or Trim modes. In particular, the picker's
`checkLibreDwgSourceKinds` returns without a diagnostic if `dwgread` is absent:
require a separately recorded external-reader execution, not just a green
picker result, before counting that independent check.

| Family | Representative picker fixture | Boundary still requiring explicit qualification or refusal |
| --- | --- | --- |
| Line | Finite horizontal segment | Sub-ULP and extreme-coordinate conditioning. |
| Arc | Bounded counterclockwise circular arc | Sweep, side and near-collapse combinations outside the recorded grid. |
| Circle | Closed positive-radius circle | Radius/translation and collapse boundaries outside tested ranges. |
| Ellipse | Whole planar ellipse | Additional axis ratios, partial arcs and cusp neighborhoods. |
| Spline | Open quadratic with unit weights | Other rational weights, knots, degrees, periodic seams and tangents. |
| Spline-points | Open five-fit-point curve | Other repeated/stationary points, tangent constraints and self-crossings. |
| Parabola | Three-control quadratic parabola | Other four-point reconstructions, tangents, transformations and domains. |
| Bounded hyperbola | Finite interval on one branch | Other branches, eccentricities, interval directions and curvature limits. |
| Polyline | Open two-segment line chain | Other bulges, concavities, topologies and output-cap boundaries. |

The [pinned family ledger][history] contains the tested variant coordinates,
oracles and explicit refusals; check it before adding any row. Differences from
that source to merge `de72cb7313b69acf65fed3c79c8451536e6ed756` include shared
angle/preview/Properties code and Trim tests, but not the offset source, kernel,
worker-client or file-filter implementation directories. The merged worker
and Properties reruns cover the affected integrated paths; use the exact diff
and input/environment identity when deciding whether any earlier per-variant
receipt remains applicable. Nonlocal variants, independent CAD and visible
acceptance remain open, not implicitly passed by this reconciliation.

Three concrete Windows x64 Release action/file rows without a matching
source-pinned receipt in the current reconciliation are listed below. They are
examples of missing evidence, not failures or an exhaustive uncovered list.
Earlier bounded Windows CI did not include these action/file tests. CI commit
`b337e1e95` adds the focused target and these profiles on Windows x64; its
exact-head outcome and artifacts are pending and must be checked before closing
any row. The runner retains manifests and logs, including nonzero-assertion
checks and binary identities. Windows process-tree timeout cleanup is not yet
qualified; report timeouts separately. An earlier green CI status is not
evidence for the new lane, and these three rows do not exhaust the matrix.

| Variant and applicable lane | Profile runner family / profile |
| --- | --- |
| Left-branch, reverse-parameter hyperbola at `(1e12,-2e12)`, source update and Trim Two, R2018 DWG reopen | `hyperbola` / `19`, with `LC_OFFSET_HYPERBOLA_HIGH_ORIGIN=1` and very-high-origin unset; both recorded ratios and signed distances are exercised. |
| Rational degree-6 spline, interior multiplicity 5, source update and Trim Two, R2018 DWG reopen | `high-degree-spline` / `44`; the profile also exercises its recorded transforms, signed distances and interior knots. |
| Wrapped periodic degree-6 spline, weight profile 2, knot profile 3, reflected/rotated frame, distance `+0.02`, Trim and R2018 DWG reopen | `periodic-spline` / `1079`. |

For example, after setting the applicable environment and selecting a new log
directory, run `python scripts/run_offset_trim_profile_matrix.py <binary>
<family> --profile <id> --log-dir <logs> --summary-json <manifest>`. Do not
reuse the hyperbola environment for the other rows. Record a refusal or a
missing runner as such; do not count an unexecuted profile as a pass.

### Automated Runbook

1. Pin a clean isolated checkout of the actual PR head; leave other worktrees and
   untracked fixtures alone. Record toolchain/build flags and discover case names
   with `ctest --test-dir "$build" -N` and Catch `--list-tests`. Reuse a matching
   build. Configure `BUILD_TESTS=ON` and
   `LIBRECAD_REGISTER_OFFSET_WORKER_TESTS=ON`; verify DWG-enabled targets.
   Use separate Release and ASan/UBSan trees, at most eight build jobs, and
   serialize runners that share an executable or fixture directory.
2. Build the affected targets, then run
   `ctest --test-dir "$build" --output-on-failure -R '^offset_worker_'`.
   Reuse [CI's recipes](../.github/workflows/dwg-dxf-verify.yml) for the fault,
   worker/client and relocated-helper lanes. On platforms with missing geometry
   evidence, start with the existing worker-kernel selectors `[ellipse][cusp]`
   and `[mixed-bulge][region-boundary][topology]`, then the related client cases
   identified in pinned §§2005-2009. For local GUI logic run
   `librecad_tests '[gui][dialog][offsetcurve]'` and
   `librecad_offset_creation_action_tests '[creation-worker]'` offscreen.
   The pinned §5 lists the broader required CMake selectors, filter and standalone
   targets and Qt6 qmake instructions. Verify discovery before counting passes.
3. Run `scripts/run_offset_trim_case_matrix.py` and
   `scripts/run_offset_trim_profile_matrix.py` with the current test binary,
   `--log-dir` and `--summary-json`. First run
   `PYTHONDONTWRITEBYTECODE=1 python3 -m unittest discover -s scripts -p test_run_offset_trim_profile_matrix.py -v`.
   The profile manifest hashes the test binary, checks it stayed unchanged and
   records bounds and hyperbola mode; also retain the worker identity and
   sanitizer options separately. Derive the profile ranges from
   the profile runner. Exclude an exact case from the case runner only when its
   full profile range is accounted for; compare the union by identity, not by
   count. Reuse applicable exhaustive parabola-tangent/periodic-spline receipts
   only after checking changes since their pins. Run affected selectors together
   in declaration and seeded random order to detect shared-process leaks that
   isolated cases miss. Record test-only deadlines and sanitizer options; do
   not raise production limits or waive unexplained failures.
4. Generate one fixture set for Steps 2 and 3: run the exact test
   `Native source picker filters and replaces every supported source family`
   with `LIBRECAD_DWG_FIXTURE_DIR` pointing at a new retained directory. Use the
   R2018 DXF/DWG for visible copies and the six emitted DWGs for ODA Audit to a
   separate R2010 ASCII DXF directory. Run `[oda][all-family]` in
   `librecad_offset_hostilefile_tests` with `LIBRECAD_ALL_FAMILY_ODA_DWG_DIR`
   and `LIBRECAD_ALL_FAMILY_ODA_DXF_DIR`. Check nonempty output per input,
   no error files, geometry and typed data, true color, reserved flags, owned
   tail and foreign XDATA. The prior comparison passed 20,575 assertions on
   six pairs; it is not visual or AutoCAD acceptance. Use the pinned §5.2
   corpus for version/degree/control rows not covered by this fixture.

#### Remaining Trim Matrix

1. The periodic-spline profile manifest is reconciled below. Its isolated
   profiles do not replace the shared-process run.
2. The six timed-out generators have isolated profile and unpinned single-case
   receipts below. The eight affected cases and the 104-case lane previously
   passed in both orders on the recorded source-equivalent macOS sanitizer
   build. The later merged-source seed-3193 full run failed and left 20 cases
   unrun; its declaration-order run passed. The earlier success does not close
   the later failure, explain intermittent results or qualify other platforms.
3. Where an existing selector cannot isolate every tuple, add a test-only
   profile selector to that case and register it in the existing profile
   runner. Preserve the unpinned test, use stable complete tuple identities,
   reject invalid IDs, and test first/last IDs and invalid input. Do not count
   a skipped tuple or a process with no exercised assertions as a pass. Compare
   the union against the original generator including nested format loops;
   document any intentionally conditional rows and retain failing logs.
4. Run any remaining partitions under the recorded sanitizer settings with
   bounded per-profile processes and retain manifests. Investigate the two
   intermittent Update failures and compare supported configurations; the
   successful shared-process and Release runs do not explain those failures.
   Add a regression and fix the responsible owner only when a product defect
   is reproduced. Keep production deadlines unchanged.

### Visible Walkthrough

1. Open generated native DXF and DWG copies in the candidate app. Open offset
   Properties, confirm the existing source indication and **Select in drawing**,
   then cycle the nine family filters and **All supported types**. During one
   active selection change the filter at least twice before choosing: the
   candidates must refresh immediately without ending selection or altering the
   committed source, cache or highlight. The edited offset must not appear as
   a candidate. Accept one replacement per family (including an actual
   parabola) and record that only successful worker publication transfers the
   highlight and typed source, with undo and redo. Check that a wrong-family
   candidate is filtered, a hidden or locked source cannot be selected in the
   drawing, and cancellation or a stale candidate cannot replace the source.
2. In the same session exercise Offset/create/repeat, compact options and
   context menus. Capture matched live preview and commit in the same viewport,
   with actual application-window DPR; include held-grip away/back and Escape,
   and a stale peer before publication. Check Update/Restore Original, Trim and
   Trim Two notices and atomic undo, and save/reopen disposable native DXF/DWG
   and R12 geometry-only copies. Include Restore Undo/Redo Save/Open. Retain
   screenshot pairs, Qt/display details, input hashes, observed geometry and
   editability. An absent frame or unobservable interaction is still open.

## Recent Evidence

- After `efa4d4ab3`, the rebuilt macOS ASan/UBSan `librecad_tests` discovered
  the same 104 Trim case identities in the original seed-3193 order as the
  pre-trace binary. Ten sequential, traced two-case retry samples each passed
  **593 assertions / 2 cases**, with the production preview bound unchanged;
  one-minute starting loads ranged from 11.85 to 13.80. No failure exercised
  the new outcome counters, and no matching sanitizer error was found; leak
  detection was disabled. These isolated samples do not reproduce the earlier
  timeout or replace the full random lane. Logs and manifest are under
  `/private/tmp/offset-3193-stage-retry-20261128`; test and worker SHA-256 are
  `f97fdd5f134bd7ddd225f602d1f20c29b8f4d2aa840b2a57548cf57d2d455f35` and
  `c8857b16a892dd0dcf135c1154349d520be4790366d794940dc9f935e6921fd3`.
- CI commit `8876f5e81` builds the focused Trim test target separately on
  Linux and runs the two-stage diagnostic regression with `NoAssertions`
  enabled. `actionlint` passed and the same command passed **46 assertions**
  locally on macOS; the Linux result remains pending exact-head CI.
- Diagnostic commit `efa4d4ab3` records the number of Trim worker requests
  submitted, client outcomes delivered and worker elapsed time in a failure
  outcome and action warning. The counts distinguish a last successful client
  result from a second submitted request without a delivered outcome; they do
  **not** prove a child was running, identify every action-guard cancellation,
  or change deadlines, cancellation, protocol or geometry. A UNIX regression
  forces enclosing-worker and nested-client timeouts on the second request and
  checks both counts, the last status, reaping and a successful two-request
  retry: **46 assertions / 1 case** in macOS Release and ASan/UBSan, plus three
  additional ASan/UBSan passes. The test uses longer **test-only** bounds.
  Adjacent preview/commit/fault/async checks passed **814 assertions / 23
  cases** in each configuration on the equivalent product code; the rebuilt
  Release worker fault and client shard 0 CTests passed **2/2**. The qmake6
  app/worker build passed, and a CMake test client with the qmake worker passed
  the 46-assertion regression. Leak detection was disabled. An earlier ASan
  diagnostic run exited before the second child started; it lacked outcome
  context, and later passes do not explain it. The initial five-second test
  bound also exposed the inner two-second client deadline; its expectation was
  corrected and both timeout origins are now separately tested. The earlier
  full randomized failure and action-guard attribution remain open.
  Reports use `/private/tmp/offset-3193-stage-`; final Release/ASan test and
  ASan/qmake worker SHA-256 values are
  `7ae6229ded41d637d15279b91e4c0373bf299ce6990e6c2bad37ade026e59699`,
  `a50877e26b3f4b1b86e90265e05847ef484618e991a01cee9dbda952ca95dc4f`,
  `c8857b16a892dd0dcf135c1154349d520be4790366d794940dc9f935e6921fd3`,
  `25badbcfd5bcc4bdbfbc748a086a092d0c8ea74b01e5fca43a6326ad1386dc1e`.
- Test commit `7b9c19429` enables the existing descendant-timeout regression
  on Windows with a longer startup allowance and waits long enough to detect
  a surviving child's marker even if its startup was delayed. The runner unit
  suite passed **6/6** on macOS; CI commit `f6744fa76` invokes that suite on
  Windows x64, where its result is pending. This covers the live-parent
  descendant case, not the Windows parent-exit race; POSIX-only cases still
  skip on Windows. `actionlint` passed for the workflow change.
- The `4984af7a4` focused target also built under macOS ASan/UBSan and passed
  hyperbola 19, high-degree spline 44 and periodic spline 1079 with **343,
  1,048 and 257 assertions**, respectively. No matching sanitizer error was
  observed; leak detection was disabled. The test/worker hashes were
  `aac82e52ab5d9c3cda409fe4d9cc4b9dc75b82581ef35980bf9550f8743231df`
  and `4192299a53d323e322273e2889b38fd4608c5d7e026ba1de645f8f28edd9897d`.
  Logs and manifests use `/private/tmp/offset-3193-asan-micro-`.
- CI commit `b337e1e95` adds the focused target and the three named profile
  runs to the Windows x64 DWG/DXF job, retaining per-profile logs and manifests
  as an artifact. It uses 900,000 ms test-only worker waits and 1,200 s
  per-profile process watchdogs; production preview limits are unchanged.
  `actionlint` passed, as did the profile-runner unit tests **6/6** locally.
  Windows build, execution and artifact collection remain pending exact-head
  CI, and this lane does not qualify Windows timeout cleanup.
- Test-target commit `4984af7a4` registers the existing source-action/file
  test translation unit as `librecad_offset_source_persistence_tests`, using
  the established micro-test helper, application resources and worker
  dependency. On macOS arm64 CMake Release, all three Windows-handoff
  selectors were discovered; hyperbola profile 19 (high-origin), high-degree
  spline profile 44 and periodic spline profile 1079 passed **343, 1,048 and
  257 assertions**, respectively. Each matched the assertion count of the
  same profile run in `librecad_tests`; the two executables are not assumed
  equivalent for unrelated tests. Micro-target and worker SHA-256 values were
  `4db6c5b90d7052e932b57a843225e8a3a302a805875c833aa17ffeeb19b00abb` and
  `c7611e6664c36b58c8caf2d4544a14de33c16472c6826b6f98b211e60408daee`.
  Manifests use `/private/tmp/offset-3193-{micro,original}-profile-` prefixes.
  Windows build and execution remain open.
- A fresh traced full random sanitizer run was stopped deliberately to avoid
  overlapping the focused-target build. It reached 233 duration entries in
  the first generated parabola case before termination, and is **incomplete**;
  it neither passes nor fails the full lane. Partial report and output use
  `/private/tmp/offset-3193-merged-asan-rand-traced-20261128-`. The prior full
  random failure remains open, and its unchanged binary and discovered order
  were verified before this attempt.
- Three interleaved pairs of the seed-3193 retry diagnostic ran in Release and
  ASan/UBSan, each with the same two case names and their prior order, the
  existing bounded trace and the unchanged production preview deadline. All
  six runs passed **593 assertions / 2 cases**. Sampled Trim Two preview times
  were 229-234 ms in Release and 923-949 ms under ASan/UBSan; the one-minute
  load averages at process start ranged from 8.23 to 10.44. The paired runs
  were sequential, not simultaneous or a controlled load experiment, and the
  sampler can perturb timing or miss transitions. No matching sanitizer error
  appeared; leak detection was disabled. These results do not reproduce or
  explain the prior higher-load timeout, other failures or the 104-case random
  lane. Logs and manifest are under
  `/private/tmp/offset-3193-retry-paired-20261128`; ASan test/worker hashes
  were `e21f90ef014cb9adfc592fc720756a952f5b2758abbd60bd0ac04122d6ea79f3`
  and `4192299a53d323e322273e2889b38fd4608c5d7e026ba1de645f8f28edd9897d`,
  Release test/worker hashes were
  `ff5422da8d84e04546d25f46ffb0a2a9d4e2e578402de73f561d41b3972f5f1b` and
  `c7611e6664c36b58c8caf2d4544a14de33c16472c6826b6f98b211e60408daee`.
- ODA File Converter 27.1 with Audit enabled also converted the six fresh
  all-family ASCII DXFs to their corresponding R2000/04/07/10/13/18 DWGs.
  Input hashes matched the source-pinned fixtures; the six nonempty outputs
  had headers `AC1015`, `AC1018`, `AC1021`, `AC1024`, `AC1027` and `AC1032`,
  respectively. The existing `[oda][all-family]` comparator passed **20,575
  assertions / 1 case** on these reverse pairs. It reads both files using
  LibreCAD codecs and compares the typed definitions and carrier fields; it
  does not establish an independent geometric oracle, visual acceptance or
  AutoCAD compatibility. The output directory and report are
  `/private/tmp/offset-3193-merged-oda-reverse/output` and
  `/private/tmp/offset-3193-merged-oda-reverse-compare-report.txt`.
  ODA's prior paths and output format, and the temporarily enabled macOS
  keyboard-navigation preference, were restored after conversion.
- A separate test-only copy of the merged qmake app was created at
  `/private/tmp/LibreCAD-PR3193-visible.app`, using the previously approved
  unique identifier `org.librecad.pr3193selfsource` and an ad-hoc signature.
  `codesign --verify --deep --strict` passed. The copied app and worker
  SHA-256 values are
  `b4692ba0a2900166b8896f72c71838d16b0c5b9579ffd4b21733a2b131534d68` and
  `0daaca6869ad4a2a5d1416abf13581330e59465d0548e36b3de5735413778f6f`;
  the source qmake app and worker hashes before copy/signing were
  `3180d39d6889ed2534b3778c04c89a081b9eb563ec288dbe9e45babbf3f10dd8`
  and `23c353efee44c51006df886a8b8dff81a3f5d06eed1a58078307d6fbb2acfb97`.
  The desktop-control request for the copy ended with an expired continuation
  and no observable app state. It may have launched; no window was identified
  or interacted with. Reuse this exact copy when control is available, and do
  not close an ambiguous existing LibreCAD instance. This is neither visible
  acceptance nor Developer ID/notarized deployment evidence.
- ODA File Converter GUI, SDK 27.1.0 with Audit enabled, converted isolated
  copies of the six fresh merged-source all-family DWGs to nonempty R2010
  ASCII DXFs. The six input hashes matched the source-pinned fixture manifest,
  all output headers were `AC1024`, and the output directory contained exactly
  six DXFs and no error files. The existing `[oda][all-family]` comparator
  passed **20,575 assertions / 1 case**, comparing the six input/output pairs
  for each modeled source's encoded definition, owned tail, foreign tags,
  spline geometry, line type and applicable true color. Its test parses both
  sides with LibreCAD's codec; it is not an independent semantic oracle or an
  AutoCAD/visual acceptance. Input/output, converter and comparator hashes are
  in `/private/tmp/offset-3193-merged-oda-manifest.json`; the report is
  `/private/tmp/offset-3193-merged-oda-compare-report.txt`. The converter's
  prior input and output paths were restored after the GUI run.
- A merged-source macOS Release run of `Native source picker filters and
  replaces every supported source family` passed **2,147 assertions / 1
  case**, explicitly setting `DWGREAD=/opt/homebrew/bin/dwgread` 0.14. With
  `DWGSUPPORT` enabled, the test reopened the nine representative typed
  sources in seven ASCII DXF and six DWG lanes and invoked the independent
  reader for each DWG, including its CBOR source decode checks. It retained
  14 named inputs under `/private/tmp/offset-3193-merged-external-fixtures`;
  `/private/tmp/offset-3193-merged-external-manifest.json` records their hashes,
  build source `cf9c09092884ae16877f38e857979ef2e06b86fe`, test/worker and
  reader hashes. All 14 input hashes were unchanged after the visual attempt.
  The source pin includes the merged product source and test-only changes; the
  result is not a visual or AutoCAD acceptance claim.
- FreeCAD 1.1.4 opened the retained R2018 DWG and showed a nonblank viewport
  containing multiple overlapping curves. No per-entity comparison or
  retained screenshot was obtained. Attempts to open the matching R2018 DXF
  in the same session and then on its own ended with FreeCAD exiting. Two
  local crash reports have `SIGSEGV` in Qt's macOS accessibility-object
  cleanup; the second stack also includes FreeCAD's recovery dialog. This
  evidence does not establish whether DXF parsing, application recovery or
  accessibility interaction caused either exit. The local report SHA-256
  values are `f12cac7764ae7fbc6f16e8910f57467e29b8c9cc89cb2686a99802df658e0973`
  and `8228d473b1eac0f2a749407711ca72791b6fb030cc7d35ce50efccd54660408d`;
  raw reports are not published. R2018 DWG and DXF input hashes are
  `e4b836781a68557058043b8baf1b9d85e05220e3a57b3cb1e7083c389f67949f`
  and `dc8908f98abe325b415ede46efbf76989473a36623cbd7253f04e1ff8ac1c12d`.
  Independent geometric comparison, DXF visual acceptance and AutoCAD
  audit/save/reopen remain open; no drawing was manually saved.
- The order-preserved eight-case diagnostic subsequently passed **8,092
  assertions / 8 cases**, with high-origin row 0 pinned; the 13-case
  diagnostic passed **23,738 assertions / 13 cases**, with high-origin row 0
  and ellipse row 24 pinned. Both used seed 3193, opt-in 10 ms sampled
  diagnostics and the unchanged production preview deadline; each omitted
  71 earlier cases. Discovery and observed case identities matched; the
  13-case report contains all 240 hyperbola timing entries, with no matching
  ASan/UBSan diagnostic. Its sampled retry Trim Two preview was 1,941 ms,
  high-origin row 0 was 947 ms and ellipse row 24 was 1,101 ms. Sampling can
  miss transitions or change timing; leak detection was disabled. Reports,
  output and inventories use `/private/tmp/offset-3193-trace-shared8-v2-`
  and `/private/tmp/offset-3193-trace-shared13-v2-`. These successes do not
  erase the previous failures or replace the full 104-case randomized lane.
- A desktop-control attempt against the merged qmake candidate at
  `/private/tmp/offset-3193-qmake-85652b3/LibreCAD.app` timed out before
  returning an observable app state. The desktop inventory contains several
  LibreCAD instances with the same identifier, so the candidate window could
  not be distinguished or controlled. No visible acceptance is claimed.
- A repeated seed-3193 two-case ASan/UBSan diagnostic reproduced the retry
  failure on attempt six after five passes, before any Release controls in
  that batch. The sampler reported `Both=true`, **2,009 ms** elapsed and
  `timed out while pending`: it observed the first worker become idle at
  753 ms, the second running at 772 ms, and no later sampled state before
  cancellation. The one-minute host load average at the start of that attempt
  was 17.69. This locates the immediate overall-deadline path, but sampled
  state does not establish why the second exchange was slow or explain the
  distinct high-origin, ellipse or historical failures. The preserved
  manifest and logs use `/private/tmp/offset-3193-retry-repeat-`. Three later
  Release two-case controls passed **593 assertions each**, with sampled
  Trim Two previews of 229-250 ms and starting load 7.21; their different
  conditions are not a matched performance comparison. Their receipt is
  `/private/tmp/offset-3193-retry-release-controls.json`.
- Test-only commit `caeb3034e` adds a deterministic UNIX regression that
  stops the second worker of a Trim Two preview, exercises the unchanged
  production two-second deadline, verifies reaping, no drawing mutation or
  late preview, then retries with a 30-second **test-only** preview bound.
  It passed **23 assertions / 1 case** in macOS Release and ASan/UBSan, plus
  three additional runs in each build. Leak detection was disabled. The
  104-case seed-3193 Trim inventory and order remained identical to the
  pre-retry-trace binary. This validates the cancellation/recovery contract,
  not a performance fix or a general explanation of the intermittent runs.
  Reports use `/private/tmp/offset-3193-second-stage-final-`; final ASan
  test/worker SHA-256 values were
  `e21f90ef014cb9adfc592fc720756a952f5b2758abbd60bd0ac04122d6ea79f3` and
  `4192299a53d323e322273e2889b38fd4608c5d7e026ba1de645f8f28edd9897d`.
- The order-preserved eight-case diagnostic stopped on its second case:
  **one passed, one failed, six not reached**, with 324 of 325 assertions
  passing. `T actual public mouse Trim admits only its own undo cycle and
  retries an empty refusal in both modes` had an empty retry preview for
  `Both=true`; the log reports enclosing Trim `TimedOut` and last client
  status `Completed`. This occurred before the high-origin and ellipse cases
  and does not establish the same root cause. Report, output and verified
  inventory are `/private/tmp/offset-3193-trace-shared8-{report.txt,output.log,inventory.json}`;
  the prior 71 cases were omitted and diagnostics were enabled. The test
  binary is retained at `/private/tmp/offset-3193-merged-asan-pre-retrytrace-librecad_tests`,
  SHA-256 `a08428718a233335b73eb368a54910b4752388067fe68e464d84d2bf1a6f2eb7`.
- Test-only commit `604624f23` extends the opt-in sampled trace to the retry
  preview. The retry case passed **583 assertions / 1 case** in Release and
  ASan/UBSan with diagnostics enabled and in ASan/UBSan with diagnostics
  disabled; the disabled run emitted no retry trace. One seed-3193
  shared-process sample of the two-case prefix passed **593 assertions / 2
  cases**. The trace/row-identity regression passed **180 assertions / 2
  cases** under ASan/UBSan. The sampled successful retry previews were 490 ms
  for one-sided Trim and 938 ms for Trim Two under ASan/UBSan; sampling can
  perturb timing or miss states. ASan leak detection was disabled. Logs use
  `/private/tmp/offset-3193-retrytrace-`; final ASan test/worker hashes were
  `afd37e2109f63780eaae874b82db6babeebbf2738ac3f6a37122d5286f1fb8ca` and
  `4192299a53d323e322273e2889b38fd4608c5d7e026ba1de645f8f28edd9897d`.
  These passing samples do not erase the eight-case failure or change the
  production deadline.
- The first attempt to start the eight-case reproduction stopped at its
  discovery guard: adding a profile tag had moved the high-origin case in
  Catch's seeded order, so no test was run. Test-only commit `96574becb`
  removes that added tag and registers the runner by exact case name instead.
  The 104 discovered Trim case names and their seed-3193 order now exactly
  match the pre-selector binary, with the high-origin case at index 78.
  The runner unit suite passed **6/6**; profile endpoints 0 and 87 passed
  **92 and 94 assertions** in both Release and ASan/UBSan, and `-1`, `88`
  and `abc` were rejected. The ASan/UBSan trace and tuple-identity selection
  passed **180 assertions / 2 cases**, with leak detection off. Temporary
  endpoint receipts use `/private/tmp/offset-3193-order-{release,asan}-profiles`.
  This restores the intended diagnostic order; it does not resolve either
  preview failure.
- The 13-case shared-process reproduction stopped earlier than the ellipse:
  **7 cases passed, one failed**, with 8,021 of 8,022 assertions passing.
  `T Trim Two trims worker-created high-origin typed source families` failed
  its nonempty-preview assertion at frame `1e12`, source family 0, outward
  side and cutter first. Update succeeded and a direct preparation reported
  one root and one fragment; no Trim-worker failure warning appeared in the
  captured output. This is not the original ellipse failure and does not
  establish its cause. The full report, output and verified discovery order
  are `/private/tmp/offset-3193-trace-shared13-{report.txt,output.log,inventory.json}`;
  71 earlier cases were omitted, tracing was enabled, and the test-only
  process bound was one hour. No production deadline changed.
- Test-only commit `d7ae1d036` registers 88 high-origin typed rows in the
  profile runner and adds the same opt-in sampled preview trace and existing
  action diagnostic to that case. A row-identity regression and trace test
  passed **180 assertions / 2 cases** in both Release and ASan/UBSan; profile
  rows 0 and 87 passed **92 and 94 assertions** respectively in each build,
  and direct inputs `-1`, `88` and `abc` were rejected. The focused Python
  runner tests passed **6/6**. The ellipse row still passed 154 assertions
  under ASan/UBSan with tracing, and adjacent preview/commit/fault tests
  passed **619 assertions / 17 cases** in each build. The profile reports
  are `/private/tmp/offset-3193-highorigin-final2-{release,asan}.json`;
  final ASan test/worker hashes were
  `4c73d2eeb3331ed64b633ddde53bbe84c45562a5f80639b9620b80b3b2c0e54f` and
  `4192299a53d323e322273e2889b38fd4608c5d7e026ba1de645f8f28edd9897d`.
  The isolated high-origin row 0 passed with a 964 ms sampled preview; this
  does not erase the shared-process failure. The sampled trace is bounded,
  can miss transitions and can perturb timing; leak detection was disabled.
- After commit `ebd3c418c`, ten separate row-24 ASan/UBSan processes and
  three Release controls passed **154 assertions each**, with
  `LC_OFFSET_TRIM_DIAGNOSTICS=1` and the same test-only worker wait and
  sanitizer options as the failure below. Sampled preview times were
  1,039-1,136 ms for ASan/UBSan and 250-256 ms for Release; one-minute host
  load averages at sample start ranged from 6.32 to 7.36 and were 6.31 for
  the Release controls. The manifest and individual reports/logs use
  `/private/tmp/offset-3193-trace-repeat-`; all recorded runs completed,
  and no matching sanitizer diagnostic was found. The 10 ms sampler can miss
  events and perturb timing. These isolated successes do not reproduce the
  83 preceding cases or erase the shared-process failure. Discovery for a
  smaller 13-case diagnostic selection confirmed the same seed-3193 order
  as the final 12 predecessors plus the failing case; this is a proposed
  reproduction, not a passed shared-process test.
- Test-only commit `ebd3c418c` adds an opt-in, 32-transition preview trace to
  the typed-ellipse Trim Two case when `LC_OFFSET_TRIM_DIAGNOSTICS` is set.
  It samples every 10 ms on the event loop, records total observed preview
  time and worker/client/QProcess states, and prints the trace for that row;
  it does not change production code or deadlines. Sampling can miss short
  transitions or affect timing and cannot by itself identify every timeout
  stage. A trace-bound/deduplication regression passed **3 assertions / 1
  case** in both macOS Release and ASan/UBSan. Row 24 passed **154 assertions**
  with tracing in each build and with tracing disabled in ASan/UBSan; the
  disabled run emitted no trace. The sampled successful previews took 251 ms
  Release and 1,069 ms ASan/UBSan and showed two worker exchanges. The
  adjacent preview/commit/fault selection passed **619 assertions / 17 cases**
  in each build. ASan/UBSan used the options below with leak detection off;
  no matching sanitizer diagnostic was found. These samples do not explain
  the previous failure. Temporary logs use `/private/tmp/offset-3193-trace-final-`;
  final ASan test/worker hashes were
  `d8269cbe2bafc0ed2bfb03c1261366e22380640e728589d5159cae32388c15d5` and
  `4192299a53d323e322273e2889b38fd4608c5d7e026ba1de645f8f28edd9897d`.
  The pre-trace failing-run binary is retained separately as
  `/private/tmp/offset-3193-merged-asan-pretrace-librecad_tests` with its
  original hash; it needs the matching sibling worker when replayed.
- On 2026-11-28 the merged-source ASan/UBSan randomized full Trim run,
  without a concurrent local Release worker matrix,
  (seed 3193) **failed** with 83 cases passed, one failed and 20 of the 104
  discovered cases not reached; 583,465 of 583,466 assertions passed before
  `--abort`. `T Trim Two action trims a worker-created typed ellipse offset
  against a line in both pick orders` failed its nonempty-preview assertion
  at profile 12, cutter first, row 24. Its log reports enclosing Trim status
  `TimedOut` and last client status `Completed`. The last client outcome is
  not proof of which deadline check or preparation stage caused the timeout.
  Report and output are retained separately at
  `/private/tmp/offset-3193-merged-asan-rand-idle-report.txt` and
  `/private/tmp/offset-3193-merged-asan-rand-idle-output.log`. The test and
  worker SHA-256 hashes remained
  `13c5c1712ad8261f30247a0426a87c05b773efa2cb6879b798d404629a62525a` and
  `4192299a53d323e322273e2889b38fd4608c5d7e026ba1de645f8f28edd9897d`.
  Settings matched the declaration receipt below, including leak detection
  off, the unchanged two-second production preview bound and the 30-second
  test-only worker wait; the full process bound was eight hours. Three
  isolated row-24 samples with those binaries/options passed 154 assertions
  each in 15.505, 16.700 and 16.835 seconds per **whole test case**, not per
  preview. Reports and logs use the temporary prefix
  `/private/tmp/offset-3193-merged-asan-ellipse-row24`. No matching ASan/UBSan
  diagnostic was found in the full failure or three isolated samples; the
  passing samples do not establish root cause or erase the failure.
- On 2026-11-28, `/opt/homebrew/bin/dwgread` 0.14 (SHA-256
  `536eef295f1dfdc2e63b4f1cd2961905f98c55bbd1fe017ef3574c0f1345f1ff`)
  read six previously retained all-family DWGs from
  `/private/tmp/offset-3193-current-family-fixtures`, R2000 through R2018.
  Each yielded one SPLINE carrier for each typed-source prefix 0-8; the
  reconstructed EED payload SHA-256 for each prefix matched across all six
  versions, and fixture hashes did not change. The generated JSON receipt,
  including each input and payload hash, is
  `/private/tmp/offset-3193-libredwg-family-structural.json`. These retained
  files do not have a verified generating source pin in this receipt. This
  checks reader success, prefixes and byte identity, not full CBOR semantic
  decode, geometry equivalence, visible CAD, current-head generation or
  AutoCAD. Keep the independent semantic and visual gates open.
- Merged PR head `3685cc55ec7b4d2863310208239014f2273d3753` completed CI with
  **19 successful checks, 7 skipped, 3 superseded duplicate cancellations and
  0 failures**. The successful checks include [Linux fast and Windows
  x64/ARM64 DWG/DXF verification](https://github.com/LibreCAD/LibreCAD/actions/runs/46147471899)
  and [macOS packaging](https://github.com/LibreCAD/LibreCAD/actions/runs/46147471877/job/140987112284).
  The duplicate cancellations are not passes. Any later pushed head requires
  its own exact-head CI; packaging is not signed or visible deployment evidence.
- On 2026-11-28, the first merged-source ASan/UBSan declaration-order
  `[lc-offsetcurve][trim-action]` attempt stopped at the first case,
  `T actions trim a native owner rather than its generated chord with one undo`:
  the preview count was zero (9 assertions, 1 failed). The output reports
  Trim worker `TimedOut` with no client outcome; the run overlapped the Release
  worker matrix and the preview uses the two-second production bound. Load
  contention is plausible but unconfirmed. Preserve the failure and isolate
  the same case after the concurrent matrix finishes before changing tests or
  classifying the cause. No production deadline was changed. Temporary report
  and log: `/private/tmp/offset-3193-merged-asan-decl-report.txt` and
  `/private/tmp/offset-3193-merged-asan-decl-output.log`. The merged sanitizer
  binary and worker SHA-256 hashes were respectively
  `13c5c1712ad8261f30247a0426a87c05b773efa2cb6879b798d404629a62525a` and
  `4192299a53d323e322273e2889b38fd4608c5d7e026ba1de645f8f28edd9897d`.
- After the concurrent worker matrix completed, the same failed case passed
  three isolated ASan/UBSan runs with **41 assertions** each, in 1.868, 1.850
  and 1.847 seconds for the complete case, using the same binary/options and
  unchanged two-second production preview bound. These samples support a
  timing-sensitive hypothesis but do not establish the original cause or
  erase the failure. Reports use the temporary prefix
  `/private/tmp/offset-3193-merged-asan-preview-isolated`. The subsequent idle
  full declaration rerun is recorded below, separately from the failure.
- The idle merged-source declaration-order rerun passed **594,788 assertions /
  104 cases**, using the same binary hashes, unset `LC_OFFSET_TRIM_*` and
  hyperbola high-origin pins, 30-second test-only worker wait and eight-hour
  test-only process bound as the failed attempt. Both used
  `ASAN_OPTIONS=detect_leaks=0:quarantine_size_mb=16:thread_local_quarantine_size_kb=256:malloc_context_size=5`
  and `UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1`. All 104 discovered
  identities appear in the duration report;
  eight extra duration labels are nested sections. Periodic spline, tangent,
  seam, hyperbola, high-degree spline, convex, concave and high-origin ellipse
  produced 1,080, 1,188, 38, 240, 360, 95, 60 and 52 timing entries respectively.
  The binaries' SHA-256 hashes were unchanged, and neither retained output
  contains sanitizer diagnostics. Temporary report and output:
  `/private/tmp/offset-3193-merged-asan-decl-idle-report.txt` and
  `/private/tmp/offset-3193-merged-asan-decl-idle-output.log`. This does not
  erase the original timeout or earlier intermittent worker failures, qualify
  leak detection or other platforms, or substitute for random ordering. A
  merged-source seeded-random full run subsequently failed as recorded above.
- The merged-source macOS CMake Release worker inventory passed **38/38**
  registered CTest entries in one 4,256.70-second run. The observed entry names
  exactly match discovery, and the detailed log contains 38 Catch success
  summaries with no unmatched or skipped-test messages found. It overlapped
  the separate ASan build and the failed first sanitizer attempt. Temporary
  logs: `/private/tmp/offset-3193-merge-worker-full.log` and
  `/private/tmp/offset-3193-merge-worker-detail.log`. This is not visible GUI,
  independent CAD, signed deployment or other-platform acceptance.
- Merge `de72cb7313b69acf65fed3c79c8451536e6ed756` brings in upstream master
  `7fb90e338687619dcde4de33b8d8f5aae96d0eea` after a conflict-free merge check.
  On macOS 27.2.1 arm64, Qt 6.12.0, the merged CMake Release build passed:
  angle/unit parsing **204,483 assertions / 27 cases**; the complete offscreen
  Properties selector **54,599 / 112**; creation/preview **398 / 14**;
  Trim worker preview/commit/fault selectors **619 / 17** in both declaration
  and seeded-random order (seed 3193); all **20/20** registered non-worker
  CTests; the complete worker-kernel CTest; and worker-client modeled-family
  plus atomic typed-edit cases **2,967,616 / 2**. The qmake6 recursive build
  produced arm64 app and worker artifacts; a staged CMake client using that
  qmake-built worker passed **1,870 assertions / 2 cases** with matching
  staged/worker hashes. Test-only worker waits were 30 seconds for Properties,
  creation and Trim and 900 seconds for the client; production limits were
  unchanged. Temporary logs use the `/private/tmp/offset-3193-merge-*` prefix.
  The full worker inventory and declaration-order sanitizer lane were run
  subsequently as recorded above. These checks do not establish visible GUI
  behavior or qualify signed deployment.
- PR head `971c0699f28db22062f45523a594b4f8fa3376d9` completed CI with
  **19 successful checks, 7 skipped, 0 failed**, including
  [Linux fast and Windows x64/ARM64 DWG/DXF verification](https://github.com/LibreCAD/LibreCAD/actions/runs/45973985875)
  and [macOS packaging](https://github.com/LibreCAD/LibreCAD/actions/runs/45973985801/job/140421040353).
  Later roadmap-only commits require their own exact-head CI; skipped jobs are
  not passes, and packaging is not signed or visible deployment acceptance.
- On 2026-11-27, a macOS 27.2.1 arm64 CMake Release build from clean PR
  head `971c0699f28db22062f45523a594b4f8fa3376d9`, using Qt 6.12.0 and
  `BUILD_TESTS=ON`, `LIBRECAD_REGISTER_INTEGRATION_TESTS=ON`,
  `LIBRECAD_REGISTER_OFFSET_WORKER_TESTS=ON`, and OpenType disabled, passed
  **20/20 non-worker CTest entries** with `ctest --output-on-failure -E
  '^offset_worker_'`. Discovery found 58 entries and their executables after
  building the required targets. The worker wire/request/result tests also
  passed **3/3**, and fault/geometry-timeout passed **2/2** separately; those
  five do not establish the remaining 33 worker entries. The consolidated
  integration log is `/private/tmp/offset-3193-exact-release-integration.log`
  (temporary). This is exact-source head evidence, not signed deployment,
  visible GUI or other-platform acceptance. CMake emitted translation install
  developer warnings; the initial build command also named a CTest entry as a
  target, then the corrected target build succeeded.
- That same Release build subsequently passed **38/38 distinct registered
  worker CTest entries**, as a 33-entry run and a separate five-entry run;
  their names were reconciled against CTest discovery with no missing or
  unexpected entries. All 33 detailed outputs contain Catch success summaries,
  with no unmatched or skipped-test messages found. The full kernel selector
  includes all three `[ellipse][cusp]` and both
  `[mixed-bulge][region-boundary][topology]` cases. The 33-entry run took
  4,045.94 seconds and overlapped part of the randomized sanitizer run. The
  client used a 900-second test-only watchdog and its matrix entries had a
  960-second CTest limit; production limits were unchanged. Worker, kernel and
  client binary SHA-256 values were respectively
  `94c5baf75931f8e5e731b834ae152ef32266aaa0213e683163615ef575e06ba4`,
  `2bf45c980b43d30ddf0879d97cc231c3adb88f91898daba0cd92396d6b422407` and
  `c6c89b25586f95e2da8750ba862e129fa867a96fce267f1f2819b96915940651`.
  Temporary logs: `/private/tmp/offset-3193-exact-release-worker-remaining.log`,
  `/private/tmp/offset-3193-exact-release-worker-short.log` and
  `/private/tmp/offset-3193-exact-release-worker-detail.log`. The build was
  made at head `971c0699f28db22062f45523a594b4f8fa3376d9`; later changes are
  roadmap and Python test-runner only. This does not qualify GUI, signed
  deployment, independent CAD, or arbitrary geometry variants.
- PR head `217abd5e277ae7aecbb3a5d2b38b4a077f7c0644` completed CI with
  **19 successful checks, 7 skipped, 0 failed**. The successful checks include
  [Linux fast and Windows x64/ARM64 DWG/DXF verification](https://github.com/LibreCAD/LibreCAD/actions/runs/45943934164)
  and [macOS packaging](https://github.com/LibreCAD/LibreCAD/actions/runs/45943934161/job/140324331776).
  Later roadmap-only commits require their own exact-head CI; skipped jobs are
  not passes and these results do not qualify signed or visible deployment.
- On 2026-11-26, the source-equivalent macOS CMake Debug ASan/UBSan build
  ran the shared-process selector `[trim-worker-preview],[trim-worker-commit],
  [trim-worker-action-fault]` in declaration order and random order with seed
  3193. Both passed **619 assertions / 17 cases** with
  `ASAN_OPTIONS=detect_leaks=0` and
  `UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1`. The scratch changes match
  PR source except for comments and an equivalent local variable in
  `dwgbufferw.cpp`; this is not an exact-head build. This qualifies those cases,
  not leak detection, the broad Trim matrix, other platforms or visible GUI.
  Next: reconcile the remaining Trim case/profile inventory by identity.
- Source-equivalent macOS Debug ASan/UBSan per-case Trim run: **92/100
  passed**, six aggregate timeouts at 300 seconds, and two cases reported one
  assertion failure each. Four separately profiled cases were excluded. Manifest:
  `/private/tmp/offset-3193-trim-asan-current.json`; case logs:
  `/private/tmp/offset-3193-trim-asan-current-logs` (temporary, not durable).
  Timeouts: bounded hyperbola file lanes, typed parabola against conic cutters,
  transformed beyond-cusp parabola, high-origin closed-polyline seam, rational
  high-degree spline file lanes, and reconstructed parabola transformed frames.
  No sanitizer diagnostic was reported by the completed cases. The timed-out
  runs themselves are not passes; subsequent bounded reruns are recorded below.
- The concave-polyline high-origin case failed once in the case matrix on an
  Update from Source assertion (R14, origin 1e9, angle 0, scenario 0). Test-only
  commit `fdaee7ac0` adds `LC_OFFSET_TRIM_CONCAVE_REPRO=1` and refusal context.
  That pinned tuple passed twice under ASan/UBSan and once in Release (68
  assertions each). The full generator failed on one diagnostic rerun and
  passed another (18,910 assertions); the truncated failed rerun did not retain
  its tuple. This is intermittent, not a proven fix. The closed convex-polyline
  matrix also failed an Update assertion for rounded profile 1 and format 8;
  its existing profile/format pin passed in isolation (228 assertions, ASan).
  Preserve both failures and investigate with diagnostic logs and stable worker
  status/PID before classifying cause. Subsequent diagnostic and Release runs
  are recorded below; the sanitizer failures remain open.
- A disposable scratch-only diagnostic rerun reproduced the closed rounded
  profile failure and the concave tuple failure. Both returned `ProcessFailed`,
  exit code 9, reaped, at 128 ms and 123 ms respectively; neither reported a
  worker deadline. The macOS crash report for PID 87124 identifies an ASan
  allocator unfair-lock corruption in the child-side fork hook before exec,
  reached through QtCore `forkfd_fork_fallback` / `QProcessPrivate::startProcess`.
  This identifies the observed concave failure's launch path, not its ultimate
  trigger or whether a non-sanitized build can exhibit it. PID 77890's crash
  report was not located, so do not assert the same stack for the convex case.
  The temporary diagnostic was removed and the sanitizer target rebuilt.
  Subsequent Release and sanitizer reruns are recorded below. Next: compare
  launch behavior on supported Qt/macOS configurations using that evidence.
  Do not hide or retry away the original failures or change production deadlines.
- A local copy of the concave-case PID 87124 crash report is retained at
  `/private/tmp/offset-3193-concave-pid87124.ips` (temporary), SHA-256
  `2e15ae5625d9227dd6b92ebfc8f2e6e5d3bdbb53d6c0d75e1a92db7ce50a5061`.
  It records macOS 27.2.1; the raw report contains machine details and is not
  published. This preserves evidence, not a diagnosis for macOS 14.4 or the
  separate convex failure.
- The complete concave and closed-convex generators subsequently passed in
  the source-equivalent macOS CMake Release build: **18,910** and **6,270**
  assertions respectively, one case each, using the 30-second test-only wait.
  Receipts: `/private/tmp/offset-3193-concave-release.txt` and
  `/private/tmp/offset-3193-convex-release.txt` (temporary). These passes do
  not eliminate the ASan fork failure or qualify other platforms.
- With the reproduction/profile pins unset, both full generators also passed
  a later source-equivalent macOS Debug ASan/UBSan rerun with the same options
  and 30-second test-only worker wait: **18,910 concave assertions** and
  **6,270 convex assertions**, one case each, under a 600-second per-case
  bound. Temporary manifest and logs:
  `/private/tmp/offset-3193-flaky-generators-asan.json` and
  `/private/tmp/offset-3193-flaky-generators-asan-logs`. The two retained logs
  contain no sanitizer diagnostics. This is another intermittent observation,
  not a fix or a reclassification of the previously recorded failures.
- The typed-parabola aggregate that timed out was split with
  `run_offset_trim_profile_matrix.py`: **152/152 profiles, 19,152 assertions**
  passed on the source-equivalent macOS CMake Debug ASan/UBSan build. The runner
  used a 180-second per-profile bound and `--worker-timeout-ms 30000`; sanitizer
  options were `detect_leaks=0:quarantine_size_mb=16:thread_local_quarantine_size_kb=256:malloc_context_size=5`
  and `UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1`. Manifest and per-profile
  logs are in `/private/tmp/offset-3193-trim-parabola-asan.json` and
  `/private/tmp/offset-3193-trim-parabola-asan-logs` (temporary). This accounts
  for the 152 recorded profiles in isolated processes; it does not resolve the
  multi-case order, leak detection or other platforms.
  The aggregate is recorded below.
- The unpinned typed-parabola aggregate subsequently passed in one
  source-equivalent macOS Debug ASan/UBSan test process with **19,001 assertions**
  in 325.549 seconds, using the same sanitizer options and 30-second test-only
  worker wait, with a 900-second test-only case bound. This matches the 19,152
  isolated assertions after removing one repeated guard for each extra process.
  The retained log has no sanitizer diagnostic; temporary receipt and log:
  `/private/tmp/offset-3193-typed-parabola-aggregate-asan.json` and
  `/private/tmp/offset-3193-typed-parabola-aggregate-asan-logs`. The prior
  300-second timeout remains historical evidence; multi-case order, leak
  detection and non-macOS behavior remain open.
- The separately excluded typed-ellipse generator passed **76/76 profiles,
  9,252 assertions** on the same source-equivalent macOS Debug sanitizer build
  and settings, using the `ellipse` profile runner and 180-second per-profile
  bound. Manifest and logs: `/private/tmp/offset-3193-trim-ellipse-asan.json`
  and `/private/tmp/offset-3193-trim-ellipse-asan-logs` (temporary). This is
  isolated profile evidence; shared-process order, leak detection, and other
  platforms remain separate gates. High-origin ellipse is recorded below.
- The separately excluded high-origin ellipse generator then passed **52/52
  profiles, 4,500 assertions** on the same source-equivalent macOS Debug
  sanitizer build and settings, using `high-origin-ellipse` and the same
  180-second per-profile bound. Manifest and logs:
  `/private/tmp/offset-3193-trim-high-ellipse-asan.json` and
  `/private/tmp/offset-3193-trim-high-ellipse-asan-logs` (temporary). This
  qualifies these isolated rows, not leak detection, prior shared-process
  failures or other platforms.
- The excluded endpoint-tangent parabola family also passed **223/223 profiles,
  269,518 assertions** on the same source-equivalent macOS Debug ASan/UBSan
  build and options, using `parabola-tangent` with the 180-second per-profile
  bound. Manifest and logs: `/private/tmp/offset-3193-trim-tangent-asan.json`
  and `/private/tmp/offset-3193-trim-tangent-asan-logs` (temporary). The
  prior shared-process failures, leak detection and non-macOS validation remain
  open. The periodic matrix and six aggregate reruns are recorded above or below.
- The periodic-spline matrix passed **1,080/1,080 profiles and 145,371
  assertions** under the same source-equivalent macOS Debug ASan/UBSan build
  and options, with 180-second per-profile and 30-second test-only worker
  bounds. All IDs 0-1079 occur exactly once in requested, passed and result
  lists; all 1,080 logs were checked for sanitizer diagnostics. Temporary
  manifest and logs: `/private/tmp/offset-3193-trim-periodic-asan.json` and
  `/private/tmp/offset-3193-trim-periodic-asan-logs`. During and after the
  run, test binary SHA-256 was
  `00a025386467ebf513dd150b9811dc962d3aeb017e7989f7762665f01e7ea8b9`
  and worker SHA-256 was
  `50a0140d656600d0e844b0251d9fac3d82045f7dd969aff0550c1411dd3e3eb2`.
  The pre-rebuild binary predates the new test-only selectors; the periodic
  test body and relevant product source are equivalent, not exact-head.
  This does not qualify shared-process order, leak detection or other platforms.
- Test-only commit `19bafe101` adds a `closed-seam` profile selector for the
  high-origin closed-polyline Trim Two case. The 38 original rows, including
  one duplicate tuple, were compared in order against the prior source.
  Source-equivalent macOS CMake Release passed **38/38 isolated profiles and
  8,102 assertions**, and the unpinned aggregate passed **8,102 assertions**.
  Invalid, out-of-range and conflicting reproduction selectors were rejected;
  the existing unpinned reproduction passed. Receipts:
  `/private/tmp/offset-3193-closed-seam-release.json` and
  `/private/tmp/offset-3193-closed-seam-aggregate-release.json` (temporary).
  This accounts for the Release rows, not the earlier sanitizer timeout,
  leak detection or other platforms.
- The `closed-seam` selector subsequently passed **38/38 isolated profiles
  and 8,102 assertions** under source-equivalent macOS CMake Debug ASan/UBSan
  with `detect_leaks=0:quarantine_size_mb=16:thread_local_quarantine_size_kb=256:malloc_context_size=5`,
  `UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1`, a 180-second profile
  bound and 30-second test-only worker wait. Requested, passed and result IDs
  match 0-37; all 38 logs are free of sanitizer diagnostics. Manifest and logs:
  `/private/tmp/offset-3193-closed-seam-asan.json` and
  `/private/tmp/offset-3193-closed-seam-asan-logs` (temporary). The manifest
  records an unchanged test binary SHA-256
  `070a3128c904c57a276bce9623d60ffd9cd62c87593edad52e5a10c614e5d126`;
  worker SHA-256 was
  `50a0140d656600d0e844b0251d9fac3d82045f7dd969aff0550c1411dd3e3eb2`.
  The aggregate is recorded below; multi-case behavior, leak detection,
  earlier worker-launch failures and other platforms remain open.
- The unpinned closed-seam aggregate subsequently passed in one
  source-equivalent macOS Debug ASan/UBSan test process with **8,102 assertions**
  in 484.776 seconds, using the same sanitizer options and 30-second test-only
  worker wait, with a 900-second test-only case bound. The retained log has no
  sanitizer diagnostic; temporary receipt and log:
  `/private/tmp/offset-3193-closed-seam-aggregate-asan.json` and
  `/private/tmp/offset-3193-closed-seam-aggregate-asan-logs`. The prior
  300-second timeout remains historical evidence; multi-case order, leak
  detection and non-macOS behavior remain open.
- Test-only commit `eacd80642` adds the `reconstructed-parabola` frame
  selector, retaining each frame's format lanes. Source-equivalent macOS CMake
  Release passed **86/86 profiles, 7,790 assertions**, and the unpinned aggregate
  passed **7,620 assertions**. The difference is the two selector guards
  repeated in each isolated process. Invalid and out-of-range IDs were rejected;
  each profile exercised at least 38 assertions. Receipts:
  `/private/tmp/offset-3193-reconstructed-release.json` and
  `/private/tmp/offset-3193-reconstructed-aggregate-release.json` (temporary).
  The sanitizer aggregate is assessed below; non-macOS rows remain open.
- The `reconstructed-parabola` selector subsequently passed **86/86 isolated
  profiles and 7,790 assertions** under the same source-equivalent macOS
  Debug ASan/UBSan settings and bounds as the seam run. Requested, passed and
  result IDs match 0-85, the test-binary hash remained unchanged, and all 86
  logs were free of sanitizer diagnostics. Temporary receipt and logs:
  `/private/tmp/offset-3193-reconstructed-asan.json` and
  `/private/tmp/offset-3193-reconstructed-asan-logs`. The aggregate is recorded
  below; multi-case behavior, leak detection and other platforms remain open.
- The unpinned reconstructed-parabola aggregate subsequently passed in one
  source-equivalent macOS Debug ASan/UBSan test process with **7,620 assertions**
  in 311.625 seconds, using the same sanitizer options and 30-second test-only
  worker wait, with a 900-second test-only case bound. The retained log has no
  sanitizer diagnostic; receipt and log:
  `/private/tmp/offset-3193-reconstructed-aggregate-asan.json` and
  `/private/tmp/offset-3193-reconstructed-aggregate-asan-logs` (temporary).
  The prior 300-second timeout remains historical evidence; this result does
  not qualify multi-case order, leak detection or non-macOS behavior.
- Test-only commit `03d32a2ec` adds the `beyond-cusp` selector over the 144
  existing nested combinations, retaining their format loops. Source-equivalent
  macOS CMake Release passed **144/144 profiles, 13,596 assertions**, and the
  unpinned aggregate passed **13,024 assertions**; the difference is four
  per-process setup/count assertions repeated in isolated profiles. Invalid and
  out-of-range IDs were rejected, and each profile exercised at least 89
  assertions. Receipts: `/private/tmp/offset-3193-cusp-release.json` and
  `/private/tmp/offset-3193-cusp-aggregate-release.json` (temporary). This is
  not sanitizer, leak-detection or non-macOS evidence.
- The `beyond-cusp` selector subsequently passed **144/144 isolated profiles
  and 13,596 assertions** under the same source-equivalent macOS Debug
  ASan/UBSan settings and bounds as the seam run. Requested, passed and result
  IDs match 0-143, the test-binary hash remained unchanged, and all 144 logs
  were free of sanitizer diagnostics. Temporary receipt and logs:
  `/private/tmp/offset-3193-cusp-asan.json` and
  `/private/tmp/offset-3193-cusp-asan-logs`. The aggregate is recorded below;
  multi-case behavior, leak detection and other platforms remain open.
- The unpinned beyond-cusp aggregate subsequently passed in one
  source-equivalent macOS Debug ASan/UBSan test process with **13,024 assertions**
  in 495.552 seconds, using the same sanitizer options and 30-second test-only
  worker wait, with a 900-second test-only case bound. The retained log has no
  sanitizer diagnostic; temporary receipt and log:
  `/private/tmp/offset-3193-cusp-aggregate-asan.json` and
  `/private/tmp/offset-3193-cusp-aggregate-asan-logs`. The prior 300-second
  timeout remains historical evidence; multi-case order, leak detection and
  non-macOS behavior remain open.
- Test-only commit `b93601b3b` adds the `hyperbola` selector for 20
  branch/orientation/format groups while retaining the other Catch generators.
  With both high-origin environment flags unset, source-equivalent macOS CMake
  Release passed **20/20 profiles and 14,856 assertions**; the unpinned
  aggregate passed the same **14,856 assertions**. Invalid and out-of-range
  IDs were rejected. Receipts: `/private/tmp/offset-3193-hyperbola-release.json`
  and `/private/tmp/offset-3193-hyperbola-aggregate-release.json` (temporary).
  The sanitizer aggregate is assessed below; non-macOS rows remain open.
- The default `hyperbola` selector subsequently passed **20/20 isolated
  groups and 14,856 assertions** under the same source-equivalent macOS Debug
  ASan/UBSan settings and bounds as the seam run. Both high-origin flags were
  unset; requested, passed and result IDs match 0-19, the test-binary hash
  remained unchanged, and all 20 logs were free of sanitizer diagnostics.
  Temporary receipt and logs: `/private/tmp/offset-3193-hyperbola-asan.json`
  and `/private/tmp/offset-3193-hyperbola-asan-logs`. The aggregate is recorded
  below; multi-case behavior, leak detection and other platforms remain open.
- The unpinned default hyperbola aggregate subsequently passed in one
  source-equivalent macOS Debug ASan/UBSan test process with **14,856 assertions**
  in 308.937 seconds, with both high-origin flags unset, the same sanitizer
  options and 30-second test-only worker wait, and a 900-second test-only case
  bound. The retained log has no sanitizer diagnostic; receipt and log:
  `/private/tmp/offset-3193-hyperbola-aggregate-asan.json` and
  `/private/tmp/offset-3193-hyperbola-aggregate-asan-logs` (temporary). The
  prior 300-second timeout remains historical evidence; multi-case order,
  leak detection and non-macOS behavior remain open.
- The same hyperbola selector passed **20/20 profiles and 4,952 assertions**
  with `LC_OFFSET_HYPERBOLA_HIGH_ORIGIN=1` and the very-high flag unset; it
  passed **20/20 and 7,608 assertions** with
  `LC_OFFSET_HYPERBOLA_VERY_HIGH_ORIGIN=1` and the high flag unset. Both used
  the same source-equivalent macOS Release build and test-only 30-second worker
  wait. Temporary manifests: `/private/tmp/offset-3193-hyperbola-high-release.json`
  and `/private/tmp/offset-3193-hyperbola-very-high-release.json`. These are
  isolated Release profiles, not aggregate, sanitizer or non-macOS evidence.
- The hyperbola high-origin mode subsequently passed **20/20 isolated groups
  and 4,952 assertions** under the same source-equivalent macOS Debug ASan/UBSan
  settings and bounds as the seam run. Its manifest records
  `LC_OFFSET_HYPERBOLA_HIGH_ORIGIN=1` and the very-high flag unset; IDs 0-19
  are complete, the binary hash was unchanged, and all 20 logs were free of
  sanitizer diagnostics. Temporary receipt and logs:
  `/private/tmp/offset-3193-hyperbola-high-asan.json` and
  `/private/tmp/offset-3193-hyperbola-high-asan-logs`. This does not qualify
  aggregate, shared-process, leak-detection or non-macOS coverage.
- The hyperbola very-high-origin mode subsequently passed **20/20 isolated
  groups and 7,608 assertions** under the same source-equivalent macOS Debug
  ASan/UBSan settings and bounds as the seam run. Its manifest records
  `LC_OFFSET_HYPERBOLA_VERY_HIGH_ORIGIN=1` and the high flag unset; IDs 0-19
  are complete, the binary hash was unchanged, and all 20 logs were free of
  sanitizer diagnostics. Temporary receipt and logs:
  `/private/tmp/offset-3193-hyperbola-very-high-asan.json` and
  `/private/tmp/offset-3193-hyperbola-very-high-asan-logs`. Aggregate,
  shared-process, leak-detection and non-macOS coverage remain open.
- Test-only commit `63632a8d1` adds the `high-degree-spline` selector for 45
  degree/multiplicity/format groups, retaining transform, distance, knot and
  weight variants. Source-equivalent macOS CMake Release passed **45/45
  profiles and 27,312 assertions**; the unpinned aggregate passed the same
  **27,312 assertions**. Invalid and out-of-range IDs were rejected. Temporary
  receipts: `/private/tmp/offset-3193-high-degree-release.json` and
  `/private/tmp/offset-3193-high-degree-aggregate-release.json`. Aggregate
  sanitizer, shared-process ordering and non-macOS rows remain open.
- The `high-degree-spline` selector subsequently passed **45/45 isolated
  groups and 27,312 assertions** under the same source-equivalent macOS Debug
  ASan/UBSan settings and bounds as the seam run. Requested, passed and result
  IDs match 0-44, the test-binary hash remained unchanged, and all 45 logs
  were free of sanitizer diagnostics. Temporary receipt and logs:
  `/private/tmp/offset-3193-high-degree-asan.json` and
  `/private/tmp/offset-3193-high-degree-asan-logs`. The aggregate is recorded
  below; multi-case behavior, leak detection and other platforms remain open.
- The unpinned high-degree spline aggregate subsequently passed in one
  source-equivalent macOS Debug ASan/UBSan test process with **27,312 assertions**
  in 547.489 seconds, using the same sanitizer options and 30-second test-only
  worker wait, with a 900-second test-only case bound. The retained log has no
  sanitizer diagnostic; temporary receipt and log:
  `/private/tmp/offset-3193-high-degree-aggregate-asan.json` and
  `/private/tmp/offset-3193-high-degree-aggregate-asan-logs`. The prior
  300-second timeout remains historical evidence; multi-case order, leak
  detection and non-macOS behavior remain open.
- The six formerly timed-out cases and the two intermittently failing polyline
  cases subsequently passed together in **declaration order: 115,095 assertions
  / 8 cases** on the source-equivalent macOS Debug ASan/UBSan build, with the
  same options and 30-second test-only worker wait. All profile/reproduction
  pins and hyperbola high-origin flags were unset; Catch used seed 3193,
  stop-on-first-failure and a 5,400-second test-only process bound. The report
  contains the expected 38 seam, 240 hyperbola, 360 spline, 95 convex and 60
  concave generator iterations, plus the three non-generator cases; its
  assertion count equals the eight individual-case totals. The test and worker
  hashes match the seam receipt; report and output contain no sanitizer
  diagnostic. Temporary artifacts:
  `/private/tmp/offset-3193-trim-eight-decl-report.txt` and
  `/private/tmp/offset-3193-trim-eight-decl-output.log`. This does not erase
  the earlier intermittent failures or qualify random order, the other 96
  cases, leak detection or other platforms.
- The same eight affected cases subsequently passed together in **random order
  with seed 3193: 115,095 assertions / 8 cases**, with the same source-equivalent
  macOS Debug ASan/UBSan binary, options, unset pins and test-only bounds as the
  declaration-order run. The report contains all expected generator iteration
  counts and the same assertion total; the test and worker hashes match, and
  neither retained output contains sanitizer diagnostics. Temporary artifacts:
  `/private/tmp/offset-3193-trim-eight-rand-report.txt` and
  `/private/tmp/offset-3193-trim-eight-rand-output.log`. These two orderings
  do not erase the intermittent failures or qualify the other 96 cases, leak
  detection or non-macOS behavior.
- The full `[lc-offsetcurve][trim-action]` selector subsequently passed in
  **declaration order: 594,788 assertions / 104 cases** on the same
  source-equivalent macOS Debug ASan/UBSan binary and options, with all profile
  and reproduction pins unset, a 30-second test-only worker wait, seed 3193,
  stop-on-first-failure and an eight-hour test-only process bound. All 104
  discovered case names appear in the duration report; eight additional names
  are nested sections, not extra cases. The test and worker hashes match the
  seam receipt, and neither retained output contains sanitizer diagnostics.
  Temporary artifacts: `/private/tmp/offset-3193-trim-full-decl-report.txt` and
  `/private/tmp/offset-3193-trim-full-decl-output.log`. This does not erase the
  earlier intermittent failures or alone qualify random order, leak detection,
  other platforms or visible acceptance.
- The same full selector passed in **random order, seed 3193: 594,788
  assertions / 104 cases**, with the same source-equivalent macOS Debug
  ASan/UBSan binary, `ASAN_OPTIONS=detect_leaks=0:quarantine_size_mb=16:thread_local_quarantine_size_kb=256:malloc_context_size=5` and
  `UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1`, unset
  `LC_OFFSET_TRIM_*` pins and both hyperbola high-origin flags, a 30-second
  test-only worker wait, stop-on-first-failure and eight-hour test-only
  process bound. Discovery found 104 unique case names and every one appears
  in the report; eight additional duration labels are nested sections. The
  periodic-spline, tangent, seam, hyperbola, high-degree spline, convex,
  concave and high-origin ellipse counts are respectively 1,080, 1,188, 38,
  240, 360, 95, 60 and 52. The test and worker SHA-256 hashes remained
  `070a3128c904c57a276bce9623d60ffd9cd62c87593edad52e5a10c614e5d126`
  and `50a0140d656600d0e844b0251d9fac3d82045f7dd969aff0550c1411dd3e3eb2`;
  neither log contains sanitizer diagnostics. Temporary artifacts:
  `/private/tmp/offset-3193-trim-full-rand-report.txt` and
  `/private/tmp/offset-3193-trim-full-rand-output.log`. A separate Release
  build and CTest run overlapped part of this run. Leak detection was disabled;
  the earlier intermittent failures, other platforms and visible acceptance
  remain open.
- Test-only commit `ddad0c653` makes profile timeouts use the case runner's
  process-group cleanup and records test-binary SHA-256, change detection,
  bounds and hyperbola mode in new manifests. Three focused Python tests and
  a real reconstructed-parabola profile passed on macOS. The process-group
  test is POSIX-only; it does not qualify Windows cleanup. Existing
  receipts, including the in-flight periodic run, predate this manifest format
  and must not be attributed its additional guarantees.
- Test-only commit `1259e2499` strengthens the cleanup check with a child-started
  marker before verifying that the timed-out descendant cannot finish. All
  three focused Python tests passed again on macOS; Windows remains unqualified.
- Test-only commit `6717ab3fa` streams the binary digest in 1 MiB blocks so a
  large sanitizer executable is not loaded into memory just to hash it. Four
  focused Python tests and a real Release profile smoke passed on macOS.
- Test-runner commit `1dd730e2a` handles a process group disappearing between
  timeout detection and POSIX `killpg`, still reaping the process and retaining
  the timeout output. Its mocked race regression failed before the fix and the
  focused suite passed **5/5** afterward, including real descendant cleanup; an
  `arc` profile-0 smoke passed **223 assertions** using the source-equivalent
  macOS Release binary. Temporary smoke receipt:
  `/private/tmp/offset-3193-racefix-smoke.json`. This changes developer test
  infrastructure only; Windows process-tree cleanup remains unqualified.

## Smallest Safe Fix

Start with **no production diff**. For a failed row: pin a reproducible case,
add one failing regression, patch the existing owner, and rerun focused plus
adjacent gates. Reuse source adapters, worker preparation, undo and codecs.
No second picker, new schema, per-family UI classes or general cleanup. Touch
both build registrations only if the source list changes.

Test and commit each product/test slice; then update this plan with its SHA,
commands/results, limitations and next ready row. Record receipt source and
fixture identity, tool/platform, exact case or profile IDs and durable artifact
links. Reuse a receipt only when its affected code, tests, inputs and environment
are demonstrably equivalent. Batch pushes where practical so required CI can
finish. Close only when the named gates pass and no offset P1/P2 remains;
missing tools, policy skips and blocked rows are not passes.

### 5.4 Historical Candidate Evidence

The [pinned detailed roadmap and ledger][history] preserves the specifications,
variant matrices and receipts without a second active plan. Local access:
`git show 6a5e702ec643173a715b6f39a4d33169b1b5b90e:docs/plan_offset_curve_2961.md`.
Use §§3-5 for contracts and registered gates, §662 for the family matrix,
§§2018-2026 for Trim isolation, and §§2034-2052 for package, ODA, picker and CI
receipts. Historic scheduling and pending-state prose are superseded here.
See [validation index](offset_curve_2961_validation.md) and
[interactive record](offset_curve_interactive_smoke.md).

[history]: https://github.com/LibreCAD/LibreCAD/blob/6a5e702ec643173a715b6f39a4d33169b1b5b90e/docs/plan_offset_curve_2961.md

## Preserved H6 Refusal Inventory

Used by the developer validation runner; not a new implementation phase.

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
