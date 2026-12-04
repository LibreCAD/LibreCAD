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

Updated 2026-12-03. [Issue #2961][issue] · [Draft PR #3193][pr]

Issue #2961 asks for an ellipse offset that can be edited without exposing a
large set of spline control points. The PR adds that editing model, broadens
geometric Offset and typed source support, and preserves an ordinary drawing
entity when a result cannot remain editable. The coverage map below describes
the product as implemented. The numbered gates track the remaining work.

| Snapshot | Verified revision | Role |
| --- | --- | --- |
| Current code and test candidate | `406eb6f474c7d3061308c3a016b2092f201d0c8d` | Published deferred spline retirement after linear-dimension staging, the small-gap fix and the rebase onto `98c81a6ab3c472276e8a8006237ac1e35addd1f8`. Recheck live refs and exact-head platform checks. Historical receipt SHAs below identify their original trees, not rewritten heads. |


The latest published plan-entry head was `406eb6f474c7d3061308c3a016b2092f201d0c8d`, based on `origin/master` `98c81a6ab3c472276e8a8006237ac1e35addd1f8`. Recheck live refs before publication. Earlier candidate identities and rebase receipts are in the [completed-work archive](offset_curve_2961_completed_gates.md#historical-candidate-snapshots) and the rebase map. Use the clean latest PR checkout for implementation; the sibling source files under `/private/tmp/offset-3193-current` are mixed revisions, although its plan mirror is maintained.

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

**Current closeout completion: 41.3% (26/63 milestones; 7/21 gates).** This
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
| 1. Cache admission | 9/9 | 100.0% | C1, C2.a–C2.c and C3.a–C3.c are complete on the current PR candidate. |
| 2. Fit-source preservation and editing | 4/24 | 16.7% | Sum of §§2.1–2.3; do not count again in the overall total. |
| 2.1 Authority and unchanged files | 4/9 | 44.4% | Gates A1–A3 in §2.1. |
| 2.2 Edits and provenance | 0/9 | 0.0% | Gates E1–E3 in §2.2. |
| 2.3 Persistence and cross-platform | 0/6 | 0.0% | Gates P1–P2 in §2.3. |
| 3. Other spline correctness | 9/9 | 100.0% | Gates S1–S3 in §3. |
| 4. Acceptance and disposition | 1/12 | 8.3% | Gates U1–U4 in §4. |
| 5. Final candidate and review | 3/9 | 33.3% | Gates F1–F3 in §5. |
| **Overall closeout** | **26/63** | **41.3%** | Sum of §1, §§2.1–2.3 and §§3–5. |

Historical per-commit snapshots are retained in the [completed-work archive](offset_curve_2961_completed_gates.md#historical-progress-snapshots). The current snapshot is **26/63 (41.3%)**, **7/21 gates (33.3%)**, and cached-dimension subplan **D 0/8 (0.0%)**. Commit bodies retain the complete section, packet and subplan vectors.

**After every commit intended for the PR branch**, put the full progress vector below in the commit body, even when all counts are unchanged. Recompute from the checklist: mark completed or reopened milestone and subplan IDs separately; count only evidence that satisfies each exit rule; reopen invalidated evidence; and round each displayed percentage to one decimal place. Packet fractions are views of the same milestones, not additional overall credit. Keep the 63-milestone and 21-gate denominators unless a separately recorded scope decision changes them; record the prior and replacement denominators, date and acceptance criteria for any change.

```text
Progress after this commit: changed milestones = {completed/reopened/none}; changed subplans = {completed/reopened/none}; §1 {n}/9 ({p}%); §2.1 {n}/9 ({p}%); §2.2 {n}/9 ({p}%); §2.3 {n}/6 ({p}%); §2 total {n}/24 ({p}%); §3 {n}/9 ({p}%); §4 {n}/12 ({p}%); §5 {n}/9 ({p}%); overall {n}/63 ({p}%); closed gates {n}/21 ({p}%); packets {1={n}/4 ({p}%), 2={n}/2 ({p}%), 3={n}/2 ({p}%), 4={n}/1 ({p}%), 5={n}/3 ({p}%), 6={n}/1 ({p}%), 7={n}/2 ({p}%), 8={n}/3 ({p}%), 9={n}/1 ({p}%), 10={n}/2 ({p}%), 11={n}/1 ({p}%), 12={n}/2 ({p}%), 13={n}/3 ({p}%), 14={n}/3 ({p}%), 15={n}/2 ({p}%), 16={n}/3 ({p}%), 17={n}/3 ({p}%), 18={n}/3 ({p}%), 19={n}/3 ({p}%), 20={n}/3 ({p}%)}; subplans {1={n}/4 ({p}%), 2={n}/2 ({p}%), 3={n}/2 ({p}%), 4={n}/3 ({p}%), 5={n}/7 ({p}%), 6={n}/6 ({p}%), 7={n}/7 ({p}%), 8={n}/3 ({p}%), 9={n}/3 ({p}%), 10={n}/4 ({p}%), 11={n}/4 ({p}%), 12={n}/3 ({p}%), 13={n}/3 ({p}%), 14={n}/4 ({p}%), 15={n}/17 ({p}%), 16={n}/4 ({p}%), 17={n}/4 ({p}%), 18={n}/3 ({p}%), 19={n}/3 ({p}%), 20={n}/3 ({p}%)}; D {n}/8 ({p}%); evidence: {tested SHA, command, result or unchanged}.
```

Before committing, record the affected files, prerequisites, exact tested source SHA, build configuration, selector, nonzero case/assertion counts and result. For documentation-only work say so and identify any unchanged evidence. The next substantive plan edit adds every intervening commit's full SHA, parent, publication state, vector and evidence to the [archived progress ledger](offset_curve_2961_completed_gates.md#recent-published-commit-snapshots); a commit body is the immediate record because a commit cannot contain its own SHA. Preserve historical snapshots and rebase mappings. Final-candidate gates require the actual final head and applicable platform results.

#### Commit-ready work card

Before starting a change, copy this card into the task notes or commit draft.
Keep one reviewable behavior or evidence boundary per commit; combine units
only when they share the same code path, focused build and acceptance result.
Keep policy decisions, unrelated fixtures and platform qualification separate
so a partial result has a truthful progress effect.

| Field | Required content |
| --- | --- |
| Slice and IDs | One sentence naming the change; packet subplan IDs and parent milestone IDs. |
| Entry state | Current PR code SHA, affected files/functions/tests, required decisions, and exact prerequisite IDs already complete. |
| Change boundary | Files to change and behavior intentionally covered; list excluded modes or formats so the commit does not imply broader support. |
| Proof | Baseline failure or reason no failing baseline applies; focused build and exact test command; expected geometry/state assertions; artifact paths and hashes. |
| Exit rule | Observable result required to call each listed substep complete, including nonzero test counts and atomic unchanged-state checks where relevant. |
| Progress effect | Expected completed/reopened substep IDs, milestone IDs that could close, and the exact numerators/denominators if all planned evidence passes. If evidence fails or is missing, state the unchanged or reopened result. |

Use the change type to decide the minimum receipt:

| Commit type | Minimum evidence before credit |
| --- | --- |
| Decision or contract | Named decision owner, selected behavior, rejected/unsupported cases, user-visible fallback, compatibility impact, and dependent packet IDs. A decision alone never earns an implementation milestone. |
| Fixture or regression | Source and expected-output hashes, independently explained expected geometry/state, exact selector, failing baseline where applicable, and passing result on the resulting code SHA. Fixture preparation earns credit only where a substep explicitly says so. |
| Implementation | Focused regression and production change tied to the same behavior, exact-SHA build/test result, and a check that refusal/failure leaves source, undo state and destination output unchanged when applicable. |
| Platform or external acceptance | Candidate/input/app/helper hashes, platform and tool versions, operator, exact workflow, output files, and observed geometry/attributes. A prior candidate counts only where the gate explicitly permits source-equivalent evidence. |
| Plan-only or bookkeeping | Diff review and the unchanged or recalculated vectors. Mark `documentation-only; no tests rerun`; do not turn added prose or a newly split subplan into completion credit. |

At commit time, compare the final diff with the work card, not just the commit
message intent. Mark every planned unit `complete`, `still open`, or `reopened`
and list unplanned units that became complete. Credit each substep only when
its own exit rule passes; close a parent milestone only when its entire
checklist condition passes. Put the post-commit values in the commit body even
when the change is an intermediate code slice and all percentages stay flat.
The next plan-bearing commit records the immutable full-SHA row in the archived ledger and
refreshes the current status. This keeps both records available: the commit
body is immediate, while the archived ledger is the searchable history.

Before committing, complete this compact record in the commit draft:

```text
Commit slice / IDs:
Entry code SHA and prerequisites:
Files and behavior in scope:
Build/configuration and exact focused command:
Expected geometry/state and refusal oracle:
Observed result, case/assertion counts, and receipt hashes:
Completed / still open / reopened subplan IDs:
Completed / still open / reopened milestone IDs:
Invalidated evidence and reason, or `none`:
Progress after this commit: <full vector from the template above>
```

If the observed result differs from the expected exit rule, keep the relevant
unit open, record the next diagnostic step as a new work card, and do not
silently broaden the commit's completion claim.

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

Completed gates and completed portions of partially open gates are in the [completed-work archive](offset_curve_2961_completed_gates.md#completed-gate-checklist). The rows below contain remaining milestones only.

| Gate and parent condition | Remaining binary milestones |
| --- | --- |
| A1 — authority contract (§2.1 bullet 1) | ☐ **A1.b** Specify how ambiguity, stale data and unavailable fit edits are presented while retaining the file curve. <br> ☐ **A1.c** Record the accepted behavior for open, closed and periodic inputs and the distinction between field binding and geometric validity. |
| A2 — unchanged fit files (§2.1 bullet 2) | ☐ **A2.c** Pass genuine-edit and stale-payload behavior plus supported DWG, closed/periodic, attributes and tangent-constrained round trips. |
| A3 — verifier (§2.1 bullet 3) | ☐ **A3.b** Pass degeneracy, overflow, fractional, high-origin, tiny-curve and ambiguous-branch tests against independent expectations. Exact-SHA evidence: on `fca96c7359f9e08336fd680f4f94f6216249dcc1`, independent quadratic Bezier at origin `1e16`, local control-net comparison, finite-input and local-overflow refusal with complete state preservation; on `43fb561d729ba169732bd1b8c63461e11c75e0b3`, degree-clamped and duplicate-degenerate outcomes plus fractional cubic Bezier and scale-aware checks at `1e-8`, `1` and `1e8`. Release and scoped ASan/UBSan fit-point selectors pass. Ambiguous/stale-source outcomes keep A3.b open. <br> ☐ **A3.c** Qualify the selected verifier or equivalent policy with stale-data, resource-limit and unchanged-state refusal evidence. |
| E1 — fit-edit contract (§2.2 bullet 1) | ☐ **E1.a** Record supported editing operations and branch or explicit conversion behavior. <br> ☐ **E1.b** Record approved geometry and derivative tolerances, topology and conditioning limits. <br> ☐ **E1.c** Record unsatisfiable-edit feedback, atomicity and the selected implementation approach. |
| E2 — provenance and transforms (§2.2 bullet 2) | ☐ **E2.a** Implement or qualify authority binding across all fields, construction and direct mutation, with stale-data tests. <br> ☐ **E2.b** Pass move, rotation, nonuniform scale, shear and high-origin-to-small-frame transform cases with independent geometry checks. <br> ☐ **E2.c** Pass callback mutation, worker localization and undo/redo state checks without retaining stale authority. |
| E3 — edit transactions (§2.2 bullet 3) | ☐ **E3.a** Pass preview, commit, no-op, undo/redo and reopen for advertised edit modes, including add/move/remove where offered. <br> ☐ **E3.b** Pass refused and failed transaction/allocation cases with complete pre-edit state preserved. <br> ☐ **E3.c** Pass applicable resource-bound and fit-authoring cases, preserving the existing 4,096, 16,384 and 65,536 limits. |
| P1 — persistence design (§2.3 bullet 1) | ☐ **P1.a** Record the selected representation, request/carrier versioning and helper-compatibility behavior. <br> ☐ **P1.b** Pass request/result and affected file tests for supported schemas, tuple shapes and geometry-preserving fallback. <br> ☐ **P1.c** Pass helper-version mismatch, unknown/stale data and size-bound tests in the affected worker and format targets. |
| P2 — cross-platform fit data (§2.3 bullet 2) | ☐ **P2.a** Generate fresh fractional and high-origin macOS-authored inputs with hashes and source/version receipts. <br> ☐ **P2.b** Record Linux and Windows read, edit, undo/redo, source capture, generation and save/reopen outcomes. <br> ☐ **P2.c** Record independent locus and attribute comparisons, reader versions, tolerances and any accepted compatibility limitation. |
| U1 — Trim disposition (§4 bullet 1) | ☐ **U1.b** Record an attributable disposition for every observation, with a regression and fix for any reproduced defect. <br> ☐ **U1.c** Run and record affected Release and sanitizer selections and unpinned inventories when a relevant path changes, or document why existing evidence applies. |
| U2 — D0 and interactive (§4 bullet 2) | ☐ **U2.a** Record the maintainer's D0 grip and snap decision. <br> ☐ **U2.b** Complete the final-candidate creation, repeat, source selection, property, grip, Restore and Trim action matrix with outcomes. <br> ☐ **U2.c** Preserve screenshots, app/worker hashes, DPR, undo/redo and native DXF/DWG and R12 reopen receipts for the walkthrough. |
| U3 — independent CAD (§4 bullet 3) | ☐ **U3.a** Prepare fresh candidate files and controls with corpus, input/output and helper hashes. <br> ☐ **U3.b** Record independent viewport and ODA Audit observations with reader versions and warnings. <br> ☐ **U3.c** Record AutoCAD open/AUDIT, geometry/attributes, Save As/reopen and LibreCAD readback results. |
| U4 — macOS package (§4 bullet 4) | ☐ **U4.a** Build the final-candidate package and record its source, OS, architecture and package/helper hashes. <br> ☐ **U4.b** Record the mounted-app runtime check and installed application launch on macOS 14.4. <br> ☐ **U4.c** Record an installed worker-backed edit and native save/reopen on macOS 14.4, including helper launch path and results. |
| F2 — validation (§5 gate 2) | ☐ **F2.a** Record final-SHA required CI job outcomes, including explicit trigger coverage and skips. <br> ☐ **F2.b** Audit final-SHA version/profile artifacts, assertions and worker relocation outcomes against the required matrix. <br> ☐ **F2.c** Record applicable focused spline, sanitizer, build and packaging evidence for the final candidate, including any accepted limitations. |
| F3 — review (§5 gate 3) | ☐ **F3.a** Publish the final behavior, scope and remaining dispositions in the PR description. <br> ☐ **F3.b** Obtain an attributable human review of the candidate. <br> ☐ **F3.c** Resolve blocking findings and record their disposition against the reviewed final SHA. |

The existing receipts for the six cache mismatches, Trim profiles, partial
sanitizer checks and older candidate builds provide starting evidence but do
not by themselves satisfy the durable combined outcomes above. The tracked
mixed-spline witness now satisfies A2.a; its exact-SHA mixed-source import and
unchanged DXF save/reopen results satisfy A1.a and A2.b on
`80d101c30763112fb7462d0f96d38addef0e2a63`. When a narrower receipt fully
satisfies an item, credit it only after its inputs and candidate applicability
are documented.

## Execution and gates

| Order | Deliverable | Entry / decision | Done when |
| --- | --- | --- | --- |
| 1 | Cache admission | Complete: bounded-drift fidelity decision and C1–C3 receipts | Preserve the admitted-cache and ordinary-fallback behavior; rerun invalidated checks and the final-candidate matrix. |
| 2 | Fit-source semantics and edits | A1.a and A2.a/A2.b are complete; remaining A1.b/c and E1 decisions define edit behavior; A3.a bounds are complete | Preserve the serialized mixed-source net on unchanged files; supported edits satisfy the recorded authority, bounds and transaction contract, and unsupported edits refuse atomically. |
| 3 | Acceptance | Run independent operator work in parallel | Open observations are dispositioned and the required candidate walkthroughs are recorded. |
| 4 | Final PR | All required code and decisions available | Exact-head checks, artifacts and review are reconciled. |

### Immediate implementation and qualification handoff

The rows below are parallel work streams, not new milestones. Use the named
entry points and existing subplan IDs to select the smallest coherent commit;
run the affected integration paths before extending a prototype into production.
Keep unrelated work moving while the fit-authority and D0 decisions are pending.
The full milestone and packet exit rules still control credit.

| Priority / work stream | Start here and implement in order | Exit evidence and next dependency |
| --- | --- | --- |
| 1. Close-knot spline correctness | In `LC_SplineHelper::clampPreservingShape`, `RS_Spline::validate` and import/display paths, treat represented distinct knots consistently. Introduce normalized span-local evaluation where necessary; do not rely on a binary64 world-parameter derivative being representable. Audit `fillStrokePoints`, `tryStroke`, Explode, hatch, nearest, edit, worker offset and export consumers before enabling the new inputs. | Independent rational/de Boor locus and one-sided-limit oracles cover close and subnormal spans, rational and polynomial curves, endpoints, full-multiplicity gaps, high origins and save/reopen. A discontinuity must produce separate components or an explicit non-destructive refusal; no chord may bridge it. Unrepresentable derivatives or provenance require a documented status and unchanged transaction. Existing S1–S3 evidence is rechecked when affected; no extra progress credit is implied. |
| 2. Preview publication | In the Offset action and preview container, snapshot each live source once, stage the entire replacement and transfer ownership atomically. Define source/action lifetime, retirement of old entities, callbacks and exception boundaries before publication; distinguish a committed notification failure from a precommit refusal. | Exercise mouse movement, same-object mutation and replacement, cancellation, mixed accepted/refused sources, callbacks that mutate/delete sources or the action, and allocation/notification failures. Compare displayed and committed geometry, source/drawing/undo state, and object lifetime under sanitizers. A partial scratch implementation is not publication-ready; map any completed portion to the relevant existing packet before credit. |
| 3. Retained text and cached dimensions | Continue D.3–D.8: preserve glyph ownership and intrinsic versus inherited visibility through expansion, freeze/thaw and rebind; stage retained display without regeneration. Then traverse font-owned glyphs as a distinct resource boundary, stage dimension definitions and display, resolve destination resources and publish the batch transactionally. Thread the existing caller-owned budget across the batch. | Compare real multiline/stacked text, stale children and all supported subtype fields through transform, copy/paste, source and clipboard destruction, drawing, selection and reflow. Test intentionally hidden glyphs, empty cache versus cache-free shell, listener reentry/deletion, collisions and failed publication/retry. D rows advance only on their individual end-to-end exit rules. |
| 4. Fit authority, verification and editing | A1.a/A2.a/A2.b and A3.a already have receipts. Obtain the remaining A1.b/c and E1 decisions, including stale intent, topology, branch provenance and unavailable-edit feedback; use the actual-worker stale/current witness in §2.1. Then complete packets 6–14 in dependency order: verification and binding, transform/callback/worker state, edit transactions, persistence/versioning and platform files. | Each supported mode needs an independent geometry oracle, preview/commit/no-op, refusal without state change, undo/redo and reopen. Cover fit-only, control-only and mixed data, tangent constraints, periodic/closed cases, stale/direct mutation and resource bounds. The cache-drift decision does not authorize a fit-edit tolerance or a stale-intent policy. |
| 5. Acceptance and historical observations | Disposition each Trim inventory row with its original receipt and attributable owner; run affected Release/sanitizer and inventory selections as required. In parallel prepare the operator matrix and corpus, and obtain the D0 grip/snap decision. | U1 closes only after each observation has an accepted disposition or reproduced defect with regression and fix. U2–U4 require the packaged final candidate, independent readers and recorded app/helper/input hashes, undo/reopen and operator observations. Prior candidate results are supporting evidence only where their applicability is established. |
| 6. Final candidate and review | After code and decisions settle, recheck live PR head and `origin/master`; rebase only if needed, preserve the progress vector and update the rebase map. Run the exact-head matrix, reconcile required CI triggers/skips, artifacts and helper relocation, then update the PR description and obtain review. | F2/F3 require final-SHA receipts and attributable review; changes after qualification reopen only the evidence whose inputs or code paths changed. Do not promote a scoped overlay or earlier SHA to final-candidate evidence. |

For each slice, first reproduce the failure or identify the qualifying gap,
record the exact source and test inputs, then land the smallest complete
behavior with its focused regression. A commit that only advances a prerequisite
keeps the parent milestone open. After every commit recalculate and report the
full progress vector; reopen previously credited work if the changed paths
invalidate its exit evidence. The work-card template above gives the exact
commit and receipt fields.

### Implementation sequence by commit

| Slice | Entry condition and owner | Implementation and verification | Exit evidence |
| --- | --- | --- | --- |
| A. Remaining fixtures and decisions | Start from the latest verified PR branch head; the current published code/test candidate is `406eb6f474c7d3061308c3a016b2092f201d0c8d`. Cache and fit witnesses are tracked. Maintainers/geometry owner record decisions. | Keep the mixed-quadratic mismatch as historical pre-fix evidence; its current raw-net import and unchanged-file round trip are complete. Cache policy and A3.a bounds are complete. Record A1.b/c fit-intent and topology behavior, E1 edit contract and D0 interaction decision as separate attributable outcomes. Do not repeat fixture preparation or A2.a/A1.a/A2.b. Spline setter, display/export and mirror witnesses are already complete in §3; reopen only if later changes invalidate them. | Each decision has an owner/source, explicit alternatives chosen, affected file/input classes, refusal behavior and the exact gate IDs it closes. Unresolved decisions remain visible prerequisites, not assumed defaults. New witnesses record expected/observed behavior and are reproducible from a source fixture or generator. |
| B. Cache admission | Complete; see §1 receipts. | Preserve the selected admission and fallback rule through subsequent changes. | Requalify affected evidence when a later change invalidates it; final-candidate checks remain in F2. |
| C. Remaining fit compatibility and verifier | A1.a/A2.a/A2.b and A3.a are qualified; record A1.b/c before behavior expansion. | Add independent-oracle cases for stale/direct mutation, genuine edit, fit-only/control-only, tangent-constrained, closed/periodic and supported DWG paths. Implement bounded verification only after resource and refusal rules are chosen. | Each advertised input class has either preserved geometry and source fields or an explicit atomic, geometry-preserving refusal; independent locus, attributes, stale data and resource limits are asserted. |
| D. Fit edits and transformations | Slice C's authority, branch/provenance and verifier contracts are available; implementer. | Implement only advertised edit operations. Keep transforms, callback mutation, worker localization, preview/commit and undo/redo in separable commits when they touch distinct state paths. | §2.1–§2.2 cases pass for every claimed mode, including no-op, failure, resource bounds, complete rollback and reopen. No silent refit or inert grip is exposed. |
| E. Persistence and readers | Slice D's representation and protocol needs are settled; implementer plus platform operators. | Version only needed request/source fields; preserve legacy tuple shapes and schema compatibility. Exercise supported DWG/DXF versions with fresh platform-authored inputs and independently compare reopened output. | §2.3 receipts identify exact candidate, schema/reader/helper versions, input/output hashes, source fields, attributes and independent geometry. |
| F. Acceptance and final candidate | Relevant code and candidate are ready; maintainers and platform operators. | Resolve Trim observations by inventory row; run packaged-app interaction, independent CAD and macOS release on hash-pinned final outputs; recheck upstream, exact-head CI, artifacts and review. | Every §4 item and all three §5 gates have dated, attributable results for the candidate; changes afterward reopen only evidence invalidated by their inputs or paths. |

### Commit-ready work packets

This register contains remaining implementation packets only; completed
S3.a–S3.c and cache packets 1–4 are removed from the active queue, with their
evidence retained in the gate checklists and milestone ledger. The gate
checklists remain the source of truth for acceptance. A packet is not complete
because its commit exists; close only the listed milestones whose full exit
conditions have passed. For speed, keep the red regression local while
implementing when contract and fix are small enough to review together. If a
test-only, fixture, decision, code or platform-evidence commit is independently
useful, give that commit its own progress line and ledger row.

| Order / packet | Milestones | Entry condition and smallest useful commit | Exit evidence and boundary |
| --- | --- | --- | --- |
| 5. A1.b/c — remaining fit decisions | A1.b, A1.c | A1.a, A2.b and A3.a are complete. Resolve stale/ambiguous fit intent, unavailable edits, open/closed/periodic cases and field binding versus geometric validity. | Record attributable behavior for unsupported edits and topology; apply the established A3.a limits and atomic refusal contract. |
| 6. A2.c — fit compatibility | A2.c | Requires A1.b/c and A3.a. Extend the contract tests to genuine edits, stale payload, supported DWG, closed/periodic and tangent-constrained inputs; retain the passing mixed-DXF baseline as a control. | Each source variant either meets the selected contract or has a named, geometry-preserving refusal/fallback; record affected file versions and preserve A1.a/A2.b unchanged-file behavior. |
| 7. A3.b/c — verifier implementation and qualification | A3.b, A3.c | Requires A3.a limits and A1 authority. Implement bounded checks in isolated commits if the verifier is larger than one change. | Degenerate, overflow, fractional, high-origin, tiny-at-`1e16`, ambiguous and stale cases meet expected outcomes; refusals preserve full state. Record Release and sanitizer runs. |
| 8. E1 — fit-edit contract | E1.a–E1.c | Requires A1 representation decision. Define advertised operations, parameter/branch provenance, geometry and derivative tolerances, topology/conditioning limits and refusal feedback. | Decision is sufficient to implement without silently refitting or exposing inert grips. Defer incompatible edit operations explicitly; do not count a decision as an implemented edit. |
| 9. E2.a — authority binding | E2.a | Requires A1 and E1 contracts. Bind retained authority to all relevant net, knot, weight, fit, tangent and parameter fields across constructors and mutation paths. | Stale-data tests cover direct mutation and construction; a real edit updates or invalidates authority consistently. |
| 10. E2.b/c — transforms, callbacks and worker localization | E2.b, E2.c | Requires E2.a. Keep transform families separable if they touch different paths; stage state around callbacks and source capture. | Move, rotate, nonuniform scale, shear and high-origin-to-small-frame checks use independent geometry. Callback mutation, worker localization, undo and redo cannot retain stale authority. |
| 11. E3.a — supported edit transactions | E3.a | Requires E1/E2. Add preview/commit/no-op/undo/redo/reopen tests for each advertised mode and add/move/remove operation. | Each enabled operation has one coherent undo transaction and restores the complete expected state on undo/redo. Keep unadvertised operations out of acceptance claims. |
| 12. E3.b/c — failure, limits and authoring | E3.b, E3.c | Requires E3.a and a settled representation. Test allocation/transaction failure, resource caps and `LC_ActionDrawSplinePoints` where fit-authoring behavior changes. | Failure leaves complete input state unchanged; 4,096, 16,384 and 65,536 limits are retained or changed with explicit compatibility evidence; open/closed authoring commits and reopens correctly. |
| 13. P1 — persistence and helper compatibility | P1.a–P1.c | Requires A1/E1 representation. Choose versioning before changing protocol fields; retain ordinary tuple shapes and schema compatibility. | Request/result, malformed/unknown/stale data, helper mismatch and size bounds pass in affected worker and file targets with geometry-preserving fallback. |
| 14. P2 — cross-platform source files | P2.a–P2.c | Requires P1 representation. Generate fresh macOS-authored fractional/high-origin fixtures, then schedule Linux/Windows operators against those hashes. | Read/edit/undo/redo/source-capture/generation/save/reopen is recorded with reader/helper versions, hashes, independent locus and attributes. |
| 15. U1 — Trim disposition | U1.a–U1.c | Inventory is complete. Work M-01–M-13 one observation per disposition unit; preserve unknown causes and distinct process failures. Rerun only affected paths after a reproduced defect or shared code change. | Every original observation has an attributable row disposition. A reproduced product defect includes its regression; affected Release, sanitizer and unpinned-inventory evidence is updated or exact-SHA applicability is documented. |
| 16. U2 — interactive acceptance | U2.a–U2.c | Obtain the D0 policy before final walkthrough. Run against the packaged final candidate, not a development binary. | Complete action matrix, screenshots, DPR, hashes, native/R12 reopen and undo/redo receipts are attached to the final SHA. |
| 17. U3 — independent CAD | U3.a–U3.c | Requires fresh outputs from the final candidate and selected independent readers. | ODA and AutoCAD observations include versions, warnings, open/Audit, geometry/attributes, Save As/reopen and LibreCAD readback. |
| 18. U4 — macOS package | U4.a–U4.c | Requires final source SHA and release owner/macOS 14.4 operator. | Package/helper hashes, mounted runtime, installed launch and worker-backed edit/save/reopen are recorded. |
| 19. F2 — exact-head qualification | F2.a–F2.c | Requires a pushed candidate containing all accepted changes. | Required CI jobs and triggers, skips, profiles, artifacts, relocation, file-version, sanitizer and packaging results name the exact final SHA. Prior-head results count only when the gate permits source-equivalent evidence. |
| 20. F3 — review and disposition | F3.a–F3.c | Requires behavior and evidence summaries for the candidate. | PR description states scope and remaining dispositions; human review is attributable; blocking findings are resolved or explicitly dispositioned on the reviewed SHA. |

#### Active packet progress

Packet percentages count only the open checklist milestones named in that
packet. Completed prerequisites are already removed from the denominator;
fixture preparation alone does not close its associated acceptance milestone.
After every PR commit, recalculate affected packet rows from the milestone
checklist alongside the section and overall percentages. A commit with no
qualifying outcome repeats its packet percentage unchanged.

| Packet | Open milestone IDs in scope | Complete / total | Completion |
| --- | --- | ---: | ---: |
| 1. Cache decision and C2.a outcomes | C1.a–C1.c, C2.a | 4/4 | 100.0% |
| 2. Cache admission tests | C2.b, C2.c | 2/2 | 100.0% |
| 3. Cache implementation and format qualification | C3.a, C3.b | 2/2 | 100.0% |
| 4. Cache cross-platform qualification | C3.c | 1/1 | 100.0% |
| 5. Fit-source decisions and verifier bounds | A1.b, A1.c, A3.a | 1/3 | 33.3% |
| 6. Fit compatibility | A2.c | 0/1 | 0.0% |
| 7. Verifier implementation and qualification | A3.b, A3.c | 0/2 | 0.0% |
| 8. Fit-edit contract | E1.a–E1.c | 0/3 | 0.0% |
| 9. Authority binding | E2.a | 0/1 | 0.0% |
| 10. Transforms, callbacks and worker localization | E2.b, E2.c | 0/2 | 0.0% |
| 11. Supported edit transactions | E3.a | 0/1 | 0.0% |
| 12. Failure, limits and fit authoring | E3.b, E3.c | 0/2 | 0.0% |
| 13. Persistence and helper compatibility | P1.a–P1.c | 0/3 | 0.0% |
| 14. Cross-platform fit files | P2.a–P2.c | 0/3 | 0.0% |
| 15. Trim disposition | U1.b, U1.c | 0/2 | 0.0% |
| 16. Interactive acceptance | U2.a–U2.c | 0/3 | 0.0% |
| 17. Independent CAD acceptance | U3.a–U3.c | 0/3 | 0.0% |
| 18. macOS package acceptance | U4.a–U4.c | 0/3 | 0.0% |
| 19. Exact-head qualification | F2.a–F2.c | 0/3 | 0.0% |
| 20. Review and disposition | F3.a–F3.c | 0/3 | 0.0% |

#### Commit-sized subplans for packets 1–20

The packet vector above measures binary milestone acceptance. The subplan
vector below measures completed, reviewable work units inside each packet so a
commit can show progress before a whole gate closes. A work unit counts only
when its listed decision, test, implementation or external receipt is durable
and applies to the named SHA and inputs. A code-only commit whose required
evidence is pending does not close a milestone. Subplan percentages are not
additional weight in the 63-milestone total. Recompute all 20 fractions after
every commit, including unchanged fractions, using one decimal place.

| Packet | Commit-sized substeps and exit evidence |
| --- | --- |
| 1–4 — cache admission | Complete; evidence is retained in the [completed-work archive](offset_curve_2961_completed_gates.md#completed-packet-details). |
| 5 — Fit-source decisions and verifier bounds | **5.1 — pending:** decide ambiguous/stale intent, unavailable-edit presentation and refusal behavior. **5.2 — pending:** decide open/closed/periodic behavior and distinguish field binding from geometric validity. Completed 5.3 evidence is archived. |
| 6 — Fit compatibility | See the detailed packet 6 table below. Its 6.1 receipt is already complete; active steps are 6.2–6.6. |
| 7 — Verifier implementation and qualification | **7.4 — pending:** resolve stale and ambiguous fit intent, then pin branch and refusal outcomes. **7.5.2 — pending:** qualify stale binding, bounded-span outcomes and atomic refusal across source fields, display, bounds, undo and destination file. **7.6 — pending:** run the affected Release and scoped ASan/UBSan matrix on the same exact source/test SHA. Completed 7.1–7.3 and 7.5.1 evidence is archived. |
| 8 — Fit-edit contract | **8.1** E1.a: list advertised operations and parameter/branch provenance; mark unsupported operations unavailable. **8.2** E1.b: record geometry/derivative tolerances, topology and conditioning limits with representative input classes. **8.3** E1.c: specify unsatisfiable-edit feedback, atomicity and the chosen implementation approach; keep decisions separate from implementation credit. |
| 9 — Authority binding | **9.3 — pending:** reconcile prior binding tests against approved A1/E1 contracts, then close uncovered callback or source-capture paths; keep E2.a open until its full exit conditions pass. Completed 9.1–9.2 evidence is archived. |
| 10 — Transforms, callbacks and worker localization | **10.1** Qualify move and both rotation paths with independent locus/source checks. **10.2** Qualify nonuniform scale, shear, mirror, reversal and high-origin-to-small-frame transforms. **10.3** Exercise callback mutation and prove staged state is rejected or invalidated atomically. **10.4** Exercise worker localization and undo/redo; source authority and evaluated geometry must remain consistent after every transition. |
| 11 — Supported edit transactions | **11.1** For each advertised mode, pass preview, commit and no-op checks against the agreed geometry oracle. **11.2** Pass one-step undo/redo and save/reopen with complete source, attributes, display and bounds comparisons. **11.3** Cover each exposed add/move/remove operation; omit operations the UI does not offer. **11.4** Run the integrated mode matrix and record unsupported modes as unavailable rather than passing. |
| 12 — Failure, limits and fit authoring | **12.1** Inject refused edit, allocation/transaction failure and resource exhaustion; verify complete pre-edit and destination-file state. **12.2** Exercise open fit authoring through point edits, commit, document undo/redo and reopen. **12.3** Exercise closed fit authoring and all retained 4,096/16,384/65,536 bounds; document any compatibility change explicitly. |
| 13 — Persistence and helper compatibility | **13.1** P1.a: settle representation, request/carrier versions, helper mismatch and legacy tuple/schema behavior. **13.2** P1.b: pass request/result round trips and affected file cases for supported schemas and tuple shapes. **13.3** P1.c: pass malformed, unknown, stale, mismatched-helper and size-bound cases with geometry-preserving fallback. |
| 14 — Cross-platform fit files | **14.1** P2.a: create and hash fresh macOS fractional/high-origin inputs with source app and helper receipts. **14.2** Linux completes read, edit, undo/redo, source capture, generation and save/reopen. **14.3** Windows completes the same workflow on identical input hashes. **14.4** Compare independent loci and attributes across outputs; record reader/helper versions, tolerances and compatibility limitations. |
| 15 — Trim disposition | **15.2–15.14:** disposition observations M-01–M-13 individually; reproduced product defects need a fix and regression. **15.15:** qualify affected Release selections or document applicability. **15.16:** do the same for scoped sanitizer selections. **15.17:** rerun or justify each affected unpinned inventory. The completed inventory is linked below and archived. |
| 16 — Interactive acceptance | **16.1** U2.a: record the maintainer D0 grip/snap decision. **16.2** U2.b: complete create/repeat, source choice, properties, grips, restore and Trim action rows on the packaged candidate. **16.3** Record OS/DPR, app/worker/input hashes, screenshots and compact-control observations. **16.4** U2.c: attach native DXF/DWG and R12 reopen plus undo/redo, cancellation and unchanged-repeat receipts to the final SHA. |
| 17 — Independent CAD acceptance | **17.1** U3.a: generate fresh final-candidate outputs and hash the corpus, input, output and helper. **17.2** U3.b: record ODA version, viewport and Audit outcome for applicable native and fallback cases. **17.3** U3.c: record AutoCAD open/AUDIT, Save As/reopen, attributes and LibreCAD readback. **17.4** Reconcile reader warnings, exits and independent geometry across formats in one candidate-indexed receipt. |
| 18 — macOS package acceptance | **18.1** U4.a: build and hash the final DMG, app and helper with source, OS and architecture. **18.2** U4.b: mount and run the packaged runtime check, then record installed launch on macOS 14.4. **18.3** U4.c: perform an installed worker-backed edit and native save/reopen; record helper launch path and output results. |
| 19 — Exact-head qualification | **19.1** F2.a: enumerate required final-SHA CI jobs, triggers, skips and completed outcomes. **19.2** F2.b: audit final-SHA artifacts, profiles, assertions and worker relocation against the matrix. **19.3** F2.c: run applicable focused spline, sanitizer, file-version, build and packaging checks on the final candidate and record limitations. |
| 20 — Review and disposition | **20.1** F3.a: publish final behavior, scope and remaining dispositions in the PR description. **20.2** F3.b: record attributable human review against the candidate SHA. **20.3** F3.c: resolve or explicitly disposition every blocking finding and record the reviewed final SHA. |

**Historical C3.c artifact payloads (`83602ce0ff7b302721476cc10aaa348286b4a0e1`):** Both Linux and Windows x64 receipts identify the pinned R2018 input as 19,781 bytes, SHA-256 `435d451cb2006b5584bee9df157cf90fe41553b2b9b9a36f7c3dbd3f68834d22`, cache fingerprint `7a35cffa0c8578d7`, and one ellipse carrier with native-editable states and ellipse counts `[0,1,0,1]`. Shared carrier attributes are layer `C3C_SOURCE`, RGB `[17,31,47]`, color flags `0`, line type `1`, and line width `50`. These prior receipts remain historical provenance for candidate `83602ce0ff7b302721476cc10aaa348286b4a0e1`; current rebased-candidate receipts are listed in the following section. Output hashes are ordered `macos-input-no-edit`, `after-restore`, `after-undo`, `after-redo`:

- Linux x86_64: `a143e18123925b91a20137af955fdf471578463fd9cc4f1b1ecfbefe600d6673`, `0bc660f6e1b30c5b5ff63f813138fd1d8a7e3f0794fe8ea8ddf21d8bb0732619`, `420ab195f8dac5e2bb1ac65fffd84c095c503ee0db89d93175b4b2481955be5d`, `0bc660f6e1b30c5b5ff63f813138fd1d8a7e3f0794fe8ea8ddf21d8bb0732619`. Artifact ZIP is 33,259 bytes. Test-runner SHA file contains `abb3ef7a53f33b12dc20052da24eac09d3bbc84d3c901e16b1ecb4bc68570481`.
- Windows x64: `1f13839b48e4dcfbe55b885619e1d6012d3cdf91470f1b4d06f38d6b985f7e6a`, `9c6acda023e6403b6024e1330abf200f18660f139b2b7b5627a706e3e7a87612`, `fccf335bfe08b0334cb60b7c70466fee3a3396fce3989239a04838f89e1d9fff`, `9c6acda023e6403b6024e1330abf200f18660f139b2b7b5627a706e3e7a87612`. Artifact ZIP is 36,248 bytes. Test-runner SHA file contains `236442348D3AB445D04996F873DD55AF4D4FC45C2F36D442227CAA5D36419668`.

Linux and Windows selector logs and receipt-file hashes, artifact IDs/digests and the 163-assertion outcomes are given in subplan 4.2/4.3 above. The ARM64 job also passes its bounded tests, profiles and relocated-worker exercise; C3.c is x64-qualified because that ARM64 lane does not run the selector.

**C3.c artifact payloads at the rebased candidate (PR branch `c7298aa72ed09d2f2e9f647b9728f2400977c362`; product source `d7153f6f9052f488504f08f7051d195fc4d76268`; PR merge candidate `427750c3c92699d9746ed6d4762a1c20c57bcd23`; DWG/DXF run `47016297775`):** Linux job `143946621241` and Windows x64 job `143946620767` each report “All tests passed (163 assertions in 1 test case)” for `[lc-offsetcurve][c3c][platform-fixture]`. Both receipts name input size 19,781 bytes, SHA-256 `435d451cb2006b5584bee9df157cf90fe41553b2b9b9a36f7c3dbd3f68834d22`, native cache fingerprint `7a35cffa0c8578d7`, center `(0,0)`, major `(1,0)`, ratio `1`, angles `0/0.1`, distance `0.25`, `toward_center=false`, `cache_reversed=false`, relative tolerance `1e-4`, and attributes layer `C3C_SOURCE`, RGB `[17,31,47]`, color flags `0`, line type `1`, line width `50`. Both report native-editable states and ellipse counts `[0,1,0,1]`. Output hashes are ordered `macos-input-no-edit`, `after-restore`, `after-undo`, `after-redo`:

- Linux x86_64: `a143e18123925b91a20137af955fdf471578463fd9cc4f1b1ecfbefe600d6673`, `0bc660f6e1b30c5b5ff63f813138fd1d8a7e3f0794fe8ea8ddf21d8bb0732619`, `420ab195f8dac5e2bb1ac65fffd84c095c503ee0db89d93175b4b2481955be5d`, `0bc660f6e1b30c5b5ff63f813138fd1d8a7e3f0794fe8ea8ddf21d8bb0732619`. Runner SHA-256 `6c434ec2bb54138a83f18d723ccb6fbbda5e11e564cbefbd1c9c42a002ff8a86`; receipt SHA-256 `1f3ffa8a954ca710eaef23231105af40ba91707503d1195e82c074a42a2ba7ac`; test.log SHA-256 `e2c1993fb92e570446fbcea21d069ab32f945a71ae32a5192f7d34c49cb3acc0`. Artifact `15678739933`, digest `sha256:f777c7c7b96875b741d21ca1d2787dee8ff6c7af2f21ef38dd81d7469fcffe65`, 33,258 bytes. The full Linux job, including worker relocation, completed successfully.
- Windows x64: `1f13839b48e4dcfbe55b885619e1d6012d3cdf91470f1b4d06f38d6b985f7e6a`, `9c6acda023e6403b6024e1330abf200f18660f139b2b7b5627a706e3e7a87612`, `fccf335bfe08b0334cb60b7c70466fee3a3396fce3989239a04838f89e1d9fff`, `9c6acda023e6403b6024e1330abf200f18660f139b2b7b5627a706e3e7a87612`. Runner SHA-256 `8512abd41e9ee8847046be59bad3de8ee06199fd260c8ca307b4d01372fbdabd`; receipt SHA-256 `0a8aca0cf1829ca53d21f6c82924f67f4f89cc7077eda605a1ef5726ab427c7f`; test.log SHA-256 `1840399ea851ac32d78ae1483ea2b473ffd693a0bd6695c46113a37ab852dc14`. Artifact `15683948346`, digest `sha256:99092456901267a1560bac6d44626302e2db4197fe6f0cb930b4d01372fbdabd`, 36,245 bytes. Selector, profile and artifact-retention steps passed; the separate worker-relocation step remained active at the recorded snapshot.

Linux and Windows output hashes intentionally differ by platform; both reproduce the same shared input, cache fingerprint, metadata and state outcomes. ARM64 job `143946621140` passed bounded tests and profiles but does not execute this selector; its separate relocation step was still running. Text Foundations run `47016297738` and Pixi run `47016297669` passed. Continuous build run `47016297772` remained active. These unrelated active jobs do not block C3.c and are not credited as complete here.

This subplan breakdown takes effect on 2026-12-02 and does not change the
21-gate or 63-milestone denominator. The packet 15 subplan denominator is
refined here from 3 to 17 work units: the earlier 1/3 snapshot at
`450699677690ca885363f5d2670d85ac298f4f13` is preserved as assessed, and the
same completed inventory work is 1/17 under the more detailed current plan.
The first subplan snapshot credited packet 6 step 6.1, packet 9 steps 9.1–9.2,
and packet 15 step 15.1. Subsequent exact-SHA evidence now also credits packet
1 steps 1.1–1.4, packet 2 step 2.1, and packet 3 step 3.1. A zero counter means
none of that packet's listed work units has yet been qualified; it does not
claim that no related code exists.

At the preceding update, packet 5's subplan denominator expanded from three
gate-level decisions to seven commit-sized work units: retain pending 5.1/5.2,
and split 5.3 into benchmark/cap selection, shared API limits, file-path
enforcement, API boundary regressions and file-path qualification. Immutable
progress lines through `1aaa21dbc9d4fcecdc6293e635e2d52b2c09422f` retain their
3/7 (42.9%) snapshot; the `9b7aab074` plan recorded 4/7 (57.1%) after 5.3.4.
The exact-SHA `13d1cb79656e6739573f4aba7d35351891359167` file-path tests and
Release/CTest/ASan/UBSan receipts now complete 5.3.5 and raise this subplan to
5/7 (71.4%); A3.a is closed. The 21-gate and 63-milestone denominators do not
change.

The subplan counter is a completed-work-unit ratio, not an estimate of elapsed
time. Do not advance it for an item that is merely planned, an unreviewed test
that has not passed, or evidence whose source/input applicability is unclear.
If a later commit invalidates a completed substep, decrement the counter for
that commit and name the invalidated substep in its progress line. Where one
commit completes multiple listed units, credit each only when its own exit
evidence is present. A planning-only commit repeats the current subplan vector
unchanged.

| Packet subplan | Complete / total | Completion |
| --- | ---: | ---: |
| 1 | 4/4 | 100.0% |
| 2 | 2/2 | 100.0% |
| 3 | 2/2 | 100.0% |
| 4 | 3/3 | 100.0% |
| 5 | 5/7 | 71.4% |
| 6 | 1/6 | 16.7% |
| 7 | 4/7 | 57.1% |
| 8 | 0/3 | 0.0% |
| 9 | 2/3 | 66.7% |
| 10 | 0/4 | 0.0% |
| 11 | 0/4 | 0.0% |
| 12 | 0/3 | 0.0% |
| 13 | 0/3 | 0.0% |
| 14 | 0/4 | 0.0% |
| 15 | 1/17 | 5.9% |
| 16 | 0/4 | 0.0% |
| 17 | 0/4 | 0.0% |
| 18 | 0/3 | 0.0% |
| 19 | 0/3 | 0.0% |
| 20 | 0/3 | 0.0% |

#### Current code and commit-ready handoff (2026-12-03)

**Small full-knot gaps:** `760954aef17ebe90b9f639caeaede383f9e104ed` fixes a defect where the parent `817f711cfc6c0bd8bddfd8cd206ee2ff944632cc`
treated a `5e-11` gap as continuous in both display and R12 stroke; the
respective baseline logs have SHA-256
`f82cfd90e9e677454952b1644b1be2ea1bee4f45bf5018fdaeed9d182fe1cccd`
and `e43c8033b666360d17297bb1ceacdd9c025773ea61e94bfa26a8c98ee6c5c3f7`.
The implementation compares the adjacent represented controls exactly at
full-multiplicity knots, while retaining prior handling of other joins.
Release passes full `[RS_Spline]` 8,082 assertions / 85 cases, affected format
15,640 / 30, existing R12 matrix 2,919 / 7 and `[lc-offsetcurve]` 1,133,566 / 59.
ASan/UBSan passes full `[RS_Spline]` 8,082 / 85, the new R12 case 6 / 1 and
the existing R12 matrix 2,919 / 7; leak detection was disabled. The R12 matrix
is a focused runner linked against the rebuilt library; other selections use
the corresponding rebuilt registered targets. Release spline/format/R12/native
log SHA-256 `72f1a214920b9ad1eae2f86cecc0d3921e38613990c711a7f3c248ec32686a4e`,
`27a91553f8c49b0746a406b2a92c5c6cf94bc7bcd464330970a043167d9da516`,
`66add163fbc450abd931da1b22a98a7fd8a3d557b2adb51f6de54fa5433eb132`,
`734fe2df6ab6dd0fa6f9b70eeb1c9a4b6d5d84ddc95bc6260876686303dbebc2`;
sanitizer spline/new-R12/R12-matrix logs
`ea67846a64308a801befc648b39e28d579faf653788d1bd75644d3e6357dbdd6`,
`e5e8356cf12a4084f508ce1f5073e8d82ce6bd27ee1f564483e15e39f084b12b`,
`c95987b69eb80892124c059b6b5e7276ac98c571091bb2f45795d29ad7ffa889`.
The source and two changed test files have SHA-256
`a88902a554a98b214cde8a2c943f978af0dd7b1506b3179199e9e51d592aac91`,
`38bfbde4e1132645855f090ac9dcafaebc3035ecefa1246823061bdb926bde80`,
`9f3a6419d59e99f3656eafa477ebfc94acf7e64fef45be740cd1242073766fe9`.
This requalifies the affected S2 display and R12 behavior on the local source
tree; exact final-candidate platform checks remain under F2. Explode and hatch
still require component-aware handling, and the separate close-knot and
high-origin limitations remain open.

**Replacement preparation:** `ab58dd89874d2f8448c991d6baf2b58f9a4ace30` classifies document selection domains
by their actual C++ type before retirement, without calling overridable
`isDocument()` methods or assuming an arbitrary entity is a document. The
baseline synthetic test invoked those methods unexpectedly (log SHA-256
`d2124d685b8a8720c49a5486caf3d4cc5bb04a43195d229cf14e017b42392055`).
On the local combined source, Release and ASan/UBSan each pass the complete
replacement suite 114 assertions / 8 cases and spline move staging 123 / 5;
Release text-source passes 2,920 / 33. Leak detection was disabled. The
Release replacement/move/text log SHA-256 values are
`7c174f6f53ff9afa6bc76adbf1fef716921be5a0ef4ca81a23ff4140cb5238f9`,
`b914caac7571db2912c98e95d4777d8eb651b4c6b422e709a8c02333b1f75e26`,
`2aca81f0fc9e1a62c60a89c8c21fa98f2a3210714cb23427522f290f35582c64`;
sanitizer replacement/move logs are
`ff94b633ff7a6d24cc3e8624bf308325eb167d460dc85caeced5fabd3468ad3b`,
`13155aa8926ceea5b11827676c7347f7854883beb1581a60a00582f433320234`.
The changed production/test files have SHA-256
`9d57be09cc25447aa187362aef0dac26ca0bf82a8acda19304fb48aa321298a1` and
`f820c27e6bf1d88982e33bfc3a8700fc91361c0d70acfc5761046c91700106ab`.
This is a prerequisite, not an atomic-preview fix: default retirement may
still run old-child destructors before a caller publishes its own fields.
Resolve that ordering and test observer reentry, action lifetime and exception
outcomes before closing H.4 or the preview transaction.

**Spline retirement ordering:** `406eb6f474c7d3061308c3a016b2092f201d0c8d` makes a staged spline replacement reject nested
document domains as before while deferring old-child destruction until after
the new definition, fit freshness, display and bounds are published. A
baseline observer saw the old definition during retirement (log SHA-256
`6a55938dc7eae58b8108da037052150c9c2fb62aec30177841310300da565115`).
Scoped mixed-object overlays rebuilding the changed spline and container units
pass in Release and ASan/UBSan:
retirement 19 assertions / 3 cases, move staging 133 / 7, full `[RS_Spline]`
8,101 / 88, and replacement/container 120 / 9. Sanitizer leak detection was
disabled. Release retirement/move/full logs have SHA-256
`a6940dde0979ef6abaf079d4b5deafc8a731f4d4f5a700fc2a12c058d0f574a3`,
`fadc20647054623ff6b316ff09872ddf885061ccdd7e87a730ecee6cd94d4323`,
`34c6fcb6663db6effcaa94349d34eecced83a854cf113ebfb51a41a4db47088c`;
sanitizer equivalents are
`3587db8d04de68dcc890eec8be93cf495846b36364d18cd204433206e12c08c3`,
`3ffbf712104d1aea5c4ea00f92dd330f7f3e5906f5564c3ee6712c7cf9c66a61`,
`4253071b6a3c9c0017a7cf97787fb354c332f3dd15ad0050fdc050d75fc8225a`.
The current source hashes for spline and container implementations are
`aff4a4a511bacdacd09f3d8995a80136860c1edd960ace685d2d19fa99199569` and
`fedbb30f0616b95be9008907651ebf356db8749fe392cf3ddcd2c27ff8015460`.
On the combined code at `406eb6f474c7d3061308c3a016b2092f201d0c8d`, rebuilt
Release and ASan/UBSan each pass full spline 8,101 / 88 and replacement 120 / 9;
Release replacement/failure CTests pass 2/2. Release build/spline/container/CTest
log SHA-256 `5ed7f0d8baec0a08444fa906859cb93921e422903c8fe828057f7bfdb0ec089d`,
`8b3464af7bd9f27477b6e2521944462396078a93bd6939eaa5dc66b6a1d751c6`,
`9349274a7bf4590aae589aa3241e9319c1929b4bc908f600f23366fd9a33dda7`,
`8b4740c27cf1f69b58b025cea092518dfb412ad7c5af9f958d326fc857fd4b54`;
sanitizer build/spline/container logs
`3db1ca703f81bd182f1eb33c5fcdd35daf43e6e8c6a262b47ce10d6e702755e1`,
`5a18d7c09e0b8110b047ce61c0d237258d9340ade0c268b97813fc2ca43f16c2`,
`6de1fcf0f19afc4d0a476514da3c58e92ac5728c7746abeffcdb9154efd35ce6`.
Leak detection was disabled. These results do not close H.4 or qualify preview
publication; final-platform evidence remains separate.

At this handoff, the published pre-rebase PR head was `f72324e4c7a928199cdff94a6aa4ed20e938b322`; the rebased candidate `c10f0add98a3a2deb9f93308016ee2626e36f368` was published and extended through `c3df464b829d72616a42509ea4fba8cb82dcbb83`, based on `origin/master` `98c81a6ab3c472276e8a8006237ac1e35addd1f8`. The 4,943 non-merge patches are range-diff equivalent and all 15 merges remain; historical receipts retain their original SHA and must not be called exact-head evidence. Recheck remote refs before publication. No acceptance count changes from the rebase or partial slices: closeout 26/63 (41.3%), gates 7/21 (33.3%), cached-dimension subplan D 0/8 (0.0%). Packet 5 subplans are 5/7 (71.4%); 5.1 and 5.2 remain open.

| Next slice and entry condition | Implementation handoff | Evidence and credit rule |
| --- | --- | --- |
| H.2a — scaled quadratic length and inverse | `f9538e441301e999f4c643f67b669772bbd2a9f5` normalizes XYZ derivatives, integrates with bounded adaptive refinement and inverts with a bounded bracket; it also checks inverse results before midpoint/pattern evaluation, handles finite extreme-coordinate interpolation and refuses a last-segment overrun. A 342-case independent 100-digit near-cusp sweep found worst relative error `3.80e-16` and no depth exhaustion; this is evidence, not a proof. | Scoped Release and ASan/UBSan pass focused 129 assertions / 3 cases and full spline-points 4,968 / 55. The quadrature agreement test is heuristic and depth exhaustion has no status; extreme partial intervals can underflow before rescaling. Qualify bounded error and unrepresentable outcomes, broader high-origin callers and final platforms. A single-host 20,000-inversion benchmark found straight and near-linear paths about 2–3× slower and a significant near-cusp cost; conduct representative UI/load and memory measurements before H.2 credit. |
| H.2b — remaining paths and performance | Map `LC_SplinePoints` intersections, nearest queries, trimming, evaluation and bounds to shared arithmetic; extend local-frame/scale-aware operations without changing segment ordering or silently publishing nonfinite geometry. The bounded integer line-projection fast path is already committed; preserve its rational fallback for other inputs. | Cover positive/negative high origins, tiny and huge spans, XYZ, repeated/zero spans, near ties, segment ordering and state preservation with independent oracles. Compare representative ordinary and fallback workloads on the same idle build and record platform, source, binary, workload and allocations; the preliminary timing below is not a performance gate. |
| H.4a — spline move publication | `d4f794d1c` stages an owning spline's display before replacement; `f35e01968` tests an observer that deletes the moved source. `8978c4bf6` also refuses distinct adjacent controls or fit samples that collapse under translation and preserves selected display children for a validated zero move. Inventory every `tryMove` and legacy void caller; state supported owning/non-owning and fit-binding outcomes and check failure propagation. Keep notification after publication and never dereference the source after callbacks. | Test unchanged definition, display, bounds, selection and binding on prepublication refusal, and complete observable state on success, including stale/current fits, subclasses, aliasing, invalid input, observer mutation and deletion. Qualify group, hatch, INSERT, preview/commit and undo/redo paths and platforms. A callback after publication is a committed outcome. |
| D.3a — isolated glyph-source ownership | `2b50cbeb4580c7b015d7eebaeebe189acc036f40`, refined by `60dad7b92acaa97845c14cfab9d7cbe2d7b76a5c`, snapshots supported retained MText trees into owned glyph lists, rejects explicit layers, unsupported or aliased trees, and logical parentage the clone cannot preserve, and preserves destination ownership during base assignment. Owning container and block clones clean up partial children on C++ exceptions; source lookup and copy work share explicit caps. Rebinding invalidates the old cache before releasing the owner, whose listeners may delete the glyph. Shared ownership uses the entity pimpl and adds per-entity storage; older inline callers and mixed-version/plugin behavior remain unqualified. | Combined-working-tree Release and scoped ASan/UBSan pass focused 303 assertions / 5 cases and full text-source 1,561 / 21; sanitizer leak detection disabled. Tests cover source destruction, extracted and cache-free clones, assignment, unsupported trees, work cap, throwing children and listener deletion. Allocator/Qt-internal failure injection, destructor reentry and mixed-version compatibility remain open. This primitive does not close D.3 or admit dimensions. |
| D.3b–D.8 — retained text and dimensions | After D.3a, stage retained text-line metadata and geometry without regeneration; then stage each supported dimension definition and stale visible children, resource closure, destination rebinding and transaction, in D.3–D.8 order below. Keep unsupported types and transforms refused until individually qualified. | Use real multiline and stacked glyphs; close source and clipboard independently, draw/select/re-edit, compare definitions and display, and test failed staging, callbacks, table collisions and undo. Complete each D row only on its own end-to-end exit evidence. |
| Fit authority and final integration | Bounded-drift cache admission is settled in C1; stale fit-source persistence and editing authority remain pending the outstanding decision. Continue attributable Trim dispositions and slices independent of that decision. | Apply the selected fit policy after decision-linked tests; finish the affected file, worker, UI and platform matrix on the final candidate. Each commit carries the full progress vector even if counts remain unchanged. |

Recent scoped receipts (not final-head qualification): the integer fast path's ASan/UBSan focused selection passed 340 assertions / 2 cases and full `[LC_SplinePoints]~[.slow]` passed 4,815 / 51. On one host a 10,000-call Release scratch benchmark measured bounded integer projection at 0.051 µs/query versus 1.569 µs/query for the rational path; before/after log SHA-256 `57a9a4cf79e55193e4c164b134e422b5f6da5e4cc97599ef228cbed8c76259f3` / `ac4fae048c0b8fd788d8ae1661967413fe128d3f83ea66fad2db0096452dda53`. Move focused and full `[RS_Spline]` scoped ASan/UBSan passed 84 assertions / 4 cases and 7,881 / 81, with log hashes `392e36b62a7c574cf71356c927da38d3b840fbaa294ed125a1f9f78827a399ec` / `846b8f99bb31a6164b21820ea1a3a92c11e7a2be7930afefee279cc1005e1550`. A preliminary move microbenchmark showed additional work and allocations; qualify interactive performance and memory before closing H.4. Quadratic length scoped ASan/UBSan passed focused 24 assertions and full spline-points 4,839 / 52, with log hashes `1a485af85de686e6af3e10fba4eb88cb22a90f68d57708c6ff802f7c2451099c` / `296426b9cdee9740c1afe5f37571e6fab23852358acfc5c1967d864a70fd25de`. These are source-equivalent scoped runs, with leak detection disabled; do not substitute them for final-candidate or platform qualification.

**Latest partial-slice receipts:** `8978c4bf6230649d52482bb14bb32d2a69cff466` passes scoped ASan/UBSan `[RS_Spline][move][staging]` (123 assertions / 5 cases) and full `[RS_Spline]` (7,920 / 82). Focused/full log SHA-256 `331432319eb40878fa618c2f6388e5bf225ec493726e1ae96a5dc600bab2f2bf` / `cabcf088dfb217d84e2c1a25a638534b173536f83543f1702c9418c88e6ea319`. A zero move still prepares a detached display and can refuse on preparation failure; the local-pair test is conservative and does not establish general fidelity. `2b50cbeb4580c7b015d7eebaeebe189acc036f40` has combined-working-tree Release focused/full logs `1b122a662723787f196df47166f527f87870552f3c426a610a7e4cee8c173403` / `471d0bb6cab9110878af2e7e7af8c73510a667aedc3a18d2819160895393c684`; scoped ASan/UBSan focused/full logs `41e97af26cdb9e337b697040fcac3db8bc2b0e9a969dab68e1fa42bd6a5f8cb5` / `aa374af009948cc65b2f6b5117943a43fef3e57b711fb21a935f2318bee24230`; the registered text CTest passed 1/1, log `637d97ae04facd39254e3189076f2d58a568469e72dd79e15aadb987e0fe1aa3`. These are scoped or combined-working-tree runs, not final-head platform qualification; leak detection was disabled for sanitizer selections.

**Scaled-length source-equivalent receipt:** `f9538e441301e999f4c643f67b669772bbd2a9f5` source/test SHA-256 `7cf7a0ae6323e6042d9d2819eecc5c0879bd683a52ed935e9ffa4bfabfaa0718` / `d23d66147bea839cb732ab15b34ad6066b0ef37212f3e16628a163001367cef7`; scoped Release focused/full log hashes `458f2226cf3639f07b59403d8d3195e2f4c44b599ac7b14853ad869acb1c5baf` / `191170c063f65b79293742fe0fda7e85d01fafdd7965c44a5249b970c6c67a84`; scoped ASan/UBSan focused/full `c9ac5da73f9b09f7290a1c75ca4c603b84c81b216b7afd45c3eb0b106a487d05` / `aa6eff91eaaae15dff58c09e68b2f7eb3997969ca51fe73f98b10576b6662ba2`, leak detection disabled. Decimal sweep log `9bb1a731e1a00b4cb3c045a248e82db02790f293493060760855d16dfee060f5`. A same-host repeated scratch benchmark measured 20,000 inversions: straight 1.14–1.15 to 2.60–2.65 ms, near-linear 1.24–1.34 to 3.46–3.57 ms, ordinary curved 13.43–13.52 to 10.61–10.78 ms and near-cusp 1.21–1.29 to 126.76–128.28 ms; the previous near-cusp results were inaccurate. Record representative load and memory before drawing a general performance conclusion.

**INSERT refusal test reconciliation:** the retained `821c79556` scoped sanitizer runner reproduced the old bounds case's nonfinite-line expectation failure (16/17 assertions); `821c79556` had already added pre-expansion nonfinite line refusal. `d98eb10ebb9341a7882a53134ba375bfb3a51cf3` corrects the test to require unchanged insertion point, count, bounds and source endpoints on refusal while retaining success checks for the other cases. A scoped Release overlay passes the corrected bounds case 39 assertions / 1 case and six adjacent selections: 5,193/3, 113/6, 48/3, 2,069/42, 2,086/43 and 298/13. Historical failure log SHA-256 `46e3be4be2f1ffc6f2127a2b134c191dbe88f4eb873d212d3084407a98f523c3`; final combined registered CTest remains required.

**Retained text parentage:** `60dad7b92acaa97845c14cfab9d7cbe2d7b76a5c` refuses alien logical parents, including nested text-line cases whose ancestry cannot be restored by the existing clone constructor. Real stacked text and its glyph-to-MText relation remain supported. Detaching the root does not transfer inherited layer or pen appearance; callers must resolve resources before depending on appearance. Scoped ASan/UBSan passes owned-glyph 351 assertions / 5 cases and full text-source 1,626 / 22; focused/full log SHA-256 `9205f10c74fcba315587e3f8694838bb0f8d2f6db04cec436546e3c982df8b25` / `200feb7df01584def2fcbc7e22655a95c1c44804ef74fd692a0c811decae58f0`, leak detection disabled. This is a pinned overlay, not final-head qualification.

**Combined Release receipt:** macOS arm64, source-equivalent code/test candidate `60dad7b92acaa97845c14cfab9d7cbe2d7b76a5c`, plan-only head `56301b15fe4b8a7c301b7770bb2da86881d975c4`. Rebuilt `librecad_text_source_tests`, `librecad_hatch_tests`, `librecad_offset_creation_publication_tests`, `librecad_offset_creation_action_tests` and `librecad_spline_mirror_tests` against the combined library. Eight registered text, INSERT and high-origin CTests passed; full `[LC_SplinePoints]~[.slow]` passed 4,968 assertions / 55 cases and `[RS_Spline]` passed 7,920 / 82. The first CTest run used an old action-test binary and failed the already-corrected INSERT expectation; rebuilding that actual target produced the passing rerun. Combined build/action build/CTest/spline-points/spline log SHA-256 `9dda5a09c4be25753a798f6204e1bfac4ccca2b11835f403d08c6da81e1f7bc0`, `f120413e4df473e31c2659b3061d6a836577aa34be6c21842e9a0f32de8387e6`, `39631b824c973ab432ef97bf8f2f9f747e019edf94c1a5043bb858b2a7623ad8`, `57b4c3cc6834ca45f91a67bdaebdd3f8b901d64c2f0940df49abeec1617404a7`, `bb8749315ecfb5dce0bd3a336ad334a3f26e705da0b5b9f913af4273e9a2dfe5`. This is local Release evidence, not the full platform or final acceptance matrix.

**Retained XY translation slice:** `49ce9179e4c7f4becc059633b9be7b5d76a4c974` adds a detached, status-bearing XY translation for supported owned MText, text lines, glyph INSERTs and primitive caches. It retains stale arc endpoints/bounds and line lengths, rejects unresolved external handles and unsupported display documents, and repairs cached composite-block metadata. The per-coordinate additional rounding error is bounded by `256 × epsilon × min(root XY extent, smallest primitive feature)`; point/degenerate features require exact additions, unsupported floating-point modes and nonzero Z refuse. Independently distinct features may merge within that bound; whole-curve topology remains unproven. Inherited root appearance is not transferred. Scoped Release and ASan/UBSan each pass owned-glyph 1,115 assertions / 8 cases and full text-source 2,390 / 25; sanitizer leak detection disabled. Release focused/full log hashes `46bd3e35d9a96dcdac8ceb448c6f3778c9201d13e739205cc22b03bd16838696` / `8ea48ac00bfa1690d1b7fc18d5a477a71fffc2a0b0bab91925502d83a9dadddf`; sanitizer `1abf70bd5e7e8ddab855a9ca75922cb322a41c8d7b8368651543ef2398ca5b74` / `513d229c6a9e38fda434eda5d4bed2126e89aefa0a6fe797a8d9ac7cd1d04026`. The directed-rounding refusal was executed (6 assertions), log `2df5e44d1d1e9fcba3d20bfada2ec1ef630c978858d38ad41f1e15eea39ad802`. Real stacked font (39 nodes) averaged 0.029 ms on one host; a 1,538-node fixture averaged 0.689 ms for a fractional move. These are scratch timing, not product performance guarantees. Continue D.3 with inherited appearance/resource mapping, other transforms, source/clipboard closure, reflow and integration; no D.3 row is complete.

**Scaled spline intersections:** `20206c984ffd35dac8f3835f9588aa35559c8076` uses bounded-grid and interval/FMA filters with exact-rational classification fallback for line/line and line/quadratic intersections. It preserves the historical inclusive line-line and strict quadratic parameter limits, rejects nonfinite inputs and checks finite outputs; cancellation-sensitive Cartesian results use high precision. Scoped Release and ASan/UBSan pass focused 193 assertions / 2 cases and full `[LC_SplinePoints]~[.slow]` 5,161 / 57; Release affected Trim selections pass 611 / 8 and 76 / 3, using an existing worker for the latter. Release focused/full/Trim/offset-Trim log SHA-256 `be6ab2114179f547cb2b193059e9ff36a2626c4141c16424824b00e5d5b06525`, `1839792e53d398d41cd361937bbec3c9b64b76bee7ccc7e6dd3c2124d54bd7ac`, `76ebd21cc1be05437f603387582127920978d3e777951e92d95b7139d7c9768b`, `04f9ad5867e62cea8fdf31615e39bcf253cec6d6b8a071b02b7f6d203c97e46a`; ASan focused/full `c6079fe10105391f247e8ed54dbdcb415d87cb28f32fdfa3779ca1e64bbfcd72` / `dd15db5252cc390a440bbb5ce1efe8c319af55d0447866e199ec5d72e9b78483`, leak detection disabled. A 10,000-case filtered/fallback differential had no count or coordinate differences in that sample, with 7.52% fallback; log `6dc925cb23bf17555b696cdd7aea82dc70d82057c89b71c742b28cfcd9084102`. On one host, ordinary fractional two-hit queries measured 0.145 to 0.921 µs, 31-segment queries 3.31 to 18.79 µs, near-tangent 0.144 to 11.59 µs and high-origin 0.062 to 4.31 µs; the old extreme-cancellation results were invalid. The high-precision result is not a proof of correctly rounded output for all binary64 inputs. An allocation exception can leave an externally supplied result partially appended. Interactive performance, nonstandard compiler modes, remaining intersection/trim paths and final platforms remain open; no H.2 credit follows from this slice.

**Move and publication qualification:** test failure after publication separately from prepublication refusal. Nested INSERTs in specialized containers still use legacy virtual moves; qualify specialized descendants, partial rounding loss and direct-move retained-display fidelity with source, destination and undo state checks before crediting H.4 or dimension integration.

**Retained-glyph refresh and visibility:** `RS_EntityContainer::updateInserts()` currently regenerates retained glyph INSERTs and can replace deliberately stale visible strokes. The unshipped marker prototype `/private/tmp/offset3193-retained-display-prototype.patch` (SHA-256 `32d0035df22e69e10c7402a5199b1c6b3c89e4c2aafa43e1ae95b8f4a26b1a9b`) distinguishes copied display from cache-free shells and handles explicit refresh/rebind, but its layer-thaw witness fails: the original glyph becomes visible while the retained clone stays invisible (14/15 assertions; log SHA-256 `a8e132e26849dd4a39c4858734acceb5dbf89e0df26e9c928177b8e73d21a7c3`). Expansion can bake inherited layer visibility into child flags; do not blindly make all children visible because source glyph geometry may be intentionally hidden. Preserve visibility provenance or define a qualified, non-destructive alternative. Also stage retained-glyph refresh transactionally before notifying observers: legacy `clear()` can reenter, throw or delete its parent during marker transition. Test empty retained caches, cache-free shells, mutable owned blocks, rebind, normal INSERTs and subclasses, freeze/thaw, failure, reentry and deletion before enabling this path. D.3/D.6 remain open. A later isolated draft
`/private/tmp/offset3193-glyph-provenance-wip.patch` (SHA-256
`3f14bfbd43d00a0a1a9c92e5835550fecebef09cfa072b80cba0d197f948396b`)
threads the caller budget through transactional refresh; its reported focused
mixed-object Release result is 108/109 assertions, still failing inherited-layer
thaw. Newly added observer cases were not compiled or run. Visibility provenance
must cover nested descendants and direct flag edits while frozen; the flattened
flags alone cannot distinguish intrinsic hiding from inherited hiding. The draft
remains unshipped and earns no credit.

**Linear-dimension retained staging:** `ad26113bfef5d7dfd421863245640cc0eeca4a92` lets exact `RS_DimLinear` share the
aligned subtype's isolated XY-translation staging and caller-owned budget,
retaining subtype angles, measurement, override modes, definition and stale
visible children without regeneration. The focused linear case passes 136
assertions; full `[text-source]` passes 3,056 / 34 in both Release and
ASan/UBSan. Four registered text, replacement, replacement-failure and spline
CTests pass; leak detection was disabled for sanitizer runs. Release full and
focused, sanitizer full, and CTest log SHA-256 are
`f5b03302ebce20d50c97e244ff3bfa3233ca9b95a873cc439124d3e0f9abf254`,
`e76893c2d3a97f4a4d7e10c49e9f6988d9ffd328b571395767f2b2e5dba6e539`,
`00a99e396d74a5122a2b0b5d15c0b1f7b612df26538f3aefa24c8683afe2d768`, and
`ce1fb76a43ff13fe2855907c2771070547bf03f3bee27bd6dd411912005e70b9`.
The changed aligned implementation, linear implementation and test files have
SHA-256 `d5a0e7016e9f070fd87a5ae362861c34c0863dcca28420ac62cc2a9986ac0e6b`,
`a253ab57b0fb5bb52c4ac814bdc932070221b5952d55be68146749c89b938220`, and
`7922100f5c817beb1ed0e597102d210209e0d2cbbc8b681182cf285c9a3edce7`.
Explicit layers/handles, other transforms, inherited appearance, destination
resources, reflow and batch copy/paste are still unqualified; this primitive
alone does not close D.3, D.4, D.5 or D.6. The independent replacement and
allocation-failure CTests also pass 2/2 on `ab58dd898`; log SHA-256
`7bfdabff48452043f928d6e870b513559bf98c5e22833a3bc565d9bdb36e5451`.

**Next cached-dimension integration handoff:** `efba21d9284e82b1c8f20fb04f647836f93c00df` implements the isolated aligned-dimension XY-only staging prerequisite with a no-children shell, retained measurement/override and independently staged children. Extend only after its remaining scope is qualified: other subclasses and transforms, inherited appearance and resource transfer remain unsupported. Multiple retained labels now share one dimension-wide budget in `105d4f94797da048b413ad134e78cdc6d1da46ae`; the caller-owned budget in `c3df464b829d72616a42509ea4fba8cb82dcbb83` can span dimensions, but copy/paste has not yet threaded it through the batch. The font source lists belong to the text subtree, not the drawing's block table: extend inspector, dependency discovery and remapping with typed MText handling before integration, since `remapDisabledCache()` otherwise rebinds every INSERT to the destination drawing list. Preserve floating-point step order and admit only the qualified XY sequence. Resolve inherited text pen/layer, style and subtype fallback, overrides, fonts, linetypes and custom arrow blocks before source closure. Keep the existing conservative table/batch guard until dependency publication, reentry and rollback are qualified. Exercise stale definition versus visible children, source and clipboard destruction, style collisions, failure/retry and independent siblings. This work does not yet close D.3, D.4 or D.6.

**Implementation-ready dimension integration sequence:** (1) Inventory style overrides and source resources without publishing; preserve all per-group modification modes in retained snapshots and test effective-style behavior. (2) Give glyph INSERTs a typed MText/font-owned traversal boundary for discovery, graph selection, refresh and remapping, with a shared batch-wide lookup and clone budget. (3) Define and stage exact layer, style, linetype and arrow-block collision decisions transactionally; real imported aligned dimensions can carry explicit layers such as `DIM$LINEAR` and nonzero handles, so qualify their remapping rather than treating the isolated helper's refusal as feature completion. (4) Preflight both directly selected dimension roots and INSERT-owned caches, including unsupported transforms, before any table mutation; publish only after rollback and reentry behavior is tested. (5) Exercise stale display, source and clipboard closure, direct and nested roots, resource collisions, a later independent sibling and undo/redo. Keep D.3, D.4 and D.6 open until their full acceptance rows pass.

**Spline-pair implementation constraints:** the experimental certified segment adapter remains unshipped. Its per-pair budgets do not bound a query over many segment pairs, and legacy callers lack a refusal channel; introduce an aggregate query budget and propagate ambiguity/exhaustion to callers before relying on its result. A relative output threshold alone can allow large absolute coordinate errors for mixed-scale geometry; enforce and test an appropriate absolute as well as scale-aware bound, including a large-span intersection near the origin. Qualify floating-point mode assumptions, tangent/overlap handling and the existing endpoint tolerance; retain the old dispatch until the new path's whole-query contract is established.

**Cross-dimension budget prerequisite:** `c3df464b829d72616a42509ea4fba8cb82dcbb83` permits a caller to share transactional limits for dimension count, cached nodes, arrow vertices, style strings and retained glyph resources. A failed stage leaves the budget unchanged; the caller must stop on first refusal. The old overload keeps its per-dimension defaults. Tests cover two dimensions, every nonzero budget boundary, combined preview-byte exhaustion, and line-only and childless dimensions with zero glyph budgets. On macOS arm64, the combined Release build passed 11 selected text/INSERT/dimension/high-origin/action CTests and geometry 5,816 assertions / 65 cases; after the additional zero-glyph tests the rebuilt full `[text-source]` passed 2,920 / 33 and its registered CTest passed 1/1. Combined build/CTest/geometry and final build/text/CTest log SHA-256 `04365ccc895eb1f4eb19d1a6077f42836ad85214ca27c34a6f34c2fdfd2eec0a`, `9d209ce1cefe6dad98d80cf44a1e90693d87079cad16f0c72966e440dfa0a1c9`, `67ac40eb4ec31a261673cd7bed7d79036af32a1d31522f9152fa2555e1f10843`, `b3d5a54e957f220001aecefa57362025e38b45a04a48560cb209fb5c5345de41`, `833716e54554475d41660ebe397b74ddeffce64d7bea0919a2abec5c91241ab6`, `c0da94238818361746319dff488dc54c4642e21537b9aa8f28201a38e7875513`. The pre-control source-equivalent scoped ASan/UBSan overlay passed 2,881 / 32 with leak detection disabled and older unrelated objects (log SHA-256 `ba98814648748fa956a38cc2be84876a0191987ae90507e4487f19aebad1cb55`). This helper does not admit copy/paste or close D.3, D.4 or D.6.

**Multiple retained labels:** `105d4f94797da048b413ad134e78cdc6d1da46ae` stages multiple MText children within a single aligned-dimension snapshot using one shared node, text, preview-byte and lookup budget; it rejects duplicate direct child identities before cloning. Budget updates are transactional and a caller must stop on the first refusal to bound attempted work. The source-equivalent scoped Release and ASan/UBSan overlays each passed `[text-source]` 2,684 assertions / 31 cases, including two individually admissible labels whose combined previews exceed the shared budget, same-fixture success after clearing previews, source/font closure and aliased-child refusal. Release focused/full log SHA-256 `65c430ef5c6eba78c3fc22ceffdffdfa94e3b7bb95afe0b58d33d7e58e5afa01` / `05f8c13ebcca325c4010b7cd3d4e007ba37d255f1e228203336d335039ab1a02`; sanitizer focused/full `c0bb32d38f36287d6bafab03a0df2266b44c77f8446c3ebf1f1897e7e511cac9` / `25c71f518b2d352637a252e3726ff2795fd3910da925a076d2469804d447f7cb`; leak detection was unavailable. The sanitizer overlay reuses older unrelated objects. On code SHA `105d4f94797da048b413ad134e78cdc6d1da46ae`, combined rebased Release passed 10 selected text, INSERT, dimension-arrow, high-origin and fit-budget document CTests, full `[text-source]` 2,684 / 31 and `[LC_SplinePoints]~[.slow],[dimension][arrow]` 5,816 / 65. Build/text/CTest/geometry log SHA-256 `0580b65eb2536b9b307e564d93181cfb14c21a52b135069da4e87d3a9985d775`, `f8445b0a753cf65ec20022877616ee149cdca673ab2fa4477e653e235709c883`, `5f2a2fce035a5f8b4533b61726cce5a6700203277a7108e5ee2c4a7137925469`, `473df06d5c6b036cb2285e87181689380c08ba8d80a01166f8aa9a8a297ca192`. The later caller-owned budget can span dimensions, but batch integration and resource transfer remain unimplemented; D.3/D.4/D.6 remain open.

**View-event budget refusal:** `dac22eaac8cf3726798727b148fbebae8c466342` registers a real `QG_GraphicView` mouse-event test: after a successful preview it installs an over-budget quadratic fit source, changes side, and verifies cleared preview, complexity feedback, unchanged source and selection, and unchanged undo/redo counts after click. The fixture deliberately mutates the source in place to reach this state; it does not claim that ordinary UI edits do so. On macOS arm64 Release the registered view CTest passed 1/1 and `[curve-offset][action]` passed 8,601 assertions / 26 cases. Build/CTest/full log SHA-256 `674fb2b08d9a7e47ca16f95629c58cf78fd141bd61d6578e16572463f655304b`, `a9259751ed43542663b197aab5e6e28bae7fddf3e9ce6c47c2601a4936be1101`, `54c380f09c1ba53e14e81cdccd43cd2ebe2e5a24cb396820c381eea254bb2f4c`. An empty undo section advances the mutation epoch even when history counts remain unchanged. No milestone credit is assigned.

**Preview callback lifetime witness:** a synthetic derived line removes its own
selected document entity from a `getGraphic()` callback during direct preview.
The local Release overlay crashes and the sanitizer overlay identifies invalid
source lifetime in `segmentRuns`, called from
`RS_Modification::offsetWithOutcomeImpl`. Normal GUI reachability has not been
established. Release and sanitizer logs are
`/private/tmp/offset3193-preview-source-deletion-release.log` and
`/private/tmp/offset3193-preview-source-deletion-asan.log`, SHA-256
`57da91c94045985a7732b78b5411a086cd640deb779da080540b13c698a50961` and
`ef45e4d08b8c14d43024d6ca8b63e01fb9efe1f681e3ae81d961737e0f3b279f`.
Before using a source after a virtual call, either operate on a safely captured
owned source or establish a lifetime contract covering callback removal; a
check made only before the callback is insufficient. Add a regression with
ordinary built-in and unsupported subclass cases, action removal, descendant
traversal and postcommit notification. This is not final-head qualification.

**Close-knot stroke consumer witness:** the unshipped scratch patch
`/private/tmp/offset3193-spline-deep-investigation.patch` (SHA-256
`7e0953b47f93ab034a55031d346224eace0556b9577df44b253f64a639fca78d`)
adds exact fractional sampling and diagnostics to the earlier display
prototype. In a mixed-object Release overlay a subnormal-domain straight line
passes 62 assertions and an independently evaluated weighted line passes 36;
the intentionally failing diagnostic has 17/20 assertions passing: midpoint
and quarter-distance snaps are invalid, and its single stroke vector bridges a
`5e-11` discontinuity. Logs `stroke.log`, `weighted.log` and `diagnostic.log`
under `/private/tmp/offset3193-spline-deep-build/` have respective SHA-256
`20744ddf778f24a049861fb5fb05039f4f5fbc25d233022281536a3a277d81b4`,
`9b365cedfbc08dc01d4c90a3314c3e000a3b17a7cfc247c7c50dfe87fed38379`,
and `139d542899bd6408a09881325e595c9c5832d73b275efb9e4617afa753b5405d`.
Explode uses the single vector for preview and commit and may delete the
source; hatch import fits a single edge from sampled points and can drop an
empty result. Implement component-aware output or explicit atomic refusal in
both consumers before enabling this representation; account for small-gap
endpoint snapping and preserve original geometry on failure. The scratch
patch deliberately contains a failing diagnostic and must not be applied as-is.
A separate local component sampler preserves exact span fractions and separate
components in 36 focused mixed-object Release assertions, including rational
weights, a small gap, coincident endpoints and unchanged output on a vertex-cap
failure. The investigation patch
`/private/tmp/offset3193-spline-deep-components-investigation.patch` (SHA-256
`3af14145c4c968653f6cb7999e53ac9371d6fa12e719150ee1937797fc46e885`)
still includes the failing diagnostic and single-vector experiment; it does not
qualify approximation error or any consumer. For length and distance snaps,
carry `(source span, local fraction)` through integration and return evaluated
coordinates directly, rather than rounding an unrepresentable source parameter.
For offset, carry the same tagged provenance through splitting, topology,
reconstruction and persistence with correct derivative units, or refuse
without changing the source. Check representability at each external boundary;
the primitive alone does not make Explode, hatch or offset complete.

**Direct preview freshness follow-up:** a separate action witness moves an `LC_SplinePoints` source in place with its public `move` method while the Offset action is active; hovering again on the same side and distance reuses the old preview because the synchronous cache key is pointer/side/distance. Reproduction patch `/private/tmp/offset3193-stale-preview-witness.patch` SHA-256 `1eecec9016803c74c7322a36535c3a25c7ab6e28d6afb57550566c862f6f2e05`; failing log `0a4cd051f6385ce6e133c9bc4b19f5b96fc669249c0444334bfa53d2d3112398`. Ordinary property editing normally replaces the object, so normal UI reachability remains unproven. Before reusing direct previews, validate a bounded source and document snapshot for every supported built-in kind, with a no-cache fallback only after selected addresses are proven live; unsupported subclasses, failed capture and oversized inputs must not cause stale-address dereferences. Refuse preview if membership cannot be established. Keep worker frozen-source keys and direct live-source keys separate; invalidate before releasing owners, and revalidate after generation before display. Exercise unchanged cache hits, in-place changes including same bounds, source deletion/reentry, selection and metadata changes, polyline children and worker transitions; measure hover cost. The updated unshipped guard `/private/tmp/offset3193-preview-guard-prototype.patch` (SHA-256 `1e6834f2a58c2318a006ab90118fec67a5444fda01426c5734e308bdfd2c18fd`) checks liveness before promotion and passes a four-case Release overlay (52 assertions) including the stale-move witness, unchanged reuse, unsupported subclass and removed selection. Tests patch SHA-256 `7b249d481ca0695147a88689758fd8bf699ebc2c6108b2f2db5c8d2bf0d560db`; log `9ad0dd40a76f04728d897f662143b1e0333063f77dfaefe8b24bf4002ef30c44`. Address reuse, callback and action lifetime, exception cleanup, exact-type metadata, all-family coverage, worker transitions, performance and sanitizer qualification remain open; do not transplant the prototype yet. A later frozen-source experiment `/private/tmp/offset3193-preview-frozen-source-prototype.patch` (SHA-256 `59e645665ea4590518416b671d97a527d7816b865fb3be865f651d9cbe71a4c1`; test patch `c72c3abd4c30ede4e4ed6fca4919777337890527db5142797373e5e17a1272b7`) passed 9,200 assertions / 60 action and worker cases in a Release overlay, including reselected same-address replacement and same-bounds mutation. It remains unsafe for partial preview adoption after an exception and for source/action deletion during custom callbacks; keep it unshipped pending transactional ownership, pre-dereference exact-type/liveness checks, full source-family and sanitizer qualification. A later atomic-adoption scratch uses `replaceOwnedEntities` and passes 9,210 assertions / 61 action/worker cases, but custom-source callbacks, descendants and retirement reentry remain unqualified. Production/test patches are `/private/tmp/offset3193-preview-atomic-adoption-prototype.patch` and `/private/tmp/offset3193-preview-atomic-adoption-tests.patch`, SHA-256 `0009ab0dd9334a5ba9dee4baa4576af2318092f00f9fc2089e7ededa64796b8e` / `93a219df6d2a51f971382b7baa828049c7e0fffaacefd1e8cd367060bd56b730`. Three exploratory 100-hover trials measured 4-point baseline 3.13–3.23 ms versus 3.79–3.84 ms and 200-point baseline 67.2–68.5 ms versus 71.7–72.3 ms on one host; these are not performance guarantees.

**Quadratic tangent budget classification:** `2b353d3d9984fb0f649a1b1293021bee2af4101b` moves the generation pair-budget decision after bounded endpoint and tangent validation, so eligible inputs below the separate global work cap report `InvalidSource` for a mismatched endpoint or direction and `LimitExceeded` for an otherwise valid over-budget source. Inputs exceeding the global cap may still refuse before these checks. On macOS arm64 Release the registered direct/worker/document CTests passed 3/3; direct 35 assertions, worker 18, document 121, and full `[LC_SplinePoints]~[.slow]` 5,296 / 58. The document test exercises preview and a sibling's commit/undo/redo, not the interactive UI. CTest/direct/worker/document/spline log SHA-256 `50fbd85c998a1a01d30491e0c1febca0fb5295541c01ef1edbaf0d77409645ed`, `f1d5103e452042ba14e47f77acf53e382a76ea27c290e3de1e5a4d9c26a71abc`, `14ff4f7b5ff0adfdb5210d22ee9f6d22c09e957710c0022bd7e24c9c2c8e2315`, `60ff1085e325701633e2acd20c245969ddb707f8200084ae3f9da8272be88b69`, `a2afff15cf5b4f1fc9121b556febd8e555f75857fdbfb8a0c94ed746c6c5f9c8`. Source-equivalent scoped ASan/UBSan overlays passed direct 35 and document 121 assertions; log SHA-256 `ce0b34ffc7ebaaf750068cff9f07a36cadf1adf483527ae1061278bfcba084ea` / `d941be0027b2814ef848737ff44914be923952d328e4425c3f8580f0628b795c`, leak detection disabled. They reuse older unrelated objects, so do not qualify a clean same-SHA sanitizer build.

**Clean sanitizer follow-up:** source/test SHA `5574b0efd000149c16fcfb04c52dd2ac5298a6e0` (source-equivalent to subsequent documentation-only `5d3b8708f153504525329743e6365b0c2d207b77`) was configured and built clean on macOS arm64 with Release, ASan and UBSan. With leak detection disabled, the registered fit-budget direct, worker, document and view CTests passed 4/4, respectively 35, 18, 121 and 29 assertions. Configure/build/verbose CTest log SHA-256 `414097d8f0b28c7e4dd1e5bd8b7fb73703cf1a58f8539bcd5ed9db5118df2e7f`, `02b71eff29d10a8eba5ddd091c3e51bf1f46b11a24cc77baa9d3f847fb40f1b4`, `2774fa9b7441980321bd5926b70d04f2da12294c825b8f1e56398de769e1efc9`. Native/worker-kernel/action runner SHA-256 `cd31948e8ad800e5603554d717166bfb70edcc173c215fc16953d3633c42753b`, `57580a6cb11cc01ef140894283ded1fce5931ead7b1ce05be77ad00c68909330`, `74e1375fff2de57f7ee3567224e3546887b7f3cb84ba50bfe5d16f232b8ce6c8`. This qualifies these selectors on that source; stale-binding, full affected matrix and final-platform acceptance remain open.

**Budget cost and compatibility:** three one-call Release repetitions on one macOS arm64 host measured 514-point straight verification at 58.9–60.3 ms and curved at 145.4–147.3 ms; these are exploratory, not interactive latency guarantees. At 515 points both examples passed the legacy no-argument verifier and were refused by the generation cap. The retained benchmark is `/private/tmp/offset3193-fitbench/bench.cpp` (compatibility source SHA-256 `105f082893d7fdd2dc5b0726335ef582b81c798caed950c95865fce9d5b46d73`; the timing-only version has SHA-256 `0678ff542f510d1840b23c16d6d7d6d797efafca288bfb486c8c1ef73185eb25`), compatibility log `323d686f32555ad848cb116b15d7f29748a72199b3a8f5daf50679e8450426c7`; repeat logs `48bc022b72d9fd958245e9ce82e86deea7d94eb86927f91dd8c867cda41d2f0e`, `b0a05468a95b4b427938a0836793a1779d8a01dcb15f3c365d333bb2d4d33926`, `00ce50d64120de8704223758d06979fcda6d42c9aedaf1850083740cabe3058c`. This is a real narrowing for larger constrained sources, not proof that the cap is acceptable for all drawings. Keep 7.5.2 and A3.c open for the complete caller, policy and same-candidate evidence.

**Close-knot clamping and import dependency:** `LC_SplineHelper::clampPreservingShape` currently treats distinct knots within `RS_TOLERANCE` as identical. For degree 2, knots `[0,0,0,5e-11,1,1,1]`, X controls `[0,100,100,100]` and parameter `2.5e-11`, the original curve is 75 but snapping away the short span yields 100. For a positive active interval narrower than the tolerance, snapping can also erase the distinct end knot needed by the insertion algorithm. An unshipped exact-identity helper prototype is `/private/tmp/offset3193-exact-close-knots-prototype.patch` (SHA-256 `4bcc0982822b9c0771a6ee7f1e65f4cc0bc85e20b5e92bb0f9dab1277e430f12`); its direct close-knot checks and full spline selection passed, but it must not land alone. The current importer validates with absolute-tolerance multiplicity and can reject the unsnapped valid net and display nothing. A controlled rational four-control DXF import demonstrates the issue: published helper yields a visible three-control curve with sampled X=100; the exact helper retains four controls and sampled X=85.71428571418366 but fails validation and has zero display children. Input SHA-256 `0f8a000a8e9941a268df49ec8d7b10fb215a60318babf3c31a0dd45f3c68f072`; old/new logs `7f788cfa8cf0f9cb4693538ab4bf6a338e32840c4703f79e39645e28305c29ba` / `ff8cd6877304babe9501d36872a3e6f81e84232210b49806e4a9aa778726ec88`. This is a source-equivalent local overlay, not cross-platform qualification. Define exact represented-knot identity and parameterization across helper, `RS_Spline::validate`, import, display, nearest/edit and export before switching. A combined exact-validation scratch handles an asymmetric rational cubic requiring endpoint insertion, with independent de Boor samples, display, nearest and DXF reopen (32 assertions, log SHA-256 `1652dadc4146dd632c25f59d76e1aaab2e3b5a0c84192f98348ca6c1f3f4d6fb`), and a near-equal legacy endpoint case (29 assertions, log `076716ae68a96937602e758a75ca1c7045ad790ecd182ae78cc7e0f4bda1b751`). It is not complete: a degree-1 source with active span `4*denorm_min` passes the prototype validation but evaluation and display fail (log `328c4818f365db800c285882e974fa98400c19ff7b529fb3bab19285fe1087bb`). The combined unshipped prototype `/private/tmp/offset3193-exact-validation-prototype.patch` has SHA-256 `b6e21cf755fed3ff131b698079e31f4754185bae4236181435dc3552967314d5`; its focused kernel overlay passed 206 assertions / 3 cases and adjacent format 15,715 / 32, with reproduction in `/private/tmp/offset3193-exact-validate-build/README.md` (SHA-256 `72dcf8b81ae49be877a98af64c0e4f290b5e594859ee0b9cb7e012f29c6677e8`). For a unit-length line over `[0,4*denorm_min]`, world-parameter derivative magnitude is not representable as binary64 even though the locus is valid. Define a normalized internal evaluation path and chain-rule units for offset math, or a visible transactional fallback; do not silently rewrite serialized knots or drop an entity. Qualify edit/worker/export and legacy compatibility before accepting the change. The current helper's floating-point homogeneous arithmetic and 3D limitations also remain separate; do not describe this prototype as a general numerical-fidelity proof.

**Subnormal-domain display experiment:** `/private/tmp/offset3193-rational-certified-display-prototype.patch` (SHA-256 `cbd6ef9100779c536e9ca0eab8f94dc20e443f4b2ea6c49439712da53ce5ee0f`) retains raw knots and uses bounded rational subdivision for display; scoped format tests passed 15,958 assertions / 35 cases. It is unshipped: its proposed error certificate and work limits need independent qualification, and `fillStrokePoints` can round its sampling step to zero, so Explode can replace a line with degenerate geometry. A compiled overlay on the unit-line witness produced 17 stroke points all at the start despite a visible endpoint at 1 (log SHA-256 `28971250cc6373bcd3bd981219e74280cc49a7fbc00ce7e911b0cb228b4b7e0d`). Test Explode, hatch and all stroke users, preserving input on refusal. The same overlay's middle-point and distance-along queries remain invalid on that line (log `3b9c5044935db6e526cef8eab10020e930e346ec6d1abb3a3223418089427c3c`); a finite line from `-1e308` to `1e308` has no displayed children when its bounding-box extent overflows (log `baff6619414749a18dff5ce9f8584239d1cb059ea98114cf04c98bf4be5d083e`). The offset prototype still refuses the unit-line witness (log SHA-256 `f7f7e199aacf9866cc65ab473b1cb87fe7119d39ff063b5a8477c46d17d7476f`): original-parameter derivative and `sourceT0/sourceT1` values cannot represent every interior value in `[0,4*denorm_min]`. A complete solution needs a span-local normalized provenance contract and correct chain-rule units, or an explicit non-destructive refusal; never label normalized fractions as original parameters.

**Closed polyline short-edge persistence:** `RS_Polyline::endPolyline()`
currently drops closing edges at or below `1e-4`, so a valid short edge from
Explode can disappear on DXF reopen. A simple zero-only threshold is not
sufficient: `appendVertexs()` stores the evaluated endpoint of a bulged arc,
which can differ from an explicitly repeated source vertex by rounding. Two
inputs, ending at `(0,0)` and `(0,denorm_min)`, were shown to produce identical
stored arc and polyline state even though only the latter has a real closure;
the independent proof passed 16 assertions (source SHA-256
`fa131f881e6a03684722b2a835d9d40543c38cb2795cb90b0d18b8aa785fd505`, log
`33f9dce32619946fa51e3587aa11193c39f844b99d7f74c03d8e453c0e81acf1`).
Retain source vertex identity separately from evaluated chaining endpoints,
then define how edits, copies, transforms and file codecs maintain it. Cover
short and coincident straight/arc closures, repeated vertices, both bulge
signs, move/rotate/mirror, save/reopen and unrelated existing polyline cases.
Do not ship either the zero-only threshold or raw-endpoint-only prototype:
the former creates a spurious edge and the latter breaks arc-to-line continuity.

**Spline-points cut integration prerequisite:** `RS_Modification::cut` currently discards the mutated `LC_SplinePoints` clone and publishes a fresh uncut clone in the investigated path. Merely publishing the mutated clone is insufficient: the existing multi-span/closed cut can alter the locus because implicit midpoint joins cannot express an arbitrary split exactly. Specify and test a geometry-preserving fragment representation, attributes, open/closed results, undo/redo and ordinary/native behavior before enabling spline-pair Trim; batch Trim and Division currently do not support spline-points targets. A scratch quadratic `RS_Spline` conversion passes ordinary-scale in-memory open/closed checks but is not ready: a rounded degree-2 line midpoint can bow the line at high origin (for `(1e16,1e16)` to `(1e16+2,1e16+4)`, the rounded midpoint is off the line), and split operations need a bounded-error or refusal contract. The current ordinary-spline DXF writer and reader discard control-point Z; scratch XYZ save/reopen cases produced 68 failed assertions. Inspect `RS_FilterDXFRW::writeSpline` and `makeSplineFromDrw`, plus `handleQuadraticConicSpline` which can convert planar-looking control nets before preserving their raw type. Fix or explicitly refuse unsupported persistence before accepting such output; qualify DXF and DWG separately and do not use a planar flag alone as evidence of Z preservation. Knot clamping currently uses XY-only homogeneous controls; a 4D replacement must handle underflow (for example `z=1e-10`, `weight=1e-320`) without silent loss, and must not turn clamp failure into a successful import with invisible geometry. Unsupported high-degree fallback and fit-only/mixed XYZ are separate cases. The unshipped raw-control prototype `/private/tmp/offset3193-spline3d-prototype.patch` (SHA-256 `37c11955c7f1721ec6f735b110c60bc362eff728681698c4996f809e136c01dd`) passed 5,184 assertions / 10 scoped Release cases but its clamp guard regresses an existing planar asymmetric spline with a `denorm_min` coordinate: the old helper passes and the prototype fails. Logs: matrix `39494272151048970e64331ca819e85905727f90097e31492b8a7f9057091f88`, baseline `6da1bcc0fb17169cf27dfbacbd76295bd2edcf13074c9b3f958242387a934133`, prototype `75d758adc328efa6e10501e068b64698ed7e5650cc9b3c22b99bae9ceaac111b`. Do not transplant it until bounded 4D insertion and a visible, transactional failure/preservation path are qualified. A newer exact-rational endpoint-insertion prototype `/private/tmp/offset3193-spline3d-exact-final-prototype.patch` (SHA-256 `28f292de3d7a7f1a70d53e3778e3df0d04835733b6cac4918d09ff13b998a661`) passes the earlier subnormal witness and scoped XYZ matrix 5,123 / 9, adjacent spline format 20,755 / 37 and helper 801 / 4 (exact-only reproduction script `/private/tmp/offset3193-spline3d-build/exact-repro.py`, SHA-256 `e4c3e883bafeb7087b124e25f4fe3437814a384e6def55ac17b87cf996dba7aa`; focused log `9c5bf9b4803cbd04468ad1434b1f22331e746d610cc93fbcc7ee686e683443f2`), but exact intermediate arithmetic cannot guarantee a representable result: rounding a clamped high-origin control produces a line cross product of −4 (failing log SHA-256 `b735ced1578e86cc68bb71711309b3ce68e6f51d6d7515be221c1bad2b949561`). A scratch general-open representation preserves that witness but changes Standard spline validation and worker/edit contracts. Preserve the original raw locus or provide a valid transactional failure path; review representation, compatibility, bounded resources and platform behavior before implementation. Stage list changes transactionally without releasing owners before all allocations succeed, and verify the batch-wide attribute setting does not affect unrelated queued entities. The high-origin midpoint witness has a nonzero line cross product of −4 (scratch log SHA-256 `9ab77ed24d87e860d16ebe9ca50a3bf27722c1f0a625fb6df4742356771b1976`). Endpoint and degenerate-source refusals passed in the prototype (log `6fa8af513dccf283a52a1c45792166518e1169d8b8a6a7bf5302fb09665d3a20`). The unshipped prototype patch is `/private/tmp/offset3193-spline-cut-prototype.patch` (SHA-256 `c587def026bc319d3aa633e787d3c7820e7b3044373f3a1a83e6e3008b0edad4`), with reproduction commands in `/private/tmp/offset3193-spline-cut-build.py`; nonprecision XYZ failure log `72232c2560aba552997c6d81189687e7e202444b2752094d985256f269bf4121`. Preserve the reproduction as a failing baseline, not a completed gate.

**Retained dimension-style prerequisite:** `4a0ccc671` adds a caller-budgeted inventory of the raw style resource names, flags and modes and preserves all 15 group modes on isolated aligned-dimension snapshots. This does not change general style-copy semantics or admit copy/paste. It characterizes explicit layers and imported handles that still refuse. The reviewed source-equivalent Release overlay passed `[text-source]` 2,591 assertions / 28 cases; scoped ASan/UBSan `[dimension]` passed 192 / 3 with leak detection disabled. Log SHA-256 `975eaec2165ad3f49e11f0170c82ea0c92aa6cbb13300612c505bc99b4a9ac94` and `2fedcfbfb5cb14902ea48182fcb03f9ccc925d664a7a31aa407f5e1f24120fda`. These overlay builds reuse unrelated old-checkout objects. On rebased code SHA `4a0ccc6716d50ba24d952f897f68d5b23c9663eb`, the combined Release build passed nine selected CTests, `[text-source]` 2,591 / 28, `[gui][linetype][dialog]` 262 / 11 and `[LC_SplinePoints]~[.slow],[dimension][arrow]` 5,816 / 65. Build/adjacent build/text/UI/CTest/geometry log SHA-256 `d4397ca58d6312d32f7e5d286f08e9581b52b62a361a376aaff268936bac3ffd`, `9fc89b91bde8fac0f1bedcf3298896e25570f182a72f2eed1291f47b2a6d040b`, `3b2fe9664f93025eec90bae0780c938d2bd24d559c860456b153b3026f441d16`, `9bdc4631cb42ec40d29b0c049def43d66bdafaa0d8994814d8c371b48f6fff64`, `86a432998364f66edc1688c56d384a5b63a9f12805190d4d12fbe71f89b44fe8`, `21bfcbfc1563f2b4c74999358b735c64b77e3229c7c974905a5d1d04d4549633`. End-to-end resource transaction and platform qualification remain required. No D row closes.

**Rebased candidate local checks:** on macOS arm64, the clean Release build of `c10f0add98a3a2deb9f93308016ee2626e36f368` (source-equivalent plan head `dedbe583dd6fc9812a192204f0f5933ee0c1f8ba`) passed nine selected text, INSERT, dimension-arrow and high-origin CTests, `[text-source]` 2,531 assertions / 26 cases, `[LC_SplinePoints]~[.slow],[dimension][arrow]` 5,816 / 65, and the upstream `[gui][linetype][dialog]` 262 / 11. Build/CTest/text/geometry/UI log SHA-256 `9250c4b1e0ac880a0178be2607896cbe4e0515ca255bcef51945e49d50f09d5a`, `83600e2cb67a0a80b7ab56f66b81cbdc5feca8140ccf9ca5b6c4c0bcf4bbb1f8`, `50975caf8bb3dc37b23eae52f0b6bd67b7e88872bfd34631884298651a295d2a`, `9e4361d6fdd2ff98dd7d1dc3196b3450b483f3b6b908c63570f6120ce4301ffd`, `dd30c792acd25b38150c6537f0f74c2cadd615b68c9bbeb358d7944a2153330b`. GitHub confirmed the published draft mergeable on base `98c81a6ab3c472276e8a8006237ac1e35addd1f8`; platform workflows were still running or queued. These checks do not close additional milestones.

**Contained-pair prototype handoff:** a scratch adapter caps contained-pair attempts at 128 and caps each output enclosure by both relative span and `RS_TOLERANCE`; it refuses the tested large-span/near-origin case. Scoped Release and ASan object overlays each passed 4,000 analytic comparisons in both argument orders and preserved the tested endpoint behavior; tangencies and the mixed-scale witness refused. These are standalone scratch results, not registered or clean-build qualification. Add an instrumented exact budget-boundary test and migrate refusal through `LC_SplinePoints::getIntersection` and `RS_Information::getIntersection` to `rs_modification.cpp`, `lc_trimbatch.cpp` and `lc_division.cpp`; define policies for snapping and information consumers. The status covers only newly attempted contained pairs, not the existing legacy solver. No completion credit is earned.

**Remaining conic and spline/spline intersection witnesses:** before `6ab2507f3`, the line-like spline `(-2,0)–(2,0)` against a unit circle returned no hits although the expected intersections are `(-1,0)` and `(1,0)`: `getQuadraticLineIntersect()` initializes a two-element coefficient vector and then appends two more values, while the quadratic solver requires exactly two. `6ab2507f3` solves exact built-in circles and full ellipses from local entity geometry, leaving the generic helper and arc/subclass paths unchanged. Secant, tangent, scale and boundary regressions qualify that partial path; arc and other conics remain open. Separately, two quadratic splines with outer controls `(-2,0),(0,2),(2,0)` and inner controls `(-.5,.25),(0,1.9),(.5,.25)` cross at `x=±sqrt(.075/3.05)`, `y=0.9938524590163934`, but the control-polygon-edge prefilter returns no hits when one control triangle lies inside the other. Add both argument orders and containment/tangent controls, then replace the prefilter with a conservative containment-aware test before claiming spline/spline coverage. Scratch witness log SHA-256 `76d5265edb6f9aca5340d17564d76d8622b946466021206135d33dec2a79f5d9`. The low-level conic routine intentionally returns supporting-curve intersections; `RS_Information` with `onEntities=true` performs the bounded-arc filter, so retain that distinction.

**Combined candidate Release receipt:** macOS arm64, code/test SHA `20206c984ffd35dac8f3835f9588aa35559c8076`, plan-only head `bc7b37b69ecadd87c54638cdc9dee5ede4e2b2d3`. Rebuilt `librecad_hatch_tests`, `librecad_text_source_tests` and `librecad_offset_creation_action_tests`; all nine registered text, INSERT, dimension-arrow and high-origin tests passed. Combined `[LC_SplinePoints]~[.slow],[dimension][arrow]` passed 5,681 assertions / 64 cases; `[text-source]` passed 2,390 / 25. Build/CTest/geometry/text log SHA-256 `9586d66112762c5b9581a149670df42a21f9f5b82daeb625ac69f77f4770542a`, `e64f88dd8617174eee41d60bb16c36b70b821bcf4dbb04520c3e661dfdd40620`, `89dfa93cfa19b3ad49b1cb569846f4ca777feec7058b841a6a6d57c`, `7d7f25b6e08a93dbbdd177508f1bd60c2d8d7307d82426c86435c5fc293c12e4`. This qualifies the local combined Release selectors, not final platform or product acceptance gates.

**Conic reachability constraint:** an isolated fix to the two-coefficient construction made ordinary secant/tangent tests pass, but also exposed incorrect existing world-coordinate arithmetic. In particular, a radius-16 circle centered at `(1e12,1e12)` with a horizontal diameter segment from center−32 to center+32 returned the segment endpoints rather than the true center±16 crossings; tiny secants and short near-tangents also fail. Do not land the minimal solver fix alone. Recover a local frame from actual conic geometry or conservatively refuse any result that cannot be validated; add the high-origin and scale/tangent witnesses to the public wrapper tests. The isolated limits log SHA-256 is `8063bfcfd3cd171bc31ec6c042af2432920c6ed5d00a7c295c84dc7961bc3db3`. Preserve the supporting-conic versus bounded-arc wrapper distinction.

**Two-point spline and full conics:** `6ab2507f3bba420a90bf0ca7a5f9fb34e776bc3c` enables exact built-in circle and full-ellipse intersection using local geometry and preserves generic/subclass dispatch. Circular and elliptic arcs are deliberately not enabled: the bounded wrapper's fixed absolute membership tolerance can admit an out-of-sweep hit on tiny arcs, while `onEntities=false` must retain the full supporting-conic contract. Null argument orders now refuse safely. Scoped Release and ASan/UBSan each pass focused 135 assertions / 1 case and full spline-points 5,296 / 58; leak detection disabled. Release focused/full log SHA-256 `1175099a23013d06c65d67b2243c8b86311f34a46047db32093dc5a1f58657f4` / `340628fb8b3fdf3916ecb2fe876f4e158601d6dfc839166cc4c8c9480eb9782f`; ASan `65634eea4ff81a08e3e301e36bfe89a2b673597e752e3f40639f8d384b0cf3fa` / `c196ff3afdbac7fb92fbbef2298b5bcf17c8970a60af19ea39cdcbf592a85c23`. A 4,000-case independent Decimal sample had no observed count or coordinate differences, log `fb1fc45ac78001f045f87d34e2c651fb5ebb2a5f313f191638a07764375c559f`; this is not an all-input proof. The same-host benchmark varied substantially with load; qualify interactive performance and the remaining conic paths before H.2 credit.

**Full-conic combined Release check:** on macOS arm64, code/test SHA `6ab2507f3bba420a90bf0ca7a5f9fb34e776bc3c`, the rebuilt hatch and action runners passed five registered high-origin, text, dimension-arrow and INSERT CTests. The combined `[LC_SplinePoints]~[.slow],[dimension][arrow]` selection passed 5,816 assertions / 65 cases. Build/CTest/geometry log SHA-256 `ed2c932edb708bd51701bad968d09dc1c5206c73cd418e709925c4dde8baad42`, `b2aaff62a110d8225e0e17b338894db95ae7f8db78fdfe67b5193390b4fff975`, `3977d84358f56dd5ac0ce35ceec6e02861b94d54f9d645e43a48250046d36e2b`. These are local Release checks; the bounded-arc, generic-conic, spline/spline and cross-platform gates remain open.

**Aligned-dimension staging slice:** `efba21d9284e82b1c8f20fb04f647836f93c00df` adds an isolated detached XY translation for an exact aligned dimension, with a no-children shell retaining the dimension definition, measurement, owned style override and cached bounds. It stages supported retained text, primitive and built-in arrow children independently, shares the dimension's feature-scale rounding bound with text, preserves stale display and refuses invalid bounds, deleted/cyclic ancestor chains, unresolved external handles and unsupported types. It admits at most one MText label and does not yet transfer named resources or inherited appearance. A partial style-copy allocation is now owned during construction. Scoped Release and ASan/UBSan each pass the focused fixture 132 assertions / 1 case and full text-source 2,531 / 26; leak detection disabled. Release focused/full log SHA-256 `c9f083eb5c1ca82152ed7dabb39fbea05f8dcf7e766c35b4c5eadb028a838962` / `ace1257b7eaa6fa40591b72b6faa072adf8510e650393eeab070fae0b2f77678`; ASan `7686dc6f43bddb84788fbba8d39fc45a7078efcff731cd4757faba4c9742ccd4` / `9eba8d410f4bca803c3278124f51a16c075b2b55b833e4d402c05019e55f340b`. Source graphic/font closure and retained override are exercised; style allocation fault injection, cross-platform qualification, other subtypes/transforms, full topology, resource transfer and copy/paste publication remain open. This isolated helper does not complete D.3, D.4 or D.6.

**Aligned candidate combined Release check:** on macOS arm64 at code/test SHA `efba21d9284e82b1c8f20fb04f647836f93c00df`, the rebuilt text, hatch and action runners passed all nine registered text, dimension-arrow, INSERT and high-origin CTests. Full `[text-source]` passed 2,531 assertions / 26 cases, and `[LC_SplinePoints]~[.slow],[dimension][arrow]` passed 5,816 / 65. Build/CTest/text/geometry log SHA-256 `53948457e9f963b686860d2557c361bad2521ed4438771cd42f2b97692d4471a`, `f7b2159317e6990c702c5ace74ed00b6ec3aa75e385634fbc747b0d098401abc`, `44fc051dadbc6764e2b71f79fa716925608723891cf6a2db944985518828aa98`, `b7725799a38a2faa2846a526b09febccf1435dd7116023a14c8d3bb37e2f62cb`. These are local Release checks; D.3, D.4 and D.6 remain open for their complete acceptance matrices.

**Spline/spline prefilter qualification:** a scratch hull-box prefilter admits the nested-triangle witness and finds its two crossings, but must not land alone. With outer controls `(-2,0),(0,2),(2,0)` and inner `(-.5,.25),(0,1.75−2e-14),(.5,.25)`, exact arithmetic on the represented controls gives outer-minus-inner `9.9920072216264089e-15 + 2.7499999999999600*x²`, strictly positive, yet the newly reached solver reports a tangent; using `1.75+2e-14` produces three results where two crossings are expected. A strict box also removes an existing clamped endpoint hit for a `5e-11` gap. Replace the prefilter only together with tolerance-aware conservative bounds and certified or otherwise justified solver/root verification; retain these tests and independent residual checks. Investigate `lc_parametriccurveintersection.h` (`findCertifiedIntersections`, `AmbiguousTopology`, `LimitExceeded`) with `LC_SplinePoints::tryEvaluateJet`/`tryBoundJet` for the two exact segment domains. Certify transverse roots and separately handle repeated tangencies, shared endpoints and overlaps; propagate ambiguity and exhaustion through a status-bearing API to Trim rather than interpreting them as no hit. Preserve the existing edge-admitted path and tolerated endpoint behavior until each is qualified. Test both orders, closed and degenerate curves, tiny/high-origin inputs and exact work-budget boundaries. Scratch before/after log SHA-256 `0f2282c44b1e6ec126758fb6422187c4891d14966fb14366fd01d965f41adab3` / `e9395c0f6abbc744fdf479c0e632228bb42fb332d8ebf73ee5e53d6491d519f2`; this evidence adds no progress credit.

#### Current commit queue and progress effects (2026-12-03)

Use this queue to select the next smallest reviewable slice. Cache policy, admission tests and C3.a–C3.c have qualified receipts on the specified earlier candidates; Linux and Windows x64 receipts are recorded under subplan 4. Final-head qualification remains open.
Work in parallel on attributable Trim dispositions, fit-source decisions and
the independent characterization and arithmetic slices below; keep genuine
fit edits blocked until
A1.b/c define authority and topology and E1 defines the edit contract; A3.a already defines resource bounds and atomic refusal. A
passing replay alone does not explain a historical failure. Each row becomes
its own work card and gets a separate progress snapshot if it lands in a separate
commit.

| Priority / slice | Entry and exact scope | Commit exit evidence | Expected counter effect |
| --- | --- | --- | --- |
| Ready: source-capture authority design | `95a90a46ef9dda68542b312e69d0c629180af823` characterizes current and stale bindings through owned creation snapshots, worker clones, actual batch Produce requests and raw/typed codecs. Frozen clones preserve freshness; typed materialization rebinds stale data, and the raw Produce codec omits fit tolerance and tangent constraints. The wire data cannot distinguish equal current and stale definitions. | Decide stale intent and version compatibility before changing schemas or editing behavior. Extend the characterization through actual worker execution, callbacks and supported file round trips; then implement explicit authority provenance or a decided fallback without changing the authoritative locus. | The characterization is partial packet 9/10 evidence only; A1.b/c and the full callback, provenance and compatibility gates remain open. |
| Ready: high-origin arithmetic integration design | The scratch rational bound is not an integrated proof; host options, worker localization, line-to-cubic combination and admission each affect the budget. | Specify shared inputs, units and outward-rounded error terms for localization, generation, reconstruction, combination and bounded admission. Add independent boundary/refusal tests before implementation; require positive effective weights and atomic refusal where the proof does not apply. | No progress credit until the applicable acceptance substep and exact-SHA evidence are complete. |
| 1. M-12 disposition | The side-by-side comparison is recorded in the Trim inventory. Same 13 names/order, seed 3193 and row values; historical test/worker hashes, build type, platform and full environment are missing. The historical run failed on case 8 after seven passes. Two later Release candidates pass both the isolated row and ordered 13-case selection; the rebased replay uses product source `d7153f6f9052f488504f08f7051d195fc4d76268`, exact tree `5dcfbf782b9fe3782925b06a04ed805f2a5644e5`, and test/worker hashes pinned in the receipt. | Obtain and record the owner’s disposition of “not reproduced; cause unknown,” with the evidence limitation and owner identity. If that disposition is declined, write a controlled replay card before more runs: historical-compatible platform/build if recoverable, exact binaries, full environment, same selector/order/seed/row, then fix and regression-test any reproduced product defect. | Replays alone earn no credit. Keep M-12 and U1.b open pending accepted disposition or reproduced defect plus fix/regression. Packet 15 remains 1/17; U1.c remains separate applicability work. |
| 2. M-13 disposition | The side-by-side comparison is recorded in the Trim inventory. Both observations identify profile 12, cutter first, row 24. The rebased PR tree `5dcfbf782b9fe3782925b06a04ed805f2a5644e5` passes the isolated row (1 case / 154 assertions, 1.126 s) and its ordered 13-case Release selection; product source and test/worker hashes are pinned. The historical ASan/UBSan run had 83 preceding cases and different binaries. | Obtain and record the owner’s disposition and its cause limits. If unresolved non-reproduction is declined, define a controlled sanitizer replay before running: recover historical platform/build where possible; reproduce seed 3193, declaration order and the 83-case prefix; pin source, test/worker/input hashes and full environment; capture reached/omitted cases and client/worker status. Fix and regression-test any reproduced defect. | Replays alone earn no credit. Packet 15 remains 1/17; only accepted disposition or reproduced defect plus passing fix/regression advances 15.14. |
| 3. A1.b/c fit decisions | A1.a, A2.a, A2.b and A3.a are complete. Decide stale/ambiguous intent, unavailable-edit presentation, open/closed/periodic behavior and field binding versus geometric validity. | Record selected behavior, source variants, UI consequence, persistence and exact tests before enabling fit edits; retain A3.a bounds. | Decisions advance 5.1 and 5.2 when their acceptance criteria are met; A2.c remains open until its own matrix passes. |
| 4. A2.c fit compatibility | Start only after A1.b, A1.c and A3.a are recorded. Keep the passing unchanged mixed-DXF round trip as the control. Cover one advertised edit, its parameter/branch provenance, independent geometry, refusal and undo/redo first. | Decision-linked regression demonstrates preview/commit parity, no-op, accepted edit, save/reopen and complete rollback. Track closed/periodic, tangent and supported DWG variants as separate cards unless they share the same path and oracle. | A code commit without exact-SHA evidence leaves A2.c open. Each passing packet-6 substep advances 6.1–6.6; close only when all six are reconciled. |
| 5. Final-head qualification | Start only after accepted code and required external outcomes are in the candidate. | Run and index exact-head CI, artifact/profile audit, scoped sanitizer, file/version and packaging checks; name pass, fail, skip and cancellation separately. | Do not credit F2.a–F2.c or packet 19 from a prior head unless its exact acceptance rule permits source-equivalent evidence. Changes to code or inputs reopen only invalidated rows. |

The expected counter effect is a planning forecast. At commit time, recompute
from the actual passing evidence and include the result in that commit's full
progress line. In particular, an accepted decision may advance a decision
subplan without closing its implementation milestone; a current passing replay
does not close a historical intermittent observation without an attributable
disposition.

#### Packet 15 observation-by-observation disposition plan

Packet 15 has 17 work units: 15.1 is the completed inventory; 15.2–15.14
disposition the 13 original observations individually; 15.15–15.17 qualify
affected evidence and reconcile applicability. An observation is credited
only when its record names the reviewer/decision owner, exact row and source
receipt, classification, disposition, tested candidate SHA and any follow-up
command/result. Valid classifications are reproduced product defect,
reproduced test/launch interaction, non-reproduced with cause still unknown,
or insufficient historical evidence. A passing isolated replay is comparison
evidence; it does not erase or explain a previous failure. If a product defect
is reproduced, the disposition stays open until the fix and regression pass.
Unresolved or insufficient evidence may be closed only with an attributable
accepted-risk disposition that states the remaining unknown.

| Work unit | Observation and current evidence | Smallest useful next action and exit evidence |
| --- | --- | --- |
| 15.2 | M-01: bounded hyperbola file lane, 300 s timeout; exact case name and binary hashes were not retained. | Inspect the retained historical profile and current selector mapping; attempt the same bounded row on the candidate only if it remains reproducible. Record timeout/no-timeout and cause only if direct evidence identifies one; otherwise record the missing identifiers and accepted unresolved disposition. |
| 15.3 | M-02: typed parabola against conic cutters, 300 s timeout; exact case name and hashes absent. | Map the closest current named row to the historical description without claiming exact identity unless inputs match. Replay exact retained inputs if available; otherwise record the evidence gap and owner disposition. |
| 15.4 | M-03: transformed beyond-cusp parabola, 300 s timeout; exact case name and hashes absent. | Preserve transform, cusp-side and cutter order when reconstructing the row. Compare candidate Release and sanitizer outcomes only on identical inputs; retain unknown cause if the historical input cannot be recovered. |
| 15.5 | M-04: high-origin closed-polyline seam, 300 s timeout; exact case name and hashes absent. | Identify origin, seam and region fixture from the historical profile; keep high-origin behavior distinct from general polyline results. Record exact candidate and output geometry if replayed. |
| 15.6 | M-05: rational high-degree spline file lane, 300 s timeout; exact case name and hashes absent. | Map against the rational degree-6 profile only when source/cutter files and lane match. Record reader/input hashes and avoid treating a different profile's pass as disposition. |
| 15.7 | M-06: reconstructed parabola transformed frames, 300 s timeout; exact case name and hashes absent. | Reconstruct the source frame and transform sequence; separate construction, transform and worker time. If inputs are unavailable, record that limit rather than infer an environment cause. |
| 15.8 | M-07: Update assertion miss for concave high-origin polyline, R14, origin `1e9`, angle 0, scenario 0; later diagnostic saw exit 9 and an ASan fork-hook allocator-lock report. | Keep original assertion and later launch failure as linked but distinct observations. Check whether the pinned report identifies a test/launch interaction; do not infer the ultimate trigger from the stack alone. Add a product regression only if the geometric/update defect reproduces. |
| 15.9 | M-08: Update miss for closed convex-polyline rounded profile 1, format 8; later exit 9, crash report unavailable; isolated profile passed. | Retain the initial Update failure, later process failure and isolated pass separately. Do not transfer M-07's stack attribution. Record accepted unresolved disposition unless the exact row reproduces with identifiable cause. |
| 15.10 | M-09: first declaration-order case timed out during overlapping worker load; three later isolated runs and an idle full declaration run passed. | Compare only the same case/input and distinguish idle from overlap. Record whether candidate behavior reproduces; passing reruns do not establish why the original worker status was `TimedOut`. |
| 15.11 | M-10: retry diagnostic failed on attempt 6; `Both=true` preview took 2,009 ms under recorded load 17.69, with no later sample before cancellation. | Preserve the two-second production bound and diagnostic timing. Replay only with equivalent source/order and report scheduling/cancellation evidence; leave cause unknown unless directly observed. |
| 15.12 | M-11: shared eight-case run failed retry preview in `Both=true`; last client status `Completed`; six cases not reached. | Replay the named case in original order and alone with the same inputs. Record client/worker status separately; do not generalize the result to all retry modes. |
| 15.13 | M-12: high-origin typed-source Trim Two row at origin `1e12`, family 0, outward, cutter first produced an empty preview; Update and direct preparation succeeded. The isolated row and exact ordered 13-case replay have now both passed on pre-rebase and rebased Release candidates; the rebased tree, binary hashes, commands, environment and logs are pinned in the inventory. | Do not spend another replay on the same Release configuration. Obtain an owner disposition stating “not reproduced; cause unknown” and preserve the missing historical binary/build/platform/environment identities. If the owner declines that disposition, first specify a materially better controlled replay that can recover those identity gaps; only a reproduced product-level failure creates a fix/regression task. |
| 15.14 | M-13: seed-3193 ellipse profile 12, cutter-first row 24 failed nonempty preview after 83 cases; three historical isolated samples passed. The row now passes in Release on pre-rebase and rebased candidates, including exact rebased tree `5dcfbf782b9fe3782925b06a04ed805f2a5644e5` (1 case / 154 assertions, 1.126 s); the 13-case replay also passes, but lacks the historical randomized prefix and sanitizer configuration. | Preserve the exact current receipts and obtain owner disposition. If declined, first create an exact-seed sanitizer replay card that restores/captures the 83-case prefix, source/binaries, environment, client/worker status and reached cases. Only a reproduced product defect creates a fix/regression task. |
| 15.15 | Release applicability: the 12 controlled Release replays are pinned to the historical source and inputs. | For each reproduced product defect or shared-path code change, run the mapped affected Release selection and record exact candidate SHA, binary/input hashes, command, counts and result. If none applies, document the path-level reason and exact evidence that remains valid. |
| 15.16 | Sanitizer applicability: historical sanitizer replays include source-specific and shared-process runs. | Run the mapped affected scoped sanitizer selection after relevant fixes/shared-path changes, record sanitizer/build settings and exact hashes, or document why existing evidence applies. Keep diagnostic overhead separate from production timing. |
| 15.17 | Unpinned inventory applicability: declaration-order and seed-3193 inventories were affected by shared-process failures. | After relevant shared-path changes, run the affected unpinned inventories and record seed/order, omitted or reached cases, binary hashes and result. If no path changed, state why each retained inventory remains applicable; close U1.c only when all applicable rows reconcile. |

#### Packet 15 execution sequence and per-commit credit

Use the current focused runners first; expand to a shared inventory only when a
shared-path change or the historical observation requires it. Do not rerun the
full Trim matrix to disposition a row whose original input or identity is
missing. For each commit, list completed `15.x` units separately from
milestone IDs in the commit-body progress line. A completed row advances the
packet 15 subplan numerator by one (1/17 = 5.9 percentage points); U1.b stays
open until all M-01–M-13 rows have accepted dispositions. U1.c stays open until
all three evidence-applicability units are reconciled. The packet milestone
vector therefore remains 0/2 through partial row work.

**Current replay checkpoint:** the rebased product source is
`d7153f6f9052f488504f08f7051d195fc4d76268`; a fresh Release build on exact PR
tree `5dcfbf782b9fe3782925b06a04ed805f2a5644e5` used AppleClang 21.0.0.21000334
on macOS arm64. Its `librecad_tests` SHA-256 is
`b3779eccc284f3e29c165707157776dc0380b5f89568fb698bc7406c772e3475`; the
`LibreCADOffsetWorker` SHA-256 is
`93d765a52bdd9c02ca53a3acae02410d7e7fccbebed0bb79d89c9f3b5217e31f`. The
isolated high-origin typed M-12 row 0 passed 1/1 case and 92 assertions in
1.945 seconds. The exact historical ordered 13-case selector, seed 3193 and
row-0 pin passed 13/13 cases and 32,761 assertions in 161.930 seconds. Both
receipts and lossless logs are tracked in the
[Trim observation inventory](offset_curve_trim_observation_inventory.md),
with binary, command, environment and log hashes recorded in their manifests.
The earlier pre-rebase Release candidate also passed the same row and ordered
selection; neither later pass reproduces the historical empty preview.

M-12 therefore has two later Release non-reproductions, including one on the
rebased PR tree, but no attributable cause. The historical test/worker hashes,
build type, platform and full environment remain unavailable. M-13's pinned row also passes on the rebased tree (1 case / 154 assertions in
1.126 seconds on the same hashed Release test/worker binaries); its unpinned
ellipse action case passes in the ordered 13-case replay. Neither selection
includes the historical 83-case randomized prefix or sanitizer configuration.
These results are comparison evidence only; they do not establish a fix or
close either observation. Packet 15 remains 1/17 (5.9%), its milestones 0/2,
and U1.b open until the owner records an accepted disposition or a reproduced
defect receives a fix and regression. No further M-12 replay is currently
planned; preserve its receipts and wait for owner disposition. Continue M-13
with the same attribution rule, then proceed to A1.b/c fit-source decisions.
A3.a resource bounds are complete.

For speed, finish the independent M-12 and M-13 receipt/disposition slices
before reopening a shared Trim path. If a slice reproduces a product defect,
keep its minimal regression/fix in a separate code commit with the affected
Release evidence; then run the mapped sanitizer and unpinned inventory only
when the changed code path invalidates those receipts. Each evidence-only,
implementation, and qualification commit gets its own progress line and
ledger row at the next plan-bearing commit.

| Commit slice | Units | Work and review boundary | Exit evidence and counter effect |
| --- | --- | --- | --- |
| T1. Historical case-level timeouts | 15.2–15.7 (M-01–M-06) | Batch rows only when one owner can review the shared missing-identity limitation. Check retained profiles and current runner mapping; do not substitute a similar profile for the absent historical input. | For each row, record exact receipt, recoverable identifiers, current mapping, classification, owner decision and any matching candidate result. An accepted unresolved-evidence disposition closes only the corresponding row. A grouped commit may advance several of 15.2–15.7, one per complete record. |
| T2. Historical Update and launch failures | 15.8–15.9 (M-07, M-08) | Keep the initial Update assertion separate from later process failures. Review the M-07 report only for M-07; preserve M-08's unavailable report and isolated pass as separate evidence. | Each row records whether a product failure, launch interaction, non-reproduction or evidence gap is supported. Product classification requires a current regression and fix before credit. Each completed row advances its own subplan unit. |
| T3. Overlap, retry and shared-run failures | 15.10–15.12 (M-09–M-11) | Preserve declaration order and load/cancellation conditions. Compare Release and sanitizer outcomes only when source, worker, inputs and ordering match; isolated passes do not explain shared failures. | Record each row's exact run receipt, reached/omitted tests, client/worker result and cause limits, then obtain accepted disposition. Keep M-09, M-10 and M-11 separately creditable. |
| T4. High-origin typed Trim Two row | 15.13 (M-12) | The current anchor is `T Trim Two trims worker-created high-origin typed source families` in `librecad/src/actions/drawing/modify/tests/lc_offsetcachetrim_action_tests.cpp`; `highOriginTypedRow(false, 0, false, false)` maps to row 0. The historical row is frame `1e12`, unweighted cubic `RS_Spline`, outward, cutter first. `LC_OffsetCacheTrim::prepare` succeeded with no refusal and at least one root before the action's empty-preview assertion. The pre-rebase Release candidate passed the isolated row (1 case / 92 assertions) and ordered selector (13 cases / 32,761 assertions). A fresh Release build of rebased PR tree `5dcfbf782b9fe3782925b06a04ed805f2a5644e5` (product source `d7153f6f9052f488504f08f7051d195fc4d76268`, macOS arm64, AppleClang 21.0.0.21000334) also passed the isolated row (1 / 92, 1.945 s) and ordered selector (13 / 32,761, 161.930 s). Test binary SHA-256 `b3779eccc284f3e29c165707157776dc0380b5f89568fb698bc7406c772e3475`; worker SHA-256 `93d765a52bdd9c02ca53a3acae02410d7e7fccbebed0bb79d89c9f3b5217e31f`. Inventory manifests pin full command, row/order, environment, raw and tracked log hashes. The same selector/order, seed and row still differ in outcome from history; historical binary hashes and full environment remain unavailable. | The isolated and ordered shared Release manifests/logs are hash-pinned in the inventory; the shared log is losslessly gzip-compressed. The comparison is evidence of non-reproduction on the later current Release candidate, not attribution or a proven fix. If the owner accepts the remaining unknown, record the exact limitation and owner. If not, create a controlled replay work card that captures platform, build type, environment and binary identities; if a product failure reproduces, add/fix a minimal regression and rerun the pinned row plus adjacent action preview/commit/fault selection. M-12 closes only with that fix/regression or an attributable accepted unknown-cause disposition. |
| T5. Seeded-random ellipse row | 15.14 (M-13) | Use the existing `ellipse` profile runner for cutter-first profile 12, row 24. Rebased PR tree `5dcfbf782b9fe3782925b06a04ed805f2a5644e5` passed 1 case / 154 assertions in 1.126 s on Release test SHA `b3779eccc284f3e29c165707157776dc0380b5f89568fb698bc7406c772e3475` and worker SHA `93d765a52bdd9c02ca53a3acae02410d7e7fccbebed0bb79d89c9f3b5217e31f`. The unpinned ellipse action case also passed in the ordered 13-case M-12 replay, but the selection does not include the historical 83-case randomized prefix. | Isolated command, environment, binary and log hashes are preserved in the inventory; use the same row result as comparison evidence only. Obtain owner disposition. If declined, prepare a seed-3193 ASan/UBSan replay with historical order/prefix, exact test/worker/input hashes, full environment, reached-case list and client/worker result before running. Fix/regression-test a product defect only if that replay reproduces it. M-13 closes only with accepted attributable disposition or a reproduced defect's fix and regression. |
| T6. Release applicability | 15.15 | Map each dispositioned or fixed row to the controlled Release replays and shared paths that changed. | Record exact candidate/test/worker SHA, applicable inputs, command, row count and result; if no rerun applies, state the path-level reason and the retained receipt it qualifies. Advances only 15.15. |
| T7. Sanitizer applicability | 15.16 | Apply the same mapping to scoped sanitizer evidence; separate sanitizer overhead from production timing. | Record sanitizer/build options, exact SHA and applicable receipts, or run the affected scoped selection. Advances only 15.16; an unrelated prior pass is not evidence. |
| T8. Unpinned inventory applicability | 15.17 | Check the declaration-order and seed-3193 inventories against changed worker/action paths, inputs and binaries. Rerun only inventories invalidated by those changes. | Record seed/order, selected and reached cases, omissions, test/worker hashes, commands and results, or document the exact evidence path that remains applicable. Advances only 15.17. |
| T9. U1 closeout snapshot | U1.b, U1.c | Reconcile all 13 observation rows and the three evidence units against this exact candidate; update inventory links and section/packet summaries. | Close U1.b and/or U1.c only when every unit under that milestone is complete. Recompute §4, overall, closed gates, packet 15 and all 20 subplan fractions. This is an evidence reconciliation, not an extra packet subplan unit. |

The profile runner writes one log and a JSON manifest per invocation; retain
both as durable receipts. Each result must report one test case with a nonzero
assertion count, and the binary must remain unchanged through the run. If a
code or worker change affects Trim, record both binary hashes and rerun only
its mapped Release/sanitizer lanes before awarding 15.15/15.16. If no affected
path changed, link the precise prior SHA/input evidence and state why it still
applies.

#### Packet 6 commit-sized sub-plan progress

Packet 6 remains **0/1 (0.0%)** until the complete A2.c acceptance matrix
passes. Its sub-plan percentage tracks implementation and qualification work
between those binary gate outcomes; it does not add milestones to the 63-item
overall denominator. Count a sub-step only after its listed Release evidence
passes on the exact commit intended for the PR. Recalculate this vector after
every commit, including documentation and workflow commits.

| Open sub-step | Smallest useful commit and exit evidence | State |
| --- | --- | --- |
| 6.2 Genuine fit edits and refusal transaction | After A1.b/c and A3.a are recorded, exercise each advertised fit edit from the preserved raw net. Check branch/parameter choice, independent geometry, preview/commit parity, no-op, undo/redo, refusal and unchanged source/display/bounds on failure. Keep unsupported edits explicitly unavailable. | Pending contract; 0/1 |
| 6.3 Closed and periodic source rows | Add paired closed and periodic mixed-source fixtures. Verify serialized flags, seam, one-sided geometry, edit behavior, attributes and reopen. Keep closed and periodic expectations separate and compare the reopened curve with an independent evaluator. | Pending A1.c; 0/1 |
| 6.4 Tangent-constrained DXF | Preserve endpoint tangent vectors and constrained state through import, unchanged save/reopen and the chosen edit/refusal path. Check endpoint derivatives and the full locus independently; assert destination-file atomicity on refusal. | Pending A1.b/c and A3.a; 0/1 |
| 6.5 Supported DWG file path | Identify the supported DWG writer/reader versions and source shapes. Add an independently authored fixture, then check net, fit fields where representable, tangents, attributes and locus after reopen. If a format cannot encode the chosen source intent, record and test the explicit geometry-preserving refusal/fallback. | Pending format contract; 0/1 |
| 6.6 Integrated A2.c acceptance and close | Run the unchanged mixed-DXF control plus stale mutation, genuine edit, closed/periodic, tangent and supported-DWG rows on one exact source SHA. Record command, result, file versions, fixture/output hashes, attributes, refusal atomicity and independent geometry. Close A2.c only if every required row passes. | Pending all rows; 0/1 |

**Completed and removed from the active sequence:** 6.1, source freshness and
stale raw-net persistence. Exact-SHA Release results for
`da0fde9d007bbe2724ca8b624d30b1ec208e218a` and
`bf942592be1d327e58360cee2e3b0152c86db4df` are recorded above. This completed
sub-step remains in the 1/6 progress numerator; only 6.2–6.6 remain active.

Packet 6 sub-plan progress after `bf942592be1d327e58360cee2e3b0152c86db4df`:
**1/6 (16.7%)**. The code commit kept its milestone-only packet vector at
`6=0/1 (0.0%)`; transform and clone qualification expanded completed sub-step
6.1 without completing the aggregate A2.c gate. The active vector is
`packet 6 subplan=1/6 (16.7%)` until a later exact-SHA acceptance result
advances it.

**Current implementation slice:** this code slice adds a preflight for
`RS_Spline::fitTangentsMatchCurve` over its actual display-line search: at most
4,096 line children and 512 fit points, with a checked product bound; nested or
non-line children refuse before nearest-point work. This does not prove exact
curve proximity, unique branch choice, stale binding or a bound for all
control/knot validation. A separate mixed-source regression independently checks
transformed fit points and sampled loci for move, both rotations, scale, shear,
mirror and reversal. Both are partial evidence for packets 7 and 10; no
milestone or subplan closes until its complete acceptance criteria pass. Record
exact-commit Release and sanitizer results in a following ledger update.

**Exact-commit slice receipt:** code/test SHA
`e72f39dd1f69104b9ff85b15bd6d25fe5dfe1296`, parent
`1a9b73b5c2034e9b96d6124d4af03fb4af03724b`. Release and scoped
ASan/UBSan builds of `librecad_spline_mirror_tests` and
`librecad_fit_source_characterization_tests` passed. With
`QT_QPA_PLATFORM=offscreen`, the `[RS_Spline][fitpoints][tangents]` selector
passed 217 assertions / 11 cases and the
`[dxf][filter][spline][fit-points][mixed-control-fit][transform]` selector
passed 1,516 assertions / 1 case in each build. Sanitizer runs used
`ASAN_OPTIONS=detect_leaks=0:halt_on_error=1` and
`UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1`. The registered
`librecad_fit_source_characterization_tests` CTest also passed 1/1 on Release;
its existing selector is separate from the new transform selector. Release log
SHA-256 values: tangents `0b32d00cfb6584502c1fd38cf1f0f83955fee6d9ba0887eb4f9ed52eccba0d98`,
transform `1e5c37d3b1739f086f2b8d5a282321f53681e1673c1662d3164b31640368dde9`;
CTest `da854c9d270126f4cfd6a8e07856837f5c0439fcd5535a3c422b7fbe46ae98b9`.
Sanitizer logs: tangents `043cd00ea3aea8dfe3f14236e2bb78117ec5e372a226ac0dc1edf5995fa284f5`,
transform `b6b8bd4cf1911b18501d37deb7be93769d5d639530cea182e91122a8254c637f`.
Release runner hashes: spline `94e9a0fa215f937d75fc5fd1758df331e52372d4743e8a2eb88c5ce69f570a51`,
transform `c6630f8a3dd8fdbaa585491828c66dcc0155caf885341ec3d7f4bf3f39b64934`;
sanitizer runner hashes: spline `abc50e6419a1b03b9aa95c37fa3aba74bce5a2d807c56fe0a178a6ee755526a5`,
transform `5e61a917285d75b693d884fd530edb5586c22ce350d847b416acb5962016559c`.
These results do not complete packet 7.5.2, packet 10.1/10.2 or their milestones;
the full refusal, topology, worker and source-authority matrix remains open.

**Source-capture defect witness:** a scratch test on PR tree
`734f3879b20e721bf82cc71ce615a3f745927fb2` imports the mixed quadratic,
mutates a control through `getData()` and verifies the source binding is stale.
`LC_OffsetSourceGeometry::captureForGeneration` copies the data and
`makeGenerationEntity` constructs a new spline which binds the old fit samples
as current. The modified locus matches at 101 sampled parameters, but DXF
export of the materialized spline writes the five old fit points while export of
the original omits them. The scratch proof passed 326 assertions; source,
binary and log SHA-256 values are
`cc8c78f84de2209ff7c6c7d64eb5bfc0e3da95dab292f19c39cb5d6609526094`,
`acf963be0b3026c509c9f70016718a82485f75999790e979c70f9c089aeb60dd` and
`189800d0ad14b18560a5ecf2a9fc2c62ddbdb6701c3621f1331350076bf97143`;
artifacts are in `/private/tmp/offset-stale-rebind-proof/`. Packet 9.3 must
prevent stale intent from silently acquiring current authority across capture,
codec, materialization and worker localization, preserving the authoritative
curve and following the A1.b persistence/refusal decision. Promote a minimal
reproduction into tracked tests with current and stale controls and validate the
chosen failure or preservation behavior, export, undo and reopen; scratch
observation alone closes no milestone.

**Next qualification slice:** the mixed-source characterization now includes
high-origin-to-local translation at `2^40` for both current and stale binding,
with quantized world controls as the independent oracle. The existing CTest
selector includes both transform cases, and a bounded tangent-budget CTest is
registered in the platform lane. Treat this as partial packet 10.2 evidence;
worker localization, callback and complete source modes remain open. Exact
commit qualification is recorded in the following plan receipt.

**Localization and CI selector receipt:** code/test SHA
`0f4749bee120c090a87a55209ec466f851c599f4`, parent
`734f3879b20e721bf82cc71ce615a3f745927fb2`. Release CTest ran
`librecad_spline_fit_tangent_budget_tests` and
`librecad_fit_source_characterization_tests`, 2/2 passed. The direct
`[dxf][filter][spline][fit-points][mixed-control-fit][characterization]`
selector passed 5,209 assertions / 4 cases in both Release and scoped
ASan/UBSan. Sanitizer CTest had integration registration disabled and found no
tests; the direct `[RS_Spline][fitpoints][tangents][budget]` selector passed
23 assertions / 2 cases. Sanitizer used leak detection disabled and
halt-on-error for ASan/UBSan. Release CTest and selector log SHA-256:
`641b6f22117b9c6e48868b08f51008429c29c851142eff3b28cfabdfc81dbe7d`,
`ec20a611c1f4effb20b702356ffb6e751db0315cbc222fab791774ccd84a7eb4`;
sanitizer selector hashes:
`413c6974f49bc63bc96aa41f68fc009c432c7eb3752bfa3b726cd6ed75d89c55`,
`69900003abe9e942aa46ee91a6f6496405bf91c2a92d4fb68fc2d3aa52406784`.
Release and sanitizer fit-source runner hashes:
`f778e40cfe8ea54ba30e34cd21090c911c7e18db3659514ce4b1894abf7ffa56`,
`28e868052ffa8a29f742b4021f47b9301ede40f2f5d3ce0162cc900e6beb25ec`.
The high-origin case qualifies the tested local transform only; source capture,
worker localization, callback, topology and full packet 10 acceptance remain
open. The new CTest entries require successful platform CI on the candidate;
no milestone or subplan changes from this receipt.

**Callback and provenance follow-up:** the mixed-source characterization now
selects a display child, moves the spline with a real selection listener, and
checks both an unchanged callback and one that mutates fit data. It checks
selection cleanup, source fields, binding, sampled independent locus, display
endpoints and bounds. This covers one callback path only; packet 10.3 remains
open for the full transaction and source-capture matrix.

Preserving stale fit intent through capture requires source-level authority
state tied to the complete spline fingerprint and a materialization path that
can restore stale state without binding it as current. The existing worker
protocol is version 10 and its spline tuple and typed carrier schemas have fixed
shapes. The A1.b decision must specify stale intent persistence and legacy
interpretation before selecting a compatible versioned representation or
fallback. Verify freshness before implicit-unit-weight normalization; rebind
only after a known semantically equivalent transform of a current source.
Test public source mutation, transform, codec, worker mismatch, old schemas and
DXF/DWG reopen without changing the authoritative curve. This design note does
not grant a milestone or commit a policy choice.

**Callback exact-commit receipt:** code/test SHA
`8f6259529fd35c19df2790338b34385e3ad5f62c`, parent
`b087ff2cff91140be75a9db3e89b837e14c904b5`. The
`[dxf][filter][spline][fit-points][mixed-control-fit][characterization]`
selector passed 6,495 assertions / 5 cases in Release and scoped ASan/UBSan,
including 1,286 assertions in the callback case. Release registered CTest passed
1/1. Both runs used `QT_QPA_PLATFORM=offscreen`; sanitizer used
`ASAN_OPTIONS=detect_leaks=0:halt_on_error=1` and
`UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1`. Release, sanitizer and CTest
log SHA-256 values respectively:
`d21e1519d4a68a6c4412f7878400a0f8c2ea93ab497526af0c23a5dcc9e392a2`,
`f35f85dabf4338f54692d374dcd3185d5edb2142337f800f2eb8d714929ea2b2`,
`2d74701e7c843284370e164b4bdf8b2902aa930d2cf49ad79f5e7e43eb51dca6`.
Release and sanitizer runner SHA-256 values:
`00742b4eadf59c9e267af627e0ef4ada263afad851412857caec0634ce3d7259`,
`077edc0e38a33f92f190b5c136f6eb0d6d4f011236eb71bc4a11bff31d07f290`.
Packet 10.3 remains open for other callbacks, staged publication and source
capture; these results qualify one move/selection-listener path.

**Tangent integrity implementation slice:** a typed `LC_OffsetCurve`
similarity now transforms retained spline source and output tangent vectors as
displacements. The worker-client regression covers translation, quarter turn,
reflection and uniform scale for `RS_Spline` and `LC_SplinePoints`, and
regenerates each transformed definition through the worker. Separately,
`RS_Spline::fitTangentsMatchCurve` rejects nonfinite knots before endpoint and
cached-display checks; a 16-control witness previously accepted an interior
NaN. The finite control and NaN/±infinity refusal cases compare stored state,
bounds and display children. These are partial packet 7.5.2 and 10.2/10.4
work, not completion of their full source, callback, topology and persistence
matrices. Exact-commit Release and scoped sanitizer results are recorded in the
following receipt.

**Tangent integrity exact-commit receipt:** code/test SHA
`7d71f42143bb6c5a92db56440cba5bcbbb03dce9`, parent
`6114eab63b726db0ecbe31fda84e1a9947a0b467`. Release and scoped ASan/UBSan
worker-client `[lc-offsetcurve][worker-client][typed-source][tangents][transform]`
passed (2,163 and 3,167 assertions respectively, 1 case each; asynchronous
wait-loop assertion counts vary). The case regenerates each transformed source
through the worker. Release and sanitizer `[RS_Spline][fitpoints][tangents]`
passed 241 assertions / 12 cases each; Release tangent-budget CTest passed 1/1
and the sanitizer budget selector passed 47 assertions / 3 cases. Sanitizer
used `detect_leaks=0:halt_on_error=1` and `halt_on_error=1:print_stacktrace=1`.
Release/sanitizer worker logs:
`98d265275a2bf24210095ddad42d40c3d8d99973fc6101d9aecbb88040b9ecd2`,
`6b4f694cc07b14a471465c5f5fb8de2cf592e73657b404f6be7f2ca133eaf2ec`;
tangent logs:
`c081d32d32464922023d049ae5ba3b5fd5729b9d749b57b30db4d7c1a76f7105`,
`bf6c80ac56a215c160d6d72030d89308ba1b153fbeded974fbe58c1109cd5ee9`;
budget CTest/sanitizer logs:
`6bc87cc87ba6aee47eca2f0293f3aa5bc8a05af6c8880afb0d832d14e019c76f`,
`e1357682fa3516a5d19be0088a545fbda696fc3a87d162cd1aed6f462c4e60d7`.
Worker runner hashes are
`e02a837b5df7b67bc18d74de32382cc01b1317bb2b8fa10796482f2a6ac6f804` and
`e8abc13873901c5aa9d8bf87a08c686310f936ed676c52a0a89f0fcc5735c55e`;
spline runner hashes are
`51e532865b2b69186251b9fd22b991bc5057968a1d140f67702d18c3f592f115` and
`855bccc2ab5fe6f28086157070cb2311ccb3a986e33fb4ba8f1a4ff1571e5344`.
The adjacent Release all-family worker case hit the default 150-second suite
watchdog after 550,283 passing assertions; log SHA-256
`47020f64f2cf96efdda1a931f50636283a53fd8d2f3503a8584b01dbaa7e8611`.
The rerun with CI-configured `LC_OFFSET_CLIENT_TEST_TIMEOUT_MS=900000` passed
2,976,984 assertions / 1 case; its log SHA-256 is
`0a5c474f12b995307e1867067f708a579e919650631f8df6eebc8fbfe99fe35e`.
The first watchdog result remains recorded as a distinct failed attempt. These
checks do not close the larger verifier, transform, provenance or
final-candidate matrices.

**Fit tolerance and localization slice:** typed offset similarities scale
retained fit tolerance by the positive similarity magnitude, rounding the exact
product outward by at most one binary64 step. A positive product that rounds to
zero or a nonfinite result refuses atomically. This preserves a fit residual
that was within tolerance before scaling; nonuniform affine semantics remain
open. A worker regression uses an off-curve fit sample within tolerance, tests
both spline source types under signed similarities and regenerates them through
the helper; rounding direction, overflow and underflow are independently
checked. A high-origin mixed-fit worker case compares both signed sides against
an analytic local oracle and checks DXF reopen. Separately, tangent verification
checks knot and weight array shape before scanning. These are partial packet 7
and 10 results; exact-commit qualification is recorded in the following receipt.

**Fit tolerance and localization exact-commit receipt:** code/test SHA
`70e0e0e57f254c87b914f2febbb8dd92faee6917`, parent
`8e4a07affce31fdf1aae0939fd464775fde69943`. Release and scoped ASan/UBSan
worker `[lc-offsetcurve][worker-client][typed-source][tangents][transform]`
passed 3,326 and 4,800 assertions / 2 cases respectively; the high-origin
`[lc-offsetcurve][worker-client][spline][mixed-fit][origin][cache]` selector
passed 1,228 and 1,600 assertions / 1 case; the
`[RS_Spline][fitpoints][tangents][budget]` selector passed 79 assertions / 4
cases in each build. Worker counts vary with asynchronous wait-loop assertions.
Sanitizer used leak detection disabled and halt-on-error. The localization case
covers both signed sides, an independent analytic oracle and DXF save/reopen;
it does not qualify stale capture or undo. Release/sanitizer log hashes, in
transform, origin and budget order:
`7307d058ca65b0273a3a86a8e314c2603e981afb13f14fa74e05f72fa3671e32`,
`3da04b77094c22ebae6aec33b3878e6ee88dab294dbe020df27d5830e84f5a4f`,
`042755654c8524f5ca0a6d75ca97a7be3d1f68502e2ee2c4fb28a91eb3cdb1ab`,
`0f5e2567a66e0cf75e3bfb7004e8e992ad306d4e1d2e90fa5639b3594df4f128`,
`44ac58571b323c9fd58227b2463ab83f70b5063b138780c926494bdc5671e8d0`,
`9557399e49682a8e55601a1ff01fed8b8e409fed92e00259e036a73f17da2a84`.
Release/sanitizer worker runner hashes:
`56efded045ce5ef77cb7ebdb82df362950e66dc6b8d6ddda43ff5ed28668ea85`,
`fbc7e22ef06efbeff52ff72065c9fd193cc2168f4b5afb7755dc2fc60b3689f0`;
spline runner hashes:
`8a8722e9e0565c0b139256b408bb088a5da744a37a6bebd26fce125309a5b804`,
`70fadc002325f9f5c269a11b74026fdcc932150a05b0e867d6364c9a774f1113`.
A factor-three typed native transform was refused by the exact
`m_worldTolerance × scale` certificate-transport check: the scratch witness
had exactly representable source/cache coordinates, but its tolerance product
was inexact. Source/cache state remained unchanged. The witness source, binary
and log SHA-256 values are
`f2a58ad3d4687a4b99b84b4f89413b2bcad7d69125c21ea1a9ceea59b915ef43`,
`e63addaad62999b23374610b895cb954bdb552a68cf9638f090cc589b667eaf8`,
`ed3a0543c498eeb04bdd6e628a0ae61423cc94c164c3559600d338b7eced4b9f`.
Outward rounding of the separate fit tolerance is tested against exact binary64
constants; any change to certificate tolerance requires geometry, admission,
through-point and save/reopen qualification. Neither this refusal nor the receipt closes
packet 7.5.2, packet 10, or final-candidate qualification.

**Project source-list follow-up:** `lc_offsetcurve_internal.h` is explicitly
listed with the other entity headers in CMake and qmake project files. The
Release CMake spline target build passed. `qmake6` generated an out-of-tree
Makefile with `LIBRECAD_ENABLE_OPENTYPE=false`; the header appears in its
`DIST` inputs. Build and qmake log SHA-256 values are
`1ab68e71b95e829034c56d01fdd3325205eb05c3352616d4c20d786a021c1dd4` and
`d65c3a7fa3000ac9444e1a1f3435def09f314a1fe6a0345811a2f09d34abda2a`.
A separate minimal qmake reproduction established that a header omitted from
`HEADERS` can be omitted from the source distribution. No feature milestone
or subplan changes.

**Certificate tolerance similarity slice:** when source and cache transport is
exact, scaling the prior Euclidean error bound by the similarity magnitude and
rounding it outward by at most one binary64 step retains a valid bound. Native
transform now applies that rule to the world certificate tolerance while keeping
the existing exact source, cache, tangent, distance and grip transport checks.
Overflow and underflow to zero refuse before publication. The new 3× worker
case checks both spline families, exact scaled cache controls, least outward
bound, worker regeneration, cache revalidation and DXF/DWG reopen. This addresses
the previously recorded certificate-tolerance refusal; rounded source or cache
geometry remains refused. Exact-commit qualification follows; broader packet 10
and final-candidate gates stay open.

**High-origin source limitation:** a scratch probe of the mixed quadratic at
`±2^40` found the same stored coordinates, translated to a local frame, pass
fit-tangent validation and worker generation, while the world-frame input is
refused before the engine and returns no engine status. The exact pre-engine
refusal point and a fidelity-preserving fix remain unproven; this is not a
qualification of high-origin worker localization. Scratch source and log
SHA-256 are
`c5f880d8e6f88bea83ced687c0ea4b1c808aa67806bc7a8cab3090fe1082dfc8` and
`76f5665464149724ee444ab2da5bbdc7405e528447920112879ad0a6a46e6273`;
the intentionally failing probe reported 704/705 assertions. Packet 10.4 must
isolate the refusal, then compare source/cache fidelity and worker results before
and after any localization change.

**Certificate-tolerance exact-commit receipt:** code/test SHA
`bf4345e1f3632b0876bd60288b46dde24a508a45`, parent
`fcd7392047fbf43de9079a59d4d86e4cac626c70`. The worker-client
`[lc-offsetcurve][worker-client][typed-source][tangents][transform]` selection
passed in Release (4,355 assertions / 2 cases) and scoped ASan/UBSan (6,385 / 2;
leak detection disabled). Wait-loop assertion counts vary. This includes 3×
source/cache transport, an exact-rational outward-bound oracle, worker
regeneration and cache validation, and DXF/DWG reopen. A Release scratch micro
runner built from `lc_offsetcurve_tests.cpp` against the current Release
library passed `[lc-offsetcurve][native]`, 4,711 assertions / 29 cases,
including rounded-geometry refusal. It is local evidence, not platform CI.
Release worker, sanitizer worker and native logs SHA-256 respectively:
`c68cd01def8ffdb2093b7d50ac63b24ee7ca0d7f696909aef6000cf5a62287c3`,
`79b076daae2c54eb59f35a8c88f001b15a0254dd76549888c0fb5c514efeb5b7`,
`80c1b77d09a4aee3f10ad1c7f567ed3a91b12ae88bdfaaf3929311b10eef1781`.
Release worker, sanitizer worker and native runner SHA-256 respectively:
`7e779598f2c5355bcfc87deffc25a8f968ee7aa32fe1a171569687529ba9f790`,
`84f458cea745c302854597dce82832a860e6702d4efcccf6b1bc42518982cb62`,
`2a82f99d4aa4891fbfb8f759690890edeb7574590fb8ab5d1dd4f3a31d2471aa`.
The micro-runner build log is `/private/tmp/offset-native-review/build.log`.
These focused results do not close the wider transform, provenance or final
candidate gates.

**Native prepared-publication binding slice:** `LC_OffsetCurve::update`,
similarity transform and reversal preserve a stale fit binding as stale while
retaining its fields; a current binding remains current after a known full
representation transform. Reversal also reverses fit samples, endpoint tangent
directions and saved-open knots. An already undefined offset uses bounded
ordinary-spline reversal, refusing malformed input before publication. The
native CTest target is included in Linux and Windows DWG/DXF builds. These
changes cover in-memory prepared publication only; source capture, codecs,
worker localization, callbacks and the full 9.3/10.3 matrix remain open.

**High-origin diagnostic refinement:** a scratch local-generation experiment
reserved part of a local target for exact-rational bounds on world-coordinate
reconstruction and passed kernel generation and cache validation for both
`±0.125` sides of the `±2^40` mixed quadratic. At 1,001 sampled parameters,
maximum observed errors were approximately 0.000174 and 0.000111 against a
0.000412 target; sampling is not a continuous proof. Host native materialization
still refuses its world-frame tolerance calculation. Shared worker/host budget,
positive-weight and exact localization checks, all output forms, and persistence
remain unqualified; no product behavior is credited from this experiment.
Scratch kernel, probe and log SHA-256 values:
`6954a5ffdc5a01c7a14abae1af717e9141e9b07c7a5c5616e4e59d5bb932fbbe`,
`54ecc89d8d2c1bcc95f8573d62889162a07543c8b0dfae8a0acd9bc58e22d150`,
`2e90e9916ad2b2c32eeb3709c7f9e209b756f33233f6555394c16d75e00bbba7`.

**Native binding exact-commit receipt:** code/test SHA
`d842a9737498a083c52f86abe064188176e0f9f7`, parent
`7c8d8633653c28fdb0537c7119d723ecaa919c39`. The
`[lc-offsetcurve][native]` selection passed 5,048 assertions / 32 cases in
Release and scoped ASan/UBSan; registered Release native CTest passed 1/1.
The worker `[lc-offsetcurve][worker-client][typed-source][tangents][transform]`
selection passed 4,309 and 6,267 assertions / 2 cases respectively; asynchronous
wait-loop assertion counts vary. Sanitizer used leak detection disabled and
halt-on-error. Release/sanitizer native logs:
`346df140ee944cba6000409285d302d8d68dbd4ae167a2f8e18a021f5167bc9a`,
`91b670ef42309aa32ea0f38d5a38343378ffee0ef1613dcf08ef9a40aa0f7fe9`;
Release/sanitizer worker logs:
`812600d256f9984b8dd39be0b56a0deafd3ce85b007527ea7af7398873611b9a`,
`da6b3033f8d5faeb7050109aef3ccbfeda5a1c46239ab993ee626e04a82a64d5`;
Release CTest log `ce4e4a06ccf60f12fb7c2b4cf74fba29b29640d5d2213edd181760a4192963da`.
Release/sanitizer native runner hashes:
`6783bbd219187df6cecdac18c33df1cc56612c65ac0faed28610a2f0f748ce87`,
`9e5247b6d7b2185f3cb48834ae09c13c51fe31930358ec3df9cfaa764501c109`;
worker runner hashes:
`3f022d863a196f0e3f833cbbbac6266908680e81d2dfe49be2479e6339acd743`,
`9ed97a2de12d46404a16ee212616b4861d23ed325c7ad5052f061269755c0a78`.
The new platform CTest registration awaits CI, and source capture/persistence
and the remaining callback matrix are not qualified by this receipt. Packet
9.3 and packet 10 remain open.

**Wrapped staging follow-up:** native offset update and transforms check wrapped
control/weight shape before constructing a staged spline. Undefined fallback
reversal also validates the bounded original before staging. A scratch ASan/UBSan
baseline reproduced a crash for wrapped controls with missing weights (log
SHA-256 `6615106678a12a591ab4f0d08e5759cf92be840f020d720ef069f49da62ad157`).
The tracked regression covers empty, short and excess weight lists through
update, move and reversal with full-state preservation, plus a valid wrapped
control. This corrects the regression introduced by the prior fallback reversal;
source-capture and wider authority work remain open. This guard covers native
offset staging, not every possible `RS_Spline` constructor call.

**Wrapped staging exact-commit receipt:** code/test SHA
`b3a655e2c4dffbaffc44fc9ad5baa5b60cfa76d1`, parent
`096ad1b94b9dad6c54c5fe1290b826142ce42cd1`. The
`[lc-offsetcurve][native]` selection passed 5,139 assertions / 33 cases in
both Release and scoped ASan/UBSan; Release native CTest passed 1/1. The
worker `[lc-offsetcurve][worker-client][typed-source][tangents][transform]`
selection passed 4,819 and 7,733 assertions / 2 cases, respectively; its
asynchronous wait-loop counts vary. Sanitizer leak detection was disabled and
halt-on-error enabled. Release/sanitizer native log SHA-256 values:
`abd770ff90a67fb56fd35415e4af6a987faae9aec683aaa0a72152e0dd6160ab`,
`0dbe733c26576c87b4dd7ca420be4dad7688a23bdf17ac15da157edcec351f79`;
worker logs:
`97b704c6b2ae67dcc0580a927293f4aee73a9d64af32b280594f29f66e36390e`,
`dd1df45d0b605a4e80482a6256031cb68fcf3ab4e1d8aac8ef3bba2fd6444f34`;
CTest log `75cb49bfb7e62fa8d3b6bd2b5508f68cdf4c8f38c4fb429909c026f5342bc3ca`.
Native Release/sanitizer runner hashes:
`441af3f6742f79d1ac0b593b2829bef02f0999b25f082bafd347c72cb8982181`,
`e11c8fe85ff40644ce659558fe2edea530cc2414a5b7bf7b27626b94f66632a4`.
Native platform CI and the broader source-authority and transform matrices
remain open. No milestone or subplan is credited.

**General wrapped-spline follow-up:** the general `RS_Spline` constructor
checks control/weight shape before testing or adding wrapping, and the wrapping
helpers refuse mismatched arrays before indexing or changing them. Unwrapped
weight access also refuses mismatched arrays. The tracked
`[RS_Spline][wrapped][malformed-weights]` case covers wrapped and unwrapped
control layouts, empty, short and excess weights, unchanged invalid data and
valid controls; a dedicated CTest selection uses the existing spline runner.
This extends the earlier native staging guard to these general construction and
wrapping paths. Other mutable-data operations and the authority matrix are not
qualified by this slice. Exact-commit evidence follows; no milestone or
subplan is credited.

**General wrapped-spline exact-commit receipt:** code/test SHA
`75aeb929198fb9e7e977b1d5f6f2420ea2222f81`, parent
`ccaaa4c6e3637fffb2856e6584f35ba7c8768431`. The `[RS_Spline]` selection
passed 6,572 assertions / 54 cases in both Release and scoped ASan/UBSan;
`[lc-offsetcurve][native]` passed 5,139 / 33 in both. Registered Release
wrapped-weight CTest passed 1/1. Sanitizer leak detection was disabled and
halt-on-error enabled. Release/sanitizer spline log SHA-256:
`08624ed8f87ad01b1e0697191c5e511bce5eab8b15d09885e64f50aeb46caa2d`,
`a61fa887ea2488bd39fa21323ab7fd139a1ab075dc38ce577d0841bec8dcdb7e`;
native logs:
`f3827579eb167862ba467ec2677cd749332ee8f98b3495809e1cc3dd974b5b0e`,
`c65705467130396648a3c1ad9d5ebcab7ac9072f27d6209c4dda3f3802c6724f`;
CTest log `f8a267d1fea42b857cd0dbfa519ef0c3aff82d3bea84e2d83a730197ba9dadb3`.
Spline runner Release/sanitizer hashes:
`dc74556ef59ac0cf03ccda5f5e7e3e97611c79db3eecbc2ee2376cae6ba7ed89`,
`480c4ebe5a3755ad6a8810d929fd305e996cf82b8f340c4e87a972c6a7308d63`.
The new CTest's Linux and Windows CI outcomes remain pending.

**Spline similarity fit-tolerance slice:** ordinary `RS_Spline::scale`
now stages outward-rounded positive fit tolerance for nonzero uniform XY
similarities before mutation. If the positive result cannot be represented it
leaves geometry, bounds, children and binding unchanged. A stale binding is
explicitly invalidated after a successful scale so inverse scaling cannot
coincidentally restore the old fingerprint. The arithmetic is shared with the
native offset tolerance path. The tracked off-locus regression covers signed
similarities, current and stale bindings, inverse fingerprint restoration,
representable and unrepresentable results, identity and inert metadata. A
scratch witness on `9ac0a1e8e7f76601f195418b63d74078b0d4bdb2` had a fit point
0.05 from a line at tolerance 0.1: after 10× scaling, unchanged tolerance
caused tangent verification to fail although the original passed. Scratch
source/log SHA-256:
`a0e67d3ea9ddb4223a50f7de342712400465a74bfe56b904883187c7f4e868a5`,
`665d11cba0779236da473bee3b5ae78b723dc33a894fc192ce46c1341bca5536`.
Nonuniform scale, shear, non-unit rotation-vector transforms, floating-point
coordinate error and the remaining callback/source-authority matrix remain
open; this partial slice does not close packet 10 or an aggregate milestone.
Exact-commit evidence follows.

**Spline similarity exact-commit receipt:** code/test SHA
`21b33386381f5a93b65f75a98f77b8dde4895162`, parent
`9ac0a1e8e7f76601f195418b63d74078b0d4bdb2`. Release and scoped ASan/UBSan
passed `[RS_Spline]` 6,960 assertions / 55 cases, `[lc-offsetcurve][native]`
5,139 / 33, and mixed-source transform characterization 2,845 / 2 each.
Worker typed-source tangent transform passed 3,663 and 5,405 assertions / 2
cases; asynchronous wait-loop counts vary. Release focused CTest passed 1/1.
Sanitizer leak detection was disabled and halt-on-error enabled. Log SHA-256
pairs (Release, sanitizer): spline
`35025c8ca6e209e141cdb16948582bc2f8531080bd865ef516b5580af106f007`,
`f29d00f6f2ab894d4ba1f7f29a077c96ef1964e4a0f840f181237cd564c77ed1`;
native `8d5a00b3eafd19fb6be663af46864c691dacba6aa923ed69e76c1b94dd2bd2d4`,
`1b75a9f0e526c49c043294893b895d4a9b41a59561c6d10b6fe1aa1e3d9565b8`;
worker `84b1823ace0715d55ee6fbec4c9e81d6561dad28f9051e2cffbf7f73f5452c04`,
`aced00bd916567aed92484afa003766cfd7add9719479d614025773f5d1647a3`;
characterization `98b52a59f102f63ee1e1e58ba7a1c4fe2b9a77dbbcf03025f5f32b05032a1c60`,
`6893563acfe2b35d3e2ca9a114c7f5ae1cd79755ea62386356a8a93bba2ad008`.
CTest log `b16ecd262b8a88d5e274670f50abf9b70436af4318385848c5bfac3e69a8060c`;
spline runner hashes `b0315c3b35e8ed3be89b000beaf7c54e8ab55f9621b6cf01d346a628d09fe82d`
and `99115fa9d17f74f0b4918c7bd6a0ae8a9707cdbf44f0f72abe45e2a2fe5a382a`.
New CTest platform CI and broader E2 acceptance remain open.

**Transform freshness and scale-refusal follow-up:** ordinary spline move,
rotations, shear, mirror and reversal now keep stale fit binding invalid even
when an inverse transform recreates its former fingerprint. A result-returning
ordinary `tryScale` exposes the similarity tolerance preflight refusal; the
void override remains for legacy callers. Modification staging propagates that
status for ordinary splines, transparent owned groups and native-offset plain
staging, and the scale action reports the batch result. All copies for each
source are staged before publication; an unrepresentable later copy discards
that source's earlier copies, while independent sources can still succeed.
Focused tests cover current/stale transforms, mixed selection, nested groups,
multiple copies, native routing and action refusal. This does not yet qualify
specialized container transforms (notably hatch boundary loops), every direct
void caller, fit-source capture or the complete E2 matrix. Exact-commit
qualification follows; no milestone or subplan is credited.

**Transform/refusal exact-commit receipt:** code/test SHA
`0cda23086ac5bc1808551a12d3f54b11b83edf02`, parent
`9145c4b49207b9edc5f13e4a09f56c492445e12c`. Release and scoped ASan/UBSan
each passed full spline 7,042 assertions / 56 cases, native offset 5,139 / 33,
focused modification 2,157 / 2, focused action 802 / 2, adjacent native
modification 16,608 / 20 and adjacent action 11,870 / 26. The focused
modification selection includes document undo/redo for a mixed accepted/refused
selection. Release registered CTest passed 3/3. Sanitizer leak detection was
disabled and halt-on-error enabled. Log SHA-256 pairs (Release, sanitizer):
spline `b640266df197d8c5cdb6808096dd7cc4aacdf12fb268d088f7f33732c1d8fca4`,
`d4be6e5c77903e1351ddb10d09b9b70edc80de5ddc9e7674b0f67880617884c7`;
native `621c127aba6a544d845e2e823e421571f35ec02bf4241dbd68909f72992d140b`,
`fec7c90ad6bbae283e80fabdc91756a60d829dac4c162591b58e0985d79e7892`;
modification `3c01fa06e2efd8567b5367a4e536c53b38ea1ab2d6d46217939139108d94df51`,
`3eef9ec44b581c81a883f394bc281e9d48637db13c7608d864b4f599679d8174`;
action `9dc79d8994a05006e3bec303d3f7648ec0d46e94b913ce6e335be702c5788d89`,
`3d285beeb736cb2f16c693bedb1d9b1e8ca39c7e27d6af5170ad28f7ad15d2fe`;
adjacent modification `56a2374ff1acbf5416c865423cf41d04e0b81b33515fe136cf9d82e450d449e6`,
`82570b15f9e7ad5239684571b6cb82f4af8c3c34b149fa6dd2e7ab72f63b4f9f`;
adjacent action `71a2ce497c574b0ed923c4028f6b961de4370c9c072d5131551d866b3a912`,
`211b53f6c9bfc9a2636e9e1bc8d4bbc2e1d8deec4e89fd5cbb4515d866b3a912`.
CTest log `697ed95f9285123d84a91c89a349ddd46b4066d0165b746a28491ea51d776309`.
The registered platform CI and broader specialized-container, source-authority
and transform matrix remain open.

**Anisotropic scale and staged-container follow-up:** ordinary `RS_Spline`
now transports positive fit tolerance by the outward-rounded diagonal XY
operator norm `max(abs(x), abs(y))`, including one zero axis. Both-zero and
nonfinite factors retain prior behavior. This is nominal tolerance transport,
not a bound on rounding of transformed coordinates. Staged hatch scaling uses a
status-aware boundary-loop transform on a disposable clone and only publishes
the clone after all loops succeed; ordinary paste uses the same checked clone
scaler before rotation and translation. Copy, paste and modification check
borrowed hatch ownership before cloning. Paste actions report whether anything
was staged, and paste-to-points removes only targets that received a staged
entity. Fully refused pastes defer foreign line-type merging and INSERT refresh;
ordinary paste reports no staged result as failure. Focused tests cover
accepted/refused solid and patterned hatches, nested and borrowed groups,
clipboard preservation, independent siblings and undo/redo. Exact-commit evidence follows. Packet 10 and the aggregate milestones
remain open.

**Hatch/paste exact-commit receipt:** code/test SHA
`b037e0a882dfb30297a3810e4895a28697829356`, parent
`47d2b9f2cc1bee0ec7ef5cfd9c3448850045d2ff`. Release and scoped ASan/UBSan
each passed spline 7,298 assertions / 56 cases, modification 5,684 / 4,
clipboard 183 / 6, paste action 71 / 5, native offset 5,139 / 33 and mixed-fit
transform characterization 2,845 / 2. Release focused CTest passed 4/4.
Sanitizer leak detection was disabled and halt-on-error enabled. Log SHA-256
pairs (Release, sanitizer): spline
`1c366c8fc7054305fd2a6d41dde1edb5a3588e138819299c941eb5451300748a`,
`ea9f11a580933f6e8bba4c3aa39b983de3c74574867f0987c1ce1f38b3bd2b07`;
modification `b84c9a20a5ad4a80546b312ed1d2088a5139b11c493ae5d80ca7d2f975dbc21c`,
`c12429b0de030653b3eea54b6a4b309c1d636820671714c77f6275f2e1ff0411`;
clipboard `1e999a06fbc8fae8924abe71291d4e01f1f778e162812a536831bafbbd508a7a`,
`a3884bb3bb1bb5adc9635b89b998fd20e7e7ccf84b72336221621c4e413a4138`;
paste action `c059c3c01a03e5ba05f602977446bd6a6a5f404175a7d55dc25ba336acdf1485`,
`a1429220ba18cb86e8121d098f6a53e936e8b87f659446ee458c0498c00f7ab1`;
native `bafbe009820ec6dd3f51d95aba832bb05d6e92ef606051782acdf3ca1b32486f`,
`49c27c1cd38af7175dcca69d19176e773f683a383b7fb9f9cfbe66aa6352f936`;
characterization `8ba09d071823111ebfe7804392a8f0bcb0c713898099dec40b37e9e6dd4d2ae3`,
`bad05603820b48788600a2c179c66fecd1b7edcc462592e889f0fd5f7cf8a312`.
CTest log `dca76f142857d7884f7abdc7f60b16a54dd26e42edc7295ec843c36d731b2061`.
Code-equivalent pre-commit Release and scoped sanitizer adjacent selections
passed native modification 16,608 / 20, native actions 11,870 / 26 and
clipboard 3,512 / 20. The pre-commit Release hatch suite passed 89,326 / 130;
its log SHA-256 is
`0995094f4f49e24707d7951590f7d8c7f05f2d90f9b609311d612f7fea7526cf`.
The code-equivalent pre-commit scoped ASan/UBSan hatch suite also passed
89,326 assertions / 130 cases with leak detection disabled; its log SHA-256 is
`8a474beb859934ac652f9c4f8ba23cb754d512533f9dd01d92cae8059ba609e4`.
Platform CI, INSERT expansion and the broader transform matrix remain open.

**INSERT staged-expansion slice:** `RS_Insert` now checks staged leaf scaling
and prepares a candidate expansion before source-edit publication. Refusal
preserves the prior source, children, bounds and selection; ordinary refresh
keeps its existing empty-on-failure behavior. Successful source edits publish
visible-child bounds and source data before notifying observers. The opt-in
owned replacement path defers retirement of nested block selection domains.
Focused tests cover direct/nested and array INSERTs, borrowed hatch leaves,
callbacks, bounds, mixed selection and undo/redo. A standalone C++ allocation
failure sweep covers both the replacement helper and direct INSERT preparation;
Qt private allocation behavior and the no-allocation commit boundary remain
inspection-based. Exact qualification follows. The full cross-platform INSERT read/reopen matrix,
copy refresh of borrowed block sources, other specialized containers, direct
void callers and high-origin error accounting remain open; no aggregate
milestone or subplan is credited by this partial slice.

**INSERT staged-expansion exact-commit receipt:** code/test SHA
`63437be57d190f3f07a2d89d8f81f8677e97e25f`, parent
`3008758050384489102d0d0dc1af0b64433af080`. Release and scoped ASan/UBSan
each passed focused INSERT refusal 101 assertions / 6 cases, retired document
replacement 48 / 3, INSERT modification refusal 5,193 / 3, complete
`[insert-transform]` 3,161,567 / 19, existing owned replacement 55 / 4,
adjacent native modification 16,608 / 20, clipboard 3,533 / 21, full spline
7,298 / 56 and native offset 5,139 / 33. Release focused CTest passed 5/5.
The standalone Release C++ allocation sweep passed 6 ordinary replacement,
15 retired-document and 498 INSERT precommit failure positions; it observed no
postcommit C++ allocation failures. Qt-private allocation and the no-allocation
commit boundary remain inspection-based. Sanitizer leak detection was disabled
and halt-on-error enabled. Log SHA-256 pairs (Release, sanitizer):
INSERT focus `6bd62b330fac721b35c918e9894998c609e27b9c9141b5361783b87b9a1e5de7`,
`cf6e718423ab6bc3295fb1f5e813faba0c65d89887aeccbf3c02cdccb6f78c80`;
retirement `afb06700935668dd119ca687c1e4415a7c90bb38f27c2983c2f601a5ad73f8c6`,
`4cb7a599405eb81b3cd3ebac9369d0f512165fec1d196c25f111b1692919aded`;
modification `4c003dc5afa3533d234a37905f83f7b96cb5435231d495ba498615f1de7cdec4`,
`baeb6c81f89bd6bf19afe251fd58f609a30177e57323fda9fc9a7c4acfc82d0a`;
full INSERT `8076b0c397838329b18638df478c4caa59b3fd8d7839f34d24e9268cd0e9fa4e`,
`adc85cee58dd8ea2357c75fff9b79e143efb46a22048560569b4287ec365d186`;
existing replacement `f0dd9a1a450e3603f56f1d2ffcc1f3f8c84da2ef6f37a64a9a1aefba25c3a565`,
`9ee8fef1400ae85ed487ad89153b6a29ec7ca37a48f28cb59d658dc0d668aab9`;
adjacent modification `d8b85e72f5f191f2b4b84c0408ecc07c7d2ca60fb16bb0c080c9ee9601cd7a5e`,
`a8768cdc1226c2251143922663d186cb49954654c40056c1af100bbb25c440e6`;
clipboard `cdb36eb7cdb551827cfd33314358406aa9204fa19a832a4d5e326f5ad1c7f230`,
`971118b6be6306b268f6888f726f2ea98b8d6b6be8a502f5aec4135055f80d04`;
spline `dfa4c1d0f3eba1b73ffa24879a22f06fd9f65ca7e207312178652faffacd906f`,
`f0dbd7a3978304b1bf6d2b0b8484d59bad40029ea9b1657e7d9de110ade3848d`;
native `ace30be8a1fd10cf083ac565e04b3d421133a35f126237be85ff37d92803891b`,
`1322da4c7989674074ba8e3071d5a381d4fe7eb7af38aa331617bfc858ca690f`.
CTest log `f6cd5a897a5f8a4cf35c9b8c5a0afb56ec18c59c2f9610406ab458f80f4f5515`;
allocation log `01ec5e636b4b9e2de15588ceb0dd18ae0c84ddf72b0227c4a23984fd5bf7db0e`.
Release/sanitizer action runner hashes
`7ce15b14bc24a7bd61228a76a2d6e796f4c4aa8dcaa3a016ef05321ad7ae82b8`,
`64258504d45e860c26ef7dfd69956d2346fb6dc7f7b1b92d580a14271b14b17d`;
allocation runner `f3cb9f6c53ccfab67a0009b3ec378de06b9d90d4227937622a5c7256d8e17f05`.
Platform CI and remaining source-authority and compatibility gates stay open.

**INSERT copy refresh slice:** copy uses a disposable INSERT clone and
`tryRefresh()`, so a refused expansion does not clear the live source. The copy
path walks the referenced block graph before cloning, transfers required
block/layer records and refreshes against the clipboard definitions before
publishing the entity. Exact-commit qualification follows; milestone and
subplan counters remain unchanged until their full acceptance conditions are
met.

Implementation handoff and verification for this slice:

1. Bound graph traversal and transfer by entity count and nesting depth. The
   preflight permits repeated block references and wide shallow
   graphs, but conservatively refuses cycles, missing nested blocks, shared
   entity pointers, borrowed block containers, excessive traversal and depth
   beyond 256. Check ownership, including deleted descendants within a live
   container, before any clone or refresh can touch source geometry; retain
   those compatibility limits until separately qualified.
2. On both the source-side disposable refresh and clipboard-side refresh,
   preserve the original INSERT data, cached child identities, bounds,
   selections and block definitions on refusal. Explicitly cover disabled
   updates, stale expansion, duplicate names and the clipboard's first matching
   definition. Test accepted siblings, guarded refusals and actual
   cut/undo/redo separately.
3. Treat clipboard table publication as an open limitation: a refused copy may
   leave block or layer records introduced during transfer. Removal listeners
   can retain or create references, so the current approach does not delete those
   records on refusal. Design isolated graph publication or a transactional
   observer API before promising table rollback; preserve pre-existing
   definitions, shared dependencies, line types, active-layer state and
   independent copied entities. Exercise refusal before and after each table
   addition and record any retained records explicitly. A failed INSERT transfer
   can retain a block or layer name that affects a later source in the same
   copy batch, including a non-INSERT source. The guard therefore
   refuses **all** later sources after a failed INSERT transfer introduces any
   block or layer record. A refusal before table changes still permits independent
   siblings. This conservative guard does not provide full sibling support;
   require isolated publication or a transactional observer API before removing
   it or claiming all independent siblings succeed.
4. Exercise **listener reentry** during transfer, refresh, publication and
   refusal handling: a listener may mutate or destroy source or clipboard state, add a
   reference to a newly introduced record, or create its own record. Require
   lifetime checks and snapshots or equivalent guards before dereferencing
   saved pointers; never delete a listener-owned or newly referenced record.
   Distinguish precommit refusal from exceptions after publication and prove
   notification sees complete source, child and bounds state. Reentrant behavior
   remains open until directly demonstrated; a non-reentrant pass is insufficient.
5. Run `[copy][insert][staging]` and the related cut, INSERT transform, owned
   replacement and clipboard selections on the same candidate in Release and
   scoped ASan/UBSan; record exact commands, test and worker identities, counts,
   platform outcomes and any skips. Add fault-injection coverage for observable
   allocation/transfer failures. Keep cross-platform file/reopen, unsupported
   direct callers and other specialized-container policies separately open.

**INSERT copy exact-commit receipt:** code/test SHA
`0944968d6dfdd648350de31a187e469aed278622`, parent
`077ec3e3f877877af9eecb44d565748c7ef28e8f`. After commit, Release and scoped
ASan/UBSan each passed `[copy][insert][staging]` 647 assertions / 10 cases;
Release registered CTest passed 1/1. Exact-commit log SHA-256: Release
`344b85e5bdab2e2887c90e7dcf6dd22f612af6c26029f52420ed745ce76fc810`,
sanitizer `eae93237f6477e05896c0f8fccbe51ddf1b04f4de63ffbacda000a3da1a2ecc1`,
CTest `0368c244c8cab5173066ad154fda1410b4378a0f70f34167fc4acf66da6b101d`.

Code-equivalent pre-commit Release and scoped sanitizer runs each passed
`[copy][paste]` 3,588 / 23, `[insert-transform]` 3,161,567 / 19,
`[modification][offsetcurve]` 17,155 / 21, `[lc-offsetcurve][native]`
5,139 / 33 and `[RS_Spline]` 7,298 / 56. Sanitizer leak detection was disabled
and halt-on-error enabled. Log SHA-256 pairs (Release, sanitizer): clipboard
`ba77a911772d01ee5a520a50724e09172efc69d9be0b4caf59116c89fa1b6e04`,
`6abb201898f7e89abcd2b3078741b2d92b57d1fd010c26b43fc1dea5effb8cc6`;
INSERT `27b870d04e7717acee89b07bd2cb94ace23a7bb7e3008337cf2ceb084c278206`,
`2900140865a45b128c8aca842240483f97c2c85ac2d9bb7e3f1bf24d637a1daa`;
modification `1071d7579c901ff4361afbf9f4a57893814d5cb65ed2f66f4aa9cb133a837277`,
`065064d8f63abf548200bf6f62edad825d30d9b465f246c802cfe9b9db46a117`;
native `257f3a9ffa968382f339f283c2108f8e3959ca5eadec12f1af72d9521bab02ec`,
`bdb535e66fff831cbf8278e0fbabb275888c3d9867bbfa7290f3fe02b1ba2e03`;
spline `84fd75178479349b7a317a0321983ba6712d478f44bafa131f363b5070da25e4`,
`ffb4b263d0c8b12795b9b29789061978c52349388aaef4caa66c7474aec9ceee`.
Cross-platform CI, table atomicity and listener reentry remain open.

**INSERT transfer and disabled-cache slice at `dfc564b0d`:** that change added source-rooted traversal of INSERT definitions
inside owned block containers, rebinds explicit block sources to the receiving
graphic's block list while retaining their pen-resolution mode, and preflights
the source graph before paste table publication. A disabled INSERT candidate
stages its cached children separately, maps known live layers to the receiving
graphic, applies copy/paste transforms to the cached geometry, and replaces the
cache while detached. This partial path admits only owning, exact generic
containers and exact line, point, circle, arc and ellipse leaves with layer pointers
that can be matched to a reachable live source graphic. At that SHA it refused nonempty
disabled INSERTs in definitions and cached INSERTs, dimensions, hatches, leaders,
text, splines/native offsets and other specialized or unverified entities before
table transfer; empty disabled caches remain eligible. Cached-only named pens
are collected for linetype import, but dimension override collection remains open
because cached dimensions refuse. The combined source and staged cache walks share
a one-million-visit cap; layer ownership collection has its own one-million-entry
cap. Exact-commit qualification is recorded in the follow-up receipt; the
remaining items below receive no completion credit from this partial slice.

| Remaining implementation slice | Concrete work | Acceptance and progress |
| --- | --- | --- |
| Disabled cache with nested INSERTs | `65462499153dd1d4fc9915bb4c3f905a220505d0` stages supported populated disabled INSERT caches stored in copied definitions, including transitive cached-only block dependencies, external layers and named linetypes, using shared bounded graph/cache walks and one layer-owner index. Preserve those controls while extending the full compatibility matrix. At `ccca337d33aaebe0d32e5642ea185e8f6276c407`, finite cache-only back-references are admitted when the separately checked expansion graph is safe; true enabled expansion cycles and over-depth paths refuse before publication. Cyclic transfer graphs with more than 256 distinct blocks remain conservatively refused. Unsupported subclasses and cached entity types still refuse. An enabled enclosing INSERT continues to expand from source definitions rather than display the stored stale definition cache. | Cover mixed enabled/disabled nesting, stale and empty caches, arrays, nonzero copy reference, reflected/rotated/scaled paste, undo/redo and source/clipboard destruction. Verify every raw and resolved pen, live layer and block reference, cached-only linetype definition, geometry and update flag; assert refusal before table mutation for unsupported populated nested caches. No aggregate credit until the full compatibility contract is met. |
| Cached dimensions and specialized display containers | Supported ordinary planar degree 1–3 `RS_Spline` caches with exact line children now retain both source data and separately transformed stale display, including source/clipboard closure; higher-degree, nonplanar and other spline caches remain refused. All ten built-in dimension-arrow clone classes now retain transformed vertices and pen/layer state across 18 tested variants; this is a prerequisite, not cached-dimension support. A disabled INSERT can retain a dimension or another specialized container whose visible children are regenerated from metadata during a transform. Specify and implement a faithful staged transform that preserves the intended cached display, dimension definition and style without silently rebuilding or dropping annotations. The current candidate must refuse cached dimensions before source or table mutation until this is implemented; inventory hatch, text, leaders, native offsets and other regenerating container types separately rather than assuming generic child traversal is sufficient. | Add aligned, angular and other supported dimension cases with overrides, cached-only linetypes, nonzero copy reference, scale/rotation/reflection, source and clipboard closure, paste, bounds and undo/redo. Compare definition fields, annotation text and visible geometry independently before and after; show atomic refusal with independent sibling success for every unsupported type. Record each specialized type's transform and regeneration contract before lifting its refusal. |
| Clipboard and destination table atomicity | Destination-winning INSERT expansion graphs are now preflighted before copy/paste table publication, including normalized name collisions and affected existing roots; a 4,194,304-unit bound applies per candidate, while repeated candidates can rescan the destination. General transform failures and table/listener reentry still need a transaction. Prepare complete block/layer/line-type graphs and insertion state without publishing to observable tables, then publish through a contract that preserves existing definitions and observer-held references. A retained record from a failed copy or paste must not poison a later operation, including a separate paste. Define post-publication callback and exception behavior before removing the batch guard. | Fault-inject every staging, allocation, transfer and publication boundary; exercise existing-name collisions, an initially missing nested dependency followed by repair and a second paste, and mixed accepted/refused siblings. Assert unchanged prior entities and table state on refusal, or an explicit documented outcome if a listener has already observed publication. |
| Listener lifetime and reentry | Review the table and entity APIs as one transaction: listeners can remove or replace source/destination records, create references or destroy documents while callbacks execute. Use checked lifetime tokens and revalidation or an equivalent observer contract before dereferencing saved pointers. | Test listener mutation at each block/layer add, refresh, entity publication and refusal boundary. Show no stale access, leaked partial geometry, invalid observer reference or incorrect undo/selection state; distinguish precommit failure from callbacks after commit. |
| Standalone groups and other entry points | Inventory selected generic groups containing INSERTs through copy, cut and paste, including block definitions and explicit external sources nested below the group. Extend dependency discovery and destination rebinding only after ownership and transform-staging rules are specified. Separately upgrade public `LC_CopyUtils::doCopyBlock` and its library/plugin callers with a status-bearing contract that prevents publication after partial transfer; retain the current legacy behavior until callers handle refusal. | Test owned and borrowed groups, deleted descendants, nested INSERTs, source closure, name collisions, layer/line-type propagation and independent siblings. For library/plugin paths, verify existing destination content and undo state on refusal, plus subsequent successful use after a failed transfer. |
| External source linetypes and pen fidelity | Include referenced linetype definitions from every source graphic that contributes a copied block or cached layer; specify existing-name collision precedence. Reusing a single referenced-name snapshot avoids rescanning the clipboard for every external graphic, but **does not bound** the remaining `source count × referenced name count` lookup work. Choose checked arithmetic, an explicit shared work cap and a status-bearing pre-publication refusal or a bounded index/merge strategy; preserve deterministic collision precedence and independent siblings. Preserve ByLayer and ByBlock flags as well as their resolved result when an explicit source is rebound. | Compare raw and resolved colors, widths and linetypes after source closure, clipboard closure and paste into drawings with matching and conflicting table names. Cover top-level and nested explicit sources, many distinct source graphics and referenced names, exact cap and overflow boundaries, refusal without partial publication, and a later successful copy. Benchmark the many-source case and record the chosen work contract. |

**Arrow stem bounds slice:** `a1fbd7e29d9d80e1849e920886dd32fcb0857930` includes the drawn dimension-line endpoint in `LC_DimArrow::calculateBorders()`. The independent tick/integral fixture checked initial bounds, translation, rotation, reflected scale, mirror and clone; the pre-fix Release baseline had 12 failures out of 62 assertions (log SHA-256 `859d0f3281ee8290486c2911b38491ebaa5a59c450c54e0c39ee956c3e012e5e`). Scoped Release and ASan/UBSan each pass the full `[dimension][arrow]` selection, 520 assertions / 7 cases, logs `ae9ba5729f2cddd691cae9dcc627f75270461b44f1752b61a2234f9fedfce1a0` / `fc79e56f84af499590ee5f3b25d4ef9e9ba5c7cd2bca7a34e1de622710b3afac`; sanitizer leak detection disabled. The existing dimension-arrow clone CTest selector includes the new fixture and passes 371 assertions / 3 cases in the scoped Release runner. This does not settle anisotropic circle representation, all arrow geometry or D.2.

#### Cached-dimension implementation subplan

**Progress: D 0/8 (0.0%).** This is an additional subplan counter, not a new
aggregate milestone or gate. Include `D n/8 (p%)` in the full progress vector
after every subsequent commit, including commits that leave it unchanged; retain
earlier commit snapshots as written. Credit a row only after its stated exit
evidence is tied to the relevant committed tree. Reopen and decrement a row if a
later change invalidates that evidence. The arrow clone work already recorded
above is a prerequisite and does not by itself complete a row below. Keep
`inspectDisabledCache()` refusing dimensions and unsupported descendants until
the relevant end-to-end path and dependencies are proven.

Current implementation anchors: `RS_Dimension` copies the generic definition
and its owned override, while concrete dimension transforms such as
`RS_DimAligned::move/rotate/scale/mirror` call `update()` and regenerate their
display. `RS_MText::scale/mirror` likewise regenerate text; its retained lines
are protected `LC_TextLine` containers, and `RS_MText::addLetter` creates
glyph `RS_Insert`s backed by a font letter list rather than a drawing's block
list. Treating every INSERT in that tree as a drawing block dependency, or
cloning and invoking the ordinary virtual transform, is therefore insufficient.
`LC_DimStylesList::resolveByName` includes subtype-specific and fallback
resolution; dimension overrides carry raw dimension- and extension-line
linetype names. Current cache inspection collects raw child pen names but does
not admit dimensions or collect their style dependencies.

| Unit | Implementation and ordering | Exit evidence required for credit |
| --- | --- | --- |
| D.1 — characterize and specify | Build a stale displayed aligned dimension fixture with a real text label and arrows inside a disabled INSERT; inventory generic and subtype fields, owned children and every live pointer. Enumerate aligned, linear, angular, diametric, radial, ordinate and arc dimension classes and any other encountered subclasses; for each, record supported transforms, regeneration, style resolution and explicitly refused cases. Decide how visibility, flags, measured text and editable definition relate after each accepted transform. | A reproducible baseline demonstrates current pre-mutation refusal and identifies exact glyph, text-line, arrow and block ownership. Characterization checks definition and display separately, including intentionally stale geometry. No unsupported subclass is implicitly admitted. |
| D.2 — arrow display transforms | Preserve arrow subtype, attributes, transformed vertices, position, dimension-line point and drawn shape. Qualify uniform positive/negative and reflected scaling of circular and dot radii; specify and implement an ellipse-capable representation for nonuniform transforms or explicitly refuse those cases before publication. Cover every built-in arrow variant, including clone and subsequent transforms. | Tests compare rendered or independently reconstructed geometry and bounds, not just clone equality, across move, rotation about a non-origin center, reflection and composed scale; include source destruction and malformed/nonfinite transform refusal. Existing clone and uniform-radius tests alone do not close this unit. |
| D.3 — retained text tree | Add a bounded, status-bearing staging path for exact supported `RS_MText`, its `LC_TextLine` metadata and nested glyph/display tree. Transform insertion, line references, sizes, bounds and retained glyph geometry without calling a regeneration path that overwrites stale children. Handle nested stacked text and glyph INSERTs through an explicit durable font-letter ownership/snapshot contract; do not accidentally publish font glyph names as document block definitions. Reject unhandled types, transforms and unsafe ownership before cloning/publication. | Use actual glyphs, multiple lines and stacked text; compare text/style fields, baseline/corner references, child geometry and bounds after composed copy/paste transforms. Close the source and clipboard, then draw, select and re-edit/reflow; prove unsupported glyphs or transforms refuse without changing source, destination or clipboard tables. |
| D.4 — dimension source and cache staging | For each admitted exact dimension subtype, stage detached definition metadata and independently stage original visible children; never use regenerated children as a substitute for the retained cache. Preserve subtype data, generic text/alignment, automatic/manual text placement, flips, override ownership, flags, pens, layers and bounds. Define similarity, reflection, singular, nonuniform and shear behavior per subtype; use explicit refusal whenever its editable representation or display cannot be transformed faithfully. | Compare every subtype-specific definition field and retained child before/after a known composed transform, including stale display, nonzero copy reference, array placement and separate source and destination units. Exercise repeated transformations, finite limits, missing/borrowed/shared children and subtype refusal; no source mutation or child aliasing. |
| D.5 — style and resource closure | Stage named dimension styles, subtype-specific styles/fallbacks, override fields, text styles, font ownership, layers, arrow block references and all raw linetype names from both styles and retained children. Determine case/NFC collision precedence consistently with actual destination lookup and document the behavior when an existing same-name destination definition differs. Bound discovery across all contributing graphics and snapshot dependencies before source destruction or observable table publication. | Assert both raw and resolved styles/pens and subsequent dimension reflow after source and clipboard destruction. Test missing/fallback styles, subtype fallback, same-name and normalized collisions, override-only linetypes, custom arrow blocks, external graphics, duplicate references and work/depth limits. An unresolved dependency or unsupported collision must refuse without partial publication. |
| D.6 — copy/paste integration | Extend `inspectDisabledCache`, dependency discovery, `stageCachedNode` and receiving-graphic rebinding only for the qualified matrix, integrating destination-winning graph/transform preflight and the existing shared budgets. Keep disabled/enabled update flags and distinguish cached glyph INSERTs from drawing INSERTs. Ensure selected roots and definition-owned caches use the same contract. | End-to-end tests copy and paste nested enabled/disabled and array cases with reference offset, rotation, reflection, scale and unit conversion; close source and clipboard independently, then verify metadata, visible children, live references, selection, bounds and undo/redo. Test each unsupported category and a later independent accepted sibling against the documented batch guard. |
| D.7 — transaction and lifetime | Integrate complete staged dimension/style/text dependencies into the table-publication and listener-lifetime design above; do not weaken its existing conservative guard. Specify behavior for failures and callbacks before and after publication, including preserved destination definitions and observer-held references. | Fault-inject staging, allocation, style/block/layer/linetype publication, rebinding, refresh and notification; test listener mutation, document destruction, retry after refusal and mixed accepted/refused selections. Show the specified atomic or explicitly documented post-publication outcome with no stale references. |
| D.8 — qualification and inventory | On the final code/test SHA, run focused dimension/arrow/text/copy tests, broader INSERT, modification and clipboard selections, scoped sanitizer and applicable platform CI; qualify save/reopen separately if the supported contract includes persistence. Reconcile every dimension class and unsupported transform with D.1, then update the compatibility matrix and close only the actually supported rows. | Record exact commands, platform, binary/source identities, counts, skips and log hashes. Require successful end-to-end closure tests and the corresponding explicit-refusal tests; do not infer complete cached-dimension support from arrow clone, isolated text, or a subset of subtype passes. |

#### Destination-winning INSERT transform and publication subplan

Code/test candidate `1a473d9b6c1b30523163ceb48819afac71385887` extends `canPublishInsertTo()` beyond its
destination-winning graph check: it composes array-cell transforms using the
winning block base points and checks decomposition and array/leaf counts before
table publication. At `821c795564c7f7a84f4e78012f056464f58f9353` the shared preflight and actual
expansion also validate transformed coordinates of exact built-in line and point
leaves. `05d5ca3ebe2df309a21b53b947a697237adbac78` extends staged validation
to built-in conics, including nonfinite and collapse refusal. Other leaf
families, subclasses, full shape fidelity and update results remain unqualified.
`2c17c73fa2ef5630c3c648168051c03902844764` adds staged checks for exact
ordinary spline leaves; it does not close those remaining contracts. The destination-base, composed-scale, later-array-cell and
line/point overflow witnesses are covered by the Release tests recorded below. `RS_Insert::prepareExpansion()`
also performs subtype-specific cloning, conversion, transformation and update;
preflight and publication must agree with that behavior. Do not count this
subplan separately or alter the existing progress denominators.

| Ordered slice | Implementation-ready work | Acceptance before advancing |
| --- | --- | --- |
| 1. Witness and contract | Add a destination winner with finite block/base/transform values but leaf coordinates that overflow only after transformation. Add a leaf whose clone, conversion, spline transform or update refuses. Capture source, clipboard, destination tables, entities, selection and undo state before paste. Define accepted leaf types and any explicit refusal, including hidden/deleted children, nested containers and array cells. | The pre-fix witness exposes the missing geometry check; corrected paths refuse before publication, retain the winning definition and permit the documented independent sibling. Include finite neighboring controls that succeed and an unrelated invalid destination root that remains unaffected. |
| 2. One expansion contract | Extract or share a bounded status-bearing leaf staging/validation primitive with `RS_Insert::prepareExpansion()` so both paths apply the same winner resolution, cell order, decomposition, circle/arc conversion, offset fallback, checked transforms and update policy. Validate resulting entity fields and visible geometry, not just the affine matrix or cached bounds. Stage disposable results with owned dependencies; refuse unsupported specialized entities rather than claiming geometry validity from an unknown type. | Cover line/point, arc/circle-to-ellipse, ellipse, ordinary and native splines, groups/hatches and other admitted types, including large-coordinate overflow, nonfinite inputs, singular/nonuniform/reflected transforms, array offsets and late child failure. Compare preflight outcomes with actual expansion, and verify no source mutation or child aliasing. |
| 3. Work and depth accounting | Give winner discovery, destination refresh roots, array-cell expansion, staged leaf descendants and resource snapshots a checked work budget spanning the whole copy/paste batch; account for repeated candidates and destination rescans as well as per-root `maxArrayInstances` and `maxDerivedEntities`. Use checked arithmetic, explicit depth limits and a status-bearing refusal before publication; preserve deterministic collision resolution and cache/expansion distinctions. | Test exact limit and one-over boundaries, shared-suffix and repeated roots, wide/deep arrays, many candidates and overflow-safe arithmetic. Measure a many-candidate workload and assert bounded work, no partial publication and a later successful operation. |
| 4. Transaction and lifetime | Snapshot the selected source, winning destination definitions and dependency ownership; establish revalidation/lifetime rules across table additions, refresh and callbacks. Stage block/layer/linetype dependencies and entity replacement before observable publication, or retain the conservative guard where transactional publication is unavailable. Specify listener exceptions and reentry after the first notification without deleting observer-owned records. | Inject failures at staging, allocation, every table addition, leaf expansion, entity publication and notification. Exercise listeners that remove/replace records or destroy documents, pre-existing name collisions, retries, mixed siblings and undo/redo. Assert the promised precommit atomicity or explicitly specified post-publication outcome and no dangling references. |
| 5. Exact qualification | Once the final code and tests are committed, run focused destination-graph/transform and `[copy][insert][staging]` cases, related INSERT transform and clipboard selections, Release CTest, scoped ASan/UBSan and applicable platform CI on that candidate. | Record source/test and worker identities, commands, counts, skips, log hashes and cross-platform results; reconcile the new tests with actual winner and leaf behavior. Credit only existing milestones or subplan units whose full acceptance criteria are met; report the unchanged complete percentage vector for all other commits. |

Qualify each slice on its actual committed code SHA with focused Release and
scoped sanitizer runs, then run the relevant clipboard, INSERT, modification,
file/reopen and platform CI matrix. Record baseline failure, commands, counts,
log hashes and any explicit refusals. Update the complete percentage vector in
every commit; none of these partial slices alone closes an aggregate milestone.

**INSERT transfer and fit-verifier qualification:** code/test SHA
`dfc564b0d2cf94ed89bdf10161c2fe5745d93dbe`, parent
`4080beb1849481921e717b20e2b5feb34514f0c1`. Exact-commit Release and scoped
ASan/UBSan each passed quadratic fit budget 29 assertions / 1 case, worker
budget 18 / 1, INSERT block-source copy 135 / 11 and INSERT copy staging
739 / 14. Release CTest passed all three registered focused tests. Exact log
SHA-256 pairs (Release, sanitizer): fit direct
`d81c1ff321901936344d2f943f7b34c44e825e0ac201f9d15c465b952243027c`,
`70fce378cbf3aa402bcb59f532120f0ef1f9ccb7e3a2107e784d65ee7bb2d8e0`;
fit worker `ecce581adf37f44caf194ebb37c715788e2a707a37931e11ce81f9ce405be2f3`,
`eb6b85c2b0524231b3428d2ebc2e072b71ab870e560c96712b0028b261fa93eb`;
block-source `52dce65c737712b1f043d12731857422f6e9074db52348db1f5f3524ad3c91b6`,
`e14ded6ddd7ef617c2ee014dbf9e918de0e7c110013ff574e75de3358bb79a74`;
copy staging `e39790ab9273379b56438eb62f9c550f15da96371eace1fd98cd9f5683c89c87`,
`5c727e663623f6cfe5aa272adc97e4213f2b0243bafc4d3002ae2cb620b24a59`.
CTest log `6df9d3ff34ff61639733a5dca80b5e3aefe6bc2a8cbb257f6bb9efa7e4bf9bb8`.
Sanitizer leak detection was disabled and halt-on-error enabled.

Code-equivalent pre-commit Release and scoped sanitizer each passed adjacent
worker fit sources 257 / 6, clipboard 3,657 / 26, INSERT transforms 3,161,567 /
19, modification 17,155 / 21 and native offset 5,139 / 33. Their individual
log hashes are in `/private/tmp/offset3193-matrix-checksums.txt`, SHA-256
`a4d0ab31850b751e94e64f1de3fb8e78a3e869687eb7d772e09029d61cc94a4c`.
The pre-fix explicit-block-source witness failed 2 of 6 assertions; its log
SHA-256 is `906ced095a8e8c868564350160448a7e5a6753435e6c6a4397a5298d5a8255da`.

For the fit budget, a supporting Darwin arm64 Release `-O3` benchmark based
on `4080beb` measured 128 / 256 / 512 fit points against 126 / 254 / 510
segments. Straight cases took 0.56 / 1.93 / 7.48 ms; curved cases took 4.61 /
18.72 / 74.86 ms. Its scratch receipt
`/private/tmp/offset3193-fit-tangent-benchmark.md` has SHA-256
`b536902e20726734804b87033f447415f16b3f4d36adf4c0ee94c4bb6c666abc`;
it is supporting rationale, not exact-SHA acceptance. The 262,144-check
cap admits the measured 512-point case; eligible larger products are refused
with `LimitExceeded`. Scale/shear callers and the full A3.c gate remain open.
Platform CI, reentrant listeners, table atomicity and the compatibility cases
in the handoff above remain open; no aggregate milestone or subplan closes.

**Historical selected-root nested cache and cubic verifier slice:** this change stages owned nested INSERT caches one node at a time, transforming source data
and retained children separately while preserving update-enabled flags. It
preflights cache-only referenced blocks and source graphics before transfer,
rebinds explicit block sources and remaps verified live layers. At that historical SHA, populated disabled INSERTs inside copied block
definitions were refused. The later definition-cache slice above supersedes that
restriction for supported owned caches; extend its remaining matrix. The candidate retains the existing conservative
exact-type policy and table/listener limitations. The following exact-commit
receipt records focused copy/paste, independent-sibling, source-lifetime,
transform and sanitizer checks for the original code SHA. Requalify the rebased
SHA and complete the remaining compatibility and platform matrix before credit.

At that historical SHA, the cubic `RS_Spline` implementation no longer checked fit points against mutable or
stale display children: it recomputes a bounded display approximation from the
current net without replacing the displayed children. It caps control/segment
work and saturates finite tessellation counts before integer conversion. This
remains an approximation, not a fit-to-curve distance certificate: retain A3.c
until independently bounded curve-distance, parameter/branch and geometric
acceptance criteria pass. Keep invalid data, bounded exhaustion, source/cache
immutability, supported import/export and worker outcomes as distinct cases.

**Selected-root cache and current-net exact-commit receipt:** code/test SHA
`98d6388276b9211ea5b61dce6fdb490da06035a7`, parent
`b7f11cf2dc5cc902e5b2c69d71875e4bad05b221`. Exact-commit Release and scoped
ASan/UBSan each passed current-net tangent verification 67 assertions / 6 cases,
nested disabled-cache support 105 / 3 and complete INSERT copy staging 844 / 17.
Release registered CTest passed 2/2. Log SHA-256 pairs (Release, sanitizer):
spline `3092e9b5121d47433c0492a9098487d6f28555635ba21580731181afc48776b0`,
`799ae560695eb29a8820cdcb6aed7714a6c82f3d47c6566775b9febb58cfe73e`;
nested cache `101ba71d18ebcbb89d82589dbb332ae3bc77e51a3596d1c0242b31627c93da40`,
`f85fd84e719445f65c529982c530b377ce3b69645b908df6e75f751d47b94574`;
INSERT staging `df2af63fc596f876c97495b4925bf24fd21f0acadf5260546d59b5ee9a236669`,
`c02637be0ce2117eb73031f92671d2980bff82f03ba1a5ce824e358b4a0ec306`.
CTest log `12734f280454ed11442337afc7ac0817739e1f40161c71487f930dedb8162f38`.
Sanitizer leak detection was disabled and halt-on-error enabled.

Code-equivalent pre-commit Release and scoped sanitizer each passed full spline
7,362 assertions / 62 cases, tangent selection 337 / 19, clipboard 3,762 / 29
and INSERT transforms 3,161,567 / 19. The pre-fix spline witnesses failed 2 of
10 assertions (log SHA-256
`c24f18f24283b446cd17ca2f4dd84a697160118c8ffaef080cbc1478a3d13ca8`);
the two nested-cache witnesses failed before support (log SHA-256
`f32dc4412b447146cdabf58d80d36d7ee7dbb8cacdaaa7d21514edf706e1ab24`).
A supporting Darwin arm64 Release benchmark with 512 fit points and 256 /
1,024 / 4,096 spans measured 5.787 / 19.123 / 77.805 ms under concurrent load;
it is not exact-SHA evidence. The finite subdivision saturation probe source
and log SHA-256 are `de335da93fd25570866abc77c9852ac84dfe39c3903d16c749e612d4858b9b03`
and `7ca725828d10f88f7877ae84b6c94f6e9f0f11b6a17fd2511be46d0a5aaaa845`.
Allocation-failure handling remains inspection-based. At that snapshot, definition-contained
populated disabled caches and the fit-distance certificate were open; the later
implementation addresses supported cases. Specialized cache types, source-authority
policy, reentrant table publication and broader fit acceptance remain open.
No aggregate milestone or subplan closes.

**Historical cubic fit-distance witness, now rejected by the bounded verifier:** on code SHA
`98d6388276b9211ea5b61dce6fdb490da06035a7`,
`/private/tmp/offset3193-cubic-chord-proof/chord.cpp` builds a cubic Bézier
with controls `(0,0), (1/4,1/2), (3/4,1/2), (1,0)`, unit weights, endpoint
tangents `(1,2), (1,-2)` and tolerance `1e-10`. The verifier admits fit point
`(1583/131072, 93/4096)`, the midpoint of the first of 32 display chords.
Independently, exact rational arithmetic gives `Cx'(t) >= 3/4` and
`|Cy'(t)| <= 3/2` on `[0,1]`. At `t=1/64`, subtracting twice the horizontal
misalignment from the vertical gap leaves `3/262144`; therefore the distance
from the point to the whole curve is at least `(3/262144)/sqrt(5)`, approximately
`5.12e-6`, which exceeds tolerance. This was a false-positive witness on that historical SHA. The current bounded
verifier rejects it; A3.c remains open for its broader source, parameter and
acceptance requirements. Source, run log, exact proof script and proof log SHA-256:
`c4d3eaad191ba54cf1aefc441f7365ced123286d5bfdf446a039aa7f4932c1a4`,
`b94c864d9c648c9312d6bf3a55702edcc441d868277b10d1475af711d99171d4`,
`127a0cfd38f9056bb8c48a6fa4261fee77dcaedbf95b536bc631ed3cedf95e35`,
`617ba96691424c192f1e965c12929cc15be4ba10b06a5d86e96449db85b9132b`.
The helper was rebuilt against that exact-commit Release library; binary SHA-256
`2d32df900985792e9fde3f1603b7c1226ae9aa74eadf3eccf8a5ea5e0af2ea89`.
Its files and build recipe are in `/private/tmp/offset3193-cubic-chord-proof/`.

**Indexed linetype merge — scratch groundwork only:** prototype patch
`/private/tmp/offset3193-indexed-linetype-groundwork.patch`, SHA-256
`ac284ec6a53581e01fc6ce6bcb84bbd30cacaba08ec402869eb17cc6bfc11587`,
contains an unbuilt, unqualified indexed batch operation and draft tests. It
preserves normalized-key first-entry lookup and per-request modified-state
semantics in design, but requires independent review, exact budget/overflow and
alias tests, and matching collision/order fixtures. Referenced names and source
graphics are currently known after publication; a finite batch refusal there
would silently omit definitions. Integrate only through observer-safe scratch
staging or an equivalent prepublication transaction that resolves all names,
source order, allocations and failure statuses before publishing entities and
tables. Allocation exceptions and listener reentry require their own proof.
No progress credit follows from this scratch artifact.

**Open affine-transform witness — `LC_SplinePoints` fit mode.** A local
scratch test constructs fit points `(0,0), (1,2), (3,1), (4,0)` and applies
`LC_SplinePoints::shear(1)`. At parameter `0.5`, the expected affine image of
the original curve point is approximately `(2.46103, 1.80074)`; the resulting
curve evaluates near `(2.00695, 1.82370)`, a distance of about `0.454664`.
Two regenerated controls differ from the affine-transformed original controls
by about `0.772514` and `0.237575`. The witness is local Release evidence, not
an exact-commit qualification: scratch source
`/private/tmp/offset3193-splinepoints-shear-audit/witness.cpp` SHA-256
`8097ada0dabd2f140fe97cc13d184e56c35bcbae473bd06d7458ed2e8a33dc4a`, log
`/private/tmp/offset3193-splinepoints-shear-audit/test.log` SHA-256
`9d0e53d714b83ecdb358a3f336144097a70bb1ed1cc8d2574909dc5642be3290`, and
linked archive SHA-256
`c1a1b873734f0f31d3a686d894915b90f1b40cc9092e7cb4fb36097d80556766`.

`LC_SplinePoints::shear` transforms both stored point lists, then calls
`update()` → `updateControlPointsUI()`, which refits the control net in fit
mode using the changed chord geometry. `LC_OffsetCurveTransform::shearStagedEntity`
currently invokes that legacy void method, and `RS_Modification::getTransformedClone`
therefore cannot distinguish an unsuitable transformed net from success. Do not
claim that the new `RS_Spline::tryShear` qualification covers this family.

Implementation sequence, after A1.b/c and E1 owner decisions:

1. Specify whether the pre-transform represented control net remains the
   authoritative locus in fit-only, mixed, stale, closed/periodic and cut modes;
   specify whether transformed fit intent remains editable, is marked stale,
   or requires explicit conversion. Define fit tolerance and tangent transport,
   including nonuniform scale, shear and unsupported transformations.
2. Add a status-bearing, staged affine path for the approved modes. Transform
   the accepted control net and metadata on a private clone, use bounds updates
   that do not silently refit it, and propagate refusal through nested groups,
   modification preview/commit and worker source capture. Validate finite
   transformed values, representable outward tolerance and atomic failure;
   do not infer consistent fit binding merely because fields were transformed.
3. Promote the witness to a durable test with independent parameter samples of
   the original locus transformed analytically; include control/fit fields,
   endpoints, tangents and tolerance, direct and staged operations, no-op,
   preview/commit, failure, undo/redo and save/reopen where the chosen persistence
   contract supports it. Characterize nonuniform scale separately before
   asserting the same defect there. Run affected Release, scoped sanitizer and
   worker/file matrices on the final candidate. The witness is partial evidence
   and closes no milestone or subplan.


**Affine nominal-tolerance arithmetic — historical prototype and remaining work:** an independent local
prototype evaluates vector-rotation and shear norms with exact rational
inequalities and searches positive finite binary64 candidates outward. For
rotation it compares squared candidates against `t²(a²+b²)`; for shear it checks
the positive-semidefinite conditions for `q²I - t²AᵀA`. The scratch file is
`/private/tmp/offset-affine-bound-proof/proof.cpp`. The rotation half remains
scratch; ordinary-spline shear now uses the corresponding bounded outward norm.
Neither establishes a continuous geometry certificate or covers coordinate
rounding, and this slice does not qualify a milestone.

For rotation and the remaining shear paths, choose and implement a bounded, portable arithmetic contract
(including binary64 representation, allocation failure, underflow, overflow,
zero and nonfinite factors). Provide a status-bearing route for ordinary spline
transforms and propagate refusal through owned generic containers, hatch
metadata/update, native and plain staging, INSERT expansion, copy/paste and
compound modification actions. Direct virtual callers must have an explicit
observable fallback. Scalar rotation uses rounded sine/cosine values; decide
whether its tolerance follows the represented matrix or an ideal rotation.
Do not treat nominal norm transport as a bound on independently rounded points
at high origin. Require independent exact boundary oracles, state-preservation,
callback/reentry, no-op, supported transform, undo/redo and applicable
save/reopen tests before crediting any packet 10 unit.

**High-origin budget planning:** a scratch arithmetic proof checks exact source
subtraction and compares `local budget + max control L1 reconstruction error`
against a world budget with exact rationals for positive-weight spline and line
outputs. It is not integrated output proof. Native cache combination may elevate
lines to cubic in world coordinates, adding another rounding term; admission's
bounded drift also consumes error budget. Worker replies do not carry pre-rounded
local controls or the reconstruction bound, and host completion independently
recomputes world options. A shared worker/host policy must account for generation,
world reconstruction, combination and admission before enabling this case.
Scratch proof SHA-256
`a59a09ba5d6591819c624569c52198009ec45e8f82ebd1720bc083ff13b55756`;
no milestone or subplan is credited.

### Readiness map for remaining work

| Work | Entry and implementation handoff | Evidence and credit |
| --- | --- | --- |
| A1.b/c decisions | Specify stale and ambiguous fit intent in memory, save/reopen persistence, UI feedback and unavailable operations. State separate open, closed and periodic semantics and whether conversion is explicit. Choose branch/parameter provenance before enabling an edit. | An attributable decision identifies behavior for each input class and unsupported operation. Credit 5.1 or 5.2 only when its full decision is recorded. |
| A2.c and A3.b/c | Preserve the serialized net and existing unchanged-file control. Add decision-linked stale, ambiguous, tangent, closed/periodic and supported DWG cases. `hasCurrentFitDefinition()` checks a field fingerprint, not geometric agreement; import binds mixed metadata without proving a unique fit branch. Current DXF export omits stale fit metadata: retaining it across reopen requires a representation and compatibility decision. | Independently check locus, fields, attributes and reopen; demonstrate failure leaves source, display, bounds, undo and destination unchanged. The 512-point cap alone does not bound point-by-span nearest-point work: specify a checked total work bound, span limits, parameter/branch outcomes and exhaustion refusal in 7.5.2. Run the scoped Release and sanitizer matrix on the same source/test SHA. |
| E1–E3 editing | Define supported add/move/remove operations, provenance, tolerances and feedback; stage edits before publication. Follow with transform/callback/localization coverage and authoring paths only for advertised modes. | Each operation demonstrates preview, commit, no-op, rollback, undo/redo and reopen; record unsupported cases and source modes explicitly. |
| P1/P2 persistence | Choose representation and version compatibility after authority and edit contracts. Exercise current and older helpers and supported file versions with fresh fractional and high-origin platform fixtures. | Pin candidate, fixtures, reader/helper versions, outputs and independent geometry/attribute comparisons; record fallback and stale payload outcomes. |
| U1–U4 and F2/F3 | Obtain Trim dispositions, grip policy and independent operator/release work; assemble a final candidate after accepted changes. | Preserve unknown causes, retain artifact and interaction receipts, audit all applicable checks and skips on the final candidate, and record human review. Interim CI does not close F2. |

After every commit, recompute the milestone and subplan vectors below from
accepted evidence. A fixture, decision, documentation or partial implementation
commit carries the same full vector even when no milestone changes. Reopen only
evidence invalidated by the changed code, workflow, input or environment.


#### Next implementation slices: high-origin fit and transform readiness

The following are commit-sized handoffs, not completion credit. Keep the fit-source authority decision separate from geometric proximity: a proximity proof alone does not establish sample order, a unique parameter branch, or which stale fields are authoritative. Preserve the existing control net and refuse an unqualified edit until A1.b/c and E1 establish those contracts.

| Order | Implementation steps and dependencies | Evidence before advancing |
| --- | --- | --- |
| H.1 — shared quadratic joins and bounds | Use the same finite midpoint construction for spline-points segment extraction, bounds, renderer and quadratic SVG conversion. When the extrema calculation cannot represent an intermediate, enclose the control hull instead of publishing an understated bound. Keep this separate from the stronger claim that all high-origin curve operations work. | Positive/negative extreme and mixed-sign midpoint tests; open/closed joins agree with the actual segment representation; bounds enclose independently evaluated interior extrema; ordinary finite rounding and signed-zero behavior remain stable. Qualify drawing and exported paths with independent end-to-end fixtures as follow-up. |
| H.2 — nearest and derivative arithmetic | Inventory `LC_SplinePoints` nearest-point, intersection, length, trim and evaluation paths that subtract or square world coordinates. Express local differences before products and use a common scaling/comparison contract across segments; reject or conservatively bound operations when a finite answer cannot be certified. Avoid per-segment distance scaling that changes nearest-segment ordering. | Independent local-frame oracle for nearby points at large positive and negative origins, both open and closed, across segments; exact/near ties, zero-length spans, overflow/underflow and source-state preservation. Include full path and bounds comparisons, not just helper tests. |
| H.3 — fit-sample verifier and edit semantics | Preserve the current bounded proof as a proximity predicate, and integrate it into an edit only after fit authority, parameter order, ambiguity, topology and stale persistence policy are decided. Define input-scan, point–segment-pair and actual proof-work limits separately, including exhaustion and no-publication behavior. | Decision-linked source, display, bounds, undo and saved-file checks; crossing and reversed-order witnesses, exact limits and one-over cases, tiny geometry at large origin, and independent XYZ geometric expectations. |
| H.4 — transform tolerance and staging | Transport nominal fit tolerance by an outward bound for the represented transform while checking finite coordinates and propagating status through disposable clone, group, INSERT and hatch paths. Keep nominal tolerance distinct from transformed-coordinate rounding and do not infer support for custom or regenerating containers. Audit nonuniform scale, reflection, rotation, shear, identity, and direct legacy void callers as separate paths. | Independent rational operator-norm and predecessor tests; alias, invalid coordinate, zero, overflow, atomic refusal and unchanged sibling cases. Exercise nested owned/borrowed, disabled/enabled and specialized containers, preview/commit and undo; document precise refusal classes. |
| H.5 — final integration | After the above and the destination/dimension contracts are implemented, run the affected fit, offset worker, modification, copy/paste, rendering, export/reopen and platform matrix on the same committed source and test inputs. Reconcile all failures and explicitly document skipped configurations. | Record command, platform, artifact and source hashes, counts and logs; no final gate or broader feature percentage advances from a partial selector or a source-equivalent run where exact-head evidence is required. |

### Earlier combined implementation and qualification

The superseded combined receipts are in the [completed-work archive](offset_curve_2961_completed_gates.md#earlier-combined-qualification). Current implementation and open work follow.

### Current line and retained-text work

`80213246ea07f930db7a422d3ebf5a94d723c8ee` replaces the two-control-point
spline nearest projection with exact represented-coordinate XYZ projection and
stable convex interpolation. It covers short nonzero segments, Z, opposite
finite extremes, high origins and coincident endpoints. Scoped ASan/UBSan on
matching source/test inputs over the previous qualified overlay passed the
focused selector 20 / 1 and full spline-points excluding the slow case 4,495 /
50, with leak detection disabled and halt-on-error enabled. Logs under
`/private/tmp/offset3193-line-asan/` have SHA-256
`1598ee066488facbfb4c6e10186e97cb097a0eb69497ab3b041bb28d30a3d96a` and
`b447cc9f323a3a4bf91ec0d241e4911cdb7836dd234af7540dce6305c8196f49`.
A host-specific 10,000-query benchmark measured an ordinary line at 1.197 µs
per query versus 0.047 µs before; the old method returned incorrect results for
the tiny and extreme cases. Bound interactive costs on representative drawings
and consider a proven fast path; this result does not close H.2.

`d742490c2fcd1f5c17fab107cdfe03f95c7b9a40` repairs logical glyph parents when
owned MText display trees are copied or cloned, including nested stacked text,
while leaving borrowed children untouched. The scoped ASan/UBSan overlay passed
retained-display 193 / 2 and full text-source 1,258 / 16; its logs under
`/private/tmp/offset3193-mtext-asan/` have SHA-256
`fa253e80d7b6d5268308112b42fa8825914fd4efda3ad471fa81e322cf1c95cd` and
`249fb0452a8ec09de17b39598c50e0dc64b444a39521fc7b5312d18b2d4e6ef1`.
This preserves current font-letter-list references; font removal/reload,
retained transforms, dependency closure and end-to-end cached dimensions are
not yet qualified. D.3 and the cached-dimension refusal remain open. These are
source-equivalent scoped overlays, not clean full-library builds; combined
Release and platform runs must be recorded separately.

### Sampled nearest-distance ordering follow-up

`667e0d3fa801357e17ddff3fa464b7055d8607b3` corrects a further witnessed
failure: rounded component subtraction and `hypot` can reverse the order even
when rounded distances differ. The prior implementation failed 2/4 assertions
on the end-to-end witness; its log SHA-256 is
`e84604179e8dc99ba5c26fe02dc49309551461f3e7392fc91d5e4a2fa2fcb738`.
For finite candidates sharing a query the new path first bounds the factored
squared-distance difference with outward intervals. If necessary it retries with
a common reversible power-of-two scaling, then falls back to exact rational
arithmetic. Different finite queries also use exact comparison. It orders the
sampled points; it does not certify root generation or the overall solver.

Combined Release passed eight focused CTests, copy 5,763 / 74 and spline-points
plus arrows 4,933 / 55. Logs under `/private/tmp/offset3193-order3-release-`
have SHA-256: CTest `2ab34ff1994548d4ddea438e7d5e863c3e0f234bbe12c0952d19513137fe74ff`,
geometry `e506a3d122d29d9ac5ca901a6f4bec4b52133199d69cc30de0cfbec9a5a63e62`,
copy `b43ef70be76b3dfa13fab3d59e627f5bfe0f901f8bec564288e1e57286125885`.
Scoped ASan/UBSan on matching source/test inputs over the prior qualified overlay
passed distance-tie 554 / 4 and full spline-points 4,475 / 49, with leak
detection disabled and halt-on-error enabled. Logs under
`/private/tmp/offset3193-distance-order-asan/` have SHA-256
`53aa9e6c185be215394d9166cbe44fe700159c69bb185f32730c65243cd717b9` and
`fe77133c27a8af5567d8fe1a9fe057993e9398b92735b1db9816dc6d7bb0a888`.
This overlay is source-equivalent scoped evidence, not a clean full build.

An independent 30,000-case differential check against exact rational signs,
including cancellation and subnormal values under all four standard rounding
modes, found no false interval certifications; scratch log SHA-256
`7308aa8c0a86b6707f18fd9afd9973fa1a21dab020ef09515396ed956be14dc5`.
On one 4,096-control, `1e200`-scale workload, reversible scaling reduced the
always-filtered path from 12.66 ms / 137,316 allocations to 3.56 ms / 22,573;
the ordinary same-run result was 3.13 ms / 22,517. These are host-specific
measurements; exact fallback and overall latency remain subject to qualification.
H.2 and all aggregate counters remain open and unchanged.

### Nearest-distance filter and current checks

At the historical `0503536f5250cbc20c4dded7ec15d40bc7f7f33e`, the tie-only path bounded the factored
squared-distance difference using outward intervals when candidates share a
query. It uses the exact rational comparison whenever the bound overlaps zero,
overflows or cannot prove a sign. A 250-case analytic grid covers both signs and
endpoint/interior extrema; a maximum-finite query exercises fallback. This is
not a proof of root conditioning or ordering for unequal rounded estimates.

On the same host-specific 4,096-control tie-heavy benchmark, the filter measured
3.06 ms/query and 22,517 allocations versus 26.0 ms and 165,084 for the
unfiltered exact fallback; the selected-point checksum agreed. The filter
benchmark log SHA-256 is
`ba310f5f154d1fc904e5913ccca89b1bb820dee92fbda71e8f26774a44f1e7a8`; the
runs were not platform qualification. Three subsequent sequential alternating
runs gave medians 25.921 ms unfiltered and 2.931 ms filtered, with 165,084 and
22,517 allocations respectively; the pre-fix baseline was 1.898 ms but chose
incorrectly. Ordinary-query medians were 2.036 and 2.026 ms. Exact equality or
ambiguous intervals still reach the rational fallback. Combined Release passed eight CTests,
copy 5,763 / 74 and spline-points plus arrows 4,909 / 53. Logs under
`/private/tmp/offset3193-filter-release-` have SHA-256: CTest
`685d1b39b369abee025e8f7634383b2382670d964582f3d21797848d6dbf1224`, geometry
`306ce08ba97c49f8877b1981ae6baf5b0e179bda2a49fe75e18611191ccde24c`, copy
`51d5b74032f18e87a98531d1c15aa309a9a86f5d52663fdf3b4b300cef1fab1b`.
Scoped ASan/UBSan rebuilt the exact changed source/test inputs against the
preceding qualified overlay, with leak detection disabled and halt-on-error;
distance-tie passed 530 / 2 and full spline-points 4,451 / 47. Log hashes under
`/private/tmp/offset3193-distance-filter-asan/` are
`55a8073777a0fb196adf0b958fe712c42cce4de8ef71115ce6e5cf3462fd2f9c` and
`f5806771e922f27a29c00a36fc1c7a569f15a35f6185d1f59765560ce482dae9`.
This is source-equivalent scoped evidence; current-head platform CI and H.2
remain open. Progress remains 26/63 (41.3%), gates 7/21 (33.3%), D 0/8 (0.0%).

### Current implementation slice and verification (2026-12-03)

Code/test candidate `05d5ca3ebe2df309a21b53b947a697237adbac78` contains four partial changes:

- `27ddd8b181a5cfdc5d4b92a0f36f03bf28b11637` resolves equal rounded quadratic nearest distances by exact rational comparison of sampled binary64 points. The final witness failed 4/24 assertions before the fix and passes after it. Unequal rounded estimates, root conditioning and other high-origin paths remain open. A 4,096-control tie-heavy benchmark measured 26.0 ms/query and 165,084 allocations versus 2.10 ms and 22,517 before. The later interval filter below addresses that measured case; the baseline chose incorrectly.
- `c1755afec15c6720343ddcf0c9c2e2717790f016` includes the drawn circle in circular and dot dimension-arrow bounds after supported transforms. It does not add anisotropic ellipse representation or complete D.2.
- `b99ed53aeb0075b2cfbc6090dcbaa9ca5f8dcff3` characterizes a stale aligned dimension's real font-owned glyphs, arrows and style override, and checks refusal for seven built-in subtypes. Full transform, regeneration and style contracts remain open under D.1.
- `05d5ca3ebe2df309a21b53b947a697237adbac78` stages built-in circle, arc and ellipse conversion and transform checks before publication. It checks finite fields, bounds, full ellipse extrema and nondegenerate axis/radius collapse; reflected intermediate overflow, scale underflow and rollback are tested. Full conic fidelity, derived and container types remain unqualified.

Combined macOS Release passed eight focused CTests, copy 5,763 assertions / 74 cases, conics 306 / 3, spline-points plus arrows 4,403 / 52, dimension characterization 149 / 2, distance ties 24 / 1 and circular bounds 120 / 1. CTest log `/private/tmp/offset3193-wave3-final2-ctest.log` SHA-256 `14a68661e3459f9e06396895751835157c29122730e0c8bcf86287f4da128712`; geometry log `/private/tmp/offset3193-wave3-final-geometry.log` SHA-256 `b0eb4f94df0be26d4f52db7d5f24013c3240665685dafb92a624056a9a429839`. Conic and copy logs `/private/tmp/offset3193-conics-underflow-focused.log` and `/private/tmp/offset3193-conics-underflow-copy.log` hashes are `49845bcd76051eea0100aa8982c5125eca77666b120b7e6a2c9e693fc9aeb72f` and `4c7817f6b029345c2c64f44905a839492332de34c81d88e9f3d87567147a77bd`. Dimension log hash `727da21ee206baea6b633cf073b2de09c4aa62cb0c2e791aa36d00df6cfdce5c`; quadratic pre-fix witness hash `a8dbc3f923931f999fcf286365236ff20face290f9c945261785445148ca21ff`.

Scoped ASan/UBSan on pinned `b99ed53aeb0075b2cfbc6090dcbaa9ca5f8dcff3` passed dimension 149 / 2, circle bounds 120 / 1, arrows plus tie 482 / 7, spline-points 3,945 / 46 and copy 5,457 / 71. Changed objects were rebuilt against an immutable source snapshot and linked to the preceding qualified overlay/archive; leak detection was disabled and halt-on-error enabled. This is source-equivalent scoped evidence, not a clean full build and excludes conics. Under `/private/tmp/offset3193-b99e-asan-scoped/`, dimension, circle bounds, arrow/tie, points and copy log hashes are `60611241e4e8731b6d249a8daf0139d6399b2b1b0eb1c62c3358a6377b063732`, `86b87a8da2a14e563f06effb0319cd0fc990bd2d3eef3f22c4ead0c05436119e`, `4acadd0d4cdae646f7cfc7f7edef277691a471d354459476860a0ac6b80c7ed7`, `b9c07ca9be69924ad63bbd5fc85e200ee4ad7bd2e40026f52c1a585bb40db974`, `12477a4e0c61d51caa6715ef27da36ae3407db2705f13304c61c4ea327cdf491`.

Scoped ASan/UBSan for pinned `05d5ca3ebe2df309a21b53b947a697237adbac78` passed conics 306 / 3 and copy 5,763 / 74. It rebuilt the changed INSERT and copy test objects against the same overlays and prior archive, with the same options. Conic and copy logs under `/private/tmp/offset3193-05d5-asan-scoped/` have SHA-256 `ffb95d1d3abdc0fe2c2d6010966dfa772455edaa6c6b18f2f65f9c776b6b22dd` and `441de5994a47c121a3ce6d324f8c37222860ffd3ed0704945fd9ddb643a3e397`. Current-head platform results remain open. The full vector stays 26/63 (41.3%), gates 7/21 (33.3%) and D 0/8 (0.0%).

### Current code, evidence and next work (2026-12-03)

The combined code/test candidate for this receipt is `821c795564c7f7a84f4e78012f056464f58f9353`; it is superseded by `18f2f88715d804f4b70c218750e0ca999da3cfdc` for nearest-distance ordering.
It adds three partial implementation slices, each with its own complete
per-commit percentage vector:

1. `264fb441c482759562d9f45356b6f2c925141500` seals fit tolerance, constrained
   tangent state and XYZ/valid bits in creation and native-edit snapshots, and
   seals ordinary/native fit freshness. A callback that mutates these fields now
   invalidates a staged source even if its visible control net is unchanged.
   The capture/materialization protocol still cannot represent stale authority;
   this guard does not choose a persistence policy or close packet 9/10.
2. `3d9e564d9a759d8b9f40deac0d0a65a5f34958ff` forms quadratic nearest-point
   polynomials from local XYZ differences, normalizes extreme scales and
   compares unsquared representable distances. Finite high-origin open/closed
   and opposite-extreme fixtures now have independent nearest-point checks.
   At that candidate all distances above `DBL_MAX` could tie at infinity; the
   following commit addresses that ordering. H.2 remains open for disparate
   scales and root conditioning, line spans, intersection, length, trim and
   complete drawing/export paths.
3. `821c795564c7f7a84f4e78012f056464f58f9353` shares the actual decomposed
   transform sequence for exact built-in line and point checks between
   destination-winner preflight and INSERT expansion. It refuses a reproduced
   finite-matrix/overflowing-leaf case before publication, preserves the valid
   sibling, and keeps prior cached geometry on failed refresh. Other types and
   subclasses retain their prior behavior and are not credited as validated.

The combined macOS Release build passed six focused CTests, the creation-source
selection (435 assertions / 11 cases, including fit-seal 168 / 1), the
spline-points selection excluding the slow case (3,868 / 43, including nearest
33 / 3), and copy (5,308 / 69, including transformed leaves 54 / 2). The
pre-fix leaf witness failed six assertions. Corresponding logs under
`/private/tmp/offset3193-next-` have SHA-256: build
`a8d67a5e9edec8432080f25d5489083b1bfa626ed60353f194a897199ecc07c2`, CTest
`74c9e698c505aa4c6c60afb4f1316b9a14a12c70cd2bfcddb544c21557361721`, nearest
`7201b96b36b38e9ca171b6f13abb8c3bcbbb4bbf1c581bf6ad07813ebe939ab2`,
spline-points `7b7bedde08b4947332e71a9db43d47d2f4873e5aa170a271900d7e69364141de`,
fit seal `8eeec6d527de0b0df64023ebe92a0707de6367257bc0d85e66a0d4749efcb171`,
and sources `4e62a5bbc1fc2823c70a5386421a183f43c515aabebe18ebc3f50f3eb2ba853f`.
Copy log `/private/tmp/offset3193-leaf-release-copy.log` SHA-256
`787462edfb8b7f8b9eb718671146a8d14c1c0acb88491550410d01b0ee7defaa`;
the pre-fix witness log SHA-256 is
`98d826646b3cc1e43e8d0c30fbe6c1364da9697011a469e9665c333d645601c8`.
Scoped ASan/UBSan on an immutable `821c795564c7f7a84f4e78012f056464f58f9353`
snapshot passed creation-sources 435 / 11, fit-seal 168 / 1, high-origin nearest
33 / 3, spline-points 3,868 / 43, leaf 54 / 2, copy 5,308 / 69, spline
7,797 / 77 and native transform 1,128,427 / 26. Four newly changed production
units and three test units were rebuilt and linked with the unchanged preceding
overlay and archive; three common creation-runner objects were rebuilt. Leak
detection was disabled and halt-on-error enabled. This is source-equivalent
scoped evidence, not a clean full-library build or final-platform qualification.
Logs under `/private/tmp/offset3193-821c-asan-scoped/` have SHA-256: creation
`2c3cf1ad7c708519f2fb4e6f9fe59641fa7f450adae2f73014fbd09e67c461dd`, fit-seal
`3adc5c90802cd3f7642a6a244af8245726ebd5c5b222d58b70a7bb16289b1348`, nearest
`52522978f2a3c73cb42a0255146567bb22132c8decc2bc35d279b399c06720c2`, points
`12e1324bc5a9cda5295402c9ee61176e1453812d2a3ab0b3592942c892d1e668`, leaf
`a32f5b8eead0c2828d96c1230ecb8a6404b0b1d38bb94a49c63de41fe6dad3ad`, copy
`ed6b628baf9e0e23b44acc5b8e73354d7b939e6101e70fb955b84380769e7228`, spline
`e851aee79690079d9560804e0a0f54d72a301404246e322fdb72fb15647a1ed5`, and native
`28c065e4e06447cc506792ee09dcc57a6ad83102915077a11afbc585695328d9`.
Final platform jobs remain open.

For the previous candidate `1a473d9b6c1b30523163ceb48819afac71385887`, scoped
ASan/UBSan rebuilt all ten changed production and five changed test translation
units against a pinned source snapshot, then linked against the previous
qualified archive (SHA-256
`9748e7ed2f83aa7632477ceb4ebd4646bb35fa8cfc763eaf3efd7a55256774fe`).
With leak detection disabled and halt-on-error enabled, spline passed 7,797 / 77,
spline-points 3,835 / 40, midpoint/arrow 451 / 8, copy 5,254 / 67 and offset
transform 1,128,427 / 26. Logs under `/private/tmp/offset3193-bc594-asan-scoped/`
have SHA-256: spline `a8555f6faa1cca6e07aae2ef82e8407ef444bc106a03cb3971214afa7ce7ffcb`,
points `f1a45d3548a4000394a3dc3234bace05ede3b3b8b4ab2ea10dabe531708edefc`,
midpoint/arrow `f1140929a16ea10f4c947d3797799e48a4e7ca5f6343d52c6c2d54dd0ff55e66`,
copy `a3de91b6e4d6ed5bf80b312eb22aecdf8e198de884fc4740b7e93cfbfc022a07`,
and native `db05db693a06c300ed167338385b5001838cbf2684b56b99bc7c19d1ab7fce38`.
This is source-equivalent scoped evidence, not a clean full build or evidence
for the later three commits. The overall vector remains 26/63 (41.3%), gates
7/21 (33.3%), and D 0/8 (0.0%).

Commit `18f2f88715d804f4b70c218750e0ca999da3cfdc` adds mantissa/exponent
ordering for quadratic candidate distances exceeding `DBL_MAX`; the public
distance remains infinity when unrepresentable and rounded ties retain the
first candidate. Release tests pass 53 assertions / 2 cases against independent
exact-rational ordering and tie checks, and 3,921 / 45 for the full
spline-points selector excluding the slow case. Focused and full log SHA-256:
`0089cc9dc9b7ad455087a17bfdfb33834fd0fdb4601e31cefa11c695a6b02b39` and
`5ba5d48b08a039a55d756d1a18cbcb02074d4cbd5b4edaecddb93d31dd82c85f`.
The comparator is rounded, not an exact-distance proof. H.2 remains open for
near ties, disparate scales, root conditioning and other geometry operations.
Scoped ASan/UBSan on the pinned `18f2f88715d804f4b70c218750e0ca999da3cfdc`
snapshot passed high-origin 86 / 5, distance-order 53 / 2 and full spline-points
3,921 / 45; it rebuilt the two changed translation units over the prior scoped
overlay, with leak detection disabled and halt-on-error enabled. It is not a
clean full-library build. Under `/private/tmp/offset3193-18f2-asan-scoped/` the
high-origin, distance-order and full logs have SHA-256
`4bbe34793d44e0c7f35584c49bb7a28e5a7227d957274c4f790e27e8ca637368`,
`c5bc7594133ccd73f92d68f2f49c7b6f847f2281e42f352746ef0492dd6254c0` and
`3edd579ddaa1b3fbc5030e7c287e0f099d5b96cba14830e82e8487a0d41d65a3`.

Next, bound polynomial conditioning under disparate scales, qualify
non-quadratic paths, extend leaf checks by independently specified entity
families, and settle stale-fit authority before enabling those edits.

### Fit-binding capture characterization

`95a90a46ef9dda68542b312e69d0c629180af823` follows current, stale-control and
stale-tangent spline sources through creation snapshots, worker clones, the
actual staged batch request, both worker codecs and materialization. Owned
clones preserve the original freshness. Typed source values preserve fit fields
but contain no binding state; constructing a spline from either current or stale
same-data input marks it current. The ordinary raw Produce codec omits fit
tolerance and the constrained-tangent flag and vectors; its worker shell remains
unbound. A callback mutation invalidates the sealed source. The test checks
source data, display identity, bounds, undo and snapshot state; it characterizes
current behavior and does not approve it as the future authority policy.

Release passed 162 assertions / 1 focused case and 597 / 12 creation-source
cases. Logs `/private/tmp/offset3193-fit-binding-focused.log` and
`/private/tmp/offset3193-fit-binding-creation-sources.log` have SHA-256
`32ab2cc06b228ba13db0a1561184460645ac19d0125b405f13318003aa6dffd9` and
`a6133ec267f5279f203fe45c2d08c606f2dca60283cc15ca579d8a921446fa72`.
Scoped ASan/UBSan on a pinned `95a90a46ef9dda68542b312e69d0c629180af823`
snapshot passed the same 162 / 1 and 597 / 12. The changed test object was
rebuilt over the unchanged preceding qualified overlay; leak detection was
disabled and halt-on-error enabled. This is source-equivalent scoped evidence,
not a clean full-library build. The two logs under
`/private/tmp/offset3193-95a9-asan-scoped/` have SHA-256
`993b056100983628b9bcae5ca0c865121fc761db88a8f023cb9dad49d9570cdf` and
`4c6b87ebae9fd6cfc798b7da9e0c73b7b564c1d4238dba5c632a3cab7521241a`.
Actual worker execution and the decision-linked codec, callback and file matrix
remain open; do not credit A1/E1 or packet 9/10 from this characterization.

### Regression registration

`fc7192abfab686661187dffa86ca14c445d00ef0` registers focused high-origin
spline-points and fit-binding snapshot CTests and adds the creation-publication
runner to the bounded Linux and Windows build lists. Local Release CTest passed
both new registrations and the existing INSERT staging case, 3/3. The test log
`/private/tmp/offset3193-ci-registration.log` has SHA-256
`4d255163d1bcb740f63ffd0afb8e01ebb4a8a453483dab0fa87c744a69ec0bcd`;
the target-build log hash is
`b2d314744d59d4a8ee62115a9d54fd138de2419ca36c3c87c52cd92510a868e7`.
The updated platform workflow has not yet qualified on the new PR head.

### Current implementation and qualification receipt (2026-12-03)

Code/test commit `1a473d9b6c1b30523163ceb48819afac71385887` adds a shared overflow-safe midpoint to spline-points
segment, bounds, renderer and quadratic SVG join construction, with a
control-hull bounds fallback when extrema intermediates overflow. It adds
status-bearing ordinary-spline rotation with outward nominal fit-tolerance
transport and staged refusal propagation, uniform reflected circular-arrow
radius scaling, and destination-winning INSERT transform preflight for nested
and array transforms before publication. It updates the old disabled-cache test
to check the supported retained cache and resource mapping. H.2, dimension
transfer, actual transformed-leaf validation, batch-wide accounting, callback
lifetime and atomic table publication remain open; none of these partial changes
closes an existing milestone, gate or D unit.

On source and corresponding test inputs matching `1a473d9b6c1b30523163ceb48819afac71385887`, macOS Release explicitly
rebuilt the affected test executables. Six focused CTests passed; the full
ordinary-spline selector passed 7,797 assertions / 77 cases, spline-points
excluding the opt-in slow case passed 3,835 / 40, midpoint plus dimension-arrow
selection passed 451 / 8, and the broad copy selection passed 5,254 / 67. The
latter includes destination graph 59 / 6 and rotation-copy 74 / 1. The earlier
run with stale test executables is excluded; the initially failing high-origin
verifier expectation was corrected after checking that its sample lies on the
now-finite continuous segment, and all counts above are from reruns. The clean scoped
ASan/UBSan rebuild was stopped at 5%; the later source-equivalent overlay
qualification is recorded above. It does not qualify later code. Platform jobs
must be read against their actual head and not inferred from Release results.

Release logs under `/private/tmp/offset3193-current-release-`: build SHA-256
`6f00e1492d817056de58585f4e3e9d5ed94a30f23c56c1f7527954616b82545b`, CTest
`efbe25d8a96004d1fe212d4029dcbb8044703e5e7d50ce4e87a70a8447239d8e`, spline
`7d8bb5c9ebe9e5bca03acf6bb9a9c21fc5e152cf7a2b2b00b63ab4fc68aa4c05`,
spline-points `fd229048150afa42f9b4f4f0bb274799b8639c5d83a5af02b2e64088ecc85f1b`,
and midpoint/arrow `5252af6b73e5b2b914043fc5fb7fa94d22f9de8303a6c299e26b506aff045cd4`.
Copy log `/private/tmp/offset3193-destination-transform-audit/integrated-copy.log`
SHA-256 `ea7a09c96c71512ad0e3832966f63e9de0368007859c751cabfe3671afb0e703`.
The progress snapshot remains **26/63 (41.3%)**, **7/21 gates (33.3%)**, and
cached-dimension subplan **D 0/8 (0.0%)**; include D in each future commit vector.

### Current-codebase micro-plan for the first implementation wave

**Earlier combined code/test candidate:** `ce85605ed14b07dfea9754d3c6f569ebae0a483c` (superseded by `1a473d9b6c1b30523163ceb48819afac71385887`; this section preserves its historical evidence).
The preceding commits implement four partial slices:

1. `LC_SplinePoints` proves XYZ fit-sample proximity on its represented line
   and quadratic segments with exact candidates and outward interval bounds.
   The caller limit preflights distinct possible interior point–segment pairs;
   input vectors and generated-segment validation are separately bounded, and
   repeated heuristic/proof work has a 1,048,576-unit cap. Exhaustion refuses
   without publishing a match. Point order and unique branch provenance remain
   undecided. At that earlier candidate nonfinite generated joins refused; the
   subsequent midpoint and conservative-bounds work is recorded above. High-origin
   nearest-point and other arithmetic still require H.2 qualification.
2. Ordinary `RS_Spline` shear transports positive fit tolerance outward by the
   exact represented shear operator norm, validates transformed coordinates,
   and reports refusal before mutation. Supported owned staged paths propagate
   refusal; nonzero native shear demotes to a plain spline, while unqualified
   custom containers/spline subclasses refuse. This is nominal tolerance
   transport, not a bound on coordinate rounding. Direct callers, other spline
   families, nested special containers, callback/reentry and full E2 remain open.
3. All ten built-in dimension-arrow clone classes retain transformed geometry,
   pen/layer and subtype state. Full cached-dimension transfer still requires
   faithful text-tree staging, dimension styles and override linetypes.
4. Copy/paste preflights the destination-winning INSERT expansion graph before
   table publication, including normalized name collisions and affected
   existing roots. It rejects the reproduced cycle while allowing valid winners
   and independent siblings. The 4,194,304-unit cap is per candidate, not per
   batch; repeated destination scans, general staged-transform failure,
   observer reentry and table-publication atomicity remain open.

The combined macOS Release run passed 5/5 registered CTests. Scoped ASan/UBSan
passed ordinary-spline shear 88 assertions / 5 cases, spline-points certificate
54 / 6, INSERT staging 1,546 / 34, dimension-arrow clone 309 / 2 and offset
transform staging 1,128,427 / 26; the opt-in actual-work exhaustion case passed
4 / 1. Leak detection was disabled and halt-on-error enabled. Full source-
equivalent selections also passed RS_Spline 7,739 / 75 and LC_SplinePoints
3,720 / 37 under the scoped sanitizers. The binaries were built from the same
code as this candidate; the final header edit only clarified comments about
separate pair, input-scan and proof-work bounds. Platform CI is still required.
Logs under `/private/tmp/offset3193-ce856-*.log` have SHA-256: CTest
`b29755a7b0497ed9903f81db6634560ead27a27cf1febe52470ec06ccecfdad0`,
shear `d0b62eda87e651b73b8d5c007eeb22958a0c2858022d987933d8122f501814a5`,
points `1042ae86c8aea903b2e08ab51578407da3bfe76abee741699e2bb78ff539455b`,
copy `bd9506874a704ad8aa2c1a95b58f2dac8488329c488a1efa1764a1a63d1f44a1`,
arrow `b427d054a1ceb338c3ff66814d67f301c032b3ffa8cc3e572eca71c5dc7c1d9b`,
transform `be1a6311193e2ff9f1957dab50bd527f80b3d63c187d31aec666e87bf2408650`.
The opt-in exhaustion log `/private/tmp/offset3193-final3-asan-exhaustion.log`
has SHA-256 `40a041a03dc4153c5b62d22ce4e539fdb44b31424c3746d2acc586f50edfb601`.
These partial slices do not close an aggregate milestone or subplan.

**Earlier implementation candidate:** `ccca337d33aaebe0d32e5642ea185e8f6276c407`
(parent `c054eadb55725f7f48071a461938747f7353e537`). Both spline families now
normalize tiny constrained tangent vectors by component, so opposite vectors
cannot pass because scalar division skipped a small divisor. `LC_SplinePoints`
keeps nearest quadratic parameters consistent with endpoint distances and
normalizes formerly all-small solver coefficients; its general nearest-point
conditioning, unique branch provenance and full A3.c proof remain open.
`RS_Spline` recognizes a positive-weight constant span and uses exact rational
comparison only for an ambiguous rounded distance boundary. This accepts the
previously refused exact-boundary witness without exhausting the interval
budget, preserves XYZ and source/display state, and retains the global cap.
Local arm64 Release measured the prior linear, cubic and varying-Z constant
witnesses in 0.000106, 0.000029 and 0.000036 s respectively (single samples);
a 512-span, 511-sample near-boundary stress case took 0.384–0.388 s over three
runs. These are local measurements, not platform guarantees. Stress source
`/private/tmp/offset3193-tiny-tangent-witness/full_constant_stress.cpp` SHA-256
`2c6bcc01d34bd45c212c0d82e2a2340f3f49aa8af2f7c921660c6818e0d654e8`;
repeat log SHA-256 `25187c1c4c0eae1e9f02c927bddeda841c93c3583437662f85668a5ededef415`.

The copy path distinguishes retained cache references from definition expansion,
accepting tested finite back-references while refusing unsafe expansion cycles,
over-depth shared-suffix graphs and transfer cycles over 256 distinct blocks.
Ordinary planar degree 1–3 spline caches with ordinary line children retain
source fields, fit binding and independently transformed stale display. Spline
bounds include visible cached children and the control hull; detached layer
pointers are not dereferenced to check visibility. Dimensions, nonplanar and
higher-degree spline caches, native-offset carriers, other specialized children,
listener reentry and full table-publication atomicity remain open.

At the exact candidate, Release CTest passed 3/3 and scoped ASan/UBSan passed
spline certificate/bounds 76 assertions / 7 cases, INSERT staging 1,511 / 29,
and spline-points fit tangents 350 / 7. Leak detection was disabled and
halt-on-error enabled. Exact logs under `/private/tmp/offset3193-ccca-*.log`:
Release CTest SHA-256 `ea0108cb9594598a100228c52f611f6478661e8d647795548b4b83adb21d41f1`;
sanitizer spline `5fe103ec990d140df6f6555cd5ba1607ba397dc86ff1f6392f3f87463d8d7128`,
copy `5493be86bef2fd057c62f45941ebe7182595299b4fee3b57ab447cacb8361ee7`,
points `ba07b1523c213d151f60e2a787b116e14ddaf400795be34496b009809401cca5`.
Source-equivalent full selections passed spline 7,650 / 70, spline-points
3,666 / 31 and INSERT staging 1,511 / 29 in Release and scoped sanitizers.
These are partial implementations and close no aggregate milestone or subplan;
platform CI and final-candidate qualification remain separate.

**Earlier combined code/test candidate:** `82bbc3230e8da691144f0a3e7a18d2699f253e03`
(parent `65462499153dd1d4fc9915bb4c3f905a220505d0`). The first commit stages
supported stored disabled INSERT caches in copied block definitions; the second
replaces display-chord fit acceptance with interval-enclosed curve proximity and
fixes uniform non-unit-weight normalization in the shared spline bound. The
point proof uses `max(fitTolerance, 128 × epsilon × absolute coordinate scale)`;
it does not certify the serialized tolerance alone, floating-point tangent
directions, sample ordering, or unique branch provenance. The search covers
both sides of knot breaks and XYZ, caps interval checks at 262,144, and refuses
when no proof is established within the budget. The historical chord witness
now refuses; on that earlier candidate exact-boundary cases could conservatively
refuse even for a constant span. In a local arm64
Release exhaustion witness the cap took 0.174–0.177 s for a line, 1.134–1.172 s
for a cubic and 1.845–1.849 s for a cubic with varying Z on that historical
candidate; the later constant-span optimization below supersedes this witness.
Platform latency and general responsiveness remain open. Witness source
`/private/tmp/offset3193-verifier-worstcase/measure.cpp` SHA-256
`15eb452646cffde113582c5220ebe9bfadbf6cd36d386ff31d4d89ad7cd3d891`.

Exact-candidate macOS Release selections passed INSERT staging 1,305 assertions /
23 cases, complete spline excluding the dedicated exhaustion case 7,418 / 65,
mixed-fit file characterization 6,956 / 6, native offset 5,139 / 33, affected
fit-tangent and interval tests 14,474 / 10, spline bounds 11,291 / 8 and rational
worker cusp oracles 14,614 / 3. Scoped ASan/UBSan tangent checks, including
exhaustion, passed 397 / 23 with leak detection disabled; the same scoped
sanitizers passed INSERT staging 1,305 / 23 and the high-origin file selection
461 / 1. Platform CI remains pending. These partial slices do
not close any aggregate milestone or subplan; continue A1.b/c, A2.c, A3.b/c,
specialized caches, graph-cycle support and publication/listener work.

The exact-candidate Release logs under `/private/tmp/offset3193-combined-*.log`
have SHA-256: staging `c025badc00027a3cb3be7f9f46a0d09d8020bab75524c1b9f80eefb32bf1d23a`,
geometry `7128abfd24af22a3650597bf3f879b8089f252c93581fcc08f348605ccdb3d01`,
spline `ce346cf092d11a8cf4a95fdff58848dc7de297e28541e1c6ff1fd17655c8b78e`,
file `d21c8de4dbb0aaed94feaa0dffca8d10082ee62c2099a358645831886e3609dd`,
native `b2d4903b38e807751517f4b7c359018af365cc5e9b9cb8369cfbe246e57979dd`,
bound `cbf31162f941217cb89e4709b6db560ea927fec4dde9801eec1033b78267c219`,
worker `62985ce05ded87ce5170173c35ffd2ddf9ee77a1ecfa1e30e6a3cc987359ef92`.
The scoped tangent sanitizer log `/private/tmp/offset3193-82bbc-asan-tangents.log`
has SHA-256 `caccb17bcc3873e4895eb9767a63946116962f5c7b2317237aaec23ac2d27788`.
The sanitizer INSERT staging log `/private/tmp/offset3193-82bbc-asan-staging.log`
has SHA-256 `4dd76690f03dfd6a74df45f4a9a214f2260bba9e8107e84b4f19db854cf805d2`,
and high-origin file log `/private/tmp/offset3193-82bbc-asan-file.log` has
SHA-256 `621f8d3b08ae9cae86ed990e1b0e4356c908ba07e79cf165659579311681c6d0`.

Follow-up test/CTest commit `3f57080fc1a5d6ae3aef124567d0941240cd7238`
adds an independent analytic quadratic-curve oracle for position, first through
third derivatives, speed and cross-product bounds with five uniform weight
scales. It registers both certificate and definition-cache selections in the
existing platform test targets. Release CTest passed 2/2 (log SHA-256
`6464619599c70e2b824414f86c4ff17ec97cfa3bd5f83aafa1e266ae1cda2773`);
scoped ASan/UBSan direct selections passed certificate 248 / 5 and definition
cache 461 / 6, with logs SHA-256
`9120021c37a723c9d26bb6f7ca619b237139cd679cf38240ec38581a4faef1a3` and
`abf5fbbdf2f783e4cdbd6fbc3f84dc8d9d5a2f26dac86c7904b8288db76e9126`.
The sanitizer tree has format, integration and full CTest registration disabled;
its initial CTest invocation found no tests and is not a pass. The direct runs
used leak detection disabled and halt-on-error enabled.

Test commit `aec7a9dd71f3d8fb81933f859af6d0d4e7c80f8b` adds a DXF
save/reopen witness at origin `(2^40, -2^40)` for current and stale mixed
quadratic fit data. It independently evaluates the localized pre-save control
net, checks reopened locus and attributes, retains current fit data and confirms
that the current writer omits stale fit data. A source-equivalent macOS Release
run passed 461 assertions / 1 case (build log SHA-256
`bec52e384ead37305638fbd5f52441ead74ac1c277aaf91e9d669802726d29b4`, test log
`1a84f89cbb1addd00fa38d679c00a935975bbb9ebc86f2711caa6d1195bb86e2`;
`/private/tmp/offset3193-high-origin-reopen-{build,test}.log`). The scoped
sanitizer and full A2.c compatibility matrix remain open; this witness does not
choose stale-intent persistence policy or close any milestone or subplan.

The latest rebased candidate is `48cd5b309db6114161695824cea19b6249418c9e`
on master `944eac07c0f0036cf716584d2242f8ca58018cce`. The preceding
code/test baseline was `a72c71c5e55388cfe0d944d9683b975378096de7`. Its predecessor
`6d8a20b1ff95bb5b44f78231596b9bfeb8f6c8e5` maps from the previously
qualified code SHA `98d6388276b9211ea5b61dce6fdb490da06035a7`; those earlier
exact-SHA receipts remain historical evidence and do not qualify the rewritten
SHA by themselves. Rebased-candidate focused tests are recorded below; platform CI remains
separate qualification. Later commits must update this anchor when their
evidence changes the handoff.
The tracked cache and mixed-fit witnesses, unchanged-file mixed-fit persistence,
stale-binding DXF coverage, and cache cross-platform qualification are in the
current ancestry. A2.a, A1.a, A2.b, A3.a and packet 6.1 are complete. Keep the
unchanged mixed-DXF regression as a control while deciding A1.b/c and E1.
Final-candidate qualification remains separate from interim CI receipts.

| Commit slice | Current code and test anchors | Smallest useful commit and acceptance check | Completion credit |
| --- | --- | --- | --- |
| A1.b/c remaining decisions | `RS_FilterDXFRW::addSpline`, `RS_SplineData::clearFitDefinition`, and `RS_Spline::setFitPoints` / `setFitPointsWithTangents`; current import/export witness is `librecad/src/lib/filters/tests/lc_offset_fit_source_characterization_tests.cpp`. | A1.a selects serialized controls/knots/effective weights as mixed-source curve authority and preserves fit points as source intent. Decide stale/ambiguous fit presentation, unavailable edits, open/closed/periodic semantics, and field binding versus geometric validity. Use the completed A3.a limits; specify integrated per-span work and refusal separately in A3.c. | A1.b/c remain open until those behaviors are attributable; A3.a is complete. Do not enable fit grips or silent refitting before the contract is settled. |
| A2.c/A3.b/c compatibility and verifier | `RS_Spline::setFitPoints` / `setFitPointsWithTangents`, `LC_SplinePoints::fitControlPoints` and fit-data validation, plus the source codec and file tests above. | Extend the same independent oracle through genuine edit, stale payload/direct mutation, closed/periodic, tangent-constrained, supported DWG and high-origin cases. Bound point count, per-span work, recursion and memory before geometry work; test overflow, coincident chords, tiny local geometry at large origin and ambiguous parameter branches. Require failure to leave source fields, display, bounds, undo state and output file unchanged. | A2.c requires the file-compatibility variants. A3.b requires independent geometry expectations. A3.c requires the bounded implementation and refusal/resource evidence in Release and scoped sanitizer runs. |
| E/P follow-on — source editing and persistence | `LC_SplinePointsData` and fit provenance in `lc_splinepoints.h/.cpp`; `LC_SplinePoints::fitTangentsMatchCurve` and `fitControlPoints`; transactional typed source replacement in the worker client; request/result codecs and source persistence tests. | Follow packets 8–14 above in order: contract; authority binding; transforms/callbacks/localization; edit transactions; refusal/limits/authoring; versioned protocol and helper compatibility; then cross-platform inputs. For each enabled operation run preview, commit, no-op, undo/redo, save/reopen and stale-input refusal. Keep control-only, fit-only and mixed data as distinct test rows; include add/move/remove only where the UI exposes them. | E/P credits are atomic by the exact .a/.b/.c acceptance outcomes, not by code landing. Unsupported modes remain explicitly unavailable until their fidelity and atomic-failure tests pass. |
| U/F closeout — candidate-only actions | §§4–5 acceptance matrices and existing inventory/test receipts. | Resolve Trim observations without rerunning unaffected matrices; run packaged-app interaction, independent CAD and macOS release against hash-pinned final outputs; run affected CI/platform/version/sanitizer checks; update PR summary and record human review. | These milestones name the final candidate SHA. Any code/workflow change after qualification reopens the invalidated F2 and affected product evidence. |

**Commit cut rule for these packets:** aim for one substantive acceptance outcome
per commit. A test and its narrowly coupled fix can share a commit when they form
one reviewable change; keep fixture preparation, policy decisions, behavior
changes and platform receipts separate when their outcomes can be reviewed or
credited independently. Every commit still carries the full progress line,
including a no-change line for fixture-only, planning, workflow or evidence
commits.

**Interim PR candidate and CI snapshot:** PR head
`e163fbe4937e381696b1f672b4236b12857f8969`, parent
`00b8719e73c8dc60a724044b744a803da34d2bf5`, is a plan-only commit.
Text Foundations `47061593913` passed both configurations. DWG/DXF
`47061593808` passed Linux, Windows x64 and ARM64 bounded tests, applicable
persistence profiles and relocated-worker checks. Pixi PR run `47061593858`
and push run `47061584624` passed all five platforms. Continuous build
`47061593880` passed macOS, Windows x64 and ARM64 builds and MSIX packaging;
Linux, Snap, Linux AArch64 and asset update jobs were skipped. These are interim
results for this SHA, not final-candidate F2 credit; audit retained artifacts,
profiles and final-candidate applicability after all remaining changes.

**A3.a file-path qualification on preceding code/test SHA
`13d1cb79656e6739573f4aba7d35351891359167`:** the exact-SHA Release build of `librecad_dxf_closed_spline_tests` passed; test
binary SHA-256 `96c932615ed4ecf14f1e0200a9677851a52e1cf06b8ea421b92656bb6cc9e1e1`.
Command:
`QT_QPA_PLATFORM=offscreen /private/tmp/offset-3193-cache-drift-release/librecad_dxf_closed_spline_tests '[dxf][filter][spline][fit-points][budget]' --reporter compact`.
The selector passed 74 assertions in 2 cases. Log
`/private/tmp/offset3193-fitpoint-files-13d1cb7.log` has SHA-256
`fdab6904c729388da57e88a60f8f3589f14d55b3a105a8f60ce6435aa6a4764b`. The
registered `librecad_dxf_closed_spline_budget_tests` CTest passed 1/1; log
`/private/tmp/offset3193-fitpoint-files-ctest-13d1cb7.log` has SHA-256
`85f9e1d9bb953fdd3a6f02e18445fff28b95820e02aec19565f95092c4159916`.

The scoped ASan/UBSan build used Release with
`-fsanitize=address,undefined -fno-omit-frame-pointer`,
`BUILD_TESTS=ON`, and leak detection disabled. Configure log
`/private/tmp/offset3193-fitpoint-asan-configure-13d1cb7.log` has SHA-256
`69113b2136f98ba416e0014cf1bbc835533977e5ed768a042471b4d9dd67ad9f`. Build log
`/private/tmp/offset3193-fitpoint-asan-build-13d1cb7.log` has SHA-256
`6e52d1c7a25c6f6498f889a7d21cfef41fc2548d965a91f1d36d422bd066e70c`;
runner SHA-256 is
`0dc16741fa9004095edd1af189bfdc580f721916f6281337610cdd8512653992`. The
same focused selector passed 74 assertions in 2 cases with no ASan/UBSan
findings. Command:
`ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 QT_QPA_PLATFORM=offscreen /private/tmp/offset-3193-fit-budget-asan/librecad_dxf_closed_spline_tests '[dxf][filter][spline][fit-points][budget]' --reporter compact`.
Its log `/private/tmp/offset3193-fitpoint-files-asan-13d1cb7.log` has SHA-256
`ce7cd4650490be651fad2af3495adfd38aa8b6caad0d54eb0eef4b1071c66f66`.

**A3.b high-origin implementation and qualification on exact code/test SHA
`fca96c7359f9e08336fd680f4f94f6216249dcc1`:** Release build of
`librecad_spline_mirror_tests` passed; build log SHA-256
`6de9f7ecc76c9c652098e0bb6cbe59764cd73078d205e666f4cd967b0f55d70f`, runner
SHA-256 `4b23cab728ee34ee83d703330c4e4eb000a3aff13b381124c0b0c996ba4e8ef8`.
The independent high-origin quadratic Bezier case passed 11 assertions
(log `/private/tmp/offset3193-high-origin-fit-local-fca96c7-release.log`,
SHA-256 `5a3c63a5c8c625ce7346f5d954a780658ec720c0d9f468437845c35aab7f45df`);
`[RS_Spline][fitpoints][conditioning]` passed 134 assertions / 4 cases (log
SHA-256 `4b0de41ffc0cbe02490c6c703caf54407170db9c22cb17900e7e7e15f5571fee`);
`[RS_Spline][fitpoints]` passed 1,365 assertions / 14 cases (log SHA-256
`3b6bc74b831ca052aa831cb8242cc0c04cfed4bc9925c77bb32540d2a8e76d3b`).

The same target and selectors passed in the scoped ASan/UBSan build with leak
detection disabled and no findings. Sanitizer runner SHA-256
`9e598395ff371230e1ba9c74a708f9356009229f2eff711d2aec6f8a73365ec2`.
The high-origin case passed 11 assertions (log SHA-256
`c9bda3e2e4dd9a34dc5fa1a616af09d766d6433551af8b10868422d3ab99fda8`),
conditioning passed 134 assertions / 4 cases (log SHA-256
`7c82ff614f09d01e86ac6740c4976c3007592516dbb89c8c2a56a53372015f01`), and
the full fit-point selection passed 1,365 assertions / 14 cases (log SHA-256
`9b798221d0b9e83950913b585fbdc34fd39e574209686ebce0b3c6781e45ece8`).

**A3.b scale and degeneracy qualification on exact source/test SHA
`43fb561d729ba169732bd1b8c63461e11c75e0b3`:** source/test diff from parent
`9f9e5d597964589eed60fbcb3c0536cf5fec012d` has SHA-256
`2c27422d826518bc3633353a522c4d80833509222ce21ece6e0ba43b05d0098b`.
Release configuration: `CMAKE_BUILD_TYPE=Release`, `BUILD_TESTS=ON`, with
sanitizer flags empty; build `librecad_spline_mirror_tests`. Build log
`/private/tmp/offset3193-fit-geometry-43fb561-release-build.log` has SHA-256
`35f2840f6168dc554b6e920fcec7bb5a3ae3a27d99a5af3336acf60421a7fbb5`; Release
runner SHA-256 is
`aeacf6c6da746e20fa250887afc57793b35096fb7f88947ae963413f629511e7`.
`[RS_Spline][fitpoints]` passed 1,405 assertions / 15 cases (log
`/private/tmp/offset3193-fitpoints-geometry-43fb561-release.log`, SHA-256
`d4929e07250d692d4f3d7f4a5841668cc8f47a572966653956dc4ec90ca68bd1`); the
degree-clamp/degenerate regression passed 38 assertions / 1 case (log SHA-256
`5b643ed67a0d7c380ff394041a06f3e72b16d9e541eaa87c11837a199ccbbb54`). The
same selectors passed in scoped ASan/UBSan with leak detection disabled and no
findings. Sanitizer runner SHA-256 is
`7cccf2815b2a9642538acb2571a9c7f86a8b82241bbc6eba7e5be7cc0270617f`; full
fit-point log SHA-256 `2674c7d15e8efb8f88a52a1cbfbc2c45857f3602f1a81a58b4f6789df1372ab6`,
degenerate selector log SHA-256
`278fb7239cf1946be2d55045bf5f93ce14ac7572b44d94eba24a342e5221d006`.
The independent 4-point cubic oracle solves its interior controls from a 2×2
Bezier system and checks every fit sample at its fractional parameter; the
`1e-8` case keeps its geometry above the endpoint-closure tolerance while its
second difference falls below the prior drawing-unit cutoff. The constant
curve case verifies two identical inputs produce two valid controls, degree
one, a valid knot vector and the same evaluated point throughout.

These receipts close 5.3.5, A3.a and packet 7.3. The `fca96c735` and
`43fb561d7` cases provide exact-SHA high-origin, degenerate, fractional
parameterization and scale-aware evidence for A3.b. Packet 7.5.1 now enforces
the shared 512-point cap before constrained tangent verification and passes
its exact-boundary/oversized refusal checks in Release and scoped ASan/UBSan.
Ambiguous/stale-source outcomes remain open. Stale-data and integrated
verifier qualification remain in A3.c. Next work is the A1.b/c source-authority
and topology decisions requested from the owner, followed by packet 7.5.2 and
the complete affected verifier matrix. M-12
and M-13 retain their complete comparison receipts and await owner disposition;
do not rerun either without a materially better identity-controlled setup.
Current progress is §1 9/9 (100.0%), §2.1 4/9 (44.4%), §2.2 0/9 (0.0%),
§2.3 0/6 (0.0%), §2 total 4/24 (16.7%), §3 9/9 (100.0%), §4 1/12 (8.3%),
§5 3/9 (33.3%), overall 26/63 (41.3%), and 7/21 gates (33.3%).

Current packet milestones: 1=4/4 (100.0%), 2=2/2 (100.0%), 3=2/2 (100.0%),
4=1/1 (100.0%), 5=1/3 (33.3%), 6=0/1, 7=0/2, 8=0/3, 9=0/1, 10=0/2, 11=0/1,
12=0/2, 13=0/3, 14=0/3, 15=0/2, 16=0/3, 17=0/3, 18=0/3, 19=0/3,
20=0/3. Current commit-sized subplans: 1=4/4, 2=2/2, 3=2/2, 4=3/3
(100.0%), 5=5/7 (71.4%), 6=1/6 (16.7%), 7=4/7 (57.1%), 8=0/3, 9=2/3 (66.7%), 10=0/4,
11=0/4, 12=0/3, 13=0/3, 14=0/4, 15=1/17 (5.9%), 16=0/4, 17=0/4,
18=0/3, 19=0/3, 20=0/3. Use these accepted IDs as the starting point for
each next commit; recompute invalidated evidence before crediting progress.

**First focused commands:** for cache policy, build
`librecad_offset_worker_kernel_tests` and run each named op-8 selection with
`--reporter compact`. For mixed-fit source characterization, build
`librecad_fit_source_characterization_tests` and run
`"[dxf][filter][spline][fit-points][mixed-control-fit][characterization]"`;
that pinned A2.a target and CTest case are complete on SHA
`80d101c30763112fb7462d0f96d38addef0e2a63`; it also covers A2.b's unchanged
mixed-DXF save/reopen regression. The exact-SHA focused selection passed
1 case / 2,071 assertions and its CTest passed 1/1. Build `librecad_tests` and
run the existing `[dxf][fit-points]` selection for adjacent fit-only and
tangent cases; on the same SHA it passed 14 cases / 52,054 assertions. Check
each selector's case count is nonzero. These are development selectors; the
file-version, sanitizer and platform lanes remain the wider exit criteria in
§§1–5.

**Fixture provenance correction:** the earlier scratch note described these
cache carriers as macOS-written. The tracked evidence does not establish the
authoring platform. That wording is corrected above; cross-platform credit now
requires an explicitly authored input and a recorded source/helper identity.

**Historical S1.c implementation chain:** before the 2026-12-03 rebase, exact
implementation head `90af4cee21523fdcfaf0e5edc8adb48035b5d131` was an ancestor of
S3 baseline `2199a1ecc3585121be9855e4bf7a924307aa3644`. The current range-diff
maps it to `99a92a82593c6d0213810228e1db4d44a9bd03a8`; its old SHA is no longer
an ancestor. The source/test diff from characterization commit
`e75b638fac6ced6e014903be2adbc69e78fa6a52` has SHA-256
`c73f4afc389bc0e99f851facabb8630cd76b3cfc4d0b447f953033a3eb7d8fa4`. The
historical packet-entry head `0459bcbbe78c6c6eec7e1b73bd9864efd8012d0d` maps to
`6d82afa1883b5f781433dab15f1fd7d635d11bd5`; the pre-rebase local commits formed
a linear fast-forward chain from that point. Exact-SHA Release and sanitizer
results are historical evidence recorded below. The plan-bearing commit
`8dc43d53` closed S1.c, moving closeout
to 9/63 (14.3%), §3 6/9 (66.7%), and 3/21 closed gates (14.3%); later plan
commit `921f8fe` carried that snapshot without changing milestone status.

S1.a/S1.b, S2.a–S2.c and S3.a–S3.c are complete. The mutation entry
point is `RS_Spline::setKnot` in
`librecad/src/lib/engine/document/entities/rs_spline.cpp`. The file lanes are
`makeSplineFromDrw` and `RS_FilterDXFRW::writeSpline` in
`librecad/src/lib/filters/rs_filterdxfrw.cpp`; the regression home is
`librecad/src/lib/filters/tests/dxf_closed_spline_tests.cpp`. Existing tests
cover untouched closed/periodic round trips. S1.c now proves accepted knot edits
survive export and production-reader reopen across DXF and all six enabled DWG
revisions, using exact raw fields and sampled locus comparisons. Keep R12
polyline behavior under completed S2.c; its adjacent R12 selection was rerun
because the writer path also canonicalizes the reserved marker.

**S1.c observed behavior and current codec decision:** before the codec change,
the edited noncanonical wrapped tail reopened as a different net: controls 8→11,
knots 12→15 and weights 8→11. Its bounds and display-child count changed, and
the maximum bidirectional sampled locus distance was 1.10290643633691654.
The baseline was reproduced by the `[knot-edit]` case on source tree
`ac902bcf59094e313444aadc9fbdf95f95a31fac` (815 assertions, 14 expected
failures); untouched legacy, clamped-closed and open-meeting-ends rows remain
compatibility controls.

The candidate uses reserved XDATA application ID
`LIBRECAD_SPLINE_RAW_NET`, version 1 (group 1001 plus one integer group 1070).
It records the interpretation needed to recover a closed wrapped raw net; it
does not replace or alter the geometry fields. The importer honors it only
when there is exactly one complete, supported marker group, the closed/periodic
flags are present, the control net is wrapped, and `WrappedClosed` validation
succeeds. Unknown versions, malformed groups, duplicates and absent markers
continue through the legacy import path. The writer removes stale/duplicate
reserved groups, emits one canonical marker only for a `validate()`-passing
wrapped net whose closed entity fails the reader's geometric-closure or
periodic-knot recognition, and retains unrelated XDATA. Canonical wrapped
nets stay unmarked. Normal DXF/DWG SPLINE output can carry the marker; R12
removes it because S2.c writes a polyline. APPID registration
must match emitted markers. This is a narrowly scoped subtype-restoration rule:
it selects the internal type for a raw net that already passes wrapped-spline
validation; it does not rewrite controls, knots, weights or the locus. If the
marker is incomplete, duplicated, unknown or yields invalid data, use the
existing import fallback. Do not infer the type from repeated controls alone.

**S1.c sequence and sub-plans (completed):** the characterization, code/test
implementation and exact-SHA qualification are split below so each commit has
an auditable boundary. Commits `e75b638` and `90af4cee` both carried unchanged
progress; this plan-bearing commit records the exact code SHA, hashes and full
acceptance matrix, then credits S1.c. Future PR commits continue the same
progress-line and ledger rule.

1. **Characterization — complete at local commit**
   `e75b638fac6ced6e014903be2adbc69e78fa6a52`. Capture rational weights;
   exercise no-op, first, interior, wrapped-tail and period-boundary edits;
   save and reopen through the production reader. The pre-fix DXF run had one
   case and 815 assertions, with 14 failures isolated to the edited
   noncanonical tail. It is intentionally a failing baseline and leaves
   progress at 8/63 (12.7%). Preserve the baseline DXF hash and log in that
   commit's ledger row.

2. **Minimal reader/writer correction — complete at `90af4cee`.** The
   implementation keeps the versioned marker in the importer, writer and APPID
   collection path; canonicalizes the reserved marker; preserves foreign XDATA;
   and leaves valid unmarked legacy input on the existing path. Malformed,
   duplicate, unknown-version and absent-marker controls prove that only one
   complete supported marker enables raw-net interpretation. The exact-SHA
   Release matrix passed the edited DXF and six-revision DWG matrix (1 case /
   5,819 assertions), marker controls (1 / 52), periodic selection (2 / 8,104),
   broader closed-spline round trips (11 / 14,302), `[RS_Spline]` (43 / 4,027),
   and R12 requalification (7 / 2,919). Exact-SHA scoped ASan/UBSan passed the
   periodic matrix (2 / 8,104), marker controls (1 / 52) and R12 selection
   (7 / 2,919), with leak detection disabled. Commit `90af4cee` correctly
   reports unchanged progress: §3 5/9, overall 8/63, gates 2/21. Exact logs and
   hashes are in the qualification tables below.

3. **Focused completion checks — complete on exact commit `90af4cee`.** The
   Release build and all six selections, plus the three scoped ASan/UBSan
   selections, passed on the committed source/test tree with DWGSUPPORT enabled.
   Sanitizer leak detection was disabled. The edit matrix observes degree,
   flags, controls, knots, weights, bounds, display children and independently
   sampled locus for each edit and output format; it records DXF and DWG versions
   plus 42 output hashes. Do not claim subtype identity where the file format
   does not encode it. R12 was rerun because `writeSpline` strips the marker on
   the qualified polyline path; that remains S2.c requalification, not new S1.c
   credit.

4. **S1.c acceptance and progress update — complete in this plan-bearing
   commit.** Canonical, nonuniform rational and noncanonical-tail edits round-trip
   across DXF and supported DWG revisions with the raw representation, display
   state and sampled visible locus preserved. Untouched legacy, LibreCAD
   2.2.0/2.2.1, clamped-closed, open-meeting-ends and marker malformed/unknown/
   duplicate/absent controls are retained. No S1.c export-refusal case exists:
   marker-capable versions write the SPLINE, while R12 emits the already-qualified
   ordinary polyline path; S2.c separately verifies byte-identical preservation
   of an existing destination on refusal. The exact Release and sanitizer
   results on `90af4cee` meet this milestone's exit conditions. This plan update
   credits S1.c: §3 6/9 (66.7%), overall 9/63 (14.3%), closed gates 3/21
   (14.3%). If later code invalidates this evidence, reopen S1.c in that
   commit's progress snapshot.

**S1.c qualification evidence.** The exact tested source/test tree is commit
`90af4cee21523fdcfaf0e5edc8adb48035b5d131`, parent
`e75b638fac6ced6e014903be2adbc69e78fa6a52`. Its code/test diff from that parent
has SHA-256 `c73f4afc389bc0e99f851facabb8630cd76b3cfc4d0b447f953033a3eb7d8fa4`;
plan edits are excluded from this code/test identity. Release: CMake
`CMAKE_BUILD_TYPE=Release`, `BUILD_TESTS=ON`, `DWGSUPPORT` enabled. The edited
matrix covers DXF and DWG R2000, 2004, 2007, 2010, 2013 and 2018. Release
target build:
`cmake --build /private/tmp/offset-3193-s1c-release --target librecad_tests -j4`.

| Release selection | Result | Log artifact (SHA-256) |
| --- | --- | --- |
| Baseline on pre-fix source tree `ac902bcf59094e313444aadc9fbdf95f95a31fac`: `./librecad_tests '[knot-edit]' --reporter compact --durations yes` | Expected failure: 1 case / 815 assertions; 801 passed, 14 failed only for edited noncanonical tail. Export SHA-256 `cbe0d20b5a8a4d2aa0576060283d5f8634dd8bb57eff3f911442a93b55437fbb`; controls 8→11, knots 12→15, weights 8→11; bounds/children changed; maximum sampled bidirectional locus distance 1.10290643633691654. | `/private/tmp/offset-3193-s1c-baseline-2c473f282.log` — `820911e8f3f50b9e9397eb96f3c68d1eabfc8c0dd8814483513a74f7ee7e99d2` |
| `./librecad_tests '[knot-edit]' --reporter compact --success --durations yes` | Pass: 1 case / 5,819 assertions; edited raw net across DXF and all six enabled DWG revisions. The log exposes the per-export hashes; 42 unique revision/edit hashes are listed in the manifest. | `/private/tmp/offset-3193-s1c-marker-format-90af.log` — `a739fcf4de4eb0e1954a9ef29d6b67cbb7e78d80404592d2069ab3a324bf6cf6`; manifest `/private/tmp/offset-3193-s1c-output-hashes-90af.txt` — `4bf62271619a093a07c94a1747d5155d8dc2ea9422b13262b617199a2cf586a5` |
| `./librecad_tests 'Closed spline raw-net marker requires one supported complete group' --reporter compact --durations yes` | Pass: 1 case / 52 assertions; supported, unknown, malformed, duplicate and absent-marker behavior. | `/private/tmp/offset-3193-s1c-marker-controls-90af.log` — `41138d25b70dad907dc2e41912cd319abbf29a0ee7b5519ae4581f670ea30fb0` |
| `./librecad_tests '[dxf][dwg][filter][spline][periodic][roundtrip]' --reporter compact --durations yes` | Pass: 2 cases / 8,104 assertions. | `/private/tmp/offset-3193-s1c-periodic-release-90af.log` — `81ecf68ec85ba5ba3104254364961b86a5b180d67bac797824067097020415ff` |
| `./librecad_tests '[dxf][dwg][filter][spline][roundtrip]' --reporter compact --durations yes` | Pass: 11 cases / 14,302 assertions. | `/private/tmp/offset-3193-s1c-roundtrip-release-90af.log` — `a916308f708efd6f0c846a103ec3c9b6c97be7da202ff8c4192d6b654a41c2c6` |
| `./librecad_tests '[RS_Spline]' --reporter compact --durations yes` | Pass: 43 cases / 4,027 assertions. | `/private/tmp/offset-3193-s1c-rs-spline-release-90af.log` — `38ca315cac535aeb4d8610341409ae3c022552414325013385c554f1d5ad495b` |
| `./librecad_tests '[curve-offset][d1][persistence][r12]' --reporter compact --durations yes` | Pass: 7 cases / 2,919 assertions. R12 was requalified because the writer also strips the marker on the polyline path; this gives no new S1.c credit. | `/private/tmp/offset-3193-s1c-r12-release-90af.log` — `8429811dd6388c21d856febd07560071133e2c4f8030ece923ef6086e8fc50c4` |

**S1.c ASan/UBSan evidence.** A Debug target for exact source/test commit
`90af4cee21523fdcfaf0e5edc8adb48035b5d131` was built with `BUILD_TESTS=ON`, C and C++ flags
`-fsanitize=address,undefined -fno-omit-frame-pointer`, executable and shared
linker flags `-fsanitize=address,undefined`, and `DWGSUPPORT` enabled.
Build command:
`cmake --build /private/tmp/offset-3193-s1c-asan --target librecad_tests -j4`.
The exact-commit target build completed before these selections. Test environment:
`ASAN_OPTIONS=detect_leaks=0`,
`UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1`.

| Sanitizer selection | Result | Log artifact (SHA-256) |
| --- | --- | --- |
| `./librecad_tests '[dxf][dwg][filter][spline][periodic][roundtrip]' --reporter compact --durations yes` | Pass: 2 cases / 8,104 assertions; includes all six DWG output revisions. No ASan/UBSan report; leak detection disabled. | `/private/tmp/offset-3193-s1c-periodic-asan-90af.log` — `6bbb0eaacf44f50f9c71887edf97c26b6828f1b9ded9ad00ec9d185112665f22` |
| `./librecad_tests 'Closed spline raw-net marker requires one supported complete group' --reporter compact --durations yes` | Pass: 1 case / 52 assertions. No ASan/UBSan report; leak detection disabled. | `/private/tmp/offset-3193-s1c-marker-controls-asan-90af.log` — `b6f513fd89758d1574bf51a01d434f525d6bb99058fad25a94080bc4ee54d1e3` |
| `./librecad_tests '[curve-offset][d1][persistence][r12]' --reporter compact --durations yes` | Pass: 7 cases / 2,919 assertions. No ASan/UBSan report; leak detection disabled; this requalifies S2.c output behavior only. | `/private/tmp/offset-3193-s1c-r12-asan-90af.log` — `29dc368bf27da486bdb38396820907da4df48f297909f69494033e5ba75c2994` |


**Historical S1.b baseline at `937da96cb`:** the closed setter mutated the live
knot vector, normalized it with `ensureMonotonic`, then regenerated periodic
wrapping; this could discard requested tail values and change repeated-knot
multiplicity. It bypassed the open setter's preflight, and `update()` cleared
visible children before validation. These statements describe that historical
revision, not current code.

**Current S1.b behavior at `f3685807a`:** wrapped-closed `setKnot` addresses
the stored `m_data.knotslist`. On recognized periodic extensions it propagates
phase aliases; a period-boundary edit adjusts later period lengths, while a
nonperiodic/noncanonical stored tail is edited in place without normalization.
It validates a complete finite, sorted candidate and the resulting spline
before publication, preserves geometric seam status, rebuilds a disposable old
view if needed, atomically replaces prepared data/display/bounds, and notifies
only after acceptance. Rejected values and allocation/length failures do not
mutate live state. A real accepted edit clears the fit definition; bit-identical
no-ops retain their existing behavior. Release and scoped ASan/UBSan overlay
runs each passed `[RS_Spline]` (4,027 assertions / 43 cases) and
`[curve-offset][d1][persistence][r12]` (2,919 / 7); sanitizer leak detection
was disabled. S1.c is complete; full candidate-head CI remains open.

**Current S1.c codec evidence:** the pre-fix behavior and versioned XDATA
interpretation above are implemented in the importer, writer and APPID
collection path at `90af4cee21523fdcfaf0e5edc8adb48035b5d131`. Exact-SHA Release
and scoped ASan/UBSan results, artifact paths and hashes are recorded below.
The source/test patch identity is pinned to its parent, and the exact-SHA
Release and scoped sanitizer results are recorded below. This work is complete;
only later candidate changes that invalidate these inputs reopen it.

The S1.b and S1.c implementation sequences and all S3 mirror work are
complete. S3.c's wrapped/derived regression, focused target and three-platform
CTest qualification are recorded above. Section 3 has no active implementation
packet. Every commit continues to record a `Progress after this commit:` line
with full section, overall and gate percentages, all 20 packet-milestone
percentages, and all 20 packet subplan percentages, whether counts change or
remain the same.



### Decision records required before dependent code

| Decision | Owner | Record before implementation |
| --- | --- | --- |
| Cache fidelity | Maintainer decision recorded 2026-12-02 | Bounded XY drift and exact metadata contract, implementation and fixture receipts are complete under C1–C3; final-candidate applicability remains under F2. |
| Fit authority and edits | Maintainers and geometry implementer | First record authoritative fields and how unavailable edits are presented. Then record parameter provenance, branch choice or explicit conversion, permitted edit error and atomic refusal behavior. |
| D0 grips | Maintainers | Distance-grip locations, snap behavior and acceptance examples. |

**Cache decision recorded:** a reproducible nine-carrier schema-2 R2018 DXF is
now tracked at
`librecad/src/lib/filters/tests/testdata/offsetcurve_cache_repro/`; its exact
SHA-256, generator command and per-handle Linux probe measurements are in that
directory's README. This exact file was regenerated on Darwin arm64 from code
SHA `1de9992f8f49cd7cfb49bbbeb02d0c16499a9a32`. The earlier scratch artifact's
original authoring platform remains unknown. The Linux diagnostic on this same
file observed six exact-cache mismatches among handles `74`–`7C`; regenerated
controls differ in a few coordinates by at most `8.881784197001252e-16` per
coordinate. The maintainer selected the bounded-drift contract recorded in
§1: regenerated output is the admission oracle; admitted serialized geometry
stays authoritative on open; exact metadata and four-ULP/scale-aware XY bounds
preserve native editability; other cases use the ordinary-spline fallback.
This policy does not approve any tolerance for fit-point editing.

**Actual worker binding characterization:** `7a21f720bdd48746e4bfc5d78ee937ca5ea905df` starts with a stale mixed `RS_Spline` and a newly constructed current spline containing identical values. It sends each through the real helper's typed generation, checks the same output and an independently evaluated quadratic offset, materializes a source, and saves/reopens a native R2018 DXF. Both materialized sources report current binding: the typed wire values cannot represent the original freshness state. The original stale entity remains stale. The registered focused CTest passed 1/1; focused case 447 assertions / 1, adjacent mixed-fit selection 1,513 / 2. macOS arm64 Release build/focused/CTest/adjacent log SHA-256 `47d4b283d52488d1263f1bac8b3338eeffe60c1a3cf46717ed32eb8863450d82`, `6f5d3166a571f19eca4cbf07b635002599dbb1b06bcf3d3022ba7f51fad23ade`, `ec9d23402425e289cc7f65e1346040e172cd4b6586effa2543fb13e8cde37d43`, `c07fdaa7f25fea25e29d955f5bba8d3abefedd370973fcbd7828f64cea389b8d`; runner/helper SHA-256 `35d19f27993d9092f86c17114b6665af544faf0c89e44189c4fd6cdf12f93767` / `1dd4d9fb582ec79788d9528e0a6afc9ff8c0634c821ae1f53f840f60c1c00015`. This is a characterization of existing behavior, not approval of stale-intent persistence or an edit contract; A1.b/c and E2 remain open.

**Fit-edit decision needed:** a control net and ordered fit points alone can
admit multiple parameter branches with different edited loci. Retain trustworthy
parameter provenance or agree on an explicit branch/conversion interaction and
its geometry fidelity contract before claiming native fit edits. A silent
first-edit refit is not sufficient. The exact branch witness is in
`/private/tmp/offset-3193-fit-branch-ambiguity/README.md`.

#### Current fit-source code map on the rebased candidate

Keep these three paths separate in tests and work cards; similarly named
fit-point fields do not imply the same authority or edit contract.

| Representation | Current import/solver path | Current edit/write path | Implementation implication |
| --- | --- | --- | --- |
| Mixed control net plus fit points (`RS_Spline`) | `RS_FilterDXFRW::addSpline` constructs from the serialized control list when present, then `preserveFitMetadata` retains and binds the fit list/tolerance to the complete active state. The control net, knots and weights define the displayed curve. | `LC_PropertiesEditingWidgetSpline` edits control points; there is no fit-point editor for this mixed `RS_Spline` representation. Supported geometry mutators invalidate fit intent; direct `getData()` mutation is caught by the binding check at output. `writeSpline` retains eligible fit samples only after reconstructing the source definition and checking the regenerated geometry fields. | Decide whether a separate fit-edit surface is offered, and how its unavailable/stale state is displayed. Never infer the edited locus from a matching point alone: the exact branch witness has identical source fields but different edited loci. |
| Fit-only file `RS_Spline` | With no serialized controls, `addSpline` uses `trySetFitPoints` or `setFitPointsWithTangents` to generate the active control net. At code SHA `a30152f98a3870f3ca6e04d535ea62fb177cd324`, the shared policy accepts at most 512 fit points, 512 system rows, 262,144 matrix cells, 8 MiB modeled dense-solver workspace, and `2 × 512³` work units. The checked dimensions and work estimate run before matrix allocation. At code/test SHA `fca96c7359f9e08336fd680f4f94f6216249dcc1`, ordinary interpolation now subtracts the first fit point, solves in that local frame and restores the origin to solved controls; tangent interpolation already uses local coordinates. At `43fb561d729ba169732bd1b8c63461e11c75e0b3`, only exact zero parameter range selects the constant curve; the positive second-difference term is scale-independent. | The legacy void setter delegates to the status-returning API and leaves the entity unchanged on refusal. Fit-only DXF/DWG import rejects fewer than two or over-limit points, a missing point record, and failed interpolation before adding an entity. Control-net imports keep their serialized geometry and drop only oversized fit metadata. Cubic write-time fit verification uses the same budget; refusal selects control-net serialization. | A3.a's cap and atomic-refusal contract is complete on exact code/test SHA `13d1cb79656e6739573f4aba7d35351891359167`; Release, CTest and scoped ASan/UBSan qualify the API and DXF/DWG file paths. The 8 MiB number models coefficient/augmented/elimination-copy matrices, solver vectors and row metadata; the independent 512-point input cap bounds point-driven allocations. A3.b now has exact-SHA high-origin, degree-clamp, duplicate-degeneracy, fractional-parameter and scale-aware evidence on `fca96c7359f9e08336fd680f4f94f6216249dcc1` and `43fb561d729ba169732bd1b8c63461e11c75e0b3`; ambiguous/stale source outcomes remain open. Stale and integrated verifier qualification remain in A3.c. |
| `LC_SplinePoints` quadratic/fit-point entity | Separate native entity used by spline-point actions and some import/hatch paths; `updateControlPointsUI` runs its quadratic fit-control solver over `splinePoints`. | `LC_PropertiesEditingWidgetSplinePoints` switches between its fit-point and control-point lists and calls `update()` after edits. This is not the mixed `RS_Spline` source-authority path above. | Keep its edit/round-trip rows separate. Do not count its existing point editor as mixed-source fit-edit support or reuse its quadratic solver as the cubic mixed-source branch rule. |

**A3.a implementation-ready sequence:**

1. **5.3.1 — choose the budget from a bounded benchmark.** A temporary Release
   harness on macOS arm64 / AppleClang 21 measured 32 points at 389 µs, 64 at
   415 µs, 128 at 1,092 µs, 256 at 5,385 µs and 512 at 35,680 µs. `getrusage`
   recorded peak-RSS increases of 311,296 bytes for the 32-point run and
   7,012,352 bytes for 512 points. Measurements are host-specific; the harness
   was removed after measuring and no binary/log hash was retained. The cap
   allows the largest measured case while keeping its observed auxiliary
   memory below the modeled ceiling.
2. **5.3.2 — enforce one checked budget in `RS_Spline`.** Code SHA
   `a30152f98a3870f3ca6e04d535ea62fb177cd324` defines a shared 512-point and
   512-row limit, 262,144 matrix cells, 8 MiB modeled solver workspace, and
   268,435,456 work units (`2 × 512³`, accounting for X and Y solves).
   `RS_SplineFitBudget::allows` checks the point and system limits before
   multiplication, checks matrix-cell and cubic-work limits, and checks the
   estimated bytes for the coefficient matrix, augmented matrix, elimination
   copy, four RHS/solution vectors and three row-vector metadata arrays before
   dense allocations. The model excludes input-owned point storage and
   general spline/display allocations; the independent 512-point limit bounds
   those point-driven allocations. Both ordinary and tangent-constrained fit
   solvers consult the same budget before matrix creation. `trySetFitPoints`
   returns success/failure while the legacy `setFitPoints` signature remains
   source-compatible and transactionally leaves live state untouched on
   refusal.
3. **5.3.3 — apply the budget to file paths.** The same code SHA refuses
   fit-only imports outside the 2–512 point range, missing point records, and
   unsolved interpolation before adding an entity. Existing serialized nets
   remain the displayed geometry if their fit metadata exceeds the bound; the
   metadata is dropped. Cubic write-time reconstruction only runs when the
   shared budget admits its fit list, so refusal writes the valid control net.
4. **5.3.4 — API boundary regressions (complete on
   `1aaa21dbc9d4fcecdc6293e635e2d52b2c09422f`).** The
   `[RS_Spline][fitpoints][budget]` case accepts 512-point ordinary and
   tangent-constrained solves, refuses 513 points, accepts the 512-row bound,
   refuses 513 rows and a `SIZE_MAX` point/system pair, and verifies complete
   spline data, fit binding, bounds and display children remain unchanged after
   refusal. The exact-SHA Release budget selector passed 1,044 assertions;
   `[RS_Spline][fitpoints]` passed 1,308 assertions in 12 cases. The singular
   interpolation transaction remains a separate control. High-origin/tiny
   geometry is still an independent qualification case and is not credited by
   this boundary run.
5. **5.3.5 — file-path and resource qualification (complete on
   `13d1cb79656e6739573f4aba7d35351891359167`).** The focused Release selector
   passed 74 assertions / 2 cases, registered CTest passed 1/1, and the same
   selector passed 74 assertions / 2 cases in scoped ASan/UBSan with leak
   detection disabled. Cases accept a 512-point fit-only DXF import; refuse
   513 points, insufficient or incomplete records and singular interpolation
   without publishing an entity; preserve the serialized control net while
   dropping oversized mixed metadata; and write 513-point fit metadata as the
   retained control net without fit intent through DXF and DWG R2018, with
   unchanged reopened geometry. Commands, binary hashes and log checksums are
   in the current progress section. This completes A3.a's resource/input and
   atomic-refusal contract; A3.b now has exact-SHA `fca96c735` high-origin and `43fb561d` degree-clamp, duplicate-degeneracy, fractional and scale-aware oracles. Ambiguous/stale-source cases remain open.

**Current implementation slice:** code SHA
`a30152f98a3870f3ca6e04d535ea62fb177cd324` adds shared fit interpolation limits,
the status-returning API and guarded import/export paths. Test SHA
`1aaa21dbc9d4fcecdc6293e635e2d52b2c09422f` adds exact-boundary and atomic
refusal coverage for ordinary and tangent-constrained APIs. The exact-SHA
Release `librecad_spline_mirror_tests` target build and both fit-point selectors
passed; log hashes are recorded above. On `13d1cb79656e6739573f4aba7d35351891359167`,
5.3.5 adds file-level import/write, incomplete-input, metadata-only refusal and
output-preservation coverage; exact-SHA Release, registered CTest and scoped
ASan/UBSan selections all pass. A3.a is complete. On `fca96c7359f9e08336fd680f4f94f6216249dcc1`, ordinary fit interpolation now solves locally, restores world coordinates and rejects invalid/overflow inputs atomically. On `43fb561d729ba169732bd1b8c63461e11c75e0b3`, exact duplicate input becomes a valid constant curve and the independent fractional cubic oracle passes at three scales. Ambiguous/stale-source outcomes and A3.c stale-data integration remain gated on their acceptance criteria.

**Packet 7.5.1 exact-SHA verifier receipt:** code/test SHA
`00b8719e73c8dc60a724044b744a803da34d2bf5`, parent
`6d0fadbff1a548bbe8c10a252ad12cdfb5748aa2`. The exact diff hash from the
parent is `a257479a3764b7307eaae71a574fa39a72296acba1a98eaf0fcb1f706fb94c05`.
`RS_Spline::fitTangentsMatchCurve` now checks the shared point budget before
nearest-point evaluation. A straight-line constrained spline accepts exactly
512 on-curve samples; 513 samples refuse before the per-point work and preserve
fit fields, evaluated geometry and display-child count.

Release configuration is `CMAKE_BUILD_TYPE=Release`, `BUILD_TESTS=ON`, with no
sanitizer flags, in `/private/tmp/offset3193-fit-geometry-release`. The target
build command was
`cmake --build /private/tmp/offset3193-fit-geometry-release --target librecad_spline_mirror_tests -j 4`.
Runner SHA-256:
`f897eab039791e24702ab1c30326fda9bee7c3a3983b3b48943ecfa5d40e8246`.
The focused command
`./librecad_spline_mirror_tests "RS_Spline tangent metadata verification respects the fit-point budget" --reporter compact`
passed 8 assertions / 1 case; log SHA-256
`cb91db3320080f1d6e7095d9813abe1380a68db5b35975144f7046faa41bd72b`.
`./librecad_spline_mirror_tests "[RS_Spline][fitpoints][tangents]" --reporter compact`
passed 202 assertions / 10 cases; log SHA-256
`3018c742e602e2728266f63e925510a263f6cc84d5f1dcef2a276e738ed62550`.
`./librecad_spline_mirror_tests "[RS_Spline]" --reporter compact` passed
6,433 assertions / 50 cases; log SHA-256
`5b12f68e41de1de293a552210c92057b2e3118035222b82865c16fec92a5ebab`.

The matching scoped sanitizer build in `/private/tmp/offset-3193-fit-budget-asan`
uses `CMAKE_BUILD_TYPE=Release`, `BUILD_TESTS=ON`, and
`-fsanitize=address,undefined -fno-omit-frame-pointer`. Its runner SHA-256 is
`8bfedbcff3ed024a578e0a7679d74ac4ecb8db52da1df69c52024ab406e49e78`.
With `ASAN_OPTIONS=detect_leaks=0:halt_on_error=1` and
`UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1`, the same focused command
passed 8 assertions / 1 case with no findings; log SHA-256
`40b833627c8b054a9b612bc92818d4b0cf534fd20c49f43ac53282245352bdd3`.
This closes substep 7.5.1 only. Stale binding, span-wise expectations,
cross-path atomic refusal and the complete affected sanitizer matrix remain
open under 7.5.2, 7.6 and A3.c.

**Packet 7.5.2 quadratic tangent-verification work bound — pending:**
`LC_SplinePoints::fitTangentsMatchCurve` in `lc_splinepoints.cpp` searches
every quadratic segment for each interior fit point, and
`buildDirectBranches` in `lc_curveoffset.cpp` calls it before source
adaptation. The implementation uses a `512 * 512` point-segment
check budget and overflow-safe division before that search; endpoint structure
and tangent direction are checked first, so a detectable mismatch remains
`InvalidSource`, while an otherwise eligible over-budget input returns
`LimitExceeded`. Qualify the threshold with representative straight and curved
Release benchmarks and assess the compatibility impact on previously accepted
sources before treating it as an established contract. Test the boundary
and overflow arithmetic without requiring a full worst-case search, an ordinary
constrained source, and direct and worker refusal with no published geometry
or applicable source, cache and undo changes. Run the focused Release and
scoped sanitizer checks on the same SHA. The verifier also has `scale` and
`shear` callers: leave their behavior unchanged until their fit-metadata
contract is settled. This bound covers this verification only, not source
construction, other curve work or the complete A3.c gate; it earns no milestone
credit on its own.

**Reproducible handoff:** before a slice is considered implemented, promote its
minimal fixtures or deterministic generators, expected raw fields and hashes to
tracked test data or a durable reviewed artifact. The cache witness is now
tracked under `librecad/src/lib/filters/tests/testdata/offsetcurve_cache_repro/`;
do not repeat its fixture-preparation task. The remaining `/private/tmp` paths
below are investigation receipts, not durable substitutes. Record the source
head, build configuration, helper and reader versions, exact commands and results.
For a configured Catch2 test build, begin with the named focused case in its
actual target (for example:
`librecad_offset_worker_kernel_tests "offset worker op8 admits only canonical caches with bounded control-point drift"`),
then run the relevant adjacent suite and required platform/format matrix. Confirm the binary and worker configuration and report
zero-test selections as failures, not passes.

## 1. Cache admission — 100.0% (9/9 milestones, 3/3 gates)

C1–C3 are complete for their recorded candidates. The decision, boundaries, platform fixtures and exact-SHA receipts are in the [completed-work archive](offset_curve_2961_completed_gates.md#completed-cache-admission-c1c3). Preserve the selected bounded-drift rule and requalify any evidence invalidated by later changes. Final-candidate checks remain in §5.

## 2. Fit-source preservation and editing — 16.7% (4/24 milestones, 0/8 gates)

The tracked mixed-quadratic witness
`librecad/src/lib/filters/tests/testdata/offsetcurve_fit_repro/mixed-quadratic-control-fit.dxf`
(SHA-256 `5d4a6ded4e2fb478f107f1fd3883b0c299159d075637a1ceb0fbcab3447ab869`;
`.gitattributes` now marks it `-text` so Windows checkout preserves the pinned
386-byte fixture) contains four raw controls, seven knots and five on-curve fit points. Its
focused independent de Boor characterization and unchanged DXF round trip pass
on code SHA `80d101c30763112fb7462d0f96d38addef0e2a63`. Import now uses the four
serialized controls and seven knots as the active curve while retaining five
fit points and their `1e-10` tolerance; reopen preserves those fields, the
layer and pen. A 1,001-parameter comparison agrees with the independent
homogeneous de Boor evaluator within `1e-10`. This is finite sample evidence,
not a continuous bound. The old pre-fix nearest-polyline discrepancy and
zero-control export remain in the fixture README as historical evidence. The
separate fit-only reader disagreement and measurements remain in the
historical investigation record at
`/private/tmp/offset-3193-visual-comparison/spline_analysis.json`.

### 2.1 Establish authority and preserve unchanged files — 44.4% (4/9 milestones, 0/3 gates)

**Entry:** A2.a and A2.b are complete. A1.a now records raw control-net
authority for mixed inputs, with fit points retained as intent and no inferred
fit parameterization. A3.a's bounded input, resource and atomic-refusal
contract is complete. Finish A1.b/c before enabling fit edits; then qualify
independent geometry in A3.b and stale-data/refusal integration in A3.c.
**Targets:**
`RS_FilterDXFRW::addSpline`, `writeSpline` / `writeSplinePoints` in
`librecad/src/lib/filters/rs_filterdxfrw.cpp`, the focused
`librecad_fit_source_characterization_tests` target, and production file cases
in `librecad_tests` / `dxf_closed_spline_tests.cpp`. The focused target now
verifies unchanged mixed-DXF import → export → production-reader reopen,
including raw controls, knots, effective unit weights, fit points, tolerance,
layer, pen and independently evaluated locus. Keep the existing fit-only and
tangent-constrained cases as separate controls. Any sampled comparison must
state both sampling domains and must not be described as a continuous bound.

- **A1.a implementation decision (code SHA `80d101c30763112fb7462d0f96d38addef0e2a63`):** if both raw controls and fit points are
  present, controls, knots and effective weights define the displayed curve
  and its parameterization. Fit points and fit tolerance remain source intent;
  do not infer fit-point edit parameters from samples. Fit-only inputs continue
  through fit interpolation, and control-only quadratic inputs keep their
  existing path. The production writer retains a bounded finite degree-2 fit
  list alongside the net on unchanged DXF export. Existing geometry-edit APIs
  clear fit definition data. Since `da0fde9d007bbe2724ca8b624d30b1ec208e218a`,
  constructors and DXF import bind fit intent to the full source state; direct
  field mutation makes the binding stale and fit metadata is omitted from DXF
  output. A1.b still needs explicit ambiguity, stale-data presentation and
  unavailable-edit behavior; A1.c still needs closed/periodic and
  field-binding versus geometric-validity decisions.
- **A2.a/A2.b complete:** the hash-pinned fixture, independent evaluator and
  current-code checks live under `librecad/src/lib/filters/tests/`. On the
  exact implementation SHA above, `librecad_fit_source_characterization_tests`
  passed 1 case / 2,071 assertions; its bounded CTest passed 1/1. The
  production reader reopened an unchanged DXF with the original four
  controls, seven knots, five fit points, `1e-10` fit tolerance, layer `0`,
  equivalent pen and the same effective unit weights. The active curve agreed
  with independent de Boor evaluation at 1,001 common parameter values within
  `1e-10`. Exact serialized weight-list presence is normalized because the
  internal model materializes omitted non-rational weights as unit values.
  The adjacent existing `librecad_tests '[dxf][fit-points]'` selection passed
  14 cases / 52,054 assertions on this SHA. These are local Release checks;
  supported DWG, closed/periodic and genuine fit-edit outcomes remain open.
- **A2.c stale-source slice, exact SHA
  `da0fde9d007bbe2724ca8b624d30b1ec208e218a`:** Release builds of
  `librecad_fit_source_characterization_tests` and `librecad_tests` passed.
  The focused
  `[dxf][filter][spline][fit-points][mixed-control-fit][characterization]`
  selection passed 2 cases / 2,349 assertions; bounded CTest passed 1/1 in
  0.13 s. The adjacent
  `librecad_tests '[RS_Spline],[dxf][fit-points],[dxf][filter][spline][xdata][roundtrip]'`
  selection passed 61 cases / 57,624 assertions, including the raw-net marker
  control. The test mutates every serialized source field used by the binding
  fingerprint, checks supported control-edit invalidation and current-transform
  binding, then directly edits the mixed quadratic net and verifies stale fit
  samples are omitted. The edited controls reopen as `RS_Spline` with layer and
  pen attributes intact and agree with independent de Boor evaluation at 101
  parameter values. This covers stale-source persistence only; it does not
  close A2.c or E2.a because genuine fit edits, closed/periodic, tangent,
  supported DWG and broader mutation paths remain open.
- **A2.c transform/clone follow-up, exact SHA
  `bf942592be1d327e58360cee2e3b0152c86db4df`:** Release builds of both the
  focused characterization target and `librecad_tests` passed. The focused
  selection passed 2 cases / 2,364 assertions; bounded CTest passed 1/1 in
  0.12 s; the adjacent spline/fit/XData selection passed 61 cases / 57,639
  assertions. The added checks show current bindings remain current after both
  rotate overloads, nonuniform scale, shear, mirror and direction reversal;
  they also show a clone retains stale state and a subsequent move does not
  rebind it. This extends source-binding evidence, not A2.c or E2.a acceptance.
- Next, extend the same matrix only after A1.b/c and A3.a are recorded:
  fit-only, control-only, rational, tangent-constrained, closed and periodic
  source rows; then genuine edit, stale/modified payload and supported DWG
  round trips under the explicit edit contract. Keep active curve, retained
  intent, refusal behavior, attributes and reopen outcome separate for each
  source mode. Do not report the prior sampled discrepancy as a continuous
  bound or treat test-sample agreement as a proof over the entire curve.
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

## 3. Other spline correctness — 100.0% (9/9 milestones, 3/3 gates)

S1–S3 are complete for their recorded candidates. Their contracts, test matrices and receipts are in the [completed-work archive](offset_curve_2961_completed_gates.md#completed-spline-gates-s1s3). Preserve those behaviors and rerun affected checks when their inputs change. The newly identified close-knot, spline-pair and cut work remains active in the current handoff; final-candidate checks remain in §5.

## 4. Acceptance and disposition — 8.3% (1/12 milestones, 0/4 gates)

| Gate | Owner / environment | Prerequisite | Record for exit |
| --- | --- | --- | --- |
| Trim disposition | Maintainer; recorded diagnostic environments | Original observations and receipts available | Attribution or accepted disposition for each observation, plus affected reruns for any fix. |
| D0 and interactive | Maintainer for policy; operator on final packaged candidate | D0 decision and isolated or approved profile | OS, actual DPR, app/worker and input hashes, action results, screenshots, undo/redo and save/reopen. |
| Independent CAD | CAD operator on fresh final-candidate files | Hash-identified all-family corpus | Reader/version, Audit outcome, geometry and attributes, Save As/reopen, warnings and LibreCAD readback. |
| macOS release | Release owner and macOS 14.4 operator | Final packaged candidate | Install and worker-backed edit, OS/architecture and package/helper hashes. |

- **Trim:** U1.a's durable inventory is
  [docs/offset_curve_trim_observation_inventory.md](offset_curve_trim_observation_inventory.md),
  with copied, hash-checked receipts under
  `docs/testdata/offset_curve_trim_triage_20261129/`. Maintainers still
  disposition each original intermittent miss using that inventory and the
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
  snap grips, Escape, stale peers, Properties family changes, Update from Source
  with family change and locked-source refusal, Restore Original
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
  package and installed helper hashes, and helper launch path. Record the
  built package architectures and the runtime result for the final candidate.

## 5. Final candidate and review — 33.3% (3/9 milestones, 1/3 gates)

### Latest rebase receipt — qualification pending

Master advanced again to `944eac07c0f0036cf716584d2242f8ca58018cce` with
Quick Selection line-type support (#3335). The candidate was replayed onto that
revision as `48cd5b309db6114161695824cea19b6249418c9e`; its synthetic merge
`3892d72210893809fc20db95bdae3a547dcc1ec7` retains the original first parent
and the new master as second parent. All 129 replayed author headers and commit
messages match, and all 129 range-diff pairs are unchanged. The complete
seven-file upstream delta is present, including both Quick Selection test
source-list entries. Range-diff log
`/private/tmp/offset3193-second-rebase-rangediff.log`, SHA-256
`04effdf27eb145ec0774b32282c8ebf3143707e873c19fc7b3a87a53d6034e4c`.
The preceding exact-SHA receipts below remain historical; this replay and its
upstream integration require their own candidate checks and platform CI.
Progress remains 26/63 (41.3%) and 7/21 gates (33.3%).

The incremental macOS Release build on published candidate
`5cce5bca76da3701097c7cc98eb73b4846173d9b` passed the upstream Quick
Selection line-type selection `[gui][linetype][dialog]` with 213 assertions
across 6 cases. Build log `/private/tmp/offset3193-944-quickselection-build.log`
SHA-256 `f0f79fc0b615414fec1e868adf6ef0d687486839386e4dca5e5f3b6a1edbde07`;
test log `/private/tmp/offset3193-944-quickselection-test.log` SHA-256
`a0dc179776f9916e7e6b7244165eb2f10de5429f8f046af225973e2910a583db`.
This is a focused integration result, not final platform qualification.

**Previous rebase:**

The local PR candidate was rebased from old tip
`b853280e765e81d45466886b9f1e4912b52782a9` onto fetched `origin/master`
`47ab82f7d15573d74052ac9869cffdfb720c4303`. The rewritten tip before this
plan update is `b1a12c0e151cce1e711b5f6e998b4dbf445ea16e`; its code-bearing
parent is `6d8a20b1ff95bb5b44f78231596b9bfeb8f6c8e5`. The old-to-new mapping
for the latest implementation is `98d6388276b9211ea5b61dce6fdb490da06035a7`
→ `6d8a20b1ff95bb5b44f78231596b9bfeb8f6c8e5`; the old plan tip maps to
`b1a12c0e151cce1e711b5f6e998b4dbf445ea16e`. `origin/master` is an ancestor
of the candidate and `git diff --check origin/master...HEAD` passed.

The range-diff pairs 127 commits: 122 patch pairs match and 5 differ after
rebase. Review the differing workflow and implementation patches in the log;
do not infer that every rewritten patch is identical. The independent body audit
compared all 127 mapped commit authors and messages exactly, with zero
mismatches; 115 bodies carry a progress line and the 12 earlier bodies predate
that rule. Range-diff log `/private/tmp/offset3193-rebase-rangediff.log`
SHA-256 `d851b9efe3bfdb8d689e6e53c767295678f500218592dd2c1ca87a53d6034e4c`;
body-audit log `/private/tmp/offset3193-rebase-body-audit.txt` SHA-256
`d12ccb519adb44f3f258e201228538ab41514a3c38e9bfa6110bc883cd67d31f`.
The audit preserves progress at **26/63 (41.3%)** and **7/21 gates (33.3%)**.
Rebased-code focused Release and scoped sanitizer runs are recorded below;
the pushed PR head and its platform CI outcomes remain pending; do not reuse original-SHA
receipts as exact evidence for the rewritten commits.

**Rebase integration — property-sheet qualification:** upstream's
linetype property now carries `LC_PenLineTypeValue` rather than only the
linetype enum. The offset-curve provider must supply the document's linetype
list, read and apply the complete pen linetype value, and preserve the raw
name spelling and inherited `ByLayer`/`ByBlock` values. In a multi-selection,
folded-equivalent names may appear equal in the row while the stored raw names
differ: an explicit choice must reach every differing target, even when it
matches the first target. A canonical named value and the corresponding
enum-only value also need distinct no-op behavior. The provider adaptation
and focused property tests are qualified on the committed rebased SHA below.

Scoped sanitizer execution also exposed that `LC_PropertySingle` could read
its storage-ownership flag before initialization. The committed integration
initializes that flag and adds owned/borrowed storage lifetime coverage.

The focused Release and scoped ASan/UBSan checks below include actual combo
activation and programmatic edits,
mixed raw spellings and enum-only values, inherited values, no-op and explicit
change behavior, peer selection, storage replacement/destruction, and undo/
redo. Check raw names, resolved appearance and unchanged geometry as well as
property presentation. Run the affected integration and platform CI lanes on
the final pushed SHA, record the exact commands, counts and outcomes, and keep
the full interactive/reopen matrix open until its own evidence exists. These
changes alone close no milestone, packet or subplan.

**Rebased integration exact-commit receipt:** code/test SHA
`a72c71c5e55388cfe0d944d9683b975378096de7`, parent
`b1a12c0e151cce1e711b5f6e998b4dbf445ea16e`. Release and scoped ASan/UBSan
each passed property linetype 248 assertions / 3 cases, property storage
lifetime 20 / 1, current-net spline 67 / 6 and INSERT copy staging 844 / 17.
Release registered CTest passed 6/6. Exact log SHA-256 pairs (Release, sanitizer):
property `39629ed860c59b7425d330087ef665b91166025107d83a1e273b5f8ccaa14dbc`,
`4e0d82646bd11556ea08bf8ca55c9190fcf6f04534d7e82d067f6d90290c8cd7`;
storage `2f48930f145a7b701fd019ffdb927dbd75e26772577d3eeb2f4f2668bbdf475f`,
`1a55b4235a64da115588cf330bb41b56e9b8b158ad3f0eb7821a61ff9d3a300f`;
spline `cfd43c6ca73a509120a185d26eddad21c958fd97e9ada7504e248056224e09f6`,
`9e84e45247902292116455feb81c4dc0b5623f03ab273a3c91781b137f70353e`;
INSERT staging `ce8633392e3fd2cb2b5d6a58cd8a5de8eb6c0d00f235422c1b8bfa4cdd35eb19`,
`ab82427ef17693cef98dfba2f4e78047815d6b5758b7006940f50c5e7a99ed02`.
CTest log `a61f3576246337df448a627b38eb85e59ac61c54d2615fad99017ebecfd6876d`.
Sanitizer leak detection was disabled and halt-on-error enabled.

Code-equivalent pre-commit Release and scoped sanitizer each passed upstream
layer UI 309 / 16, linetype UI 866 / 70, native offset 5,139 / 33 and worker
fit-budget 18 / 1. Release full offset property-sheet selection passed 9,660 /
46. The pre-fix sanitizer exposed an invalid ownership-flag read at
`lc_property_single.h:174`; initialization and both storage modes are covered
by the exact-commit tests. The five rebase range-diff differences were
independently checked: each retains the upstream layer UI target and preserves
the replayed PR targets; audit log SHA-256
`72a66ab9ea859bdaabc123306a4763929419ccaae2dc30d21e50db8f082d90fb`.
The pushed PR's platform CI and remaining final-candidate gates are still open.
No aggregate milestone or subplan closes.

### Earlier rebase receipt

The earlier rebase method, mapping and receipts are retained in the [completed-work archive](offset_curve_2961_completed_gates.md#earlier-rebase-receipt). The latest mapping is in `docs/offset_curve_2961_rebase_map.txt`.

### Final-candidate validation matrix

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
