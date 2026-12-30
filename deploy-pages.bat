@echo off
setlocal
cd /d "%~dp0"
title Caffeine - publish public preview (GitHub Pages)

rem Builds the static public preview and pushes it to the gh-pages branch.
rem The live link is: https://bhoomikasuresh21.github.io/caffeine/
rem Optional: deploy-pages.bat --no-push   (build only, for local testing)

where node >nul 2>&1
if errorlevel 1 (
  echo Node.js is required to publish the public preview.
  echo Install it from https://nodejs.org and then run this file again.
  echo.
  pause
  exit /b 1
)

node "deploy\build-pages.js" %*
if errorlevel 1 (
  echo.
  echo Publishing failed. Read the message above for the reason.
  echo.
  pause
  exit /b 1
)

echo.
echo Public link: https://bhoomikasuresh21.github.io/caffeine/
echo GitHub takes about 30-90 seconds to show the new version.
echo.
pause
