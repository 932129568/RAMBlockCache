@echo off
rem [FIX 2026-12-11] Use a single entry point for a fresh V12 L1 diagnostic run.
setlocal EnableExtensions DisableDelayedExpansion
title RAMBlockCache - V12 L1 diagnostic
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%~dp0RB-diag-v12.ps1" %*
exit /b %ERRORLEVEL%
