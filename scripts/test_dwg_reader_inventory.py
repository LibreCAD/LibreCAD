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

"""Source probes for DWG reader routes, independent of sibling repositories."""

from pathlib import Path
import unittest

import dwg_cross_read_parity_inventory as parity
import dwg_dxf_coverage_inventory as coverage
from dwg_inventory_common import dwg_reader_bodies, extract_dwg_typed_names, local_reader_surfaces


class ReaderInventoryTests(unittest.TestCase):
    REPO = Path(__file__).resolve().parents[1]

    def test_exact_reader_implementation(self):
        obj = "bool dwgReader::readDwgObject() { readOne(); }"
        decoys = "bool dwgReader::readDwgObjects() { loop(); }" + obj
        legacy = "bool dwgReader::readDwgEntity() { direct(); }"
        wrapper = "bool dwgReader::readDwgEntity() { return readDwgEntityWithOutput(); }"
        impl = "bool dwgReader::readDwgEntityWithOutput() { staged(); }"
        self.assertEqual(dwg_reader_bodies(decoys + legacy), (legacy, obj))
        self.assertEqual(dwg_reader_bodies(wrapper + decoys + impl), (impl, obj))
        for missing in (decoys, legacy, wrapper + decoys,
                        wrapper.replace("Output(", "Output (") + decoys,
                        "/* " + impl + " */" + wrapper + decoys,
                        impl.replace("staged();", "") + decoys,
                        impl + obj.replace("readOne();", "")):
            with self.subTest(missing=missing), self.assertRaises(SystemExit):
                dwg_reader_bodies(missing)

    def test_raw_branch_cannot_borrow_a_callback(self):
        block = """
        if (rn == "RAW") { intfa.addUnsupportedObject(raw); }
        if (rn == "RAW_ENTITY") { intfa.addRawDxfEntity(e); }
        if (rn == "RAW_OBJECT") { output.appendValue(e, &DRW_Interface::addRawDxfObject); }
        if (rn == "STAGED") { output.appendValue(e, &DRW_Interface::addMesh); }
        if (rn == "ALIAS" || recName == "DIRECT") { intfa.addSunStudy(e); }
        """
        self.assertEqual(extract_dwg_typed_names(block), {"STAGED", "ALIAS", "DIRECT"})

    def test_live_reader_surfaces(self):
        local = local_reader_surfaces(self.REPO)
        self.assertIn(19, local["dwg_entity_cases"])
        entities, objects = coverage.local_fixed_dwg_ids(self.REPO)
        self.assertIn(19, entities)
        self.assertIn(19, parity.local_dwg_routes(self.REPO)[1])
        self.assertTrue({"MESH", "GEOPOSITIONMARKER", "SUNSTUDY"} <= local["dwg_typed_names"])
        self.assertNotIn(1127, entities)
        self.assertNotIn(1128, objects)
        self.assertIn(1127, local["dwg_fixed_entity_shell_types"])
        self.assertIn(1128, local["dwg_fixed_object_shell_types"])
        for name in ("ACDBASSOC_UNKNOWN", "ACSH_UNKNOWN"):
            self.assertNotEqual(coverage.local_status("DWG custom class", name, local), "typed-custom")


if __name__ == "__main__":
    unittest.main()
