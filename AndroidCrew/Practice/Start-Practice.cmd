@echo off
setlocal
python -B -c "import sys, tkinter; sys.exit(sys.version_info < (3, 10))" >nul 2>&1
if errorlevel 1 (
    py -3 -B "%~dp0Practice.py" %*
) else (
    python -B "%~dp0Practice.py" %*
)
if errorlevel 1 (
    echo.
    echo Practice requires Python 3.10 or later with Tk. Extract the complete kit first.
    pause
    exit /b 1
)
