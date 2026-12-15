@echo off
setlocal
set "PY_BIN="
if exist "C:\Users\juans\.platformio\penv\Scripts\python.exe" (
    set "PY_BIN=C:\Users\juans\.platformio\penv\Scripts\python.exe"
) else (
    for /f "delims=" %%p in ('where python 2^>nul') do if not defined PY_BIN set "PY_BIN=%%p"
)
if not defined PY_BIN (
    echo ERROR: Python not found. Install Python 3 or PlatformIO first.
    exit /b 1
)
"%PY_BIN%" "%~dp0hud_usb_stress_test.py" %*
exit /b %ERRORLEVEL%
