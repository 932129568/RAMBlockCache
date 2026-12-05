@echo off
rem ===========================================================================
rem  RB-swap-daemon.cmd        [one double-click, one UAC]
rem
rem  Deploys the freshly built bridge daemon and verifies the L-2 fix
rem  (/api/health + /api/stats report version 11.0.300 instead of 11.0.0).
rem
rem  Order matters: the HOST spawns the daemon, so the host must be stopped
rem  first. There is no RAMBlockCacheBridge scheduled task and no
rem  RBCBridgeDaemon service on this machine -- HKLM\Run only has
rem  RAMBlockCacheHost, which is what pulls the daemon up.
rem
rem  Touches ONLY the daemon exe. Does NOT run deploy.ps1, does NOT touch
rem  the driver, UpperFilters, service start type, or the armed baseline.
rem
rem  ASCII only. %~dp0 avoids CJK literals.
rem ===========================================================================
setlocal EnableExtensions
title RAMBlockCache - swap daemon exe + verify L-2

net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo [info] not elevated, requesting UAC ...
    powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b 0
)

rem Pin PSModulePath so a 5.1 child launched from a pwsh 7 parent keeps its cmdlets.
if defined PSModulePath set "PSModulePath=C:\Program Files\WindowsPowerShell\Modules;C:\Windows\system32\WindowsPowerShell\v1.0\Modules"

set "REPO=%~dp0.."
set "SRC=%REPO%\src\bridge-daemon\target\release\rbc-bridge-daemon.exe"
set "DST=%ProgramFiles%\RAMBlockCache\rbc-bridge-daemon.exe"
set "BAK=%DST%.old-20261205"

if not exist "%SRC%" (
    echo [ERROR] new daemon not found:
    echo         %SRC%
    echo         build it first:  build\build.ps1 -Target bridge-daemon
    pause
    exit /b 2
)
if not exist "%DST%" (
    echo [ERROR] installed daemon not found:
    echo         %DST%
    pause
    exit /b 2
)

echo ==================================================================
echo   BEFORE
echo ==================================================================
for /f "delims=" %%h in ('powershell -NoProfile -Command "(Get-FileHash -LiteralPath '%DST%' -Algorithm SHA256).Hash"') do echo   installed sha = %%h
for /f "delims=" %%h in ('powershell -NoProfile -Command "(Get-FileHash -LiteralPath '%SRC%' -Algorithm SHA256).Hash"') do echo   new       sha = %%h
echo.

echo [1/6] stopping host, then daemon ...
taskkill /IM RAMBlockCacheHost.exe /F >nul 2>&1
timeout /t 1 /nobreak >nul
taskkill /IM rbc-bridge-daemon.exe /F >nul 2>&1
timeout /t 2 /nobreak >nul

echo [2/6] backing up old exe ...
if exist "%BAK%" del /F /Q "%BAK%" >nul 2>&1
copy /Y "%DST%" "%BAK%" >nul
if errorlevel 1 (
    echo   [ERROR] backup failed, aborting before touching the target.
    pause
    exit /b 3
)
echo   backup = %BAK%

echo [3/6] copying new exe ...
copy /Y "%SRC%" "%DST%" >nul
if errorlevel 1 (
    echo   [ERROR] copy failed. Something still holds the file; retry.
    pause
    exit /b 4
)

echo [4/6] verifying landed hash ...
for /f "delims=" %%h in ('powershell -NoProfile -Command "(Get-FileHash -LiteralPath '%DST%' -Algorithm SHA256).Hash"') do set "NEWHASH=%%h"
for /f "delims=" %%h in ('powershell -NoProfile -Command "(Get-FileHash -LiteralPath '%SRC%' -Algorithm SHA256).Hash"') do set "SRCHASH=%%h"
echo   installed = %NEWHASH%
echo   expected  = %SRCHASH%
if /I not "%NEWHASH%"=="%SRCHASH%" (
    echo   [ERROR] hash mismatch after copy. Rolling back ...
    copy /Y "%BAK%" "%DST%" >nul
    pause
    exit /b 5
)

echo [5/6] starting daemon via the SYSTEM task (no console window) ...
rem [FIX 2026-12-05] Do NOT use "start "" exe" here: the daemon is a console
rem subsystem binary, so that opens a visible black window -- closing it kills
rem the daemon, and the 5199 endpoint dies silently (observed 15:00-15:13).
rem Preferred path is the SYSTEM scheduled task RAMBlockCacheBridge (AtStartup
rem + 5min watchdog): no window, SYSTEM rights (needed for the control device),
rem and it reseats itself if the process ever goes away.
schtasks /run /tn RAMBlockCacheBridge >nul 2>&1
if errorlevel 1 (
    echo   [warn] task RAMBlockCacheBridge not found; hidden fallback launch
    powershell -NoProfile -Command "Start-Process -FilePath '%DST%' -WindowStyle Hidden"
)
timeout /t 6 /nobreak >nul

echo [6/6] verifying L-2 (/api/health + /api/stats version) ...
powershell -NoProfile -Command "try { $h = Invoke-RestMethod 'http://127.0.0.1:5199/api/health' -TimeoutSec 8; $s = Invoke-RestMethod 'http://127.0.0.1:5199/api/stats' -TimeoutSec 8; Write-Host ('  health.version  = ' + $h.version); Write-Host ('  stats.version   = ' + $s.version); Write-Host ('  driverConnected = ' + $h.driverConnected); Write-Host ('  ok              = ' + $h.ok); if ($h.version -eq '11.0.300' -and $s.version -eq '11.0.300') { Write-Host '  L2_VERDICT      = PASS' } else { Write-Host '  L2_VERDICT      = FAIL (expected 11.0.300 in BOTH health and stats)' } } catch { Write-Host ('  API_FAIL ' + $_.Exception.Message); Write-Host '  L2_VERDICT      = FAIL (daemon not answering)' }"

echo.
echo ==================================================================
echo   Launching the UI as the normal (non-elevated) user ...
echo ==================================================================
rem explorer.exe launches the host de-elevated, matching how HKLM\Run starts it.
explorer.exe "%ProgramFiles%\RAMBlockCache\RAMBlockCacheHost.exe"

echo.
echo [OK] done.
echo      backup  = %BAK%
echo      rollback: copy the .old-20261205 file back over the target, then restart the daemon.
echo.
pause
exit /b 0
