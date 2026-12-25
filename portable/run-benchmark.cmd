@echo off
if not exist "%~dp0benchmark.exe" (
  echo Extract the ENTIRE ZIP first. benchmark.exe must be next to this CMD.
  pause
  exit /b 1
)
pushd "%~dp0" || exit /b 1
"%~dp0benchmark.exe" %*
set "BENCH_EXIT=%ERRORLEVEL%"
popd
echo.
echo Benchmark exit code: %BENCH_EXIT%
pause
exit /b %BENCH_EXIT%
