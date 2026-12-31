# Offset curve completed-work archive (#2961)

Completed gates and historical progress snapshots moved from the active plan; their original evidence and dates are retained. The [active plan](plan_offset_curve_2961.md) tracks remaining work and the current progress vector.

## Historical candidate snapshots

| Snapshot | Verified revision | Role |
| --- | --- | --- |
| Draft PR #3193, before rebase | `00a316a7b` (parent `e9f34e45b`) | Head confirmed through GitHub immediately before rebase; base was `b7bd6b692804bb657b050c6a5652a231d3b566b6`. |
| Rebased code candidate, historical local preparation | `52825ab20` (parent `acbc4167f`) | Rebased with `--rebase-merges` onto master `47c51369c0aa9debbb0e3ebed14825c8395fd8fd`; subsequently published as `474a6124d`. |
| Draft PR #3193, rebased code published | `474a6124d` (parent `52825ab20`) | First published code head after the rebase; the following plan-only commits update its ledger. |
| S2.a/S2.b packet entry PR head | `04fe0a79e9f46c88454afac441010d109eeeeed3` (parent `b4a87807c96921d98f432b6d79c38b34f1d40d81`) | Plan-only update added the per-commit ledger rule. This is the implementation packet's entry head. |
| S2.a/S2.b implementation head | `9c57e4383d0b63e44d49cca897e78b8597cb554a` (parent `04fe0a79e9f46c88454afac441010d109eeeeed3`) | Pushed display component fix and regressions; scoped sanitizer evidence is recorded below. |
| S2.c packet entry PR head | `3a048f888bb39ce43c456824d934aeaafbe1eea6` (parent `9c57e4383d0b63e44d49cca897e78b8597cb554a`) | Plan-only update recorded the S2.a/S2.b SHA, removed those completed packets from the work register, and detailed R12 export acceptance. |
| Latest code-bearing PR head before S1.c | `f3685807a6c1a0bf8128185311f7556a41f081f5` (parent `b6b88402b23ec23415af3725584433632aaf0ac5`) | Pushed S1.b wrapped-knot transaction and regression cases. GitHub confirmed open/draft, mergeable, base `47c51369c0aa9debbb0e3ebed14825c8395fd8fd`. |
| Fetched PR #3193 packet-entry head | `0459bcbbe78c6c6eec7e1b73bd9864efd8012d0d` (parent `f3685807a6c1a0bf8128185311f7556a41f081f5`) | Pushed plan-only snapshot, fetched from the PR branch as the clean implementation base for S1.c. |
| S1.c characterization head | `e75b638fac6ced6e014903be2adbc69e78fa6a52` (parent `2c473f282e3f45369941184169650495e4fecbd1`) | Local failing-baseline witness for edited wrapped-spline file persistence; the 14 failures isolate the noncanonical-tail round-trip defect. |
| S1.c implementation and exact-tree qualification head | `90af4cee21523fdcfaf0e5edc8adb48035b5d131` (parent `e75b638fac6ced6e014903be2adbc69e78fa6a52`) | Codec and format-matrix implementation, published as an ancestor of PR plan head `8dc43d53c16ffd8b96b3b18f930127d27ddba490`. Exact-SHA Release and scoped ASan/UBSan selections pass. |
| S1.c completion plan head | `8dc43d53c16ffd8b96b3b18f930127d27ddba490` (parent `90af4cee21523fdcfaf0e5edc8adb48035b5d131`) | Plan-only commit recorded S1.c completion and 9/63 progress. GitHub confirmed PR #3193 open/draft, mergeable, base `47c51369c0aa9debbb0e3ebed14825c8395fd8fd`. |
| S3 mirror packet entry | `cf5595604a383064891c494ff8fa817b51d3b82d` (parent `921f8fe482356b4f59a88ba0405a6b1005c058f6`) | Published plan-only head used to reproduce the mirror baseline and start S3. Before S3.a evidence, closeout was 9/63 (14.3%), §3 6/9 (66.7%), and 3/21 gates (14.3%). |
| S3 mirror implementation | `2199a1ecc3585121be9855e4bf7a924307aa3644` (parent `cf5595604a383064891c494ff8fa817b51d3b82d`) | Published implementation and regressions. Its commit-body snapshot was 10/63 (15.9%) with exact-SHA S3.b qualification pending; Release and scoped ASan/UBSan selections subsequently passed on this SHA. Current evidence therefore credits S3.b. |
| S3.c wrapped regression | `65e78bd2dae0a316b8da88b68c1e129e4b0e1f4e` (parent `8b313d7e1ed0113c2351b9767461921bf8fcd07b`) | Added the canonical and noncanonical wrapped-mirror fixtures. Local exact-SHA Release and scoped sanitizer evidence passed; the original CI did not build this runner. |
| S3.c CI plan | `e5ccdff5b23a1ab4f97d016f9ac0ff884df389fd` (parent `65e78bd2dae0a316b8da88b68c1e129e4b0e1f4e`) | Split remaining work into CI wiring and exact-SHA qualification/closeout, keeping the progress snapshot at 11/63 (17.5%). |
| S3.c focused CI runner | `ad9ec0b749b8710261a7057e6f481c50f6eb0363` (parent `e5ccdff5b23a1ab4f97d016f9ac0ff884df389fd`) | Added the one-translation-unit runner, selector and bounded Linux/Windows workflow wiring. The first workflow attempt exposed a pre-existing Windows target-name typo before CTest. |
| S3.c corrected CI candidate | `1de9992f8f49cd7cfb49bbbeb02d0c16499a9a32` (parent `ad9ec0b749b8710261a7057e6f481c50f6eb0363`) | Corrected the Windows target name. Exact-SHA local Release/sanitizer qualification and Linux CI passed; Windows qualification was later completed on the source-equivalent `e57cd4ea947fbcf0da830d26ea7f7877911b236b` plan head. |
| S3.c exact-head plan snapshot | `e57cd4ea947fbcf0da830d26ea7f7877911b236b` (parent `1de9992f8f49cd7cfb49bbbeb02d0c16499a9a32`) | Documentation-only progress snapshot at 11/63 (17.5%). The plan commit triggered workflow run `46835705029`; its Ubuntu, Windows ARM64 and Windows x64 CTest outcomes now qualify S3.c. |
| S3.c closeout plan head | `0349d82acc0fc1b1102e7e9a51e78ab00e3969a9` (parent `e57cd4ea947fbcf0da830d26ea7f7877911b236b`) | At this plan snapshot S3.c was complete, §3 was 9/9, overall closeout was 12/63 (19.0%), and four gates were closed. The CTest evidence is recorded in the ledger; the Windows x64 relocation check remains under F2. |
| Deepened implementation plan | `0d01c4c4ad003cebdd96849ab38f87240f8dd4fd` (parent `0349d82acc0fc1b1102e7e9a51e78ab00e3969a9`) | Updated implementation sub-plans, dependencies and progress arithmetic; counts unchanged at 12/63. |
| Cross-platform cache witness | `6233727c63647635a803cd638f2208709d5c66f3` (parent `0d01c4c4ad003cebdd96849ab38f87240f8dd4fd`) | Added the hash-pinned all-family R2018 DXF and staged-import regression; exact-SHA Release qualification passed. C2.a fixture preparation is complete, but its policy outcomes and signed-side acceptance remain open. |
| Mixed-fit characterization | `a633902a3aa4256c1528f70d025f3e6cda366c6b` (parent `041f9953b1df2bdbceb21c07eefe1f239a0ce6af`) | Added the tracked mixed-quadratic DXF, independent de Boor evaluator, focused test target and CTest registration. Its commit body keeps 12/63 pending exact-SHA qualification; the exact-SHA test and CTest pass, allowing the next plan snapshot to credit A2.a. |
| Fit-source plan and A2.a credit | `ae610506ed1c64364d7f107086503b78bb78309e` (parent `a633902a3aa4256c1528f70d025f3e6cda366c6b`) | Exact-SHA Release build, focused characterization and CTest passed for A2.a; the plan now records 13/63 (20.6%), §2.1 1/9, and the implementation-ready A2.b sequence. The immutable progress line is in the ledger. |
| Mixed-fit preservation implementation | `80d101c30763112fb7462d0f96d38addef0e2a63` (parent `ff9f59970464301eb9c325ed029b4e6ec6c21bfc`) | The pinned mixed quadratic now imports on its serialized control net and retains its fit samples on unchanged DXF save/reopen. Exact-SHA focused, CTest and adjacent fit-point results are recorded in the ledger; the next plan snapshot credits A1.a and A2.b. |
| A2.c stale-source implementation head | `da0fde9d007bbe2724ca8b624d30b1ec208e218a` (parent `92533b084d391b929eb2c880abea0db5595f53b7`) | Pushed direct-mutation detection, full fit-source field fingerprinting, control-edit invalidation and raw-net DXF reopen coverage. Exact-SHA Release focused, CTest and adjacent spline/fit/XData results pass; A2.c remains open for genuine edits, topology, tangent and supported DWG coverage. |
| A2.c transform/clone characterization head | `bf942592be1d327e58360cee2e3b0152c86db4df` (parent `da0fde9d007bbe2724ca8b624d30b1ec208e218a`) | Added exact regressions for both rotate paths, nonuniform scale, shear, mirror, direction reversal, and stale-binding preservation across clone plus move. Exact-SHA Release focused, CTest and adjacent spline/fit/XData results pass; packet 6 remains 1/6 and A2.c remains open. |
| Packet subplan expansion | `409a248cc21146778ac1cf1b51c62ee2f74d3ca0` (parent `8160c61604ccdaa6da56a07e53127d0be30bab10`) | Added commit-sized subplans for packets 1–20, reconciled packet 9's exact-SHA binding evidence, and preserved the 63-milestone baseline. No tests rerun. |
| Trim inventory and receipts | `450699677690ca885363f5d2670d85ac298f4f13` (parent `409a248cc21146778ac1cf1b51c62ee2f74d3ca0`) | Added a durable 13-observation inventory and hash-pinned receipts; credited U1.a. Verification was limited to diff and receipt checksums; no tests rerun. At that snapshot closeout was 16/63 (25.4%), 4/21 gates (19.0%). |
| Trim dispositions and per-commit detail | `4429aafb5a999757a341c6c7f85e788928198580` (parent `450699677690ca885363f5d2670d85ac298f4f13`) | Split U1.b into M-01–M-13 disposition units and U1.c into Release, sanitizer and unpinned-inventory evidence units. Preserved the 4506996 snapshot; packet 15 progress at that snapshot was 1/17 (5.9%), while closeout was 16/63 (25.4%) and 4/21 gates (19.0%). The commit body records the full section, packet and subplan vectors. |
| Packet 15 execution plan | `f6060a44b622db40db0aabac38cf13947684293f` (parent `4429aafb5a999757a341c6c7f85e788928198580`) | Expanded the Trim disposition sequence into reviewable commit slices with current code/test anchors, focused runners, receipt requirements and per-slice credit rules. Progress remained 16/63 (25.4%), 4/21 gates (19.0%), packet 15 subplan 1/17 (5.9%); documentation-only, no tests rerun. |
| Commit-ready planning update | `ce4dce797563d2ac85d2c1f67938de2fbb247c58` (parent `f6060a44b622db40db0aabac38cf13947684293f`) | Added the work-card fields and evidence rules for decision, fixture, implementation, platform and plan-only commits; recorded current M-12/M-13 scratch replay results without credit. Progress remained 16/63, 4/21 gates, packet 15 subplan 1/17; `git diff --check` passed, no tests rerun. |
| Current M-12/M-13 receipts | `29ae5ad562fe50fd4b6d694092f6da2e126054bb` (parent `ce4dce797563d2ac85d2c1f67938de2fbb247c58`) | Added hash-pinned current-candidate Release profile logs/manifests. Progress remained unchanged because the passes do not attribute or disposition the historical misses. |
| Commit-progress plan and M-12 shared replay | `8bec3422d5fff15b55a11ae57dc97fe35d66a90b` (parent `29ae5ad562fe50fd4b6d694092f6da2e126054bb`) | Added the per-commit closeout checklist/work card and prioritized queue; preserved the ordered current M-12 Release replay receipt. Progress remained 16/63 (25.4%), 4/21 gates (19.0%), packet 15 subplan 1/17 (5.9%), packet 15 milestones 0/2. |
| M-12 historical/current comparison | `8d85b5c5d0f6671f641e943434dbd3c5034003f8` (parent `8bec3422d5fff15b55a11ae57dc97fe35d66a90b`) | Matched historical/current selector order, seed and row values; recorded the outcome difference and missing historical identities without cause attribution. Progress remained unchanged; M-12 stays open. |
| Bounded-drift cache admission | `06681eab23281f367d619c2f475f972b2dfcf61e` (parent `7dc40a3e1588c10fb6267c8b39c88f123b3eaee6`) | Pushed to PR #3193. Recorded C1's maintainer decision and implemented op-8 admission with exact metadata plus four-ULP and scale-aware XY bounds. Exact-SHA Release on macOS passed the boundary (115 assertions), signed-side (150), and tracked nine-carrier staged-import (863) selections. At that snapshot closeout evidence was 21/63; C2.b/C2.c and C3.b/C3.c were still open. Exact-head Actions run `46921803878` had three jobs queued at this snapshot. |
| Pre-rebase backup ref | `00a316a7b40cc11627798c28fbb931d72c5a12fd` | Preserved locally as `codex/offset-2961-pre-rebase-00a316a7` for SHA mapping and rollback. |
| Desktop worktree | `5741be24282fcb47ea920fad24f45653fa75dea1` | Ancestor of the PR head. Its local remote-tracking branch is at the intermediate `8e2b74571`; do not use it as the implementation checkout. |
| First rebase base, historical | `47c51369c0aa9debbb0e3ebed14825c8395fd8fd` | Freshly fetched from GitHub on 2026-12-01 for the prior rebase; superseded by the current base below. |
| Local upstream merge | `e447e5fa5906408edbec680d0a699e158ffa757b` | Earlier unpushed merge against `b9ccc928d`. Scoped tests remain evidence for that snapshot. |
| PR head before current-base rebase | `64cc35057cf7094a4d2a42002672e03092e804d2` (parent `83602ce0ff7b302721476cc10aaa348286b4a0e1`) | Published plan snapshot before rebasing onto the latest `origin/master`; its C3.c receipts remain tied to the old tree. |
| Earlier GitHub master | `fde79cbfb67fe4f031d6dc9f4e9f07065a6bd975` | Fetched 2026-12-03; includes `0b548e05e` (layer line type selection) and `fde79cbfb` (R12 line-type-name warning). |
| Previous code-bearing PR candidate | `2d8259fdc1836744cd40361cce8c5b63d9509620` (parent `46d7bbf12ec7ed83cd7b94040f64b4079c70dd13`) | Rebased with merge topology onto current master `fde79cbfb67fe4f031d6dc9f4e9f07065a6bd975`, then extended with transactional `RS_Spline::setFitPoints` publication and its singular-system regression. Exact-head workflows at this snapshot: Text Foundations run `47041452502` in progress, DWG/DXF run `47041452579` pending, Pixi run `47041452631` pending, and Continuous build run `47041452694` pending. |
| Fit-budget implementation commit before API tests | `a30152f98a3870f3ca6e04d535ea62fb177cd324` (parent `2d8259fdc1836744cd40361cce8c5b63d9509620`) | Pushed shared point, matrix, modeled-workspace and solve-work limits for fit-only interpolation; added caller-visible `trySetFitPoints` refusal and bounded DXF/DWG import/write paths. Release `librecad_lib` build passed. GitHub reported the PR open/draft/mergeable at this SHA on base `fde79cbfb67fe4f031d6dc9f4e9f07065a6bd975`; the listed workflow runs are historical to that snapshot. API boundary tests are now qualified on `1aaa21dbc9d4fcecdc6293e635e2d52b2c09422f`; file-path qualification remains pending. |
| Previous PR branch head, plan-only | `486d9dda55e38c854285971dad3d5e8666023631` (parent `a30152f98a3870f3ca6e04d535ea62fb177cd324`) | Published plan snapshot; product code then remained `a30152f98`. GitHub confirmed PR #3193 open/draft/mergeable on base `fde79cbfb67fe4f031d6dc9f4e9f07065a6bd975`. Pull-request and push workflow queries returned no runs for that plan-only SHA at the snapshot. |
| Earlier verifier code/test candidate | `00b8719e73c8dc60a724044b744a803da34d2bf5` (parent `6d0fadbff1a548bbe8c10a252ad12cdfb5748aa2`) | `RS_Spline::fitTangentsMatchCurve` now applies the shared 512-point budget before nearest-point checks. The exact-boundary and oversized-refusal selection passes 8 assertions / 1 case in Release and scoped ASan/UBSan; the tangent selection passes 202 assertions / 10 cases and the full `[RS_Spline]` Release selection passes 6,433 assertions / 50 cases. Code/test diff SHA-256 from `6d0fadb`: `a257479a3764b7307eaae71a574fa39a72296acba1a98eaf0fcb1f706fb94c05`. This snapshot credits the resource-bound verifier unit; A3.c and packet 7 remain open for stale-source integration and the complete affected matrix. PR #3193 remains open/draft/mergeable on base `fde79cbfb67fe4f031d6dc9f4e9f07065a6bd975`. |

The first rebase onto `47c51369c0aa9debbb0e3ebed14825c8395fd8fd` is historical.
After master advanced by two commits, the requested second rebase onto the then-current
`origin/master` `fde79cbfb67fe4f031d6dc9f4e9f07065a6bd975` completed and was
published as `d7153f6f9052f488504f08f7051d195fc4d76268`; GitHub now reports the
draft open, mergeable and based on that same master SHA at that historical snapshot. A subsequent local rebase uses `98c81a6ab3c472276e8a8006237ac1e35addd1f8` as its base; see [`docs/offset_curve_2961_rebase_map.txt`](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/offset_curve_2961_rebase_map.txt) for old and new identities. Recheck remote refs before publication. F1.a–F1.c remain complete for their recorded acceptance, while exact-head validation and review remain open. The standalone
source copy under `/private/tmp/offset-3193-current` has mixed revisions; its
sibling source files are unsuitable as a build baseline. Use the clean checkout
of the latest PR branch for new implementation. Keep the [design
ledger][history], [validation index][validation] and earlier receipts for
completed work.



## Historical progress snapshots

S1.c packet-entry head `0459bcbbe78c6c6eec7e1b73bd9864efd8012d0d`, its
implementation chain, the S3 entry head `cf5595604a383064891c494ff8fa817b51d3b82d`,
and the latest pre-rebase cache heads are historical snapshots; the current
rebase rewrote some SHAs. The patch-equivalent mapping is in
[`docs/offset_curve_2961_rebase_map.txt`](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/offset_curve_2961_rebase_map.txt); pre-rebase exact-SHA receipts remain
provenance and receive no current-head credit where the acceptance rule names
the exact candidate. S1.b defines and implements the wrapped-closed `setKnot`
contract. Release and scoped
ASan/UBSan overlay builds each passed `[RS_Spline]` with 4,027 assertions in 43
cases and `[curve-offset][d1][persistence][r12]` with 2,919 assertions in 7
cases; leak detection was disabled for the sanitizer run. The tests cover full
stored indexing, periodic aliases and period-boundary edits, noncanonical
rational knot tails, repeated knots, signed zero, invalid-input rollback,
cleared-display republishing, and fresh-rebuild comparisons at endpoints,
one-sided knot samples and span interiors. Earlier S2.a–S2.c display and R12
evidence remains recorded in its commit rows. These are scoped builds, not a
full candidate-head build. S1.c closed-file qualification is complete on exact
code SHA `90af4cee21523fdcfaf0e5edc8adb48035b5d131`; the full worker-kernel
selection, historical Trim disposition, exact-head CI and final candidate
validation remain open. This plan-bearing commit records S1.c as
complete because its Release format matrix, geometry round trips, marker
controls, and scoped ASan/UBSan selections all pass on that committed tree.

