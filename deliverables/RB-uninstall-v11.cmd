@echo off
rem ===========================================================================
rem  RB-uninstall-v11.cmd   [one double-click, one UAC, then reboot]
rem
rem  Removes V11 (volume filter RAMBlockCache) so V12 (minifilter) can install.
rem
rem  What it does:
rem    1) sc delete RAMBlockCache                  (service entry)
rem    2) drop RAMBlockCache from the Volume class UpperFilters
rem       -> keep volsnap, only strip our name
rem    3) print a verification snapshot
rem    4) ask you to reboot (V11 is BOOT_START, it will not unload otherwise)
rem
rem  It does NOT delete RAMBlockCache.sys from System32\drivers. With the
rem  service gone and UpperFilters cleaned, that file is never loaded again,
rem  and keeping it makes rollback trivial.
rem
rem  ASCII only.
rem ===========================================================================
setlocal EnableExtensions EnableDelayedExpansion
title RAMBlockCache - remove V11

net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo [info] not elevated, requesting UAC ...
    powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b 0
)

set "VOLCLASS=HKLM\SYSTEM\CurrentControlSet\Control\Class\{71A27CDD-812A-11D0-BEC7-08002BE2092F}"

echo ==================================================================
echo   Removing V11 (volume filter)
echo ==================================================================
echo.

echo === before: service ===
sc query RAMBlockCache 2>nul | findstr /i "SERVICE_NAME STATE" 
echo.
echo === before: UpperFilters ===
reg query "%VOLCLASS%" /v UpperFilters 2>nul
echo.

rem ---- 1: stop (best effort; BOOT_START usually refuses) ----
sc stop RAMBlockCache >nul 2>&1
if "%ERRORLEVEL%"=="0" (
    echo [ok] service stopped.
) else (
    echo [info] stop refused (expected for BOOT_START); delete + reboot will clear it.
)

rem ---- 2: delete service ----
sc delete RAMBlockCache >nul 2>&1
if "%ERRORLEVEL%"=="0" (
    echo [ok] service RAMBlockCache deleted.
) else (
    echo [WARN] sc delete returned %ERRORLEVEL%. If the service is already gone this is harmless.
)

rem ---- 3: strip our name from UpperFilters, keep volsnap ----
echo.
echo === rewriting UpperFilters to "volsnap" ===
reg add "%VOLCLASS%" /v UpperFilters /t REG_MULTI_SZ /d "volsnap" /f
if "%ERRORLEVEL%"=="0" (
    echo [ok] UpperFilters = volsnap
) else (
    echo [ERROR] failed to rewrite UpperFilters. Do it by hand in regedit:
    echo         %VOLCLASS%   ^-^> UpperFilters   ^-^> delete the RAMBlockCache line only
    pause
    exit /b 3
)

echo.
echo === after: service (expect "not found") ===
sc query RAMBlockCache 2>nul || echo   service absent, good.
echo.
echo === after: UpperFilters (expect only volsnap) ===
reg query "%VOLCLASS%" /v UpperFilters 2>nul

echo.
echo ==================================================================
echo   Done. REBOOT NOW, then run:
echo     deliverables\RB-install-v12.cmd
echo ==================================================================
echo.
echo   Rollback if you need V11 back later:
echo     it is still at C:\Windows\System32\drivers\RAMBlockCache.sys
echo     re-deploy with deliverables\RB-deploy-306.cmd
echo.
choice /c YN /m "Reboot now"
if "%ERRORLEVEL%"=="1" (
    shutdown /r /t 5 /c "RAMBlockCache: removing V11, rebooting to finish"
    echo Rebooting in 5 seconds...
) else (
    echo Not rebooting. Run shutdown /r /t 0 when ready.
)
pause
exit /b 0
