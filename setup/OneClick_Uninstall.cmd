@echo off
setlocal EnableExtensions
title RAMBlockCache V11.0 Uninstaller

net session >nul 2>&1
if %errorlevel% neq 0 (
    echo [INFO] Requesting Administrator elevation for uninstall...
    powershell.exe -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -ArgumentList '%*' -Verb RunAs"
    exit /b %errorlevel%
)

powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Uninstall-RAMBlockCache.ps1" %*
set "EXIT_CODE=%errorlevel%"
pause
exit /b %EXIT_CODE%
