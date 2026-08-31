@echo off
REM ---------------------------------------------------------------------------
REM Launches the DualShock 4 bridge for the CAN simulation.
REM
REM Opens the browser visualizer automatically and drives it from the same
REM connection, so nothing else needs to hold the COM port.
REM
REM Double-click to run, or call from a terminal to pass extra arguments:
REM     run_ds4.bat --probe
REM     run_ds4.bat --throttle-axis 3 --brake-axis 2
REM     run_ds4.bat --no-browser        (serve the visualizer, do not open it)
REM     run_ds4.bat --no-dashboard      (terminal panel only)
REM
REM Close any serial terminal first: the COM port only opens for one program.
REM Press Ctrl+C in this window to stop and hand control back to the knob.
REM ---------------------------------------------------------------------------

REM Run from the repository root regardless of where this file is launched from.
cd /d "%~dp0.."

python tools\ds4_control.py %*
set EXITCODE=%ERRORLEVEL%

if not "%EXITCODE%"=="0" (
    echo.
    echo ---------------------------------------------------------------------
    echo The bridge exited with code %EXITCODE%.
    echo.
    echo   "No serial ports found"     - check the USB cable is in the port
    echo                                 wired to the MCP2221A bridge chip.
    echo   "could not open port"       - a serial terminal still has COM3 open.
    echo   "No controller detected"    - the DS4 needs a USB data cable, not
    echo                                 a charge-only one.
    echo ---------------------------------------------------------------------
)

echo.
pause
