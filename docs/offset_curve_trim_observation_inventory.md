# Offset Trim observation inventory

This index preserves the original Trim failures and intermittent misses for
U1.a. It records each known miss, the conditions that the historical record
retained, and a hash-pinned receipt reference. A later passing run is a new
observation; it does not delete or explain an earlier failure. Disposition and
product-cause decisions remain U1.b work.

## Source and receipt identity

- Historical source pin: commit
  [`8e2b745712060af0a891372d4ac1385c729106a6`](https://github.com/LibreCAD/LibreCAD/blob/8e2b745712060af0a891372d4ac1385c729106a6/docs/plan_offset_curve_2961.md).
  The tracked plan blob is `b508b52735b35c142261c32da81685b271ecae84`.
  Links below use line anchors into that immutable record.
- The first merged-source 104-case sanitizer attempts used test binary
  SHA-256 `13c5c1712ad8261f30247a0426a87c05b773efa2cb6879b798d404629a62525a`
  and worker SHA-256
  `4192299a53d323e322273e2889b38fd4608c5d7e026ba1de645f8f28edd9897d`.
- The original source-equivalent macOS Debug ASan/UBSan 92/100 per-case
  manifest was `/private/tmp/offset-3193-trim-asan-current.json`; its log
  directory was `/private/tmp/offset-3193-trim-asan-current-logs`. Those raw
  files are no longer present at these paths. The historical plan's summary,
  exact failure classes and receipt paths are preserved by the source commit
  and blob hash above. Its summary did not retain the individual Catch names,
  test/worker hashes or per-log hashes, so this inventory does not invent them.
- The later controlled replay manifest is tracked at
  [`controlled-runs-manifest.json`](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/controlled-runs-manifest.json)
  (SHA-256 `fac54f3b754cfecbf795e8cdbc790aac0c81092cc521ae0433535b259afb1957`).
  It declares source commit `8e2b745712060af0a891372d4ac1385c729106a6`,
  started `2026-11-29T14:28:53-0500`, and records the exact Release and
  ASan/UBSan binary hashes. The tracked receipt directory contains the failure
  reports and inventories that were available to copy; `SHA256SUMS` verifies
  every tracked copy there. The report copies have their extra blank line at
  EOF removed for clean diffs; `SOURCE-SHA256SUMS` verifies their original
  scratch-file bytes and paths.

## Original misses

Rows M-01–M-08 belong to one source-equivalent macOS Debug ASan/UBSan
per-case run: 92/100 passed, six cases reached the 300-second case timeout,
two cases failed one assertion each, and four separately profiled cases were
excluded. No sanitizer diagnostic was reported by completed cases. The raw
run manifest did not survive at its recorded path; no product/test hash is
available for that run in the preserved summary.

| ID | Original miss and conditions | Associated durable receipt |
| --- | --- | --- |
| M-01 | Source-equivalent macOS Debug ASan/UBSan per-case run: a bounded hyperbola file lane timed out at the 300-second case bound. The preserved summary does not identify its exact Catch case name. | [Historical per-case summary, lines 820–829](https://github.com/LibreCAD/LibreCAD/blob/8e2b745712060af0a891372d4ac1385c729106a6/docs/plan_offset_curve_2961.md#L820-L829); original manifest path and receipt limitations are listed above. |
| M-02 | Same 92/100 run: typed parabola against conic cutters timed out at 300 seconds. Exact Catch case name and binary hashes were not retained in the summary. | [Historical per-case summary](https://github.com/LibreCAD/LibreCAD/blob/8e2b745712060af0a891372d4ac1385c729106a6/docs/plan_offset_curve_2961.md#L820-L829). |
| M-03 | Same 92/100 run: transformed beyond-cusp parabola timed out at 300 seconds. Exact Catch case name and binary hashes were not retained in the summary. | [Historical per-case summary](https://github.com/LibreCAD/LibreCAD/blob/8e2b745712060af0a891372d4ac1385c729106a6/docs/plan_offset_curve_2961.md#L820-L829). |
| M-04 | Same 92/100 run: high-origin closed-polyline seam timed out at 300 seconds. Exact Catch case name and binary hashes were not retained in the summary. | [Historical per-case summary](https://github.com/LibreCAD/LibreCAD/blob/8e2b745712060af0a891372d4ac1385c729106a6/docs/plan_offset_curve_2961.md#L820-L829). |
| M-05 | Same 92/100 run: rational high-degree spline file lane timed out at 300 seconds. Exact Catch case name and binary hashes were not retained in the summary. | [Historical per-case summary](https://github.com/LibreCAD/LibreCAD/blob/8e2b745712060af0a891372d4ac1385c729106a6/docs/plan_offset_curve_2961.md#L820-L829). |
| M-06 | Same 92/100 run: reconstructed parabola transformed frames timed out at 300 seconds. Exact Catch case name and binary hashes were not retained in the summary. | [Historical per-case summary](https://github.com/LibreCAD/LibreCAD/blob/8e2b745712060af0a891372d4ac1385c729106a6/docs/plan_offset_curve_2961.md#L820-L829). |
| M-07 | Same run: concave-polyline high-origin case failed an Update from Source assertion for R14, origin `1e9`, angle `0`, scenario `0`. A later scratch diagnostic reproduced `ProcessFailed`, exit 9, reaped after 123 ms. The retained PID 87124 report identified ASan allocator lock corruption in the child-side fork hook before exec; that locates the observed launch path but not its ultimate trigger. | [Historical case and diagnostic record, lines 830–860](https://github.com/LibreCAD/LibreCAD/blob/8e2b745712060af0a891372d4ac1385c729106a6/docs/plan_offset_curve_2961.md#L830-L860); crash report SHA-256 `2e15ae5625d9227dd6b92ebfc8f2e6e5d3bdbb53d6c0d75e1a92db7ce50a5061`. The full generator later passed once and failed once; neither result explains the original assertion. |
| M-08 | Same run: closed convex-polyline matrix failed Update for rounded profile `1`, format `8`. A later scratch diagnostic reproduced `ProcessFailed`, exit 9, reaped after 128 ms. PID 77890's crash report was not located; do not attribute M-07's stack to this event. | [Historical case and diagnostic record](https://github.com/LibreCAD/LibreCAD/blob/8e2b745712060af0a891372d4ac1385c729106a6/docs/plan_offset_curve_2961.md#L830-L860). The pinned profile/format passed 228 assertions in isolation; that does not erase the original failure. |
| M-09 | 2026-11-28 merged-source ASan/UBSan declaration-order run stopped on the first case, `T actions trim a native owner rather than its generated chord with one undo`: zero preview, 1 failed of 1 case, 8/9 assertions passed. Enclosing worker status was `TimedOut`, with no client outcome. It overlapped the Release worker matrix; production preview limit remained two seconds. Three later isolated runs passed 41 assertions each, and an idle full declaration run passed 594,788 assertions / 104 cases. | [Copied report](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/merged-asan-decl-report.txt) and [historical event plus isolated reruns](https://github.com/LibreCAD/LibreCAD/blob/8e2b745712060af0a891372d4ac1385c729106a6/docs/plan_offset_curve_2961.md#L700-L738). Test/worker hashes are the first merged-source hashes above; the original output log remains in the external path recorded there and is hash-pinned in `SOURCE-SHA256SUMS`. |
| M-10 | Seed-3193 two-case ASan/UBSan retry diagnostic failed on attempt 6 after five passes. The `Both=true` retry preview took 2,009 ms and timed out pending: first worker observed idle at 753 ms; second observed running at 772 ms; no later sample before cancellation. Starting one-minute load was 17.69. The recorded trace does not establish why the second exchange was slow. | [Tracked six-attempt manifest](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/retry-repeat-manifest.json), [attempt-six report](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/retry-repeat-asan-6-report.txt), and [historical context](https://github.com/LibreCAD/LibreCAD/blob/8e2b745712060af0a891372d4ac1385c729106a6/docs/plan_offset_curve_2961.md#L529-L545). The original attempt-six output remains external and is hash-pinned in `SOURCE-SHA256SUMS`. |
| M-11 | Seed-3193 order-preserved eight-case diagnostic: one case passed, then `T actual public mouse Trim admits only its own undo cycle and retries an empty refusal in both modes` failed its retry preview for `Both=true`; enclosing status `TimedOut`, last client status `Completed`; six cases not reached; 324/325 assertions passed. The earlier 71 cases were omitted. | [Copied report and verified identity inventory](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/trace-shared8-report.txt), [inventory](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/trace-shared8-inventory.json), and [historical event](https://github.com/LibreCAD/LibreCAD/blob/8e2b745712060af0a891372d4ac1385c729106a6/docs/plan_offset_curve_2961.md#L557-L566). The test binary hash recorded there is `a08428718a233335b73eb368a54910b4752388067fe68e464d84d2bf1a6f2eb7`; original output hash/path is in `SOURCE-SHA256SUMS`; the event summary does not state its worker hash. |
| M-12 | Seed-3193 13-case shared-process diagnostic: seven passed, then `T Trim Two trims worker-created high-origin typed source families` failed its nonempty-preview assertion at frame `1e12`, source family `0`, outward side, cutter first. Update succeeded; direct preparation returned one root and one fragment; no worker failure warning was captured. The preceding 71 cases were omitted. | [Historical copied report and verified identity inventory](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/trace-shared13-report.txt), [inventory](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/trace-shared13-inventory.json), and [historical event](https://github.com/LibreCAD/LibreCAD/blob/8e2b745712060af0a891372d4ac1385c729106a6/docs/plan_offset_curve_2961.md#L594-L600). Original output hash/path is in `SOURCE-SHA256SUMS`; the historical summary does not state test/worker hashes. Current candidate isolated and ordered shared Release replays pass; see the candidate receipts below. |
| M-13 | 2026-11-28 merged-source ASan/UBSan seed-3193 full random lane: 83 cases passed, ellipse profile 12 cutter-first row `24` failed a nonempty-preview assertion, 20/104 cases not reached, 583,465/583,466 assertions passed. Enclosing status was `TimedOut`; last client status was `Completed`. Three historical isolated row-24 samples passed 154 assertions each but do not explain this event. | [Copied 232 KB failure report](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/merged-asan-rand-idle-report.txt); the 1.0 GB output log remains at `/private/tmp/offset-3193-merged-asan-rand-idle-output.log`, is not vendored, and has SHA-256 `cfc7cdebd28947255e7cd8f0e9eeaf830987c4b55dc8aae6cb780318e2593207`. [Historical event and hashes](https://github.com/LibreCAD/LibreCAD/blob/8e2b745712060af0a891372d4ac1385c729106a6/docs/plan_offset_curve_2961.md#L656-L680). Test/worker hashes are the first merged-source hashes above. A later isolated Release profile on the current code candidate passed; see the candidate receipt below. |

M-01–M-08 are the eight case-level misses in the 92/100 run. M-09–M-13 are
separate shared-process or repeated-run events; overlaps in case identity are
intentional and do not merge distinct observations. The historic record
includes later passing replays and their limits at the linked locations. U1.b
must still disposition each row and distinguish a reproduced defect from an
unexplained timeout, assertion failure or process-launch error.

## Controlled Release and sanitizer replays

The tracked 2026-11-29 manifest records 12 isolated runs against the same
source commit. Every run returned status `0`; these passes preserve comparison
data but do not erase M-10, M-12 or M-13 and do not close the 104-case shared
lane. Test hashes were Release
`d5a40d738e1de304bc9016c57fd10ce77454f2a10dd16fab7fbe8fb72b2ef4ef` and
ASan/UBSan
`f97fdd5f134bd7ddd225f602d1f20c29b8f4d2aa840b2a57548cf57d2d455f35`;
worker hashes were Release
`beff532fb4c1dbaefc7cd229ee7d465443b1164d0199ffcb53db5c3bc42fb694` and
ASan/UBSan
`c8857b16a892dd0dcf135c1154349d520be4790366d794940dc9f935e6921fd3`.

| Case | Build | Diagnostics | Result | Elapsed | Original log SHA-256 |
| --- | --- | --- | --- | ---: | --- |
| Retry | Release | on | 593 assertions / 2 cases | 1.974 s | `45eb73e1b0eca9599a660cb681954fc4aebf5ac268b49a94806c34e7f1eef448` |
| Retry | ASan/UBSan | on | 593 assertions / 2 cases | 7.566 s | `368c4a580d98debd5a32515fe6334d4bd99bfb9f4ba220249ad368e210cdf45` |
| Retry | Release | off | 593 assertions / 2 cases | 1.300 s | `cdf10665a2ce0af0a47c1afcf907036b8d6ab3c54bf02eafc59b29ec7926c3d7` |
| Retry | ASan/UBSan | off | 593 assertions / 2 cases | 7.407 s | `cdf10665a2ce0af0a47c1afcf907036b8d6ab3c54bf02eafc59b29ec7926c3d7` |
| High-origin | Release | on | 92 assertions / 1 case | 0.878 s | `eb4df838bdb00fc11069812b7449aeecd1c082f2c671b90652e9f4a47f3377e4` |
| High-origin | ASan/UBSan | on | 92 assertions / 1 case | 3.631 s | `2241deadb489c79fe0987284974f9b3cf04cf82f13932d52bfe9eb9e2c953791` |
| High-origin | Release | off | 92 assertions / 1 case | 0.947 s | `f453e069906df0b61dc01081532fac4444fee01310cf82fc668af2062ff34362` |
| High-origin | ASan/UBSan | off | 92 assertions / 1 case | 3.602 s | `641343bf0cf7f41a10bdaafc70e8003962c094d2510b53f68d44eab72bc61c5a` |
| Ellipse | Release | on | 154 assertions / 1 case | 1.223 s | `c31210a90a93c597342a45e8f02d152ba300bf38965f9b417e608e9866668a1a` |
| Ellipse | ASan/UBSan | on | 154 assertions / 1 case | 10.831 s | `e2e7a01133c3553cae39d8b330beb4b888a40e4d8baa2941750f7fce236c547c` |
| Ellipse | Release | off | 154 assertions / 1 case | 1.228 s | `c263bd2093d6c33113f45ecda071a3a94ee1e5f0196eef5f20d47d060982bf5f` |
| Ellipse | ASan/UBSan | off | 154 assertions / 1 case | 10.869 s | `e301346292344360c78edbb6f5ae4c2b2fb4ba42328bb4768244c4cfa796293c` |

All 12 original log paths are under
`/private/tmp/offset-3193-triage-20261129/`; the log files are not vendored.
The log hashes above and exact command/environment details in the tracked
manifest identify those receipts. The historical attempt-six retry logs and
the shared eight-/13-case reports and inventories have been copied into the
tracked receipt directory. The 92/100 raw manifest/log set and the 1.0 GB
full-random output remain external or unavailable as stated above.

## Current PR-candidate Release replays

These Release runs pin the current row/profile and the ordered shared selector
for comparison against the historical shared-process observations. The first
candidate is pre-rebase code SHA `bf942592be1d327e58360cee2e3b0152c86db4df`;
its Release `librecad_tests` binary SHA-256 is
`706552f8078051318dde9d14ad3f36f1da3ea2637ca3f87895bb2402fbd08919`; the
`LibreCADOffsetWorker` SHA-256 is
`492e602c521ab71d6b2673b67ea0528af30c195db913f2d8acdfc191085c7b03`.
Both profile manifests report `binary_unchanged: true` and no failed profiles.

| Observation | Command | Result | Tracked receipts |
| --- | --- | --- | --- |
| M-12 high-origin typed row 0 | `python3 scripts/run_offset_trim_profile_matrix.py <build>/librecad_tests high-origin-typed --profile 0 --timeout-seconds 120 --log-dir <receipt-dir> --summary-json <receipt.json>` | Release; 1 case / 92 assertions; 1.012 s test time; profile 0 passed. The row maps to frame `1e12`, family 0, outward, cutter first. | [JSON manifest](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/candidate-bf942-m12-high-origin-profile-0.json), [log](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/candidate-bf942-m12-high-origin-profile-0.log). |
| M-13 ellipse profile 24 | `python3 scripts/run_offset_trim_profile_matrix.py <build>/librecad_tests ellipse --profile 24 --timeout-seconds 120 --log-dir <receipt-dir> --summary-json <receipt.json>` | Release; 1 case / 154 assertions; 1.112 s test time; profile 24 passed. | [JSON manifest](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/candidate-bf942-m13-ellipse-profile-24.json), [log](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/candidate-bf942-m13-ellipse-profile-24.log). |
| M-12 ordered shared-process replay | Test names are the exact ordered list in `trace-shared13-inventory.json`; the manifest stores the expanded Catch2 selector and full argv. It uses `--reporter compact --rng-seed 3193`. | Release; exit 0; 13/13 cases and 32,761 assertions passed in 188.701 s. M-12 row 0 was pinned with `LC_OFFSET_TRIM_HIGH_ORIGIN_TYPED_ROW=0`; offscreen and diagnostic tracing were enabled. Test and worker binaries were unchanged. | [JSON manifest](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/candidate-bf942-m12-shared13.json), [normalized, lossless gzip log](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/candidate-bf942-m12-shared13.log.gz). |

### Rebased PR tree receipt (product source `d7153f6f9052f488504f08f7051d195fc4d76268`)

The exact rebased PR tree used for this replay is plan-only descendant
`5dcfbf782b9fe3782925b06a04ed805f2a5644e5`; its product source is the rebased
code commit above. A fresh macOS arm64 Release build used AppleClang
21.0.0.21000334 with `BUILD_TESTS=ON`. The test binary SHA-256 is
`b3779eccc284f3e29c165707157776dc0380b5f89568fb698bc7406c772e3475`; the worker
SHA-256 is `93d765a52bdd9c02ca53a3acae02410d7e7fccbebed0bb79d89c9f3b5217e31f`.
The build tree and raw logs are also pinned in the manifests and
`SOURCE-SHA256SUMS`.

| Observation | Command | Result | Tracked receipts |
| --- | --- | --- | --- |
| M-12 high-origin typed row 0 | `python3 scripts/run_offset_trim_profile_matrix.py <build>/librecad_tests high-origin-typed --profile 0 --timeout-seconds 120 --log-dir <receipt-dir> --summary-json <receipt.json>` | Release; 1 case / 92 assertions; 1.945 s test time; profile 0 passed. `QT_QPA_PLATFORM=offscreen`; test binary unchanged. | [JSON manifest](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/candidate-5dc-m12-high-origin-profile-0.json), [log](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/candidate-5dc-m12-high-origin-profile-0.log). |
| M-12 ordered shared-process replay | Same 13 case names/order from `trace-shared13-inventory.json`; Catch2 filter stored in the manifest; `--reporter compact --rng-seed 3193`; row 0 and diagnostics enabled. | Release; exit 0; 13/13 cases and 32,761 assertions passed in 161.930 s. All test and worker binary hashes were unchanged. | [JSON manifest](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/candidate-5dc-m12-shared13.json), [lossless gzip log](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/candidate-5dc-m12-shared13.log.gz). |
| M-13 ellipse profile 24 | `python3 scripts/run_offset_trim_profile_matrix.py <build>/librecad_tests ellipse --profile 24 --timeout-seconds 120 --log-dir <receipt-dir> --summary-json <receipt.json>` | Release; 1 case / 154 assertions; 1.126 s test time; profile 24 passed. `QT_QPA_PLATFORM=offscreen`; test binary unchanged. | [JSON manifest](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/candidate-5dc-m13-ellipse-profile-24.json), [log](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/candidate-5dc-m13-ellipse-profile-24.log). |

### M-12 historical/current comparison

The historical event and both later Release replays use the same 13 case
names in the same order, seed 3193, and M-12 row values: frame `1e12`, source
family 0, outward, cutter first. Both later replays pass; neither recreates the
historical empty preview. The missing historical binary and environment
identities still prevent attribution.

| Field | Historical shared-process failure | Pre-rebase Release replay | Rebased PR-tree Release replay |
| --- | --- | --- |
| Source identity | Historical source context points to plan commit `8e2b745712060af0a891372d4ac1385c729106a6`; the copied observation report does not identify the test/worker binaries, build type or platform. | Product code SHA `bf942592be1d327e58360cee2e3b0152c86db4df`; test SHA-256 `706552f8078051318dde9d14ad3f36f1da3ea2637ca3f87895bb2402fbd08919`; worker SHA-256 `492e602c521ab71d6b2673b67ea0528af30c195db913f2d8acdfc191085c7b03`. | Rebased product code SHA `d7153f6f9052f488504f08f7051d195fc4d76268`, tested tree `5dcfbf782b9fe3782925b06a04ed805f2a5644e5`; test SHA-256 `b3779eccc284f3e29c165707157776dc0380b5f89568fb698bc7406c772e3475`; worker SHA-256 `93d765a52bdd9c02ca53a3acae02410d7e7fccbebed0bb79d89c9f3b5217e31f`. |
| Selection and order | The tracked inventory retains all 13 names; the report shows the same ordered filter and seed 3193. The preceding 71 full-inventory cases were omitted. | Exact same 13 names/order from the tracked inventory; seed 3193; `--reporter compact`; row 0 pinned; full argv is recorded in the manifest. | Same exact 13 names/order, seed 3193 and row 0 pin; `--reporter compact`; current binary and inventory hashes recorded in the receipt. |
| Row and environment | Failure message records frame `1e12`, family 0, outward, cutter first. Diagnostics were enabled and the test-only process bound was one hour. The exact environment override list is not retained. | `LC_OFFSET_TRIM_HIGH_ORIGIN_TYPED_ROW=0`, `LC_OFFSET_TRIM_DIAGNOSTICS=1`, `QT_QPA_PLATFORM=offscreen`; test-only process bound 900 seconds. | Same three overrides and 900-second process bound; fresh Release build on macOS arm64 using AppleClang 21.0.0.21000334. |
| Result | Seven cases passed; the eighth reached case failed its nonempty-preview assertion: 8,021/8,022 assertions passed, with five selected cases not reached. Update succeeded; direct preparation returned one root and one fragment; no worker-failure warning was captured. | All 13 selected cases passed: 32,761 assertions, exit 0, 188.701 seconds. No selected case failed. | Isolated M-12 row 0 passed 92 assertions; ordered selection passed 13/13 cases and 32,761 assertions in 161.930 seconds, exit 0. The preview was nonempty and the test/worker binaries remained unchanged. |

These are non-reproductions on two later Release candidates, not evidence that
the historical result was fixed or that its cause was environmental. Exact
historical binary hashes and the full environment are unavailable; the rebased
replay adds a clean exact-tree Release comparison. Preserve the historical
event as unexplained until a maintainer accepts an attributable disposition or
a controlled replay reproduces a product failure that can be fixed and
regression-tested. The durable receipts are the
[historical report](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/trace-shared13-report.txt),
[historical selector inventory](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/trace-shared13-inventory.json),
[pre-rebase manifest](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/candidate-bf942-m12-shared13.json),
and [rebased-tree manifest](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/candidate-5dc-m12-shared13.json).

### M-13 historical/current comparison

Both observations identify ellipse profile 12, cutter first (`ellipseFirst =
false`), row 24. The historical failure came from the seed-3193 randomized
104-case sanitizer lane after 83 prior cases. Current Release evidence passes
the pinned row alone and includes that row in the ellipse action case of the
ordered 13-case replay, but that replay does not preserve the historical 83-
case prefix.

| Field | Historical shared-process failure | Pre-rebase Release replay | Rebased PR-tree Release replay |
| --- | --- | --- |
| Source and binaries | Merged-source ASan/UBSan test SHA-256 `13c5c1712ad8261f30247a0426a87c05b773efa2cb6879b798d404629a62525a`; worker SHA-256 `4192299a53d323e322273e2889b38fd4608c5d7e026ba1de645f8f28edd9897d`. The copied report does not identify the exact built source SHA. | Product code SHA `bf942592be1d327e58360cee2e3b0152c86db4df`; Release test SHA-256 `706552f8078051318dde9d14ad3f36f1da3ea2637ca3f87895bb2402fbd08919`; worker SHA-256 `492e602c521ab71d6b2673b67ea0528af30c195db913f2d8acdfc191085c7b03`. | Product code SHA `d7153f6f9052f488504f08f7051d195fc4d76268`, tested tree `5dcfbf782b9fe3782925b06a04ed805f2a5644e5`; Release test SHA-256 `b3779eccc284f3e29c165707157776dc0380b5f89568fb698bc7406c772e3475`; worker SHA-256 `93d765a52bdd9c02ca53a3acae02410d7e7fccbebed0bb79d89c9f3b5217e31f`. |
| Selection/order | `Filters: [lc-offsetcurve] [trim-action]`, seed 3193; 83 cases passed before the 84th reached case failed. Twenty of the 104 cases were not reached. | The isolated `ellipse --profile 24` run passed 1 case / 154 assertions. The ordered shared Release run also selected the same ellipse action Catch case unpinned; its source loops all 76 profile/order rows, including row 24, and the 13-case selection passed. Its preceding 12 cases are not the historical randomized 83-case prefix. | The isolated `ellipse --profile 24` run passed 1 case / 154 assertions. The ordered M-12 shared replay also passed the ellipse action case unpinned and selected the exact same 13 names/order, but does not include the historical randomized prefix. |
| Row and outcome | `profile = 12`, `ellipseFirst = false`, `row = 24`; Update reported one updated and zero refused, then the preview was empty. The enclosing result was `TimedOut`, last client status `Completed`; 583,465/583,466 assertions passed. | `LC_OFFSET_TRIM_TYPED_ELLIPSE_ROW` was unset in the shared replay, so the case exercised the full profile/order loop. The pinned row-24 Release profile passed 154 assertions; the ordered shared run passed 13 cases / 32,761 assertions in 188.701 s. | `LC_OFFSET_TRIM_TYPED_ELLIPSE_ROW` was unset in the shared replay; the pinned row-24 profile passed 154 assertions in 1.126 s; the ordered shared run passed 13 cases / 32,761 assertions in 161.930 s. |

The pre-rebase and rebased Release receipts establish non-reproduction for the
pinned row and within different shared selections. They do not match the
historical sanitizer build or its 83-case prefix, so they do not identify why
the old run failed. Keep M-13 open until an attributable accepted disposition
or a reproduced defect with a passing fix and regression is recorded. The
historical report and known sanitizer binary hashes are linked above; the
[pre-rebase profile receipt](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/candidate-bf942-m13-ellipse-profile-24.json),
[rebased profile receipt](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/candidate-5dc-m13-ellipse-profile-24.json),
and [rebased ordered shared receipt](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/candidate-5dc-m12-shared13.json)
are available here.

These current-candidate passes are durable comparison receipts. They
do not reproduce or explain the historical failures, do not replace the
original shared-run evidence, do not qualify sanitizer or unpinned inventory
lanes, and do not by themselves disposition M-12 or M-13. The current
candidate also passes the ordered 13-case Release selection that failed
historically, but later passes do not explain the earlier empty preview.
Trailing whitespace and excess final blank lines were removed from copied logs
for review. The ordered shared-process log is stored as a lossless gzip stream
to keep the repository receipt compact; `SOURCE-SHA256SUMS` records each
original scratch path and raw-file hash.

## Receipt checklist

- [x] One row per recorded original case-level miss and shared-process failure.
- [x] Exact conditions and outcomes copied from an immutable historical
  source; missing source hashes or case names are called out explicitly.
- [x] Stable commit/blob identity and line-level links for every historical
  observation.
- [x] Controlled replay manifest, binary hashes, all 12 log hashes, checksums
  for copied reports/inventories, and source hashes for external output logs.
- [x] Pre-rebase and rebased-code Release profile manifests and logs for M-12
  row 0 and M-13 profile 24, with test/worker hashes and copied-source checksums.
- [x] Current-code ordered 13-case shared Release replay, exact selector and
  seed, test/worker hashes, manifest and copied-log checksum.
- [ ] U1.b disposition for every observation; passing controls alone are not
  a cause or a disposition.

[Receipt checksums](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/SHA256SUMS) cover
the tracked copies; [source checksums](https://github.com/LibreCAD/LibreCAD/blob/95583cd348824a6fa36b4bdd1a3c8e3ca07be857/docs/testdata/offset_curve_trim_triage_20261129/SOURCE-SHA256SUMS)
identify their original scratch-file bytes. Original controlled-run log
checksums are preserved in the replay table.
