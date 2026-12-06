@echo off
rem ===========================================================================
rem  RB-load-v12.cmd   [one double-click, one UAC]
rem
rem  Loads RAMBlockCacheFlt and CAPTURES the real error.
rem
rem  Context: pnputil already installed the package and the service exists
rem  (Type=2 FSFilter, Start=3 demand, Altitude=370030, no altitude conflict),
rem  but fltmc load never left a FilterManager event, so it failed before
rem  registration. 360AntiSteal / 360Box64 / 360FsFlt are active minifilters
rem  on this machine, and 360 is known to block unsigned-ish test drivers.
rem
rem  This script is read-mostly: it starts the service, asks FilterManager to
rem  load it, then dumps whatever error the kernel returned.
rem
rem  ASCII only, and NO bare parentheses inside if/else blocks (that bug bit us
rem  three times today: cmd closes the block early and reports the next token
rem  as unexpected).
rem ===========================================================================
setlocal EnableExtensions EnableDelayedExpansion
title RAMBlockCache - load V12 and capture error

net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo [info] not elevated, requesting UAC ...
    powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b 0
)

set "SVC=RAMBlockCacheFlt"
set "SYS=%SystemRoot%\System32\drivers\RAMBlockCacheFlt.sys"

echo ==================================================================
echo   Load %SVC% and capture the error
echo ==================================================================
echo   driver file: !SYS!
if exist "%SYS%" (
    echo   file present, size:
    dir "%SYS%" | findstr /i "RAMBlockCacheFlt"
) else (
    echo   [ERROR] driver file missing -- pnputil did not copy it
    pause
    exit /b 2
)

echo.
echo === step 1: sc start ===
sc start %SVC%
echo sc start exit = %ERRORLEVEL%

echo.
echo === step 2: fltmc load ===
fltmc load %SVC%
echo fltmc load exit = %ERRORLEVEL%

echo.
echo === step 3: current state ===
sc query %SVC%
echo.
fltmc filters
echo.

echo.
echo === step 4: FilterManager events for our filter ===
powershell -NoProfile -Command "Get-WinEvent -FilterHashtable @{LogName='System'; StartTime=(Get-Date).AddMinutes(-30); ProviderName='Microsoft-Windows-FilterManager'} -EA SilentlyContinue | Where-Object { $_.Message -match 'RAMBlockCache' } | Select-Object -First 6 | ForEach-Object { Write-Host ('  ' + $_.TimeCreated.ToString('HH:mm:ss') + ' [' + $_.Id + '] ' + ($_.Message -replace [char]10,' ')) }"

echo.
echo === step 5: 360 minifilters currently active ===
fltmc filters | findstr /i "360" || echo   no 360 filter listed

echo.
echo Interpretation:
echo   exit 0xC0000022  ACCESS_DENIED      -- antivirus or tamper protection blocked it
echo   exit 0xC000036B  ALREADY_EXISTS     -- loaded twice; run fltmc unload first
echo   exit 0xC0000034  OBJECT_NAME_NOT_FOUND -- service/altitude entry malformed
echo   exit 0xC0000001  UNSUCCESSFUL        -- generic; check the events above
echo   exit 0x0000041D  service disabled    -- Start value wrong
echo.
pause
exit /b 0
