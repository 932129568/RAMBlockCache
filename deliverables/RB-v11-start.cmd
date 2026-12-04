@echo off
rem ===========================================================================
rem  RB-v11-start.cmd -- double-click to launch RAMBlockCache V11 desktop app
rem
rem  Steps:
rem    1) Start the Rust daemon WITH admin rights (opening \\.\RAMBlockCache
rem       needs it; without admin the daemon degrades to user-mode-standby and
rem       the UI shows "driver not connected")
rem    2) Wait for 127.0.0.1:5199 (max 15s)
rem    3) Launch the native host RAMBlockCacheHost.exe (glass window + WebView2)
rem
rem  Idempotent: skips the daemon if 5199 is already listening.
rem  Read-only: does NOT change Flags / UpperFilters / FilterArmed / services /
rem  any registry value.
rem ===========================================================================
setlocal
set "SELF=%~f0"
pushd "%~dp0.."
set "ROOT=%CD%"
set "DAEMON=%ROOT%\src\bridge-daemon\target\release\rbc-bridge-daemon.exe"
set "HOSTEXE=%ROOT%\src\host-native\build\RAMBlockCacheHost.exe"
set "WEB=%ROOT%\src\ui\web\dist"

if not exist "%DAEMON%"  ( echo [FAIL] daemon not built: %DAEMON%  & popd & pause & exit /b 1 )
if not exist "%HOSTEXE%" ( echo [FAIL] host not built: %HOSTEXE%  & popd & pause & exit /b 1 )
if not exist "%WEB%\index.html" ( echo [FAIL] web dist missing: %WEB%\index.html & popd & pause & exit /b 1 )

rem ---- elevation (daemon needs it to reach the driver) ----
net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo [INFO] Requesting administrator rights - click Yes on the UAC prompt.
    echo        Needed so the daemon can open \\.\RAMBlockCache and show real data.
    powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%SELF%' -Verb RunAs"
    popd & exit /b 0
)

set "RBC_WEB_ROOT=%WEB%"

rem ---- daemon: skip if already listening ----
netstat -ano | findstr ":5199" | findstr /i "LISTENING" >nul 2>&1
if not errorlevel 1 (
    echo [INFO] daemon already listening on 5199 - skip start
    goto launch_host
)

echo [INFO] starting daemon ...
start "RBC daemon" /min "%DAEMON%"

set /a n=0
:waitport
timeout /t 1 /nobreak >nul
set /a n+=1
netstat -ano | findstr ":5199" | findstr /i "LISTENING" >nul 2>&1
if not errorlevel 1 goto launch_host
if %n% lss 15 goto waitport
echo [WARN] daemon did not listen on 5199 within 15s - launching UI anyway

:launch_host
echo [INFO] launching RAMBlockCache V11 window ...
start "" "%HOSTEXE%"
echo [OK] launched. Close the window to exit the UI (daemon keeps running).
timeout /t 3 /nobreak >nul
popd
endlocal
exit /b 0
