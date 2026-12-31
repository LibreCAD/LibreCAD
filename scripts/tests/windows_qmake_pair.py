# SPDX-License-Identifier: GPL-2.0-or-later
"""Test the Windows build driver with two tiny Qt programs under vcvarsall."""
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile


def fixture(root):
    scripts = root / "scripts"
    scripts.mkdir()
    for name in ("build-windows.bat", "set-windows-env.bat", "exe-arch.ps1", "copy-vc-runtime.ps1"):
        shutil.copy(Path(__file__).resolve().parents[1] / name, scripts)
    (root / "librecad.pro").write_text("TEMPLATE = subdirs\nSUBDIRS = app worker\n")
    (root / "main.cpp").write_text("#include <QtCore/qglobal.h>\nint main() { return !qVersion(); }\n")
    for subdir, target in (("app", "LibreCAD"), ("worker", "LibreCADOffsetWorker")):
        (root / subdir).mkdir()
        (root / subdir / (subdir + ".pro")).write_text(
            f"TARGET = {target}\nQT = core\nCONFIG += console debug_and_release\n"
            "SOURCES = ../main.cpp\nDESTDIR = ../windows\nQMAKE_CLEAN += clean.marker\n")


def verify(root):
    def build(case, clean=False, error=None, arch=None):
        env = dict(os.environ, LC_SKIP_NSIS="1")
        env.pop("LC_ARCH", None)
        if arch:
            env["LC_ARCH"] = arch
        args = ["cmd.exe", "/d", "/c", "build-windows.bat"]
        if not clean:
            args.append("NoClean")
        result = subprocess.run(args, cwd=root / "scripts", env=env, timeout=120,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                text=True, errors="replace")
        deployed = "windeployqt: deploying" in result.stdout
        expected = error is None
        if deployed != expected or (result.returncode == 0) != expected or (error and error not in result.stdout):
            raise RuntimeError(f"{case} returned {result.returncode}\n{result.stdout}")
        print("Passed", case, flush=True)

    marker = root / "app/clean.marker"
    marker.touch()
    build("clean", clean=True)
    if marker.exists():
        raise RuntimeError("clean skipped")
    marker.touch()
    build("incremental")
    if not marker.exists():
        raise RuntimeError("NoClean cleaned the project")
    build("wrong target architecture", arch="x86", error='LC_ARCH is "x86"')

    # Keep the old binaries throughout both failed build steps.
    project = root / "librecad.pro"
    project.write_text("error(intentional-qmake-failure)\n")
    build("stale output after qmake failure", error="intentional-qmake-failure")
    project.write_text("TEMPLATE = subdirs\nSUBDIRS = app\n")
    (root / "app/broken.cpp").write_text("#error intentional-compile-failure\n")
    app = root / "app/app.pro"
    original = app.read_text()
    app.write_text(original + "SOURCES += broken.cpp\n")
    build("stale output after compile failure", error="intentional-compile-failure")
    app.write_text(original)

    # Only the GUI is in the project now, so make cannot restore the worker.
    worker = root / "windows/LibreCADOffsetWorker.exe"
    saved = worker.with_suffix(".saved")
    worker.rename(saved)
    build("missing worker", error="Missing or invalid executable")
    # A minimal DOS and PE header with the opposite machine type.
    worker.write_bytes(b"MZ" + bytes(58) + struct.pack("<I4sH", 64, b"PE\0\0", 0x14C))
    build("x86 worker in a 64-bit build", error="is x86, expected")

    # A mismatched runtime must fail without printing the valid pair's architecture.
    runtime = root / "Qt6Core.dll"
    worker.rename(runtime)
    result = subprocess.run(
        ["powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
         "scripts/exe-arch.ps1", "windows/LibreCAD.exe", str(saved), runtime.name],
        cwd=root, timeout=120, capture_output=True, text=True, errors="replace")
    if result.returncode == 0 or result.stdout.strip() or "Qt6Core.dll is x86, expected" not in result.stderr:
        raise RuntimeError(f"Unexpected runtime check: {result.stdout} {result.stderr}")
    print("Passed mismatched Qt runtime", flush=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temp:
        fixture(Path(temp))
        verify(Path(temp))
