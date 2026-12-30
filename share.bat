@echo off
setlocal
cd /d "%~dp0"
title Caffeine - public share link

rem ---------------------------------------------------------------------------
rem  Caffeine - share your local site with a temporary public link
rem
rem  Double-click this file to get an https://....tunnelmole.net address that
rem  works on any phone or PC with internet, for as long as this window stays
rem  open and the Caffeine server is running on this computer.
rem
rem  Needs Node.js (https://nodejs.org). It uses a free community tunnel service
rem  called tunnelmole; the address changes every time you run this file.
rem ---------------------------------------------------------------------------

echo.
echo  Caffeine - public share link
echo  ----------------------------
echo.

rem 1. Is the local Caffeine server already answering? If not, start it.
powershell -NoProfile -Command "try { Invoke-WebRequest 'http://127.0.0.1:8080/api/health' -UseBasicParsing -TimeoutSec 3 | Out-Null; exit 0 } catch { exit 1 }"
if not errorlevel 1 goto :server_ok

echo  The local server is not running, so I am starting it in a new window...
start "Caffeine server" cmd /c "set CAFFEINE_NO_BROWSER=1&& call start.bat"

powershell -NoProfile -Command "for ($i = 0; $i -lt 40; $i++) { try { Invoke-WebRequest 'http://127.0.0.1:8080/api/health' -UseBasicParsing -TimeoutSec 2 | Out-Null; exit 0 } catch { Start-Sleep -Milliseconds 500 } }; exit 1"
if errorlevel 1 (
  echo.
  echo  The server did not start. Run start.bat first, then try share.bat again.
  pause
  exit /b 1
)

:server_ok
echo  Local server is running at http://localhost:8080

rem 2. tunnelmole is a small Node.js program; npx runs it without installing.
where npx >nul 2>&1
if errorlevel 1 (
  echo.
  echo  Node.js was not found. Install it from https://nodejs.org ^(LTS version^),
  echo  reopen this window and run share.bat again.
  pause
  exit /b 1
)

:share
echo  Opening a public tunnel. The first run may take a few seconds to download
echo  the tunnel program...
echo.
echo  Look for a line like:
echo      https://something.tunnelmole.net  =^>  http://localhost:8080
echo  Share that https link with anyone. Keep this window open while they browse.
echo  Press Ctrl+C to close the public link - the local site keeps running.
echo.

rem 3. tunnelmole runs in the foreground. If the connection drops, the program
rem    ends and we simply loop back to :share to ask the service for a fresh
rem    link after a short pause (free links are temporary and can expire).
call npx -y tunnelmole 8080

echo.
echo  The public link above has closed. Your site is still on this computer at
echo  http://localhost:8080 while the Caffeine server window stays open.
echo  Waiting a few seconds, then creating a fresh link...
echo  Press Ctrl+C to stop sharing.
echo.
ping -n 8 127.0.0.1 >nul
goto :share
