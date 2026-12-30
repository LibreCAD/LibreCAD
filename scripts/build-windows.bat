@echo off
setlocal enabledelayedexpansion
call set-windows-env.bat
pushd .. || exit /b 1
rem Use the Qt kit's target, including when qmake is a cross-build wrapper.
set "LC_SPEC="
set "LC_QT_BINS="
for /f "tokens=1,* delims=:" %%a in ('qmake -query') do (
    if "%%a"=="QMAKE_XSPEC" set "LC_SPEC=%%b"
    if "%%a"=="QT_INSTALL_BINS" set "LC_QT_BINS=%%b"
)
if not defined LC_SPEC goto :buildFailed
if not defined LC_QT_BINS goto :buildFailed
call qmake librecad.pro -r CONFIG+=release || goto :buildFailed
if /I "%LC_SPEC:~-5%"=="-msvc" (
    if /I not "%~1"=="NoClean" (
        nmake clean || goto :buildFailed
    )
    nmake release || goto :buildFailed
) else if /I "%LC_SPEC:~-4%"=="-g++" (
    if /I not "%~1"=="NoClean" (
        mingw32-make.exe clean || goto :buildFailed
    )
    mingw32-make.exe release -j4 || goto :buildFailed
) else (
    echo [ERROR] Unsupported Qt target %LC_SPEC%.
    goto :buildFailed
)

rem Both executables and the shared Qt runtime must match before deployment.
rem Static Qt kits have no Qt6Core.dll.
set "LC_QT_CORE="
if exist "%LC_QT_BINS%\Qt6Core.dll" set LC_QT_CORE="%LC_QT_BINS%\Qt6Core.dll"
set "LC_EXE_ARCH="
for %%f in ("windows\LibreCAD.exe" "windows\LibreCADOffsetWorker.exe" %LC_QT_CORE%) do (
    set "LC_FILE_ARCH="
    for /f "usebackq delims=" %%a in (`powershell.exe -NoProfile -ExecutionPolicy Bypass -File "scripts\exe-arch.ps1" "%%~f"`) do set "LC_FILE_ARCH=%%a"
    if not defined LC_FILE_ARCH (
        echo [ERROR] Missing or invalid executable %%f.
        goto :buildFailed
    )
    if not defined LC_EXE_ARCH set "LC_EXE_ARCH=!LC_FILE_ARCH!"
    if /I not "!LC_FILE_ARCH!"=="!LC_EXE_ARCH!" (
        echo [ERROR] %%f is !LC_FILE_ARCH!, expected !LC_EXE_ARCH!.
        goto :buildFailed
    )
)
echo [INFO] LibreCAD and LibreCADOffsetWorker are built for %LC_EXE_ARCH%.
rem LC_ARCH says what the build is expected to be.
if defined LC_ARCH if /I not "%LC_ARCH%"=="%LC_EXE_ARCH%" (
    echo [ERROR] LC_ARCH is "%LC_ARCH%", but windows\LibreCAD.exe is built for %LC_EXE_ARCH%.
    goto :buildFailed
)
echo windeployqt: deploying from %CD%
windeployqt6.exe --release --compiler-runtime windows\LibreCAD.exe || goto :buildFailed
rem Copy MSVC runtime DLLs (VCRUNTIME140_1.dll, MSVCP140*.dll, ...) into windows\
rem so the NSIS installer is self-contained. windeployqt --compiler-runtime on
rem Qt 6 only copies vc_redist.<arch>.exe (when present), not the DLLs.
rem Skip silently for non-MSVC builds where vswhere/VC143.CRT won't be available.
if /I "%LC_SPEC:~-5%"=="-msvc" (
    echo Copying MSVC runtime DLLs for %LC_EXE_ARCH% into windows\
    powershell.exe -ExecutionPolicy Bypass -File "%~dp0copy-vc-runtime.ps1" -Architecture %LC_EXE_ARCH% -Destination "%CD%\windows"
    if errorlevel 1 (
        echo [WARNING] copy-vc-runtime.ps1 failed; installer may be missing VCRUNTIME140_1.dll etc.
    )
)
for %%f in (librecad\ts\*.ts plugins\ts\*.ts) do (
  lrelease.exe "%%f"
)
echo [INFO] Extracting version (SCMREVISION)...
set SCMREVISION=unknown
rem Read only the literal fallback, excluding Git expressions inside qmake scopes.
for /f "tokens=1,* delims==" %%a in ('findstr /B /L /C:"LC_VERSION=" librecad\src\lc_build.pri 2^>nul') do set "SCMREVISION=%%~b"
rem Override with Git if available (mimics lc_build.pri logic)
where git >nul 2>nul
if %errorlevel%==0 (
    if exist .git (
        for /f "delims=" %%i in ('git describe --always 2^>nul') do set SCMREVISION=%%i
    )
)
rem If MSYSGIT_DIR is set, use it as alternative (like in lc_build.pri)
if NOT "_%MSYSGIT_DIR%"=="_" (
    for /f "delims=" %%i in ('"%MSYSGIT_DIR%\git.exe" describe --always 2^>nul') do set SCMREVISION=%%i
)
if "!SCMREVISION!"=="unknown" (
    echo [WARNING] Could not extract version. Using hardcoded default.
    set SCMREVISION=2.2.2-alpha
)
echo "SCMREVISION=%SCMREVISION%"
:: Input string (e.g., 2.2.1.3-*, 2.2.2-alpha)
set "input=%SCMREVISION%"
if "!input!"=="" set "input=2.2.2-alpha*"

