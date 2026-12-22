@echo off
setlocal
cd /d "%~dp0"

set "PY=%~dp0.venv\Scripts\python.exe"
if not exist "%PY%" (
    where python >nul 2>nul
    if errorlevel 1 (
        echo Python is missing. Run scripts\setup_windows.ps1 first.
        exit /b 1
    )
    set "PY=python"
)

"%PY%" -c "import serial, pygame" >nul 2>nul
if errorlevel 1 (
    echo Python dependencies are missing. Run scripts\setup_windows.ps1 first.
    exit /b 1
)

if not "%~1"=="" (
    "%PY%" doomavr.py run %*
    exit /b %errorlevel%
)

echo Available serial ports:
"%PY%" doomavr.py ports
echo.
set /p "PORT=Arduino COM port (example COM5): "
if "%PORT%"=="" (
    echo No port supplied.
    exit /b 1
)
"%PY%" doomavr.py run "%PORT%"
exit /b %errorlevel%
