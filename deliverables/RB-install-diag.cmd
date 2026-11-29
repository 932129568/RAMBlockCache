@echo off
rem RB-install-diag.cmd -- one double-click, one UAC, read-only install diagnosis.
rem Runs RB-install-diag.ps1 (PowerShell native reads; avoids sc.exe/reg.exe).
rem [FIX 2026-11-30] pushd to the script's own directory: without it, invoking
rem this from any other CWD could not find the sibling .ps1 (verified: a probe
rem launched from %TEMP% failed with "must sit next to this .cmd").
setlocal
pushd "%~dp0"
set "SELF=%~f0"
net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo Requesting administrator privileges - one UAC prompt ...
    powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%SELF%' -Verb RunAs"
    popd
    exit /b 0
)
set "PS=C:\Program Files\PowerShell\7\pwsh.exe"
if not exist "%PS%" set "PS=powershell.exe"
if not exist "RB-install-diag.ps1" (
    echo [FAIL] RB-install-diag.ps1 must sit next to this .cmd
    popd
    pause
    exit /b 1
)
"%PS%" -NoProfile -ExecutionPolicy Bypass -File "RB-install-diag.ps1"
echo.
echo ------------------------------------------------------------
echo Output also saved to %%TEMP%%\rb-install-diag.txt
echo Send that file back.
echo ------------------------------------------------------------
popd
pause
exit /b 0