rem 1. Scan for the first character that is NOT 0-9 or .
set "CLEAN_VERSION="
for /L %%i in (0,1,50) do (
    set "char=!input:~%%i,1!"
    if "!char!"=="" goto :done_scan

    echo !char!| findstr /R "[0-9.]" >nul
    if errorlevel 1 (
        goto :done_scan
    ) else (
        set "CLEAN_VERSION=!CLEAN_VERSION!!char!"
    )
)

:done_scan
:: 2. Split and pad with zeros to ensure X.X.X.X format
for /f "tokens=1-4 delims=." %%a in ("!CLEAN_VERSION!") do (
    set "v1=%%a" & set "v2=%%b" & set "v3=%%c" & set "v4=%%d"
)

for %%v in (v1 v2 v3 v4) do if "!%%v!"=="" set "%%v=0"

set "VIProductVersion=!v1!.!v2!.!v3!.!v4!"

popd
call set-windows-env.bat
echo "SCMREVISION=%SCMREVISION%"
if "!LC_SKIP_NSIS!"=="1" (
    echo [INFO] Skipping NSIS packaging ^(LC_SKIP_NSIS=1^)
    exit /b 0
)
if _%LC_NSIS_FILE%==_ (
    set LC_NSIS_FILE=nsis-msvc.nsi
)
pushd postprocess-windows
rem The installer is the one of the program that was built. Without a flag
rem nsis-msvc.nsi makes the one for x86.
set NSIS_FLAGS=/X"SetCompressor /FINAL lzma" /V4
if /I "!LC_EXE_ARCH!"=="AMD64" (
    set NSIS_FLAGS=!NSIS_FLAGS! /DWIN64 /DAMD64
) else if /I "!LC_EXE_ARCH!"=="ARM64" (
    set NSIS_FLAGS=!NSIS_FLAGS! /DWIN64 /DARM64
)
rem Pass the extracted SCMREVISION to NSIS
echo "SCMREVISION=%SCMREVISION%"
set NSIS_FLAGS=!NSIS_FLAGS! /DSCMREVISION="!SCMREVISION!" /DVIProductVersion="!VIProductVersion!"
makensis.exe !NSIS_FLAGS! %LC_NSIS_FILE% || goto :buildFailed
popd
exit /b 0

:buildFailed
popd
exit /b 1
