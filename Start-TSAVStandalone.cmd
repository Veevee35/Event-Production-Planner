@echo off
setlocal
set "TSAV=%~dp0Saved\Packages\TSAV59Live\Windows\Event Production Planner.exe"
if not exist "%TSAV%" set "TSAV=%~dp0Saved\Packages\TSAV59Live\Windows\LiveEventTest.exe"
if not exist "%TSAV%" (
    echo The Windows application is missing. Build the Development package with Build\Package-TSAVPreVis.ps1 -Configuration Development.
    pause
    exit /b 1
)
start "Event Production Planner" "%TSAV%" %*
