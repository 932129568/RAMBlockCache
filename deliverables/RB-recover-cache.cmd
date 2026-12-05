@echo off
rem ===========================================================================
rem  RB-recover-cache.cmd        [one double-click, one UAC]
rem
rem  Purpose: undo the boot_guard "half-install" disarm that happened on the
rem  2026-12-05 13:51 reboot, where UpperFilters lost RAMBlockCache and the
rem  driver fell out of the IO path (volumes:0 / ReadReq:0 / EffectiveCacheMB:0).
rem
rem  Root cause: setup\Install-RAMBlockCache.ps1 wrote only three isolated
rem  baseline values (HasConfiguredVolumes / BootFailCount / BootGuardVersion)
rem  and left FilterArmed / DeploySeq / DeployAck absent (=0). Two judges then
rem  both failed:
rem    - boot_guard.ps1 "not armed" branch needs  seq > 0 && seq == ack
rem      to treat a deployment as healthy; seq=0 => classified as a real B-2
rem      half-install => strips UpperFilters + FilterArmed=0.
rem    - rbdriver.c RbBootFailLoad needs  depSeq != 0 && depSeq != depAck
rem      to grant grace; depSeq=0 => no grace, no healthy/ticket => BootFailCount += 1.
rem
rem  This script runs the already-verified src\scripts\deploy.ps1, which
rem  restores: UpperFilters += RAMBlockCache, FilterArmed=1, DeploySeq+1,
rem  DeployAck=0 (one-shot grace), BootFailCount=0, LastBootHealthy=0.
rem  It verifies the signed driver hash against the anchor first (fail-closed).
rem
rem  A REBOOT is required: VolumeClass UpperFilters only takes effect at boot.
rem
rem  ASCII only. %~dp0 avoids CJK literals.
rem ===========================================================================
setlocal EnableExtensions
title RAMBlockCache - recover cache (restore UpperFilters + armed baseline)

net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo [info] not elevated, requesting UAC ...
    powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b 0
)

rem Pin PSModulePath for any 5.1 child: a pwsh 7 parent would otherwise leak
rem "...\PowerShell\7\Modules" and 5.1 loses Get-FileHash / Import-Certificate.
if defined PSModulePath set "PSModulePath=C:\Program Files\WindowsPowerShell\Modules;C:\Windows\system32\WindowsPowerShell\v1.0\Modules"

set "REPO=%~dp0.."
set "DEPLOY=%REPO%\src\scripts\deploy.ps1"
set "PS=C:\Program Files\PowerShell\7\pwsh.exe"
if not exist "%PS%" set "PS=powershell.exe"

if not exist "%DEPLOY%" (
    echo [ERROR] deploy.ps1 not found: %DEPLOY%
    pause
    exit /b 2
)

echo ==================================================================
echo   BEFORE
echo ==================================================================
powershell -NoProfile -Command "$c='HKLM:\SYSTEM\CurrentControlSet\Control\Class\{71a27cdd-812a-11d0-bec7-08002be2092f}'; 'UpperFilters = ' + ((Get-ItemProperty $c -Name UpperFilters -ErrorAction SilentlyContinue).UpperFilters -join ',')"
powershell -NoProfile -Command "$p='HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Parameters'; foreach($n in 'FilterArmed','DeploySeq','DeployAck','BootFailCount','LastBootHealthy','BootReachedUser'){ '  {0} = {1}' -f $n,(Get-ItemProperty $p -Name $n -ErrorAction SilentlyContinue).$n }"

echo.
echo ==================================================================
echo   RUNNING deploy.ps1  (hash+sig gate -^> System32 -^> UpperFilters -^> armed)
echo ==================================================================
"%PS%" -NoProfile -ExecutionPolicy Bypass -File "%DEPLOY%"
set "RC=%ERRORLEVEL%"

echo.
echo ==================================================================
echo   AFTER   (deploy exit=%RC%)
echo ==================================================================
powershell -NoProfile -Command "$c='HKLM:\SYSTEM\CurrentControlSet\Control\Class\{71a27cdd-812a-11d0-bec7-08002be2092f}'; 'UpperFilters = ' + ((Get-ItemProperty $c -Name UpperFilters -ErrorAction SilentlyContinue).UpperFilters -join ',')"
powershell -NoProfile -Command "$p='HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Parameters'; foreach($n in 'FilterArmed','DeploySeq','DeployAck','BootFailCount','LastBootHealthy','BootReachedUser'){ '  {0} = {1}' -f $n,(Get-ItemProperty $p -Name $n -ErrorAction SilentlyContinue).$n }"

echo.
if not "%RC%"=="0" (
    echo [FAIL] deploy.ps1 exited %RC% - nothing else was attempted.
    echo        Read the gate output above; dist\ is untouched on failure.
    pause
    exit /b %RC%
)

echo [OK] baseline restored.
echo.
echo    *** REBOOT REQUIRED ***
echo    VolumeClass UpperFilters only takes effect at boot.
echo    After reboot expect: /api/volumes lists volumes, ReadReq grows,
echo    EffectiveCacheMB ^> 0. Then configure the volume to accelerate.
echo.
pause
exit /b 0
