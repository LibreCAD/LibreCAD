# Offset schema-2 cache reproducibility witness

`offset-source-picker-all-families-r2018.dxf` is the deterministic all-family
R2018 DXF used to characterize operation-8 cache admission across platforms.
It contains nine schema-2 carriers, one for each supported typed source kind.
The original scratch input's authoring platform is unknown. The exact tracked
file hash below was independently regenerated on macOS arm64 from the current
PR source tree, which establishes reproducibility without assigning an
unsupported provenance to the earlier file.

## Fixture identity and generator

| Field | Value |
| --- | --- |
| SHA-256 | `dc8908f98abe325b415ede46efbf76989473a36623cbd7253f04e1ff8ac1c12d` |
| Size | 54,652 bytes |
| Regeneration host | Darwin arm64 |
| Generator source SHA | `1de9992f8f49cd7cfb49bbbeb02d0c16499a9a32` |
| Generator test | `librecad_offset_properties_dialog_tests "[gui][dialog][offsetcurve][source][typed][matrix]" --reporter compact` |
| Generator build | Release, `/private/tmp/offset-3193-s1c-release` |
| Generator assertions | 10,663 across 3 selected cases |

The generator is the existing UI source-picker format matrix in
`librecad/src/ui/dialogs/entity/tests/lc_offsetcurve_propertiesdialog_tests.cpp`.
Set `LIBRECAD_DWG_FIXTURE_DIR` to retain its format outputs. The tracked file
is the `offset-source-picker-all-families-r2018.dxf` result from that run.
Its SHA-256 matched the exact input used by the earlier Linux probe.

## Linux probe baseline

The prior Linux schema-2 worker probe found three exact matches and six
control-net-only mismatches among carrier handles `74`–`7C`. Degree, flags,
knots and weights matched bitwise. The table records raw net dimensions and
the differences from regenerated controls; it does not establish a geometric
admission tolerance.

| Handle | Degree | Controls | Changed coordinate scalars | Max coordinate delta | Max ULP |
| --- | ---: | ---: | ---: | ---: | ---: |
| `74` | 3 | 70 | 5 | `2.220446049250313e-16` | 4 |
| `75` | 3 | 13 | 1 | `2.220446049250313e-16` | 1 |
| `76` | 3 | 151 | 1 | `2.220446049250313e-16` | 1 |
| `77` | 3 | 49 | 0 | `0` | 0 |
| `78` | 3 | 22 | 9 | `8.881784197001252e-16` | 2 |
| `79` | 1 | 2 | 0 | `0` | 0 |
| `7A` | 3 | 16 | 3 | `4.440892098500626e-16` | 1 |
| `7B` | 3 | 64 | 3 | `1.1102230246251565e-16` | 4 |
| `7C` | 3 | 10 | 0 | `0` | 0 |

The largest coordinate scalar difference was `8.881784197001252e-16`; the
largest Euclidean control-point displacement was `8.95090418262362e-16`.
The six mismatches were handles `74`, `75`, `76`, `78`, `7A` and `7B`.
Three exact matches were `77`, `79` and `7C`.

## Regression

The hostile-file test `all-family cache witness preserves every admitted or
downgraded carrier` imports the tracked fixture through the staged import
session and real worker helper. It asserts the file identity, one captured
carrier per supported kind, a resolved native or ordinary result for every
kind, and bit-for-bit preservation of each selected cache or ordinary
fallback. The promoted/downgraded counts are observed per host; this fixture
does not set a platform-independent policy outcome. Run it from a configured
build with:

```sh
QT_QPA_PLATFORM=offscreen ./librecad_offset_hostilefile_tests \
  "[lc-offsetcurve][import-session][typed-source][cache-witness]" \
  --reporter compact
```

The focused kernel cases remain separate: they define the exact current
admission rule and exercise both signed offset sides. Maintainer policy is
still required before changing exact cache fidelity.
