@echo off
setlocal EnableExtensions
title RAMBlockCache V11.0 One-Click Installer

echo ============================================================================
echo   RAMBlockCache V11.0 - One-Click Smart Installer (Win10 22H2 / Win11)
echo ============================================================================

net session >nul 2>&1
if %errorlevel% neq 0 (
    echo [INFO] Requesting Administrator elevation via UAC...
    powershell.exe -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b %errorlevel%
)

rem [FIX 2026-12-05] Reset PSModulePath before invoking powershell.exe (5.1).
rem If this .cmd is launched from a pwsh 7 session (e.g. user runs it from a
rem PS7 prompt), the inherited PSModulePath contains "...\PowerShell\7\Modules"
rem and 5.1 then loads the PS7 module binaries instead of its own: Get-FileHash,
rem Import-Certificate and friends vanish with CommandNotFoundException.
rem Pin it to the two 5.1 default locations.
if defined PSModulePath set "PSModulePath=C:\Program Files\WindowsPowerShell\Modules;C:\Windows\system32\WindowsPowerShell\v1.0\Modules"

set "PS_SCRIPT=%~dp0Install-RAMBlockCache.ps1"
if not exist "%PS_SCRIPT%" set "PS_SCRIPT=%~dp0setup\Install-RAMBlockCache.ps1"
if not exist "%PS_SCRIPT%" (
    echo [ERROR] Install-RAMBlockCache.ps1 not found next to %~dp0 or in setup\.
    pause
    exit /b 2
)

powershell.exe -NoProfile -ExecutionPolicy Bypass -Command "Get-ChildItem -LiteralPath '%~dp0..' -Recurse -File -ErrorAction SilentlyContinue | Unblock-File -ErrorAction SilentlyContinue"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%PS_SCRIPT%" %*
set "EXIT_CODE=%errorlevel%"

if %EXIT_CODE% neq 0 (
    echo.
    echo [ERROR] Installation failed with exit code %EXIT_CODE%.
    echo         Check logs in %%ProgramData%%\RAMBlockCache\logs\
    pause
    exit /b %EXIT_CODE%
)

echo.
echo [SUCCESS] RAMBlockCache V11.0 installation and health check completed!
echo %* | findstr /I "Silent" >nul || pause
exit /b 0
