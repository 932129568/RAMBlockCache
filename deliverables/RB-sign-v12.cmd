@echo off
rem ===========================================================================
rem  RB-sign-v12.cmd   [one double-click, one UAC]
rem
rem  Signs src\minifilter\x64\Release\RAMBlockCacheFlt.sys with the existing
rem  RAMBoostFS Root certificate (local machine store, has private key).
rem
rem  Why this needs elevation: the private key lives in LocalMachine\My, and a
rem  non-elevated process cannot read the machine-store private key. Both
rem  signtool ("No certificates were found") and Set-AuthenticodeSignature
rem  ("No provider specified for store or object") fail for exactly that reason.
rem
rem  ASCII only.
rem ===========================================================================
rem EnableDelayedExpansion is REQUIRED, not cosmetic:
rem   ST contains "C:\Program Files (x86)\..." and the "(x86)" breaks cmd's
rem   if-( ) block paren matching when expanded with %ST% inside a block.
rem   Using !ST! defers expansion to run time so the parens are just text.
setlocal EnableExtensions EnableDelayedExpansion
title RAMBlockCache - sign V12 minifilter

net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo [info] not elevated, requesting UAC ...
    powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b 0
)

rem NOTE: no PSModulePath juggling here. An earlier version had
rem   if defined PSModulePath set "PSModulePath=...;..."
rem which cmd.exe mis-parses (the semicolons split it into separate commands,
rem producing "\\Windows was unexpected at this time"). signtool does not read
rem PSModulePath, so the line was pointless anyway.

rem Relative to this script (deliverables\), so no non-ASCII path is written into
rem the file itself. %~dp0 is expanded at run time by the shell.
set "SYS=%~dp0..\src\minifilter\x64\Release\RAMBlockCacheFlt.sys"
set "ST=C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\signtool.exe"
set "THUMB=DF1A0ADA2F2CD6E5778EA937C079CB0A035BA431"
rem The catalog (.cat) is produced by Inf2Cat and MUST also be signed;
rem an unsigned catalog makes the INF install fail with "catalog is not signed".
set "CAT=%~dp0..\src\minifilter\ramblockcacheflt.cat"

if not exist "%SYS%" (
    echo [ERROR] sys not found: !SYS!
    pause
    exit /b 2
)
if not exist "%ST%" (
    echo [ERROR] signtool not found: !ST!
    pause
    exit /b 3
)

echo ==================================================================
echo   signing: %SYS%
echo   cert   : RAMBoostFS Root  thumb=%THUMB%
echo ==================================================================
echo.

"%ST%" sign /v /fd sha256 /sha1 %THUMB% /s My /sm "%SYS%"
set "RC=%ERRORLEVEL%"
echo.
echo === sign catalog ===
if exist "%CAT%" (
    "%ST%" sign /v /fd sha256 /sha1 %THUMB% /s My /sm "%CAT%"
    echo cat sign exit = %ERRORLEVEL%
) else (
    echo [WARN] catalog not found: !CAT!
    echo        run Inf2Cat first: see HANDOVER section 0.60
)
echo.
echo signtool exit = %RC%
echo.

echo === verify ===
"%ST%" verify /pa /v "%SYS%"
echo verify exit = %ERRORLEVEL%
echo.

echo === final file sha256 (certutil, no PowerShell needed) ===
certutil -hashfile "%SYS%" SHA256
echo.

echo.
echo Next: install with RAMBlockCacheFlt.inf (test altitude 370030) on a VM.
pause
exit /b %RC%
