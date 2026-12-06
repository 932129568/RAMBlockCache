@echo off
rem ===========================================================================
rem  RB-diag-v12.cmd   [one double-click, one UAC]
rem
rem  Runs the B0 diagnostic build end-to-end:
rem     sign sys + cat  ->  pnputil add-driver  ->  fltmc load  ->  capture
rem
rem  B0 = DriverEntry keeps ONLY FltRegisterFilter + FltStartFiltering.
rem  L2Init / PortInit / flush-thread are compiled out via #if 0.
rem  If B0 loads, the hang lives in one of those three.
rem
rem  NO bare parentheses inside if/else blocks (that bug bit us three times).
rem  ASCII only.
rem ===========================================================================
setlocal EnableExtensions EnableDelayedExpansion
title RAMBlockCache - V12 B0 diagnostic

net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo [info] not elevated, requesting UAC ...
    powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b 0
)

set "DIR=%~dp0..\src\minifilter"
set "SYS=!DIR!\RAMBlockCacheFlt.sys"
set "CAT=!DIR!\ramblockcacheflt.cat"
set "INF=!DIR!\RAMBlockCacheFlt.inf"
set "ST=C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\signtool.exe"
set "THUMB=DF1A0ADA2F2CD6E5778EA937C079CB0A035BA431"
set "SVC=RAMBlockCacheFlt"

echo ==================================================================
echo   V12 B2a diagnostic  --  L2Init only, no port, no thread
echo ==================================================================
echo.

echo === step 1: sign sys ===
"!ST!" sign /fd sha256 /sha1 %THUMB% /s My /sm "!SYS!" >nul 2>&1
echo   sys sign exit = %ERRORLEVEL%
"!ST!" sign /fd sha256 /sha1 %THUMB% /s My /sm "!CAT!" >nul 2>&1
echo   cat sign exit = %ERRORLEVEL%

echo.
echo === step 2: update driver package ===
pnputil /add-driver "!INF!" /install
echo   pnputil exit = %ERRORLEVEL%

echo.
echo === step 3: confirm the deployed file is the B0 build ===
powershell -NoProfile -Command "$f='C:\Windows\System32\drivers\RAMBlockCacheFlt.sys'; if(Test-Path $f){ $h=(Get-FileHash $f -Algorithm SHA256).Hash; $s=(Get-AuthenticodeSignature $f).Status; Write-Host ('   deployed sha=' + $h.Substring(0,16) + '  sig=' + $s + '  size=' + (Get-Item $f).Length) } else { Write-Host '   [MISSING]' }"

echo.
echo === step 4: fltmc load ===
fltmc load %SVC%
echo   fltmc load exit = %ERRORLEVEL%

echo.
echo === step 5: state ===
sc query %SVC%
echo.
fltmc filters
echo.

echo.
echo === step 6: FilterManager events mentioning our filter ===
powershell -NoProfile -Command "Get-WinEvent -FilterHashtable @{LogName='System'; StartTime=(Get-Date).AddMinutes(-10); ProviderName='Microsoft-Windows-FilterManager'} -EA SilentlyContinue | Where-Object { $_.Message -match 'RAMBlockCache' } | Select-Object -First 4 | ForEach-Object { Write-Host ('   ' + $_.TimeCreated.ToString('HH:mm:ss') + ' id=' + $_.Id + ' ' + ($_.Message -replace [char]10,' ')) }"

echo.
echo ==================================================================
echo  If step 4 hung the machine, B0 is NOT the culprit -- the hang is
echo  inside FltRegisterFilter / FltStartFiltering / InstanceSetup.
echo  If step 4 succeeded, the culprit is L2Init / PortInit / flush thread.
echo ==================================================================
pause
exit /b 0
