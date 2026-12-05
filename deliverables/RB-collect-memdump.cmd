@echo off
rem ===========================================================================
rem  RB-collect-memdump.cmd    [one double-click, one UAC]
rem
rem  Copies C:\Windows\MEMORY.DMP (kernel dump, contains EVERY CPU's stack)
rem  to the Desktop so it can be analysed without admin rights.
rem
rem  WHY: the minidump (C:\Windows\Minidump\*.dmp) only carries the crashing
rem  CPU's stack. For 0x133 P1=1 ("system-wide DISPATCH accumulation") the
rem  crashing CPU is only the DISCOVERER -- the culprit is on another core.
rem  Only the kernel dump has !allstacks.
rem
rem  Read-only on the original. Nothing is deleted or modified.
rem  ASCII only.
rem ===========================================================================
setlocal EnableExtensions
title RAMBlockCache - collect kernel dump (read-only)

net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo [info] not elevated, requesting UAC ...
    powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b 0
)

if defined PSModulePath set "PSModulePath=C:\Program Files\WindowsPowerShell\Modules;C:\Windows\system32\WindowsPowerShell\v1.0\Modules"

set "SRC=%SystemRoot%\MEMORY.DMP"
set "DST=%USERPROFILE%\Desktop\MEMORY-0133.dmp"

echo ==================================================================
echo   source: %SRC%
echo   target: %DST%
echo ==================================================================
if not exist "%SRC%" (
    echo [ERROR] no kernel dump. Check CrashDumpEnabled under
    echo         HKLM\SYSTEM\CurrentControlSet\Control\CrashControl
    pause
    exit /b 2
)
for %%A in ("%SRC%") do echo   size = %%~zA bytes  time = %%~tA
echo.
echo copying (2.6 GB, may take 1-2 minutes) ...
copy /Y "%SRC%" "%DST%" >nul
if errorlevel 1 (
    echo [ERROR] copy failed.
    pause
    exit /b 3
)
for %%A in ("%DST%") do echo   copied = %%~zA bytes
powershell -NoProfile -Command "$p=Join-Path $env:USERPROFILE 'Desktop\MEMORY-0133.dmp'; Write-Host ('  sha256 = ' + (Get-FileHash $p -Algorithm SHA256).Hash)"
echo.
echo [OK] kernel dump copied. Tell the assistant: MEMORY-0133.dmp is ready.
echo.
pause
exit /b 0
