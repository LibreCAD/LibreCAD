#!/usr/bin/env python3
#
# This file is part of the LibreCAD project, a 2D CAD program
#
# Copyright (C) 2026 LibreCAD (librecad.org)
# Copyright (C) 2026 Dongxu Li (github.com/dxli)
#
# This program is free software; you can redistribute it and/or
# modify it under the terms of the GNU General Public License
# as published by the Free Software Foundation; either version 2
# of the License, or (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program.  If not, see <http://www.gnu.org/licenses/>.

"""Regression tests for the source-derived DWG version inventory."""

from __future__ import annotations

import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock


SCRIPTS = Path(__file__).resolve().parent
sys.path.insert(0, str(SCRIPTS))

from dwg_inventory_common import (
    dwg_writer_dispatch,
    extract_function_exact,
    parse_reader_dispatch,
    parse_versions,
    parse_writer_dispatch,
)
import dwg_version_inventory as version_inventory
import generate_gap_report as gap
import writer_support_inventory as writer_inventory


class DwgVersionInventoryTests(unittest.TestCase):
    REPO = Path(__file__).resolve().parents[1]

    def test_exact_extraction_rejects_function_name_prefixes(self) -> None:
        source = """
bool dwgRW::writeObjectTransaction() { return false; }
bool dwgRW::write(DRW_Interface *, DRW::Version ver, bool) {
    if (ver != DRW::AC1015 && ver != DRW::AC1032)
        return false;
    if (ver == DRW::AC1032)
        writer = std::make_unique<dwgWriter32>();
    else
        writer = std::make_unique<dwgWriter15>();
}
"""
        block = extract_function_exact(source, "bool dwgRW::write")
        self.assertIn("dwgWriter32", block)
        self.assertNotIn("writeObjectTransaction", block)
        self.assertEqual(
            parse_writer_dispatch(source),
            {"AC1015": "dwgWriter15", "AC1032": "dwgWriter32"},
        )

    def test_live_reader_dispatch_is_not_affected_by_exact_extraction(self) -> None:
        source = (
            self.REPO / "libraries/libdxfrw/src/libdwgr.cpp"
        ).read_text(encoding="utf-8")
        dispatch = parse_reader_dispatch(source)
        self.assertEqual(dispatch["AC1015"], "dwgReader15")
        self.assertEqual(dispatch["AC1032"], "dwgReader32")

    WRITERS = {f"AC10{n}": f"dwgWriter{n}" for n in (15, 18, 21, 24, 27, 32)}
    SOURCE = Path("libraries/libdxfrw/src/libdwgr.cpp")
    WRAPPER = "bool dwgRW::write() { return writeImpl(); }"
    IMPL = """
bool dwgRW::writeImpl() try {
    if (ver != DRW::AC1015 && ver != DRW::AC1021) {
        error = DRW::BAD_VERSION;
        return false;
    }
    if (ver == DRW::AC1021) writer = std::make_unique<dwgWriter21>();
    else { writer = std::make_unique<dwgWriter15>(); }
}
"""

    def temporary_repo(self) -> Path:
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        repo = Path(temp.name) / "LibreCAD"
        for name in ("drw_base.h", "libdwgr.cpp", "libdxfrw.cpp"):
            rel = self.SOURCE.parent / name
            (repo / rel).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(self.REPO / rel, repo / rel)
        return repo

    def test_delegated_inline_and_braced_dispatch(self) -> None:
        expected = {"AC1015": "dwgWriter15", "AC1021": "dwgWriter21"}
        decoy = self.IMPL.replace("writeImpl", "writeImplExtra").replace("Writer21", "Writer99")
        for body in (
            self.IMPL,
            self.IMPL.replace("bool dwgRW::writeImpl(", "bool\n  dwgRW::writeImpl ("),
            self.IMPL.replace("else {", "else if (ver == DRW::AC1015) {"),
            self.IMPL.replace(") writer =", ") { /* } */ writer =").replace("21>();", "21>(); }"),
        ):
            with self.subTest(body=body):
                self.assertEqual(parse_writer_dispatch(decoy + self.WRAPPER + body), expected)

    def test_invalid_dispatch_never_silently_assigns_a_fallback(self) -> None:
        for name, source in {
            "only wrapper": self.WRAPPER + self.IMPL.replace("writeImpl", "writeImplExtra"),
            "empty": self.WRAPPER + "bool dwgRW::writeImpl() {}",
            "incomplete": self.IMPL.rstrip()[:-1],
            "no guard": self.IMPL.replace("!=", "=="),
            "wrong guard": self.IMPL.replace("BAD_VERSION", "BAD_OPEN"),
            "silent helper": self.IMPL.replace(
                "{\n        error = DRW::BAD_VERSION;\n        return false;\n    }", "return false;"
            ),
            "duplicate guard": self.IMPL.replace("AC1015 &&", "AC1015 && ver != DRW::AC1015 &&"),
            "missing branch": self.IMPL.replace("AC1015 &&", "AC1015 && ver != DRW::AC1024 &&"),
            "outside guard": self.IMPL.replace("== DRW::AC1021", "== DRW::AC1027"),
            "duplicate writer": self.IMPL.replace("dwgWriter21", "dwgWriter15"),
            "duplicate": self.IMPL.replace("else {", "else if (ver == DRW::AC1021) {"),
            "extra else": self.IMPL.replace("else {", "else writer = std::make_unique<dwgWriter24>(); else {"),
            "unneeded else": self.IMPL.replace("ver != DRW::AC1015 && ", ""),
            "missing else": self.IMPL.replace("else { writer = std::make_unique<dwgWriter15>(); }", ""),
            "incomplete constructor": self.IMPL.replace("Writer21>();", "Writer21>(;"),
            "missing assignment": self.IMPL.replace("writer =", "other ="),
        }.items():
            with self.subTest(name=name), self.assertRaisesRegex(SystemExit, "dwgRW::write"):
                parse_writer_dispatch(source)

    def test_invalid_source_leaves_outputs_intact(self) -> None:
        repo = self.temporary_repo()
        output = repo / "output.md"
        output.write_text("sentinel", encoding="utf-8")
        for rel in (gap.REFERENCE_INPUT, gap.VERSION_INPUT, gap.WRITER_INPUT, gap.FIXTURE_MANIFEST):
            (repo / rel).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(self.REPO / rel, repo / rel)
        source = (repo / self.SOURCE).read_text(encoding="utf-8")
        for broken, message in (
            (source.replace("AC1021", "AC9999"), "AC9999"),
            (source.replace("dwgWriter21>", "unknownWriter>"), "dwgRW::writeImpl"),
            (source.replace("dwgWriter21>", "dwgWriter15>"), "AC1021"),
        ):
            (repo / self.SOURCE).write_text(broken, encoding="utf-8")
            for module in (version_inventory, writer_inventory, gap):
                with self.subTest(module=module.__name__, message=message):
                    with self.assertRaisesRegex(SystemExit, message):
                        module.main(["--repo-root", str(repo), "--output", str(output)])
                    self.assertEqual(output.read_text(encoding="utf-8"), "sentinel")

    def test_live_writer_dispatch_maps_all_supported_modern_versions(self) -> None:
        source = (self.REPO / self.SOURCE).read_text(encoding="utf-8")
        self.assertEqual(parse_writer_dispatch(source), self.WRITERS)
        # A formatting-only change once reassigned AC1021 to the fallback.
        inline = source.replace("DRW::AC1021)\n        writer =", "DRW::AC1021) writer =")
        self.assertEqual(parse_writer_dispatch(inline), self.WRITERS)
        versions = version_inventory.build_rows(self.REPO)
        expected = {row.version_code: self.WRITERS.get(row.version_code, "unsupported") for row in versions}
        self.assertEqual(len(versions), 19)
        self.assertEqual(len(expected), 19)
        self.assertEqual({row.version_code: row.writer_path for row in versions}, expected)
        containers = [row for row in writer_inventory.build_rows(self.REPO)
                      if row.format == "DWG" and row.feature_name == "file-container"]
        self.assertEqual(len(containers), len(expected))
        self.assertEqual({row.target_version: row.output_mode for row in containers}, expected)
        self.assertEqual(dwg_writer_dispatch(self.REPO), self.WRITERS)

    def test_gap_report_uses_all_live_writers(self) -> None:
        report = gap.build_report(self.REPO)
        for version, writer in self.WRITERS.items():
            self.assertIn(f"| {version} | dwgReader{version[-2:]} | {writer} |", report)
        rows = [line.split("|") for line in report.splitlines() if line.startswith("| GAP-")]
        self.assertTrue(rows)
        for row in rows:
            self.assertEqual(row[6].strip(), ", ".join(self.WRITERS), row[1])

    def test_generators_read_version_sources_once_per_build(self) -> None:
        for generate in (writer_inventory.build_rows, version_inventory.build_rows, gap.build_report):
            with self.subTest(generator=generate.__module__):
                with mock.patch.object(Path, "read_text", autospec=True, side_effect=Path.read_text) as read:
                    generate(self.REPO)
                paths = [call.args[0] for call in read.call_args_list]
                for filename in ("drw_base.h", "libdwgr.cpp"):
                    self.assertEqual(paths.count(self.REPO / self.SOURCE.parent / filename), 1)
        with mock.patch.object(gap, "dwg_writer_dispatch", wraps=dwg_writer_dispatch) as dispatch:
            gap.build_report(self.REPO)
            dispatch.assert_called_once()

    def test_dwg_writer_lookups_are_scoped_to_one_build(self) -> None:
        first, second = self.temporary_repo(), self.temporary_repo()
        for repo in (first, second):
            (repo / gap.REFERENCE_INPUT).write_text(
                "## P0/P1/P2 Gaps\n| Example | DWG | geometry | 1 | LINE |\n", encoding="utf-8"
            )
        (second / self.SOURCE).write_text(self.IMPL, encoding="utf-8")

        def modes(repo: Path) -> set[str]:
            return {row.writer_mode for row in writer_inventory.build_rows(repo)
                    if row.format == "DWG" and row.feature_name == "LINE"}

        self.assertEqual(modes(first), {"raw-replay"})
        self.assertEqual(modes(second), {"blocked"})
        self.assertEqual(modes(first), {"raw-replay"})

    def test_optional_sibling_inputs_do_not_change_source_version_set(self) -> None:
        repo = self.temporary_repo()
        before = parse_versions(repo), dwg_writer_dispatch(repo)
        for name in ("dwg-parser", "dwg-writer", "libredwg"):
            sibling = repo.parent / name / "src"
            sibling.mkdir(parents=True)
            (sibling / "versions.ts").write_text('const versions = ["AC9999"];', encoding="utf-8")
        self.assertEqual((parse_versions(repo), dwg_writer_dispatch(repo)), before)


if __name__ == "__main__":
    unittest.main()
