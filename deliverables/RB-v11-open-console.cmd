@echo off
rem ===========================================================================
rem  RB-v11-open-console.cmd -- one double-click: launch V11 console for real.
rem
rem  Starts the Rust bridge daemon WITH admin rights (opening \\.\RAMBlockCache
rem  needs it; without admin the daemon degrades to user-mode-standby and the
rem  UI shows "driver not connected"), waits for 127.0.0.1:5199, opens browser.
rem
rem  Idempotent: if 5199 is already listening, it only opens the browser.
rem  Read-only w.r.t. driver/config: it does NOT change Flags, UpperFilters,
rem  FilterArmed, services, or any registry value.
rem ===========================================================================
setlocal
set "SELF=%~f0"
pushd "%~dp0.."
set "ROOT=%CD%"
set "DAEMON=%ROOT%\src\bridge-daemon\target\release\rbc-bridge-daemon.exe"
set "WEB=%ROOT%\src\ui\web\dist"

if not exist "%DAEMON%" (
    echo [FAIL] daemon not built: %DAEMON%
    echo        run: cargo build --release  in src\bridge-daemon
    popd & pause & exit /b 1
)
if not exist "%WEB%\index.html" (
    echo [FAIL] web dist missing: %WEB%\index.html
    echo        run: npm run build  in src\ui\web
    popd & pause & exit /b 1
)

rem --- already listening? just open the browser ---
netstat -ano | findstr ":5199" | findstr /i "LISTENING" >nul 2>&1
if not errorlevel 1 (
    echo [INFO] daemon already listening on 5199 - opening browser
    start "" "http://127.0.0.1:5199/"
    popd & exit /b 0
)

rem --- need admin to reach the driver device ---
net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo [INFO] Requesting administrator rights - one UAC prompt.
    echo        Needed so the daemon can open \\.\RAMBlockCache and show real data.
    powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%SELF%' -Verb RunAs"
    popd & exit /b 0
)

set "RBC_WEB_ROOT=%WEB%"
echo [INFO] starting daemon (admin) ...
start "" /min "%DAEMON%"

rem --- wait up to ~15s for the port ---
set /a n=0
:wait
timeout /t 1 /nobreak >nul
set /a n+=1
netstat -ano | findstr ":5199" | findstr /i "LISTENING" >nul 2>&1
if not errorlevel 1 goto ready
if %n% lss 15 goto wait
echo [WARN] daemon did not listen on 5199 within 15s - opening browser anyway
goto openit

:ready
echo [OK] daemon listening on 5199 (admin)

:openit
start "" "http://127.0.0.1:5199/"
popd
endlocal
exit /b 0
