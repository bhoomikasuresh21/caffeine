@echo off
rem build.bat - compile the Caffeine C backend into bin\caffeine.exe
rem Run this from any folder; it switches to the project folder first.
setlocal
cd /d "%~dp0"

set "CC=tools\w64devkit\bin\gcc.exe"
if not exist "%CC%" (
    where gcc >nul 2>nul
    if errorlevel 1 (
        echo [ERROR] No C compiler found.
        echo         Expected the bundled compiler at tools\w64devkit\bin\gcc.exe
        echo         Run setup.ps1 once to download it, or install gcc and add it to PATH.
        exit /b 1
    )
    set "CC=gcc"
)

if not exist "bin" mkdir "bin"
if not exist "build" mkdir "build"

echo [1/2] Compiling SQLite (this can take a little while the first time)...
"%CC%" -std=c11 -O2 -w -Ibackend\include -c backend\vendor\sqlite3.c -o build\sqlite3.o
if errorlevel 1 (
    echo [ERROR] SQLite failed to compile.
    exit /b 1
)

echo [2/2] Compiling Caffeine server...
"%CC%" -std=c11 -O2 -Wall -Wextra -Wpedantic -Ibackend\include -Ibackend\src ^
    backend\src\main.c ^
    backend\src\server.c ^
    backend\src\api.c ^
    backend\src\db.c ^
    backend\src\json.c ^
    backend\src\log.c ^
    build\sqlite3.o ^
    -o bin\caffeine.exe -lws2_32 -static
if errorlevel 1 (
    echo [ERROR] Caffeine failed to compile. Read the messages above for the reason.
    exit /b 1
)

echo.
echo Build succeeded: bin\caffeine.exe
endlocal
