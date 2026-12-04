@echo off
rem ===========================================================================
rem  RB-diag-guard.cmd  --  READ-ONLY diagnostic (10 seconds).
rem
rem  Does NOT deploy, sign, copy, or write anything. It only reads:
rem    1) the on-disk task XML under C:\Windows\System32\Tasks
rem    2) what the Task Scheduler service reports
rem    3) what deploy.ps1's own assertion would have seen
rem
rem  Why this exists: deploy.ps1 bumped DeploySeq 64->65 (so it reached the
rem  baseline write) yet Get-ScheduledTask shows no RAMBoost* task. That means
rem  AssertTaskOnDisk did NOT throw => the XML file probably exists on disk but
rem  the scheduler is not surfacing it. Those are two different failure modes
rem  and need different fixes, so we read both sides here.
rem ===========================================================================
setlocal
set "SELF=%~f0"
net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo *** NOT ELEVATED *** requesting UAC ...
    powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%SELF%' -Verb RunAs"
    exit /b 0
)

echo ==================================================================
echo   READ-ONLY DIAGNOSTIC : guard task state (nothing is modified)
echo ==================================================================
echo.

echo --- 1) on-disk task files (filesystem side) ---------------------
for %%N in (RAMBoostBootGuard RAMBoostLogonDisarm) do (
    if exist "%SystemRoot%\System32\Tasks\%%N" (
        echo   [FILE] %%N EXISTS
        for %%A in ("%SystemRoot%\System32\Tasks\%%N") do echo          size=%%~zA bytes  mtime=%%~tA
    ) else (
        echo   [FILE] %%N MISSING
    )
)
echo.
echo   Any other RAM* files in Tasks\:
dir /b "%SystemRoot%\System32\Tasks" 2>nul | findstr /i "RAMBoost RAMBlock"
if errorlevel 1 echo   (none)
echo.

echo --- 2) Task Scheduler service view ------------------------------
powershell -NoProfile -Command "try { Get-ScheduledTask -TaskName 'RAMBoostBootGuard' -ErrorAction Stop | Select-Object TaskName,State,TaskPath | Format-List } catch { Write-Host ('  BootGuard: NOT VISIBLE to scheduler -> ' + $_.Exception.Message) }"
powershell -NoProfile -Command "try { Get-ScheduledTask -TaskName 'RAMBoostLogonDisarm' -ErrorAction Stop | Select-Object TaskName,State,TaskPath | Format-List } catch { Write-Host ('  LogonDisarm: NOT VISIBLE to scheduler -> ' + $_.Exception.Message) }"
echo.
echo   Task Scheduler service state:
powershell -NoProfile -Command "Get-Service Schedule | Select-Object Name,Status,StartType | Format-List"
echo.

echo --- 3) files the task would execute -----------------------------
for %%S in (boot_guard.ps1 logon_disarm.ps1) do (
    if exist "C:\ProgramData\RAMBoost\%%S" (echo   [OK]   C:\ProgramData\RAMBoost\%%S) else (echo   [MISS] C:\ProgramData\RAMBoost\%%S)
)
echo.

echo --- 4) current arming state -------------------------------------
powershell -NoProfile -Command "$p=Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Parameters' -ErrorAction SilentlyContinue; 'DeploySeq={0} DeployAck={1} BootFailCount={2} FilterArmed={3} LastBootHealthy={4}' -f $p.DeploySeq,$p.DeployAck,$p.BootFailCount,$p.FilterArmed,$p.LastBootHealthy"
echo.

echo ==================================================================
echo   Copy everything above and send it back. Nothing was changed.
echo ==================================================================
echo.
pause
endlocal
exit /b 0
