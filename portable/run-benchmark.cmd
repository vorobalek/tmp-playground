@echo off
cd /d "%~dp0"
benchmark.exe %*
set "BENCH_EXIT=%ERRORLEVEL%"
echo.
echo Benchmark exit code: %BENCH_EXIT%
pause
exit /b %BENCH_EXIT%
