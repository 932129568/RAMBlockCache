@echo off
rem ===========================================================================
rem  RB-swap-host.cmd        [one double-click, one UAC]
rem
rem  Swaps the freshly built native host into the installed location, so the
rem  window fixes can be observed WITHOUT re-running the whole installer and
rem  without touching the kernel driver or any registry state.
rem
rem  Steps: stop host -> backup old exe -> copy new exe -> verify hash -> launch
rem
rem  Source : <repo>\src\host-native\build\RAMBlockCacheHost.exe
rem  Target : %ProgramFiles%\RAMBlockCache\RAMBlockCacheHost.exe
rem  Backup : %ProgramFiles%\RAMBlockCache\RAMBlockCacheHost.exe.old
rem
rem  ASCII only (batch encoding discipline). %~dp0 is used so the CJK repo path
rem  never appears as a literal.
rem ===========================================================================
setlocal EnableExtensions
title RAMBlockCache - swap native host exe

net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo [info] not elevated, requesting UAC ...
    powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b 0
)

rem Reset PSModulePath: if this .cmd is launched from a pwsh 7 session, the 5.1
rem child would inherit "...\PowerShell\7\Modules" and lose Get-FileHash etc.
if defined PSModulePath set "PSModulePath=C:\Program Files\WindowsPowerShell\Modules;C:\Windows\system32\WindowsPowerShell\v1.0\Modules"

set "REPO=%~dp0.."
set "SRC=%REPO%\src\host-native\build\RAMBlockCacheHost.exe"
set "DST=%ProgramFiles%\RAMBlockCache\RAMBlockCacheHost.exe"
set "BAK=%ProgramFiles%\RAMBlockCache\RAMBlockCacheHost.exe.old"

if not exist "%SRC%" (
    echo [ERROR] new exe not found:
    echo         %SRC%
    echo         build it first:  build\build.ps1 -Target host-native-v11
    pause
    exit /b 2
)
if not exist "%DST%" (
    echo [ERROR] installed host not found:
    echo         %DST%
    echo         run the offline installer first.
    pause
    exit /b 2
)

echo ==================================================================
echo   Swap native host exe
echo ------------------------------------------------------------------
echo   source : %SRC%
echo   target : %DST%
echo   backup : %BAK%
echo ==================================================================
echo.

echo [1/5] stopping running host ...
taskkill /IM RAMBlockCacheHost.exe /F >nul 2>&1
timeout /t 1 /nobreak >nul

echo [2/5] backing up current exe ...
if exist "%BAK%" del /F /Q "%BAK%" >nul 2>&1
copy /Y "%DST%" "%BAK%" >nul
if errorlevel 1 (
    echo [ERROR] backup failed - aborting before touching the target.
    pause
    exit /b 3
)

echo [3/5] copying new exe ...
copy /Y "%SRC%" "%DST%" >nul
if errorlevel 1 (
    echo [ERROR] copy failed. Close any open RAMBlockCache window and retry.
    echo         The old exe is still in place; backup kept at:
    echo         %BAK%
    pause
    exit /b 4
)

echo [4/5] hashes (source == target means the swap landed) ...
for /f "delims=" %%h in ('powershell -NoProfile -Command "(Get-FileHash -LiteralPath \"%SRC%\" -Algorithm SHA256).Hash"') do echo   source: %%h
for /f "delims=" %%h in ('powershell -NoProfile -Command "(Get-FileHash -LiteralPath \"%DST%\" -Algorithm SHA256).Hash"') do echo   target: %%h

echo [5/5] launching host ...
start "" "%DST%"

echo.
echo [OK] swapped and launched.
echo      Old exe kept as: %BAK%
echo      Expect: window move keeps WebView2 attached, minimize frees DComp,
echo              Alt+F4 / system menu now closes the window.
echo.
pause
exit /b 0
