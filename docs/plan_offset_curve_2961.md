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

Updated 2026-12-01. [Issue #2961][issue] · [Draft PR #3193][pr]

Issue #2961 asks for an ellipse offset that can be edited without exposing a
large set of spline control points. The PR adds that editing model, broadens
geometric Offset and typed source support, and preserves an ordinary drawing
entity when a result cannot remain editable. The coverage map below describes
the product as implemented. The numbered gates track the remaining work.

| Snapshot | Verified revision | Role |
| --- | --- | --- |
| Draft PR #3193, before rebase | `00a316a7b` (parent `e9f34e45b`) | Head confirmed through GitHub immediately before rebase; base was `b7bd6b692804bb657b050c6a5652a231d3b566b6`. |
| Rebased code candidate, local | `52825ab20` (parent `acbc4167f`) | Rebased with `--rebase-merges` onto the freshly fetched master `47c51369c0aa9debbb0e3ebed14825c8395fd8fd`. Local verification is complete; force-with-lease publication is pending. |
| Draft PR #3193, rebased code published | `474a6124d` (parent `52825ab20`) | First published code head after the rebase; the following plan-only commits update its ledger. |
| S2.a/S2.b packet entry PR head | `04fe0a79e9f46c88454afac441010d109eeeeed3` (parent `b4a87807c96921d98f432b6d79c38b34f1d40d81`) | Plan-only update added the per-commit ledger rule. This is the implementation packet's entry head. |
| S2.a/S2.b implementation head | `9c57e4383d0b63e44d49cca897e78b8597cb554a` (parent `04fe0a79e9f46c88454afac441010d109eeeeed3`) | Pushed display component fix and regressions; scoped sanitizer evidence is recorded below. |
| S2.c packet entry PR head | `3a048f888bb39ce43c456824d934aeaafbe1eea6` (parent `9c57e4383d0b63e44d49cca897e78b8597cb554a`) | Plan-only update recorded the S2.a/S2.b SHA, removed those completed packets from the work register, and detailed R12 export acceptance. |
| Latest PR #3193 head | `50574a31fbfa8d6f298a70d32bc2d5f3f6042e0e` (parent `3a048f888bb39ce43c456824d934aeaafbe1eea6`) | Pushed S2.c implementation and R12 regressions. Scoped overlay evidence is summarized below; exact-head CI and final-candidate validation remain pending. |
| Pre-rebase backup ref | `00a316a7b40cc11627798c28fbb931d72c5a12fd` | Preserved locally as `codex/offset-2961-pre-rebase-00a316a7` for SHA mapping and rollback. |
| Desktop worktree | `5741be24282fcb47ea920fad24f45653fa75dea1` | Ancestor of the PR head. Its local remote-tracking branch is at the intermediate `8e2b74571`; do not use it as the implementation checkout. |
| GitHub master | `47c51369c0aa9debbb0e3ebed14825c8395fd8fd` | Freshly fetched from GitHub on 2026-12-01 for this rebase. |
| Local upstream merge | `e447e5fa5906408edbec680d0a699e158ffa757b` | Earlier unpushed merge against `b9ccc928d`. Scoped tests remain evidence for that snapshot. |

GitHub reported the draft as conflicted against the old base. Rebase onto the
freshly fetched master is complete and published. F1.a, F1.b and F1.c are
recorded below; exact-head validation and review remain open. The standalone
source copy under `/private/tmp/offset-3193-current` has mixed revisions; its
sibling source files are unsuitable as a build baseline. Use the clean checkout
of the latest PR branch for new implementation. Keep the [design
ledger][history], [validation index][validation] and earlier receipts for
completed work.

The machine-readable validation inventory is preserved in the separate
[inventory fixture][inventory]. The local inventory runner defaults to this
fixture, and qualification runs can pin it through
`LC_OFFSET_ROADMAP_SNAPSHOT`. The identity test passes with this fixture.

## Feature coverage at the PR head

### Source families and expected outputs

`LC_OffsetSourceGeometry::SupportedKinds` lists nine typed sources. The standard
Offset action promotes eligible top-level ellipse results and can repeat an
existing native offset. New offsets from the other ordinary source families
remain ordinary geometry. Typed source replacement, native regeneration and
file admission can use eligible definitions from all nine kinds. Generation
can return ordinary branches, an empty result, or a refusal, depending on the
geometry. Native editability requires an admitted, representable cache.

| Source kind | Geometry and existing coverage to retain | Rows to check when affected |
| --- | --- | --- |
| Ellipse | Full ellipse and bounded elliptic arc, on both sides, with direction, endpoint, through-point, cusp and region cases. | Issue #2961 acceptance, D0 grips, closed result from an open arc, high-origin thin reversed arc, full-interval DWG and cache admission. |
| Spline (`RS_Spline`) | Polynomial and rational nets, repeated knots, periodic seams and high-degree working examples. Source profile 44 covers the rational degree-6 Trim case. | Changed knot versus bit-identical no-op, closed and periodic geometry, one-sided limits, high-origin frames and fit data accompanying an explicit net. |
| Spline Points (`LC_SplinePoints`) | Fit and control modes, tangent constraints, repeated fit points and bounded rejection of ill-conditioned chords. | Fit-only, control-only and mixed input, branch provenance, accepted edits, fallback, and persistence after transformations. |
| Parabola | Bounded analytic, four-point reconstruction and endpoint-tangent sources. | Asymmetric ranges, endpoint/curvature boundaries and small-scale high-origin input with its expected promotion or refusal. |
| Bounded hyperbola | Finite branch and interval, including asymmetric and cusp-boundary cases. Profile 19 covers high-origin Trim. | Both branches and orientations where supported, cusp boundary, translation/scale, plain fragments and unbounded-source refusal. |
| Line | Bounded segment with an exact straight locus. | Both sides, endpoint order, zero-length refusal, attributes and an independent LINE control through reopen. |
| Arc | Bounded circular arc with analytic offset radius and directed sweep. | Reversed and partial arcs, endpoint and radius-collapse behavior, plain versus native outcome for the operation. |
| Circle | Closed circular source with analytic radius change. | Inward collapse, outward radius, seam independence and legacy ordinary Offset behavior. |
| Polyline | Open or closed chains of line and arc segments, including mixed bulges and region routing. | Chain order, join type, reversal, seam placement, concave and crossing regions, offset component counts and plain/empty outcomes. |

Start with `offset worker source codecs preserve all typed source families`
in `librecad_offset_worker_request_tests` and `Worker client joins typed source
generation for every modeled source family` in `librecad_offset_worker_client_tests`.
Use the relevant geometry cases in `librecad/src/lib/offset_worker/tests/lc_offsetworkerkernel_tests.cpp`
for branch and cache decisions. Compare endpoints, sidedness, orientation,
components and shape using an analytic evaluator for primitives and conics, an
independent spline evaluator and one-sided limits for knots, and boundary
membership for polyline regions. Include ordinary, reversed, high-origin and
scaled witnesses where the operation or changed code makes them meaningful.

### Product workflows and qualification gaps

| Workflow | Implemented behavior and code/test entry | Remaining evidence or decision |
| --- | --- | --- |
| Create and repeat | `LC_ActionModifyOffset`, `RS_Modification::prepareOffsetSourceImpl` and `lc_offsetcurveagain.cpp`. Fixed or mouse distance, side, copy series, keep/remove original, layer policy and eligible native adoption. `librecad_offset_creation_action_tests` covers the option and commit path. | §4 runs the option in standard and compact controls, shows the ellipse-specific native outcome, and records preview/commit parity, one-step undo/redo, ordinary fallback and a representative mixed batch. |
| Distance, grips, snaps and transforms | `lc_offsetcurvegrips.cpp`, `lc_offsetcurvesnaps.cpp`, `lc_offsetcurvetransform.cpp` and `librecad_offset_grip_tests`. Native grips follow displayed geometry, including reversed caches and visible corners. `LC_OffsetCurve::prepareThrough` covers the through-point edit path. | §4 resolves D0 placement and checks no-op, refusal and a successful edit on a real viewport. §§2–3 address spline-source geometry where transforms and knot edits can change the underlying locus. |
| Properties and source choice | `librecad_offset_properties_dialog_tests` and `librecad_offset_properties_sheet_tests`. Source family selection/highlight, staged single and batch edits, and acceptance or refusal with undo behavior. | §4 checks placeholders, keyboard/compact layout, drawing selection, representative family changes and rollback in the packaged app. |
| Restore Original | `lc_action_offsetcurve_restoreoriginal.cpp` and its registered tests. Restores a fresh entity from the embedded source with an independent undoable insertion. | §4 records restored type, location, attributes and undo/redo followed by Save As and reopen. |
| Trim and Trim Two | `librecad_offset_trim_tests` for actions and `librecad_offset_source_persistence_tests` for typed sources and saved fragments. Both-operand profiles 19 and 44 are already implemented. | §4 dispositions the old intermittent results and checks plain fragments and atomic undo in the packaged app. §5 reruns invalidated or required candidate rows. |
| Render and derived operations | `lc_offsetcurve_cached_dispatch_tests.cpp` exercises painter paths, pattern and hatch use of displayed geometry. Output can remain usable as ordinary geometry without an editable definition. | §3 fixes ordinary spline break/seam behavior. §§4–5 compare actual viewport and exported geometry after changes to shared rendering or cache paths. |
| File and worker interoperability | The app saves supported native carriers when admitted, and ordinary geometry otherwise. The focused source persistence test target, worker request/result/client targets, and independent fixture corpus cover different layers. | §1 covers cross-platform cache selection. §2 covers mixed fit data and persistence. §§4–5 check independent readers, relocation and installed runtime. |

Do not infer feature coverage from worker capability alone. For a changed row,
record the source kind and variant, user entry point, mode, expected native or
ordinary output, geometry checks, attribute and undo outcomes, and reopen
result. Record refusal as an expected outcome only when the documented contract
calls for it.

## Completion by commit

**Current closeout completion: 11.1% (7/63 milestones; 2/21 gates).** This
measures the remaining closeout scope, not completed feature work or time
remaining. The milestone checklist below subdivides each of the 21 existing
gates into three equally weighted binary outcomes. Count
one milestone when its entire exit condition has durable evidence for the
candidate. Overall completion is `100 × completed milestones / 63`,
rounded to one decimal place. A section percentage uses its own milestone
count; §2 is the sum of §§2.1–2.3. The overall total counts each milestone once.
A gate closes only when all three of its milestones and its detailed acceptance
criteria in §§1–5 are satisfied. Credit each gate's `.c` milestone only after
its own stated outcome and any remaining detailed acceptance criteria for that
gate have been met. This makes 63/63 equivalent to all 21 gates closed while
allowing `.a` and `.b` to be earned independently. Gate completion remains a separate
readiness signal, and one completed milestone gives 1.6% overall.

This is a measurement change from 21 equal binary gates to 63 equal milestones,
effective 2026-12-01. It does not change the underlying 21-gate scope. The
baseline below starts at 0/63 because the earlier receipts and prototype fixes
are inputs to the newly defined closeout milestones, rather than completed
durable outcomes for those milestones. The previously recorded 0/21 snapshots
remain under their original measure. Do not infer historical milestone counts.

| Plan / sub-plan | Completed / total | Completion | Gate definition |
| --- | ---: | ---: | --- |
| 1. Cache admission | 0/9 | 0.0% | Gates C1–C3 in §1. |
| 2. Fit-source preservation and editing | 0/24 | 0.0% | Sum of §§2.1–2.3; do not count again in the overall total. |
| 2.1 Authority and unchanged files | 0/9 | 0.0% | Gates A1–A3 in §2.1. |
| 2.2 Edits and provenance | 0/9 | 0.0% | Gates E1–E3 in §2.2. |
| 2.3 Persistence and cross-platform | 0/6 | 0.0% | Gates P1–P2 in §2.3. |
| 3. Other spline correctness | 4/9 | 44.4% | Gates S1–S3 in §3. |
| 4. Acceptance and disposition | 0/12 | 0.0% | Gates U1–U4 in §4. |
| 5. Final candidate and review | 3/9 | 33.3% | Gates F1–F3 in §5. |
| **Overall closeout** | **7/63** | **11.1%** | Sum of §1, §§2.1–2.3 and §§3–5. |

The latest recorded CI and persistence profiles cover `f5c11e8a1`. Commit
`bb8c08945` adds changed-open-knot validation. Its focused ASan/UBSan run passed
39 assertions in the new case and 1,193 assertions across 35
`[RS_Spline]` cases, with leak detection disabled. S2.a–S2.c now close display
component and R12 discontinuity handling. The scoped e447 ASan/UBSan overlay
copied the changed spline source/header/tests and DXF filter plus R12 round-trip
tests. Its target build passed; `[RS_Spline]` passed 1,311 assertions in 37
cases and `[curve-offset][d1][persistence][r12]` passed 2,919 assertions in 7
cases. This includes acceptance at exactly 32,767 vertices, refusal at 32,768,
discontinuous-spline refusal, and byte-preservation after an earlier LINE was
staged. Leak detection was disabled. Earlier S2.a/S2.b adjacent results remain
in their commit row; this is scoped evidence, not a whole-head build. The full
worker-kernel selection has no usable completed result. Wrapped-closed knot
behavior and historical Trim disposition remain open. Exact-head CI and final
candidate validation remain pending.

| Historical commit snapshot, 21-gate measure | 1 | 2.1 | 2.2 | 2.3 | 2 total | 3 | 4 | 5 | Overall |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `f5c11e8a1` — pushed PR head | 0% | 0% | 0% | 0% | 0% | 0% | 0% | 0% | **0% (0/21)** |
| `c8e942c33` — earlier local merge, unpushed | 0% | 0% | 0% | 0% | 0% | 0% | 0% | 0% | **0% (0/21)** |
| `245a309ce` — local painter-test fix, unpushed | 0% | 0% | 0% | 0% | 0% | 0% | 0% | 0% | **0% (0/21)** |
| `e447e5fa5` — prepared local merge, unpushed | 0% | 0% | 0% | 0% | 0% | 0% | 0% | 0% | **0% (0/21)** |

| Milestone-measure snapshot | 1 | 2.1 | 2.2 | 2.3 | 2 total | 3 | 4 | 5 | Overall | Completed milestone and evidence |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| `f5c11e8a1` — starting PR baseline | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 0/9 (0.0%) | 0/12 (0.0%) | 0/9 (0.0%) | **0/63 (0.0%)** | Starting denominator for the new milestone measure. |
| `bb8c08945` / `f5c11e8a1` — pushed | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 1/9 (11.1%) | 0/12 (0.0%) | 0/9 (0.0%) | **1/63 (1.6%)** | S1.a. `Changed open knot edits validate atomically and invalidate fit data`: 39 assertions passed. Full `[RS_Spline]`: 1,193 assertions in 35 cases passed. Scoped ASan/UBSan build, leak detection disabled. |
| `e9f34e45b` / `bb8c08945` — pushed | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 1/9 (11.1%) | 0/12 (0.0%) | 0/9 (0.0%) | **1/63 (1.6%)** | No milestone change. Expanded the milestone ledger and sub-plans, added the durable refusal-inventory fixture, and pointed default inventory runners at it. Verification: 94 inventory, 23 suite-worker and 5 roadmap-parser tests passed. |
| `00a316a7b` / `e9f34e45b` — pushed | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 1/9 (11.1%) | 0/12 (0.0%) | 0/9 (0.0%) | **1/63 (1.6%)** | No milestone change. Added commit-sized spline sub-plans and clarified that each accepted commit carries its updated percentage. |
| `52825ab20` / `47c51369c` — local rebase candidate | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 1/9 (11.1%) | 0/12 (0.0%) | 2/9 (22.2%) | **3/63 (4.8%)** | F1.a and F1.b. Fetched and recorded both heads; rebase completed with merge topology preserved. The range-diff matched all 4,764 non-merge commits; 14 SHAs were rewritten with matching patches. Fifteen first-parent merges matched in order; one merge SHA changed. Ancestry, worktree and feature diff checks passed. See the [rebase map](offset_curve_2961_rebase_map.txt). The candidate was then published as `474a6124d`. |
| `474a6124d` / `47c51369c` — pushed rebased candidate | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 1/9 (11.1%) | 0/12 (0.0%) | 3/9 (33.3%) | **4/63 (6.3%)** | F1.a, F1.b and F1.c; gate F1 is closed. GitHub confirmed head `474a6124dd80ff5ce75a6849ef56abe902743598`, base `47c51369c0aa9debbb0e3ebed14825c8395fd8fd`, open/draft and mergeable. Mapping is recorded; exact-head CI is pending. |
| `3f701e5fe` / `474a6124d` — pushed plan update | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 1/9 (11.1%) | 0/12 (0.0%) | 3/9 (33.3%) | **4/63 (6.3%)** | No milestone change. Recorded publication of the rebased candidate and closed F1.c. Exact-head CI and final-candidate validation remain open. |
| `b4a87807c` / `3f701e5fe` — pushed plan update | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 1/9 (11.1%) | 0/12 (0.0%) | 3/9 (33.3%) | **4/63 (6.3%)** | No milestone change. Added 28 ordered implementation packets, S2 display break contract and witnesses, and a complete per-commit progress template. `git diff --check` passed; no tests run for this plan-only change. |
| `04fe0a79e9f46c88454afac441010d109eeeeed3` / `b4a87807c96921d98f432b6d79c38b34f1d40d81` — pushed plan update | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 1/9 (11.1%) | 0/12 (0.0%) | 3/9 (33.3%) | **4/63 (6.3%)** | No milestone change. Added the full progress-after-every-commit rule and template. This is the S2.a/S2.b entry head. |
| `9c57e4383d0b63e44d49cca897e78b8597cb554a` / `04fe0a79e9f46c88454afac441010d109eeeeed3` — pushed | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 3/9 (33.3%) | 0/12 (0.0%) | 3/9 (33.3%) | **6/63 (9.5%)** | Completed S2.a and S2.b. Scoped e447 ASan/UBSan overlay: `[display-break]` 178 assertions/2 cases and `[RS_Spline]` 1,371/37 passed; `[lc-offsetcurve][types]` 49,675 assertions/49 cases/1 existing skip; `[curve-offset][entity]` 2,028/9; focused worker cache case 150/1. Leak detection disabled; exact-head CI pending. |
| `3a048f888bb39ce43c456824d934aeaafbe1eea6` / `9c57e4383d0b63e44d49cca897e78b8597cb554a` — pushed | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 3/9 (33.3%) | 0/12 (0.0%) | 3/9 (33.3%) | **6/63 (9.5%)** | No milestone change. Recorded the full S2.a/S2.b implementation SHA and made the remaining-packet register current; no tests run for this documentation-only commit. Reuses the S2 sanitizer evidence recorded for `9c57e4383d0b63e44d49cca897e78b8597cb554a`. |
| `50574a31fbfa8d6f298a70d32bc2d5f3f6042e0e` / `3a048f888bb39ce43c456824d934aeaafbe1eea6` — pushed | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 4/9 (44.4%) | 0/12 (0.0%) | 3/9 (33.3%) | **7/63 (11.1%)** | Completed S2.c and closed gate S2. Scoped e447 ASan/UBSan overlay target build passed; `[RS_Spline]` 1,311/37 and `[curve-offset][d1][persistence][r12]` 2,919/7 passed. Exact 32,767 accepted, 32,768 refused, discontinuous R12 refused; existing destination preserved after staging an earlier LINE. Commit body records full 7/63 progress line; leak detection disabled; exact-head CI pending. |
| `937da96cb0141ff23083f1d9257c085c656606cc` / `50574a31fbfa8d6f298a70d32bc2d5f3f6042e0e` — pushed | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 4/9 (44.4%) | 0/12 (0.0%) | 3/9 (33.3%) | **7/63 (11.1%)** | No milestone change. Reconciled the pushed S2.c SHA, refreshed completed/remaining packet lists, and sharpened the S1.b commit plan. Documentation-only commit; `git diff --check` passed; no tests run. |
| `{plan-only S1.b baseline update SHA; recorded in next plan edit}` / `937da96cb0141ff23083f1d9257c085c656606cc` — pushed | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 4/9 (44.4%) | 0/12 (0.0%) | 3/9 (33.3%) | **7/63 (11.1%)** | No milestone change. Added current-head `setKnot`/wrapping/validation findings and exact S1.b code, fixture, and transaction entry points; `git diff --check` passed; no tests run for this documentation-only update. |

**After every commit intended for the PR branch:** include a `Progress after this commit:` line
in the commit body naming completed, reopened or unchanged milestone IDs and
the updated percentages for every section, §2 total, overall milestones and
closed gates. Use the same denominator and rounding rule as the summary table;
report `x/21 (y%)` for closed gates, where `y = 100 × x / 21` rounded to one
decimal place. Identify the tested SHA, test command and result when evidence
changed. Assess any milestone affected or invalidated by the diff, then append
a snapshot even when counts do not change. Record each newly completed or
reopened ID with its durable evidence, command, result and tested SHA. Update
the summary table, headings and checklist. Each milestone remains open until
all of its exit condition passes.
If CI or human acceptance arrives after the commit, update that commit's row
and cite the result. Carry that credit into the current candidate only if the
relevant inputs and acceptance conditions remain valid. A later commit that invalidates evidence reopens the
affected milestone in its own snapshot. Preserve earlier snapshots as assessed
for their own SHAs.

A commit cannot include its own final SHA in the tree it creates. For any
commit, put its immediate progress line in the commit body. In the next commit,
add the prior commit's full SHA, parent, state (local or pushed), milestone
counts and evidence to this ledger. This applies to code, tests, fixtures,
configuration and plan-only commits. Do not omit a commit because its counts
did not change; progress is the durable state after each commit, not a reward
for code volume.

If a choice makes a milestone inapplicable, record the decision and replacement
acceptance or an explicit scope change, then update the denominator and
recalculate with the old denominator retained in the ledger. Do not award
completion merely because an approach was rejected. If the plan changes, record
the old and new denominator and assessment date. Temporary rebase replay
objects are not accepted commits. For rewritten commits retain the old-to-new
SHA mapping; mark individual snapshots `not assessed` where evidence is
missing instead of inventing percentages.

**Example:** if C1.a alone is completed, §1 is 1/9 (11.1%), overall is 1/63
(1.6%), and the gate total remains 0/21. An unrelated next commit still gets
a row showing the same counts. If that next commit invalidates C1.a's evidence,
reopen it and record 0/63 for the later commit.

Copy a ledger row after each commit intended for the PR branch. Replace all bracketed fields with
counts, calculated percentages and actual evidence. Record `none` when there is
no change in milestone status.

| Commit / parent and state | 1 | 2.1 | 2.2 | 2.3 | 2 total | 3 | 4 | 5 | Overall | Closed gates | Changed IDs and evidence |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| `{sha}` / `{parent}` (local or pushed) | {n}/9 ({percent}%) | {n}/9 ({percent}%) | {n}/9 ({percent}%) | {n}/6 ({percent}%) | {n}/24 ({percent}%) | {n}/9 ({percent}%) | {n}/12 ({percent}%) | {n}/9 ({percent}%) | {n}/63 ({percent}%) | {n}/21 ({percent}%) | {completed/reopened/unchanged IDs; durable evidence, command, tested SHA and result} |

Copy this complete progress line into every commit body, replacing every
placeholder even when it is unchanged:

```text
Progress after this commit: changed IDs = {completed/reopened/none}; §1 {n}/9 ({p}%); §2.1 {n}/9 ({p}%); §2.2 {n}/9 ({p}%); §2.3 {n}/6 ({p}%); §2 total {n}/24 ({p}%); §3 {n}/9 ({p}%); §4 {n}/12 ({p}%); §5 {n}/9 ({p}%); overall {n}/63 ({p}%); closed gates {n}/21 ({p}%); evidence: {tested SHA, command, result or unchanged}.
```

For a commit that changes no completion status, set `changed IDs = none` and
still copy the complete percentages and current denominator. A milestone can
be reopened by a later commit; record the resulting lower counts for that
commit instead of preserving a stale percentage.

The post-commit ledger lives in this plan. A commit cannot contain its own
final SHA or future CI results, so use its commit-body progress line
immediately and add its full SHA and evidence in the next plan edit. The
final-candidate gates use the actual final head, not an earlier passing head
or a locally prepared merge.

### Milestone checklist and commit boundaries

Each row maps to the corresponding gate in §§1–5. The three lettered items
are binary milestones. Items `.a` and `.b` can be credited independently.
Item `.c` also requires the remaining detailed gate criteria. Unchecked means open; the checkbox changes
only after the stated evidence is recorded against a commit or an attributable
decision. A decision or external acceptance received between commits is
associated with the SHA it evaluated and entered in that SHA's ledger row.
For code milestones, land the focused regression with the implementation
when the regression fails on the current head. Fixture preparation can be
credited when a milestone explicitly calls for a durable witness. Evidence
for a final-candidate milestone must name the final candidate SHA and reopens
if that SHA or its qualifying inputs change.

| Gate and parent condition | Three binary milestones |
| --- | --- |
| C1 — cache policy (§1 item 1) | ☐ **C1.a** Record an attributable choice of saved or regenerated authority and exact-fallback behavior. <br> ☐ **C1.b** Record the approved error metric, scale and numerical bound, or explicitly choose exact equality. <br> ☐ **C1.c** Record seam, topology, derivative and stale one-ULP behavior with examples for the chosen policy. |
| C2 — admission tests (§1 item 2) | ☐ **C2.a** Preserve the cross-platform witness or reproducible generator with field and hash expectations, and pass the signed-side cases under the chosen policy. <br> ☐ **C2.b** Pass transformed, fractional and high-origin cases in `librecad_offset_worker_kernel_tests`. <br> ☐ **C2.c** Pass policy-specific stale, altered, reordered and degenerate cases with their admission or fallback outcomes recorded. |
| C3 — implementation and platforms (§1 item 3) | ☐ **C3.a** Implement the approved rule or explicitly accept the existing exact rule, with focused kernel results. <br> ☐ **C3.b** Pass affected worker and format tests, including applicable schema compatibility and fallback cases. <br> ☐ **C3.c** Record macOS-authored input read, edit, undo/redo, save and reopen on Linux and Windows, with hashes, geometry and native/fallback outcomes. |
| A1 — authority contract (§2.1 bullet 1) | ☐ **A1.a** Identify authoritative net, knots, weights, fit points, tangents and parameters in an attributable decision. <br> ☐ **A1.b** Specify how ambiguity, stale data and unavailable fit edits are presented while retaining the file curve. <br> ☐ **A1.c** Record the accepted behavior for open, closed and periodic inputs and the distinction between field binding and geometric validity. |
| A2 — unchanged fit files (§2.1 bullet 2) | ☐ **A2.a** Preserve the mixed-quadratic witness and independent evaluator in reviewed test data or a durable generator, with recorded baseline mismatch. <br> ☐ **A2.b** Pass a regression for unchanged mixed DXF import, raw fields, independent locus and save/reopen on the selected authority contract. <br> ☐ **A2.c** Pass genuine-edit and stale-payload behavior plus supported DWG, closed/periodic, attributes and tangent-constrained round trips. |
| A3 — verifier (§2.1 bullet 3) | ☐ **A3.a** Specify verifier resource bounds, accepted inputs and atomic refusal. <br> ☐ **A3.b** Pass degeneracy, overflow, fractional, high-origin, tiny-curve and ambiguous-branch tests against independent expectations. <br> ☐ **A3.c** Qualify the selected verifier or equivalent policy with stale-data, resource-limit and unchanged-state refusal evidence. |
| E1 — fit-edit contract (§2.2 bullet 1) | ☐ **E1.a** Record supported editing operations and branch or explicit conversion behavior. <br> ☐ **E1.b** Record approved geometry and derivative tolerances, topology and conditioning limits. <br> ☐ **E1.c** Record unsatisfiable-edit feedback, atomicity and the selected implementation approach. |
| E2 — provenance and transforms (§2.2 bullet 2) | ☐ **E2.a** Implement or qualify authority binding across all fields, construction and direct mutation, with stale-data tests. <br> ☐ **E2.b** Pass move, rotation, nonuniform scale, shear and high-origin-to-small-frame transform cases with independent geometry checks. <br> ☐ **E2.c** Pass callback mutation, worker localization and undo/redo state checks without retaining stale authority. |
| E3 — edit transactions (§2.2 bullet 3) | ☐ **E3.a** Pass preview, commit, no-op, undo/redo and reopen for advertised edit modes, including add/move/remove where offered. <br> ☐ **E3.b** Pass refused and failed transaction/allocation cases with complete pre-edit state preserved. <br> ☐ **E3.c** Pass applicable resource-bound and fit-authoring cases, preserving the existing 4,096, 16,384 and 65,536 limits. |
| P1 — persistence design (§2.3 bullet 1) | ☐ **P1.a** Record the selected representation, request/carrier versioning and helper-compatibility behavior. <br> ☐ **P1.b** Pass request/result and affected file tests for supported schemas, tuple shapes and geometry-preserving fallback. <br> ☐ **P1.c** Pass helper-version mismatch, unknown/stale data and size-bound tests in the affected worker and format targets. |
| P2 — cross-platform fit data (§2.3 bullet 2) | ☐ **P2.a** Generate fresh fractional and high-origin macOS-authored inputs with hashes and source/version receipts. <br> ☐ **P2.b** Record Linux and Windows read, edit, undo/redo, source capture, generation and save/reopen outcomes. <br> ☐ **P2.c** Record independent locus and attribute comparisons, reader versions, tolerances and any accepted compatibility limitation. |
| S1 — knot and closed files (§3 bullet 1) | ☑ **S1.a** Specify changed-open knot semantics and pass no-op, invalid-input and atomic changed-open setter cases in `librecad_tests '[RS_Spline]'`. <br> ☐ **S1.b** Record wrapped-tail and closed-file policy, including ambiguous legacy representation and fallback. <br> ☐ **S1.c** Pass first/interior/tail edits and canonical/noncanonical DXF/DWG reopen checks with independently compared loci. |
| S2 — display and export (§3 bullet 2) | ☑ **S2.a** Specify break, seam and capacity behavior and preserve a gap witness plus continuous and genuine-seam controls. <br> ☑ **S2.b** Pass displayed-child and hit-test cases without false chords, including bounded 4,096/4,097-component behavior. <br> ☑ **S2.c** Pass R12 export or explicit failure tests, including the vertex cap, existing-output preservation and continuous/closed controls. |
| S3 — mirror (§3 bullet 3) | ☐ **S3.a** Record fixed-axis, derived-state and floating-point behavior, including no-op and exception expectations. <br> ☐ **S3.b** Pass the chosen mirror implementation with alias, signed-zero, rounded-away and nontrivial transformation tests. <br> ☐ **S3.c** Pass closed-fit, derived-type and applicable platform/floating-point checks with recorded build and results. |
| U1 — Trim disposition (§4 bullet 1) | ☐ **U1.a** Preserve a durable inventory of each original miss, diagnostic conditions and associated receipts. <br> ☐ **U1.b** Record an attributable disposition for every observation, with a regression and fix for any reproduced defect. <br> ☐ **U1.c** Run and record affected Release and sanitizer selections and unpinned inventories when a relevant path changes, or document why existing evidence applies. |
| U2 — D0 and interactive (§4 bullet 2) | ☐ **U2.a** Record the maintainer's D0 grip and snap decision. <br> ☐ **U2.b** Complete the final-candidate creation, repeat, source selection, property, grip, Restore and Trim action matrix with outcomes. <br> ☐ **U2.c** Preserve screenshots, app/worker hashes, DPR, undo/redo and native DXF/DWG and R12 reopen receipts for the walkthrough. |
| U3 — independent CAD (§4 bullet 3) | ☐ **U3.a** Prepare fresh candidate files and controls with corpus, input/output and helper hashes. <br> ☐ **U3.b** Record independent viewport and ODA Audit observations with reader versions and warnings. <br> ☐ **U3.c** Record AutoCAD open/AUDIT, geometry/attributes, Save As/reopen and LibreCAD readback results. |
| U4 — macOS package (§4 bullet 4) | ☐ **U4.a** Build the final-candidate package and record its source, OS, architecture and package/helper hashes. <br> ☐ **U4.b** Record the mounted-app runtime check and installed application launch on macOS 14.4. <br> ☐ **U4.c** Record an installed worker-backed edit and native save/reopen on macOS 14.4, including helper launch path and results. |
| F1 — rebase (§5 gate 1) | ☑ **F1.a** Fetch and record upstream and PR heads and record the method for mapping rewritten commits. <br> ☑ **F1.b** Complete the rebase, record the old-to-new mapping, confirm upstream ancestry and compare the feature diff and working tree with intended changes. <br> ☑ **F1.c** Publish the accepted candidate and record the PR head and base SHAs with the completed mapping. |
| F2 — validation (§5 gate 2) | ☐ **F2.a** Record final-SHA required CI job outcomes, including explicit trigger coverage and skips. <br> ☐ **F2.b** Audit final-SHA version/profile artifacts, assertions and worker relocation outcomes against the required matrix. <br> ☐ **F2.c** Record applicable focused spline, sanitizer, build and packaging evidence for the final candidate, including any accepted limitations. |
| F3 — review (§5 gate 3) | ☐ **F3.a** Publish the final behavior, scope and remaining dispositions in the PR description. <br> ☐ **F3.b** Obtain an attributable human review of the candidate. <br> ☐ **F3.c** Resolve blocking findings and record their disposition against the reviewed final SHA. |

The existing receipts for the six cache mismatches, mixed-spline witness, Trim
profiles, partial sanitizer checks and older candidate builds provide starting
evidence. They have been reviewed for this baseline and do not by themselves
satisfy the durable combined outcomes above. When a narrower receipt fully
satisfies an item, credit it only after its inputs and candidate applicability
are documented.

## Execution and gates

| Order | Deliverable | Entry / decision | Done when |
| --- | --- | --- | --- |
| 1 | Cache admission | Fidelity decision below | Chosen rule and cross-platform native round trips pass, or exact fallback remains explicitly accepted. |
| 2 | Fit-source preservation and edits | Editing and authority contract below | Unchanged file net survives; edits either meet that contract or refuse atomically. |
| 3 | Remaining spline correctness | Independent of cache decision where noted below | Setter and rendering/export cases have bounded, geometry-correct behavior. |
| 4 | Acceptance | Run independent operator work in parallel | Open observations are dispositioned and the required candidate walkthroughs are recorded. |
| 5 | Final PR | All required code and decisions available | Exact-head checks, artifacts and review are reconciled. |

### Implementation sequence by commit

| Slice | Entry condition and owner | Implementation and verification | Exit evidence |
| --- | --- | --- | --- |
| A. Fixtures and decisions | Implementer starts with the verified PR head. Maintainers decide the contracts below. | Reproduce the six cache downgrades and deterministic mixed-quadratic mismatch. Capture the changed-open knot and display-break witnesses for slice F in parallel. Record cache, fit authority/editing and D0 decisions independently. | Each witness records expected and observed behavior and can be rebuilt from a source fixture or generator. Credit each recorded decision only against its stated gate. |
| B. Cache admission | Cache decision recorded; implementer. | Add decision-specific kernel cases before changing `validateSourceCache`; implement the selected rule and run the focused worker/format selections in §1. | Case-by-case admission and fallback outcomes plus cross-platform reopen/edit/save receipts satisfy all three §1 items. |
| C. Unchanged fit geometry | Authority and unsupported-edit behavior recorded. The native fit-edit algorithm can follow in slice D. | Land the mixed-quadratic import/unchanged-export test with the correction. Preserve the file net and retained fit data, and expose only edit operations that honor the contract. | Raw net, independent locus and attributes survive unchanged DXF and supported DWG reopen. Test the specified behavior for pending or unavailable fit edits. |
| D. Fit edits and transformations | Slice C and the branch/provenance contract are available; implementer. | Add a bounded verifier and edit/transform handling in small reviewed commits, with atomic rejection and undo/redo tests. | The §2.1–§2.2 cases pass for all claimed modes, including resource and transaction failures. |
| E. Persistence and readers | Slice D's representation is settled; implementer plus platform operators. | Exercise worker requests and supported file versions with fresh authored inputs, then independently compare reopen results. | §2.3 receipts identify versions, hashes, reader outcomes and geometry/attribute comparisons. |
| F. Spline correctness | Implementer can start changed-open knots and display-break tests while policy decisions are pending. | Sequence changed-open knots, wrapped-closed persistence, display and R12, then mirror. Keep independent changes in separate commits. | Each §3 gate meets its full state, geometry and resource conditions. A partial knot fix leaves the combined knot/closed gate open. |
| G. Acceptance and final candidate | Relevant code and candidate are ready; maintainers and platform operators. | Run the acceptance matrix below, recheck upstream and candidate head, then collect exact-head CI, artifacts and review. | Each §4 item and all three §5 gates have dated, attributable results. |

### Commit-ready work packets

This register contains remaining implementation packets only; completed
packet evidence stays in the milestone ledger and section status. The gate
checklists remain the source of truth for acceptance. A packet is not complete
because its commit exists; close only the listed milestones whose full exit
conditions have passed. If a packet must span multiple commits, write the
progress line and ledger row for each commit, including commits that only add
a failing regression, fixture, decision record or platform receipt.

| Order / packet | Milestones | Entry condition and smallest useful commit | Exit evidence and boundary |
| --- | --- | --- | --- |
| 1. S1.b — wrapped-closed setter policy and behavior | S1.b | First characterize canonical/noncanonical nets and define stored-versus-logical indexing, wrapped-tail policy and legacy ambiguity. Then add the failing first/interior/tail, one-ULP, no-op and invalid-vector cases before changing behavior. Implement a staged candidate-vector transaction in `RS_Spline::setKnot` using the established `setKnotVector` validation principles; retain bitwise no-ops, reject invalid finite/order/layout/multiplicity/domain values atomically, invalidate fit intent only on real accepted edits, and refresh once. Keep format-wide qualification in S1.c. | `librecad_tests '[RS_Spline]'`, focused knot-bit/wrapped-closed sections and an ASan/UBSan selection. Compare evaluated endpoints, knot one-sided limits and span interiors. For refusal compare full spline data, fit flags, display children, count, bounds and length. | Policy record and durable witnesses; accepted-edit mapping plus geometry error/tolerance; exact-state refusal checks; exact command, build, assertion/case counts, artifact path and tested SHA. Regression-only or policy-only commits retain current percentages; close S1.b only when policy and implementation acceptance both pass. |
| 2. S1.c — closed-file qualification | S1.c | Requires S1.b behavior. Add or extend closed SPLINE DXF and supported DWG round trips without assuming identical serialized fields imply identical loci. | Canonical/noncanonical files reopen to the expected locus; malformed or stale discriminators preserve the visible curve; record format/version, hashes and independent comparison. |
| 3. S3.a — mirror contract | S3.a | Independent of S1/S2. Resolve fixed-axis, signed-zero, rounded-away, aliasing, exception-flag and derived-state expectations before changing implementation. | Attributable contract and named baseline observations exist for every edge case. Experiments alone do not close the milestone. |
| 4. S3.b — mirror implementation | S3.b | Requires S3.a. Make the smallest implementation that meets the selected behavior and preserves derived spline updates. | Fixed-axis and nontrivial mirror tests pass with alias, signed-zero, rounded-away and failure-state checks; record Release and sanitizer outcomes. |
| 5. S3.c — mirror qualification | S3.c | Requires S3.b. Exercise closed-fit and affected derived types/builds. | Compare fit data and locus; record OS/compiler/build, exact test selection and any accepted limitation. |
| 6. C1 / C2.a — cache decision and witness | C1.a–C1.c, C2.a | Maintainers choose authority, error/scale, topology/derivative and stale-cache behavior. In parallel, make the six-file witness reproducible and add policy-specific expected outcomes. | Attributable decision and field/hash-identified input set are recorded. A documentation/fixture commit can update progress, but does not claim implementation milestones. |
| 7. C2 / C3.a — cache rule implementation | C2.b, C2.c, C3.a | Requires C1 decision and policy tests. Implement the chosen admission rule in `validateSourceCache`; keep fallback atomic and preserve unrelated schemas. | Signed-side, transform, fractional, high-origin, stale, reordered, malformed, near-material and degenerate cases match the decision. Run kernel and adjacent request/result/client tests. |
| 8. C3.b/c — cache format and platform qualification | C3.b, C3.c | Requires the selected implementation and fresh cross-platform inputs. | Affected format/version selections pass; macOS-authored inputs are read, edited, undone/redone, saved and reopened on Linux and Windows with hashes, geometry and native/fallback outcomes. |
| 9. A1 / A2.a / A3.a — fit authority, witness and bounds | A1.a–A1.c, A2.a, A3.a | Maintainers and geometry owner select field authority and unavailable-edit behavior. Make the mixed quadratic fixture and independent evaluator durable; specify verifier limits and atomic refusal. | Decision distinguishes byte binding from geometric validity; witness records baseline field/locus mismatch; verifier input and resource contract is explicit. Do not modify reader authority before this contract is accepted. |
| 10. A2.b — unchanged mixed-fit preservation | A2.b | Requires A1 contract. Land the failing import/unchanged-export regression with the smallest correction to `RS_FilterDXFRW::addSpline` / `writeSplinePoints`. | Exact raw fields, fit intent, attributes and independent locus survive unchanged DXF save/reopen under the chosen authority. A sampled evaluator records tolerance and is not presented as a continuous bound. |
| 11. A2.c — fit compatibility | A2.c | Requires A2.b behavior. Extend the contract tests to genuine edits, stale payload, supported DWG, closed/periodic and tangent-constrained inputs. | Each source variant either meets the selected contract or has a named, geometry-preserving refusal/fallback; record affected file versions. |
| 12. A3.b/c — verifier implementation and qualification | A3.b, A3.c | Requires A3.a limits and A1 authority. Implement bounded checks in isolated commits if the verifier is larger than one change. | Degenerate, overflow, fractional, high-origin, tiny-at-`1e16`, ambiguous and stale cases meet expected outcomes; refusals preserve full state. Record Release and sanitizer runs. |
| 13. E1 — fit-edit contract | E1.a–E1.c | Requires A1 representation decision. Define advertised operations, parameter/branch provenance, geometry and derivative tolerances, topology/conditioning limits and refusal feedback. | Decision is sufficient to implement without silently refitting or exposing inert grips. Defer incompatible edit operations explicitly; do not count a decision as an implemented edit. |
| 14. E2.a — authority binding | E2.a | Requires A1 and E1 contracts. Bind retained authority to all relevant net, knot, weight, fit, tangent and parameter fields across constructors and mutation paths. | Stale-data tests cover direct mutation and construction; a real edit updates or invalidates authority consistently. |
| 15. E2.b/c — transforms, callbacks and worker localization | E2.b, E2.c | Requires E2.a. Keep transform families separable if they touch different paths; stage state around callbacks and source capture. | Move, rotate, nonuniform scale, shear and high-origin-to-small-frame checks use independent geometry. Callback mutation, worker localization, undo and redo cannot retain stale authority. |
| 16. E3.a — supported edit transactions | E3.a | Requires E1/E2. Add preview/commit/no-op/undo/redo/reopen tests for each advertised mode and add/move/remove operation. | Each enabled operation has one coherent undo transaction and restores the complete expected state on undo/redo. Keep unadvertised operations out of acceptance claims. |
| 17. E3.b/c — failure, limits and authoring | E3.b, E3.c | Requires E3.a and a settled representation. Test allocation/transaction failure, resource caps and `LC_ActionDrawSplinePoints` where fit-authoring behavior changes. | Failure leaves complete input state unchanged; 4,096, 16,384 and 65,536 limits are retained or changed with explicit compatibility evidence; open/closed authoring commits and reopens correctly. |
| 18. P1 — persistence and helper compatibility | P1.a–P1.c | Requires A1/E1 representation. Choose versioning before changing protocol fields; retain ordinary tuple shapes and schema compatibility. | Request/result, malformed/unknown/stale data, helper mismatch and size bounds pass in affected worker and file targets with geometry-preserving fallback. |
| 19. P2 — cross-platform source files | P2.a–P2.c | Requires P1 representation. Generate fresh macOS-authored fractional/high-origin fixtures, then schedule Linux/Windows operators against those hashes. | Read/edit/undo/redo/source-capture/generation/save/reopen is recorded with reader/helper versions, hashes, independent locus and attributes. |
| 20. U1 — Trim disposition | U1.a–U1.c | Start with the existing inventory and diagnostic receipts. Disposition each observation separately; rerun only paths invalidated by a reproduced defect or shared code change. | Every original observation has an attributable disposition. Reproduced defects include a regression and affected Release/sanitizer plus unpinned-inventory results. |
| 21. U2 — interactive acceptance | U2.a–U2.c | Obtain the D0 policy before final walkthrough. Run against the packaged final candidate, not a development binary. | Complete action matrix, screenshots, DPR, hashes, native/R12 reopen and undo/redo receipts are attached to the final SHA. |
| 22. U3 — independent CAD | U3.a–U3.c | Requires fresh outputs from the final candidate and selected independent readers. | ODA and AutoCAD observations include versions, warnings, open/Audit, geometry/attributes, Save As/reopen and LibreCAD readback. |
| 23. U4 — macOS package | U4.a–U4.c | Requires final source SHA and release owner/macOS 14.4 operator. | Package/helper hashes, mounted runtime, installed launch and worker-backed edit/save/reopen are recorded. |
| 24. F2 — exact-head qualification | F2.a–F2.c | Requires a pushed candidate containing all accepted changes. | Required CI jobs and triggers, skips, profiles, artifacts, relocation, file-version, sanitizer and packaging results name the exact final SHA. Prior-head results count only when the gate permits source-equivalent evidence. |
| 25. F3 — review and disposition | F3.a–F3.c | Requires behavior and evidence summaries for the candidate. | PR description states scope and remaining dispositions; human review is attributable; blocking findings are resolved or explicitly dispositioned on the reviewed SHA. |

**Current next implementation:** packet 1 (S1.b, wrapped-closed knot policy and behavior). S1.a is complete; S2.a/S2.b and S2.c are complete and their rows remain in the milestone ledger, not the remaining-packet register. Start from `RS_Spline::setKnot` (`librecad/src/lib/engine/document/entities/rs_spline.cpp`), `setKnotVector`, `getKnotVector` / `getUnwrappedKnotVector`, `updateKnotWrapping`, `LC_SplineHelper::convertOpenToClosedKnotVector`, and the wrapped-spline tests in `librecad/src/lib/engine/document/entities/tests/rs_spline_tests.cpp`. DXF/DWG behavior lives in `makeSplineFromDrw` and `RS_FilterDXFRW::writeSpline` in `librecad/src/lib/filters/rs_filterdxfrw.cpp`; closed round-trip tests are in `librecad/src/lib/filters/tests/dxf_closed_spline_tests.cpp`.

**Observed baseline at `937da96cb`:** `setKnot(i, value)` currently indexes the complete stored `m_data.knotslist` (`n + 2p + 1` knots), while `getKnotVector()` returns only `getUnwrappedKnotVector()` (`n + p + 1` entries). For changed `WrappedClosed` values, the setter mutates the live vector, clears tangent flags but retains fit points, forces strict spacing with `ensureMonotonic`, then calls `updateKnotWrapping`. That conversion consumes only indices `0..n` and regenerates the remaining periodic extension, so repeated-knot multiplicity can be destroyed and a requested wrapped-tail value can be normalized or discarded. The open path delegates to `setKnotVector`, which checks finite/order before changing state; the closed path bypasses that preflight. Neither `RS_Spline::validate` nor `LC_SplineHelper::validate` explicitly rejects non-finite knot values. `update()` clears the displayed children before validating/rebuilding, so a failed rebuild can erase previously visible geometry. No production call sites of `setKnot` were found in the repository; tests are its only in-tree callers. The existing `replacePreparedSpline` helper swaps prepared data, children and bounds and invalidates length caches; evaluate it for publishing a valid candidate only after the chosen index/periodicity policy and displayed geometry both pass.

The DXF importer can identify a modern wrapped spline from closed/periodic flags, repeated controls and periodic knot spacing. The retained exact-rational legacy witness shows that modern and legacy writers can nevertheless emit the same spline fields for different internal wrapped layouts; do not infer the source layout from repeated controls or matching fields. S1.b defines in-memory setter semantics. S1.c owns any discriminator, stale/malformed fallback and save/reopen compatibility rule.

Use this commit sequence so each review stays narrow and the percentage ledger remains truthful:

1. **Characterize and pin policy.** Generate canonical and noncanonical wrapped nets; record stored and unwrapped knot vectors, control/weight wrapping, first/interior/tail index mapping, and independent locus samples at endpoints, both sides of knots and span interiors. Record the exact legacy-versus-wrapped ambiguity and the fail-closed fallback. Add the regression before changing setter behavior. A regression-only commit remains at the current percentage.
2. **Implement closed-setter transaction.** Build a candidate vector, apply the selected mapping, validate finite/order/layout/multiplicity/domain and wrapped constraints without mutating the live object, then publish once. Preserve bitwise-identical no-op behavior. On refusal retain every `RS_SplineData` field, fit intent, bounds, length, display children and evaluated geometry. On a real accepted edit clear stale fit definition/tangents and refresh once. Run `[RS_Spline]` and the focused knot-bit/wrapped sections in Release and ASan/UBSan; only credit S1.b when the written policy and complete acceptance matrix pass together.
3. **Keep serialization qualification separate.** S1.c covers supported DXF/DWG encoding, malformed/stale discriminators and reopen locus comparisons. Do not expand the setter commit into broad file-format behavior unless a minimal fixture is required to pin the S1.b ambiguity; record any such fixture commit with unchanged completion until its exit condition passes.

For every commit, record the exact source SHA, command, test target/filter, build configuration, nonzero assertion and case counts, and artifact path. For rejection compare a complete pre/post data snapshot; for acceptance record knot mapping plus independent geometry error and tolerance. Keep the per-commit progress line even for fixture-only, regression-only and plan-only commits.
### Decision records required before dependent code

| Decision | Owner | Record before implementation |
| --- | --- | --- |
| Cache fidelity | Maintainers | Saved versus regenerated net, any permitted error and scale, topology/derivative requirements, and stale-data fallback. |
| Fit authority and edits | Maintainers and geometry implementer | First record authoritative fields and how unavailable edits are presented. Then record parameter provenance, branch choice or explicit conversion, permitted edit error and atomic refusal behavior. |
| D0 grips | Maintainers | Distance-grip locations, snap behavior and acceptance examples. |

**Cache decision needed:** six macOS-written schema-2 native offsets reopen on
Linux as ordinary splines because regenerated controls differ by 1–4 ULP. May
a validated tiny geometry change be made to retain native editability, or must
saved geometry stay bit-exact with ordinary-spline fallback? Keep the exact
admission comparison until a decision is recorded. The choice does not approve
any separate tolerance for fit-point editing.

**Fit-edit decision needed:** a control net and ordered fit points alone can
admit multiple parameter branches with different edited loci. Retain trustworthy
parameter provenance or agree on an explicit branch/conversion interaction and
its geometry fidelity contract before claiming native fit edits. A silent
first-edit refit is not sufficient. The exact branch witness is in
`/private/tmp/offset-3193-fit-branch-ambiguity/README.md`.

**Reproducible handoff:** before a slice is considered implemented, promote its
minimal fixtures or deterministic generators, expected raw fields and hashes to
tracked test data or a durable reviewed artifact. The `/private/tmp` paths below
are investigation receipts, not a durable substitute. Record the source head,
build configuration, helper and reader versions, exact commands and results.
For a configured Catch2 test build, begin with the named focused case in its
actual target (for example:
`librecad_offset_worker_kernel_tests "offset worker op8 accepts only the exact canonical source cache"`),
then run the relevant adjacent suite and required platform/format matrix. Confirm the binary and worker configuration and report
zero-test selections as failures, not passes.

## 1. Cache admission — 0.0% (0/9 milestones, 0/3 gates)

**Entry:** cache-fidelity decision recorded. **Owner:** geometry implementer;
platform operators supply the cross-platform receipts. **Target:**
`librecad_offset_worker_kernel_tests`; retain the exact canonical-cache case
and `spline and fit-point caches promote on both signed offset sides`. Build the
target with `cmake --build <build-dir> --target librecad_offset_worker_kernel_tests`
and run the named Catch2 cases from that build. The existing exact comparison and
ordinary-spline fallback stay in effect while the decision is pending.

Evidence: `/private/tmp/offset-3193-schema2-probe/` and
`/private/tmp/offset-3193-schema2-geometry/results.json`. The six affected
carriers differ in 1–9 coordinates, by at most `8.881784197001252e-16` in a
coordinate; degree, flags, knots and weights match bitwise. Some have open
flags with coincident endpoint controls or high knot multiplicity. A stale
one-ULP cache cannot be distinguished from roundoff by the present metadata.

1. Record the chosen net, allowed error and scale, seam/topology and derivative
   requirements, and stale-input behavior. If exact fidelity is required,
   preserve fallback until a safe exact scheme exists. If replacement is
   permitted, define and justify its bound; do not infer a general epsilon from
   the nine observed carriers.
2. Add policy-specific tests at `LC_OffsetWorkerKernel::validateSourceCache`
   in `librecad/src/lib/offset_worker/lc_offsetworkerkernel.cpp` and the
   adjacent `lc_offsetworkerkernel_tests.cpp` exact canonical cache case. Cover
   the retained macOS files, both signed offset sides, transformed, fractional
   and high-origin inputs, and stale one-ULP, altered, malformed, reordered,
   near-but-materially-different and seam/degeneracy negatives. State expected
   admission or fallback for each case.
3. Implement only the approved rule. Preserve regeneration, branch and
   representability checks, resource limits, atomic fallback and schema-1/2/3
   compatibility. Run affected kernel and worker/format suites, then reopen,
   edit, undo/redo, save and reopen macOS-authored carriers on Linux and
   Windows. Record hashes, selected cache, geometry and fallback outcome.
   Refusal must retain the saved visible net.

## 2. Fit-source preservation and editing — 0.0% (0/24 milestones, 0/8 gates)

The mixed quadratic witness in `/private/tmp/offset-3193-mixed-import-repro/`
imports four controls, seven knots and five on-curve fit points as a refit;
sampled nearest-locus discrepancy reaches about 0.615 drawing units, and
unchanged DXF export loses the control net. This is sampled evidence, not a
continuous bound. The separate quadratic fit-only fixture `6D` differs between
independent DXF and DWG readers; see
`/private/tmp/offset-3193-visual-comparison/spline_analysis.json`.

### 2.1 Establish authority and preserve unchanged files — 0.0% (0/9 milestones, 0/3 gates)

**Entry:** authority and behavior for unavailable fit edits recorded. The
deterministic witness can run before the decision. **Targets:**
`RS_FilterDXFRW::addSpline`, the ordinary DXF writer and
`librecad_tests` for `dxf_closed_spline_tests.cpp`. Start with the existing
`Fit-point SPLINE intent survives DXF and DWG file round trips` and
`Tangent-constrained quadratic fit SPLINE preserves DXF fit data and DWG control net`
cases, then add the independent mixed-quadratic witness as a separate case.
Compare the original net and attributes before any edit, after import, and
after unchanged save/reopen. A sampled comparison must state its tolerance and
must not be described as a continuous bound.

- Define which imported control net, knots, weights, fit points, tangents,
  closed/periodic state and parameters are authoritative; distinguish a binding
  of bytes from proof of geometric consistency. On uncertainty retain the
  exact file net and do not silently refit. Define explicit behavior when a
  fit edit cannot honor the chosen contract.
- Turn the mixed witness into a regression at `RS_FilterDXFRW::addSpline` and
  `writeSplinePoints` in `librecad/src/lib/filters/rs_filterdxfrw.cpp`, with
  tests alongside `dxf_closed_spline_tests.cpp`. Check raw fields and an
  independently evaluated locus before and after unchanged DXF and supported
  DWG reopen; also test a genuine edit and stale or modified fit payload. The
  unmerged deterministic DXF regression and independent oracle in
  `/private/tmp/offset-3193-mixed-regression-evidence/` are red on the
  baseline; incorporate the test with the fix, not by itself. Keep
  the tangent-constrained quadratic case separate. Preserve layer, pen and
  unrelated supported metadata. Include closed and periodic conversion.
  For the mixed witness compare exact serialized fields separately from the
  sampled locus test. Track which of fit-only, control-only and mixed data
  becomes the active curve and which fit information remains available.
  Run the proposed regression as `librecad_tests '[mixed-quadratic]'` once
  incorporated, followed by `librecad_tests '[dxf][fit-points]'`.
- Qualify a bounded verifier against degeneracy, overflow, fractional and
  high-origin curves, a tiny curve at `1e16`, stale or modified payloads and
  ambiguity. `/private/tmp/offset-3193-affine-proof/` and
  `/private/tmp/offset-3193-parameter-discovery/` are experiments, not proofs
  of a unique global preimage or source authority. Specify resource limits and
  atomic refusal. A control-net-only importer branch is insufficient if it
  loses fit intent, leaves stale fit metadata, or exposes inert grips; see
  `/private/tmp/offset-3193-fit-control-authority-proof/README.md` and
  `/private/tmp/offset-3193-control-grips-proof/README.md`.

### 2.2 Implement qualified edits and provenance — 0.0% (0/9 milestones, 0/3 gates)

**Entry:** §2.1 defines the authoritative representation and edit contract.
**Targets:** `RS_Spline` and `LC_SplinePoints` entity code and their adjacent
unit tests. Run `librecad_tests '[RS_Spline]'` and
`librecad_hatch_tests '[LC_SplinePoints]'` after new focused cases. Compare
the full stored state, evaluated
locus, bounds and length for no-op and rejected edits; compare the specified
edited locus and valid retained intent after an accepted edit. Verify one
undo/redo transaction restores each complete state.

- Define edit semantics, admissible geometric and derivative error, topology,
  conditioning, and behavior on an unsatisfiable edit before choosing a
  deformation or conversion. Fixed original controls/knots/weights cannot
  satisfy every fit edit; see
  `/private/tmp/offset-3193-fit-fixed-net-obstruction/README.md`. Knot insertion
  and rational-bump experiments are not production-ready; high-origin rounding
  can materially change geometry. See
  `/private/tmp/offset-3193-bounded-knot-prototype/README.md` and
  `/private/tmp/offset-3193-smoothstep-fit-experiment/RATIONAL_BUMP.md`.
- Bind retained authority to all relevant fields and prove supported moves,
  rotations, nonuniform scales and shears, including high-origin-to-small-frame
  transforms. Direct mutable-data access, construction, undo/redo, source
  capture and worker localization must not silently preserve stale authority.
  Stage intended state before callbacks and verify it after them; a callback can
  mutate fit data during update. The non-authorizing prototype and its test
  scope are in `/private/tmp/offset-3193-fit-binding-evidence/README.md` and
  the callback witness in `/private/tmp/offset-3193-binding-callback-proof/README.md`.
- Test preview, commit, undo/redo and reopen, stale and rejected authority,
  allocation/transaction failure and resource exhaustion. Keep existing limits:
  4,096 `RS_SplineData.fitPoints`, 16,384
  `LC_SplinePointsData.splinePoints`, and the separate 65,536-sample bound;
  conversion must not silently narrow accepted inputs.
  Before exposing new grips, cover add, move and remove for each advertised
  edit mode. If the chosen representation changes newly authored fit
  sources, exercise `LC_ActionDrawSplinePoints` in an action-level case for
  open and closed authoring, point undo/redo, commit, document undo/redo,
  source capture and unchanged reopen. Existing control-spline command tests
  do not qualify that authoring path.

### 2.3 Persistence and cross-platform qualification — 0.0% (0/6 milestones, 0/2 gates)

**Entry:** the representation and versioning behavior from §2.2 are fixed.
**Targets:** the separate `librecad_offset_worker_request_tests`,
`librecad_offset_worker_result_tests`, `librecad_offset_worker_process_tests`
and `librecad_offset_worker_client_tests` targets, plus affected file-round-trip
cases. Verify helper and request versions as a matrix before platform runs;
record whether each input retains editability or reopens as ordinary geometry.

- Select a persistence and worker design after the authority contract. Version
  incompatible requests or carriers if needed; retain ordinary tuple shapes,
  schema-1/2/3 behavior and geometry-preserving fallback for malformed, stale,
  unknown and mismatched data. Cover size bounds and helper-version mismatch in
  `lc_offsetworkerrequest_tests.cpp` and affected format tests.
- Generate fresh macOS-authored fractional and high-origin inputs; on Linux and
  Windows check read, edit, undo/redo, source capture, worker generation and
  save/reopen across affected DXF/DWG versions. Independently compare the
  authoritative locus and attributes, recording input/helper hashes, reader
  versions and tolerances. An old writer's cross-version Save As dropped an
  unknown XRECORD in a retained witness; do not promise intent recovery through
  that path. See `/private/tmp/offset-old-root-carrier*.dxf`.

## 3. Other spline correctness — 44.4% (4/9 milestones, 1/3 gates)

**Entry:** each bullet can start independently after its own behavior is
specified. **Targets:** `librecad/src/lib/engine/document/entities/rs_spline.cpp`,
`lc_splinepoints.cpp` and their adjacent `entities/tests` files. Build
`librecad_tests` for `[RS_Spline]` and the closed SPLINE file tests.
Run `[LC_SplinePoints]` in `librecad_hatch_tests` for the second entity type.
Preserve the landed exact no-op, explicit control/weight/knot-vector edits,
endpoint and covered identity/rounded-away transform cases. For rejected
edits compare the complete state before and after. For accepted edits check
validation, evaluated geometry,
bounds, length and save/reopen where applicable.

- **Knot mutation and closed round trips:** **S1.a complete at `bb8c08945`.**
  The new changed-open setter case and full `[RS_Spline]` selection pass in
  the scoped run above. The implementation stages a changed open knot through
  `setKnotVector`, so finite/order/layout checks and rollback govern the
  mutation. Bit-identical no-ops retain their existing refresh behavior.
  This closes only the open-setter milestone. Start with wrapped-closed
  `RS_Spline::setKnot` assignments. Use the existing `setKnotVector`
  validation and rollback behavior where the open representation permits it.
  A valid noncanonical wrapped-closed net can change
  geometry on DXF/DWG reopen. Specify tail-index edit semantics and
  error reporting, stage and validate finite values, order, multiplicity and
  domain atomically, and invalidate stale fit intent on real edits. Cover
  no-ops and first/interior/tail one-ULP edits for canonical and noncanonical
  nets through save/reopen. Keep the pushed no-op regression when qualifying
  real edits; evidence is in `/private/tmp/offset-3193-setknot-noop-evidence/`.
  `RS_Spline::validate()` alone is insufficient.
  Identical serialized fields can encode distinct legacy and wrapped loci;
  any discriminator needs a geometry-preserving stale/malformed fallback.
  See `/private/tmp/offset-3193-setknot-proof/README.md` and
  `/private/tmp/offset-3193-ambiguous-legacy-witness/README.md`.
- **Discontinuous and closed display/export:** **S2.a, S2.b and S2.c are
  complete** in pushed commit
  `50574a31fbfa8d6f298a70d32bc2d5f3f6042e0e`; see the commit ledger for scoped
  evidence. `tryStroke` returns separate
  stroke components, splits at a full-multiplicity knot when the left and right
  limits differ, and applies the 32,767-vertex budget to the aggregate. The
  R12 writer accepts one representable component and refuses multiple
  components before writing the spline; it does not bridge a discontinuity or
  emit several polylines with ambiguous identity/XDATA semantics. A requested
  closed stroke is accepted only when its evaluated seam endpoints agree
  within the scale-aware floating-point evaluation tolerance derived from the
  control-box extent and endpoint ULPs. The display still returns child LINEs
  only within each component, has a hard 4,096-segment budget, and refuses
  more than 4,096 spans with no child geometry. Tests cover a two-line gap
  witness, continuous repeated-knot and genuine-seam controls, a nearest query
  at `{4,1.5}` returning distance 1.5, display limits at 4,096/4,097
  components, R12 acceptance at 32,767 vertices, refusal at 32,768 and
  discontinuous-R12 refusal. File tests also stage an ordinary LINE before the
  refusing spline and verify that an existing destination stays byte-identical
  (and an absent destination stays absent). The scoped e447 ASan/UBSan overlay
  target build passed; `[RS_Spline]` passed 1,311 assertions in 37 cases and
  `[curve-offset][d1][persistence][r12]` passed 2,919 assertions in 7 cases,
  with leak detection disabled. This is scoped overlay evidence, not an
  exact-head full build. The earlier display regression failed on the baseline
  with 33 instead of 32 lines, one false bridge, nearest distance 0 instead
  of 1.5, 8,191 lines for 4,096 components, and fallback geometry instead of
  refusal at 4,097. See
  `/private/tmp/offset-3193-display-break-proof/README.md` and
  `/private/tmp/offset-3193-spline-component-bounds/README.md`.
- **Mirror and floating-point edge cases:** a fixed-axis mirror can refit an
  otherwise unchanged fit spline and change control bits. The candidate at
  `/private/tmp/offset-3193-mirror-study-proof/README.md` is exploratory and
  retains an existing shared-static race. An e447 sanitizer overlay preserves
  derived-type updates and passes focused geometry cases, but remains unmerged:
  preflight can alter signaling-NaN exception order, and skipping the old refit
  changed the raised FP flags in one fixed-axis witness. That is not a proof
  that all alternative designs fail. See
  `/private/tmp/offset-3193-e447-mirror-candidate/README.md`. Define and test
  the intended FP behavior, closed-fit cases and platform coverage before adoption.

### Section 3 commit sub-plans

Keep knot mutation, display/export and mirror work in separate commits so
each regression and evidence set has a clear boundary. S2.a/S2.b share one
completed display commit and S2.c is complete in its R12 implementation
commit, both recorded in the ledger. This table lists only remaining spline
work. Use the smallest focused selection while developing; run adjacent entity
and file-round-trip selections before crediting a milestone.

| Packet | Entry and implementation steps | Focused checks | Commit evidence |
| --- | --- | --- | --- |
| S1.b — wrapped-closed knot policy and behavior | Characterize `setKnot`, `setKnotVector`, `getUnwrappedKnotVector`, `updateKnotWrapping` and `validate` on canonical and noncanonical `WrappedClosed` nets. Decide and record whether the setter index addresses the stored or logical knot vector, which tail indices are editable, and how legacy/wrapped ambiguity is detected. Build durable first/interior/tail witnesses including uniform and nonuniform knots, rational weights, one-ULP values and an aliasing no-op. Implement one staged candidate-vector path: retain bit-identical no-op behavior; validate finite values, monotone order, expected layout, multiplicity and domain before publication; restore complete `RS_SplineData` and derived display state on rejection; on accepted change clear stale fit definition/tangent intent and refresh once. Compare evaluated locus at endpoints, both sides of each distinct knot and interior samples; serialized vector equality alone does not prove geometry preservation. | `librecad_tests '[RS_Spline]'` plus focused knot-bit and wrapped-closed sections. Cover first/interior/each wrapped-tail slot, exact no-op and signed zero, one-ULP valid edit, NaN/infinity, descending/repeated/excess multiplicity, out-of-domain and malformed vector. After refusal compare full data, fit flags, count, bounds, length and representative evaluated points. Run a sanitizer selection for the changed mutation path. | Accepted policy; durable generators/fixtures and baseline failure; before/after locus table with one-sided values and tolerance; complete-state equality on each refusal; fit-intent invalidation on accepted edits; exact command, build mode, assertion/case counts and tested SHA. S1.b stays open until the policy and implementation both pass.
| S1.c — closed-file qualification | Using the selected S1.b rule, cover first/interior/tail edits through DXF and supported DWG versions. Distinguish legacy and wrapped layouts using geometry-preserving evidence; malformed or stale discriminators must fall back without replacing visible geometry. | Closed SPLINE round-trip tests plus `librecad_tests '[RS_Spline]'` and affected version selections from §5. | Field-level before/after records, independent locus comparisons, format/version, source and reopened-file hashes, plus atomic-refusal evidence. |
| S3.a — mirror behavior contract | Pin fixed-axis no-op, signed-zero, rounded-away and nontrivial mirror expectations, including floating-point exception flags, aliasing, derived-state refresh and closed-fit behavior. Resolve shared-static state before adopting an implementation. | Existing mirror/transform entity cases with focused FP-flag and derived-type assertions in Release and sanitizer builds. | Attributable behavior contract and baseline witness/result for each FP-sensitive case; do not credit implementation from an experiment alone. |
| S3.b — mirror implementation | Implement the selected behavior with isolated state and staged updates where needed. Preserve derived-type updates and avoid changing FP exception ordering without an explicit accepted contract. | `librecad_tests '[RS_Spline]'`; alias, signed-zero, fixed-axis, rounded-away and nontrivial transform regressions. | Before/after state and geometry, FP flags, failure atomicity, and focused Release/sanitizer results on the tested SHA. |
| S3.c — mirror qualification | Exercise closed-fit and other derived spline types on supported platforms/builds. Compare stored fit data and locus, and retain any accepted limitation in the result record. | Closed-fit and affected platform/floating-point selections listed in §5. | Platform, compiler/build mode, source/test hashes, nonzero assertions and explicit limitation or pass result. |

## 4. Acceptance and disposition — 0.0% (0/12 milestones, 0/4 gates)

| Gate | Owner / environment | Prerequisite | Record for exit |
| --- | --- | --- | --- |
| Trim disposition | Maintainer; recorded diagnostic environments | Original observations and receipts available | Attribution or accepted disposition for each observation, plus affected reruns for any fix. |
| D0 and interactive | Maintainer for policy; operator on final packaged candidate | D0 decision and isolated or approved profile | OS, actual DPR, app/worker and input hashes, action results, screenshots, undo/redo and save/reopen. |
| Independent CAD | CAD operator on fresh final-candidate files | Hash-identified all-family corpus | Reader/version, Audit outcome, geometry and attributes, Save As/reopen, warnings and LibreCAD readback. |
| macOS release | Release owner and macOS 14.4 operator | Final packaged candidate | Install and worker-backed edit, OS/architecture and package/helper hashes. |

- **Trim:** maintainers disposition the original intermittent misses using
  `/private/tmp/offset-3193-triage-20261129/manifest.json` and the
  [historical ledger][prior-roadmap]. The typed-source Trim Two modes and their
  existing profile receipts cover the rational degree-6 spline and hyperbola
  variants. The older intermittent observations require their own disposition.
  On recurrence use the existing `[trim-worker-two-stage-diagnostics]`
  selection in `librecad_offset_trim_tests` and replay the corresponding
  original case order with an untraced timing control. Preserve
  request/child/callback evidence and distinguish launch, timeout and crash.
  Use `QT_QPA_PLATFORM=offscreen`,
  test-only `LIBRECAD_TEST_OFFSET_WORKER_TIMEOUT_MS=30000`, and
  `LC_OFFSET_TRIM_DIAGNOSTICS=1` for the diagnostic replay. Keep the production
  preview bound at two seconds. Fix a reproducible defect and refresh affected
  Release, ASan/UBSan and unpinned declaration/seed-3193 inventories after a
  shared preparation or publication change.
- **D0 and interactive acceptance:** obtain the maintainer grip-policy decision. The
  provisional policy uses eligible axis vertices and the arc midpoint for
  distance grips, and the centre for snap. Complete the
  [interactive record][interactive] on the final packaged candidate with an
  isolated or approved profile. Record OS, actual DPR,
  app/worker and input hashes, screenshots and save/reopen outcomes. Cover
  family and missing/ambiguous source choices, canvas filtering and rollback,
  create and repeat with Editable on and off, fixed and mouse distance,
  inward/outward direction, multi-copy and mixed-source selection. Check
  default and saved option values, visible output and source attributes,
  compact controls and dialog layout at the recorded DPR. Cover distance and
  snap grips, Escape, stale peers, Properties family changes, Restore Original
  for shared definitions, Trim/Trim Two and native DXF/DWG plus R12
  geometry-only output. For each accepted sequence record native or ordinary
  entity type, one-step undo/redo where applicable and save/reopen. For
  cancellation and unchanged repeat compare drawing and undo state.
  Older Linux GUI receipts are supporting evidence, not current-head or macOS
  acceptance.
- **Independent CAD:** use the hash-identified all-family
  [fixture corpus and recipes][corpus] to produce fresh candidate outputs.
  Record reader versions, hashes, screenshots, geometry, attributes,
  exits and warnings. Include an independent LINE control alongside native
  carriers, full and partial
  ellipses, the mixed quadratic when fixed, and ordinary fallback copies.
  Verify the full ellipse with ODA Audit. In AutoCAD record open/AUDIT,
  Save As/reopen, attributes and LibreCAD readback. Compare the viewport in
  DXF and DWG and keep warning and exit outcomes separate.
- **macOS release:** the release owner builds the final candidate with
  [build-osx.sh][mac-build]. The [runtime check][mac-runtime] mounts the DMG
  and runs the app with `--help`. On macOS 14.4 install the candidate, perform a
  worker-backed edit and native save/reopen, and record OS build, architecture,
  package and installed helper hashes, and helper launch path.

## 5. Final candidate and review — 33.3% (3/9 milestones, 1/3 gates)

### Rebase receipt

The PR was fetched at `00a316a7b40cc11627798c28fbb931d72c5a12fd` on base
`b7bd6b692804bb657b050c6a5652a231d3b566b6`. GitHub master was fetched at
`47c51369c0aa9debbb0e3ebed14825c8395fd8fd`. The branch was rebased with
`git rebase --rebase-merges gh/master`; the resulting local code candidate is
`52825ab202632bfbd18d8b7feb5060a4c60e9c33`. `git merge-base gh/master HEAD`
returned the fetched master SHA, the worktree was clean, and
`git diff --check gh/master...HEAD` passed.

`git range-diff` matched 4,764 non-merge commit pairs. Fourteen commit SHAs
changed and every paired patch matched; 4,750 non-merge commits retain their
SHA. All 15 first-parent merge commits matched in order; one merge commit was
recreated. The feature diff contains 489 paths before and after rebase. The
changed commit IDs are listed in the [rebase map](offset_curve_2961_rebase_map.txt).

The two merge conflicts were resolved by retaining the current master's
`DetectMsixChanges` dependency and conditional for macOS packaging while
keeping the explicit Intel runner used by this PR's Pixi matrix. The DWG/DXF
workflow keeps master's push-path filters and this PR's unconditional
pull-request trigger, which avoids skipping checks when a large feature diff
exceeds GitHub's path-filter comparison window. The rebased branch was
published with a lease against the verified old head. GitHub confirmed PR head
`474a6124dd80ff5ce75a6849ef56abe902743598`, base
`47c51369c0aa9debbb0e3ebed14825c8395fd8fd`, open/draft and mergeable. The
subsequent plan-only commits `3f701e5fe`, `b4a87807c` and `04fe0a79e` updated
the published ledger without changing code. Commit
`50574a31fbfa8d6f298a70d32bc2d5f3f6042e0e` is the latest pushed PR head and
completes S2.a/S2.b/S2.c. Exact-head CI and final-candidate validation remain open.

At `f5c11e8a1`, all five push-triggered Pixi jobs and Linux, Windows x64 and
Windows ARM64 DWG/DXF jobs passed, including worker relocation. The retained
artifacts contain 11 passing source-persistence invocations with matching
modes and nonzero assertion counts.
The artifacts contain binary hashes but not binaries for independent rehashing;
high-degree and periodic logs include fixed-handle raw DWG replay warnings. These
results describe the pushed baseline. Inspect all required jobs and artifacts
on the final head, recording passes, skips, cancellations and accepted
limitations. A fresh or demonstrably matching sanitizer run is still
required; the retained
macOS sanitizer archive has unpinned source and intervening type-layout changes.
A clean exact-`c616781fb` ASan/UBSan target built successfully at
`/private/tmp/offset-3193-c616-sanitizer-nqLrv3/`. Its installed Catch2 3.16.1
aborted filtered tests during startup; a separate executable built with the
project-pinned instrumented Catch2 3.8.1 runs. With `--warn NoAssertions`, five
spline cases report 37 failures from operation-only SECTION blocks despite
passing shared checks afterward. Without that optional warning, all 27 spline
cases pass. An unmerged test-only scratch patch moves the same checks into
the sections; the warning-enabled sanitizer selection then passes the same
3,553 assertions in 27 cases without duplicating them. A separate scoped f5 source/test overlay against the c616 sanitized
archive passes 1,154 adjacent spline assertions; leak detection was disabled.
The named hatch endpoint witness passed 8 assertions under the same c616
harness. The broader `[lc-hatchfix]` run was intentionally canceled while
executing an unrelated hidden density stress case to avoid continued resource
use; its full result is incomplete, not a pass. Evidence is in
`/private/tmp/offset-3193-c616-sanitizer-tests-RhmIHd/`. Neither run is a full
current-head build; requalify the final candidate.

After each change, select invalidated cases using the [variant ledger][history]
and [profile requirements][required-profiles] by family, geometry, transform,
operation, version, platform and configuration. Use the smallest targeted
lane during development. Run each required lane on the final candidate and
document coverage after the source or configuration changes.

| Lane | Required checks and evidence |
| --- | --- |
| Focused spline behavior | Explicitly build `librecad_tests` for `[RS_Spline]`, closed SPLINE round trips and `[dxf][fit-points]`. Run `[LC_SplinePoints]` in `librecad_hatch_tests`. The bounded DXF targets alone omit `rs_spline_tests.cpp` and `dxf_closed_spline_tests.cpp`. Record named cases, nonzero assertions and Release/ASan/UBSan configurations for affected cases. |
| File versions | ASCII DXF R14 and R2000/04/07/10/13/18, native DWG R2000/04/07/10/13/18, and DWG R13/R14 fixture inputs. Check R2007 explicitly. Binary DXF R14/R2018 has import coverage. Application DXF export is ASCII. Verify R12 geometry-only and schema-1/2/3 compatibility where supported, refused writes and unrelated metadata. |
| Source-persistence profiles | Use `scripts/run_offset_trim_profile_matrix.py` with `librecad_offset_source_persistence_tests`. Linux and Windows ARM64 use hyperbola 19 Trim Two, rational spline 44 Trim Two and periodic spline 1079. Windows x64 also runs one-sided controls for 19 and 44. Retain mode variables, assertions, exits and run artifacts. The per-profile worker override is test-only. |
| CI triggers and packaging | Inspect Pixi and DWG/DXF verification on the pushed candidate, including Linux and Windows x64/ARM64 helper relocation. The current push path filter omits `rs_spline.*` while pull-request and manual triggers are available. For source-only spline changes, verify that a PR or manual run covers the accepted SHA, or correct the push filter and verify it. Refresh affected CMake/qmake, relocation and installed-worker checks for protocol or packaging changes. |

Close the three final-candidate gates separately:

1. **Rebase:** on the accepted candidate, record the current `origin/master`
   and candidate SHAs, verify master is an ancestor, retain the old-to-new
   commit map, and compare the resulting feature diff and working tree with
   the intended changes. Use the freshly fetched master rather than the base
   recorded by the earlier merge.
2. **Exact-head validation:** on the final pushed SHA, collect required build,
   worker relocation, file/version, platform and sanitizer results plus their
   artifacts. Record passes, skips, cancellations, nonzero test counts and
   any accepted limitations; prior-head results count only where the gate
   explicitly permits source-equivalent evidence.
3. **Review:** summarize final behavior and outstanding dispositions in the
   PR, obtain human review and resolve blocking findings. Maintainers own the
   merge and release decisions.

### 5.4 Historical candidate evidence

The validation index and interactive smoke script link here. Use the
[archived candidate receipts][historical-candidate] for previous source
identities, test counts, and GUI observations. Their scope remains tied to
the builds and fixtures recorded there.

[issue]: https://github.com/LibreCAD/LibreCAD/issues/2961
[pr]: https://github.com/LibreCAD/LibreCAD/pull/3193
[inventory]: offset_curve_2961_validation_inventory.txt
[corpus]: https://github.com/LibreCAD/LibreCAD/blob/f5c11e8a16a8648ca1b91b79e4414dd8b4102f20/librecad/src/lib/filters/tests/testdata/offsetcurve_independent/README.md
[history]: https://github.com/LibreCAD/LibreCAD/blob/6a5e702ec643173a715b6f39a4d33169b1b5b90e/docs/plan_offset_curve_2961.md
[prior-roadmap]: https://github.com/LibreCAD/LibreCAD/blob/8e2b745712060af0a891372d4ac1385c729106a6/docs/plan_offset_curve_2961.md
[required-profiles]: https://github.com/LibreCAD/LibreCAD/blob/8e2b745712060af0a891372d4ac1385c729106a6/docs/plan_offset_curve_2961.md#L238-L242
[historical-candidate]: https://github.com/LibreCAD/LibreCAD/blob/f5c11e8a16a8648ca1b91b79e4414dd8b4102f20/docs/plan_offset_curve_2961.md#54-historical-candidate-evidence
[validation]: https://github.com/LibreCAD/LibreCAD/blob/f5c11e8a16a8648ca1b91b79e4414dd8b4102f20/docs/offset_curve_2961_validation.md
[interactive]: https://github.com/LibreCAD/LibreCAD/blob/f5c11e8a16a8648ca1b91b79e4414dd8b4102f20/docs/offset_curve_interactive_smoke.md
[fixtures]: https://github.com/LibreCAD/LibreCAD/blob/f5c11e8a16a8648ca1b91b79e4414dd8b4102f20/librecad/src/lib/filters/tests/testdata/offsetcurve_independent/README.md
[mac-build]: https://github.com/LibreCAD/LibreCAD/blob/f5c11e8a16a8648ca1b91b79e4414dd8b4102f20/scripts/build-osx.sh
[mac-runtime]: https://github.com/LibreCAD/LibreCAD/blob/f5c11e8a16a8648ca1b91b79e4414dd8b4102f20/scripts/test-osx-dmg-runtime.sh
