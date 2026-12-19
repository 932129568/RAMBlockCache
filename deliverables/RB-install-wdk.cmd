@echo off
rem ===========================================================================
rem  RB-install-wdk.cmd   [one double-click, one UAC]
rem
rem  Installs the FULL Windows Driver Kit 10.0.26100 (matching SDK 10.0.26100.0)
rem  via winget. This is what provides Include\<ver>\shared\fltUserStructures.h,
rem  without which the V12 minifilter cannot compile.
rem
rem  Why winget: the NuGet package microsoft.windows.wdk.x64 is trimmed and
rem  does NOT contain the FSFilter headers (verified: fltUserStructures.h and
rem  define FLTAPI are both absent from the whole package).
rem
rem  ASCII only.
rem ===========================================================================
setlocal EnableExtensions
title RAMBlockCache - install full WDK

net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo [info] not elevated, requesting UAC ...
    powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b 0
)

if defined PSModulePath set "PSModulePath=C:\Program Files\WindowsPowerShell\Modules;C:\Windows\system32\WindowsPowerShell\v1.0\Modules"

echo ==================================================================
echo   Installing Windows Driver Kit 10.0.26100 (full)
echo   This downloads ~100 MB and may take a few minutes.
echo ==================================================================
echo.

winget install --id Microsoft.WindowsWDK.10.0.26100 ^
    --accept-package-agreements --accept-source-agreements
set "RC=%ERRORLEVEL%"

echo.
echo winget exit code = %RC%
echo.

echo === verification: does shared\fltUserStructures.h exist now? ===
set "FOUND="
for %%D in ("C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0\shared\fltUserStructures.h" ^
            "C:\Program Files\Windows Kits\10\Include\10.0.26100.0\shared\fltUserStructures.h") do (
    if exist %%D (
        echo   FOUND: %%D
        set "FOUND=1"
    )
)
if not defined FOUND (
    echo   [MISS] fltUserStructures.h not found.
    echo.
    echo   Possible reasons:
    echo     1. winget installed a trimmed set (re-run with the GUI installer)
    echo     2. install still running / needs reboot
    echo     3. WDK went to a different version dir ^(check Include\*\km^)
    echo.
    echo   Manual fallback: download wdksetup.exe from
    echo     https://go.microsoft.com/fwlink/?linkid=2249776
    echo   and run it, selecting the full "Windows Driver Kit" feature.
    echo.
    pause
    exit /b 2
)

echo.
echo   shared\fltUserStructures.h is present.
echo.
echo   Next: point build\sources.manifest.json wdkRoot at the real WDK,
echo   or verify whether the NuGet package was refreshed. Current value:
echo     .nuget/packages/microsoft.windows.wdk.x64/10.0.26100.6584/c
echo   Full WDK install root is normally:
echo     C:\Program Files (x86)\Windows Kits\10\
echo.
echo   Then run:  build\build.ps1 -Target minifilter
echo.
pause
exit /b 0