Earlier ledger entries and exact-SHA receipts retain their original historical
SHAs; entries labeled rebased identify rewritten commits. A receipt remains
exact only for its cited SHA. The rebase mapping and current candidate are
recorded under §5. Source-equivalent prior results are supporting evidence,
not a substitute for testing the rebased SHA.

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
| `52825ab20` / `47c51369c` — local rebase candidate | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 1/9 (11.1%) | 0/12 (0.0%) | 2/9 (22.2%) | **3/63 (4.8%)** | F1.a and F1.b. Fetched and recorded both heads; rebase completed with merge topology preserved. The range-diff matched all 4,764 non-merge commits; 14 SHAs were rewritten with matching patches. Fifteen first-parent merges matched in order; one merge SHA changed. Ancestry, worktree and feature diff checks passed. See the [rebase map](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/offset_curve_2961_rebase_map.txt). The candidate was then published as `474a6124d`. |
| `474a6124d` / `47c51369c` — pushed rebased candidate | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 1/9 (11.1%) | 0/12 (0.0%) | 3/9 (33.3%) | **4/63 (6.3%)** | F1.a, F1.b and F1.c; gate F1 is closed. GitHub confirmed head `474a6124dd80ff5ce75a6849ef56abe902743598`, base `47c51369c0aa9debbb0e3ebed14825c8395fd8fd`, open/draft and mergeable. Mapping is recorded; exact-head CI is pending. |
| `3f701e5fe` / `474a6124d` — pushed plan update | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 1/9 (11.1%) | 0/12 (0.0%) | 3/9 (33.3%) | **4/63 (6.3%)** | No milestone change. Recorded publication of the rebased candidate and closed F1.c. Exact-head CI and final-candidate validation remain open. |
| `b4a87807c` / `3f701e5fe` — pushed plan update | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 1/9 (11.1%) | 0/12 (0.0%) | 3/9 (33.3%) | **4/63 (6.3%)** | No milestone change. Added 28 ordered implementation packets, S2 display break contract and witnesses, and a complete per-commit progress template. `git diff --check` passed; no tests run for this plan-only change. |
| `04fe0a79e9f46c88454afac441010d109eeeeed3` / `b4a87807c96921d98f432b6d79c38b34f1d40d81` — pushed plan update | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 1/9 (11.1%) | 0/12 (0.0%) | 3/9 (33.3%) | **4/63 (6.3%)** | No milestone change. Added the full progress-after-every-commit rule and template. This is the S2.a/S2.b entry head. |
| `9c57e4383d0b63e44d49cca897e78b8597cb554a` / `04fe0a79e9f46c88454afac441010d109eeeeed3` — pushed | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 3/9 (33.3%) | 0/12 (0.0%) | 3/9 (33.3%) | **6/63 (9.5%)** | Completed S2.a and S2.b. Scoped e447 ASan/UBSan overlay: `[display-break]` 178 assertions/2 cases and `[RS_Spline]` 1,371/37 passed; `[lc-offsetcurve][types]` 49,675 assertions/49 cases/1 existing skip; `[curve-offset][entity]` 2,028/9; focused worker cache case 150/1. Leak detection disabled; exact-head CI pending. |
| `3a048f888bb39ce43c456824d934aeaafbe1eea6` / `9c57e4383d0b63e44d49cca897e78b8597cb554a` — pushed | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 3/9 (33.3%) | 0/12 (0.0%) | 3/9 (33.3%) | **6/63 (9.5%)** | No milestone change. Recorded the full S2.a/S2.b implementation SHA and made the remaining-packet register current; no tests run for this documentation-only commit. Reuses the S2 sanitizer evidence recorded for `9c57e4383d0b63e44d49cca897e78b8597cb554a`. |
| `50574a31fbfa8d6f298a70d32bc2d5f3f6042e0e` / `3a048f888bb39ce43c456824d934aeaafbe1eea6` — pushed | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 4/9 (44.4%) | 0/12 (0.0%) | 3/9 (33.3%) | **7/63 (11.1%)** | Completed S2.c and closed gate S2. Scoped e447 ASan/UBSan overlay target build passed; `[RS_Spline]` 1,311/37 and `[curve-offset][d1][persistence][r12]` 2,919/7 passed. Exact 32,767 accepted, 32,768 refused, discontinuous R12 refused; existing destination preserved after staging an earlier LINE. Commit body records full 7/63 progress line; leak detection disabled; exact-head CI pending. |
| `937da96cb0141ff23083f1d9257c085c656606cc` / `50574a31fbfa8d6f298a70d32bc2d5f3f6042e0e` — pushed | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 4/9 (44.4%) | 0/12 (0.0%) | 3/9 (33.3%) | **7/63 (11.1%)** | No milestone change. Reconciled the pushed S2.c SHA, refreshed completed/remaining packet lists, and sharpened the S1.b commit plan. Documentation-only commit; `git diff --check` passed; no tests run. |
| `b6b88402b23ec23415af3725584433632aaf0ac5` / `937da96cb0141ff23083f1d9257c085c656606cc` — pushed | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 4/9 (44.4%) | 0/12 (0.0%) | 3/9 (33.3%) | **7/63 (11.1%)** | No milestone change. Added current-code `setKnot` findings and sharpened the S1.b implementation packet; plan checks passed, no tests run. |
| `f3685807a6c1a0bf8128185311f7556a41f081f5` / `b6b88402b23ec23415af3725584433632aaf0ac5` — pushed | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 5/9 (55.6%) | 0/12 (0.0%) | 3/9 (33.3%) | **8/63 (12.7%)** | S1.b completed. Release and scoped ASan/UBSan overlay target builds passed `[RS_Spline]` (4,027/43) and `[curve-offset][d1][persistence][r12]` (2,919/7); leak detection disabled. Commit body includes the full progress line. GitHub confirmed PR #3193 open/draft/mergeable at this SHA against base `47c51369c0aa9debbb0e3ebed14825c8395fd8fd`; exact-head CI pending. |
| `0459bcbbe78c6c6eec7e1b73bd9864efd8012d0d` / `f3685807a6c1a0bf8128185311f7556a41f081f5` — pushed plan update | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 5/9 (55.6%) | 0/12 (0.0%) | 3/9 (33.3%) | **8/63 (12.7%)** | No milestone change. Updated the S1.b behavior/evidence and detailed the S1.c characterization, codec and format-acceptance work. Commit body records the full unchanged-progress line. |
| `2c473f282e3f45369941184169650495e4fecbd1` / `0459bcbbe78c6c6eec7e1b73bd9864efd8012d0d` — local at creation; now pushed | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 5/9 (55.6%) | 0/12 (0.0%) | 3/9 (33.3%) | **8/63 (12.7%)** | No milestone change. Plan-only commit: reconciled the fetched entry head, recorded the full progress-after-each-commit rule and expanded S1.c implementation and evidence requirements. Commit body reports unchanged progress; no tests run. |
| `e75b638fac6ced6e014903be2adbc69e78fa6a52` / `2c473f282e3f45369941184169650495e4fecbd1` — local at creation; now pushed | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 5/9 (55.6%) | 0/12 (0.0%) | 3/9 (33.3%) | **8/63 (12.7%)** | No milestone change. Added rational-weight capture and the edited wrapped-spline save/reopen characterization. On source tree `ac902bcf59094e313444aadc9fbdf95f95a31fac`, `./librecad_tests '[knot-edit]' --reporter compact --durations yes` produced 1 case / 815 assertions: 801 passed, 14 failed for the edited noncanonical tail. Reopen changed controls 8→11, knots 12→15, weights 8→11, bounds and child count; max sampled locus distance was 1.10290643633691654. Export SHA-256 `cbe0d20b5a8a4d2aa0576060283d5f8634dd8bb57eff3f911442a93b55437fbb`; baseline log SHA-256 `820911e8f3f50b9e9397eb96f3c68d1eabfc8c0dd8814483513a74f7ee7e99d2`, at `/private/tmp/offset-3193-s1c-baseline-2c473f282.log`. Expected pre-fix failure; commit body records unchanged progress. |
| `90af4cee21523fdcfaf0e5edc8adb48035b5d131` / `e75b638fac6ced6e014903be2adbc69e78fa6a52` — local at creation; now pushed | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 5/9 (55.6%) | 0/12 (0.0%) | 3/9 (33.3%) | **8/63 (12.7%)** | No milestone change. Added the reserved `LIBRECAD_SPLINE_RAW_NET` version-1 reader/writer marker and edited DXF/DWG persistence matrix. Exact-commit Release passed `[knot-edit]` (5,819 assertions), marker controls (52), periodic round trips (8,104), broader spline round trips (14,302), `[RS_Spline]` (4,027), and R12 requalification (2,919). Exact-commit ASan/UBSan passed periodic (8,104), marker controls (52), and R12 (2,919); leak detection was disabled. Output manifest SHA-256 `4bf62271619a093a07c94a1747d5155d8dc2ea9422b13262b617199a2cf586a5`. Commit body reports unchanged progress; S1.c is credited only in the following plan-bearing commit after these exact-tree results are reconciled. |
| `8dc43d53c16ffd8b96b3b18f930127d27ddba490` / `90af4cee21523fdcfaf0e5edc8adb48035b5d131` — pushed plan update | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 6/9 (66.7%) | 0/12 (0.0%) | 3/9 (33.3%) | **9/63 (14.3%)** | Changed S1.c; no other milestone changed. Recorded exact-SHA Release and scoped ASan/UBSan results for `90af4cee21523fdcfaf0e5edc8adb48035b5d131`, updated the current-code behavior and evidence, and removed completed S1.c from remaining-work packets. Six Release selections passed (5,819; 52; 8,104; 14,302; 4,027; 2,919 assertions); three scoped sanitizer selections passed (8,104; 52; 2,919 assertions; leak detection disabled). `git diff --check` passed; no tests rerun for the plan-only commit. GitHub confirmed PR #3193 open/draft and mergeable at this SHA against base `47c51369c0aa9debbb0e3ebed14825c8395fd8fd`. |
| `921f8fe482356b4f59a88ba0405a6b1005c058f6` / `8dc43d53c16ffd8b96b3b18f930127d27ddba490` — pushed plan update | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 6/9 (66.7%) | 0/12 (0.0%) | 3/9 (33.3%) | **9/63 (14.3%)** | No milestone change. Recorded the full SHA and pushed state for the S1.c closeout snapshot, reconciled the prior local commits as published ancestors, and recorded PR base/head status. `git diff --check` passed; documentation-only, no tests rerun. Commit body reports all percentages unchanged. |
| `cf5595604a383064891c494ff8fa817b51d3b82d` / `921f8fe482356b4f59a88ba0405a6b1005c058f6` — pushed S3 packet entry | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 6/9 (66.7%) | 0/12 (0.0%) | 3/9 (33.3%) | **9/63 (14.3%)** | No milestone change. Refreshed the S3 packet entry and per-commit progress procedure; `git diff --check` passed, documentation-only, no tests rerun. This is the pre-mirror implementation source SHA for the S3.a baseline below. |
| `2199a1ecc3585121be9855e4bf7a924307aa3644` / `cf5595604a383064891c494ff8fa817b51d3b82d` — pushed implementation | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 7/9 (77.8%) | 0/12 (0.0%) | 3/9 (33.3%) | **10/63 (15.9%)** | Commit-body snapshot credited S3.a and left S3.b pending exact-SHA qualification. The later Release and scoped ASan/UBSan runs recorded below pass on this exact SHA; a later plan update credited S3.b, raising cumulative evidence to 11/63 (17.5%). |
| `65e78bd2dae0a316b8da88b68c1e129e4b0e1f4e` / `8b313d7e1ed0113c2351b9767461921bf8fcd07b` — pushed test | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 8/9 (88.9%) | 0/12 (0.0%) | 3/9 (33.3%) | **11/63 (17.5%)** | No milestone change: added `[RS_Spline][mirror][wrapped]` for canonical wrapped and retained-source-flag spline reflection. Exact-commit Release and scoped ASan/UBSan `[RS_Spline]` each passed 5,240 assertions in 45 cases; the focused Release selection passed 1,208 assertions in one case. Logs: `/private/tmp/offset3193-s3c-rs-spline-release-65e78bd.log` (SHA-256 `548a31ffe7ca00ce7c85b2e4beff16bda8b1b2a486da54b03433fb48bb8bd971`) and `/private/tmp/offset3193-s3c-rs-spline-asan-65e78bd.log` (SHA-256 `a16040531051ff8c128c1d6c06ce21f28dcf2c25ad7c3685e09926dfd32e08fe`). The original bounded CI did not compile or select this mirror case; subsequent commits wire the focused target and qualify it on the current candidate. |
| `e5ccdff5b23a1ab4f97d016f9ac0ff884df389fd` / `65e78bd2dae0a316b8da88b68c1e129e4b0e1f4e` — pushed plan update | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 8/9 (88.9%) | 0/12 (0.0%) | 3/9 (33.3%) | **11/63 (17.5%)** | No milestone change. Split S3.c into the focused runner/CI wiring commit and exact-SHA qualification/closeout commit; identified current CMake and CI gaps, supported platform matrix and Pixi scope. `git diff --check` passed; documentation-only; no tests rerun. Immutable body: changed/reopened IDs none; §1 0/9, §2.1 0/9, §2.2 0/9, §2.3 0/6, §2 total 0/24, §3 8/9, §4 0/12, §5 3/9, overall 11/63 (17.5%), gates 3/21 (14.3%). |
| `ad9ec0b749b8710261a7057e6f481c50f6eb0363` / `e5ccdff5b23a1ab4f97d016f9ac0ff884df389fd` — pushed CI wiring | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 8/9 (88.9%) | 0/12 (0.0%) | 3/9 (33.3%) | **11/63 (17.5%)** | No milestone change. Added `librecad_spline_mirror_tests` from `rs_spline_tests.cpp`, registered `[RS_Spline][mirror][wrapped]` with CTest, and added the target to the Ubuntu and shared Windows target lists. Pre-commit Release configure/build succeeded; `ctest -N` found one matching test and `ctest --output-on-failure -R '^librecad_spline_mirror_tests$'` passed 1/1. Workflow run `46824869155` failed on Windows ARM64 before CTest because the target list named nonexistent `librecad_offset_geometry_timeout_tests`; the follow-up fix is `1de9992f8f49cd7cfb49bbbeb02d0c16499a9a32`. Immutable body snapshot: changed/reopened IDs none; §1 0/9, §2.1 0/9, §2.2 0/9, §2.3 0/6, §2 total 0/24, §3 8/9, §4 0/12, §5 3/9, overall 11/63 (17.5%), gates 3/21. |
| `1de9992f8f49cd7cfb49bbbeb02d0c16499a9a32` / `ad9ec0b749b8710261a7057e6f481c50f6eb0363` — pushed CI correction | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 8/9 (88.9%) | 0/12 (0.0%) | 3/9 (33.3%) | **11/63 (17.5%)** | No milestone change. Corrected the Windows target to `librecad_offset_worker_geometry_timeout_tests`. Immutable commit body records no tests rerun for the workflow-only correction and the prior Windows ARM64 failure. Subsequent exact-SHA local qualification on `1de9992f8f49cd7cfb49bbbeb02d0c16499a9a32`: focused Release 1,208 assertions/1 case, full Release `[RS_Spline]` 5,240/45, focused ASan/UBSan 1,208/1 and full ASan/UBSan `[RS_Spline]` 5,240/45. Log SHA-256 values: focused Release `02c353c5a6d0a41ff2e668177697fcde7f3e4a695ff5ef7b69183fa420442fa8`; full Release `34cfe1f2ff493f15978d23a24ed992d06ffb80195792d8c9ad203869e9ed1811`; focused sanitizer `9b327a7669c790e0a5e11da3c0ecaaf805ff8a5beee665fced0343f4d3b56d40`; full sanitizer `381fefd55924bfc9d32abb95ae8ee334b92c010af4ccbc11be125fc9a26dc29a`. PR workflow run `46825689576`: Ubuntu job `143270074907` succeeded, including bounded CTest; Windows x64 job `143270075236` and ARM64 job `143270075264` have completed the build step and remain in the bounded CTest step as of this plan snapshot. That run was superseded before those checks finished; the successful current-head CTest receipts are in the following `e57cd4e` ledger row. Immutable body snapshot: changed/reopened IDs none; §1 0/9, §2.1 0/9, §2.2 0/9, §2.3 0/6, §2 total 0/24, §3 8/9, §4 0/12, §5 3/9, overall 11/63 (17.5%), gates 3/21 (14.3%). |
| `e57cd4ea947fbcf0da830d26ea7f7877911b236b` / `1de9992f8f49cd7cfb49bbbeb02d0c16499a9a32` — pushed plan update | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 8/9 (88.9%) | 0/12 (0.0%) | 3/9 (33.3%) | **11/63 (17.5%)** | No milestone change in this immutable plan-only commit; its commit body snapshot remained §1 0/9, §2.1 0/9, §2.2 0/9, §2.3 0/6, §2 total 0/24, §3 8/9, §4 0/12, §5 3/9, overall 11/63 (17.5%), gates 3/21 (14.3%). The workflow triggered on this source-equivalent head, run `46835705029`, later passed the mirror CTest on Ubuntu job `143303575559` (test 51/60, 0.02 sec) and Windows ARM64 job `143303575586` (test 51/59, 0.06 sec); the Windows x64 job `143303575275` reports its bounded CTest step successful. The x64 job was still in unrelated relocated-worker verification when this evidence was recorded. This follow-up plan commit credits S3.c only for the successful CTest matrix; documentation-only, no tests rerun. |
| `6233727c63647635a803cd638f2208709d5c66f3` / `0d01c4c4ad003cebdd96849ab38f87240f8dd4fd` — pushed implementation | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 9/9 (100.0%) | 0/12 (0.0%) | 3/9 (33.3%) | **12/63 (19.0%)** | No milestone change. Added the tracked cache witness and staged import regression; C2.a fixture preparation is now complete and removed from active work, while policy-specific outcomes remain open. Exact-SHA Release target `librecad_offset_hostilefile_tests` built; `QT_QPA_PLATFORM=offscreen ./librecad_offset_hostilefile_tests "[lc-offsetcurve][import-session][typed-source][cache-witness]" --reporter compact` passed 1 case / 1,143 assertions. The test asserts fixture identity, one captured and resolved carrier per supported source kind, and bit-for-bit preservation for each resolution path exercised. It leaves the admit/downgrade split platform-dependent. Commit body records unchanged 12/63 progress. |
| `a633902a3aa4256c1528f70d025f3e6cda366c6b` / `041f9953b1df2bdbceb21c07eefe1f239a0ce6af` — pushed implementation | 0/9 (0.0%) | 0/9 (0.0%) | 0/9 (0.0%) | 0/6 (0.0%) | 0/24 (0.0%) | 9/9 (100.0%) | 0/12 (0.0%) | 3/9 (33.3%) | **12/63 (19.0%)** | Immutable commit-body snapshot: no milestone change pending exact-SHA checks. Added the tracked mixed quadratic input, independent homogeneous de Boor evaluator, focused Release target, full-suite source registration and bounded CTest registration. On exact SHA `a633902a3aa4256c1528f70d025f3e6cda366c6b`, `cmake --build /private/tmp/offset-3193-s1c-release --target librecad_fit_source_characterization_tests -j 4` succeeded; `QT_QPA_PLATFORM=offscreen ./librecad_fit_source_characterization_tests "[dxf][filter][spline][fit-points][mixed-control-fit][characterization]" --reporter compact` passed 1 case / 1,032 assertions; `ctest --test-dir /private/tmp/offset-3193-s1c-release --output-on-failure -R '^librecad_fit_source_characterization_tests$'` passed 1/1 in 0.20 s. The following plan snapshot credits A2.a after these results. |
| `ae610506ed1c64364d7f107086503b78bb78309e` / `a633902a3aa4256c1528f70d025f3e6cda366c6b` — pushed plan update | 0/9 (0.0%) | 1/9 (11.1%) | 0/9 (0.0%) | 0/6 (0.0%) | 1/24 (4.2%) | 9/9 (100.0%) | 0/12 (0.0%) | 3/9 (33.3%) | **13/63 (20.6%)** | Completed A2.a after exact-SHA evidence on `a633902a3aa4256c1528f70d025f3e6cda366c6b`: Release target build passed; focused Catch2 selection passed 1 case / 1,032 assertions; bounded CTest passed 1/1 in 0.20 s. Updated the tracked-fixture details, field and sample baseline, current-code anchors, next A2.b regression and implementation sequence, checklist and progress arithmetic; removed completed A2.a preparation from active work. Documentation commit `ae610506ed1c64364d7f107086503b78bb78309e` (parent `a633902a3aa4256c1528f70d025f3e6cda366c6b`) was published to `origin/codex/offset-2961-native-worker`; no tests rerun. Immutable commit-body snapshot: completed `{A2.a}`, reopened `{}`, unchanged all others; §1 0/9, §2.1 1/9, §2.2 0/9, §2.3 0/6, §2 total 1/24, §3 9/9, §4 0/12, §5 3/9, overall 13/63 (20.6%), closed gates 4/21 (19.0%). |
| `80d101c30763112fb7462d0f96d38addef0e2a63` / `ff9f59970464301eb9c325ed029b4e6ec6c21bfc` — pushed implementation | 0/9 (0.0%) | 1/9 (11.1%) | 0/9 (0.0%) | 0/6 (0.0%) | 1/24 (4.2%) | 9/9 (100.0%) | 0/12 (0.0%) | 3/9 (33.3%) | **13/63 (20.6%)** | Immutable commit-body snapshot: A2.a remains credited; A1.a and A2.b are implemented but pending exact-SHA qualification, so no milestone credit yet. On exact SHA `80d101c30763112fb7462d0f96d38addef0e2a63`, the Release target `librecad_fit_source_characterization_tests` built; the focused selection `[dxf][filter][spline][fit-points][mixed-control-fit][characterization]` passed 1 case / 2,071 assertions; `ctest --test-dir /private/tmp/offset-3193-s1c-release --output-on-failure -R '^librecad_fit_source_characterization_tests$'` passed 1/1 in 0.12 s. `librecad_tests` built and `[dxf][fit-points]` passed 14 cases / 52,054 assertions. Added raw control-net authority for mixed control/fit input, bounded fit-list preservation on unchanged DXF, and checks for net, knots, effective weights, fit points/tolerance, layer, pen and 1,001 independent parameter samples before/after production-reader reopen. `80d101c30763112fb7462d0f96d38addef0e2a63` (parent `ff9f59970464301eb9c325ed029b4e6ec6c21bfc`) was pushed to `origin/codex/offset-2961-native-worker`. The following plan snapshot credits A1.a and A2.b after these results. |
| `da0fde9d007bbe2724ca8b624d30b1ec208e218a` / `92533b084d391b929eb2c880abea0db5595f53b7` — pushed implementation | 0/9 (0.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 0/12 (0.0%) | 3/9 (33.3%) | **15/63 (23.8%)** | No milestone change. Exact-SHA Release build of `librecad_fit_source_characterization_tests` and `librecad_tests` passed. Focused mixed-fit characterization passed 2 cases / 2,349 assertions; bounded CTest passed 1/1 in 0.13 s; adjacent `[RS_Spline],[dxf][fit-points],[dxf][filter][spline][xdata][roundtrip]` passed 61 cases / 57,624 assertions. This adds complete-field source binding, supported edit invalidation, stale fit-list suppression and raw-net reopen coverage; A2.c remains open. Pushed to `origin/codex/offset-2961-native-worker`. |
| `bf942592be1d327e58360cee2e3b0152c86db4df` / `da0fde9d007bbe2724ca8b624d30b1ec208e218a` — pushed test | 0/9 (0.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 0/12 (0.0%) | 3/9 (33.3%) | **15/63 (23.8%)** | No milestone change. Exact-SHA Release focused target and `librecad_tests` builds passed; focused mixed-fit characterization passed 2 cases / 2,364 assertions; bounded CTest passed 1/1 in 0.12 s; adjacent `[RS_Spline],[dxf][fit-points],[dxf][filter][spline][xdata][roundtrip]` passed 61 cases / 57,639 assertions. Added current fit-binding checks for rotate, scale, shear, mirror and direction reversal, plus stale clone and subsequent-move checks. Packet 6 sub-plan remains 1/6 (16.7%). Pushed to `origin/codex/offset-2961-native-worker`. |
| `8160c61604ccdaa6da56a07e53127d0be30bab10` / `bf942592be1d327e58360cee2e3b0152c86db4df` — pushed plan update | 0/9 (0.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 0/12 (0.0%) | 3/9 (33.3%) | **15/63 (23.8%)** | No milestone change. Recorded the transform/clone exact-SHA receipts and retained A2.c at 0/1; removed completed packet 6 step 6.1 from the active steps while preserving its 1/6 subplan credit. Documentation-only; `git diff --check` passed; no tests rerun. Immutable body snapshot: packets 1–20 all 0.0%; only then-defined subplan counter packet 6=1/6 (16.7%). |
| `409a248cc21146778ac1cf1b51c62ee2f74d3ca0` / `8160c61604ccdaa6da56a07e53127d0be30bab10` — pushed plan update | 0/9 (0.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 0/12 (0.0%) | 3/9 (33.3%) | **15/63 (23.8%)** | No milestone change. Added commit-sized subplans for packets 1–20 and reconciled packet 9 substeps 9.1–9.2 against the exact-SHA Release binding tests; E2.a remains open. Documentation-only; `git diff --check` passed; no tests rerun. Immutable body snapshot: all packet milestones 0.0%; subplans 6=1/6 (16.7%), 9=2/3 (66.7%), all others 0.0%. |
| `450699677690ca885363f5d2670d85ac298f4f13` / `409a248cc21146778ac1cf1b51c62ee2f74d3ca0` — pushed plan/artifact update | 0/9 (0.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **16/63 (25.4%)** | Completed U1.a only. Preserved 13 separate observations, the historical source pin, available copied receipts and hash manifests. Source/copy checksum verification passed; no tests run. Immutable body snapshot: packet milestones all 0.0%; subplans 6=1/6 (16.7%), 9=2/3 (66.7%), 15=1/3 (33.3%), all others 0.0%. |
| `4429aafb5a999757a341c6c7f85e788928198580` / `450699677690ca885363f5d2670d85ac298f4f13` — pushed plan update | 0/9 (0.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **16/63 (25.4%)** | No milestone change. Split U1.b into 13 individually dispositionable observations and U1.c into Release, sanitizer and unpinned-inventory evidence. Packet 15 is 1/17 (5.9%); packet milestones remain 15=0/2. Subplan vector: 6=1/6, 9=2/3, 15=1/17, others 0. `git diff --check` passed; documentation-only; no tests rerun. |
| `f6060a44b622db40db0aabac38cf13947684293f` / `4429aafb5a999757a341c6c7f85e788928198580` — pushed plan update | 0/9 (0.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **16/63 (25.4%)** | No milestone or subplan change. Added packet 15 commit slices and current-code action anchors. Full commit-body snapshot: packet milestones unchanged; subplans 6=1/6, 9=2/3, 15=1/17; all other subplans 0. `git diff --check` passed; no tests rerun. |
| `ce4dce797563d2ac85d2c1f67938de2fbb247c58` / `f6060a44b622db40db0aabac38cf13947684293f` — pushed plan update | 0/9 (0.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **16/63 (25.4%)** | No milestone or subplan change. Added a commit-ready work card and recorded isolated M-12/M-13 Release passes as scratch-only comparison evidence. Full commit-body snapshot: packet milestones unchanged; subplans 6=1/6, 9=2/3, 15=1/17; all other subplans 0. `git diff --check` passed; no tests rerun. |
| `29ae5ad562fe50fd4b6d694092f6da2e126054bb` / `ce4dce797563d2ac85d2c1f67938de2fbb247c58` — pushed evidence/plan update | 0/9 (0.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **16/63 (25.4%)** | No milestone or subplan change. Added exact-SHA isolated M-12/M-13 Release receipts and refreshed the packet 15 checkpoint. Source/copy and tracked-artifact checksums passed; `git diff --check` passed; no tests rerun in the commit. Commit-body snapshot vectors stayed unchanged: packet 15 subplan 1/17 and milestone 0/2. |
| `8bec3422d5fff15b55a11ae57dc97fe35d66a90b` / `29ae5ad562fe50fd4b6d694092f6da2e126054bb` — pushed plan/evidence update | 0/9 (0.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **16/63 (25.4%)** | No milestone or subplan change. Added the progress closeout procedure/work card and retained the exact ordered M-12 current-candidate Release replay: 13/13 cases, 32,761 assertions, 188.701 s, exact test/worker hashes and lossless gzip log. Checksum and diff checks passed; the replay itself passed before this commit, so no tests rerun in the commit. Packet 15 remains 1/17 and 0/2. |
| `8d85b5c5d0f6671f641e943434dbd3c5034003f8` / `8bec3422d5fff15b55a11ae57dc97fe35d66a90b` — pushed comparison/evidence update | 0/9 (0.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **16/63 (25.4%)** | No milestone or subplan change. Recorded the exact historical/current M-12 selector, seed and row match, differing outcomes, and unavailable historical binary/build/platform/environment identities. This comparison does not attribute or disposition M-12. Checksum and `git diff --check` passed; documentation/evidence-only, no tests rerun; packet 15 remains 1/17 and 0/2. |
| `06681eab23281f367d619c2f475f972b2dfcf61e` / `7dc40a3e1588c10fb6267c8b39c88f123b3eaee6` — pushed implementation | 3/9 (33.3%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **19/63 (30.2%)** | Immutable body credited only C1.a–C1.c and packet subplans 1.1–1.3; C2.a/C3.a were pending exact-SHA verification. Post-commit Release on this exact SHA passed `./librecad_offset_worker_kernel_tests "offset worker op8 admits only canonical caches with bounded control-point drift" --reporter compact` (115 assertions), `./librecad_offset_worker_kernel_tests "spline and fit-point caches promote on both signed offset sides" --reporter compact` (150), and `QT_QPA_PLATFORM=offscreen ./librecad_offset_hostilefile_tests "[lc-offsetcurve][import-session][typed-source][cache-witness]" --reporter compact` (863; all nine native). This later evidence completes C2.a and C3.a; cumulative closeout is 21/63 (33.3%), 5/21 gates (23.8%), packet milestones 1=4/4 and 3=1/2, subplans 1=4/4 and 3=1/2. Exact-head Actions run `46921803878` had three jobs queued at this plan snapshot. |
| `bc59dd3fabda248a410ae78e1b2efbfd08f534cd` / `bd83489c6ef88b5027f809d464df0a79a9fa2b61` — pushed implementation | 5/9 (55.6%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **21/63 (33.3%)** | Gates 5/21 (23.8%); Immutable commit-body snapshot: changed milestones none; changed subplans none; C2.b pending exact-SHA run. The body records a pre-commit Release pass of the transformed/fractional selection (50 assertions). Post-commit exact-SHA Release on this commit later passed that selection (50 assertions) and the existing boundary/high-origin selection (115 assertions), completing C2.b and subplan 2.1 in the next plan snapshot. |
| `7bde1c5811cfa4cc5be813e5e81f8a84992a1521` / `78fcf77823427dd478ed6c6367e33a4fc5ccae99` — pushed plan update | 6/9 (66.7%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **22/63 (34.9%)** | Gates 5/21 (23.8%); No milestone or subplan change. Recorded exact-SHA `78fcf778` negative/fallback evidence and reconciled the live cache head; `git diff --check` passed; documentation-only, no tests rerun. Full progress vectors unchanged. |
| `78fcf77823427dd478ed6c6367e33a4fc5ccae99` / `bc59dd3fabda248a410ae78e1b2efbfd08f534cd` — pushed implementation | 6/9 (66.7%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **22/63 (34.9%)** | Gates 5/21 (23.8%); Immutable commit-body snapshot: changed milestones none; changed subplans none; C2.c remains open pending exact-SHA qualification. Exact-SHA Release selections pass: reordered controls, invalid weight and truncated knots refuse while non-finite request coordinates fail preflight (72 assertions); periodic seam one-ULP XY drift is admitted (158); staged fallback preserves original controls/knots after cache refusal (179); malformed-schema/raw-carrier fallback preserves them (146). Full progress vectors are unchanged from the preceding plan snapshot; no C2.c or subplan 2.2 credit. |
| `c3848c0cc3536e65d581266b980952df4964b96b` / `7bde1c5811cfa4cc5be813e5e81f8a84992a1521` — pushed implementation | 6/9 (66.7%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **22/63 (34.9%)** | Gates 5/21 (23.8%); Immutable commit-body snapshot: changed milestones none; changed subplans none; exact-SHA matrix pending. Added zero-size-scale exact-only and repeated-knot topology refusal cases. After commit, Release on this exact SHA passed all eight cache selections: bounded boundary (115), transformed/fractional (50), reordered/malformed/non-finite refusal (72), zero-scale (286), repeated-knot (33), periodic seam (158), staged fallback preservation (179), and malformed schema/raw carrier fallback (146): 1,039 assertions total. The following plan snapshot credits C2.c and packet subplan 2.2. |
| `6e4fb13b22948c5a3e56c85a7956a43fd548b01c` / `c3848c0cc3536e65d581266b980952df4964b96b` — pushed plan update | 7/9 (77.8%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **23/63 (36.5%)** | Gates 6/21 (28.6%); Immutable body snapshot changed `{C2.c}` and subplan `{2.2}`. Reconciled the zero-scale/repeated-knot matrix and removed completed cache packets from active work; `git diff --check` passed. Exact-head Actions at run `46930506219` (Pixi) and `46930506267` (DWG/DXF) were in progress at this snapshot. Later exact-SHA Release on this commit passes the C3.b request/result/client and file-format matrix recorded in the following plan snapshot. |
| `72b1ef6cd6a9c121fac7a8cf1dc0c3f84b7a5fbe` / `6e4fb13b22948c5a3e56c85a7956a43fd548b01c` — pushed implementation | 8/9 (88.9%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **24/63 (38.1%)** | No closeout milestone change; completed packet subplan 4.1 only. The macOS arm64 fixture writer regenerated the tracked R2018 file byte-for-byte (SHA `435d451cb2006b5584bee9df157cf90fe41553b2b9b9a36f7c3dbd3f68834d22`); exact-SHA Release `[lc-offsetcurve][c3c][platform-fixture]` passed 163 assertions. Follow-up workflow run `46933379491` failed Linux CTest at test 52 because this newly registered target was absent from the bounded workflow build list, so C3.c never ran and no Linux receipt was produced; Windows jobs were cancelled when the build-list repair was pushed. The corrected exact-head rerun is required. Commit body records 6/21 closed gates, packet 4=0/1 and subplan 4=1/3; all other progress vectors are unchanged. |
| `08e759ebfa5c39f0a836821dd0ee645f47412174` / `72b1ef6cd6a9c121fac7a8cf1dc0c3f84b7a5fbe` — pushed workflow repair | 8/9 (88.9%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **24/63 (38.1%)** | No milestone or subplan change in the immutable commit body. Its exact-head run `46938343567` later passed the Linux C3.c selector (163 assertions; validated artifact and receipt listed under subplan 4.2), but Windows ARM64 failed characterization test #52 because checkout converted the pinned fixture to CRLF (486 bytes instead of 386; 293/294 assertions passed); Windows x64 was still running when the portability repair was prepared. The following candidate marks this DXF `-text`, invalidating exact-SHA subplan 4.2 credit until Linux is rerun on the corrected SHA. |
| `46db3fe19d96276b9474eed9abade60f4014c35e` / `08e759ebfa5c39f0a836821dd0ee645f47412174` — pushed fixture portability fix and plan update | 8/9 (88.9%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **24/63 (38.1%)** | Immutable body snapshot reopened subplan 4.2 and retained 6/21 gates. Exact-head run `46960962959` later passes the complete Linux job, including C3.c (163 assertions), artifact retention and relocated-worker installation. Receipt validates candidate `46db3fe19d96276b9474eed9abade60f4014c35e`, 19,781-byte input SHA `435d451cb2006b5584bee9df157cf90fe41553b2b9b9a36f7c3dbd3f68834d22`, cache fingerprint `7a35cffa0c8578d7`, and native editable restore/undo/redo states. Windows x64 bounded CTest passes 60/60 and all four trim profiles pass, but its explicit C3.c selector fails the two input-byte guards: it reads 23,087 bytes instead of 19,781 and the input hash differs. Root cause: the C3.c input is `testdata/offsetcurve_cache_repro/offset-ellipse-source-action-r2018.dxf`; the `-text` rule in this commit applies to a separate mixed-fit fixture under `offsetcurve_fit_repro`. Windows ARM64 bounded CTest passes (including the separately pinned 386-byte mixed-fit fixture) and profiles 19/44/1079 pass (1,310 assertions; test binary SHA-256 `2bbf3938e322ab1cb2c130963383094137a9b7d0f856fa23c04c71a5d5d4de39`; artifact digest `fa832e8006dd307771d6e892eb4af26e0d06052488d97c8d56ebacab9e0a687e`), but ARM64 did not run the C3.c selector. The next candidate adds `-text` to the C3.c fixture path and reopens Linux exact-head subplan 4.2 until a receipt is retained on that candidate. `git diff --check`, `git check-attr`, fixture size and SHA checks passed before commit; no tests rerun in the commit. |
| `83602ce0ff7b302721476cc10aaa348286b4a0e1` / `46db3fe19d96276b9474eed9abade60f4014c35e` — pushed fixture portability fix | 8/9 (88.9%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **24/63 (38.1%)** | Gates 6/21 (28.6%); Immutable commit-body snapshot: changed milestones none; subplan 4.2 reopened at 1/3; all other vectors unchanged. Added `-text` to the actual C3.c fixture path. Post-commit exact-head workflow `46987634920`: Linux job `143845617342` completed successfully; the Windows x64 C3.c selector and artifact-retention steps in job `143845617308` passed 163 assertions and retained a validated artifact/receipt for the same pinned input, fingerprint, attributes, native-editable states and output hashes. The x64 job's separate relocated-worker matrix is still in progress. Linux artifact `15666023234`, digest `sha256:4a6a05add70aaaf86ed7fe7af14e653e1c2ba104010fd99ecb988a4f748d836b`; x64 artifact `15672291434`, digest `sha256:feba5a36a02c0234aeaa155b88f1989fbaf1d5777881ed85f5108619e72f8ec7`. Pixi run `46987634932` passes all five platforms. The following plan snapshot credits C3.c, restores subplan 4.2 and completes 4.3; plan-only, no tests rerun. |
| `d7153f6f9052f488504f08f7051d195fc4d76268` / `e42a71d2064ac535a82028d5e61aa83a1bcb72cc` — rebased onto current master | 9/9 (100.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **25/63 (39.7%)** | Gates 7/21 (33.3%); Rebase replay retained the prior commit body and its 25/63 C3.c-complete snapshot, but moved the candidate onto current master `fde79cbfb67fe4f031d6dc9f4e9f07065a6bd975`; exact-head C3.c evidence from `83602ce0ff7b302721476cc10aaa348286b4a0e1` is historical and the following plan snapshot reopens C3.c plus subplans 4.2/4.3. Range-diff matched all 4,822 non-merge patches: 72 SHAs rewritten patch-identically, 4,750 SHAs unchanged, no patch changes/additions/drops; all 15 merges retained, 14 unchanged and one recreated. Conflicts in two workflows and document storage were resolved to preserve both feature and master behavior. GitHub confirms open/draft/mergeable; exact-head workflows 47012859554, 47012859623, 47012859630, 47012859714 and 47012859724 are queued or in progress. No tests run during the rebase; `git diff --check` passed. |
| `c7298aa72ed09d2f2e9f647b9728f2400977c362` / `d7153f6f9052f488504f08f7051d195fc4d76268` — pushed post-rebase plan snapshot | 9/9 (100.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **24/63 (38.1%)** | Gates 6/21 (28.6%); Immutable commit-body snapshot: C3.c remained reopened after rebase; all packet and subplan vectors were recorded in the commit body. The exact-head DWG/DXF run `47016297775` subsequently passed the Linux and Windows x64 C3.c selectors and retained receipts; this follow-up plan update reconciles those outcomes. Plan-only; `git diff --check` passed; no tests rerun in the commit. |
| `5dcfbf782b9fe3782925b06a04ed805f2a5644e5` / `c7298aa72ed09d2f2e9f647b9728f2400977c362` — pushed plan update | 9/9 (100.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **25/63 (39.7%)** | Gates 7/21 (33.3%); Immutable commit-body snapshot completed C3.c and subplans 4.2/4.3 on the reported Linux and Windows x64 C3.c receipts; packet 4 is 1/1 and subplan 4 is 3/3. Recorded exact artifacts and hashes, refreshed current closeout state; `git diff --check` passed; no tests rerun in the documentation-only commit. All packet and subplan vectors are recorded in that commit's `Progress after this commit:` body. |
| `1123971c55257b96776589e37104361f16415e62` / `5dcfbf782b9fe3782925b06a04ed805f2a5644e5` — pushed replay evidence and plan update | 9/9 (100.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **25/63 (39.7%)** | Gates 7/21 (33.3%); Immutable commit-body snapshot changed no milestone or subplan. Added exact rebased-tree Release receipts for M-12 isolated row 0, M-12 ordered 13-case replay and M-13 profile 24; pinned test/worker hashes and normalized logs, updated both observation cards and progress ledger, and verified tracked/raw checksums. All replay evidence predates this docs/evidence commit; no progress credit without accepted disposition. Exact-head workflows at the snapshot: DWG/DXF run `47037322282` pending, Text Foundations `47037322211` active, Continuous build `47037322192` pending and Pixi `47037322315` pending. `git diff --cached --check` passed; plan mirror matched. |
| `61743b9a9bcf0101ae8b65ef939b89a68dfee642` / `1123971c55257b96776589e37104361f16415e62` — pushed plan ledger | 9/9 (100.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **25/63 (39.7%)** | Gates 7/21 (33.3%); Immutable commit-body snapshot changed no milestone or subplan. Logged the preceding receipt commit and refreshed current PR-head status. On this head, Text Foundations run `47037520739` passed; DWG/DXF run `47037521230`, Pixi run `47037520613` and Continuous build run `47037520709` remained active. No tests rerun in this plan-only commit; mirror matched and `git diff --check` passed. |
| `2d8259fdc1836744cd40361cce8c5b63d9509620` / `46d7bbf12ec7ed83cd7b94040f64b4079c70dd13` — pushed implementation | 9/9 (100.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **25/63 (39.7%)** | Gates 7/21 (33.3%); No milestone or subplan change. `RS_Spline::setFitPoints` now prepares geometry, fit binding and display children off-entity and publishes only after finite successful interpolation; singular/non-finite candidates preserve live data, bounds and children. The exact-commit Release micro-runner build passed the singular-transaction selector (43 assertions) and `[RS_Spline][fitpoints]` (263); runner SHA-256 `9d4fb91f3586ef07d19d880097c4211ddc781dfae3f5a369570769b5c16bddfe`. This addresses solver-failure atomicity but not A3.a point/work/memory limits, caller-visible fit-only refusal or write-time verification bounds. `git diff --cached --check` passed. Exact-head workflows: Text Foundations run `47041452502` in progress, DWG/DXF `47041452579`, Pixi `47041452631` and Continuous build `47041452694` pending. |
| `a30152f98a3870f3ca6e04d535ea62fb177cd324` / `2d8259fdc1836744cd40361cce8c5b63d9509620` — pushed implementation | 9/9 (100.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **25/63 (39.7%)** | Gates 7/21 (33.3%); Immutable body snapshot changed no milestones or subplans; at commit time packet 5 subplans were 0/3. Added the shared 512-point, 512-row, 262,144-cell, 8 MiB modeled-workspace and 268,435,456-work-unit budget, a status-returning fit API, pre-publication fit-only import refusal and bounded cubic write reconstruction. Release `librecad_lib` build and `git diff --cached --check` passed; no tests ran, so boundary/overflow/file-refusal qualification remains open. GitHub reports PR #3193 open/draft/mergeable at this head against `fde79cbfb67fe4f031d6dc9f4e9f07065a6bd975`; pull-request workflow query returned no runs at the snapshot. |
| `486d9dda55e38c854285971dad3d5e8666023631` / `a30152f98a3870f3ca6e04d535ea62fb177cd324` — pushed plan update | 9/9 (100.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **25/63 (39.7%)** | Gates 7/21 (33.3%); Immutable body changed no milestone, credited subplans `{5.3.1, 5.3.2, 5.3.3}`, expanded packet 5 subplan denominator from 3 to 7, and recorded 3/7 (42.9%); all other subplan counters were unchanged. Reconciled the `a30152f98` implementation, benchmark and PR workflow snapshot, refreshed the code map and remaining acceptance cards. `git diff --check`, mirror comparison and the plan topic scan passed; no tests rerun. GitHub confirms PR #3193 open/draft/mergeable at this SHA; pull-request and push workflow queries returned no runs at the snapshot. |
| `1aaa21dbc9d4fcecdc6293e635e2d52b2c09422f` / `0cbb2264fdbe9eea40b83f8afa0a8463c6856b86` — pushed test | 9/9 (100.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **25/63 (39.7%)** | Gates 7/21 (33.3%); Immutable commit-body snapshot changed no milestones or subplans; packet 5 remained 3/7 (42.9%). Added exact-cap and over-cap atomic-refusal regressions for ordinary and tangent-constrained fit interpolation. Exact-SHA Release target build passed; budget selection passed 1,044 assertions and the full fit-point selection passed 1,308 assertions in 12 cases. Logs and hashes are recorded in the current progress section. GitHub confirms PR #3193 open/draft/mergeable on the current master base; no Actions runs or combined status records were returned for this SHA. |
| `13d1cb79656e6739573f4aba7d35351891359167` / `9b7aab074ed2465bd862a75fae3b53f7d1fa6dc8` — pushed test | 9/9 (100.0%) | 3/9 (33.3%) | 0/9 (0.0%) | 0/6 (0.0%) | 3/24 (12.5%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **25/63 (39.7%)** | Gates 7/21 (33.3%); Immutable commit-body snapshot changed no milestones or subplans; packet 5 remained 4/7 (57.1%). Added the focused DXF/DWG filter microtarget, a bounded CTest entry and Linux/Windows x64 CI build wiring. The commit body records pre-commit Release results with exact-SHA qualification pending. This plan snapshot adds post-commit qualification: Release file selector 74 assertions / 2 cases, CTest 1/1, and the same selector in scoped ASan/UBSan 74 assertions / 2 cases (leak detection disabled). The plan-bearing follow-up credits A3.a and subplan 5.3.5. |
| `fca96c7359f9e08336fd680f4f94f6216249dcc1` / `1a9b116c606dd938b6954b9b3d3d533a103ceb6b` — pushed implementation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Immutable commit-body snapshot changed no milestones or subplans; packet 7 remained 0/3. Solves ordinary fit interpolation in the first-point local frame and atomically rejects non-finite or overflowing input. Exact-SHA Release and scoped ASan/UBSan each pass the 1e16 high-origin oracle (11 assertions), conditioning selection (134 assertions / 4 cases) and full fit-point selection (1,365 assertions / 14 cases); sanitizer leak detection disabled. The plan-bearing follow-up expands packet 7 into smaller units and credits exact-SHA work. GitHub reports PR #3193 open/draft/mergeable; push Pixi run `47053652126` pending, DWG/DXF run `47053651928` cancelled, no pull-request runs and no combined status records at the snapshot. |
| `43fb561d729ba169732bd1b8c63461e11c75e0b3` / `9f9e5d597964589eed60fbcb3c0536cf5fec012d` — pushed implementation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Immutable commit-body snapshot changed no milestones or subplans; packet 7 subplan progress remained 2/6 (33.3%) pending exact-SHA qualification. Removes the drawing-unit collapse threshold, emits a valid constant spline for exactly coincident two-point input, and adds independent degree-clamp and fractional cubic Bezier oracles. Exact-SHA Release and scoped ASan/UBSan both pass 1,405 assertions / 15 fit-point cases and 38 assertions / 1 degree-clamp/degenerate case. Source/test diff SHA-256: `2c27422d826518bc3633353a522c4d80833509222ce21ece6e0ba43b05d0098b`; runner and log hashes are recorded below. The plan-bearing follow-up credits subplan 7.3. GitHub reports exact-head Text Foundations, Pixi, DWG/DXF and Continuous build runs in progress; push Pixi is in progress and push DWG/DXF is cancelled. |
| `00b8719e73c8dc60a724044b744a803da34d2bf5` / `6d0fadbff1a548bbe8c10a252ad12cdfb5748aa2` — implementation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Immutable body snapshot changed no milestones or subplans because exact-SHA evidence was pending; packet 7 remained 3/6 (50.0%). Added the selected 512-point refusal before per-sample tangent checks and exact-boundary/oversized atomicity coverage. Exact-SHA Release build passed; focused boundary selection passed 8 assertions / 1 case, tangent selection 202 / 10, and full `[RS_Spline]` selection 6,433 / 50. Scoped ASan/UBSan boundary selection passed 8 / 1 with leak detection disabled. Source/test diff SHA-256: `a257479a3764b7307eaae71a574fa39a72296acba1a98eaf0fcb1f706fb94c05`. Logs and runner hashes appear in the current verifier receipt. |
| `e163fbe4937e381696b1f672b4236b12857f8969` / `00b8719e73c8dc60a724044b744a803da34d2bf5` — plan update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Credited packet 7.5.1 after exact-SHA Release and scoped ASan/UBSan qualification; no milestone changed. Full section, packet and subplan vectors are in the commit body. Interim CI outcomes are recorded in the current candidate snapshot; final-candidate qualification remains open. |
| `1a9b73b5c2034e9b96d6124d4af03fb4af03724b` / `e163fbe4937e381696b1f672b4236b12857f8969` — plan update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Reconciled the current plan, interim CI and remaining decision, implementation and acceptance work; no milestone or subplan changed. |
| `e72f39dd1f69104b9ff85b15bd6d25fe5dfe1296` / `1a9b73b5c2034e9b96d6124d4af03fb4af03724b` — implementation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Added display-search work preflight and mixed-source transform characterization. Exact-commit Release and scoped ASan/UBSan results are recorded below. These are partial packet 7 and 10 evidence; no milestone or subplan changed. |
| `734f3879b20e721bf82cc71ce615a3f745927fb2` / `e72f39dd1f69104b9ff85b15bd6d25fe5dfe1296` — evidence update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Recorded exact-commit Release and scoped sanitizer evidence for partial packet 7 and 10 work; no progress credit. |
| `0f4749bee120c090a87a55209ec466f851c599f4` / `734f3879b20e721bf82cc71ce615a3f745927fb2` — test and CI update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Added high-origin local transform characterization and CTest coverage; recorded a scratch witness of stale capture rebinding. Exact-commit Release and scoped sanitizer results are below; packet 10 and source-authority outcomes remain open. |
| `b087ff2cff91140be75a9db3e89b837e14c904b5` / `0f4749bee120c090a87a55209ec466f851c599f4` — evidence update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Recorded Release and scoped sanitizer qualification of the high-origin and CTest slice; no milestone or subplan changed. |
| `8f6259529fd35c19df2790338b34385e3ad5f62c` / `b087ff2cff91140be75a9db3e89b837e14c904b5` — callback characterization | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Added a real selection callback witness and documented provenance design constraints. Exact-commit Release and sanitizer results appear below; packet 10.3 remains open. |
| `6114eab63b726db0ecbe31fda84e1a9947a0b467` / `8f6259529fd35c19df2790338b34385e3ad5f62c` — evidence update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Recorded the selection-callback qualification; no milestone or subplan changed. |
| `7d71f42143bb6c5a92db56440cba5bcbbb03dce9` / `6114eab63b726db0ecbe31fda84e1a9947a0b467` — implementation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Corrected typed source/output tangent transport and rejected nonfinite verifier knots. Exact-commit focused checks and the separate all-family watchdog outcome are below; broader packet 7 and 10 acceptance remains open. |
| `8e4a07affce31fdf1aae0939fd464775fde69943` / `51e1b9822dc06171c28ad33d9cc7b17dd82fa19f` — evidence update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Recorded the all-family worker rerun after the default watchdog failure; no milestone or subplan changed. |
| `70e0e0e57f254c87b914f2febbb8dd92faee6917` / `8e4a07affce31fdf1aae0939fd464775fde69943` — implementation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Scaled retained fit tolerance under typed similarities, preflighted array shape and characterized high-origin worker localization. Exact-commit Release and sanitizer receipts are below; broader packets remain open. |
| `12dc3dc930183293f6b4eedeab4ea78961467d24` / `70e0e0e57f254c87b914f2febbb8dd92faee6917` — evidence update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Recorded exact-commit fit tolerance, shape and high-origin checks; no milestone or subplan changed. |
| `fcd7392047fbf43de9079a59d4d86e4cac626c70` / `12dc3dc930183293f6b4eedeab4ea78961467d24` — project metadata | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Listed the internal header in project sources and recorded the original 3× refusal witness. |
| `bf4345e1f3632b0876bd60288b46dde24a508a45` / `fcd7392047fbf43de9079a59d4d86e4cac626c70` — implementation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Outward-rounds the certificate tolerance under exact similarities; exact-commit focused worker and native results are below. Broader transform and provenance gates remain open. |
| `7c8d8633653c28fdb0537c7119d723ecaa919c39` / `bf4345e1f3632b0876bd60288b46dde24a508a45` — evidence update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Recorded exact-commit certificate-tolerance checks; no milestone or subplan changed. |
| `d842a9737498a083c52f86abe064188176e0f9f7` / `7c8d8633653c28fdb0537c7119d723ecaa919c39` — implementation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Preserves stale binding in native staged publication and fit metadata during reversal; added bounded native CI target. Exact-commit checks are below; source capture and broader gates remain open. |
| `096ad1b94b9dad6c54c5fe1290b826142ce42cd1` / `d842a9737498a083c52f86abe064188176e0f9f7` — evidence update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Recorded exact-commit native binding qualification; no milestone or subplan changed. |
| `b3a655e2c4dffbaffc44fc9ad5baa5b60cfa76d1` / `096ad1b94b9dad6c54c5fe1290b826142ce42cd1` — implementation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Guards native wrapped spline staging and corrects the preceding reversal regression. Exact-commit Release and scoped sanitizer results are below; no milestone or subplan changed. |
| `ccaaa4c6e3637fffb2856e6584f35ba7c8768431` / `b3a655e2c4dffbaffc44fc9ad5baa5b60cfa76d1` — evidence and readiness update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Recorded native staging qualification and refreshed the implementation queue and release acceptance; no milestone or subplan changed. |
| `75aeb929198fb9e7e977b1d5f6f2420ea2222f81` / `ccaaa4c6e3637fffb2856e6584f35ba7c8768431` — implementation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Guards general wrapped spline construction and helper calls for mismatched weight arrays; exact-commit checks are below. No milestone or subplan changed. |
| `9ac0a1e8e7f76601f195418b63d74078b0d4bdb2` / `75aeb929198fb9e7e977b1d5f6f2420ea2222f81` — evidence update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Recorded exact-commit wrapped spline qualification; no milestone or subplan changed. |
| `21b33386381f5a93b65f75a98f77b8dde4895162` / `9ac0a1e8e7f76601f195418b63d74078b0d4bdb2` — implementation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Scales spline fit tolerance for uniform XY similarities and prevents stale-fingerprint revival; exact-commit evidence is below. No milestone or subplan changed. |
| `9145c4b49207b9edc5f13e4a09f56c492445e12c` / `21b33386381f5a93b65f75a98f77b8dde4895162` — evidence update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Recorded spline similarity qualification; no milestone or subplan changed. |
| `0cda23086ac5bc1808551a12d3f54b11b83edf02` / `9145c4b49207b9edc5f13e4a09f56c492445e12c` — implementation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Keeps stale binding invalid through transforms and propagates scale refusal through covered staging and action paths; exact-commit checks below. No milestone or subplan changed. |
| `47d2b9f2cc1bee0ec7ef5cfd9c3448850045d2ff` / `0cda23086ac5bc1808551a12d3f54b11b83edf02` — evidence update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Recorded transform refusal qualification; no milestone or subplan changed. |
| `b037e0a882dfb30297a3810e4895a28697829356` / `47d2b9f2cc1bee0ec7ef5cfd9c3448850045d2ff` — implementation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Transports anisotropic fit tolerance and propagates staged scale refusal through covered hatch and paste paths. Exact-commit checks below; no milestone or subplan changed. |
| `3008758050384489102d0d0dc1af0b64433af080` / `b037e0a882dfb30297a3810e4895a28697829356` — evidence update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Recorded hatch and paste qualification; no milestone or subplan changed. |
| `63437be57d190f3f07a2d89d8f81f8677e97e25f` / `3008758050384489102d0d0dc1af0b64433af080` — implementation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Stages INSERT expansion/source edits, defers retired selection domains, and rejects borrowed hatch ancestors before cloning. Exact-commit evidence is below; no milestone or subplan changed. |
| `077ec3e3f877877af9eecb44d565748c7ef28e8f` / `63437be57d190f3f07a2d89d8f81f8677e97e25f` — evidence update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Recorded INSERT staging qualification; no milestone or subplan changed. |
| `0944968d6dfdd648350de31a187e469aed278622` / `077ec3e3f877877af9eecb44d565748c7ef28e8f` — implementation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Stages INSERT copy refresh and guards partial table transfer; qualification and remaining limits are below. No milestone or subplan changed. |
| `4080beb1849481921e717b20e2b5feb34514f0c1` / `0944968d6dfdd648350de31a187e469aed278622` — evidence update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Recorded INSERT copy qualification; no milestone or subplan changed. |
| `dfc564b0d2cf94ed89bdf10161c2fe5745d93dbe` / `4080beb1849481921e717b20e2b5feb34514f0c1` — implementation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Bounds fit verification and stages supported INSERT transfer/cache paths; qualification and remaining limits are below. No milestone or subplan changed. |
| `b7f11cf2dc5cc902e5b2c69d71875e4bad05b221` / `dfc564b0d2cf94ed89bdf10161c2fe5745d93dbe` — evidence update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Recorded fit and INSERT transfer qualification; no milestone or subplan changed. |
| `98d6388276b9211ea5b61dce6fdb490da06035a7` / `b7f11cf2dc5cc902e5b2c69d71875e4bad05b221` — implementation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Checks constrained fit against the current net approximation and stages selected-root nested caches; exact qualification and remaining limits are below. No milestone or subplan changed. |
| `b853280e765e81d45466886b9f1e4912b52782a9` / `98d6388276b9211ea5b61dce6fdb490da06035a7` — historical evidence update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Recorded current-net and selected-root cache qualification; no milestone or subplan changed. |
| `6d8a20b1ff95bb5b44f78231596b9bfeb8f6c8e5` / `e97262050466995bd88248102fd40fa7b0c1aa0e` — rebased implementation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Rewritten `98d638827` on `47ab82f`; focused rebased-SHA qualification remains pending. |
| `b1a12c0e151cce1e711b5f6e998b4dbf445ea16e` — rebased evidence update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Replayed prior qualification receipt; historical exact-SHA evidence remains distinct. |
| `a72c71c5e55388cfe0d944d9683b975378096de7` / `b1a12c0e151cce1e711b5f6e998b4dbf445ea16e` — rebase integration | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Adapts native line-type property and initializes property storage ownership; exact qualification follows. No milestone or subplan changed. |
| `b1a12c0e151cce1e711b5f6e998b4dbf445ea16e` / `6d8a20b1ff95bb5b44f78231596b9bfeb8f6c8e5` — rebased evidence update | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Rewritten `b853280e`; prior exact-SHA receipt remains historical and rebased-SHA qualification is pending. |
| `aec7a9dd71f3d8fb81933f859af6d0d4e7c80f8b` — high-origin file test | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Added current/stale mixed-fit DXF save/reopen witness; no milestone or subplan changed. |
| `65462499153dd1d4fc9915bb4c3f905a220505d0` — definition-cache transfer | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Stages supported disabled caches in copied definitions; no milestone or subplan changed. |
| `82bbc3230e8da691144f0a3e7a18d2699f253e03` — bounded curve proximity | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Replaces chord acceptance with bounded XYZ curve proximity and corrects equal-weight bounds; no milestone or subplan changed. |
| `3f57080fc1a5d6ae3aef124567d0941240cd7238` — bounds and CI tests | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Added analytic uniform-weight derivative/product oracle and registered focused certificate and definition-cache CTests; no milestone or subplan changed. |
| `c054eadb55725f7f48071a461938747f7353e537` — spline checks and bounds | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Fixed tiny tangent normalization, quadratic endpoint parameters, constant-span checks and retained display bounds; no milestone or subplan changed. |
| `ccca337d33aaebe0d32e5642ea185e8f6276c407` — cache transfer and CI | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Added bounded finite cache references, supported cached splines and registered focused regressions; no milestone or subplan changed. |
| `d9c98bd5bda9e5f09cd1fd8f0221dcdbd5df11d8` — spline-points proximity | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Added bounded XYZ fit certification; no milestone or subplan changed. |
| `9f34753635c6c65311366e9ee75f77dadebd49bf` — ordinary-spline shear | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Added outward nominal shear tolerance and supported staged refusal; no milestone or subplan changed. |
| `4dbff92d1f81f0bbd4ee1fac7f5f71aaadf3f345` — dimension-arrow clones | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Retained arrow geometry and attributes across clone; cached dimensions remain open. |
| `98f029d06f1b6a475d38bf4c453eee79028e17bb` — destination graph | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Preflighted destination-winning INSERT graphs; no milestone or subplan changed. |
| `ce85605ed14b07dfea9754d3c6f569ebae0a483c` — focused CI | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); Registered affected tests; no milestone or subplan changed. |
| `3ab974db54007e3c4e15ce561328c2f234c53dbf` — fit, shear and copy readiness | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); partial work only; no aggregate milestone changed. |
| `1a473d9b6c1b30523163ceb48819afac71385887` — rotation, midpoint, arrow and destination checks | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only; no aggregate milestone changed. |
| `2c92af6cd813476d48340fd08b4497537d63e7b7` — implementation readiness subplans | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only; no aggregate milestone changed. |
| `bc594338e6e5f2e755e526cfc3528f4c45315bf0` — sanitizer status receipt | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only; no aggregate milestone changed. |
| `264fb441c482759562d9f45356b6f2c925141500` — fit snapshot seals | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only; no aggregate milestone changed. |
| `3d9e564d9a759d8b9f40deac0d0a65a5f34958ff` — high-origin nearest queries | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only; no aggregate milestone changed. |
| `821c795564c7f7a84f4e78012f056464f58f9353` — INSERT line/point leaf checks | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only; no aggregate milestone changed. |
| `18f2f88715d804f4b70c218750e0ca999da3cfdc` — extreme-distance ordering | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only; no aggregate milestone changed. |
| `95a90a46ef9dda68542b312e69d0c629180af823` — fit-binding characterization | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); characterization only; no aggregate milestone changed. |
| `fc7192abfab686661187dffa86ca14c445d00ef0` — focused CI registration | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); no aggregate milestone changed. |
| `291593295c9efb2dfe46ab7ad6249a8d2e6f7966` — fit and geometry receipt | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only; no aggregate milestone changed. |
| `27ddd8b181a5cfdc5d4b92a0f36f03bf28b11637` — quadratic tie resolution | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only; no aggregate milestone changed. |
| `c1755afec15c6720343ddcf0c9c2e2717790f016` — circular arrow bounds | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only; no aggregate milestone changed. |
| `b99ed53aeb0075b2cfbc6090dcbaa9ca5f8dcff3` — dimension cache characterization | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only; no aggregate milestone changed. |
| `05d5ca3ebe2df309a21b53b947a697237adbac78` — INSERT conic validation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only; no aggregate milestone changed. |
| `0503536f5250cbc20c4dded7ec15d40bc7f7f33e` — interval tie filter | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only; no aggregate milestone changed. |
| `082d3425c2a33a06ebe1e8cb166a84a40606217b` — conic and dimension receipt | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); no aggregate milestone changed. |
| `667e0d3fa801357e17ddff3fa464b7055d8607b3` — sampled distance ordering | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); no aggregate milestone changed. |
| `f9407e69f67fd951e0a9f7c0ea40a21a2998c446` — sampled-distance receipt | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only; no aggregate milestone changed. |
| `80213246ea07f930db7a422d3ebf5a94d723c8ee` — spline-points line projection | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only; no aggregate milestone changed. |
| `d742490c2fcd1f5c17fab107cdfe03f95c7b9a40` — retained MText parentage | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only; no aggregate milestone changed. |
| `2c17c73fa2ef5630c3c648168051c03902844764` — spline moves and INSERT leaves | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only; no aggregate milestone changed. |

| `41bae1018047add0908f578c4b3743717cd2e3b7` — spline and text staging receipt | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work; no aggregate milestone changed. |
| `f7eae34ec2e6973ace2782668eb8b0db3c5db181` — integer line-projection fast path | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work; no aggregate milestone changed. |
| `d4f794d1ce05df2381c90a8052b992a03fb14efb` — atomic spline display move | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work; no aggregate milestone changed. |
| `f35e0196853f1986c3a52694d1e54aa67de00ab3` — move observer lifetime regression | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work; no aggregate milestone changed. |
| `bf337744dbe0fae4846a63b7ba8ba7606ab53570` — 3D quadratic length and inverse | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work; no aggregate milestone changed. |
| `68d989d8a38e3202369715f1656358cd55890c99` — quadratic length CTest registration | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work; no aggregate milestone changed. |

| `64aa7b2bcfb5e8947dc23945a77625a5732c085b` — readiness reconciliation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); no aggregate milestone changed. |
| `265fd8aa12bb3634562591d44401698af57d1e0b` — current candidate clarification | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); no aggregate milestone changed. |
| `8978c4bf6230649d52482bb14bb32d2a69cff466` — move span and identity safeguards | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); no aggregate milestone changed. |
| `2b50cbeb4580c7b015d7eebaeebe189acc036f40` — bounded retained glyph sources | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); no aggregate milestone changed. |

| `f9538e441301e999f4c643f67b669772bbd2a9f5` — scaled quadratic length | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work; no aggregate milestone changed. |

| `d98eb10ebb9341a7882a53134ba375bfb3a51cf3` — INSERT refusal test correction | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); test expectation corrected; no aggregate milestone changed. |

| `60dad7b92acaa97845c14cfab9d7cbe2d7b76a5c` — retained text parent validation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work; no aggregate milestone changed. |

| `56301b15fe4b8a7c301b7770bb2da86881d975c4` — implementation receipt | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); no aggregate milestone changed. |

| `a1fbd7e29d9d80e1849e920886dd32fcb0857930` — dimension arrow stem bounds | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial D.2 work only. |

| `354422861` — arrow stem qualification receipt | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only. |
| `49ce9179e4c7f4becc059633b9be7b5d76a4c974` — retained text translation | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only. |

| `20206c984ffd35dac8f3835f9588aa35559c8076` — scaled spline intersections | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial H.2 work only. |

| `bc7b37b69ecadd87c54638cdc9dee5ede4e2b2d3` — text and intersection evidence | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only. |
| `c6ddb6289da0049f7cd4d4b2f53daa2046894ac6` — combined checks and next defects | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only. |
| `6ab2507f3bba420a90bf0ca7a5f9fb34e776bc3c` — two-point spline full-conic intersections | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only. |

| `3585a740c` — full-conic qualification receipt | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only. |
| `efba21d9284e82b1c8f20fb04f647836f93c00df` — aligned-dimension XY staging | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only. |

| `dedbe583dd6fc9812a192204f0f5933ee0c1f8ba` — rebase mapping and readiness | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); no new milestone credit. |
| `4a0ccc6716d50ba24d952f897f68d5b23c9663eb` — retained dimension-style modes | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); no new milestone credit. |

| `2b353d3d9984fb0f649a1b1293021bee2af4101b` — fit tangent refusal classification | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only. |

| `105d4f94797da048b413ad134e78cdc6d1da46ae` — shared retained-glyph budget | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only. |

| `dac22eaac8cf3726798727b148fbebae8c466342` — fit budget view-event regression | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only. |

| `7a21f720bdd48746e4bfc5d78ee937ca5ea905df` — actual worker fit-binding characterization | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); characterization only. |

| `c3df464b829d72616a42509ea4fba8cb82dcbb83` — cross-dimension staging budget | 9/9 (100.0%) | 4/9 (44.4%) | 0/9 (0.0%) | 0/6 (0.0%) | 4/24 (16.7%) | 9/9 (100.0%) | 1/12 (8.3%) | 3/9 (33.3%) | **26/63 (41.3%)** | Gates 7/21 (33.3%); D 0/8 (0.0%); partial work only. |

The S3.b implementation commit's immutable body snapshot is 10/63 (15.9%),
with S3.a complete and S3.b pending; exact-SHA Release and scoped ASan/UBSan
results subsequently qualified S3.b. The S3.c regression commit
`65e78bd2dae0a316b8da88b68c1e129e4b0e1f4e` correctly retained 11/63 (17.5%)
while platform execution was absent. The target and CTest registration landed
in `ad9ec0b749b8710261a7057e6f481c50f6eb0363`; `1de9992f8f49cd7cfb49bbbeb02d0c16499a9a32`
fixed the Windows target-name error exposed by the first workflow run. On the
source-equivalent plan head `e57cd4ea947fbcf0da830d26ea7f7877911b236b`, run
`46835705029` passed `librecad_spline_mirror_tests` on Ubuntu and Windows
ARM64, and the Windows x64 bounded CTest step succeeded. S3.c is complete:
§3 was 9/9, closeout was 12/63 (19.0%), and four gates were closed at that snapshot. The x64 job's
unrelated relocated-worker check was still running at this snapshot; it does
not alter S3.c's CTest exit condition and remains part of final-candidate
validation in §5.

## Recent published commit snapshots

Every row in the first table has the same complete progress vector, preserved verbatim from its commit body. The detailed source and validation receipts remain in the active plan and earlier archive rows.

```text
Progress after this commit: changed milestones = none; changed subplans = none; §1 9/9 (100.0%); §2.1 4/9 (44.4%); §2.2 0/9 (0.0%); §2.3 0/6
(0.0%); §2 total 4/24 (16.7%); §3 9/9 (100.0%); §4 1/12 (8.3%); §5 3/9
(33.3%); overall 26/63 (41.3%); gates 7/21 (33.3%); packets {1=4/4
(100.0%), 2=2/2 (100.0%), 3=2/2 (100.0%), 4=1/1 (100.0%), 5=1/3 (33.3%),
6=0/1 (0.0%), 7=0/2 (0.0%), 8=0/3 (0.0%), 9=0/1 (0.0%), 10=0/2 (0.0%),
11=0/1 (0.0%), 12=0/2 (0.0%), 13=0/3 (0.0%), 14=0/3 (0.0%), 15=0/2
(0.0%), 16=0/3 (0.0%), 17=0/3 (0.0%), 18=0/3 (0.0%), 19=0/3 (0.0%),
20=0/3 (0.0%)}; subplans {1=4/4 (100.0%), 2=2/2 (100.0%), 3=2/2 (100.0%),
4=3/3 (100.0%), 5=5/7 (71.4%), 6=1/6 (16.7%), 7=4/7 (57.1%), 8=0/3
(0.0%), 9=2/3 (66.7%), 10=0/4 (0.0%), 11=0/4 (0.0%), 12=0/3 (0.0%),
13=0/3 (0.0%), 14=0/4 (0.0%), 15=1/17 (5.9%), 16=0/4 (0.0%), 17=0/4
(0.0%), 18=0/3 (0.0%), 19=0/3 (0.0%), 20=0/3 (0.0%)}; D 0/8 (0.0%).
```

| Commit | Parent | Subject | Closeout | Gates |
| --- | --- | --- | --- | --- |
| `2b353d3d9984fb0f649a1b1293021bee2af4101b` | `67fa4096b7daa59932534ea56209b92e880ba4a4` | Classify invalid fit tangents before pair limit | 26/63 (41.3%) | 7/21 (33.3%) |
| `105d4f94797da048b413ad134e78cdc6d1da46ae` | `2b353d3d9984fb0f649a1b1293021bee2af4101b` | Share retained glyph budget across dimension labels | 26/63 (41.3%) | 7/21 (33.3%) |
| `eb9fa63b9d301006344e7c1459f6f58f438cb5eb` | `105d4f94797da048b413ad134e78cdc6d1da46ae` | Docs: record fit limits and retained-label staging | 26/63 (41.3%) | 7/21 (33.3%) |
| `75fe83eae411d245cf14b947a63ff467a9ff7e95` | `eb9fa63b9d301006344e7c1459f6f58f438cb5eb` | Docs: detail spline cut fidelity blockers | 26/63 (41.3%) | 7/21 (33.3%) |
| `dac22eaac8cf3726798727b148fbebae8c466342` | `75fe83eae411d245cf14b947a63ff467a9ff7e95` | Test fit-tangent refusal through offset view | 26/63 (41.3%) | 7/21 (33.3%) |
| `ad63b6e4642ecdc534f44a9ef021d8e38215549b` | `dac22eaac8cf3726798727b148fbebae8c466342` | Docs: record view and spline persistence findings | 26/63 (41.3%) | 7/21 (33.3%) |
| `429beb3805fecc600de889861eeb4155467c1265` | `ad63b6e4642ecdc534f44a9ef021d8e38215549b` | Docs: specify preview cache liveness follow-up | 26/63 (41.3%) | 7/21 (33.3%) |
| `ccbf05a8dafb2953c9b138ccf053e0b7f7f69605` | `429beb3805fecc600de889861eeb4155467c1265` | Docs: refresh preview guard handoff | 26/63 (41.3%) | 7/21 (33.3%) |
| `7a21f720bdd48746e4bfc5d78ee937ca5ea905df` | `ccbf05a8dafb2953c9b138ccf053e0b7f7f69605` | Characterize fit binding through worker reopen | 26/63 (41.3%) | 7/21 (33.3%) |
| `c3df464b829d72616a42509ea4fba8cb82dcbb83` | `7a21f720bdd48746e4bfc5d78ee937ca5ea905df` | Share retained dimension staging budgets | 26/63 (41.3%) | 7/21 (33.3%) |
| `25b29ed0e3752e28c091f9dc458479c23a349012` | `c3df464b829d72616a42509ea4fba8cb82dcbb83` | Docs: record worker and dimension budget progress | 26/63 (41.3%) | 7/21 (33.3%) |
| `293e07b87aa82069903ab3c9832e5044f1ae75e1` | `25b29ed0e3752e28c091f9dc458479c23a349012` | Docs: record close-knot compatibility findings | 26/63 (41.3%) | 7/21 (33.3%) |
| `5574b0efd000149c16fcfb04c52dd2ac5298a6e0` | `293e07b87aa82069903ab3c9832e5044f1ae75e1` | Docs: record spline and preview prototype limits | 26/63 (41.3%) | 7/21 (33.3%) |
| `5d3b8708f153504525329743e6365b0c2d207b77` | `5574b0efd000149c16fcfb04c52dd2ac5298a6e0` | Docs: move completed work out of active plan | 26/63 (41.3%) | 7/21 (33.3%) |
| `574b1095cbe691483b77a4295aaec0425fadcd3a` | `5d3b8708f153504525329743e6365b0c2d207b77` | Docs: restore active qualification and sanitizer receipt | 26/63 (41.3%) | 7/21 (33.3%) |
| `e2e775e5fcb6c82bf30936089a54dbf5faf744d2` | `574b1095cbe691483b77a4295aaec0425fadcd3a` | Docs: refine remaining staging and preview work | 26/63 (41.3%) | 7/21 (33.3%) |
| `90c8698a584f3f0483dd8cc313aaac6c43cb9685` | `e2e775e5fcb6c82bf30936089a54dbf5faf744d2` | Docs: prioritize implementation-ready closeout | 26/63 (41.3%) | 7/21 (33.3%) |
| `3232f6638a91dfc9bdd93bb720edf4961d297f06` | `90c8698a584f3f0483dd8cc313aaac6c43cb9685` | Docs: record preview and spline readiness evidence | 26/63 (41.3%) | 7/21 (33.3%) |
| `817f711cfc6c0bd8bddfd8cd206ee2ff944632cc` | `3232f6638a91dfc9bdd93bb720edf4961d297f06` | Docs: detail span-local spline follow-up | 26/63 (41.3%) | 7/21 (33.3%) |
| `760954aef17ebe90b9f639caeaede383f9e104ed` | `817f711cfc6c0bd8bddfd8cd206ee2ff944632cc` | Preserve small gaps in spline display and R12 export | 26/63 (41.3%) | 7/21 (33.3%) |
| `ab58dd89874d2f8448c991d6baf2b58f9a4ace30` | `760954aef17ebe90b9f639caeaede383f9e104ed` | Classify replacement document domains without callbacks | 26/63 (41.3%) | 7/21 (33.3%) |
| `ad26113bfef5d7dfd421863245640cc0eeca4a92` | `ab58dd89874d2f8448c991d6baf2b58f9a4ace30` | Stage retained linear dimension geometry | 26/63 (41.3%) | 7/21 (33.3%) |
| `406eb6f474c7d3061308c3a016b2092f201d0c8d` | `ad26113bfef5d7dfd421863245640cc0eeca4a92` | Defer spline display retirement until publication | 26/63 (41.3%) | 7/21 (33.3%) |
| `a568df21d8e160808e2af0b5b249c20b6a4d4d4b` | `406eb6f474c7d3061308c3a016b2092f201d0c8d` | Docs: record combined retirement checks and closure gap | 26/63 (41.3%) | 7/21 (33.3%) |
| `5773baf38d12583f5ee7fbbbf5c9e0753be54588` | `a568df21d8e160808e2af0b5b249c20b6a4d4d4b` | Docs: archive completed qualification details | 26/63 (41.3%) | 7/21 (33.3%) |
| `3b87b1de8d8ab226b3031616ef39644351d34412` | `5773baf38d12583f5ee7fbbbf5c9e0753be54588` | Preserve spline components when exploding | 26/63 (41.3%) | 7/21 (33.3%) |

| `fa5b5b1c1eb8bb51db54b831d2d69b7014b6c1db` | `3b87b1de8d8ab226b3031616ef39644351d34412` | Register spline component regressions in CI | 26/63 (41.3%) | 7/21 (33.3%) |

| `836617050874137ec92876bc20a3ae8623278700` | `fa5b5b1c1eb8bb51db54b831d2d69b7014b6c1db` | Preserve near-unit hatch spline weights | 26/63 (41.3%) | 7/21 (33.3%) |

| `54a5c7d73b2f1739bcbeadc2fe02101e68d03288` | `836617050874137ec92876bc20a3ae8623278700` | Fix DWG hatch spline fit-tangent alignment | 26/63 (41.3%) | 7/21 (33.3%) |

| `ff526156635c7405683b092ce9582217764e6131` | `54a5c7d73b2f1739bcbeadc2fe02101e68d03288` | Docs: detail hatch implementation readiness | 26/63 (41.3%) | 7/21 (33.3%) |

| `352ce804c1949f05369c197c099004a6761cc57d` | `ff526156635c7405683b092ce9582217764e6131` | Docs: record bounded format qualification gaps | 26/63 (41.3%) | 7/21 (33.3%) |

| `ac5175aeefd80c2e2916ba9b20a7fe4d09b09dcb` | `352ce804c1949f05369c197c099004a6761cc57d` | Docs: trace text rotation qualification failures | 26/63 (41.3%) | 7/21 (33.3%) |

| `d9b0053cc34adaeb6d18fc832ab8904a99ddedd9` | `ac5175aeefd80c2e2916ba9b20a7fe4d09b09dcb` | Docs: record quadratic hatch resave failure | 26/63 (41.3%) | 7/21 (33.3%) |

| `6bea8139e08cc3303ec4bc28d784bb3175dec2b5` | `d9b0053cc34adaeb6d18fc832ab8904a99ddedd9` | Docs: record multi-copy lifetime witness | 26/63 (41.3%) | 7/21 (33.3%) |

| `f603df1be7ea1352a4264f92b3856eab5f96e940` | `6bea8139e08cc3303ec4bc28d784bb3175dec2b5` | Preserve periodic quadratic hatch boundaries | 26/63 (41.3%) | 7/21 (33.3%) |

| `8fc2b7127b32226450eb54f4c66428e61bc36056` | `f603df1be7ea1352a4264f92b3856eab5f96e940` | Docs: update hatch follow-up for current code | 26/63 (41.3%) | 7/21 (33.3%) |

| `859bfc3af26fe62370a55bf3dec86010d3ec14c4` | `8fc2b7127b32226450eb54f4c66428e61bc36056` | Docs: track rounded quadratic join discrepancy | 26/63 (41.3%) | 7/21 (33.3%) |

| `3ec6ab3d368e5e923ecb5dd2f1a3569b50d506aa` | `859bfc3af26fe62370a55bf3dec86010d3ec14c4` | Docs: refine hatch geometry precision handoff | 26/63 (41.3%) | 7/21 (33.3%) |
| `d7483ad30dfe451970da43d3a67182db2437624e` | `3ec6ab3d368e5e923ecb5dd2f1a3569b50d506aa` | Docs: archive completed receipts and refine import staging | 26/63 (41.3%) | 7/21 (33.3%) |

### Integration and refactoring through #3371

2026-12-15. These first-parent commits continue the preceding table. The
first 67 were published on #3193 through `0e10923d9`. The last merge is
included with this plan update. The preceding full section, gate, packet
and subplan vector applies to **every row**, with D 0/8 (0.0%) and H 0/5
(0.0%). Closeout remains 26/63 (41.3%) and 7/21 gates (33.3%).

This is a retrospective assessment. Each SHA links to the original change
and its commit message. Where a message omits the vector or test results,
no additional credit is inferred. The [December 15 plan](https://github.com/LibreCAD/LibreCAD/blob/99b557448a4e61bbb4c3f5615ce63f29e7f3175f/docs/plan_offset_curve_2961.md#candidate-status)
records the previous head's hosted checks and the merged source's local
[verification and limitations](https://github.com/LibreCAD/LibreCAD/blob/99b557448a4e61bbb4c3f5615ce63f29e7f3175f/docs/plan_offset_curve_2961.md#focused-verification).
Merge parents appear in order, with the previous PR head first.

| Commit and record | Parent(s) | Subject |
| --- | --- | --- |
| [`ea16e1fd96532910ddaab6f1150a471db2629e87`](https://github.com/LibreCAD/LibreCAD/commit/ea16e1fd96532910ddaab6f1150a471db2629e87) | `d7483ad30dfe451970da43d3a67182db2437624e` | Docs: archive receipts and detail import refusal |
| [`77f3469398ce45ea5291c05c84ec0ba2a0a74862`](https://github.com/LibreCAD/LibreCAD/commit/77f3469398ce45ea5291c05c84ec0ba2a0a74862) | `ea16e1fd96532910ddaab6f1150a471db2629e87` | Fix CI portability for spline and replacement tests |
| [`2f83d99bcc787139729acc985c1f7e032a417b23`](https://github.com/LibreCAD/LibreCAD/commit/2f83d99bcc787139729acc985c1f7e032a417b23) | `77f3469398ce45ea5291c05c84ec0ba2a0a74862` | Fix offset transform regressions found in CI |
| [`eeb717e7f92afcaadcc4c8f858fb5cdf570bbe72`](https://github.com/LibreCAD/LibreCAD/commit/eeb717e7f92afcaadcc4c8f858fb5cdf570bbe72) | `2f83d99bcc787139729acc985c1f7e032a417b23` | Fix MSVC access in replacement failure test |
| [`14e6dce35d90b48c852c4d8e9e82c68f0e51ff6b`](https://github.com/LibreCAD/LibreCAD/commit/14e6dce35d90b48c852c4d8e9e82c68f0e51ff6b) | `eeb717e7f92afcaadcc4c8f858fb5cdf570bbe72` | Refuse unqualified offset snapshot source types |
| [`e6c8cd5f4ac5a2dff2512a95502f22666878d632`](https://github.com/LibreCAD/LibreCAD/commit/e6c8cd5f4ac5a2dff2512a95502f22666878d632) | `14e6dce35d90b48c852c4d8e9e82c68f0e51ff6b` | Guard offset snapshot document lifetimes |
| [`80265b84968a4bc05dda8d37e76b3587adf3d24a`](https://github.com/LibreCAD/LibreCAD/commit/80265b84968a4bc05dda8d37e76b3587adf3d24a) | `e6c8cd5f4ac5a2dff2512a95502f22666878d632` | Stage synchronous offset batch before publication |
| [`a55e51739fdd078d696aa066414f7c6de1c63535`](https://github.com/LibreCAD/LibreCAD/commit/a55e51739fdd078d696aa066414f7c6de1c63535) | `80265b84968a4bc05dda8d37e76b3587adf3d24a` | Close R12 test input before removing the file |
| [`6cbd972dd7bef1c21839c1144a90e4213b4e6828`](https://github.com/LibreCAD/LibreCAD/commit/6cbd972dd7bef1c21839c1144a90e4213b4e6828) | `a55e51739fdd078d696aa066414f7c6de1c63535`<br>`5cb41b6868194f20578c61a8eef293ae840d4688` | Merge master and reconcile spline translation tests |
| [`8b5e985a190b1ff7c6ae96b754b009f3586ec1d6`](https://github.com/LibreCAD/LibreCAD/commit/8b5e985a190b1ff7c6ae96b754b009f3586ec1d6) | `6cbd972dd7bef1c21839c1144a90e4213b4e6828` | Fix MSVC entity type dispatch in CSV plugin |
| [`62958eb546c31b046600639a946541bed97b863c`](https://github.com/LibreCAD/LibreCAD/commit/62958eb546c31b046600639a946541bed97b863c) | `8b5e985a190b1ff7c6ae96b754b009f3586ec1d6` | Initialize Offset action test settings |
| [`4698d3b22568817cb684a05eb0b3cc5af85ec7bc`](https://github.com/LibreCAD/LibreCAD/commit/4698d3b22568817cb684a05eb0b3cc5af85ec7bc) | `62958eb546c31b046600639a946541bed97b863c` | Preserve returned offsets when adoption fails |
| [`d77fcd4dfa058053d76c0741826c04d6c2b1c6c1`](https://github.com/LibreCAD/LibreCAD/commit/d77fcd4dfa058053d76c0741826c04d6c2b1c6c1) | `4698d3b22568817cb684a05eb0b3cc5af85ec7bc` | Run Offset fault and test-order checks in DWG verification |
| [`1727a9dcee81fd8c4101d6a40e8e697928b7767a`](https://github.com/LibreCAD/LibreCAD/commit/1727a9dcee81fd8c4101d6a40e8e697928b7767a) | `d77fcd4dfa058053d76c0741826c04d6c2b1c6c1` | Preserve parallel-curve output on allocation failure |
| [`5e28dc40a64da80cbf7435a933aa95926cf75131`](https://github.com/LibreCAD/LibreCAD/commit/5e28dc40a64da80cbf7435a933aa95926cf75131) | `1727a9dcee81fd8c4101d6a40e8e697928b7767a` | Allow platform variation in redo allocation census |
| [`804b1d5fb2c983eee5cc2cc0968dff33c0f1e079`](https://github.com/LibreCAD/LibreCAD/commit/804b1d5fb2c983eee5cc2cc0968dff33c0f1e079) | `5e28dc40a64da80cbf7435a933aa95926cf75131` | Avoid building unused Boost libraries in macOS CI |
| [`d12ab6507c99a75ec4c047525e0d7db76ae6c660`](https://github.com/LibreCAD/LibreCAD/commit/d12ab6507c99a75ec4c047525e0d7db76ae6c660) | `804b1d5fb2c983eee5cc2cc0968dff33c0f1e079` | Invalidate offset preview results after in-place source edits |
| [`eedca0f12da7a2bc64e92854470164f1aa812db8`](https://github.com/LibreCAD/LibreCAD/commit/eedca0f12da7a2bc64e92854470164f1aa812db8) | `d12ab6507c99a75ec4c047525e0d7db76ae6c660` | Exercise same-side preview refusal through a shared Offset view fixture |
| [`95583cd348824a6fa36b4bdd1a3c8e3ca07be857`](https://github.com/LibreCAD/LibreCAD/commit/95583cd348824a6fa36b4bdd1a3c8e3ca07be857) | `eedca0f12da7a2bc64e92854470164f1aa812db8` | Record offset preview verification and remaining publication checks |
| [`0389d323775189d73309ea72d1512ca6da83c15f`](https://github.com/LibreCAD/LibreCAD/commit/0389d323775189d73309ea72d1512ca6da83c15f) | `95583cd348824a6fa36b4bdd1a3c8e3ca07be857` | MSIX: package the offset worker beside LibreCAD.exe |
| [`44eb2555fa5aed3ab2787a1cdeae80bbd6c74b73`](https://github.com/LibreCAD/LibreCAD/commit/44eb2555fa5aed3ab2787a1cdeae80bbd6c74b73) | `0389d323775189d73309ea72d1512ca6da83c15f` | Trim and Offset: no scan per lookup, no document size cap |
| [`eb39254ba2d220584b57bbc6920ce627ba174d56`](https://github.com/LibreCAD/LibreCAD/commit/eb39254ba2d220584b57bbc6920ce627ba174d56) | `44eb2555fa5aed3ab2787a1cdeae80bbd6c74b73` | Offset: one test for a source the document lists itself |
| [`9761f0a16a18b5a34c22817e7e1092d7e574ba37`](https://github.com/LibreCAD/LibreCAD/commit/9761f0a16a18b5a34c22817e7e1092d7e574ba37) | `eb39254ba2d220584b57bbc6920ce627ba174d56` | AppImage: package the offset worker beside the main executable |
| [`cce52b324d2fe74559b85a38a41d398241976641`](https://github.com/LibreCAD/LibreCAD/commit/cce52b324d2fe74559b85a38a41d398241976641) | `9761f0a16a18b5a34c22817e7e1092d7e574ba37` | Offset import: open large drawings instead of refusing them |
| [`ff19df1500e438c6ae0df0f4e222fc82c89a8fe7`](https://github.com/LibreCAD/LibreCAD/commit/ff19df1500e438c6ae0df0f4e222fc82c89a8fe7) | `cce52b324d2fe74559b85a38a41d398241976641` | Offset and Trim: capture sources in a drawing of any size |
| [`bca7d970fdea78ad0e9217c94b38b3c01ba3972b`](https://github.com/LibreCAD/LibreCAD/commit/bca7d970fdea78ad0e9217c94b38b3c01ba3972b) | `ff19df1500e438c6ae0df0f4e222fc82c89a8fe7` | Offset import: validate carriers in batches, one helper process each |
| [`d6f8c09ca6f4fb4606c9661989d7e178b069be01`](https://github.com/LibreCAD/LibreCAD/commit/d6f8c09ca6f4fb4606c9661989d7e178b069be01) | `bca7d970fdea78ad0e9217c94b38b3c01ba3972b` | Offset import: validate a synchronous read without a nested event loop |
| [`7ed70b22008a020e949d62dccd4c47edb3e4abd2`](https://github.com/LibreCAD/LibreCAD/commit/7ed70b22008a020e949d62dccd4c47edb3e4abd2) | `d6f8c09ca6f4fb4606c9661989d7e178b069be01`<br>`ae39fe63a1baf5fd1fdacc3e663e8eb7ebcca85b` | Merge remote-tracking branch 'origin/master' into review/pr3193-fixes |
| [`80d5da94bf5057e9cd3a63e427c8a1153b6705a3`](https://github.com/LibreCAD/LibreCAD/commit/80d5da94bf5057e9cd3a63e427c8a1153b6705a3) | `7ed70b22008a020e949d62dccd4c47edb3e4abd2` | Offset docs: keep triage receipts at their commit, not in the tree |
| [`aa18ae3c5d444bf3da4ad041a4dc9a5ceeac4cd4`](https://github.com/LibreCAD/LibreCAD/commit/aa18ae3c5d444bf3da4ad041a4dc9a5ceeac4cd4) | `80d5da94bf5057e9cd3a63e427c8a1153b6705a3` | Modification: move Offset batch preparation and stored-cache Trim out |
| [`03b0009498b358120c197314cad4965b73e2aded`](https://github.com/LibreCAD/LibreCAD/commit/03b0009498b358120c197314cad4965b73e2aded) | `aa18ae3c5d444bf3da4ad041a4dc9a5ceeac4cd4` | DXF filter: offset carrier import in its own file, counted once |
| [`6ed753c03fdecaf421fccf3f28bfcb936483d0fa`](https://github.com/LibreCAD/LibreCAD/commit/6ed753c03fdecaf421fccf3f28bfcb936483d0fa) | `03b0009498b358120c197314cad4965b73e2aded` | Ellipse offset geometry: one file per stage of the proof |
| [`66fc18895c2d5c4b5e5135ed3c87e90763a48e2f`](https://github.com/LibreCAD/LibreCAD/commit/66fc18895c2d5c4b5e5135ed3c87e90763a48e2f) | `6ed753c03fdecaf421fccf3f28bfcb936483d0fa` | Curve offset: one file per engine stage behind an internal interface |
| [`405d01ee10bfa664ac56dfc7030e1ae4d7cb2f14`](https://github.com/LibreCAD/LibreCAD/commit/405d01ee10bfa664ac56dfc7030e1ae4d7cb2f14) | `66fc18895c2d5c4b5e5135ed3c87e90763a48e2f` | Curve intersection: the strict solver and certified sessions in their own file |
| [`39d24a26e698c581fd66a99c41c960290993353b`](https://github.com/LibreCAD/LibreCAD/commit/39d24a26e698c581fd66a99c41c960290993353b) | `405d01ee10bfa664ac56dfc7030e1ae4d7cb2f14` | Spline points: fit-tangent verification in its own file |
| [`22cae9a3d7cf9d58568934621667edb608d7bb4e`](https://github.com/LibreCAD/LibreCAD/commit/22cae9a3d7cf9d58568934621667edb608d7bb4e) | `39d24a26e698c581fd66a99c41c960290993353b` | Offset tests: one file per topic, with a shared fixture each |
| [`96bfc3343d9a97aa9b6fc615925e957422c7cf24`](https://github.com/LibreCAD/LibreCAD/commit/96bfc3343d9a97aa9b6fc615925e957422c7cf24) | `22cae9a3d7cf9d58568934621667edb608d7bb4e` | Offset dialog and engine tests: one file per topic |
| [`3e0eaa9c726d029c74f7f5069f41eab3ff40dc37`](https://github.com/LibreCAD/LibreCAD/commit/3e0eaa9c726d029c74f7f5069f41eab3ff40dc37) | `96bfc3343d9a97aa9b6fc615925e957422c7cf24` | CI: run the format checks for every split Trim action test file |
| [`235b4c75d096fd332ffb7f0692608b4c1d3377f4`](https://github.com/LibreCAD/LibreCAD/commit/235b4c75d096fd332ffb7f0692608b4c1d3377f4) | `3e0eaa9c726d029c74f7f5069f41eab3ff40dc37` | Offset docs: point checkCache at the file it moved to |
| [`44d8e2d47e0c3cda093c81dc41679ae677dd2c73`](https://github.com/LibreCAD/LibreCAD/commit/44d8e2d47e0c3cda093c81dc41679ae677dd2c73) | `235b4c75d096fd332ffb7f0692608b4c1d3377f4` | Spline tests: fit points and moves in their own files |
| [`478126f5f6307e8d91f14aa44e93d76846d1bd11`](https://github.com/LibreCAD/LibreCAD/commit/478126f5f6307e8d91f14aa44e93d76846d1bd11) | `44d8e2d47e0c3cda093c81dc41679ae677dd2c73` | Invalidate Offset source snapshots when document membership changes |
| [`e845ba8cfcc370fdfc16c6aaf4b9b095f781cf13`](https://github.com/LibreCAD/LibreCAD/commit/e845ba8cfcc370fdfc16c6aaf4b9b095f781cf13) | `478126f5f6307e8d91f14aa44e93d76846d1bd11` | Publish Offset previews as one frame and retire borrowed overlays first |
| [`86396007e29eda71517497133988e7519047fd1b`](https://github.com/LibreCAD/LibreCAD/commit/86396007e29eda71517497133988e7519047fd1b) | `e845ba8cfcc370fdfc16c6aaf4b9b095f781cf13` | Keep offset source metadata and enforce the import deadline |
| [`460c3beed2d24027c97bd87316b5a6698dceeab7`](https://github.com/LibreCAD/LibreCAD/commit/460c3beed2d24027c97bd87316b5a6698dceeab7) | `86396007e29eda71517497133988e7519047fd1b` | Share the DXF and DWG cache fixtures and group the import cases |
| [`1476c9f7e59b000991f2c8ad623b80930c1db3b6`](https://github.com/LibreCAD/LibreCAD/commit/1476c9f7e59b000991f2c8ad623b80930c1db3b6) | `460c3beed2d24027c97bd87316b5a6698dceeab7` | Keep large Offset publication fixtures linear in Debug |
| [`c785da4a29aa5e9039c0be77ad2a1281a395821e`](https://github.com/LibreCAD/LibreCAD/commit/c785da4a29aa5e9039c0be77ad2a1281a395821e) | `1476c9f7e59b000991f2c8ad623b80930c1db3b6` | Stop Update from Source when an entity callback changes the action |
| [`9728bd1bede79f660adfa12cbbaa1df577f0621f`](https://github.com/LibreCAD/LibreCAD/commit/9728bd1bede79f660adfa12cbbaa1df577f0621f) | `c785da4a29aa5e9039c0be77ad2a1281a395821e` | Refresh Offset publication and import verification in the closeout plan |
| [`fe992b7197143362d437e948bb50264b007adcc7`](https://github.com/LibreCAD/LibreCAD/commit/fe992b7197143362d437e948bb50264b007adcc7) | `9728bd1bede79f660adfa12cbbaa1df577f0621f` | Keep the macOS worker fault fixture small enough for repeated launches |
| [`17667274b09f88f30fef350a8bd71ab64437879a`](https://github.com/LibreCAD/LibreCAD/commit/17667274b09f88f30fef350a8bd71ab64437879a) | `fe992b7197143362d437e948bb50264b007adcc7` | Offset import tests: hyperbola caches generated the way the worker does |
| [`9ffff4c65dae11c5d02bdae4c6969308db2ecfc7`](https://github.com/LibreCAD/LibreCAD/commit/9ffff4c65dae11c5d02bdae4c6969308db2ecfc7) | `17667274b09f88f30fef350a8bd71ab64437879a` | Spline points: offsets and intersections in their own files |
| [`fca8aa136cd93886045aaaeaced3936ca615dfc1`](https://github.com/LibreCAD/LibreCAD/commit/fca8aa136cd93886045aaaeaced3936ca615dfc1) | `9ffff4c65dae11c5d02bdae4c6969308db2ecfc7` | DXF filter: DWG data-storage replay and export admission in their own files |
| [`347f6011938c68256267cf29ad2f559d1a3b96bd`](https://github.com/LibreCAD/LibreCAD/commit/347f6011938c68256267cf29ad2f559d1a3b96bd) | `fca8aa136cd93886045aaaeaced3936ca615dfc1` | Spline: its evaluation for the offset engine in its own file |
| [`0506e28922b776d0ad74ef0738e3e4fb554f2cac`](https://github.com/LibreCAD/LibreCAD/commit/0506e28922b776d0ad74ef0738e3e4fb554f2cac) | `347f6011938c68256267cf29ad2f559d1a3b96bd` | Offset tests: three more oversized test files by topic |
| [`f17af4409a2ea5b3e37f803464ae31554cc1cf10`](https://github.com/LibreCAD/LibreCAD/commit/f17af4409a2ea5b3e37f803464ae31554cc1cf10) | `0506e28922b776d0ad74ef0738e3e4fb554f2cac` | Fix retained dimension test after entity iterators became read-only |
| [`2c76ea6f26e2e157329c86aa727a4c0c1aec57b7`](https://github.com/LibreCAD/LibreCAD/commit/2c76ea6f26e2e157329c86aa727a4c0c1aec57b7) | `f17af4409a2ea5b3e37f803464ae31554cc1cf10` | Offset: do not clear the overlays of a view being destroyed |
| [`2a3a4fcfd2edc08b2632a624805938832fa36c3e`](https://github.com/LibreCAD/LibreCAD/commit/2a3a4fcfd2edc08b2632a624805938832fa36c3e) | `2c76ea6f26e2e157329c86aa727a4c0c1aec57b7`<br>`b2a9074afadddec9aef3415d00f1c8786b7ac535` | Merge master into the offset curve PR |
| [`45ad76010370f0114fe86bb8dac75fc9292cf7a7`](https://github.com/LibreCAD/LibreCAD/commit/45ad76010370f0114fe86bb8dac75fc9292cf7a7) | `2a3a4fcfd2edc08b2632a624805938832fa36c3e` | Test reflected INSERT conics with and without fused arithmetic |
| [`95e3c7385ff578d47509447da59404219fd8f8c1`](https://github.com/LibreCAD/LibreCAD/commit/95e3c7385ff578d47509447da59404219fd8f8c1) | `45ad76010370f0114fe86bb8dac75fc9292cf7a7`<br>`bd7af7b4849dc6b9523b75bba23a0b269a8201fb` | Merge master and preserve the Offset clipboard result alongside line type export |
| [`36230c2a266b66685ea0237d8b86f1a0f5a1d6d0`](https://github.com/LibreCAD/LibreCAD/commit/36230c2a266b66685ea0237d8b86f1a0f5a1d6d0) | `95e3c7385ff578d47509447da59404219fd8f8c1` | Share Offset edit frame and ordered selection checks |
| [`bcef56f83217f075ce34bbbdbf0c36c7f1c0fe5f`](https://github.com/LibreCAD/LibreCAD/commit/bcef56f83217f075ce34bbbdbf0c36c7f1c0fe5f) | `36230c2a266b66685ea0237d8b86f1a0f5a1d6d0`<br>`4324bdfdf408edeb768855fae7df1dbe0bdfdc64` | Merge master through #3365 into the Offset worker branch |
| [`dd9b1ef41be109fb45b73486637d7c6190bff462`](https://github.com/LibreCAD/LibreCAD/commit/dd9b1ef41be109fb45b73486637d7c6190bff462) | `bcef56f83217f075ce34bbbdbf0c36c7f1c0fe5f` | Split DXF/DWG filter and Offset tests by topic |
| [`0fb5d779937b09810c46eb060120ff1186809de5`](https://github.com/LibreCAD/LibreCAD/commit/0fb5d779937b09810c46eb060120ff1186809de5) | `dd9b1ef41be109fb45b73486637d7c6190bff462` | Separate DWG object selection, replay and class writes |
| [`7610a9461d0e14b0be218ce9d89cdbf189b4e234`](https://github.com/LibreCAD/LibreCAD/commit/7610a9461d0e14b0be218ce9d89cdbf189b4e234) | `0fb5d779937b09810c46eb060120ff1186809de5` | Share spline cases across the split DXF and DWG tests |
| [`828955d91fadcdfa73771820a3a73ed36d49db5d`](https://github.com/LibreCAD/LibreCAD/commit/828955d91fadcdfa73771820a3a73ed36d49db5d) | `7610a9461d0e14b0be218ce9d89cdbf189b4e234`<br>`5f57566d1c98f936fdde6a56e7bd304b83a5164b` | Merge master through #3366 into the Offset worker branch |
| [`611455b4e8a5b016ef05e3ee5c518d9810f4ff07`](https://github.com/LibreCAD/LibreCAD/commit/611455b4e8a5b016ef05e3ee5c518d9810f4ff07) | `828955d91fadcdfa73771820a3a73ed36d49db5d` | Share Offset geometry and file checks and split parabola and DWG receipt code |
| [`0ab0666e7307dd33ab6299560262836bb4e0eaab`](https://github.com/LibreCAD/LibreCAD/commit/0ab0666e7307dd33ab6299560262836bb4e0eaab) | `611455b4e8a5b016ef05e3ee5c518d9810f4ff07`<br>`376d5f87efc0e20b52e1cabc74cc6170283e10d7` | Merge master through #3368 into the Offset worker branch |
| [`0e10923d9d71fb63f5c08da485448f15bbbe35ed`](https://github.com/LibreCAD/LibreCAD/commit/0e10923d9d71fb63f5c08da485448f15bbbe35ed) | `0ab0666e7307dd33ab6299560262836bb4e0eaab`<br>`3c21806b05bc247ee6f06245b907347311b516e5` | Merge master through #3370 into the Offset worker branch |
| [`5459d9fc5e5c1769ecec284020db5f253cf0d436`](https://github.com/LibreCAD/LibreCAD/commit/5459d9fc5e5c1769ecec284020db5f253cf0d436) | `0e10923d9d71fb63f5c08da485448f15bbbe35ed`<br>`99aac5b0881157e542d6710b4e35be84a2cd8559` | Merge master through #3371 and drop the redundant CSV plugin fix |

### Merge of #3193

On 2026-12-21 [#3193](https://github.com/LibreCAD/LibreCAD/pull/3193) was
squashed into `master` as [`947d61617`](https://github.com/LibreCAD/LibreCAD/commit/947d616173b6f0d674a72ba9c51b9f079083fdfa).
Its only parent is `b8a60e1c39d3948856200123a73335fe1f4722f8`. Combining
that parent with the published head `27d08a364b38290dcd7fa4ec6b851b27aa1a0e33`
using `git merge-tree --write-tree` reproduced the squash tree
`e0532e45303348c5a3f6a85724ba4663b12f04e8`. The five files that differ
from the PR head came from #3423 and #3424.

**Evidence on `27d08a364`.** All eight PR workflows and both push workflows
passed, with 29 successful checks and five skips. The [push verification](https://github.com/LibreCAD/LibreCAD/actions/runs/50801694390)
passed on retry after the PR run cancelled the first attempt.
[CodeQL](https://github.com/LibreCAD/LibreCAD/actions/runs/50801708289)
ran its analysis and skipped the Clang scan on the PR event. The
[Linux, Linux AArch64 and Snap builds](https://github.com/LibreCAD/LibreCAD/actions/runs/50801708433)
require a push. The asset update runs only on upstream `master`.
[DWG/DXF verification](https://github.com/LibreCAD/LibreCAD/actions/runs/50801708171)
passed 97 CTests on Linux and 99 each on Windows x64 and ARM64.
Profiles 19, 44 and 1079 passed on all three platforms. Local macOS arm64
Release passed 97/97 CTests and 338 DWG object round trips. All 10,294
Catch2 registrations kept their order. The 512 focused case executions
passed with the same optional `datatable_r2010.dwg` fixture skip.

**Scope.** The 755-file squash added 473,462 lines and removed 45,686.
The [size table](plan_offset_curve_2961.md#file-sizes-and-duplication) counts
surviving `.c .cc .cpp .cxx .h .hpp .ipp .py .sh` paths outside `docs/`
with renames disabled. Paths containing `test` or `fixture` ignoring case
count as tests. Of 13 repeated blocks in the 22 files above 2,000 lines,
11 now share code. DXF and JWW dispatch retain two format-specific blocks.

**Regression coverage.** `543dbe8e0` returns the normal sample-limit refusal
during worker cache validation. `d1168ef54` preserves disconnected Trim knot
intervals and clears the stage on success. `917195da0` carries intersection
counts through Trim and covers a second DWG save with block representation
data. `03318ebf0` gives the periodic spline process test ten seconds per
child within its 60-second profile budget. These changes leave the original
[Trim observations](offset_curve_trim_observation_inventory.md) open.

The following 27 first-parent commits were published on #3193 after
`5459d9fc5`. The full [progress vector](#recent-published-commit-snapshots)
applies to every row and the squash, including D 0/8 and H 0/5. No IDs
changed or reopened. The recorded totals remain 26/63 milestones (41.3%)
and 7/21 gates (33.3%). PR checks apply to the cited revision. The merge
did not supply final release evidence or a human review of that candidate.

| Published commit and evidence | Parent(s) in order | Change |
| --- | --- | --- |
| [`99b557448`](https://github.com/LibreCAD/LibreCAD/commit/99b557448a4e61bbb4c3f5615ce63f29e7f3175f) | `5459d9fc5e5c1769ecec284020db5f253cf0d436` | Consolidate the Offset closeout plan and refresh #3193 evidence |
| [`61f3fe3b0`](https://github.com/LibreCAD/LibreCAD/commit/61f3fe3b06d5ed747407f2c3831a249f79a87e13) | `99b557448a4e61bbb4c3f5615ce63f29e7f3175f` | Share Offset budget checks, output creation and regression fixtures |
| [`9af47e96f`](https://github.com/LibreCAD/LibreCAD/commit/9af47e96f38f5fdbb974caaaae6db6771c7e7759) | `61f3fe3b06d5ed747407f2c3831a249f79a87e13` | Reuse DWG metadata traversal and share ellipse and Trim test setup |
| [`bf8a8210c`](https://github.com/LibreCAD/LibreCAD/commit/bf8a8210c6849234b6b8df7173ab36e9d0c653c3) | `9af47e96f38f5fdbb974caaaae6db6771c7e7759` | Share spline sampling, preview admission and Trim rounding |
| [`c65103509`](https://github.com/LibreCAD/LibreCAD/commit/c651035092951e02870d2cf60d0fbd4f5543695d) | `bf8a8210c6849234b6b8df7173ab36e9d0c653c3` | Share Trim fixture assertions and tabulate worker cusp profiles |
| [`543dbe8e0`](https://github.com/LibreCAD/LibreCAD/commit/543dbe8e066685124ab4f64b5af595a3b81111fe) | `c651035092951e02870d2cf60d0fbd4f5543695d` | Return the worker refusal when source-cache validation hits its sample limit |
| [`c5f425c2c`](https://github.com/LibreCAD/LibreCAD/commit/c5f425c2c649dc0cc343468350316f7aa842ba82) | `543dbe8e066685124ab4f64b5af595a3b81111fe` | Share DXF export paths and offset fixtures, and exercise missing edit cases |
| [`87f2f447c`](https://github.com/LibreCAD/LibreCAD/commit/87f2f447cfac0128cac8dfeed17d845cfd05e3f5) | `c5f425c2c649dc0cc343468350316f7aa842ba82`<br>`b1691ed590d39d6b0728fc1dd3d3c71089979340` | Merge master into the offset worker branch and keep the upstream DWG dispatch |
| [`408c72cb1`](https://github.com/LibreCAD/LibreCAD/commit/408c72cb13dc0a3e76c83b7aade61e197ed5f231) | `87f2f447cfac0128cac8dfeed17d845cfd05e3f5`<br>`c1201bbb07af4514dabf2f350f82ccaccf8de7d8` | Merge master and keep split filter coverage in the DWG inventory |
| [`c88347c90`](https://github.com/LibreCAD/LibreCAD/commit/c88347c90e3a9ca5298860019560d7fd414e01cd) | `408c72cb13dc0a3e76c83b7aade61e197ed5f231`<br>`1277bedb15791b2bf27727233cd5d2780f1f590c` | Merge master and link startup parsing into the console import tests |
| [`d1168ef54`](https://github.com/LibreCAD/LibreCAD/commit/d1168ef547ab0df513097f8c05d822fb8d7017a7) | `c88347c90e3a9ca5298860019560d7fd414e01cd` | Preserve disconnected Trim knot intervals and clear successful diagnostics |
| [`cd6d4e81a`](https://github.com/LibreCAD/LibreCAD/commit/cd6d4e81a76dd82c0979685fb0a505dac28f9687) | `d1168ef547ab0df513097f8c05d822fb8d7017a7` | Share DWG object writes, raw replay lookups and polyline fixtures |
| [`917195da0`](https://github.com/LibreCAD/LibreCAD/commit/917195da0de9de2b0b82443aa41eb8b42533383c) | `cd6d4e81a76dd82c0979685fb0a505dac28f9687` | Preserve Trim diagnostics and allow repeated DWG block representation saves |
| [`99c0cfa09`](https://github.com/LibreCAD/LibreCAD/commit/99c0cfa09061ffced79a31a70378a41e51fe9641) | `917195da0de9de2b0b82443aa41eb8b42533383c`<br>`dee6d7b4a83ed5fedef83cd05166f1d1879f4648` | Merge master and preserve source identity with autosave protection |
| [`5e5b476bc`](https://github.com/LibreCAD/LibreCAD/commit/5e5b476bc93735f2c9e33204fd15cc4458f5aaa7) | `99c0cfa09061ffced79a31a70378a41e51fe9641` | Share DWG EED staging, replay rules and polyline and conic helpers |
| [`fc5043efe`](https://github.com/LibreCAD/LibreCAD/commit/fc5043efe4bfe031a2184ff9e10dfcca7ab53051) | `5e5b476bc93735f2c9e33204fd15cc4458f5aaa7` | Separate cache bounds and retained glyphs and share offset fixtures |
| [`2ec9050d5`](https://github.com/LibreCAD/LibreCAD/commit/2ec9050d5d3d35b0ebf2500a46f7dd499c908ab6) | `fc5043efe4bfe031a2184ff9e10dfcca7ab53051`<br>`f94bc55fda820697b8102a9fd496e4252823ee42` | Merge master through #3408 and retain the dock test dependencies |
| [`34f6ba2cc`](https://github.com/LibreCAD/LibreCAD/commit/34f6ba2cc492e2150c4d7debee0516b752b61eac) | `2ec9050d5d3d35b0ebf2500a46f7dd499c908ab6`<br>`b6e85acfc91415665c3e900066b9d70e702b89b5` | Merge master through #3409 and share stream and thumbnail DXF reading |
| [`03318ebf0`](https://github.com/LibreCAD/LibreCAD/commit/03318ebf0ad114885aba48ec444693b3e7d3639f) | `34f6ba2cc492e2150c4d7debee0516b752b61eac` | Allow for slow child processes in the periodic spline regression |
| [`fe16f593c`](https://github.com/LibreCAD/LibreCAD/commit/fe16f593c66960c2ab186bcef0b75bdf394f424c) | `03318ebf0ad114885aba48ec444693b3e7d3639f`<br>`8103c69133db9c6b355927889eb66f02e010d246` | Merge master through #3417 and build the Windows thumbnail tests |
| [`6700f5e00`](https://github.com/LibreCAD/LibreCAD/commit/6700f5e00542b280e53554c8fd1da2879314fc5a) | `fe16f593c66960c2ab186bcef0b75bdf394f424c`<br>`f58ad9940c705d16e6b44f0af2328957a9edc182` | Merge master through #3419 and retain Named Views verification |
| [`9552d06a1`](https://github.com/LibreCAD/LibreCAD/commit/9552d06a1c976fbdda7ac0dc071347ff77d805ae) | `6700f5e00542b280e53554c8fd1da2879314fc5a` | Share spline updates, drawing codecs and regression fixtures |
| [`b6a09628a`](https://github.com/LibreCAD/LibreCAD/commit/b6a09628a88e1bf5ec9059567e358312d0f9854b) | `9552d06a1c976fbdda7ac0dc071347ff77d805ae`<br>`895b64de010f7939a78be3e9b3b31618822c17f5` | Merge master through #3421 and preserve drawing and template filters |
| [`f7a712243`](https://github.com/LibreCAD/LibreCAD/commit/f7a712243f13c3f9dda1da1290d184611af7bd1a) | `b6a09628a88e1bf5ec9059567e358312d0f9854b` | Reuse the native and control drawing fixtures in dock tests |
| [`c44c5057f`](https://github.com/LibreCAD/LibreCAD/commit/c44c5057f191d24db18b41c5330f1aa32082e68b) | `f7a712243f13c3f9dda1da1290d184611af7bd1a` | Share DWG field handling, spline dashes and import test setup |
| [`1e24ea14e`](https://github.com/LibreCAD/LibreCAD/commit/1e24ea14e3f1c56f37b0c25d380a6fde61fb1cba) | `c44c5057f191d24db18b41c5330f1aa32082e68b`<br>`56dee25301789d9c57334cfc3c9a07931396b226` | Merge master through #3427 for the template picker test |
| [`27d08a364`](https://github.com/LibreCAD/LibreCAD/commit/27d08a364b38290dcd7fa4ec6b851b27aa1a0e33) | `1e24ea14e3f1c56f37b0c25d380a6fde61fb1cba` | Keep DWG field calls close to master and share elliptic arc setup |

### Offset feature review

[Draft #3428](https://github.com/LibreCAD/LibreCAD/pull/3428) published
[`e8f4b4a08`](https://github.com/LibreCAD/LibreCAD/commit/e8f4b4a08120addbd8d2e7ddd17f6deb94e079f5)
on parent `947d616173b6f0d674a72ba9c51b9f079083fdfa`. Only the plan and
archive changed. The [progress vector](#recent-published-commit-snapshots)
is unchanged, including D 0/8 and H 0/5. No milestones changed or reopened.

**Direct file tests.** On that revision, macOS arm64 Release with DWG
support and seed 3193 passed the ten [focused CTests](plan_offset_curve_2961.md#focused-verification).
The format matrix passed 22 cases and 60,923 assertions, persistence fixtures
55 and 40,912. [Update from Source](../librecad/src/lib/filters/tests/lc_offsetcurve_source_actions_persistence_tests.cpp)
passed 45 source and format combinations (4,968 assertions). A local copy
of that test substituted R2004, R2007, R2010 and R2013 in both formats.
All 72 additional combinations passed (9,108 assertions). The two
[correctness probes](plan_offset_curve_2961.md#reproduced-correctness-gaps)
failed separately on the same production code.

**Independent conversion.** Generate the nine-source drawings with
`LIBRECAD_DWG_FIXTURE_DIR` and `librecad_offset_properties_dialog_tests`
filtered by `[gui][dialog][offsetcurve][source][typed][matrix]`. Use ODA
File Converter 27.1.0.0 with `ACAD2018 DXF 0 1 '*.dwg'` on the six DWGs.
Set `LIBRECAD_ALL_FAMILY_ODA_DWG_DIR` and `LIBRECAD_ALL_FAMILY_ODA_DXF_DIR`
to the input and output directories. Both `librecad_offset_hostilefile_tests`
cases under `[external][oda]` passed (21,917 assertions). The
[18 stored pairs](../librecad/src/lib/filters/tests/testdata/offsetcurve_independent/README.md#oda-typed-source-round-trip-inputs)
intentionally have unrelated curves. The fresh files check source data,
attributes and spline geometry within tolerance.

Additional local checks went beyond those assertions.

- Reopen each fresh DXF through `LC_OffsetImportSession`. All nine sources
  were native in each direct LibreCAD DXF. After conversion, spline, line,
  arc and polyline remained native. Typed ellipse, spline points, parabola,
  bounded hyperbola and circle fell back with `NotCacheRepresentable`.
  Restoring only the original SPLINE flags (group 70) in diagnostic copies
  raised admission from four to five. Restoring only the original control
  coordinates (10 and 20) raised it to seven. Restoring both gave nine.
  Keep the [validation limits](../librecad/src/lib/offset_worker/lc_offsetworkerkernel.cpp)
  until any proposed change also rejects altered curves.
- Test schema 1 separately. All 12 converted short-arc cases from
  `[g-matrix][edit][dwg]` accepted a distance change from 0.5 to 0.25
  and reopened with that value. A full ellipse and an elliptic arc with
  semiaxes 40 and 20 also accepted a change from 5 to 8 and a second save
  and reopen via direct R2018 DXF, R2018 DWG and ODA-converted R2018 DXF.
  These results cover the tested drawings. Packaged UI and AutoCAD
  acceptance remain open.

### Follow-ups after #3193

On 2026-12-31 `master` was [`d4c18a90a`](https://github.com/LibreCAD/LibreCAD/commit/d4c18a90a0f4e97be866870b09346832f6f39203).
The [progress vector](#recent-published-commit-snapshots) is unchanged,
including D 0/8 and H 0/5. No closeout milestone changed or reopened.
These squash merges landed after [`947d61617`](https://github.com/LibreCAD/LibreCAD/commit/947d616173b6f0d674a72ba9c51b9f079083fdfa).
They are product, packaging or test work. They do not supply U2–U4, F2
or F3 evidence.

| Merge | Subject |
| --- | --- |
| [#3433](https://github.com/LibreCAD/LibreCAD/pull/3433) | Keep trimmed spline, parabola and hyperbola offsets editable |
| [#3435](https://github.com/LibreCAD/LibreCAD/pull/3435) | Resolve area offset picks by fill rule and bound region construction |
| [#3436](https://github.com/LibreCAD/LibreCAD/pull/3436) | Preserve exact lines and arcs in trimmed polyline offsets |
| [#3439](https://github.com/LibreCAD/LibreCAD/pull/3439) | Carry closed polyline Area offsets through Modify and the worker |
| [#3446](https://github.com/LibreCAD/LibreCAD/pull/3446) | Expose Area offsets and fill rules in both Modify panels |
| [#3447](https://github.com/LibreCAD/LibreCAD/pull/3447) | Trim Modify polyline offsets with checked Miter and Round joins |
| [#3448](https://github.com/LibreCAD/LibreCAD/pull/3448) | Extend Area offsets to circles, full ellipses and closed splines |
| [#3453](https://github.com/LibreCAD/LibreCAD/pull/3453) | Restore ARM64 AppImage builds and launch the offset worker through AppRun |
| [#3454](https://github.com/LibreCAD/LibreCAD/pull/3454) | Package the offset worker in the Snap and test it under confinement |
| [#3460](https://github.com/LibreCAD/LibreCAD/pull/3460) | Compile shared LibreCAD sources once for the qmake GUI and offset worker |
| [#3473](https://github.com/LibreCAD/LibreCAD/pull/3473) | Compile offset source geometry once and verify closed Area previews |
| [#3474](https://github.com/LibreCAD/LibreCAD/pull/3474) | Require a matching offset worker before Windows qmake deployment |
| [#3475](https://github.com/LibreCAD/LibreCAD/pull/3475) | Compile isolation helpers once for focused CMake tests |
| [#3477](https://github.com/LibreCAD/LibreCAD/pull/3477) | Check closed cubic Area previews in the AppImage view |
| [#3478](https://github.com/LibreCAD/LibreCAD/pull/3478) | Verify the Windows qmake GUI and offset worker on demand |
| [#3487](https://github.com/LibreCAD/LibreCAD/pull/3487) | Compile Qt resources once for focused offset and UI tests |
| [#3488](https://github.com/LibreCAD/LibreCAD/pull/3488) | Refresh Modify → Offset previews and prompts after option changes |
| [#3489](https://github.com/LibreCAD/LibreCAD/pull/3489) | Validate selected polyline segments before offset preparation |
| [#3490](https://github.com/LibreCAD/LibreCAD/pull/3490) | Check standalone arc rendering fields before encoding offset requests |
| [#3491](https://github.com/LibreCAD/LibreCAD/pull/3491) | Compile shared offset and entity replacement test cases once |
| [#3493](https://github.com/LibreCAD/LibreCAD/pull/3493) | Honor the trim preview test timeout for each worker request |
| [#3494](https://github.com/LibreCAD/LibreCAD/pull/3494) | Reject nonfinite arc painting angles in offset worker replies |
| [#3495](https://github.com/LibreCAD/LibreCAD/pull/3495) | Keep projected primitives out of Curve offset replacements |
| [#3497](https://github.com/LibreCAD/LibreCAD/pull/3497) | Check the Windows GUI, offset worker and Qt architecture in one PowerShell process |
| [#3503](https://github.com/LibreCAD/LibreCAD/pull/3503) | Keep safe miters on open straight polylines after corner trimming |
| [#3504](https://github.com/LibreCAD/LibreCAD/pull/3504) | Preserve editable spline offsets through exact Mirror and scale operations |
| [#3505](https://github.com/LibreCAD/LibreCAD/pull/3505) | Keep full ellipse offset previews visible during equivalent mouse moves |
| [#3506](https://github.com/LibreCAD/LibreCAD/pull/3506) | Keep the offset worker stop reason when reaping fails |

The two [correctness probes](plan_offset_curve_2961.md#reproduced-correctness-gaps)
remain the first code work. [#3500](https://github.com/LibreCAD/LibreCAD/issues/3500)
is addressed by #3503 for the reconstructed open straight polyline.
[#3501](https://github.com/LibreCAD/LibreCAD/issues/3501) is only partly
addressed: exact Mirror and uniform scale keep spline definitions, while
a control-point edit still drops them. [#3502](https://github.com/LibreCAD/LibreCAD/issues/3502)
still needs a packaged confirmation of ellipse Offset clicks.

## Earlier progress procedure (superseded)

This historical text is preserved for provenance only. Its example template contains old denominators; use the active plan's current vector and instructions.

**After every commit intended for the PR branch:** include a `Progress after this commit:` line
in the commit body naming completed, reopened or unchanged milestone IDs and
subplan IDs, plus the updated numerator, denominator and percentage for every
section, §2 total, overall milestones, closed gates, all 20 packet-milestone
fractions and all 20 packet subplan fractions. Report milestone changes and
subplan changes separately: a subplan may advance while its parent milestone
remains open. Update both complete vectors after every commit,
even when the 63-milestone and packet-milestone percentages are unchanged. Use the same
denominators and one-decimal rounding as the summary table;
report `x/21 (y%)` for closed gates, where
`y = 100 × x / 21`. If the commit only records planning, fixtures or other
non-qualifying work, report unchanged counts explicitly. Do not award a
milestone while required evidence is pending. Identify the exact tested code
SHA, test command, build configuration, selection, assertion/case counts and
result whenever the evidence or qualifying inputs change. After commit
creation, the next plan update adds its full SHA and parent and preserves the
progress line as that commit's immutable snapshot; later test evidence may
advance current cumulative status in a subsequent progress-bearing commit.
Assess any milestone affected or invalidated by the diff, then append
a snapshot even when counts do not change. Record each newly completed or
reopened ID with its durable evidence, command, result and tested SHA. Update
the summary table, headings, checklist and affected packet percentages. List
all active packet fractions in the commit body, including unchanged packets;
use the mapped checklist IDs as the numerator and denominator. Each milestone
remains open until all of its exit condition passes.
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

Copy a ledger row for each commit intended for the PR branch. A commit cannot
record its own final SHA in its tree, so its commit-body progress line is the
immediate record and the next plan-bearing commit adds the full SHA, parent,
state, counts and evidence to this table. Keep the summary at the latest
ledgered plan head; commit bodies carry current progress for commits since
that snapshot. Do not create a ledger-only commit after every implementation
step; include all intervening commit rows in the next planned commit. Record
`none` when milestone status did not change.

| Commit / parent and state | 1 | 2.1 | 2.2 | 2.3 | 2 total | 3 | 4 | 5 | Overall | Closed gates | Changed IDs and evidence |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| `{sha}` / `{parent}` (local or pushed) | {n}/9 ({percent}%) | {n}/9 ({percent}%) | {n}/9 ({percent}%) | {n}/6 ({percent}%) | {n}/24 ({percent}%) | {n}/9 ({percent}%) | {n}/12 ({percent}%) | {n}/9 ({percent}%) | {n}/63 ({percent}%) | {n}/21 ({percent}%) | {completed/reopened/unchanged IDs; durable evidence, command, tested SHA and result} |

Copy this complete progress line into every commit body, replacing every
placeholder even when it is unchanged. Name the exact subplan work units that
completed or reopened; `changed milestones = none` does not imply that the
subplan vector also stayed unchanged:

```text
Progress after this commit: changed milestones = {completed/reopened/none}; changed subplans = {completed/reopened/none}; §1 {n}/9 ({p}%); §2.1 {n}/9 ({p}%); §2.2 {n}/9 ({p}%); §2.3 {n}/6 ({p}%); §2 total {n}/24 ({p}%); §3 {n}/9 ({p}%); §4 {n}/12 ({p}%); §5 {n}/9 ({p}%); overall {n}/63 ({p}%); closed gates {n}/21 ({p}%); packets {1={n}/4 ({p}%), 2={n}/2 ({p}%), 3={n}/2 ({p}%), 4={n}/1 ({p}%), 5={n}/3 ({p}%), 6={n}/1 ({p}%), 7={n}/2 ({p}%), 8={n}/3 ({p}%), 9={n}/1 ({p}%), 10={n}/2 ({p}%), 11={n}/1 ({p}%), 12={n}/2 ({p}%), 13={n}/3 ({p}%), 14={n}/3 ({p}%), 15={n}/2 ({p}%), 16={n}/3 ({p}%), 17={n}/3 ({p}%), 18={n}/3 ({p}%), 19={n}/3 ({p}%), 20={n}/3 ({p}%)}; subplans {1={n}/4 ({p}%), 2={n}/2 ({p}%), 3={n}/2 ({p}%), 4={n}/3 ({p}%), 5={n}/7 ({p}%), 6={n}/6 ({p}%), 7={n}/3 ({p}%), 8={n}/3 ({p}%), 9={n}/3 ({p}%), 10={n}/4 ({p}%), 11={n}/4 ({p}%), 12={n}/3 ({p}%), 13={n}/3 ({p}%), 14={n}/4 ({p}%), 15={n}/17 ({p}%), 16={n}/4 ({p}%), 17={n}/4 ({p}%), 18={n}/3 ({p}%), 19={n}/3 ({p}%), 20={n}/3 ({p}%)}; evidence: {tested SHA, command, result or unchanged}.
```

For a commit that changes no milestone or subplan status, set both changed-ID
fields to `none` and still copy the complete percentages and current
denominators. A milestone or subplan can be reopened by a later commit; record
the resulting lower counts for that commit instead of preserving a stale
percentage.

The packet-progress table measures open milestone IDs assigned to each active
packet. At every commit recalculate all 20 packet fractions in the progress
line, even when only one packet is affected. Packet progress is a planning view
of the same 63 binary milestones, not an additional contribution to the
overall denominator. Do not count one milestone in two packets.

The post-commit ledger lives in this plan. A commit cannot contain its own
final SHA or future CI results, so its commit-body line is the immediate
progress record; add its full SHA and evidence to the next plan edit. The
branch's latest commit-body line is authoritative between plan edits. Keep the
summary table at the latest ledgered plan head and list every intervening
commit in the next substantive plan update. This avoids an extra ledger-only
commit after each implementation commit while still making progress explicit
for every commit. Final-candidate gates use the actual final head, not an
earlier passing head or a locally prepared merge.

Use this short procedure for each commit:

1. Start from the current 63-milestone counts and mark any acceptance evidence
   invalidated by the diff as reopened for this SHA.
2. Credit only checklist items whose exit conditions already have durable
   evidence on this commit or on still-applicable tested inputs. A commit that
   adds code without its required passing evidence leaves that milestone
   unchanged; a no-op or documentation commit still repeats the same counts.
3. Recompute section percentages, §2 total, overall percentage, closed-gate
   percentage, all 20 packet percentages and all 20 packet sub-plan
   percentages using their stated denominators. Never round intermediate
   ratios; round the displayed result to one decimal place.
4. Put the complete progress line, including both full 20-packet vectors, in the
   commit body. Name the tested SHA, exact command and result whenever evidence
   changes; for plan-only commits write `documentation-only; no tests rerun`
   and identify which previously tested SHA remains applicable.
5. At the next plan edit, append this commit's full SHA, parent, local/pushed
   state, counts and evidence to the ledger, refresh the summary/checklist, and
   preserve every earlier snapshot. Progress can rise or fall on each commit.

This is a per-commit requirement, not a release-only summary. Before creating
each commit, draft its full progress line from the current checklists. Put the
line in that commit's body even when all counts are unchanged, and verify the
stored body after creation with `git show -s --format=%B HEAD`. For a multi-
commit change, calculate and record a separate post-commit snapshot for each
commit; do not carry the final result backward to an earlier implementation or
fixture commit. The commit body is the immediate snapshot for its own SHA. The
next plan-bearing commit appends the SHA/parent and evidence row for every
intervening commit, without rewriting their original progress values.

Use this commit-close checklist in order:

1. List every planned and incidental work unit as `complete`, `still open`, or
   `reopened`; cite the exact subplan ID and parent milestone ID.
2. Recheck changed paths against evidence dependencies. If code, fixture,
   configuration, toolchain, input or platform changed, reopen only the rows
   whose evidence no longer applies, and state why unaffected receipts remain
   valid.
3. Credit a subplan unit only at its own exit condition. Credit a milestone
   only when its full checklist is satisfied. Record a failed or incomplete
   check as open; do not round partial work into completion.
4. Recompute the section, gate, packet-milestone and packet-subplan vectors
   from the checklist IDs, not by adding displayed percentages. Use
   `round(100 * completed / total, 1)` independently for each displayed ratio.
5. Put the complete vectors and exact evidence delta in the commit body.
   Include the exact tested source SHA, build type, selector/command, case and
   assertion counts, result and receipt path for new test evidence. For a
   plan-only commit, explicitly state `documentation-only; no tests rerun`.
6. After creating the commit, inspect its body and diff. In the next plan edit,
   add the immutable commit row and carry its accepted evidence into the
   current snapshot only if its inputs still apply.

When one commit includes multiple independent work units, show each unit's
counter effect separately before showing the rolled-up vectors. Example:
`15.13 complete (+1/17); U1.b remains open; packet 15 remains 0/2; §4 remains
1/12; overall remains 16/63`. This prevents subplan progress from being
mistaken for a closed milestone and makes a no-change commit auditable.

## Completed gate checklist

| Gate and parent condition | Three binary milestones |
| --- | --- |
| C1 — cache policy (§1 item 1) | ☑ **C1.a** Maintainer decision: regenerated output is the admission oracle; an admitted serialized net remains the opened geometry. Any failed check follows the existing ordinary-spline fallback and preserves the visible saved curve. <br> ☑ **C1.b** XY controls must be within four ULPs per coordinate and each control-point displacement must be at most `8 × DBL_EPSILON × regenerated XY bounding-box diagonal`; no drift is accepted for a zero-size scale. <br> ☑ **C1.c** Degree, type, flags, point count/order/validity/Z, knots, weights, fit data, tolerance, tangents and saved-open metadata remain bit-exact. Thus knot multiplicities, seam locations and branch ordering remain fixed; endpoint/control displacement is bounded by the same XY rule. For unit-weight degree-1/3 splines, derivative-control displacement is bounded by `2 × degree × pointBound / positive knot interval`; existing one-sided seam derivatives and discontinuities are retained. A one-ULP XY-only stale cache is accepted when both bounds pass because it is indistinguishable from cross-platform rounding; even a one-ULP metadata change is rejected. Nonfinite, reordered, malformed or materially different input falls back. Schema-1/2/3 payload shapes are unchanged. |
| C2 — admission tests (§1 item 2) | ☑ **C2.a** On exact code SHA `06681eab23281f367d619c2f475f972b2dfcf61e`, the tracked nine-carrier witness passes with all nine native and serialized nets preserved; signed-side spline/fit-point coverage passes. <br> ☑ **C2.b** On exact code SHA `bc59dd3fabda248a410ae78e1b2efbfd08f534cd`, transformed/fractional admission passes (50 assertions) and high-origin local-scale refusal passes (115). <br> ☑ **C2.c** Full Release matrix passes on exact code SHA `c3848c0cc3536e65d581266b980952df4964b96b`: bounded boundary 115, transformed/fractional 50, reordered/malformed/non-finite refusal 72, zero-scale exact-only 286, repeated-knot topology refusal 33, periodic seam drift 158, staged fallback preservation 179, and malformed schema/raw carrier fallback 146 assertions (1,039 total). Refused inputs leave the supplied saved cache unchanged; staged refusal preserves the visible ordinary spline. |
| C3 — implementation and platforms (§1 item 3) | ☑ **C3.a** The bounded-drift rule and focused boundary regression pass on exact code SHA `06681eab23281f367d619c2f475f972b2dfcf61e`. <br> ☑ **C3.b** On exact SHA `6e4fb13b22948c5a3e56c85a7956a43fd548b01c`, the Release request/result/client, typed-source, DXF/DWG, schema and fallback matrix passes (561,483 assertions); binary and helper hashes are under §1. <br> ☑ **C3.c** On the then-current PR branch head `c7298aa72ed09d2f2e9f647b9728f2400977c362` (product source `d7153f6f9052f488504f08f7051d195fc4d76268`), DWG/DXF run `47016297775` passed Linux job `143946621241` and Windows x64 job `143946620767` (163 assertions each) and retained receipts/artifacts that identify PR merge candidate `427750c3c92699d9746ed6d4762a1c20c57bcd23`. Both match the pinned input, cache fingerprint, attributes and native-editable restore/undo/redo/save-state outcomes. Receipt/artifact digests are in the current payload section. Windows ARM64 does not run C3.c. |
| S1 — knot and closed files (§3 bullet 1) | ☑ **S1.a** Specify changed-open knot semantics and pass no-op, invalid-input and atomic changed-open setter cases in `librecad_tests '[RS_Spline]'`. <br> ☑ **S1.b** Define stored-vector indexing, preserve valid noncanonical wrapped layouts, propagate periodic aliases, and publish accepted closed edits atomically; evidence is commit `f3685807a6c1a0bf8128185311f7556a41f081f5`. <br> ☑ **S1.c** Pass edited first/interior/tail save/reopen checks across DXF and enabled DWG revisions, preserve the sampled locus and raw fields, and qualify marker fallback controls on exact code SHA `90af4cee21523fdcfaf0e5edc8adb48035b5d131`. |
| S2 — display and export (§3 bullet 2) | ☑ **S2.a** Specify break, seam and capacity behavior and preserve a gap witness plus continuous and genuine-seam controls. <br> ☑ **S2.b** Pass displayed-child and hit-test cases without false chords, including bounded 4,096/4,097-component behavior. <br> ☑ **S2.c** Pass R12 export or explicit failure tests, including the vertex cap, existing-output preservation and continuous/closed controls. |
| S3 — mirror (§3 bullet 3) | ☑ **S3.a** Record fixed-axis, derived-state and floating-point behavior, including no-op and exception expectations; baseline witness is pinned below. <br> ☑ **S3.b** Pass the chosen mirror implementation with alias, signed-zero, rounded-away and nontrivial transformation tests on exact code SHA `2199a1ecc3585121be9855e4bf7a924307aa3644`; Release and scoped ASan/UBSan results are recorded below. <br> ☑ **S3.c** Pass the wrapped closed-fit/derived-state regression in Release and scoped ASan/UBSan, then pass the registered mirror CTest on Ubuntu x64, Windows x64 and Windows ARM64. Exact-SHA evidence is in the S3.c closeout record and ledger. |
| F1 — rebase (§5 gate 1) | ☑ **F1.a** Fetch and record upstream and PR heads and record the method for mapping rewritten commits. <br> ☑ **F1.b** Complete the rebase, record the old-to-new mapping, confirm upstream ancestry and compare the feature diff and working tree with intended changes. <br> ☑ **F1.c** Publish the accepted candidate and record the PR head and base SHAs with the completed mapping. |


### Completed parts of open gates

| Gate and parent condition | Original milestones |
| --- | --- |
| A1 — authority contract (§2.1 bullet 1) | ☑ **A1.a** Record the mixed-source default: when controls and fit points coexist, the serialized net, knots and weights define curve geometry and parameterization; fit points/tolerance remain source intent with no inferred edit parameters. Implemented on `80d101c30763112fb7462d0f96d38addef0e2a63`. <br> ☐ **A1.b** Specify how ambiguity, stale data and unavailable fit edits are presented while retaining the file curve. <br> ☐ **A1.c** Record the accepted behavior for open, closed and periodic inputs and the distinction between field binding and geometric validity. |
| A2 — unchanged fit files (§2.1 bullet 2) | ☑ **A2.a** Preserve the hash-pinned mixed-quadratic witness and independent evaluator, record the import result and pass the focused characterization on exact SHA `80d101c30763112fb7462d0f96d38addef0e2a63`. <br> ☑ **A2.b** Pass the unchanged mixed DXF import/export/reopen regression for controls, knots, weights, fit points, tolerance, attributes and independent locus under the A1.a behavior on exact SHA `80d101c30763112fb7462d0f96d38addef0e2a63`. <br> ☐ **A2.c** Pass genuine-edit and stale-payload behavior plus supported DWG, closed/periodic, attributes and tangent-constrained round trips. |
| A3 — verifier (§2.1 bullet 3) | ☑ **A3.a** Specify verifier resource bounds, accepted inputs and atomic refusal; completed on exact code/test SHA `13d1cb79656e6739573f4aba7d35351891359167` with the 512-point API boundary, DXF/DWG file-path and no-publication refusal matrix, and same-SHA Release plus scoped ASan/UBSan qualification. <br> ☐ **A3.b** Pass degeneracy, overflow, fractional, high-origin, tiny-curve and ambiguous-branch tests against independent expectations. Exact-SHA evidence: on `fca96c7359f9e08336fd680f4f94f6216249dcc1`, independent quadratic Bezier at origin `1e16`, local control-net comparison, finite-input and local-overflow refusal with complete state preservation; on `43fb561d729ba169732bd1b8c63461e11c75e0b3`, degree-clamped and duplicate-degenerate outcomes plus fractional cubic Bezier and scale-aware checks at `1e-8`, `1` and `1e8`. Release and scoped ASan/UBSan fit-point selectors pass. Ambiguous/stale-source outcomes keep A3.b open. <br> ☐ **A3.c** Qualify the selected verifier or equivalent policy with stale-data, resource-limit and unchanged-state refusal evidence. |
| U1 — Trim disposition (§4 bullet 1) | ☑ **U1.a** Preserve a durable inventory of each original miss, diagnostic conditions and associated receipts in [the Trim observation inventory](offset_curve_trim_observation_inventory.md) and hash-pinned artifacts. <br> ☐ **U1.b** Record an attributable disposition for every observation, with a regression and fix for any reproduced defect. <br> ☐ **U1.c** Run and record affected Release and sanitizer selections and unpinned inventories when a relevant path changes, or document why existing evidence applies. |

## Historical completed subplan details

The original rows also mention their then-open follow-ups; use the active plan for current work.

| Packet | Original substeps and evidence |
| --- | --- |
| 5 — Fit-source decisions and verifier bounds | **5.1 — pending:** A1.b: record ambiguous/stale intent, unavailable-edit presentation and refusal behavior. **5.2 — pending:** A1.c: record open/closed/periodic behavior and distinguish field binding from geometric validity. **5.3.1 — complete:** benchmark existing interpolation at increasing point counts and select a measured ceiling, with host-specific limits stated. **5.3.2 — complete on `a30152f98a3870f3ca6e04d535ea62fb177cd324`:** add checked shared point/system/cell/work/workspace limits to ordinary and tangent `RS_Spline` interpolation; preserve the legacy void API and add a result-returning entry point. Release library build passed. **5.3.3 — complete on the same SHA:** apply the budget to fit-only import and cubic write verification; refuse invalid/over-limit input before publishing entities, preserve serialized control nets when fit metadata is declined. Release library build passed. **5.3.4 — complete on `1aaa21dbc9d4fcecdc6293e635e2d52b2c09422f`:** exact-SHA Release regressions accept the 512-point ordinary and tangent solves, reject 513 points, test maximum and maximum-plus-one system dimensions plus a `SIZE_MAX` pair, and verify full spline/binding/bounds/display preservation after refusal. Focused budget selection passed 1,044 assertions; the full fit-point selection passed 1,308 assertions in 12 cases. **5.3.5 — complete on `13d1cb79656e6739573f4aba7d35351891359167`:** exact-SHA Release selector passed 74 assertions / 2 cases and registered CTest passed 1/1; the same focused selector passed 74 assertions / 2 cases in scoped ASan/UBSan with leak detection disabled. Fit-only DXF imports accept 512 points and refuse 513, insufficient, incomplete and singular input without publishing a spline; oversized mixed metadata preserves the serialized control net and drops only fit intent; over-budget fit metadata writes through DXF and DWG R2018 as the retained raw net and reopens with unchanged geometry. Test runner and Release/sanitizer logs and SHA-256 values are recorded in the current progress section. |
| 7 — Verifier implementation and qualification | **7.1 — complete on `fca96c7359f9e08336fd680f4f94f6216249dcc1`:** center ordinary interpolation at the first fit point, restore solved controls to drawing coordinates, and pass the independent quadratic Bezier case at origin `1e16`; the prior solver fails the control-net comparison by 2.43 units. **7.2 — complete on the same SHA:** refuse invalid/non-finite fit points and finite inputs whose local subtraction overflows before publication; assert fit fields, binding, bounds and display children remain unchanged. **7.3 — complete on `43fb561d729ba169732bd1b8c63461e11c75e0b3`:** verify the degree-clamped quadratic control net and a valid degree-one constant curve for identical two-point input; invert a cubic Bezier independently from fractional chord/second-difference parameters and compare controls plus interpolated samples at scales `1e-8`, `1` and `1e8` with `128 × epsilon × scale` tolerance. Exact-SHA Release and scoped ASan/UBSan pass 1,405 assertions / 15 fit-point cases and the 38-assertion degree-clamp/degenerate regression. **7.4 — pending A1.b/c owner decisions:** resolve stale and ambiguous fit intent, then pin the branch witness and supported/refused outcomes. **7.5.1 — complete on `00b8719e73c8dc60a724044b744a803da34d2bf5`:** apply the shared 512-point cap before tangent-fit nearest-point verification; exact-boundary and 513-point refusal preserve geometry, display and fit fields. Exact-SHA Release passes 8 assertions / 1 case; scoped ASan/UBSan passes the same 8 / 1 with leak detection disabled. **7.5.2 — pending:** qualify stale binding, bounded-span outcomes and atomic refusal across source fields, display, bounds, undo state and destination file. **7.6 — pending:** run the complete affected Release and scoped ASan/UBSan matrix on the same exact source/test SHA; record commands, assertions, configurations, binary hashes and logs. |
| 9 — Authority binding | **9.1 — complete on `bf942592be1d327e58360cee2e3b0152c86db4df`:** mixed-source import and construction from copied data retain fit binding; the mutation matrix covers controls, knots, weights, fit points/tolerance, constrained tangents, degree/type, saved-open fields and closed/periodic flags. **9.2 — complete on the same exact-SHA Release run:** direct mutation of each listed field makes intent stale; supported control edits clear it; stale clone state stays stale after move; DXF export/reopen omits the old fit payload while preserving raw geometry and attributes. **9.3 — pending:** reconcile those results against approved A1/E1 contracts, then close any uncovered callback or source-capture path; keep E2.a open until the full gate exit conditions pass. |
| 15 — Trim disposition | **15.1 — complete:** reconcile every original observation to a durable inventory row, exact retained conditions and hash-pinned receipt references in [the Trim observation inventory](offset_curve_trim_observation_inventory.md). **15.2–15.14:** complete one attributable disposition per observation M-01–M-13 using the matrix below; reproduced product defects require a fix and regression before that row is credited. **15.15:** qualify the affected Release selection or document why existing exact-SHA evidence applies. **15.16:** do the same for the scoped sanitizer selection. **15.17:** rerun affected unpinned inventories or document input/SHA applicability for each inventory. |

## Completed packet details

| Packet | Commit-sized substeps and exit evidence |
| --- | --- |
| 1 — Cache decision and C2.a outcomes | **1.1 — complete:** C1.a records regenerated admission oracle, saved-net opened geometry and ordinary-spline fallback. **1.2 — complete:** C1.b records four-ULP coordinate and `8 × epsilon × XY bbox diagonal` per-control bounds. **1.3 — complete:** C1.c records exact metadata/topology, bounded derivative change, one-ULP XY admission, metadata rejection, malformed-data fallback and schema compatibility. **1.4 — complete on `06681eab23281f367d619c2f475f972b2dfcf61e`:** all nine tracked carriers are native and preserve their serialized nets; the signed-side case passes. |
| 2 — Cache admission tests | **2.1 — complete on `bc59dd3fabda248a410ae78e1b2efbfd08f534cd`:** transformed/fractional case (50 assertions) and boundary/high-origin case (115) pass. **2.2 — complete on `c3848c0cc3536e65d581266b980952df4964b96b`:** exact-SHA Release matrix passes bounded boundary (115), transformed/fractional (50), reordered/malformed/non-finite (72), zero-scale exact-only (286), repeated-knot refusal with unchanged net (33), periodic seam drift (158), staged fallback preservation (179), malformed schema/raw carrier fallback (146); 1,039 assertions total. |
| 3 — Cache implementation and format qualification | **3.1 — complete on `06681eab23281f367d619c2f475f972b2dfcf61e`:** bounded-drift implementation and op-8 boundary selection pass. **3.2 — complete on `6e4fb13b22948c5a3e56c85a7956a43fd548b01c`:** request/result/client (186; 470,956/35; 546), fit-source clients (43,074 + 9,477), typed-source file persistence (4,968; 7,980), supported binary DXF/DWG and no-edit/schema lanes (20,336; 616; 1,376; 512; 241), and staged/malformed/hostile fallback (192; 146; 163; 562; 152). Exact selectors, Release configuration, runner hashes and log checksums appear in §1. |
| 4 — Cache cross-platform qualification | **4.1 — complete on `72b1ef6cd6a9c121fac7a8cf1dc0c3f84b7a5fbe`:** macOS arm64 Release writer emits the tracked R2018 input byte-for-byte (19,781 bytes, SHA-256 `435d451cb2006b5584bee9df157cf90fe41553b2b9b9a36f7c3dbd3f68834d22`); cache fingerprint `7a35cffa0c8578d7`; local selector passes 163 assertions. **4.2 — complete:** Linux job `143946621241` in DWG/DXF run `47016297775` passed the C3.c selector (163 assertions), artifact retention and relocated-worker installation. Its receipt validates PR merge candidate `427750c3c92699d9746ed6d4762a1c20c57bcd23`, pinned input/hash, cache fingerprint, shared attributes and four native-editable states; artifact `15678739933` digest `sha256:f777c7c7b96875b741d21ca1d2787dee8ff6c7af2f21ef38dd81d7469fcffe65`. **4.3 — complete:** Windows x64 job `143946620767` in the same run passed the selector (163 assertions), profile step and artifact retention; its separate relocation step was still active at this snapshot. Receipt validates the same candidate, input/hash, cache fingerprint, attributes and four states; artifact `15683948346` digest `sha256:99092456901267a1560bac6d44626302e2db4197fe6f0cb930b4d01372fbdabd`. Full receipt and output hashes follow below. ARM64 job `143946621140` passed bounded tests and profiles but does not run C3.c; its relocation step was still active. |

## Earlier combined qualification

### Earlier combined implementation and qualification (superseded by the current handoff)

Code/test candidate `2c17c73fa2ef5630c3c648168051c03902844764` adds
status-bearing ordinary spline moves and checks exact ordinary spline leaves
through the actual INSERT transform sequence. The move refuses nonfinite
coordinate additions and complete collapse of an initially nonconstant control
net before mutation, and staged copy, paste, hatch and owned-group paths
propagate supported refusals. The INSERT preflight checks bounded stored data,
owned line display, transform results, lost display and total control-net
collapse before publication. Independent sibling and undo/redo cases pass.
Previously post-publication spline-collision fixtures now refuse before tables
are changed and permit later valid siblings; separate post-publication failure
coverage remains necessary. Nested INSERTs in specialized containers retain
legacy virtual-move behavior, and specialized descendants, partial rounding
loss, direct-move regenerated-display fidelity, batch-wide work and full E2
remain open. The tests are registered in existing bounded CTest selectors.

On the combined code and corresponding test inputs, macOS Release rebuilt the
affected targets and passed nine CTests, full spline-points plus arrow selection
4,953 assertions / 56 cases, text-source 1,258 / 16, spline 7,835 / 79 and copy
5,919 / 77. Logs under `/private/tmp/offset3193-wave4-final-release-` have
SHA-256: CTest `edef9e444fcf2056f3abacaa0fa0b6e2627dd2d416501e166951258d1cded23d`,
geometry `da516049cc5c4d09b3b12b51bb2cd86121f19772d8d5d039164eaa2c35e75e52`,
text `d872ad7176169c944f1408979f1f5ca48d4309d6561cf03071b66a1c0c168bcc`,
spline `4fbcb518ed44482a2f74b60a5fb11873dd229ccb59c98e63c4f8efa314f2a0e1`,
copy `a10d919602bb3b06b35782ce47b10d8d111b9253742e2ced4d0bbf8f5b78badb`.
The full rebuild and final incremental build log hashes are
`02d99452e368a2576cef9a0ac4a29e4d2cacf560d124415d4eb866c95b6cab90` and
`3c40abada968011bab5bfd38884f14023c57d1c3e9de4a1cf848d8f8d792e2c5`.

Scoped ASan/UBSan with matching final input hashes, prior qualified overlays,
leak detection disabled and halt-on-error passed spline-leaf plus clipboard
move 138 / 3, copy 5,919 / 77, move 38 / 2 and full spline 7,835 / 79.
The first two logs under `/private/tmp/offset3193-splineleaf-asan/` have SHA-256
`9d8d8be369fc0ce0eb43439c1a1f6253e8c8854e80e34986baa4967e357b2cae` and
`809f3c5093800838296a761534bbe50050b3e62b5281bf7a3f5ecad394affc10`;
move and full-spline logs under `/private/tmp/offset3193-move-asan/` have
`b0db817d5caf849e9a1bed358edd6713f034f65e5d238cd288c9a74bd654e785` and
`c3f817e16f6ac269405a56c65093ef00c330ebf32c4a51d2aa271072f49e8f18`.
The pinned input manifest hash is
`8dc5f33e6415692aac33ae8e63ca1989a51387e7d57a1f91f4f7a1b0febcb14c`.
These are source-equivalent scoped overlays, not a clean sanitizer build; the
new PR head still needs platform qualification. No aggregate milestone or D
unit closes; progress is 26/63 (41.3%), gates 7/21 (33.3%), D 0/8 (0.0%).

<a id="completed-cache-admission-c1c3"></a>
## Completed cache admission (C1–C3)

## 1. Cache admission — 100.0% (9/9 milestones, 3/3 gates)

**Entry:** policy C1, admission milestones C2.a–C2.c, and implementation
milestones C3.a–C3.c are complete on the PR candidate. Linux and Windows x64
exact-head selectors passed in DWG/DXF run `47016297775`; receipts bind to PR
merge candidate `427750c3c92699d9746ed6d4762a1c20c57bcd23`. Historical receipts
remain separately identified below.
**Owner:** geometry implementer; platform operators supply cross-platform
receipts. **Code:** `LC_OffsetWorkerKernel::validateSourceCache` in
`librecad/src/lib/offset_worker/lc_offsetworkerkernel.cpp` regenerates and
combines the source result, requires exact non-control metadata, and admits XY
control-point drift only within the recorded ULP and scale-aware displacement
bounds. It then validates the original saved spline as canonical; the saved
net remains the opened geometry. **Tests:**
`librecad/src/lib/offset_worker/tests/lc_offsetworkerkernel_tests.cpp`; reuse
`offset worker op8 admits only canonical caches with bounded control-point drift`
and `spline and fit-point caches promote on both signed offset sides`. The new
boundary coverage exercises one and four ULPs accepted, five ULPs and a
one-ULP knot change rejected, and a high-origin coordinate perturbation
rejected by the local-scale limit. Exact-SHA Release validation on
`06681eab23281f367d619c2f475f972b2dfcf61e` passed the boundary selection
(115 assertions), the signed-side selection (150 assertions), and the
staged-import fixture (863 assertions; all nine carriers admitted with saved
nets preserved). Build and test commands, platform and results are recorded in
the current commit ledger below.

**Exact-SHA build and test receipt:** SHA
`06681eab23281f367d619c2f475f972b2dfcf61e`, macOS arm64, AppleClang 21.0.0,
Release, `BUILD_TESTS=ON`, full/integration/format/cross-read test registration
disabled for this focused build. Configure with:

```sh
cmake -S . -B /private/tmp/offset-3193-cache-drift-release \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTS=ON \
  -DLIBRECAD_REGISTER_FULL_TESTS=OFF \
  -DLIBRECAD_REGISTER_INTEGRATION_TESTS=OFF \
  -DLIBRECAD_REGISTER_FORMAT_TESTS=OFF \
  -DLIBRECAD_REGISTER_CROSS_READ_SMOKE=OFF
cmake --build /private/tmp/offset-3193-cache-drift-release \
  --target librecad_offset_worker_kernel_tests -j 4
cmake --build /private/tmp/offset-3193-cache-drift-release \
  --target librecad_offset_hostilefile_tests -j 4
```

The exact selectors and counts on `06681eab23281f367d619c2f475f972b2dfcf61e`
are: op-8 bounded-drift boundary, 115 assertions; signed-side spline/fit-point
cache, 150 assertions; staged-import cache witness with
`QT_QPA_PLATFORM=offscreen`, 863 assertions. All three passed; the witness
admitted all nine carriers. On exact code SHA
`bc59dd3fabda248a410ae78e1b2efbfd08f534cd`, transformed/fractional op-8 passed
50 assertions and the boundary/high-origin selection passed 115. On exact SHA
`78fcf77823427dd478ed6c6367e33a4fc5ccae99`, Release selections passed: reordered
and malformed cache refusal (72 assertions), wrapped periodic source/cache with
seam drift (158), staged fallback preserving visible controls/knots (179), and
malformed schema/raw carrier fallback (146). On exact SHA
`c3848c0cc3536e65d581266b980952df4964b96b`, after building both
`librecad_offset_worker_kernel_tests` and `librecad_offset_hostilefile_tests`,
all eight Release selections passed in the same configuration and build
`/private/tmp/offset-3193-cache-drift-release`: bounded boundary (115),
transformed/fractional (50), reordered/malformed/non-finite refusal (72),
zero-scale exact-only admission/refusal (286), repeated-knot topology refusal
with unchanged input (33), periodic seam drift (158), staged fallback geometry
preservation (179), and malformed schema/raw carrier fallback (146), totaling
1,039 assertions. Both staged-import selectors used
`QT_QPA_PLATFORM=offscreen`. `git diff --check` passed before the implementation
commit; this cache-only matrix is distinct from the C3.b protocol and file
qualification below.

**C3.b exact-head Release receipt:** SHA
`6e4fb13b22948c5a3e56c85a7956a43fd548b01c`, macOS arm64, AppleClang 21.0.0,
Release, `BUILD_TESTS=ON`, format/worker CTest registration disabled; all six
targets were built from this head in
`/private/tmp/offset-3193-cache-drift-release`. Seventeen focused selectors
passed, 561,483 assertions total: op8 request 186; full reply suite 470,956
assertions / 35 cases; joined op8 client 546; repeated fit-point cache admission
43,074; near-coincident fit-point placement cache admission 9,477; five-format
source-action persistence 4,968; 44-source DXF/DWG typed-cache save/reopen/
second-save 7,980; physical-side/reserved-flag matrix 20,336; binary R14/R2018
DXF admission 616; actual R2000/R2018 DWG EED admission 1,376; no-edit typed
schema save/reopen 512; unknown-schema ordinary preservation 241; staged cache
refusal fallback preserving geometry 192; malformed-schema/raw-carrier fallback
146; noncanonical-knot ordinary fallback 163; hostile DWG duplicate/weighted
carriers 562; binary-DXF raw-Z/duplicate-schema fallback 152. File and client
selectors ran with `QT_QPA_PLATFORM=offscreen`. The suite emitted DWG advanced
metadata/fixed-handle replay diagnostics in the flagged round trips; those
assertions passed, but they do not qualify arbitrary auxiliary DWG object replay.

Exact selectors: request `offset worker op8 transports source cache validation
requests`; result `[lc-offsetcurve][worker-protocol][reply]`; client `Worker
joined op8 validates a typed native source cache before materialization`,
`Repeated fit-point sources generate and admit typed worker caches`, and `Worker
cache admission preserves near-coincident chord placement variants`; source
persistence `I Update from Source preserves every typed source through five
DXF and DWG formats`. The file selectors are `G valid orientation physical-
side and reserved flags survive actual file round trips`, `G binary R14 and
R2018 reader fixtures reach actual native admission`, `G actual R2000 and R2018
DWG EED fixtures admit both exact carrier degrees`, `G no-edit save preserves
typed schema tail flags attributes and shared source tags`, `G unknown schema
remains raw ordinary metadata across no-edit save`, `typed offset source
survives real DXF and DWG file save reopen and second save`, `Staged offset
import keeps ordinary fallback when cache validation refuses`, `Staged offset
import reports malformed schema and raw carrier refusals`, `G noncanonical
knots are ordinary fallback rather than a normalized proof`, `G actual hostile
DWG EED duplicate or weighted carriers stay ordinary`, and `G binary hostile
raw Z and duplicate schema cannot acquire editability`. These selectors cover
schema-1 native import, emitted schema-2/3 typed-source data, unknown-schema
preservation, binary DXF R14/R2018, and DWG R2000/R2018.

Runner hashes: worker request
`6267a1a09ac2d39325e4748370cf09ad04f579053f854859bd3dd83fafb9107f`; worker
reply `7d6348fca403752da06048f92b43c124bfc49b71ae93aaeeebccf76868f9f95c`; worker
client `ab2fb017f61555f60a60b2b125d11e70900ebafa1f5f1f2df4de62d8f80bf167`;
source persistence `85445ded0d2fc9d34e91efd284cb0870e9335577ee1b2f90430a4638e4ec7be6`;
persistence `8e31a6854c4930a758276f8a2b1f4ece51c2f6ba5464f269b03d05be10d15ec1`;
hostile file `f822553b35d6587202ea8af566fe7a94d51f7e0f2c1ad7cbd5202f91d88fbb55`;
worker helper `320949743c6b9673e02eda7ddb48cb00391c482465a5788d35cbd69abe6e7f92`.
Retained C3.b logs are under `/private/tmp/offset3193-c3b-head-6e4fb/`; their
SHA-256 index is `client-fitpoint-cache.log`
`b15ba4fce94564f881580cf00d9852926ac6aff6a78d422da6b2b3bdc5432208`,
`client-nearcoincident-cache.log`
`cbab27a2f58e214d890269693fc8766fbb04e6de2755d7ef4b36bc9f698cd494`,
`typed-source-file-roundtrip.log`
`a19ced6560b4e8b6da73d86e5adace8eb8f2a22a22be8ee2ef3435c983ac112c`,
`staged-fallback.log` `3ea2eac2556e390fd1ea350e8036de69900ff397b1ef7b10bf6b1d8434f25c17`,
`staged-malformed.log` `22472a3f5b6470a95685ee80042b53b6a87e0eb08dd4696b7b05385b24c47018`,
`persistence-noncanonical-knots.log`
`40c92010455e65f85523dfedf76acc6efcb531eb8c4a98739b79f4bb11122fb7`,
`persistence-hostile-dwg.log`
`6772a0a1da2b945a23b6ddb9bc18deb97d7314bc05e98b39575d33509ae8caeb`, and
`persistence-hostile-binary-dxf.log`
`4e9ce5cb3f3cb89e4a79d9252d7380dc4424cd9e85e35525b93f2bad5169f827`.

**C3.c macOS fixture and exact-SHA local receipt:** The fixture writer in
`lc_offsetcurve_source_actions_persistence_tests.cpp` creates the native
ellipse carrier with `RS_Ellipse` and `LC_OffsetCurve::create`; no external
helper is involved. It ran on macOS arm64 with AppleClang 21.0.0, Release,
`BUILD_TESTS=ON`, using the source-persistence test runner built from exact code
SHA `72b1ef6cd6a9c121fac7a8cf1dc0c3f84b7a5fbe`. The writer reproduced the
tracked R2018 fixture byte-for-byte: SHA-256
`435d451cb2006b5584bee9df157cf90fe41553b2b9b9a36f7c3dbd3f68834d22`, 19,781
bytes. The exact-SHA Mac selector
`[lc-offsetcurve][c3c][platform-fixture]` passed 163 assertions. It admitted
the native carrier, restored the original ellipse, undid and redid the action,
and reopened all four saved states with cache fingerprint
`7a35cffa0c8578d7`, the same definition and layer/pen values. Its four output
SHA-256 values, in state order, are `a143e18123925b91a20137af955fdf471578463fd9cc4f1b1ecfbefe600d6673`,
`0bc660f6e1b30c5b5ff63f813138fd1d8a7e3f0794fe8ea8ddf21d8bb0732619`,
`420ab195f8dac5e2bb1ac65fffd84c095c503ee0db89d93175b4b2481955be5d`, and
`0bc660f6e1b30c5b5ff63f813138fd1d8a7e3f0794fe8ea8ddf21d8bb0732619`.
Runner SHA-256 is
`ea7b82f48542d761ea55ee21f118ce570531b60a04d50e56664d07e67e840c1d`; retained
log SHA-256 is
`3933a77b9b629946fffaf53a298a3c8692ba1fcb659d147b74d1c65015005eeb`, and
receipt SHA-256 is
`53ab85c0d07cc81944ffe9b7dd50deedfc54202d94fa186a9a99f4be457adcb4`. The
files are under `/private/tmp/offset3193-c3c-macos-fixture/`. This qualifies
fixture provenance and the local leg. Linux and Windows x64 exact-head receipts from
`83602ce0ff7b302721476cc10aaa348286b4a0e1` are historical. The fresh Linux
and Windows x64 receipts from run `47016297775` bind to merge candidate
`427750c3c92699d9746ed6d4762a1c20c57bcd23` and are detailed below.

The durable witness is
`librecad/src/lib/filters/tests/testdata/offsetcurve_cache_repro/offset-source-picker-all-families-r2018.dxf`
(SHA-256 `dc8908f98abe325b415ede46efbf76989473a36623cbd7253f04e1ff8ac1c12d`);
its README records the generator, per-handle field dimensions and Linux
comparison. The source has nine carriers (handles `74`–`7C`); six failed exact
cache admission in the Linux probe, differing in 1–9 control coordinates, by
at most `8.881784197001252e-16` per coordinate. Degree, flags, knots and
weights match bitwise. Some have open flags with coincident endpoint controls
or high knot multiplicity. The exact-hash file was regenerated on macOS, but
the original scratch artifact's authoring platform is unknown. A stale
one-ULP cache cannot be distinguished from roundoff by the present metadata,
which is why this policy explicitly treats one-ULP XY-only staleness as
indistinguishable from benign regeneration drift. All six observed carriers
pass the selected four-ULP and local-scale limits; the three exact carriers
continue to pass. The real staged-import regression at
`[lc-offsetcurve][import-session][typed-source][cache-witness]` verifies the
file hash, each source kind, all-nine native admission, and preservation of the
serialized net. Exact-SHA Release on `06681eab23281f367d619c2f475f972b2dfcf61e`
passes this fixture with 863 assertions and the signed-side case with 150
assertions, completing C2.a. C2.b is complete on exact code SHA
`bc59dd3fabda248a410ae78e1b2efbfd08f534cd`: its transformed/fractional case
passes 50 assertions, and the boundary selection's high-origin refusal passes
within 115 assertions. Linux and Windows x64 file selectors passed on the
previous candidate; their four-state receipts are preserved above as historical
provenance. Both selectors must pass again on the same rebased candidate before
C3.c closes.

1. **Complete (C1.a–C1.c):** regenerated output is the admission oracle; the
   serialized spline is the opened geometry after admission. Require exact
   degree/type/flags, control count/order/validity/Z, knot vectors, weights,
   fit points/tolerance/tangents and saved-open metadata. Allow XY-only control
   drift up to four ULPs per coordinate and per-point Euclidean displacement
   `8 × epsilon × diagonal(regenerated XY control bbox)`. A zero or nonfinite
   scale admits no drift. Exact knot data preserves branch order, multiplicity
   and seam parameter location. For unit-weight degree-1/3 nets, the derivative
   control perturbation is bounded by `2 × degree × pointBound / positive
   knot interval`; preexisting one-sided seam derivatives remain unchanged in
   topology. A one-ULP XY-only stale cache is accepted only if both bounds pass;
   a metadata ULP, malformed value, reordered net or material difference falls
   back to the ordinary representation. Schema-1/2/3 shapes remain unchanged.
2. **C2.a–C2.c complete:** the pinned witness passes all-nine native admission
   and exact serialized-net preservation (863 assertions); signed-side
   spline/fit-point coverage passes (150). C2.b passes transformed/fractional
   admission (50) and boundary/high-origin refusal (115). The exact-SHA
   `c3848c0cc3536e65d581266b980952df4964b96b` Release matrix adds reordered,
   invalid-weight, truncated-knot and non-finite preflight negatives (72),
   zero-bbox exact-only admission/refusal (286), valid repeated-knot topology
   mutation refusal with unchanged input (33), periodic seam drift (158), and
   staged fallback field preservation (179 and 146). These eight selections
   total 1,039 assertions on one SHA. The ULP boundary case rejects five ULPs;
   the high-origin case rejects a one-ULP change that exceeds the scale bound.
   C3.b is complete on `6e4fb13b22948c5a3e56c85a7956a43fd548b01c`; C3.c's
   macOS-authored fixture and exact-SHA local Mac edit/undo/redo/save/reopen
   selector are implemented in `72b1ef6cd6a9c121fac7a8cf1dc0c3f84b7a5fbe`.
3. **C3.a–C3.c complete on the rebased PR candidate:** source regeneration,
branch/representability checks, resource limits, atomic fallback and schema-
1/2/3 source/file lanes remain qualified on their named implementation SHAs.
The exact-head Linux and Windows x64 selectors in run `47016297775` each passed
163 assertions and retained receipts bound to PR merge candidate
`427750c3c92699d9746ed6d4762a1c20c57bcd23`; see the current payload section
for hashes and artifact identities. Refused cache inputs continue to retain the
saved visible net under the C2.c fallback tests.

<a id="completed-spline-gates-s1s3"></a>
## Completed spline gates (S1–S3)

## 3. Other spline correctness — 100.0% (9/9 milestones, 3/3 gates)

**Entry:** each bullet can start independently after its behavior is specified.
**Targets:** `librecad/src/lib/engine/document/entities/rs_spline.cpp`,
`lc_splinepoints.cpp`, `librecad/src/lib/engine/rs_vector.cpp` and the adjacent
`librecad/src/lib/engine/document/entities/tests/rs_spline_tests.cpp` and
`lc_splinepoints_tests.cpp`. The shared `librecad_tests` target covers
broad `[RS_Spline]`, `[LC_SplinePoints]` and closed SPLINE file selections.
The S3.c regression in `rs_spline_tests.cpp` passed exact-commit local Release
and scoped ASan/UBSan selections. Its dedicated `librecad_spline_mirror_tests`
micro target is registered in the bounded platform workflow. Run
`46835705029` records CTest test 51 passing on Ubuntu and Windows ARM64
and a successful Windows x64 bounded CTest step. Do not count earlier broad
`[RS_Spline]` selections again as S3.c evidence; no S3.c implementation or
qualification work remains.
Preserve the landed exact no-op, explicit control/weight/knot-vector edits,
endpoint and covered identity/rounded-away transform cases. For rejected
edits compare the complete state before and after. For accepted edits check
validation, evaluated geometry,
bounds, length and save/reopen where applicable.

- **Knot mutation and closed round trips:** **S1.a and S1.b complete.** S1.a's
  changed-open setter evidence is in `bb8c08945`. S1.b's wrapped-closed
  transaction is in pushed commit `f3685807a6c1a0bf8128185311f7556a41f081f5`.
  It addresses `setKnot` by stored `knotslist` index, propagates edits across
  periodic phase aliases (including period-boundary updates), preserves a
  valid noncanonical tail instead of regenerating it, and publishes only a
  validated candidate with unchanged seam status. Invalid candidates and
  allocation/length failures leave the live state untouched; fit intent is
  cleared only for an accepted real edit. Release and scoped ASan/UBSan runs
  each passed `[RS_Spline]` (4,027 assertions / 43 cases) and
  `[curve-offset][d1][persistence][r12]` (2,919 / 7); sanitizer leak detection
  was disabled. S1.c is complete in exact-tested commit
  `90af4cee21523fdcfaf0e5edc8adb48035b5d131`: the versioned marker restores the
  validated wrapped subtype for edited closed-file round trips where ordinary
  closure/periodic recognition cannot recover it, while absent or invalid
  markers retain the legacy import path. Release and scoped ASan/UBSan results
  and geometry evidence are in the S1.c qualification tables. See
  `/private/tmp/offset-3193-setknot-noop-evidence/`,
  `/private/tmp/offset-3193-setknot-proof/README.md` and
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
- **Mirror and floating-point edge cases:** current call sites are
  `LC_SplinePoints::mirror` in `lc_splinepoints.cpp:1565`,
  `RS_Spline::mirror` in `rs_spline.cpp:1259` and `RS_Vector::mirror` in
  `rs_vector.cpp:362`. Both entity methods snapshot axis points, transform
  stored points and constrained tangents, then call `update()`. For
  `LC_SplinePoints`, `update()` invokes `updateControlPointsUI()` before
  `calculateBorders()`; the first step can refit controls from fit points.
  Unlike move/rotate/scale/shear, mirror had no no-op guard. Its shared vector
  result was a function-static object. The current implementation is at exact
  code SHA `2199a1ecc3585121be9855e4bf7a924307aa3644`; `LC_SplinePoints::mirror`
  applies integer-only binary64 eligibility checks and skips `update()` only
  when ordered point/tangent transforms preserve every stored bit. It refreshes
  bounds and cached length through `calculateBorders()`. `RS_Vector::mirror`
  now returns its degenerate sentinel from thread-local storage. The code keeps
  the existing arithmetic order and changed-geometry update path.

  **S3.a behavior decision:** for `LC_SplinePoints`, a finite valid geometry
  with a nonempty control net and a valid nondegenerate axis is a no-op when
  the existing ordered point and tangent mirror operations leave every stored
  point/tangent bit-identical. Fit mode must be complete unless the entity is
  cut or in control mode. Fixed-axis and nonzero rounded-away cases satisfy
  this contract. A no-op preserves fit/control/tangent representation and
  tangent constraints, skips virtual `update()` and refreshes borders plus
  cached length through `calculateBorders()`, matching the existing identity
  and rounded-away transform guards. A signed-zero bit change is a real
  change. Degenerate axes, invalid/nonfinite data, incomplete fits, empty
  control nets and any changed point/tangent retain the old `update()` path.
  Axis arguments remain snapshotted before mutation. For `RS_Vector::mirror`,
  the degenerate sentinel is thread-local; same-thread returned-reference
  behavior remains, while different threads receive distinct sentinel
  objects. Mirror arithmetic order is unchanged. The no-op preserves incoming
  rounding mode and raised flags; flags caused by the mirror arithmetic remain,
  while flags caused only by the skipped refit are outside the no-op contract.

  **Baseline:** test patch SHA-256
  `f76aec1e77e16aa30545b43910678f6621766517a390a986eb2e305d1e3889fd` was run
  against original production source SHA
  `cf5595604a383064891c494ff8fa817b51d3b82d`. Release
  `librecad_tests '[LC_SplinePoints][mirror]' --reporter compact` had 54
  assertions: 39 passed, 15 failed across fixed-axis fit, cut/control derived
  state, closed-fit and rounded-away preservation. Release
  `librecad_tests '[RS_Spline][mirror]' --reporter compact` had 5 assertions:
  4 passed, 1 failed because both threads received the same degenerate
  sentinel reference. The ambient rounding/raised-flag control passed. The
  earlier `/private/tmp/offset-3193-mirror-study-proof/README.md` supplies
  additional exploratory evidence. The e447 candidate's floating preflight is
  not adopted; the implementation uses integer-only binary64 validation for
  the no-op guard and disables that optimization when the representation is not
  IEEE binary64.

  **Exact-SHA S3.b qualification:** commit
  `2199a1ecc3585121be9855e4bf7a924307aa3644` passed the following focused
  selections in both Release and scoped ASan/UBSan builds:

  - Release target build:
    `cmake --build /private/tmp/offset-3193-s1c-release --target librecad_tests -j 4`;
    `[LC_SplinePoints]` passed 3,614 assertions / 31 cases and `[RS_Spline]`
    passed 4,032 assertions / 44 cases.
  - Sanitizer target build:
    `cmake --build /private/tmp/offset-3193-s1c-asan --target librecad_tests -j 4`;
    the same selections passed with `[LC_SplinePoints]` 3,614 / 31 and
    `[RS_Spline]` 4,032 / 44. Runtime options were
    `ASAN_OPTIONS=detect_leaks=0:halt_on_error=1` and
    `UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1`; leak detection was
    disabled.
  - Durable log SHA-256 values: Release `[LC_SplinePoints]`
    `9312614f5a1bc9cc6c7b0881ccb3fa839f1f2a4462354ab2bb3a4b5d4fab96e5`,
    Release `[RS_Spline]`
    `4204e88cd5e833126de2e0fba239d1326e2b8597de5f11b28c5d8f314d682623`,
    sanitizer `[LC_SplinePoints]`
    `1239aa08896ed04972e96f04409a14455c41a4f4d1281f6e8b49e327cf896063`,
    sanitizer `[RS_Spline]`
    `5dfc3a01de966e3f6ca7339b58a1b687f138c848de036a85b8470aaa1f1adda8`.
    Logs are under `/private/tmp/offset-3193-mirror-*-2199a1e.log`.
  - This closes S3.b only. S3.c closed/derived/platform qualification remains
    open; these scoped entity suites do not claim full PR-head CI or every
    affected platform.

### Section 3 completed implementation record

S1.a–S1.c, S2.a–S2.c and S3.a–S3.c are complete. S3.c was delivered in three
reviewable steps: the wrapped-mirror regression landed in
`65e78bd2dae0a316b8da88b68c1e129e4b0e1f4e`; the focused CTest target and
Linux/Windows workflow wiring landed in `ad9ec0b749b8710261a7057e6f481c50f6eb0363`;
and `1de9992f8f49cd7cfb49bbbeb02d0c16499a9a32` corrected the Windows target
name exposed by the first run. Local focused/full Release and scoped ASan/UBSan
checks pass on the corrected code. Run `46835705029`, triggered by the
source-equivalent plan head `e57cd4ea947fbcf0da830d26ea7f7877911b236b`,
passes the CTest lane on all three supported native CI platforms. Ubuntu and
ARM64 logs show the named test passing; the x64 CTest step concluded success.
The x64 job remained in relocated-worker verification when this record was
prepared. The focused runner uses the existing micro-test and CTest mechanisms
without building the full application test runner in each CI lane.

Code and platform evidence recorded for this completed sub-plan:

- `rs_spline_tests.cpp` already contains `makeCanonicalWrappedData()` and
  `makeNoncanonicalWrappedData()`. The landed test uses both, and an open
  spline with retained closed/periodic flags; it checks data preservation,
  aliases, constrained tangents, bounds, display endpoints, same-parameter
  reflected locus and first-derivative reflection at each nonzero knot span.
- `add_librecad_filter_micro_test(target, source)` in `CMakeLists.txt` builds
  one LibreCAD-linked Catch2 translation unit. The landed target
  `librecad_spline_mirror_tests` compiles only `rs_spline_tests.cpp`; its
  integration CTest selector runs `[RS_Spline][mirror][wrapped] --reporter
  compact` from the source directory with `QT_QPA_PLATFORM=offscreen` and a
  120-second timeout. Local `ctest -N` discovers one match and the focused
  CTest command passes on the corrected candidate. The target is included in
  both the Linux and shared Windows build lists.
- The DWG/DXF workflow's applicable native test matrix is Ubuntu 24.04 x64,
  Windows 2022 x64 and Windows 11 ARM64. The five-platform Pixi workflow builds
  and checks installation, but does not run Catch2 tests; treat its macOS lanes
  as package-build evidence, not S3.c mirror-test coverage. Run `46835705029`
  was triggered by plan head `e57cd4ea947fbcf0da830d26ea7f7877911b236b`, whose
  code and workflow files are source-equivalent to corrected implementation
  SHA `1de9992f8f49cd7cfb49bbbeb02d0c16499a9a32`. Ubuntu job `143303575559`
  passed test 51/60 in 0.02 seconds; ARM64 job `143303575586` passed test
  51/59 in 0.06 seconds and completed successfully; Windows x64 job
  `143303575275` reports the bounded CTest step successful and remained in the
  unrelated relocated-worker step. The earlier run `46824869155` stopped
  Windows ARM64 before tests because of the target typo and provides no S3.c
  evidence.

| Commit step | Status / progress snapshot | Exact implementation and smallest useful diff | Required checks and exit evidence |
| --- | --- | --- | --- |
| S3.c.1 — geometry regression | **Complete**, commit `65e78bd2dae0a316b8da88b68c1e129e4b0e1f4e`; unchanged at 11/63 (17.5%), §3 8/9 (88.9%), 3/21 gates (14.3%). | Add `[RS_Spline][mirror][wrapped]` beside existing mirror tests. The canonical fixture must retain a continuous wrapped seam; the accepted noncanonical repeated-knot input must preserve its pre-existing seam gap. Keep the asymmetric x-axis reflection oracle independent from production mirroring. | Exact-commit Release and scoped ASan/UBSan `[RS_Spline]` passed 5,240 assertions in 45 cases; focused Release selection passed 1,208 assertions in one case. Log hashes are in the 65e ledger row. This proves local behavior only; no platform CI credit. |
| S3.c.2 — focused target and CI wiring | **Implemented**, commits `ad9ec0b749b8710261a7057e6f481c50f6eb0363` and `1de9992f8f49cd7cfb49bbbeb02d0c16499a9a32`; immutable progress at those commits remained 11/63 (17.5%), §3 8/9 (88.9%), 3/21 gates (14.3%). | The one-source micro-runner, integration CTest selector, Linux/shared-Windows build-list entries and corrected Windows target are committed. No source/test change was made after the local exact-SHA Release and ASan/UBSan runs. | Local CTest discovery finds one matching case; focused Release and ASan/UBSan each pass 1,208 assertions/1 case; full `[RS_Spline]` Release and ASan/UBSan each pass 5,240/45. PR run 46825689576 passed Ubuntu job 143270074907; its Windows jobs were superseded before CTest completed, and are not credited. The subsequent current-head results are recorded in S3.c.3. The failed pre-fix run `46824869155` is excluded. |
| S3.c.3 — exact-SHA qualification and plan closeout | **Complete**, credited in this plan update at 12/63 (19.0%); §3 9/9 (100.0%), 4/21 gates (19.0%). | Candidate code/workflow is source-equivalent to corrected SHA `1de9992f8f49cd7cfb49bbbeb02d0c16499a9a32`; exact PR-head workflow ran on `e57cd4ea947fbcf0da830d26ea7f7877911b236b`. | Local focused/full Release and scoped ASan/UBSan receipts are in the candidate ledger row. Run `46835705029` passed Ubuntu test 51/60 (0.02 s), ARM64 test 51/59 (0.06 s), and the Windows x64 bounded CTest step. This closes S3.c and the §3 gate. The x64 job had not finished its separate relocation verification when this evidence was captured; that broader result remains open under F2. |

## Earlier rebase receipt

### Earlier rebase receipt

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
changed commit IDs are listed in the [rebase map](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/offset_curve_2961_rebase_map.txt).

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
At the time this historical receipt was recorded,
`50574a31fbfa8d6f298a70d32bc2d5f3f6042e0e` was the latest pushed PR head and
completed S2.a/S2.b/S2.c. Exact-head CI and final-candidate validation remain open
for the candidate described by this receipt.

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

## Earlier completed detail moved from active plan

The following records preserve historical snapshots. References to material
“above” or “below” describe the original plan ordering; use the archive index
and current active plan for present acceptance requirements.

<a id="archived-c3c-payloads"></a>
## Archived C3.c cross-platform payloads

**Historical C3.c artifact payloads (`83602ce0ff7b302721476cc10aaa348286b4a0e1`):** Both Linux and Windows x64 receipts identify the pinned R2018 input as 19,781 bytes, SHA-256 `435d451cb2006b5584bee9df157cf90fe41553b2b9b9a36f7c3dbd3f68834d22`, cache fingerprint `7a35cffa0c8578d7`, and one ellipse carrier with native-editable states and ellipse counts `[0,1,0,1]`. Shared carrier attributes are layer `C3C_SOURCE`, RGB `[17,31,47]`, color flags `0`, line type `1`, and line width `50`. These prior receipts remain historical provenance for candidate `83602ce0ff7b302721476cc10aaa348286b4a0e1`; current rebased-candidate receipts are listed in the following section. Output hashes are ordered `macos-input-no-edit`, `after-restore`, `after-undo`, `after-redo`:

- Linux x86_64: `a143e18123925b91a20137af955fdf471578463fd9cc4f1b1ecfbefe600d6673`, `0bc660f6e1b30c5b5ff63f813138fd1d8a7e3f0794fe8ea8ddf21d8bb0732619`, `420ab195f8dac5e2bb1ac65fffd84c095c503ee0db89d93175b4b2481955be5d`, `0bc660f6e1b30c5b5ff63f813138fd1d8a7e3f0794fe8ea8ddf21d8bb0732619`. Artifact ZIP is 33,259 bytes. Test-runner SHA file contains `abb3ef7a53f33b12dc20052da24eac09d3bbc84d3c901e16b1ecb4bc68570481`.
- Windows x64: `1f13839b48e4dcfbe55b885619e1d6012d3cdf91470f1b4d06f38d6b985f7e6a`, `9c6acda023e6403b6024e1330abf200f18660f139b2b7b5627a706e3e7a87612`, `fccf335bfe08b0334cb60b7c70466fee3a3396fce3989239a04838f89e1d9fff`, `9c6acda023e6403b6024e1330abf200f18660f139b2b7b5627a706e3e7a87612`. Artifact ZIP is 36,248 bytes. Test-runner SHA file contains `236442348D3AB445D04996F873DD55AF4D4FC45C2F36D442227CAA5D36419668`.

Linux and Windows selector logs and receipt-file hashes, artifact IDs/digests and the 163-assertion outcomes are given in subplan 4.2/4.3 above. The ARM64 job also passes its bounded tests, profiles and relocated-worker exercise; C3.c is x64-qualified because that ARM64 lane does not run the selector.

**C3.c artifact payloads at the rebased candidate (PR branch `c7298aa72ed09d2f2e9f647b9728f2400977c362`; product source `d7153f6f9052f488504f08f7051d195fc4d76268`; PR merge candidate `427750c3c92699d9746ed6d4762a1c20c57bcd23`; DWG/DXF run `47016297775`):** Linux job `143946621241` and Windows x64 job `143946620767` each report “All tests passed (163 assertions in 1 test case)” for `[lc-offsetcurve][c3c][platform-fixture]`. Both receipts name input size 19,781 bytes, SHA-256 `435d451cb2006b5584bee9df157cf90fe41553b2b9b9a36f7c3dbd3f68834d22`, native cache fingerprint `7a35cffa0c8578d7`, center `(0,0)`, major `(1,0)`, ratio `1`, angles `0/0.1`, distance `0.25`, `toward_center=false`, `cache_reversed=false`, relative tolerance `1e-4`, and attributes layer `C3C_SOURCE`, RGB `[17,31,47]`, color flags `0`, line type `1`, line width `50`. Both report native-editable states and ellipse counts `[0,1,0,1]`. Output hashes are ordered `macos-input-no-edit`, `after-restore`, `after-undo`, `after-redo`:

- Linux x86_64: `a143e18123925b91a20137af955fdf471578463fd9cc4f1b1ecfbefe600d6673`, `0bc660f6e1b30c5b5ff63f813138fd1d8a7e3f0794fe8ea8ddf21d8bb0732619`, `420ab195f8dac5e2bb1ac65fffd84c095c503ee0db89d93175b4b2481955be5d`, `0bc660f6e1b30c5b5ff63f813138fd1d8a7e3f0794fe8ea8ddf21d8bb0732619`. Runner SHA-256 `6c434ec2bb54138a83f18d723ccb6fbbda5e11e564cbefbd1c9c42a002ff8a86`; receipt SHA-256 `1f3ffa8a954ca710eaef23231105af40ba91707503d1195e82c074a42a2ba7ac`; test.log SHA-256 `e2c1993fb92e570446fbcea21d069ab32f945a71ae32a5192f7d34c49cb3acc0`. Artifact `15678739933`, digest `sha256:f777c7c7b96875b741d21ca1d2787dee8ff6c7af2f21ef38dd81d7469fcffe65`, 33,258 bytes. The full Linux job, including worker relocation, completed successfully.
- Windows x64: `1f13839b48e4dcfbe55b885619e1d6012d3cdf91470f1b4d06f38d6b985f7e6a`, `9c6acda023e6403b6024e1330abf200f18660f139b2b7b5627a706e3e7a87612`, `fccf335bfe08b0334cb60b7c70466fee3a3396fce3989239a04838f89e1d9fff`, `9c6acda023e6403b6024e1330abf200f18660f139b2b7b5627a706e3e7a87612`. Runner SHA-256 `8512abd41e9ee8847046be59bad3de8ee06199fd260c8ca307b4d01372fbdabd`; receipt SHA-256 `0a8aca0cf1829ca53d21f6c82924f67f4f89cc7077eda605a1ef5726ab427c7f`; test.log SHA-256 `1840399ea851ac32d78ae1483ea2b473ffd693a0bd6695c46113a37ab852dc14`. Artifact `15683948346`, digest `sha256:99092456901267a1560bac6d44626302e2db4197fe6f0cb930b4d01372fbdabd`, 36,245 bytes. Selector, profile and artifact-retention steps passed; the separate worker-relocation step remained active at the recorded snapshot.

Linux and Windows output hashes intentionally differ by platform; both reproduce the same shared input, cache fingerprint, metadata and state outcomes. ARM64 job `143946621140` passed bounded tests and profiles but does not execute this selector; its separate relocation step was still running. Text Foundations run `47016297738` and Pixi run `47016297669` passed. Continuous build run `47016297772` remained active. These unrelated active jobs do not block C3.c and are not credited as complete here.

<a id="archived-s1c-detail"></a>
## Archived S1.c implementation and qualification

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
`makeSplineFromDrw` in `librecad/src/lib/filters/lc_filterdxfrwdetail.h` and
`RS_FilterDXFRW::writeSpline` in
`librecad/src/lib/filters/lc_filterdxfrwentitywriters.cpp`; the regression homes
are `librecad/src/lib/filters/tests/dxf_closed_spline_tests.cpp` and
`librecad/src/lib/filters/tests/lc_dxf_fit_spline_tests.cpp`. Existing tests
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

<a id="archived-a3a-sequence"></a>
## Archived A3.a budget implementation sequence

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

### Completed knot-gap and retirement receipts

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

### Historical nearest-distance filter receipt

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

### Historical fit-binding capture test receipts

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

### Historical regression registration receipt

`fc7192abfab686661187dffa86ca14c445d00ef0` registers focused high-origin
spline-points and fit-binding snapshot CTests and adds the creation-publication
runner to the bounded Linux and Windows build lists. Local Release CTest passed
both new registrations and the existing INSERT staging case, 3/3. The test log
`/private/tmp/offset3193-ci-registration.log` has SHA-256
`4d255163d1bcb740f63ffd0afb8e01ebb4a8a453483dab0fa87c744a69ec0bcd`;
the target-build log hash is
`b2d314744d59d4a8ee62115a9d54fd138de2419ca36c3c87c52cd92510a868e7`.

### Historical superseded candidate qualification receipt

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
