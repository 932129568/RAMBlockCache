@echo off
rem ===========================================================================
rem  RB-deploy-306.cmd        [one double-click, one UAC]
rem
rem  Signs the freshly built 306 driver, syncs the three deploy anchors,
rem  installs to System32 + sets UpperFilters + writes the armed baseline,
rem  then tells you to reboot. Nothing else.
rem
rem  WHY SEPARATE FROM CachePagingIo:
rem    This script deliberately does NOT enable CachePagingIo=2.
rem    SET_CONFIG persists the value into the registry (rbctl.c:365 "apply config
rem    (including persistence)" + RbSaveConfig), so once set to 2 it survives a
rem    reboot.
rem    If =2 still faults (the 0xA path is only half-proven fixed), every
rem    subsequent boot would fault again -- and a BOOT_START driver is loaded
rem    even in Safe Mode, so there may be no way back in without PE.
rem    That risk is not taken unattended. Default stays 0.
rem
rem  Steps: sign -> verify -> dist + sidecar -> sync anchors -> deploy.ps1
rem  ASCII only. %~dp0 avoids CJK literals.
rem ===========================================================================
setlocal EnableExtensions
title RAMBlockCache - sign + deploy 306 driver

net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo [info] not elevated, requesting UAC ...
    powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b 0
)

rem Pin PSModulePath so a 5.1 child launched from a pwsh 7 parent keeps its cmdlets.
if defined PSModulePath set "PSModulePath=C:\Program Files\WindowsPowerShell\Modules;C:\Windows\system32\WindowsPowerShell\v1.0\Modules"

set "REPO=%~dp0.."
set "PS=C:\Program Files\PowerShell\7\pwsh.exe"
if not exist "%PS%" set "PS=powershell.exe"

if not exist "%REPO%\src\scripts\sign_driver.ps1" (
    echo [ERROR] sign_driver.ps1 not found under %REPO%\src\scripts
    pause
    exit /b 2
)

echo ==================================================================
echo   BEFORE
echo ==================================================================
for /f "delims=" %%h in ('powershell -NoProfile -Command "(Get-FileHash -LiteralPath '%REPO%\src\driver\x64\Release\RAMBlockCache.sys' -Algorithm SHA256).Hash"') do echo   built  sys sha = %%h
for /f "delims=" %%h in ('powershell -NoProfile -Command "(Get-FileHash -LiteralPath '%REPO%\dist\RAMBlockCache.sys' -Algorithm SHA256).Hash"') do echo   dist   sys sha = %%h
echo.

echo [1/3] signing (sign_driver.ps1: signtool -^> verify -^> dist + sidecar -^> sync anchors) ...
"%PS%" -NoProfile -ExecutionPolicy Bypass -File "%REPO%\src\scripts\sign_driver.ps1"
if errorlevel 1 (
    echo.
    echo [FAIL] signing or anchor sync failed. dist was restored by the script.
    pause
    exit /b 3
)

echo.
echo [2/3] deploying (deploy.ps1: hash+sig gate -^> System32 -^> UpperFilters -^> armed baseline) ...
"%PS%" -NoProfile -ExecutionPolicy Bypass -File "%REPO%\src\scripts\deploy.ps1"
if errorlevel 1 (
    echo.
    echo [FAIL] deploy.ps1 aborted. dist untouched by this stage.
    pause
    exit /b 4
)

echo.
echo [3/3] read-back ...
for /f "delims=" %%h in ('powershell -NoProfile -Command "(Get-FileHash -LiteralPath '%SystemRoot%\System32\drivers\RAMBlockCache.sys' -Algorithm SHA256).Hash"') do echo   System32 sys sha = %%h
powershell -NoProfile -Command "$p='HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Parameters'; foreach($n in 'FilterArmed','DeploySeq','DeployAck','BootFailCount','CachePagingIo','CacheSizeMB','ReadCacheEnabled'){ '  {0,-18} = {1}' -f $n,(Get-ItemProperty $p -Name $n -ErrorAction SilentlyContinue).$n }"
powershell -NoProfile -Command "$uf=(Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\{71a27cdd-812a-11d0-bec7-08002be2092f}' -Name UpperFilters -ErrorAction SilentlyContinue).UpperFilters; '  UpperFilters       = ' + ($uf -join ',')"

echo.
echo ==================================================================
echo   DONE.  *** REBOOT REQUIRED ***
echo ==================================================================
echo    After reboot expect: RAMBlockCache Running/Boot,
echo    UpperFilters contains RAMBlockCache, BootFailCount=0, BootReachedUser=1.
echo    CachePagingIo stays 0 by design -- read cache remains inert until the
echo    0xA path is proven fixed and the switch is raised deliberately.
echo.
pause
exit /b 0
