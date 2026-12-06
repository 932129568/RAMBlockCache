@echo off
rem ===========================================================================
rem  RB-install-v12.cmd   [one double-click, one UAC]
rem
rem  Installs the V12 minifilter (RAMBlockCacheFlt).
rem
rem  HARD RULE: V11 (RAMBlockCache, a volume filter) and V12 (a minifilter)
rem  must NOT coexist. Two cache layers over the same filesystem double the
rem  memory footprint and their invalidation protocols are not interoperable.
rem  This script refuses to install while the V11 service exists.
rem
rem  Why fltmc load and not a reboot: a minifilter can be loaded at run time.
rem  V11 is BOOT_START, so removing it does need a reboot.
rem
rem  ASCII only.
rem ===========================================================================
setlocal EnableExtensions EnableDelayedExpansion
title RAMBlockCache - install V12 minifilter

net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo [info] not elevated, requesting UAC ...
    powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b 0
)

set "INF=%~dp0..\src\minifilter\RAMBlockCacheFlt.inf"
set "SYS=%~dp0..\src\minifilter\RAMBlockCacheFlt.sys"
set "CAT=%~dp0..\src\minifilter\ramblockcacheflt.cat"
rem signtool is NOT on PATH on this machine; RB-sign-v12.cmd already worked
rem around that with an absolute path -- this script must do the same, otherwise
rem the gate below fails with exit 9009 ("not recognized as a command").
set "ST=C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\signtool.exe"

echo ==================================================================
echo   V12 minifilter install
echo ==================================================================
echo   INF = !INF!
echo   SYS = !SYS!
echo.

if not exist "%INF%" ( echo [ERROR] inf missing: !INF! & pause & exit /b 2 )
if not exist "%SYS%" ( echo [ERROR] sys missing: !SYS! & pause & exit /b 2 )
if not exist "%CAT%" ( echo [ERROR] cat missing: !CAT! & pause & exit /b 2 )

rem ---- gate 1: V11 must be gone ----
sc query RAMBlockCache >nul 2>&1
if "%ERRORLEVEL%"=="0" (
    echo [BLOCK] V11 service RAMBlockCache still exists.
    echo.
    echo   V11 and V12 must not coexist. To remove V11:
    echo     1^) sc delete RAMBlockCache
    echo     2^) remove RAMBlockCache from
    echo        HKLM\SYSTEM\CurrentControlSet\Control\Class\{71A27CDD-812A-11D0-BEC7-08002BE2092F}\UpperFilters
    echo     3^) reboot
    echo   Then run this script again.
    pause
    exit /b 3
)
echo [ok] V11 service absent.

rem ---- gate 2: signature sanity ----
"!ST!" verify /pa /q "%SYS%" >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo [BLOCK] sys signature failed verify /pa. Run RB-sign-v12.cmd first.
    pause
    exit /b 4
)
"!ST!" verify /pa /q "%CAT%" >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo [BLOCK] cat signature failed verify /pa. Run RB-sign-v12.cmd first.
    pause
    exit /b 5
)
echo [ok] both signatures verify.

rem ---- gate 3: testsigning ----
bcdedit /enum {current} | findstr /i "testsigning" | findstr /i "Yes" >nul
if not "%ERRORLEVEL%"=="0" (
    echo [BLOCK] testsigning is not on. Run: bcdedit /set testsigning on ^&^& reboot
    pause
    exit /b 6
)
echo [ok] testsigning on.

echo.
echo === pnputil /add-driver /install ===
pnputil /add-driver "!INF!" /install
set "RC=%ERRORLEVEL%"
echo pnputil exit = %RC%
if not "%RC%"=="0" (
    echo [ERROR] pnputil failed. Common causes:
    echo   - catalog not trusted: certutil -addstore -f TrustedPublisher certs\RAMBoostFS-Root.cer
    echo   - inf structure: the WDK InfVerif tool is not installed in this WDK build
    pause
    exit /b 7
)

echo.
echo === fltmc load ===
fltmc load RAMBlockCacheFlt
echo fltmc exit = %ERRORLEVEL%

echo.
echo === status ===
sc query RAMBlockCacheFlt
echo.
fltmc filters
echo.
echo If the filter is listed above with an altitude near 370030, V12 is live.
echo To remove later: fltmc unload RAMBlockCacheFlt ^&^& pnputil /delete-driver oem*.inf
pause
exit /b 0
