@echo off
rem RB-b2-observe-elevated.cmd -- one double-click, self-elevates once (UAC),
rem then runs RB-b2-observe-postboot.ps1.
rem
rem WHY a launcher instead of running the .ps1 directly:
rem The 11-22 non-elevated run returned PASS=13 / FAIL=0 / NO-CHANNEL=9.
rem Two of those nine (B-6, R-1b) are NOT feature gaps -- they are "CLI needs
rem admin": ramboostctl status and rbfeatctl stats both return 0x5 without
rem elevation. Running the same read-only script elevated turns those two into
rem real readings: PASS 13 -> 15, NO-CHANNEL 9 -> 7.
rem No config change. No Flags bit. No rebuild. No sign. No deploy. No reboot.
rem
rem Safety:
rem   - The .ps1 is read-only. Its ONLY write is one report .txt in this folder.
rem   - This launcher only elevates and calls it. Nothing else is touched.
rem   - UAC is exactly one prompt, clicked by a human. Denied = terminal.
rem
rem Exit (mirrors the .ps1): 0 = all PASS / 2 = PARTIAL (NO-CHANNEL) / 1 = FAIL
setlocal
set "PWSH=C:\Program Files\PowerShell\7\pwsh.exe"
if not exist "%PWSH%" set "PWSH=powershell.exe"

net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo.
    echo *** NOT ELEVATED *** requesting UAC - one prompt
    powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b 0
)

echo ============================================================
echo  RAMBlockCache batch-2 postboot observe - ELEVATED / READ-ONLY
echo ============================================================
echo.

"%PWSH%" -NoProfile -ExecutionPolicy Bypass -File "%~dp0RB-b2-observe-postboot.ps1"
set "RC=%ERRORLEVEL%"

echo.
echo ============================================================
if "%RC%"=="0" echo   RESULT: PASS - all judgments have readings
if "%RC%"=="2" echo   RESULT: PARTIAL - NO-CHANNEL items remain - NOT a pass
if "%RC%"=="1" echo   RESULT: FAIL - see the [FAIL] lines in the report
echo   observe exit code = %RC%
echo   report = %~dp0RB-b2-postboot-^<timestamp^>.txt
echo ============================================================
echo.
pause
exit /b %RC%
