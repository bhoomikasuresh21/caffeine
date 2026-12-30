@echo off
rem ==========================================================================
rem  start.bat - start the Caffeine coffee shop website on this computer.
rem
rem  Double-click this file, or run it from a terminal. It will:
rem    1. build bin\caffeine.exe if it does not exist yet (needs build.bat),
rem    2. open http://localhost:8080 in your default browser after 2 seconds,
rem    3. keep the server running in this window until you press Ctrl+C.
rem
rem  Tip: set CAFFEINE_NO_BROWSER=1 first if you do not want a browser tab
rem  to open automatically (useful for automated tests).
rem ==========================================================================
setlocal
cd /d "%~dp0"
title Caffeine - local coffee shop server

rem --- 1. Make sure the server program exists -------------------------------
if not exist "bin\caffeine.exe" (
    echo bin\caffeine.exe was not found. Trying to build it now...
    call build.bat
    if errorlevel 1 (
        echo.
        echo Could not build Caffeine. Run setup.ps1 once (see README.md),
        echo then double-click start.bat again.
        pause
        exit /b 1
    )
)

rem --- 2. Open the website after a short delay ------------------------------
rem "ping" is used as a simple 2-second timer; it works on every Windows PC.
if not defined CAFFEINE_NO_BROWSER (
    start "" /b cmd /c "ping -n 3 127.0.0.1 >nul & start http://localhost:8080/"
)

rem --- 3. Run the server in this window --------------------------------------
echo.
echo Starting Caffeine...
echo   Website: http://localhost:8080
echo   Stop it: press Ctrl+C in this window.
echo.
"bin\caffeine.exe"
if errorlevel 1 (
    echo.
    echo Caffeine could not start. Is another copy already running on port 8080?
    echo Close the other copy, or read "Troubleshooting" in README.md.
    echo.
    pause
)
endlocal
