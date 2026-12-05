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
