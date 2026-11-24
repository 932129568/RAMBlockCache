@echo off
rem RB-sign-deploy-b2.cmd  -- build19 batch-2 image (P0-1/P0-5/P0-6/P1-1/P1-2/P1-8/P2-6)
rem
rem One elevated run: sign the freshly built driver -> stage into dist\ ->
rem rewrite sidecar -> sync the three hash anchors -> verify chain -> deploy to
rem System32 + armed baseline -> post-verify (hash/signature/registry/DeployAck).
rem Deliberately does NOT reboot. Reboot is a separate explicit decision (R8).
rem
rem WHY a second launcher instead of editing RB-sign-deploy-150.cmd:
rem RB-sign-deploy-150.ps1 pins -ExpectSha to the 150 image (a49fad95...) and that
rem guard IS the point -- it has to stay strict. So the batch-2 hash is supplied
rem from here and the reviewed .ps1 is left byte-for-byte untouched.
rem
rem Usage: right-click -> "Run as administrator"
rem Result: %TEMP%\rb-sign-deploy-150.result   Log: %TEMP%\rb-sign-deploy-150.log

setlocal EnableDelayedExpansion
chcp 65001 >nul

set "PWSH=C:\Program Files\PowerShell\7\pwsh.exe"
set "LOG=%TEMP%\rb-sign-deploy-150.log"
set "RES=%TEMP%\rb-sign-deploy-150.result"
set "EXPECT=ffaddaf64c6773d19bfd04624648575173965c6398fd5b15c4386f92406d74c2"

rem ---- hash literal self-check: a SHA-256 is exactly 64 hex chars ----------
rem The first attempt at this launcher hand-typed the literal with one extra
rem character (65 instead of 64) and burned a whole UAC prompt on a preflight
rem Die inside RB-sign-deploy-150.ps1. Assert the length here instead, so the
rem same mistake fails cheap and before elevation.
set "LENCHK=%EXPECT:~63,1%"
if "%LENCHK%"=="" goto badlen
set "LENCHK=%EXPECT:~64,1%"
if not "%LENCHK%"=="" goto badlen
goto lenok
:badlen
echo.
echo *** BAD EXPECT HASH - not exactly 64 hex chars ***
echo value     : %EXPECT%
echo expected  : 64 chars
echo.
pause
exit /b 6
:lenok

net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo.
    echo *** NOT ELEVATED ***
    echo Right-click this file and choose "Run as administrator".
    echo.
    pause
    exit /b 5
)

echo ============================================================
echo  RAMBlockCache build19 batch-2: sign + anchor sync + deploy
echo  expect sha256 = %EXPECT%
echo ============================================================
echo.

if exist "%RES%" del /q "%RES%"

"%PWSH%" -NoProfile -ExecutionPolicy Bypass -File "%~dp0RB-sign-deploy-150.ps1" -ExpectSha "%EXPECT%"

set "RC=%ERRORLEVEL%"
echo.
echo Log    : %LOG%
echo Result : %RES%
if not "%RC%"=="0" (
    echo.
    echo *** FAILED ^(exit=%RC%^) ***
) else (
    echo.
    echo *** OK - deployed, NOT rebooted ***
)
echo.
pause
exit /b %RC%
