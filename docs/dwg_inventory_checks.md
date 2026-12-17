# DWG inventory checks

[LibreCAD #3375](https://github.com/LibreCAD/LibreCAD/issues/3375) concerned
writer discovery. The inventory follows the guarded selection in
`dwgRW::writeImpl`. Each supported version must resolve to its own writer.
The last branch can supply just one unassigned version.

| Version | AC1015 | AC1018 | AC1021 | AC1024 | AC1027 | AC1032 |
| --- | --- | --- | --- | --- | --- | --- |
| Writer | dwgWriter15 | dwgWriter18 | dwgWriter21 | dwgWriter24 | dwgWriter27 | dwgWriter32 |

## Fast checks

Run from the LibreCAD root with Python 3.12 or newer. The
[workflow](../.github/workflows/dwg-inventory.yml) uses only this checkout.

```sh
set -e
python3 -B -m unittest discover -s scripts -p 'test_dwg_*.py'
python3 -B scripts/dwg_version_inventory.py --check
python3 -B scripts/writer_support_inventory.py --check
python3 -B scripts/generate_gap_report.py --check
```

The [version report](../libraries/libdxfrw/DWG_VERSION_SUPPORT_STATUS.md)
has 19 versions, including 13 without a writer. The tests verify each
mapping and exercise invalid source with an existing output file. They
check work per report by counting source reads and lookup calls. Timing
depends on the host and the number of feature rows.

## Checking DWG reader coverage

The reader inventory follows the delegated entity reader and the singular
object reader. It distinguishes explicit typed callbacks from raw records
and family-level dispatch. The two coverage reports use the reference
sources available when the original inventory landed in [#2790](https://github.com/LibreCAD/LibreCAD/pull/2790).

Extract the `src` trees of `dwg-parser` at `23c16706a5` and `dwg-writer`
at `b46c179758` into sibling directories of those names. Run these checks
from the LibreCAD root.

```sh
set -e
python3 -B scripts/dwg_dxf_coverage_inventory.py --require-reference \
  --reference ../dwg-parser --reference ../dwg-writer --check
python3 -B scripts/dwg_cross_read_parity_inventory.py --dwg-parser ../dwg-parser --check
```
