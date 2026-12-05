@echo off
rem ===========================================================================
rem  RB-restore-paging.cmd        [one double-click, one UAC]  -- EMERGENCY
rem
rem  Sets Parameters\CachePagingIo back to 0 and stops the cache, for use if a
rem  CachePagingIo=1/2 experiment makes the machine fault on every boot.
rem
rem  WHY THIS EXISTS:
rem    SET_CONFIG persists CachePagingIo into the registry (rbctl.c:365
rem    "apply config (including persistence)" + RbSaveConfig). A BOOT_START
rem    driver reads it on every boot, so a bad value repeats forever -- and
rem    Safe Mode still loads boot-start drivers. This script is the way back
rem    in, provided you can reach a command prompt at all.
rem
rem  IF YOU CANNOT BOOT AT ALL:
rem    WinRE -> Command Prompt -> reg load / reg add (offline hive), or PE.
rem    That is why the 1/2 experiment must not be run without this prepared.
rem
rem  Actions (all reversible, no data touched):
rem    1) CachePagingIo = 0
rem    2) Enabled = 0           (cache engine off entirely; belt and braces)
rem    3) mark end of message  -> reboot
rem
rem  ASCII only. %~dp0 avoids CJK literals.
rem ===========================================================================
setlocal EnableExtensions
title RAMBlockCache - EMERGENCY restore CachePagingIo=0

net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo [info] not elevated, requesting UAC ...
    powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b 0
)

if defined PSModulePath set "PSModulePath=C:\Program Files\WindowsPowerShell\Modules;C:\Windows\system32\WindowsPowerShell\v1.0\Modules"

set "PARAM=HKLM\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Parameters"

echo ==================================================================
echo   BEFORE
echo ==================================================================
powershell -NoProfile -Command "$p='HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Parameters'; foreach($n in 'CachePagingIo','Enabled','ReadCacheEnabled','WriteCacheEnabled','CacheSizeMB'){ '  {0,-18} = {1}' -f $n,(Get-ItemProperty $p -Name $n -ErrorAction SilentlyContinue).$n }"

echo.
echo [1/2] writing CachePagingIo=0 and Enabled=0 ...
powershell -NoProfile -Command "$p='HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Parameters'; New-ItemProperty -Path $p -Name 'CachePagingIo' -PropertyType DWord -Value 0 -Force | Out-Null; New-ItemProperty -Path $p -Name 'Enabled' -PropertyType DWord -Value 0 -Force | Out-Null; '  written.'"
if errorlevel 1 (
    echo [FAIL] registry write failed.
    pause
    exit /b 3
)

echo [2/2] read-back ...
powershell -NoProfile -Command "$p='HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Parameters'; foreach($n in 'CachePagingIo','Enabled'){ '  {0,-18} = {1}' -f $n,(Get-ItemProperty $p -Name $n -ErrorAction SilentlyContinue).$n }"

echo.
echo Also trying to stop the running cache (best effort, may fail if in use) ...
powershell -NoProfile -Command "try { sc.exe stop RAMBlockCache | Out-Null; '  stop requested.' } catch { '  stop skipped.' }" 2>nul

echo.
echo ==================================================================
echo   DONE.  *** REBOOT NOW ***
echo ==================================================================
echo    After reboot: CachePagingIo=0 / Enabled=0.
echo    Then re-enable deliberately: set Enabled=1 and keep CachePagingIo=0.
echo.
pause
exit /b 0
