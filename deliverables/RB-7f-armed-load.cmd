@echo off
rem ===========================================================================
rem  RB-7f-armed-load.cmd  [one double-click -> one UAC]
rem
rem  0x7F long-load observation with CONTROLLED disk IO and a boot-guard safety.
rem
rem  WHY THIS EXISTS (2026-11-28):
rem    Two facts forced a dedicated entry instead of reusing RB-write-load.cmd:
rem      1) FilterArmed=0 and DeploySeq==DeployAck = "healthy acknowledged" state.
rem         On a 0x7F bugcheck, boot_guard would NOT strip UpperFilters and the
rem         driver self-disable would NOT fire -> the driver reloads unchanged.
rem         => we must arm FIRST, inside the single elevated session.
rem      2) User asked to cap disk IO. Default load is 900 MB x2 (~3.6 GB).
rem         This entry pins 128 MB x2 (peak 256 MB on disk, ~512 MB written).
rem
rem  WHAT THE ELEVATED CHILD DOES (in RB-write-load.ps1):
rem    0) set FilterArmed=1 (ONLY value changed; Seq/Ack/FailCount untouched)
rem    0b) attach D: at runtime (read=1 write=1 wm=2=follow global=write-through)
rem        - WITHOUT this, AutoAttach=0 + empty ResumeLetters leaves D bypassed
rem          (!IsAttached), writes never cross the driver, and P4 is meaningless.
rem        - read back `vols` afterwards; fail closed if D is still bypassed.
rem    1) baseline verify + dump snapshot
rem    2) R1/R2: 128 MB real write -> VDL assert -> copy+flush -> VDL assert
rem              -> whole-volume flush (NTFS metadata) -> delete -> free-space assert
rem    3) verdict with crash detection; durable log; exit code propagated
rem
rem  RED LINES (enforced by the .ps1, not by this wrapper):
rem    * never touches D:\<da-mo-xing>  (user model files)
rem    * never writes to a volume root; only D:\rb-write-test\
rem    * no deploy, no reboot, no git commit
rem    * Flags / WriteBack / Verifier / UpperFilters are NOT changed
rem
rem  WHY THIS WRAPPER DOES NOT PRE-ELEVATE:
rem    Repo path has non-ASCII chars. Embedding %~f0 in a -Command STRING gets
rem    re-parsed under the console codepage -> mojibake -> elevated child cannot
rem    find the script (known trap). Pre-elevating also bypasses the pwsh 7 pin
rem    that RB-write-load.ps1 needs for Flush()/fsutil/[math]::Round. So we run
rem    unelevated here and let the .ps1 self-elevate ONCE, natively.
rem
rem  EXIT CODES: 0=PASS 5=INCONCLUSIVE 3=FAIL 4=RUNABORTED 1=UAC refused/unknown
rem ===========================================================================
setlocal EnableDelayedExpansion
pushd "%~dp0"
set "RC=1"
set "PWEXE=powershell.exe"
if exist "%ProgramFiles%\PowerShell\7\pwsh.exe" set "PWEXE=%ProgramFiles%\PowerShell\7\pwsh.exe"

if not exist "RB-write-load.ps1" (
    echo [FAIL] missing RB-write-load.ps1 next to this .cmd
    goto :report
)

echo [INFO] interpreter : %PWEXE%
echo [INFO] protection  : FilterArmed=1 set inside the elevated session
echo [INFO] volume      : attach D: at runtime so writes cross the driver
echo [INFO] IO budget   : 128 MB x2 rounds, peak 256 MB, ~512 MB written
echo [INFO] Script will request elevation ONCE. Choose Yes on the UAC prompt.
echo [INFO] Elevated window shows live progress; this window waits for verdict.
echo.

"%PWEXE%" -NoProfile -ExecutionPolicy Bypass -File "RB-write-load.ps1" -ArmFirst -AttachFirst -Rounds 2 -SizeMB 128 -TargetDir "D:\rb-write-test"
set "RC=!ERRORLEVEL!"

:report
echo.
echo ===========================================================================
echo EXIT CODE : !RC!
if "!RC!"=="0" echo VERDICT   : PASS - 2 rounds, no crash, writes crossed the filter
if "!RC!"=="5" echo VERDICT   : INCONCLUSIVE - load ran, a counter was unprovable
if "!RC!"=="3" echo VERDICT   : FAIL - crash, hard check failed, or no write crossed
if "!RC!"=="4" echo VERDICT   : RUNABORTED - script died for a known reason, see log
if "!RC!"=="1" echo VERDICT   : UNKNOWN - UAC refused/cancelled or pre-log throw
echo.
echo NOTE: this test does NOT prove "0x7F fixed" - only "not reproduced" under
echo       one low-IO load shape. Crashes are detected by minidump snapshot diff.
echo.
set "NEWEST="
for /f "delims=" %%F in ('dir /b /o-d "%TEMP%\RB-write-load_*.log" 2^>nul') do (
    if not defined NEWEST set "NEWEST=%TEMP%\%%F"
)
if defined NEWEST (
    echo LOG FILE : !NEWEST!
    echo ---- machine-readable verdict ----
    "%PWEXE%" -NoProfile -Command "Select-String -LiteralPath $env:NEWEST -Pattern '^(TERMINAL|RUNABORTED|ARM-FIRST) ' | ForEach-Object { $_.Line }"
) else (
    echo [WARN] no durable log - elevated child never started ^(UAC cancelled?^).
)
echo ===========================================================================
echo.
echo Send the log back for the report. If it bugchecked, do NOT repeatedly
echo reboot; capture the dump, then WinRE -^> src\scripts\offline_rollback.cmd.
popd
echo.
if defined RB_NO_PAUSE goto :no_pause
pause
:no_pause
exit /b %RC%
