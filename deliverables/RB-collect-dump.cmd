@echo off
rem ===========================================================================
rem  RB-collect-dump.cmd        [one double-click, one UAC]
rem
rem  Copies the crash minidump out of %SystemRoot%\Minidump so it can be
rem  analysed without admin rights. READ-ONLY on the dump itself: nothing is
rem  deleted or modified, the original stays where Windows put it.
rem
rem  Also probes for debugger tooling (windbg / kd / dotnet-dump) and reports
rem  which is available, so the analysis step can pick the right path.
rem
rem  ASCII only. %~dp0 avoids CJK literals.
rem ===========================================================================
setlocal EnableExtensions
title RAMBlockCache - collect crash dump (read-only)

net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" (
    echo [info] not elevated, requesting UAC ...
    powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b 0
)

if defined PSModulePath set "PSModulePath=C:\Program Files\WindowsPowerShell\Modules;C:\Windows\system32\WindowsPowerShell\v1.0\Modules"

set "SRCDIR=%SystemRoot%\Minidump"
set "OUTDIR=%USERPROFILE%\Desktop"

echo ==================================================================
echo   Minidumps in %SRCDIR%
echo ==================================================================
if not exist "%SRCDIR%" (
    echo [ERROR] %SRCDIR% not found.
    pause
    exit /b 2
)
dir /b /o-d "%SRCDIR%\*.dmp" 2>nul
echo.

echo [1/3] copying the newest minidump to the Desktop ...
set "NEWEST="
for /f "delims=" %%f in ('dir /b /o-d "%SRCDIR%\*.dmp" 2^>nul') do (
    set "NEWEST=%%f"
    goto :gotone
)
:gotone
if "%NEWEST%"=="" (
    echo   [ERROR] no .dmp found.
    pause
    exit /b 3
)
echo   newest = %NEWEST%
copy /Y "%SRCDIR%\%NEWEST%" "%OUTDIR%\%NEWEST%" >nul
if errorlevel 1 (
    echo   [ERROR] copy failed.
    pause
    exit /b 4
)
echo   copied to = %OUTDIR%\%NEWEST%

echo [2/3] hashing ...
powershell -NoProfile -Command "$p = Join-Path $env:USERPROFILE 'Desktop\%NEWEST%'; $i = Get-Item $p; Write-Host ('  size = ' + $i.Length + ' B'); Write-Host ('  sha  = ' + (Get-FileHash $p -Algorithm SHA256).Hash)"

echo [3/3] probing debugger tooling ...
where windbg.exe      >nul 2>&1 && echo   windbg   = FOUND || echo   windbg   = not found
where kd.exe          >nul 2>&1 && echo   kd       = FOUND || echo   kd       = not found
where dotnet-dump.exe >nul 2>&1 && echo   dotnet-dump = FOUND || echo   dotnet-dump = not found
if exist "%ProgramFiles%\Windows Kits\10\Debuggers\x64\kd.exe" echo   WinDbg(SDK x64) = FOUND
if exist "%ProgramFiles(x86)%\Windows Kits\10\Debuggers\x64\kd.exe" echo   WinDbg(SDK x86) = FOUND

echo.
echo [OK] dump collected. Tell the assistant the file name; analysis can
echo      proceed with plain parsing if no debugger is installed.
echo.
pause
exit /b 0
