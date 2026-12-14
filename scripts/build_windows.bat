@echo off
setlocal
cd /d "%~dp0.." || exit /b 1
if not defined BUILD_JOBS set "BUILD_JOBS=%NUMBER_OF_PROCESSORS%"
bash scripts/build_windows.sh "%~1"
exit /b %ERRORLEVEL%
