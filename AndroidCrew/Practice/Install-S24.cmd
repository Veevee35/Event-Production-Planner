@echo off
setlocal
title EPP Crew - Galaxy S24 Ultra USB setup
python -B -c "import sys; sys.exit(sys.version_info < (3, 10))" >nul 2>&1
if errorlevel 1 (
    py -3 -B "%~dp0Install-S24.py" %*
) else (
    python -B "%~dp0Install-S24.py" %*
)
if errorlevel 1 (
    echo.
    echo Extract the complete kit first. Use Python 3.10 or newer. Standalone practice also needs Tk.
    pause
    exit /b 1
)
