@echo off
rem RB-7f-cleanup.cmd -- one double-click, one UAC, restore test-state.
rem Undoes the 11-28 23:08 test side effects: detach D, FilterArmed back to 0.
rem Idempotent. No reboot / deploy / sign / commit. No source or config change
rem beyond those two values.
setlocal
set "PWEXE=powershell.exe"
if exist "%ProgramFiles%\PowerShell\7\pwsh.exe" set "PWEXE=%ProgramFiles%\PowerShell\7\pwsh.exe"
if not exist "RB-7f-cleanup.ps1" (
    echo [FAIL] missing RB-7f-cleanup.ps1 next to this .cmd
    pause
    exit /b 1
)
echo [INFO] Restoring test-state: detach D:, FilterArmed back to 0.
echo [INFO] Script will request elevation ONCE. Choose Yes on the UAC prompt.
echo.
"%PWEXE%" -NoProfile -ExecutionPolicy Bypass -File "RB-7f-cleanup.ps1"
set "RC=%ERRORLEVEL%"
echo.
echo ============================================================
if "%RC%"=="0" echo   RESULT: RESTORED - D detached, FilterArmed=0
if "%RC%"=="4" echo   RESULT: REFUSED - not elevated (UAC cancelled?)
if "%RC%"=="1" echo   RESULT: FAIL - verify did not pass, read output above
echo   exit code = %RC%
echo ============================================================
echo.
pause
exit /b %RC%
