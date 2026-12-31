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

Updated 2026-12-31 · [Issue #2961][issue] · [PR #3193][pr] merged into `master` as [`947d61617`][merged] · current `master` [`d4c18a90a`][current]

An ellipse offset should be editable by changing its distance or source without
selecting a dense array of spline control points. Verify this from the Offset
action through one undo/redo and a DXF **and** DWG save/reopen. Check the
ordinary geometry separately whenever native editing is unavailable.

[DXF and DWG](#dxf-and-dwg-support) · [Next work](#execution-order) · [Open milestones](#milestone-checklist-and-commit-boundaries) ·
[Preview and import](#preview-publication-and-import-follow-up) ·
[File sizes and duplication](#file-sizes-and-duplication) ·
[Reproduction](#focused-verification) · [Prior evidence](#54-historical-candidate-evidence)

## Candidate status

**26/63 milestones (41.3%) and 7/21 gates (33.3%) have recorded evidence.**
37 milestones in 14 gates remain open. The editable Offset action and native
worker landed in [#3193][pr]. [#2961][issue] remains open. For the ellipse
walkthrough, resolve the D0 grip and snap policy and record the [packaged
interaction][interactive] under U2.

Use [`d4c18a90a`][current] as the baseline for follow-up work. That squash
is the last of the Offset follow-ups merged after #3193. The [merge
record][receipt] still separates #3193's PR results from its squash.
The [follow-up record][followups] lists the later product, packaging and
test changes. Those merges do not close a remaining gate by themselves.
No Offset implementation PR is open. [#3428][plan-pr] is the plan update.
Final build qualification, independent CAD checks and human review of the
release candidate still need their own evidence.

Keep the [machine-readable inventory][inventory] separate from this plan.
The local runner reads the fixture by default. For qualification, pin the
fixture and its digest with `LC_OFFSET_ROADMAP_SNAPSHOT` and the run manifest.

## Feature coverage on master

### Source families and expected outputs

The standard Offset action can make an eligible top-level ellipse or
elliptic arc editable. A parallel curve to an ellipse generally needs a
spline to draw it. With **Editable offset curve** enabled, the user edits
the offset distance or embedded source instead of the spline controls.
The option defaults on in the action and remembers the last choice.

Keep two creation paths separate. Direct Curve offsets of an eligible
ellipse or elliptic arc can stay editable. [#3433](https://github.com/LibreCAD/LibreCAD/pull/3433)
keeps trimmed spline, parabola and hyperbola offsets editable when the
typed source can be adopted. Other ordinary sources still produce ordinary
geometry unless a later adoption path applies. **Update from Source** can
replace an existing offset's source with any of the nine kinds in
`LC_OffsetSourceGeometry::SupportedKinds`. Area mode, fill rules and
closed-curve Area offsets landed in [#3439](https://github.com/LibreCAD/LibreCAD/pull/3439),
[#3446](https://github.com/LibreCAD/LibreCAD/pull/3446) and
[#3448](https://github.com/LibreCAD/LibreCAD/pull/3448). The embedded
source is a copy. Editing or deleting the picked entity later does not
change the offset. Geometry, work limits and validation determine whether
a result stays editable, becomes ordinary geometry or is refused.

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
| Polyline | Open or closed chains of line and arc segments, including mixed bulges and region routing. [#3447](https://github.com/LibreCAD/LibreCAD/pull/3447) and [#3503](https://github.com/LibreCAD/LibreCAD/pull/3503) keep checked Miter and Round joins, including short straight supports after corner trimming. [#3489](https://github.com/LibreCAD/LibreCAD/pull/3489) and [#3495](https://github.com/LibreCAD/LibreCAD/pull/3495) reject projected or nonplanar sources before replacement. | Chain order, join type, reversal, seam placement, concave and crossing regions, offset component counts and plain/empty outcomes. |

Start with `offset worker source codecs preserve all typed source families`
in `librecad_offset_worker_request_tests` and `Worker client joins typed source
generation for every modeled source family` in `librecad_offset_worker_client_tests`.
Use the relevant geometry cases in [the worker suites](../librecad/src/lib/offset_worker/tests/)
for branch and cache decisions. Compare endpoints, sidedness, orientation,
components and shape using an analytic evaluator for primitives and conics, an
independent spline evaluator and one-sided limits for knots, and boundary
membership for polyline regions. Include ordinary, reversed, high-origin and
scaled witnesses where the operation or changed code makes them meaningful.

### Product workflows and qualification gaps

| Workflow | Implemented behavior and code/test entry | Remaining evidence or decision |
| --- | --- | --- |
| Create and repeat | `librecad_offset_creation_action_tests '[gui][offsetcurve][enable]'` covers both controls, saved settings, native and plain output. Repeat can reuse an eligible ellipse definition. A generalized source uses the displayed spline for repeat. [#3488](https://github.com/LibreCAD/LibreCAD/pull/3488) refreshes a stationary preview and prompt after distance, copy and mode changes. [#3505](https://github.com/LibreCAD/LibreCAD/pull/3505) keeps a full-ellipse preview while equivalent same-side picks move. | Check fixed and mouse distance, side, copies, keep/remove original, layer, mixed batches and zero distance after repeat. Check preview against commit and one undo/redo. Distinguish a valid generalized source from a stale definition in the fallback message. Recheck [#3502](https://github.com/LibreCAD/LibreCAD/issues/3502) on a packaged build: the click-does-nothing report is still unconfirmed. |
| Distance, grips and snaps | [Ellipse grips](../librecad/src/lib/engine/document/entities/lc_offsetcurvesnaps.cpp) support distance edits and Through. Generalized sources use spline reference points. The Properties dialog supports their signed distance. [#3504](https://github.com/LibreCAD/LibreCAD/pull/3504) keeps spline and spline-points definitions through exact Mirror and uniform scale. | Resolve D0. Compare drag, no-op, refusal, transform, undo and reopen. Check whether a control-point edit invalidates the stored definition. Other typed families and grip edits still fall back to ordinary geometry. |
| Properties and source choice | `librecad_offset_properties_dialog_tests`, `librecad_offset_properties_sheet_tests` and `librecad_offset_update_source_tests '[i-update][action]'` exercise source selection and edits. The sheet restricts geometry edits to ellipse definitions. | Compare dialog, sheet, Quick Info and selection filters for valid, stale and undefined sources. Repick an unchanged line and check identity, selection and history. Reverse it as a control. Check single and batch rollback. |
| Restore Original | [Restore](../librecad/src/actions/drawing/modify/lc_action_offsetcurve_restoreoriginal.cpp) constructs an ordinary ellipse. `librecad_tests '[i-restore][action]'` covers attributes, duplicate suppression and undo. | Verify type, attributes, duplicate handling, undo/redo and the [source change regression](#reproduced-correctness-gaps). |
| Trim and Trim Two | `librecad_offset_trim_tests` covers actions. `librecad_offset_source_persistence_tests` covers source and fragment persistence. [#3493](https://github.com/LibreCAD/LibreCAD/pull/3493) applies the opt-in preview timeout to each worker request. | Verify that trimmed fragments stay ordinary through a second save and conversion. Undo before saving must restore the editable curve. Keep the original Trim observations open until individually resolved. |
| Render and derived operations | `lc_offsetcurve_cached_dispatch_tests.cpp` covers painter, pattern and hatch use of displayed geometry. | Compare viewport and export after changes to close knots, hatch topology or tiny closed polylines. |

### Reproduced correctness gaps

Local probes on [the merge][merged] exposed two cases outside the tracked
tests. Recheck both on [`d4c18a90a`][current] before changing code. Keep
each regression with its fix. Later merges did not add those regressions.

1. Use **Update from Source** to replace an ellipse with a line. Before
   saving, **Restore Original** can insert the previous ellipse. Try it both
   before and after reopen. Refuse unsupported restoration explicitly.
   Keep the entity count and undo history unchanged. Before saving, Undo
   must still reverse the source change. Keep successful ellipse restoration
   as a control.
2. **Through** accepts a control point outside a disconnected cubic in the
   worker's raw `CheckThrough` request. Use two unit-weight cubics with
   knots 0, 1 and 2 each repeated four times. Put the first on the x-axis
   from 0 to 3 and use (10,5), (11,5), (12,8), (13,5) for the second.
   Its maximum y is 6⅓. Reject (12,8) at tolerance 0.01 and accept both
   ends of each span. Check the [endpoint shortcuts](../librecad/src/lib/engine/document/entities/lc_offsetcurve.cpp)
   against the knot spans. A disconnected join has two independent ends.

### DXF and DWG support

An editable Offset is saved as a standard `SPLINE` plus a LibreCAD definition.
[The writer](../librecad/src/lib/filters/lc_filterdxfrwentitywriters.cpp)
stores the curve that other readers can display. The [definition](../librecad/src/lib/filters/lc_offsetcurvexdata.h)
uses the `LibreCad` application ID and `LC_OFFSET_CURVE` marker in DXF
extended data (XDATA) or DWG extended entity data (EED). It carries the
source geometry, distance, side and orientation. Schema 1 describes the
ellipse basis, schema 2 stores a typed source and schema 3 preserves
constrained tangents.

| File path | Expected behavior and scope |
| --- | --- |
| ASCII DXF R14, R2000, R2004, R2007, R2010, R2013, R2018 | Save and reopen eligible editable offsets. The [format tests](../librecad/src/lib/filters/tests/lc_offsetcurve_matrix_tests.cpp) exercise degree-one and cubic splines, edits and a second save. Binary DXF R14 and R2018 have import fixtures. The application writes ASCII DXF. |
| DWG R2000, R2004, R2007, R2010, R2013, R2018 | DWG-enabled builds read and write these versions. The same tests cover edited saves and conversion between DXF and DWG. DWG R13 and R14 are input fixtures only. |
| DXF R12 | Export a plain polyline within tolerance and vertex limits. Reopen as geometry only. An unrepresentable approximation must fail the save. |

[On import](../librecad/src/lib/filters/lc_filterdxfrwoffsetcurves.cpp),
LibreCAD checks the definition and saved spline together. Missing, ambiguous
or inconsistent data can leave a readable spline as ordinary geometry.
Trim fragments are ordinary geometry by design. If a definition cannot
be encoded safely, export can fail. Check that the destination survives.

**Third-party conversion.** A reader can display the spline without
understanding LibreCAD's definition. Saving with that reader can strip the
definition or change the spline enough to prevent native editing. In a
[local ODA conversion check](offset_curve_2961_completed_gates.md#offset-feature-review),
a full ellipse, an elliptic arc and 12 short arcs all allowed a distance
edit after conversion. In six separate drawings with nine schema 2 sources
each, all nine definitions survived but only four per drawing reopened as
native offsets. Changes in spline flags and control coordinates explained
the fallbacks in these files.

For #2961, save separate R2018 DXF and DWG copies, close and reopen each,
change Distance in Properties, undo and redo. Save again and verify the
edited distance after reopening. Repeat after a third-party Save As.
Record the entity type and successful edit separately from shape, direction,
layer and pen. Keep an editable master copy before converting to R12 or
passing through another CAD application.

## Execution order

Start from the latest `master`. Minimize the failing input and land a fix
with its regression only if the control fails there. If it already passes, identify
the covering test and missing boundary before adding code. Record decisions
in parallel with characterization. Keep a cleanup separate from a behavior
change and run the same selectors before and after it.

| Order | First reviewable change or decision | Exit before moving on |
| --- | --- | --- |
| 1. Offset correctness | Reproduce [Restore and Through](#reproduced-correctness-gaps) separately on current `master`. | Test the failure and positive controls, including history for Restore and the work limits for Through. |
| 2. Spline correctness | Pair a close but representable knot span with an unrepresentable interior. Trace import, clamping and evaluation on both. | Preserve one-sided geometry and derivatives or refuse without changing the drawing. Follow the [consumer checks](#spline-and-topology-regressions) before broadening admission. |
| 3. Preview and import | Inject a failure after one valid result in a mixed batch. Exercise both the direct and worker paths. Keep the [#3488](https://github.com/LibreCAD/LibreCAD/pull/3488) and [#3505](https://github.com/LibreCAD/LibreCAD/pull/3505) preview regressions. | Check all roots, guides and owners together, then replay mutation, document switching and bounded import. |
| 4. Retained drawing state | Reproduce a transformed stale dimension with visible and hidden glyphs in a destination with conflicting resources. | Verify the staged tree, dependencies and rollback. Qualify hatch boundaries independently. |
| 5. Fit intent | Maintainers decide A1.b/c and E1 semantics. Meanwhile reproduce equal-valued stale/current worker requests and characterize unsupported edits. | Prove verifier refusal and binding through callbacks before exposing edits. Use E3 edit results for 6.2 and 6.6, then qualify the selected representation under P1/P2. |
| 6. Acceptance | Triage each original Trim observation independently. Obtain D0 grip/snap policy before interactive sign-off. | Keep receipts for packaged interaction, independent CAD and installed worker runs under §4. |
| 7. Release candidate | Pin the source, tests, worker, package and workflow inputs. | Run the final matrix, explain skips and obtain human review of the same revision. |

### File sizes and duplication

The planned splits and fixture consolidation landed in [#3193][pr]. The
[merge inventory][receipt] covers the changes from `b8a60e1c3` to `947d61617`.
No new file in that inventory exceeds 2,000 lines.

| Area | Changed files | Over 2,000 lines | New files | New over 2,000 |
| --- | ---: | ---: | ---: | ---: |
| Production and scripts | 336 | 16 | 132 | 0 |
| Tests and fixtures | 193 | 6 | 143 | 0 |

Review size when touching these files. Only `lc_looputils_tests.cpp` and
`lc_docklayout_tests.cpp` crossed the threshold. Keep DXF and JWW dispatch
separate where text handling and offset export differ. Reuse the
[shared persistence snapshots](../librecad/src/lib/filters/tests/lc_offsetcurve_persistence_snapshot.h)
without merging the format-specific expectations. Keep CMake and qmake
registrations in sync.

Before moving a test, compare the runner's case/tag listing and affected
CTest registrations on both builds. Re-run the changed selections with
nonzero counts. Compare generated file semantics for writer changes and
check refusal still leaves the original destination untouched. Skip a split
that just adds forwarding code or duplicates setup.

## Completion by commit

The 21 gates each have three equally weighted milestones. Count `.a` and
`.b` independently. Count `.c` only when its own outcome and all other gate
criteria in §§1–5 hold. Divide by 63 and round to one decimal place.
Use §2.1–§2.3 once in the total. This measures verified closeout outcomes.
Earlier 21-gate snapshots retain their original meaning.

| Plan / sub-plan | Completed / total | Completion | Gate definition |
| --- | ---: | ---: | --- |
| 1. Cache admission | 9/9 | 100.0% | C1, C2.a–C2.c and C3.a–C3.c are complete for the recorded inputs. |
| 2. Fit-source preservation and editing | 4/24 | 16.7% | Sum of §§2.1–2.3. Do not count again in the overall total. |
| 2.1 Authority and unchanged files | 4/9 | 44.4% | Gates A1–A3 in §2.1. |
| 2.2 Edits and provenance | 0/9 | 0.0% | Gates E1–E3 in §2.2. |
| 2.3 Persistence and cross-platform | 0/6 | 0.0% | Gates P1–P2 in §2.3. |
| 3. Other spline correctness | 9/9 | 100.0% | Gates S1–S3 in §3. |
| 4. Acceptance and disposition | 1/12 | 8.3% | Gates U1–U4 in §4. |
| 5. Final candidate and review | 3/9 | 33.3% | Gates F1–F3 in §5. |
| **Overall closeout** | **26/63** | **41.3%** | Sum of §1, §§2.1–2.3 and §§3–5. |

C1–C3, S1–S3 and F1 have receipts. Partial credit comes from A1.a, A2.a,
A2.b, A3.a and U1.a. Reopen any outcome whose qualifying inputs have been
invalidated. Neither a green workflow nor reorganizing tests earns credit by
itself. D and H below have separate counters.

For each follow-up commit, include changed or reopened IDs, the full section, gate,
packet, subplan, D and H vector and evidence in the commit body. Use the
[ledger format](offset_curve_2961_completed_gates.md#recent-published-commit-snapshots).
Record prerequisites, files, tested SHA, configuration, selector, nonzero
case/assertion counts and result. Identify any unchanged inputs for a
documentation change. On the next substantive plan edit, append intervening
SHAs, parents, publication state, vectors and evidence to the ledger. Preserve
historical assessments and any rebase map.

### Milestone checklist and commit boundaries

The [completed checklist](offset_curve_2961_completed_gates.md#completed-gate-checklist)
holds the other 26 milestones. Record decisions with an attributable owner
and the SHA evaluated. For final-candidate evidence, a change of SHA or
qualifying inputs requires renewed verification.

| Gate and parent condition | Remaining binary milestones |
| --- | --- |
| A1 — authority contract (§2.1) | ☐ **A1.b** Specify how ambiguity, stale data and unavailable fit edits are presented while retaining the file curve. <br> ☐ **A1.c** Record the accepted behavior for open, closed and periodic inputs and the distinction between field binding and geometric validity. |
| A2 — unchanged fit files (§2.1) | ☐ **A2.c** Pass genuine-edit and stale-payload behavior plus supported DWG, closed/periodic, attributes and tangent-constrained round trips. |
| A3 — verifier (§2.1) | ☐ **A3.b** Pass degeneracy, overflow, fractional, high-origin, tiny-curve and ambiguous-branch tests against independent expectations. See the paired controls in §2.1. <br> ☐ **A3.c** Qualify the selected verifier or equivalent policy with stale-data, resource-limit and unchanged-state refusal evidence. |
| E1 — fit-edit contract (§2.2) | ☐ **E1.a** Record supported editing operations and branch or explicit conversion behavior. <br> ☐ **E1.b** Record approved geometry and derivative tolerances, topology and conditioning limits. <br> ☐ **E1.c** Record unsatisfiable-edit feedback, atomicity and the selected implementation approach. |
| E2 — provenance and transforms (§2.2) | ☐ **E2.a** Implement or qualify authority binding across all fields, construction and direct mutation, with stale-data tests. <br> ☐ **E2.b** Pass move, rotation, nonuniform scale, shear and high-origin-to-small-frame transform cases with independent geometry checks. <br> ☐ **E2.c** Pass callback mutation, worker localization and undo/redo state checks without retaining stale authority. |
| E3 — edit transactions (§2.2) | ☐ **E3.a** Pass preview, commit, no-op, undo/redo and reopen for advertised edit modes, including add/move/remove where offered. <br> ☐ **E3.b** Pass refused and failed transaction/allocation cases with complete pre-edit state preserved. <br> ☐ **E3.c** Pass applicable resource-bound and fit-authoring cases, preserving the existing 4,096, 16,384 and 65,536 limits. |
| P1 — persistence design (§2.3) | ☐ **P1.a** Record the selected representation, request/carrier versioning and helper-compatibility behavior. <br> ☐ **P1.b** Pass request/result and affected file tests for supported schemas, tuple shapes and geometry-preserving fallback. <br> ☐ **P1.c** Pass helper-version mismatch, unknown/stale data and size-bound tests in the affected worker and format targets. |
| P2 — cross-platform fit data (§2.3) | ☐ **P2.a** Generate fresh fractional and high-origin macOS-authored inputs with hashes and source/version receipts. <br> ☐ **P2.b** Record Linux and Windows read, edit, undo/redo, source capture, generation and save/reopen outcomes. <br> ☐ **P2.c** Record independent locus and attribute comparisons, reader versions, tolerances and any accepted compatibility limitation. |
| U1 — Trim disposition (§4) | ☐ **U1.b** Record an attributable disposition for every observation, with a regression and fix for any reproduced defect. <br> ☐ **U1.c** Run and record affected Release and sanitizer selections and unpinned inventories when a relevant path changes, or document why existing evidence applies. |
| U2 — D0 and interactive (§4) | ☐ **U2.a** Record the maintainer's D0 grip and snap decision. <br> ☐ **U2.b** Complete the final-candidate creation, repeat, source selection, property, grip, Restore and Trim action matrix with outcomes. <br> ☐ **U2.c** Preserve screenshots, app/worker hashes, DPR, undo/redo and native DXF/DWG and R12 reopen receipts for the walkthrough. |
| U3 — independent CAD (§4) | ☐ **U3.a** Prepare fresh candidate files and controls with corpus, input/output and helper hashes. <br> ☐ **U3.b** Record independent viewport and ODA Audit observations with reader versions and warnings. <br> ☐ **U3.c** Record AutoCAD open/AUDIT, geometry/attributes, Save As/reopen and LibreCAD readback results. |
| U4 — macOS package (§4) | ☐ **U4.a** Build the final-candidate package and record its source, OS, architecture and package/helper hashes. <br> ☐ **U4.b** Record the mounted-app runtime check and installed application launch on macOS 14.4. <br> ☐ **U4.c** Record an installed worker-backed edit and native save/reopen on macOS 14.4, including helper launch path and results. |
| F2 — validation (§5) | ☐ **F2.a** Record final-SHA required CI job outcomes, including explicit trigger coverage and skips. <br> ☐ **F2.b** Audit final-SHA version/profile artifacts, assertions and worker relocation outcomes against the required matrix. <br> ☐ **F2.c** Record applicable focused spline, sanitizer, build and packaging evidence for the final candidate, including any accepted limitations. |
| F3 — review (§5) | ☐ **F3.a** Publish the final behavior, scope and remaining dispositions in the PR description. <br> ☐ **F3.b** Obtain an attributable human review of the candidate. <br> ☐ **F3.c** Resolve blocking findings and record their disposition against the reviewed final SHA. |

### Packet and subplan progress

Packets group milestones for execution. Their denominators omit some already
completed prerequisites, so use the section totals above for overall progress.
The last column counts durable steps inside each packet independently.
Recalculate both columns after each commit. Keep pending steps open until
their specified decision, test or external evidence applies.

| Packet | Milestones in packet | Accepted | Steps complete |
| --- | --- | ---: | ---: |
| 1. Cache decision and C2.a outcomes | C1.a–C1.c, C2.a | 4/4 (100.0%) | 4/4 (100.0%) |
| 2. Cache admission tests | C2.b, C2.c | 2/2 (100.0%) | 2/2 (100.0%) |
| 3. Cache implementation and format qualification | C3.a, C3.b | 2/2 (100.0%) | 2/2 (100.0%) |
| 4. Cache cross-platform qualification | C3.c | 1/1 (100.0%) | 3/3 (100.0%) |
| 5. Fit-source decisions and verifier bounds | A1.b, A1.c, A3.a | 1/3 (33.3%) | 5/7 (71.4%) |
| 6. Fit compatibility | A2.c | 0/1 (0.0%) | 1/6 (16.7%) |
| 7. Verifier implementation and qualification | A3.b, A3.c | 0/2 (0.0%) | 4/7 (57.1%) |
| 8. Fit-edit contract | E1.a–E1.c | 0/3 (0.0%) | 0/3 (0.0%) |
| 9. Authority binding | E2.a | 0/1 (0.0%) | 2/3 (66.7%) |
| 10. Transforms, callbacks and worker localization | E2.b, E2.c | 0/2 (0.0%) | 0/4 (0.0%) |
| 11. Supported edit transactions | E3.a | 0/1 (0.0%) | 0/4 (0.0%) |
| 12. Failure, limits and fit authoring | E3.b, E3.c | 0/2 (0.0%) | 0/3 (0.0%) |
| 13. Persistence and helper compatibility | P1.a–P1.c | 0/3 (0.0%) | 0/3 (0.0%) |
| 14. Cross-platform fit files | P2.a–P2.c | 0/3 (0.0%) | 0/4 (0.0%) |
| 15. Trim disposition | U1.b, U1.c | 0/2 (0.0%) | 1/17 (5.9%) |
| 16. Interactive acceptance | U2.a–U2.c | 0/3 (0.0%) | 0/4 (0.0%) |
| 17. Independent CAD acceptance | U3.a–U3.c | 0/3 (0.0%) | 0/4 (0.0%) |
| 18. macOS package acceptance | U4.a–U4.c | 0/3 (0.0%) | 0/3 (0.0%) |
| 19. Exact-head qualification | F2.a–F2.c | 0/3 (0.0%) | 0/3 (0.0%) |
| 20. Review and disposition | F3.a–F3.c | 0/3 (0.0%) | 0/3 (0.0%) |

| Packet | Commit-sized substeps and exit evidence |
| --- | --- |
| 1–4 — cache admission | Complete. Evidence is retained in the [completed-work archive](offset_curve_2961_completed_gates.md#completed-packet-details). |
| 5 — Fit-source decisions and verifier bounds | **5.1** Decide ambiguous/stale intent, unavailable-edit presentation and refusal behavior. **5.2** Decide open/closed/periodic behavior and distinguish field binding from geometric validity. Completed 5.3 evidence is archived. |
| 6 — Fit compatibility | See the detailed packet 6 table below. Its 6.1 receipt is already complete. Active steps are 6.2–6.6. |
| 7 — Verifier implementation and qualification | **7.4** Resolve stale and ambiguous fit intent, then pin branch and refusal outcomes. **7.5.2** Qualify stale binding, bounded-span outcomes and atomic refusal across source fields, display, bounds, undo and destination file. **7.6** Run the affected Release and scoped ASan/UBSan matrix on the same exact source/test SHA. Completed 7.1–7.3 and 7.5.1 evidence is archived. |
| 8 — Fit-edit contract | **8.1** (E1.a) List advertised operations and parameter/branch provenance. Mark unsupported operations unavailable. **8.2** (E1.b) Record geometry/derivative tolerances, topology and conditioning limits with representative input classes. **8.3** (E1.c) Specify unsatisfiable-edit feedback, atomicity and the chosen implementation approach. Keep decisions separate from implementation credit. |
| 9 — Authority binding | **9.3** Reconcile prior binding tests against approved A1/E1 contracts, then close uncovered callback or source-capture paths. Keep E2.a open until its full exit conditions pass. Completed 9.1–9.2 evidence is archived. |
| 10 — Transforms, callbacks and worker localization | **10.1** Qualify move and both rotation paths with independent locus/source checks. **10.2** Qualify nonuniform scale, shear, mirror, reversal and high-origin-to-small-frame transforms. **10.3** Exercise callback mutation and prove staged state is rejected or invalidated atomically. **10.4** Exercise worker localization and undo/redo. Source authority and evaluated geometry must remain consistent after every transition. |
| 11 — Supported edit transactions | **11.1** For each advertised mode, pass preview, commit and no-op checks against the agreed geometry oracle. **11.2** Pass one-step undo/redo and save/reopen with complete source, attributes, display and bounds comparisons. **11.3** Cover each exposed add/move/remove operation. Omit operations the UI does not offer. **11.4** Run the integrated mode matrix and record unsupported modes as unavailable rather than passing. |
| 12 — Failure, limits and fit authoring | **12.1** Inject refused edit, allocation/transaction failure and resource exhaustion. Verify complete pre-edit and destination-file state. **12.2** Exercise open fit authoring through point edits, commit, document undo/redo and reopen. **12.3** Exercise closed fit authoring and all retained 4,096/16,384/65,536 bounds. Document any compatibility change explicitly. |
| 13 — Persistence and helper compatibility | **13.1** (P1.a) Settle representation, request/carrier versions, helper mismatch and legacy tuple/schema behavior. **13.2** (P1.b) Pass request/result round trips and affected file cases for supported schemas and tuple shapes. **13.3** (P1.c) Pass malformed, unknown, stale, mismatched-helper and size-bound cases with geometry-preserving fallback. |
| 14 — Cross-platform fit files | **14.1** (P2.a) Create and hash fresh macOS fractional/high-origin inputs with source app and helper receipts. **14.2** Linux completes read, edit, undo/redo, source capture, generation and save/reopen. **14.3** Windows completes the same workflow on identical input hashes. **14.4** Compare independent loci and attributes across outputs. Record reader/helper versions, tolerances and compatibility limitations. |
| 15 — Trim disposition | **15.2–15.14** Record a disposition for each observation M-01–M-13. Reproduced product defects need a fix and regression. **15.15** Qualify affected Release selections or document applicability. **15.16** Do the same for scoped sanitizer selections. **15.17** Rerun or justify each affected unpinned inventory. The completed inventory is linked below and archived. |
| 16 — Interactive acceptance | **16.1** (U2.a) Record the maintainer D0 grip/snap decision. **16.2** (U2.b) Complete create/repeat, source choice, properties, grips, restore and Trim action rows on the packaged candidate. **16.3** Record OS/DPR, app/worker/input hashes, screenshots and compact-control observations. **16.4** (U2.c) Attach native DXF/DWG and R12 reopen plus undo/redo, cancellation and unchanged-repeat receipts to the final SHA. |
| 17 — Independent CAD acceptance | **17.1** (U3.a) Generate fresh final-candidate outputs and hash the corpus, input, output and helper. **17.2** (U3.b) Record ODA version, viewport and Audit outcome for applicable native and fallback cases. **17.3** (U3.c) Record AutoCAD open/AUDIT, Save As/reopen, attributes and LibreCAD readback. **17.4** Reconcile reader warnings, exits and independent geometry across formats in one candidate-indexed receipt. |
| 18 — macOS package acceptance | **18.1** (U4.a) Build and hash the final DMG, app and helper with source, OS and architecture. **18.2** (U4.b) Mount and run the packaged runtime check, then record installed launch on macOS 14.4. **18.3** (U4.c) Perform an installed worker-backed edit and native save/reopen. Record helper launch path and output results. |
| 19 — Exact-head qualification | **19.1** (F2.a) Enumerate required final-SHA CI jobs, triggers, skips and completed outcomes. **19.2** (F2.b) Audit final-SHA artifacts, profiles, assertions and worker relocation against the matrix. **19.3** (F2.c) Run applicable focused spline, sanitizer, file-version, build and packaging checks on the final candidate and record limitations. |
| 20 — Review and disposition | **20.1** (F3.a) Publish final behavior, scope and remaining dispositions in the PR description. **20.2** (F3.b) Record attributable human review against the candidate SHA. **20.3** (F3.c) Resolve or explicitly disposition every blocking finding and record the reviewed final SHA. |

The [completed packet details](offset_curve_2961_completed_gates.md#completed-packet-details)
and [platform results](offset_curve_2961_completed_gates.md#archived-c3c-cross-platform-payloads)
retain the earlier denominators and inputs. Steps 5.3.1–5.3.5, 6.1,
7.1–7.3, 7.5.1, 9.1–9.2 and 15.1 account for the partial step counts.

## 1. Cache admission — 100.0% (9/9 milestones, 3/3 gates)

C1–C3 are complete for their recorded candidates. The decision, boundaries, platform fixtures and exact-SHA receipts are in the [completed-work archive](offset_curve_2961_completed_gates.md#completed-cache-admission-c1c3). Preserve the selected bounded-drift rule and requalify any evidence invalidated by later changes. Final-candidate checks remain in §5.

Use the [nine-carrier R2018 reproducer](../librecad/src/lib/filters/tests/testdata/offsetcurve_cache_repro/README.md).
Six handles previously failed exact cache matching across platforms.
Regenerate to decide admission. On success, retain the serialized curve,
require exact metadata and enforce the agreed four-ULP/scale-aware XY
comparison. Outside the bound preserve the ordinary spline. Test both sides
of the bound and corrupt one metadata field while leaving geometry unchanged.
This allowance supplies no fit-edit tolerance.

## 2. Fit-source preservation and editing — 16.7% (4/24 milestones, 0/8 gates)

The tracked mixed-quadratic witness
`librecad/src/lib/filters/tests/testdata/offsetcurve_fit_repro/mixed-quadratic-control-fit.dxf`
(SHA-256 `5d4a6ded4e2fb478f107f1fd3883b0c299159d075637a1ceb0fbcab3447ab869`,
386 bytes with `-text` to preserve the hash on Windows) contains four raw controls, seven knots and five on-curve fit points. Its
focused independent de Boor characterization and unchanged DXF round trip pass
in the [original run](offset_curve_2961_completed_gates.md#historical-candidate-snapshots).
The corresponding change is `fc198cd61` in this history. Import uses the four
serialized controls and seven knots as the active curve while retaining five
fit points and their `1e-10` tolerance. Reopen preserves those fields, the
layer and pen. A 1,001-parameter comparison agrees with the independent
homogeneous de Boor evaluator within `1e-10`. Record this as a sampled comparison.

### 2.1 Establish authority and preserve unchanged files — 44.4% (4/9 milestones, 0/3 gates)

**A1. Authority.** For mixed input the raw net, knots and effective weights
define the curve and its parameterization. Retain ordered samples as intent.
Several parameter branches can satisfy the same points yet yield different
edits. Before exposing an edit, record the branch evidence or explicit user
choice, stale/ambiguous presentation, allowed conversion, seam policy and
observable refusal. Distinguish a match to stored fields from proof that
samples describe the active curve. A first edit must never silently refit it.

| Representation | Active geometry and writing | Control to retain |
| --- | --- | --- |
| Mixed `RS_Spline` | Bind retained fit intent to the full serialized net. Properties edits controls. Eligible metadata must pass the binding and write-time geometry checks. | Mutate one field without the setter, then edit through the supported API. Check stale omission and geometry independently. |
| Fit-only `RS_Spline` | `trySetFitPoints` and `setFitPointsWithTangents` solve in local coordinates. Only exact zero range selects a constant curve. Cubic write verification shares the solver budget. | Missing, malformed, singular or over-limit fit-only input must fail before insertion. With a valid raw net, drop oversized intent and keep the controls. |
| `LC_SplinePoints` | The point editor and `updateControlPointsUI` use a separate quadratic representation. | Exercise fit mode, control mode and authoring separately. A working point editor here supplies no mixed-source edit semantics. |

Fit-only interpolation checks 512 points, 512 system rows, 262,144 matrix
cells, 8 MiB modeled solver storage and `2 × 512³` work units before large
allocations. Include tangents that increase the row count. Retain a control
where the point count passes but the required system exceeds a bound.
The legacy setter must leave its receiver unchanged on refusal.

**A2. File behavior.** Start at `RS_FilterDXFRW::addSpline` in
[the curve reader](../librecad/src/lib/filters/lc_filterdxfrwimportcurves.cpp)
and `writeSpline` / `writeSplinePoints` in
[the entity writer](../librecad/src/lib/filters/lc_filterdxfrwentitywriters.cpp).
Record raw fields, evaluated locus, visible attributes, availability of
edits, file outcome and production-reader reopen separately for each mode.
Keep fit-only, control-only, mixed, rational and tangent controls independent.

* Direct mutation of a bound field makes `hasCurrentFitDefinition()` false.
  The stale DXF case (`51f2a9c3f`) omits fit metadata and reopens the edited
  net. `496ab1b20` covers current transforms and stale clone/move behavior.
* [The real worker regression](../librecad/src/lib/offset_worker/tests/lc_offsetworkerclient_tests.cpp)
  at `7a21f720b` starts with stale and current splines of identical value.
  Their requests cannot encode the difference. Both materialized sources
  report current binding, including the native R2018 DXF path. The original
  stale entity stays stale. Retain this control when deciding how to carry
  provenance, refuse or downgrade. Matching geometry alone cannot authorize
  a fit edit.

**A3. Verification.** Keep singular interpolation, local overflow, degenerate
and fractional inputs, high origin (`1e16`) and tiny curves. Compare independent
quadratic and cubic Bézier expectations at scales `1e-8`, `1` and `1e8` as
applicable (`7bad52f9d` and `a4080a247`). Specify both sampling domains and
check derivatives and one-sided limits at seams. Measure an independent
continuous bound where the contract needs one. Ambiguous branches, stale
data and integrated refusal remain open. Keep the
[A3.a budget evidence](offset_curve_2961_completed_gates.md#archived-a3a-budget-implementation-sequence).

#### Packet 6 compatibility checks

6.1 is the unchanged mixed-DXF control. Capture failing fixtures now.
Qualify genuine edits against the approved edit contract in §2.2. Count each
step only after the named Release run on the committed source and tests.

| Open sub-step | Smallest useful commit and exit evidence | State |
| --- | --- | --- |
| 6.2 Genuine fit edits and refusal transaction | After A1.b/c and E1 approval, exercise each advertised fit edit from the preserved raw net. Check branch/parameter choice, independent geometry, preview/commit parity, no-op, undo/redo, refusal and unchanged source/display/bounds on failure. Keep unsupported edits explicitly unavailable. | Pending contract (0/1) |
| 6.3 Closed and periodic source rows | Add paired closed and periodic mixed-source fixtures. Verify serialized flags, seam, one-sided geometry, edit behavior, attributes and reopen. Keep closed and periodic expectations separate and compare the reopened curve with an independent evaluator. | Pending A1.c (0/1) |
| 6.4 Tangent-constrained DXF | Preserve endpoint tangent vectors and constrained state through import, unchanged save/reopen and the chosen edit/refusal path. Check endpoint derivatives and the full locus independently. Assert destination-file atomicity on refusal. | Pending A1.b/c (0/1) |
| 6.5 Supported DWG file path | Identify the supported DWG writer/reader versions and source shapes. Add an independently authored fixture, then check net, fit fields where representable, tangents, attributes and locus after reopen. If a format cannot encode the chosen source intent, record and test the explicit geometry-preserving refusal/fallback. | Pending format contract (0/1) |
| 6.6 Integrated A2.c acceptance and close | Run the unchanged mixed-DXF control plus stale mutation, genuine edit, closed/periodic, tangent and supported-DWG rows on one exact source SHA. Record command, result, file versions, fixture/output hashes, attributes, refusal atomicity and independent geometry. Close A2.c only if every required row passes. | Pending all rows (0/1) |

#### Packet 7 verifier limits

Keep the [quadratic tangent verifier](../librecad/src/lib/engine/document/entities/lc_splinepointsfittangents.cpp)
separate from the fit-only solver. The verifier has a global `1 << 20`
work guard and a tighter Offset budget of `512 × 512` point-segment checks
in `lc_curveoffsetinternal.h`. Check overflow without constructing a huge
curve. Pair exactly-at-budget and one-over cases. Within the global limit,
a detectable endpoint or direction mismatch should report `InvalidSource`
before the tighter search limit. Otherwise eligible over-budget requests
should report `LimitExceeded`.

For 7.5.2 capture straight and curved Release timings and any change in
previously accepted inputs. Compare direct, worker, document and view
refusals against the same source, resulting display, bounds, cache, undo
stack and destination bytes. Include scale/shear callers before changing
how rejected metadata is handled. For 7.6 rerun affected Release and scoped
ASan/UBSan selections on the same SHA and record any disabled checks.

### 2.2 Implement qualified edits and provenance — 0.0% (0/9 milestones, 0/3 gates)

Use §2.1 to establish authority. Record E1 before implementing edit operations.
Exercise `RS_Spline` and `LC_SplinePoints` with their adjacent
unit tests. Run `librecad_tests '[RS_Spline]'` and
`librecad_hatch_tests '[LC_SplinePoints]'` after new focused cases. Compare
the full stored state, evaluated locus, bounds and length for no-op and
rejected edits. Compare the specified
edited locus and valid retained intent after an accepted edit. Verify one
undo/redo transaction restores each complete state.

- Decide supported operations and specify admissible geometric and derivative
  error, topology, conditioning, parameter provenance and refusal before
  choosing an algorithm. Some edits cannot preserve all original controls,
  knots and weights. Exercise an unsatisfiable edit and a valid one against
  independent expectations, including high-origin rounding.
- Bind intent to all relevant fields. Verify both rotations, move, nonuniform
  scale, shear, mirror and reversal, including high-origin to local frames.
  Compare snapshots before and after callback mutation, direct mutable access,
  clone, construction, undo/redo, source capture and worker localization.
  Reject or invalidate stale authority before committing any partial edit.
- Test preview, commit, undo/redo and reopen, stale and rejected authority,
  allocation/transaction failure and resource exhaustion. Keep the limits of
  4,096 `RS_SplineData.fitPoints`, 16,384
  `LC_SplinePointsData.splinePoints`, and the separate 65,536-sample bound.
  Conversion must not silently narrow accepted inputs.
  Before exposing new grips, cover add, move and remove for each advertised
  edit mode. For newly authored fit sources, extend the
  [spline command tests](../librecad/src/lib/creation/tests/lc_action_draw_spline_tests.cpp)
  in `librecad_spline_command_tests`. They already exercise open and closed
  `LC_ActionDrawSplinePoints` commands and point undo/redo. If the chosen
  representation changes authoring, verify document undo/redo after commit,
  source capture and unchanged reopen.

### 2.3 Persistence and cross-platform qualification — 0.0% (0/6 milestones, 0/2 gates)

Once §2.2 fixes the representation, run `librecad_offset_worker_request_tests`,
`librecad_offset_worker_result_tests`, `librecad_offset_worker_process_tests`
and `librecad_offset_worker_client_tests` targets, plus affected file-round-trip
cases. Verify helper and request versions as a matrix before platform runs.
Record whether each input retains editability or reopens as ordinary geometry.

- Select a persistence and worker design after the authority contract. Version
  incompatible requests or carriers if needed. Retain ordinary tuple shapes,
  schema-1/2/3 behavior and geometry-preserving fallback for malformed, stale,
  unknown and mismatched data. Cover size bounds and helper-version mismatch in
  `lc_offsetworkerrequest_tests.cpp` and affected format tests.
- Generate fresh macOS-authored fractional and high-origin inputs. On Linux and
  Windows check read, edit, undo/redo, source capture, worker generation and
  save/reopen across affected DXF/DWG versions. Independently compare the
  authoritative locus and attributes, recording input/helper hashes, reader
  versions and tolerances. An old writer's cross-version Save As dropped an
  unknown XRECORD in a retained witness. Do not promise intent recovery through
  that path.

## 3. Other spline correctness — 100.0% (9/9 milestones, 3/3 gates)

S1–S3 are complete for their recorded candidates. Their contracts, test matrices and receipts are in the [completed-work archive](offset_curve_2961_completed_gates.md#completed-spline-gates-s1s3). Preserve those behaviors and rerun affected checks when their inputs change. The newly identified close-knot, spline-pair and cut work remains active below. See §5 for final checks.

### Spline and topology regressions

**First regression to check.** [Clamping](../librecad/src/lib/engine/document/entities/lc_splinehelper.cpp)
snaps a knot to an endpoint at a distance `<= RS_TOLERANCE`.
[Validation](../librecad/src/lib/engine/document/entities/rs_spline.cpp)
counts multiplicity with `< RS_TOLERANCE`. In the
[clamping tests](../librecad/src/lib/engine/document/entities/tests/lc_splinehelper_tests.cpp),
start at zero and compare an exact repeat with a knot just below, exactly
at and just above the tolerance using `std::nextafter`. Run `librecad_tests`
with `'[LC_SplineHelper],[RS_Spline]'`. Check acceptance, multiplicity,
one-sided limits and derivatives before changing either comparison.

| Reproduce first | Required pair and exit evidence |
| --- | --- |
| Close knots in `LC_SplineHelper::clampPreservingShape` and `RS_Spline::validate` | Distinguish equal knots from distinct representable values. Check left/right limits at the join, ordinary repeated knots and a tiny span such as `[0, 4 × denorm_min]` where some interior samples cannot be represented in the original parameter. Compare a normalized span and chain-rule derivatives against an independent evaluator, or demonstrate explicit atomic refusal. |
| Downstream consumers | Trace the same curve through import, bounds, stroke, nearest point, Explode, hatch edges, grip edits, offset generation and export/reopen. Verify endpoints, component count and continuity class. A visually plausible polyline can still omit a span. |
| Quadratic arithmetic and intersections | Pair a true tangent with a shallow secant and an exterior case. Repeat with scaling, translations, reversed parameters, conics and nested spline pairs. Check count, domain, residual and distinct roots. A prefilter change alone cannot establish root completeness. |
| Cut and closure | Trace `RS_Modification::cut` on spline points and check both clones, source and undo. For `RS_Polyline` contrast a deliberately authored closing edge of length ≤ `1e-4` with a roundoff gap. Preserve the intended child through endpoint edits, clone and nonuniform scale. Neither zero-only comparison nor raw endpoint equality distinguishes the two. |

### Integration checks

#### Preview publication and import follow-up

The [direct action](../librecad/src/actions/drawing/modify/lc_action_modify_offset_preview.cpp)
checks document membership and a bounded source snapshot before reusing a
preview. A direct cache miss can use a validated live selection. The
[worker path](../librecad/src/actions/drawing/modify/lc_action_modify_offset_worker.cpp)
requires owned inputs. Stage geometry and guides together. Bounds-only
previews leave originals with their producer. Clear the live view before
detaching during destruction (`2c76ea6f2`).

| Path | Existing control | Remaining test or exit condition |
| --- | --- | --- |
| Source identity | `478126f5f` tracks list changes. `d12ab6507` and [mouse-event tests](../librecad/src/actions/drawing/modify/tests/lc_action_modify_offset_view_tests.cpp) invalidate an old success after same-side edits. | Undo at equal count, replace at the same address, reverse at equal bounds and change pen. Preserve first-match lookup, reject obsolete results and check a retry against commit. The controlled in-place edit still needs a user gesture reproducer. |
| Publication | `e845ba8cf` stages replacement. Keep failure on root two, a second hover during routing, and destruction while a guide is displayed. | Inject failure at each root, guide and overlay insertion. On mixed direct/worker input, check ownership, previous frame, cancellation and retry. No partial publication or surviving borrowed overlay. |
| Update from Source | `36230c2a2` shares frame and ordered selection checks. `c785da4a2` exercises action deletion and mutation. | Reset, switch kind or delete during picking and preparation. Exercise the 4,096 boundary, require no stale pick, pending work or undo and retry on a surviving action. |
| Import | `86396007e` covers typed downgrade, verified open-file identity and caller deadline. | Preserve the typed-source cases and format variants in `LIBRECAD_OFFSET_IMPORT_TEST_SOURCES` across both targets. Test expiry between batches and during decode, path replacement, malformed carriers and ordinary fallback. Verify resulting document and file status. |
| Latency and lifetime | The drawing may contain more than 262,144 unrelated points. | Measure cold and warm hovers near both ends with linear fixture setup. Switch packaged views and destroy a view during work. Preserve the production two-second preview timeout. Run all nine macOS fault-helper cases together under sanitizers with the 24-second watchdog. |

**NAT-6 stays open.** Capture the failing allocation index, ownership before
and after callback reentry, accepted generation, timing and sanitizer result.
Passing isolated freshness or append tests covers only part of publication.

#### Cached dimensions and retained text — D 0/8 (0.0%)

Treat dimension definitions, the displayed tree and destination resources as
three separately observable states. Ordinary virtual transforms can regenerate
stale displays. Font glyph INSERTs refer to a letter list. Resolving all of
them as drawing blocks can introduce wrong dependencies. Check inherited
versus intrinsic visibility through freeze/thaw, rebind and nested expansion.
Use aligned and linear dimensions, arrow subtype, independent style and
linetype conflicts, disabled INSERTs, allocation failure and rollback.
Qualify each row below as a whole before advancing D.

| Unit | Implementation and ordering | Exit evidence required for credit |
| --- | --- | --- |
| D.1 — characterize and specify | Build a stale displayed aligned dimension fixture with a real text label and arrows inside a disabled INSERT. Inventory generic and subtype fields, owned children and every live pointer. Enumerate aligned, linear, angular, diametric, radial, ordinate and arc dimension classes and any other encountered subclasses. For each, record supported transforms, regeneration, style resolution and explicitly refused cases. Decide how visibility, flags, measured text and editable definition relate after each accepted transform. | A reproducible baseline demonstrates current pre-mutation refusal and identifies exact glyph, text-line, arrow and block ownership. Characterization checks definition and display separately, including intentionally stale geometry. No unsupported subclass is implicitly admitted. |
| D.2 — arrow display transforms | Preserve arrow subtype, attributes, transformed vertices, position, dimension-line point and drawn shape. Qualify uniform positive/negative and reflected scaling of circular and dot radii. Specify and implement an ellipse-capable representation for nonuniform transforms or explicitly refuse those cases before publication. Cover every built-in arrow variant, including clone and subsequent transforms. | Tests compare rendered or independently reconstructed geometry and bounds, not just clone equality, across move, rotation about a non-origin center, reflection and composed scale. Include source destruction and malformed/nonfinite transform refusal. Existing clone and uniform-radius tests alone do not close this unit. |
| D.3 — retained text tree | Add a bounded, status-bearing staging path for exact supported `RS_MText`, its `LC_TextLine` metadata and nested glyph/display tree. Transform insertion, line references, sizes, bounds and retained glyph geometry without calling a regeneration path that overwrites stale children. Handle nested stacked text and glyph INSERTs through an explicit durable font-letter ownership/snapshot contract. Do not accidentally publish font glyph names as document block definitions. Reject unhandled types, transforms and unsafe ownership before cloning/publication. | Use actual glyphs, multiple lines and stacked text. Compare text/style fields, baseline/corner references, child geometry and bounds after composed copy/paste transforms. Close the source and clipboard, then draw, select and re-edit/reflow. Prove unsupported glyphs or transforms refuse without changing source, destination or clipboard tables. |
| D.4 — dimension source and cache staging | For each admitted exact dimension subtype, stage detached definition metadata and independently stage original visible children. Never use regenerated children as a substitute for the retained cache. Preserve subtype data, generic text/alignment, automatic/manual text placement, flips, override ownership, flags, pens, layers and bounds. Define similarity, reflection, singular, nonuniform and shear behavior per subtype. Use explicit refusal whenever its editable representation or display cannot be transformed faithfully. | Compare every subtype-specific definition field and retained child before/after a known composed transform, including stale display, nonzero copy reference, array placement and separate source and destination units. Exercise repeated transformations, finite limits, missing/borrowed/shared children and subtype refusal. No source mutation or child aliasing. |
| D.5 — style and resource closure | Stage named dimension styles, subtype-specific styles/fallbacks, override fields, text styles, font ownership, layers, arrow block references and all raw linetype names from both styles and retained children. Determine case/NFC collision precedence consistently with actual destination lookup and document the behavior when an existing same-name destination definition differs. Bound discovery across all contributing graphics and snapshot dependencies before source destruction or observable table publication. | Assert both raw and resolved styles/pens and subsequent dimension reflow after source and clipboard destruction. Test missing/fallback styles, subtype fallback, same-name and normalized collisions, override-only linetypes, custom arrow blocks, external graphics, duplicate references and work/depth limits. An unresolved dependency or unsupported collision must refuse without partial publication. |
| D.6 — copy/paste integration | Extend `inspectDisabledCache`, dependency discovery, `stageCachedNode` and receiving-graphic rebinding only for the qualified matrix, integrating destination-winning graph/transform preflight and the existing shared budgets. Keep disabled/enabled update flags and distinguish cached glyph INSERTs from drawing INSERTs. Ensure selected roots and definition-owned caches use the same contract. | End-to-end tests copy and paste nested enabled/disabled and array cases with reference offset, rotation, reflection, scale and unit conversion. Close source and clipboard independently, then verify metadata, visible children, live references, selection, bounds and undo/redo. Test each unsupported category and a later independent accepted sibling against the documented batch guard. |
| D.7 — transaction and lifetime | Integrate complete staged dimension/style/text dependencies into [resource publication and listener lifetimes](#54-historical-candidate-evidence). Do not weaken its existing conservative guard. Specify behavior for failures and callbacks before and after publication, including preserved destination definitions and observer-held references. | Fault-inject staging, allocation, style/block/layer/linetype publication, rebinding, refresh and notification. Test listener mutation, document destruction, retry after refusal and mixed accepted/refused selections. Show the specified atomic or explicitly documented post-publication outcome with no stale references. |
| D.8 — qualification and inventory | On the final code/test SHA, run focused dimension/arrow/text/copy tests, broader INSERT, modification and clipboard selections, scoped sanitizer and applicable platform CI. Qualify save/reopen separately if the supported contract includes persistence. Reconcile every dimension class and unsupported transform with D.1, then update the compatibility matrix and close only the actually supported rows. | Record exact commands, platform, binary/source identities, counts, skips and log hashes. Require successful end-to-end closure tests and the corresponding explicit-refusal tests. Do not infer complete cached-dimension support from arrow clone, isolated text, or a subset of subtype passes. |

#### Hatch topology and persistence subplan H — 0/5 (0.0%)

Track H1–H5 separately from D and the 63 milestones. Reproduce periodic
boundaries, malformed or nonfinite inputs, precision loss and the earlier
bounded format run on the current build before attributing a failure.
Reopen affected S outcomes if their recorded contract no longer holds.
H5 feeds U3 and final platform qualification.

| Outcome | Implementation sequence and exit evidence |
| --- | --- |
| H1. Source and topology contract | Specify retained degree, knots, weights, periodicity, edge direction, full-multiplicity limits and source-to-loop association for multiple edges and holes. Define preservation versus explicit refusal at unsupported geometry. Never weld a representable gap or insert a synthetic chord. Verify independent rational and polynomial loci, reversed edges, coincident joins and `5e-11` gaps. |
| H2. Transactional import | Trace DXF/DWG `addHatch` through file status and choose object-level and whole-file failure behavior, communicate unsupported boundaries and partial imports, and never silently report success after losing a hatch. Stage loops and ownership before attachment. Test block/nested owners, existing and later valid siblings, callbacks, document/undo state and failure at each stage. |
| H3. Source-preserving export and reopen | Preserve original components across clone, edit, loop extraction and export. `RS_Hatch::exportLoops` currently retains a source only for one loop and one spline. Test mixed edges, holes and multiple splines in DXF/DWG, checking every edge, knot, weight, periodic flag and independent locus on reopen. Near-unit raw export evidence alone does not satisfy this outcome. |
| H4. Transform and action transaction | Implement isolated staged hatch transformation and atomic publication as described above, with a compatibility policy for existing dense, missing-pattern and disabled-update states. Stage every requested move/rotate/rotate2/moveRotate copy per source before publication. Retain successful independent siblings. Test second-copy refusal, both keep-original modes, preview/commit, undo/redo, selection and visible refusal. Move must not change relative zero or report success on failure. Treat mirror/stretch separately. |
| H5. Integration and independent readers | Re-run affected historical spline evidence, full hatch/format and sanitizer tests on the final candidate. Cover old and supported DWG versions, prior malformed output, no-DWG builds and independent readers. Record versions, topology/locus, errors and hashes. Map external-reader acceptance to U3 and exact-head results/review to F2/F3. |

#### High-origin readiness

The dotted H.1–H.5 identifiers below refer to the earlier numerical work
sequence. They contribute no independent credit to hatch H1–H5. Apply
these checks to the relevant spline, fit and transform changes.

| Order | Implementation steps and dependencies | Evidence before advancing |
| --- | --- | --- |
| H.1 — shared quadratic joins and bounds | Use the same finite midpoint construction for spline-points segment extraction, bounds, renderer and quadratic SVG conversion. When the extrema calculation cannot represent an intermediate, enclose the control hull instead of publishing an understated bound. Keep this separate from the stronger claim that all high-origin curve operations work. | Positive/negative extreme and mixed-sign midpoint tests. Open/closed joins agree with the actual segment representation. Bounds enclose independently evaluated interior extrema. Ordinary finite rounding and signed-zero behavior remain stable. Qualify drawing and exported paths with independent end-to-end fixtures as follow-up. |
| H.2 — nearest and derivative arithmetic | Inventory `LC_SplinePoints` nearest-point, intersection, length, trim and evaluation paths that subtract or square world coordinates. Express local differences before products and use a common scaling/comparison contract across segments. Reject or conservatively bound operations when a finite answer cannot be certified. Avoid per-segment distance scaling that changes nearest-segment ordering. | Independent local-frame oracle for nearby points at large positive and negative origins, both open and closed, across segments. Exact/near ties, zero-length spans, overflow/underflow and source-state preservation. Include full path and bounds comparisons, not just helper tests. |
| H.3 — fit-sample verifier and edit semantics | Preserve the current bounded proof as a proximity predicate, and integrate it into an edit only after fit authority, parameter order, ambiguity, topology and stale persistence policy are decided. Define input-scan, point–segment-pair and actual proof-work limits separately, including exhaustion and no-publication behavior. | Decision-linked source, display, bounds, undo and saved-file checks. Crossing and reversed-order witnesses, exact limits and one-over cases, tiny geometry at large origin, and independent XYZ geometric expectations. |
| H.4 — transform tolerance and staging | Transport nominal fit tolerance by an outward bound for the represented transform while checking finite coordinates and propagating status through disposable clone, group, INSERT and hatch paths. Keep nominal tolerance distinct from transformed-coordinate rounding and do not infer support for custom or regenerating containers. Audit nonuniform scale, reflection, rotation, shear, identity, and direct legacy void callers as separate paths. | Independent rational operator-norm and predecessor tests. Alias, invalid coordinate, zero, overflow, atomic refusal and unchanged sibling cases. Exercise nested owned/borrowed, disabled/enabled and specialized containers, preview/commit and undo. Document precise refusal classes. |
| H.5 — final integration | After the above and the destination/dimension contracts are implemented, run the affected fit, offset worker, modification, copy/paste, rendering, export/reopen and platform matrix on the same committed source and test inputs. Reconcile all failures and explicitly document skipped configurations. | Record command, platform, artifact and source hashes, counts and logs. No final gate or broader feature percentage advances from a partial selector or a source-equivalent run where exact-head evidence is required. |

## 4. Acceptance and disposition — 8.3% (1/12 milestones, 0/4 gates)

| Gate | Owner / environment | Prerequisite | Record for exit |
| --- | --- | --- | --- |
| Trim disposition | Maintainer in the recorded diagnostic environments | Original observations and receipts available | Attribution or accepted disposition for each observation, plus affected reruns for any fix. |
| D0 and interactive | Maintainer for policy and operator on the final packaged candidate | D0 decision and isolated or approved profile | OS, actual DPR, app/worker and input hashes, action results, screenshots, undo/redo and save/reopen. |
| Independent CAD | CAD operator on fresh final-candidate files | Hash-identified all-family corpus | Reader/version, Audit outcome, geometry and attributes, Save As/reopen, warnings and LibreCAD readback. |
| macOS release | Release owner and macOS 14.4 operator | Final packaged candidate | Install and worker-backed edit, OS/architecture and package/helper hashes. |

- **Trim.** U1.a's durable inventory is
  [docs/offset_curve_trim_observation_inventory.md](offset_curve_trim_observation_inventory.md),
  with copied, hash-checked receipts under
  [`docs/testdata/offset_curve_trim_triage_20261129/`](https://github.com/LibreCAD/LibreCAD/tree/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129) at the original revision.
  Use the [historical ledger][prior-roadmap] to resolve M-01–M-13 individually.
  The [merged fixes][receipt] cover disconnected knot intervals, successful
  Trim diagnostics and counter propagation. Retain those regressions and
  the degree-6 spline and hyperbola Trim Two controls during replay.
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
- **D0 and interactive acceptance.** Obtain the maintainer grip-policy decision. The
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
  with a family change, a visible locked source read without modification,
  hidden-source and locked-target refusal, Restore Original for shared
  definitions, Trim/Trim Two and native DXF/DWG plus R12
  geometry-only output. For each accepted sequence record native or ordinary
  entity type, one-step undo/redo where applicable and save/reopen. For
  cancellation and unchanged repeat compare drawing and undo state.
  Older Linux GUI receipts are supporting evidence, not current-head or macOS
  acceptance.
- **Independent CAD.** Use the hash-identified all-family
  [fixture corpus and recipes][corpus] to produce fresh candidate outputs.
  Record reader versions, hashes, screenshots, geometry, attributes,
  exits and warnings. Include an independent LINE control alongside native
  carriers, full and partial
  ellipses, the mixed quadratic, and ordinary fallback copies.
  Verify the full ellipse with ODA Audit. In AutoCAD record open/AUDIT,
  Save As/reopen, attributes and LibreCAD readback. Compare the viewport in
  DXF and DWG and keep warning and exit outcomes separate.
- **macOS release.** The release owner builds the final candidate with
  [build-osx.sh][mac-build]. The [runtime check][mac-runtime] mounts the DMG
  and runs the app with `--help`. On macOS 14.4 install the candidate, perform a
  worker-backed edit and native save/reopen, and record OS build, architecture,
  package and installed helper hashes, and helper launch path. Record the
  built package architectures and the runtime result for the final candidate.

## 5. Final candidate and review — 33.3% (3/9 milestones, 1/3 gates)

### Focused verification

Use a DWG-enabled CMake Release build with Qt, Catch2 v3 and a
single-configuration generator. Start from the repository root.

```sh
B="${B:-build-offset-release}"
export QT_QPA_PLATFORM=offscreen
cmake -S . -B "$B" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTS=ON \
  -DLIBRECAD_REGISTER_INTEGRATION_TESTS=ON \
  -DLIBRECAD_REGISTER_OFFSET_WORKER_TESTS=ON
cmake --build "$B" --parallel 6 --target \
  librecad_fit_source_characterization_tests librecad_offset_creation_action_tests \
  librecad_offset_creation_publication_tests librecad_offset_worker_kernel_tests \
  librecad_offset_worker_client_tests librecad_offset_native_tests \
  librecad_offset_hostilefile_tests
ctest --test-dir "$B" -V --no-tests=error \
  -R '^librecad_(fit_source_characterization|offset_fit_binding_(snapshot|worker)|offset_preview_source|offset_transform_staging|offset_import_identity|quadratic_fit_tangent_(budget|worker|document|view))_tests$'
"$B/librecad_offset_creation_action_tests" '[lc-offsetcurve][creation-worker]' --rng-seed 3193
export LC_OFFSET_ROADMAP_SNAPSHOT="$PWD/docs/offset_curve_2961_validation_inventory.txt"
node --test scripts/offset-curve-validation/test-roadmap-inventory-parser.js \
  scripts/offset-curve-validation/test-refusal-inventory.js
```

Check for ten CTest registrations and nonzero case and assertion counts.
The import identity test covers only the snapshot identity path. Run the
other affected import cases separately. Record the creation-worker and
inventory totals alongside the tested SHA.

**Additional probe.** Append `--warn NoAssertions` to the creation-worker
command. On `5459d9fc5` two cases reported ten section warnings. In
[the action tests](../librecad/src/actions/drawing/modify/tests/lc_action_modify_offset_tests.cpp)
each branch mutates state and the common assertions follow its `SECTION`.
Cover geometry, option, selection, layer, UCS, pan, relative zero, Escape,
suspend and right-click. Move the shared outcome checks into a helper called
inside each section if touching these cases. Retain the names and actual
state checks, then rerun both selectors.

### Final-candidate validation matrix

After each change, select invalidated cases using the [variant ledger][history]
and [profile requirements][required-profiles] by family, geometry, transform,
operation, version, platform and configuration. Use the smallest targeted
lane during development. Run each required lane on the final candidate and
document coverage after the source or configuration changes.

| Lane | Required checks and evidence |
| --- | --- |
| Focused spline behavior | Explicitly build `librecad_tests` for `[RS_Spline]`, closed SPLINE round trips and `[dxf][fit-points]`. Run `[LC_SplinePoints]` in `librecad_hatch_tests`. The bounded DXF targets alone omit `rs_spline_tests.cpp` and `dxf_closed_spline_tests.cpp`. Record named cases, nonzero assertions and Release/ASan/UBSan configurations for affected cases. |
| [File versions](#dxf-and-dwg-support) | Run `librecad_offset_matrix_tests '[g-matrix]'` for versions and `librecad_offset_persistence_tests '[g-fixtures]'` for invalid definitions, write refusal and foreign data. `librecad_tests '[trim-files]'` covers second saves, conversions and history. |
| Update from Source | `librecad_offset_source_persistence_tests '[i-ui][persistence][typed][matrix]'` covers nine families across DXF R14/R2000/R2018 and DWG R2000/R2018. Add the [eight locally tested formats](offset_curve_2961_completed_gates.md#offset-feature-review) to the same test when extending coverage. Check schema, geometry, editability, attributes and the result of another edit after reopen. |
| Independent readers | Repeat the [ODA checks](offset_curve_2961_completed_gates.md#offset-feature-review) with fresh files. Extend the all-family test through staged import and a distance edit. Record which definitions are admitted and the reason for each fallback. Preserve refusal of deliberately mismatched curves. |
| Source-persistence profiles | Run `scripts/run_offset_trim_profile_matrix.py` with `librecad_offset_source_persistence_tests`. Match the [CI settings](../.github/workflows/dwg-dxf-verify.yml) for Trim Two. Hyperbola 19 needs `LC_OFFSET_HYPERBOLA_HIGH_ORIGIN=1` and `LC_OFFSET_HYPERBOLA_TRIM_TWO=1`. High-degree spline 44 needs `LC_OFFSET_TRIM_HIGH_DEGREE_SPLINE_TRIM_TWO=1`. Clear those variables for periodic spline 1079. Windows x64 also runs one-sided controls for 19 and 44. Record assertions, exits, mode and artifacts. Worker timeout overrides are test-only. |
| CI triggers and packaging | Inspect Pixi and DWG/DXF verification on the pushed candidate, including Linux and Windows x64/ARM64 helper relocation. The current push path filter omits `rs_spline.*` while pull-request and manual triggers are available. For source-only spline changes, verify that a PR or manual run covers the accepted SHA, or correct the push filter and verify it. Refresh affected CMake/qmake, relocation and installed-worker checks for protocol or packaging changes. |

### Integration and approval

1. **F1 is complete.** See the [rebase history][integration] and
   [squash record][receipt]. For each follow-up, record the base and
   candidate SHAs, inspect the diff and recheck affected cases if either
   changes. Use the merged commit for comparisons with `master`.
2. **F2.** For the selected release candidate, record each job, trigger,
   executed case count, worker relocation result and sanitizer setting.
   Link artifacts, hashes and logs. Explain skipped, cancelled, missing
   and failed jobs. Identify which earlier results remain applicable.
3. **F3.** Publish the supported behavior, limitations, acceptance results
   and remaining decisions in the candidate PR. Record who reviewed that
   revision and how each blocking finding was resolved. The merge of
   #3193 establishes integration only.

### 5.4 Historical candidate evidence

The [validation index][validation] and [interactive script][interactive]
refer here. The [completed-work archive](offset_curve_2961_completed_gates.md)
keeps gate receipts and the [commit ledger][receipt].
For previous build identities and GUI results use the [candidate snapshots][historical-candidate].
The table links to the investigation at `0e10923d9`. Each link preserves
the original revision, including negative controls, old hypotheses,
limits and local run notes. Promote useful scratch inputs to tracked fixtures
or deterministic recipes before relying on them for a new outcome.

| Original record | What to retrieve |
| --- | --- |
| [Progress history](https://github.com/LibreCAD/LibreCAD/blob/0e10923d9d71fb63f5c08da485448f15bbbe35ed/docs/plan_offset_curve_2961.md#L100-L438) | Earlier packet definitions, work cards, counting changes and original order. |
| [Geometry and retained display](https://github.com/LibreCAD/LibreCAD/blob/0e10923d9d71fb63f5c08da485448f15bbbe35ed/docs/plan_offset_curve_2961.md#L439-L675) | Scaled length and nearest queries, text visibility, arrows, dimensions, Explode components and hatch precision. |
| [Hatch and glyph cases](https://github.com/LibreCAD/LibreCAD/blob/0e10923d9d71fb63f5c08da485448f15bbbe35ed/docs/plan_offset_curve_2961.md#L676-L861) | Periodic and malformed export, bounded format failures, label budgets, stroke and close knots. |
| [Preview and spline cases](https://github.com/LibreCAD/LibreCAD/blob/0e10923d9d71fb63f5c08da485448f15bbbe35ed/docs/plan_offset_curve_2961.md#L862-L969) | Direct freshness, publication failures, close-knot spans, cut, conic intersections and polyline closure. |
| [Execution and Trim](https://github.com/LibreCAD/LibreCAD/blob/0e10923d9d71fb63f5c08da485448f15bbbe35ed/docs/plan_offset_curve_2961.md#L970-L1117) | Original observation mapping, replay and file compatibility steps. |
| [Fit source handling](https://github.com/LibreCAD/LibreCAD/blob/0e10923d9d71fb63f5c08da485448f15bbbe35ed/docs/plan_offset_curve_2961.md#L1118-L1367) | Edit alternatives, stale authority, file behavior and unsupported cases. |
| [Numerical bounds](https://github.com/LibreCAD/LibreCAD/blob/0e10923d9d71fb63f5c08da485448f15bbbe35ed/docs/plan_offset_curve_2961.md#L1368-L1655) | Transform tolerance, high-origin source and cache cases. |
| [Disabled INSERT](https://github.com/LibreCAD/LibreCAD/blob/0e10923d9d71fb63f5c08da485448f15bbbe35ed/docs/plan_offset_curve_2961.md#L1656-L1817) | Clipboard source identity, destination resources, staging and refusal. |
| [Dimension dependencies](https://github.com/LibreCAD/LibreCAD/blob/0e10923d9d71fb63f5c08da485448f15bbbe35ed/docs/plan_offset_curve_2961.md#L1818-L2010) | Style conflicts, linetype mapping, text trees and destination precedence. |
| [High-origin and binding](https://github.com/LibreCAD/LibreCAD/blob/0e10923d9d71fb63f5c08da485448f15bbbe35ed/docs/plan_offset_curve_2961.md#L2011-L2357) | Transform staging, nearest distance, retained text and worker capture. |
| [Qualification history](https://github.com/LibreCAD/LibreCAD/blob/0e10923d9d71fb63f5c08da485448f15bbbe35ed/docs/plan_offset_curve_2961.md#L2358-L2687) | Focused microplans, sanitizer scope and earlier platform runs. |
| [Authority and work limits](https://github.com/LibreCAD/LibreCAD/blob/0e10923d9d71fb63f5c08da485448f15bbbe35ed/docs/plan_offset_curve_2961.md#L2688-L2814) | Contracts, worker witness and verifier steps 7.5.1–7.5.2. |
| [Gate evidence](https://github.com/LibreCAD/LibreCAD/blob/0e10923d9d71fb63f5c08da485448f15bbbe35ed/docs/plan_offset_curve_2961.md#L2815-L3054) | Source fixture and edit experiments, stale DXF and clone receipts, acceptance requirements. |
| [Prior integration](https://github.com/LibreCAD/LibreCAD/blob/0e10923d9d71fb63f5c08da485448f15bbbe35ed/docs/plan_offset_curve_2961.md#L3055-L3216) | Rebase receipt, earlier head comparisons and validation matrix. |

[issue]: https://github.com/LibreCAD/LibreCAD/issues/2961
[pr]: https://github.com/LibreCAD/LibreCAD/pull/3193
[inventory]: offset_curve_2961_validation_inventory.txt
[published]: https://github.com/LibreCAD/LibreCAD/commit/27d08a364b38290dcd7fa4ec6b851b27aa1a0e33
[merged]: https://github.com/LibreCAD/LibreCAD/commit/947d616173b6f0d674a72ba9c51b9f079083fdfa
[current]: https://github.com/LibreCAD/LibreCAD/commit/d4c18a90a0f4e97be866870b09346832f6f39203
[receipt]: offset_curve_2961_completed_gates.md#merge-of-3193
[followups]: offset_curve_2961_completed_gates.md#follow-ups-after-3193
[plan-pr]: https://github.com/LibreCAD/LibreCAD/pull/3428
[integration]: https://github.com/LibreCAD/LibreCAD/blob/0e10923d9d71fb63f5c08da485448f15bbbe35ed/docs/plan_offset_curve_2961.md#L3055-L3165
[corpus]: ../librecad/src/lib/filters/tests/testdata/offsetcurve_independent/README.md
[history]: https://github.com/LibreCAD/LibreCAD/blob/6a5e702ec643173a715b6f39a4d33169b1b5b90e/docs/plan_offset_curve_2961.md
[prior-roadmap]: https://github.com/LibreCAD/LibreCAD/blob/8e2b745712060af0a891372d4ac1385c729106a6/docs/plan_offset_curve_2961.md
[required-profiles]: https://github.com/LibreCAD/LibreCAD/blob/8e2b745712060af0a891372d4ac1385c729106a6/docs/plan_offset_curve_2961.md#L238-L242
[historical-candidate]: offset_curve_2961_completed_gates.md#historical-candidate-snapshots
[validation]: offset_curve_2961_validation.md
[interactive]: offset_curve_interactive_smoke.md
[mac-build]: ../scripts/build-osx.sh
[mac-runtime]: ../scripts/test-osx-dmg-runtime.sh
