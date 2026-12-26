# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreCAD.org

# Leave LibreCAD.exe in place, as it would be after a later plugin fails.
# Record the first argument of each build tool and fail one command at a time.
$ErrorActionPreference = 'Stop'
$root = Join-Path ([IO.Path]::GetTempPath()) ([IO.Path]::GetRandomFileName())
New-Item -ItemType Directory -Force -Path "$root\scripts", "$root\windows" | Out-Null
try {
    Copy-Item "$PSScriptRoot\..\build-windows.bat" "$root\scripts"
    Set-Content "$root\scripts\set-windows-env.bat" 'set PATH=%SystemRoot%\System32' -Encoding ASCII
    New-Item -ItemType File "$root\windows\LibreCAD.exe" | Out-Null
    Add-Type -OutputAssembly "$root\qmake.exe" -OutputType ConsoleApplication -TypeDefinition @'
using System;
using System.IO;
class BuildTool {
    static int Main(string[] args) {
        File.AppendAllText("calls.txt", args[0] + Environment.NewLine);
        return args[0] == Environment.GetEnvironmentVariable("FAIL_AT") ? 1 : 0;
    }
}
'@
    Copy-Item "$root\qmake.exe" "$root\windeployqt.exe"
    Copy-Item "$root\qmake.exe" "$root\mingw32-make.exe"
    Push-Location "$root\scripts"
    try {
        foreach ($toolchain in 'MinGW', 'MSVC') {
            if ($toolchain -eq 'MSVC') {
                Copy-Item ..\qmake.exe ..\cl.exe
                Rename-Item ..\mingw32-make.exe nmake.exe
            }
            $expected = @()
            foreach ($stage in 'librecad.pro', 'clean', 'release', '--release') {
                $expected += $stage
                Remove-Item ..\calls.txt -ErrorAction SilentlyContinue
                # Use a batch caller like the Actions cmd shell and check its exit code.
                Set-Content .\test.cmd @("@set FAIL_AT=$stage", '@call build-windows.bat', '@exit /b %errorlevel%') -Encoding ASCII
                & $env:ComSpec /d /c 'call test.cmd'
                $code = $LASTEXITCODE
                $calls = Get-Content ..\calls.txt
                if ($code -eq 0 -or ($calls -join ',') -ne ($expected -join ',')) {
                    throw "$toolchain did not propagate the failure at $stage (exit $code, calls $calls)"
                }
                Write-Host "PASS $toolchain stopped at $stage"
            }
        }
    } finally {
        Pop-Location
    }
} finally {
    Remove-Item -LiteralPath $root -Recurse -Force
}

# The final fixture deliberately returned a nonzero native exit code.
exit 0
