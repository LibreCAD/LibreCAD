# Capture the actual GUI from the unpacked MSIX payload on a disposable runner.
# QT_SCALE_FACTOR simulates Qt scaling; it does not change Windows display DPI.
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$Executable,
    [Parameter(Mandatory = $true)][string]$Drawing,
    [Parameter(Mandatory = $true)][string]$OutputDirectory
)

$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true') {
    throw 'This smoke test changes user settings and must run on a disposable GitHub runner.'
}
if (-not (Test-Path -LiteralPath $Executable -PathType Leaf) -or
    -not (Test-Path -LiteralPath $Drawing -PathType Leaf)) {
    throw 'The staged LibreCAD executable or test drawing is missing.'
}

Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;

public struct LibreCADWindowRect { public int Left, Top, Right, Bottom; }
public static class LibreCADWindowCapture {
    [DllImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool GetWindowRect(IntPtr window, out LibreCADWindowRect rect);
    [DllImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool PrintWindow(IntPtr window, IntPtr dc, uint flags);
    [DllImport("user32.dll")]
    public static extern bool ShowWindow(IntPtr window, int command);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern IntPtr SendMessageTimeout(IntPtr window, uint message, UIntPtr wParam,
        string lParam, uint flags, uint timeout, out UIntPtr result);
}
'@

$settingsRoot = 'HKCU:\Software\LibreCAD\LibreCAD'
$startup = Join-Path $settingsRoot 'Startup'
$theme = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize'
# Refuse to remove or overwrite a real LibreCAD profile. A package job gets a
# fresh VM; the first-run setting would otherwise open a modal dialog.
if (Test-Path -LiteralPath $settingsRoot) {
    throw 'The runner already has LibreCAD settings; GUI smoke requires a clean profile.'
}
$oldTheme = Get-ItemProperty -LiteralPath $theme -Name AppsUseLightTheme -ErrorAction SilentlyContinue
$hadTheme = $null -ne $oldTheme
$oldScale = $env:QT_SCALE_FACTOR
$oldPlatform = $env:QT_QPA_PLATFORM
$process = $null
$broadcastResult = [UIntPtr]::Zero
New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
try {
    New-Item -Path $startup -Force | Out-Null
    New-ItemProperty -LiteralPath $startup -Name FirstLoad -PropertyType DWord -Value 0 -Force | Out-Null
    New-ItemProperty -LiteralPath $startup -Name ShowSplash -PropertyType DWord -Value 0 -Force | Out-Null
    New-ItemProperty -LiteralPath $startup -Name Maximize -PropertyType DWord -Value 1 -Force | Out-Null
    New-Item -Path $theme -Force | Out-Null
    New-ItemProperty -LiteralPath $theme -Name AppsUseLightTheme -PropertyType DWord -Value 0 -Force | Out-Null
    [void][LibreCADWindowCapture]::SendMessageTimeout([IntPtr]0xffff, 0x001a, [UIntPtr]::Zero,
        'ImmersiveColorSet', 2, 1000, [ref]$broadcastResult)
    $env:QT_QPA_PLATFORM = 'windows'

    foreach ($scale in @(1, 2)) {
        $env:QT_SCALE_FACTOR = "$scale"
        # This is a direct launch from the staged MSIX payload, not a claim
        # that activation occurred under the package identity.
        $process = Start-Process -FilePath $Executable -ArgumentList @(
            '-platform', 'windows:darkmode=2', '-style', 'fusion', "`"$Drawing`"") -PassThru
        try {
            $deadline = [DateTime]::UtcNow.AddSeconds(90)
            $window = [IntPtr]::Zero
            do {
                Start-Sleep -Milliseconds 500
                $process.Refresh()
                if ($process.HasExited) { throw "LibreCAD exited before its GUI appeared at scale $scale." }
                if ($process.MainWindowHandle -ne [IntPtr]::Zero -and $process.MainWindowTitle -match 'LibreCAD') {
                    $window = $process.MainWindowHandle
                    break
                }
            } while ([DateTime]::UtcNow -lt $deadline)
            if ($window -eq [IntPtr]::Zero) { throw "LibreCAD GUI did not appear at scale $scale." }
            [void][LibreCADWindowCapture]::ShowWindow($window, 3)
            Start-Sleep -Seconds 3
            $rect = New-Object LibreCADWindowRect
            if (-not [LibreCADWindowCapture]::GetWindowRect($window, [ref]$rect)) {
                throw "Could not obtain the LibreCAD window bounds at scale $scale."
            }
            $width = $rect.Right - $rect.Left
            $height = $rect.Bottom - $rect.Top
            if ($width -lt 640 -or $height -lt 480) {
                throw "Unexpected LibreCAD window size ${width}x${height} at scale $scale."
            }
            # GDI's PrintWindow does not populate an alpha channel. Capture
            # into an opaque bitmap so saved PNGs are not transparent.
            $bitmap = New-Object System.Drawing.Bitmap -ArgumentList @(
                $width, $height, [System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
            $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
            try {
                $hdc = $graphics.GetHdc()
                try { $printed = [LibreCADWindowCapture]::PrintWindow($window, $hdc, 2) }
                finally { $graphics.ReleaseHdc($hdc) }
                if (-not $printed) { throw "PrintWindow failed at scale $scale." }
                $output = Join-Path $OutputDirectory "librecad-dark-qt-scale-$scale.png"
                $bitmap.Save($output, [System.Drawing.Imaging.ImageFormat]::Png)

                # Reject blank and light UI captures. These checks do not
                # replace visual inspection of individual toolbar icons.
                $samples = 0; $dark = 0; $bright = 0; $green = 0
                $colors = New-Object 'System.Collections.Generic.HashSet[int]'
                $top = [Math]::Min($height, [Math]::Max(150, [int]($height / 4)))
                for ($y = 30; $y -lt $top; $y += 4) {
                    for ($x = 0; $x -lt $width; $x += 4) {
                        $pixel = $bitmap.GetPixel($x, $y)
                        [void]$colors.Add($pixel.ToArgb())
                        $samples++
                        if ($pixel.R -lt 85 -and $pixel.G -lt 85 -and $pixel.B -lt 85) { $dark++ }
                        if ($pixel.R -gt 180 -and $pixel.G -gt 180 -and $pixel.B -gt 180) { $bright++ }
                        if ($pixel.G -gt 120 -and $pixel.G -gt (1.5 * $pixel.R) -and $pixel.G -gt (1.2 * $pixel.B)) { $green++ }
                    }
                }
                Write-Host "Qt scale $scale capture: ${width}x${height}, samples=$samples dark=$dark bright=$bright green=$green colors=$($colors.Count): $output"
                if ($samples -eq 0 -or $dark -lt ($samples / 4) -or $bright -lt 10 -or $green -lt 5 -or $colors.Count -lt 8) {
                    throw "GUI capture is blank, not dark, or lacks visible toolbar content at scale $scale."
                }
            } finally {
                $graphics.Dispose()
                $bitmap.Dispose()
            }
        } finally {
            if ($process) {
                $process.Refresh()
                if (-not $process.HasExited) {
                    Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue
                    [void]$process.WaitForExit(10000)
                }
                $process.Dispose()
                $process = $null
            }
        }
    }
} finally {
    $env:QT_SCALE_FACTOR = $oldScale
    $env:QT_QPA_PLATFORM = $oldPlatform
    try {
        if ($hadTheme) {
            New-ItemProperty -LiteralPath $theme -Name AppsUseLightTheme -PropertyType DWord -Value $oldTheme.AppsUseLightTheme -Force | Out-Null
        } else {
            Remove-ItemProperty -LiteralPath $theme -Name AppsUseLightTheme -ErrorAction SilentlyContinue
        }
        [void][LibreCADWindowCapture]::SendMessageTimeout([IntPtr]0xffff, 0x001a, [UIntPtr]::Zero,
            'ImmersiveColorSet', 2, 1000, [ref]$broadcastResult)
    } catch { Write-Warning "Could not restore the runner's theme setting: $_" }
    try {
        if (Test-Path -LiteralPath $settingsRoot) { Remove-Item -LiteralPath $settingsRoot -Recurse -Force }
    } catch { Write-Warning "Could not remove the temporary LibreCAD settings: $_" }
}
