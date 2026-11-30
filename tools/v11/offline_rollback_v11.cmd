@echo off
setlocal EnableExtensions
echo [RAMBlockCache V11.0] Emergency Safe-Mode Offline Rollback Helper
echo Checking RAMBlockCache service status...
sc query RAMBlockCache >nul 2>&1
if %errorlevel% neq 0 (
    echo [INFO] RAMBlockCache service not registered in current environment.
    exit /b 0
)
echo [ACTION] Setting RAMBlockCache driver service to manual start (demand)...
sc config RAMBlockCache start= demand
if %errorlevel% neq 0 (
    echo [WARN] Run from elevated Administrator prompt or WinRE if access was denied.
    exit /b 1
)
echo [OK] RAMBlockCache service start type set to DEMAND. Reboot safely to recover.
endlocal
exit /b 0
