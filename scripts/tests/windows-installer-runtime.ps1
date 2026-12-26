# SPDX-License-Identifier: GPL-2.0-or-later
# Check the NSIS payload without relying on the runner's installed VC runtime.
param(
    [Parameter(Mandatory=$true)]
    [ValidateSet('x86', 'AMD64')]
    [string]$Architecture,
    [string]$Installer = 'generated/LibreCAD-*.exe'
)

$ErrorActionPreference = 'Stop'
$files = @(Get-Item -Path $Installer)
if ($files.Count -ne 1) { throw "Expected exactly one installer at $Installer" }
$required = @('LibreCAD.exe', 'vcruntime140.dll', 'msvcp140.dll', 'msvcp140_1.dll')
if ($Architecture -eq 'AMD64') { $required += 'vcruntime140_1.dll' }
$dir = Join-Path ([IO.Path]::GetTempPath()) ([IO.Path]::GetRandomFileName())
New-Item -ItemType Directory -Path $dir | Out-Null
try {
    & 7z x -y -ssc- "-o$dir" $files[0].FullName @required | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "Cannot extract $Installer" }
    foreach ($name in $required) {
        $file = Join-Path $dir $name
        if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { throw "Installer missing $name" }
        $actual = & "$PSScriptRoot/../exe-arch.ps1" $file
        if ($actual -ne $Architecture) { throw "$name is $actual, expected $Architecture" }
    }
    Write-Host "Verified $Architecture LibreCAD and VC runtime in $($files[0].Name)"
} finally {
    Remove-Item -LiteralPath $dir -Recurse -Force
}
