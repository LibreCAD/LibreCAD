#!/usr/bin/env python3
"""Exercise the system-codec consumer with locally generated DWG controls.

The generator and mutator come from the same pinned libdxfrw source checkout.
All drawings and detailed logs live in a temporary directory and are removed.
This is a bounded source-evidence test, not a format-support qualification.
"""

import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def run(command, log, env=None):
    with log.open("wb") as output:
        result = subprocess.run(command, stdout=output, stderr=subprocess.STDOUT,
                                env=env, timeout=120, check=False)
    if result.returncode:
        failures = ""
        with log.open("r", encoding="utf-8", errors="replace") as output:
            for line in output:
                if "FAILED:" in line:
                    failures += line[:8192 - len(failures)]
                    if len(failures) >= 8192:
                        break
        with log.open("rb") as output:
            output.seek(max(0, log.stat().st_size - 16384))
            tail = output.read().decode("utf-8", "replace")
        raise RuntimeError(f"{command[0]} exited {result.returncode}:\n{failures}{tail}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generator", type=Path, required=True)
    parser.add_argument("--mutator", type=Path, required=True)
    parser.add_argument("--consumer", type=Path, required=True)
    args = parser.parse_args()
    generator, mutator, consumer = (path.resolve(strict=True) for path in
                                    (args.generator, args.mutator, args.consumer))
    with tempfile.TemporaryDirectory(prefix="librecad-physical-source-") as temporary:
        root = Path(temporary).resolve()
        def generate(label, *options):
            log = root / f"{label}-generator.log"
            run([str(generator), "--keep", str(root), *options], log)
            if log.stat().st_size > 4 * 1024 * 1024:
                raise RuntimeError("generator log exceeded the bounded control size")
            reports = [line.removeprefix("AC1024_OUTPUT ") for line in
                       log.read_text(encoding="utf-8").splitlines()
                       if line.startswith("AC1024_OUTPUT ")]
            if len(reports) != 1:
                raise RuntimeError("generator did not identify exactly one output directory")
            directory = Path(reports[0]).resolve(strict=True)
            if not directory.is_relative_to(root) or directory == root:
                raise RuntimeError("generator output is outside the temporary directory")
            source = (directory / "selected-block-record.dwg").resolve(strict=True)
            if source.parent != directory or not source.is_file() or source.stat().st_size > 8 * 1024 * 1024:
                raise RuntimeError("generated source is outside the bounded control profile")
            return source

        original = generate("implicit")
        source_hash = hashlib.sha256(original.read_bytes()).hexdigest()
        swapped = root / "swapped.dwg"
        run([sys.executable, "-B", str(mutator), "--source", str(original),
             "--sha256", source_hash, "--output", str(swapped)], root / "mutation.log")
        if not swapped.is_file() or swapped.stat().st_size > 8 * 1024 * 1024:
            raise RuntimeError("mutation did not produce a bounded control")
        env = os.environ.copy()
        # This generator uses implicit BYLAYER; the broader material graph
        # profile remains refused and is not an assertion of this control.
        env.pop("LIBRECAD_DWG_PLANAR_EXPECT_STAGED", None)
        env.update({
            "QT_QPA_PLATFORM": "offscreen",
            "LIBRECAD_DWG_PLANAR_SOURCE": str(original),
            "LIBRECAD_DWG_PLANAR_EXPECT_MATERIAL_GATE": "0",
            "LIBRECAD_DWG_BLOCK_NAME_PROFILE": "unterminated",
            "LIBRECAD_DWG_BLOCK_RECORD_OBSERVED": "1",
            "LIBRECAD_DWG_BLOCK_RECORD_EXACT": "1",
            "LIBRECAD_DWG_BLOCK_REACHABILITY": "1",
            "LIBRECAD_DWG_PLANAR_EXPECT_GROUP_EXACT": "1",
            "LIBRECAD_DWG_PLANAR_EXPECT_CMATERIAL": "Global",
            "LIBRECAD_DWG_EXPECT_PHYSICAL": "1",
            "LIBRECAD_DWG_PHYSICAL_SWAPPED_SOURCE": str(swapped),
        })
        run([str(consumer), "[.dwg-planar-material-source]", "--reporter", "compact"],
            root / "consumer.log", env)
        explicit = generate("explicit", "3", "explicit-bylayer")
        env.update({"LIBRECAD_DWG_PLANAR_SOURCE": str(explicit),
                    "LIBRECAD_DWG_PLANAR_EXPECT_MATERIAL_GATE": "1",
                    "LIBRECAD_DWG_PLANAR_EXPECT_STAGED": "1"})
        env.pop("LIBRECAD_DWG_PHYSICAL_SWAPPED_SOURCE", None)
        run([str(consumer), "[.dwg-planar-material-source]", "--reporter", "compact"],
            root / "explicit-consumer.log", env)
        explicit_hash = hashlib.sha256(explicit.read_bytes()).hexdigest()
        print(f"Generated AC1024 physical-source, swapped retry and staged control passed; "
              f"implicit SHA-256 {source_hash}; explicit SHA-256 {explicit_hash}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, subprocess.TimeoutExpired) as error:
        print(f"Physical-source control failed: {error}", file=sys.stderr)
        sys.exit(1)
