@echo off
rem ===========================================================================
rem  RB-set-syncfill.cmd   [one double-click per switch, one UAC]
rem
rem  Sets Parameters\SyncReadFill (0/1/2) for RAMBlockCache.
rem  Requires a REBOOT to take effect: the driver reads it once in DriverEntry
rem  (rbdriver.c:1360) and has no hot-update path.
rem
rem  Usage from an elevated prompt:
rem      RB-set-syncfill.cmd 1
rem  Or just double-click and type the value.
rem
rem  0 = baseline (313 behavior), 1 = non-paged reads only, 2 = include paged
rem
rem  ASCII only.
rem ===========================================================================
setlocal EnableExtensions
title RAMBlockCache - set SyncReadFill

set "VAL=%~1"
if "%VAL%"=="" (
    echo   SyncReadFill values:
    echo     0 = baseline ^(313^), zero coverage, zero risk
    echo     1 = non-paged reads only ^(sync hit + completion fill^)
    echo     2 = all IRP_MJ_READ including IRP_PAGING_IO
    echo.
    set /p "VAL=Enter value [0/1/2]: "
)
if not "%VAL%"=="0" if not "%VAL%"=="1" if not "%VAL%"=="2" (
    echo [ERROR] value must be 0, 1 or 2 ^(got "%VAL%"^)
    pause
    exit /b 2
)

net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo [info] not elevated, requesting UAC ...
    powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -ArgumentList '%VAL%' -Verb RunAs"
    exit /b 0
)

if defined PSModulePath set "PSModulePath=C:\Program Files\WindowsPowerShell\Modules;C:\Windows\system32\WindowsPowerShell\v1.0\Modules"

set "KEY=HKLM\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Parameters"

echo ==================================================================
echo   setting %KEY%\SyncReadFill = %VAL%
echo ==================================================================
reg add "%KEY%" /v SyncReadFill /t REG_DWORD /d %VAL% /f >nul
if errorlevel 1 (
    echo [ERROR] reg add failed.
    pause
    exit /b 3
)
reg query "%KEY%" /v SyncReadFill

echo.
echo [OK] SyncReadFill = %VAL% written.
echo      REBOOT REQUIRED - the driver only reads this in DriverEntry.
echo.
echo      After reboot, verify with:
echo        pwsh -File deliverables\RB-test-nobuf-read.ps1     ^(for =1^)
echo.
pause
exit /b 0
