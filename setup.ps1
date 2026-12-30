<#
.SYNOPSIS
    One-time setup for rebuilding Caffeine from source on Windows.

.DESCRIPTION
    Downloads the tools that are NOT stored in git - but only when they are
    missing - and then calls build.bat:

      1. w64devkit (a small C compiler)  -> tools\w64devkit\bin\gcc.exe
      2. SQLite amalgamation (if needed) -> backend\vendor\sqlite3.c
                                            backend\include\sqlite3.h
      3. Builds bin\caffeine.exe from the C sources.

    You do NOT need this script to simply run the site if bin\caffeine.exe
    already exists. Run it after a fresh clone, or when you want to rebuild.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File setup.ps1

.NOTES
    Needs an internet connection the first time it fetches the tools.
    Works with the built-in Windows PowerShell 5.1.
#>

$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot

# Tool versions (keep in sync with build.bat and backend\vendor\sqlite3.c).
$W64_VERSION = '2.12.1'
$SQLITE_VERSION = '3.55.0'

$ProjectRoot = $PSScriptRoot
$W64Dir      = Join-Path $ProjectRoot 'tools\w64devkit'
$Gcc         = Join-Path $W64Dir 'bin\gcc.exe'
$SqliteSource = Join-Path $ProjectRoot 'backend\vendor\sqlite3.c'
$SqliteHeader = Join-Path $ProjectRoot 'backend\include\sqlite3.h'

<#
    Download one file with a short message. Progress bars are turned off
    while downloading because they make Windows PowerShell 5.1 much slower.
#>
function Get-CaffeineFile {
    param([string]$Url, [string]$Destination)

    Write-Host "      Downloading $Url"
    $previousProgress = $ProgressPreference
    $ProgressPreference = 'SilentlyContinue'
    try {
        Invoke-WebRequest -Uri $Url -OutFile $Destination -UseBasicParsing
    } finally {
        $ProgressPreference = $previousProgress
    }
}

# ===========================================================================
# 1. C compiler (w64devkit)
# ===========================================================================
if (Test-Path -LiteralPath $Gcc) {
    Write-Host '[1/3] Compiler already present: tools\w64devkit'
} else {
    Write-Host '[1/3] Compiler missing - downloading w64devkit (about 66 MB, one time)...'
    $ToolsDir = Join-Path $ProjectRoot 'tools'
    New-Item -ItemType Directory -Force -Path $ToolsDir | Out-Null

    # The release asset is a self-extracting 7-Zip archive (".7z.exe").
    $SfxPath = Join-Path $env:TEMP "w64devkit-x64-$W64_VERSION.7z.exe"
    $SfxUrl  = "https://github.com/skeeto/w64devkit/releases/download/v$W64_VERSION/w64devkit-x64-$W64_VERSION.7z.exe"

    try {
        Get-CaffeineFile -Url $SfxUrl -Destination $SfxPath
        Write-Host '      Extracting w64devkit into tools\ ...'
        # -o sets the output folder and -y answers "yes" to any overwrite prompt.
        $extract = Start-Process -FilePath $SfxPath -ArgumentList "-o`"$ToolsDir`" -y" -Wait -PassThru
        if ($extract.ExitCode -ne 0 -or -not (Test-Path -LiteralPath $Gcc)) {
            throw "w64devkit could not be extracted (exit code $($extract.ExitCode))."
        }
    } catch {
        Write-Host ''
        Write-Host 'Could not download or extract w64devkit automatically.' -ForegroundColor Yellow
        Write-Host 'Download w64devkit-x64-2.12.1.7z.exe from:'
        Write-Host "  https://github.com/skeeto/w64devkit/releases/tag/v$W64_VERSION"
        Write-Host 'and extract it into this folder so that tools\w64devkit\bin\gcc.exe exists,'
        Write-Host 'then run setup.ps1 again.'
        throw
    } finally {
        Remove-Item -LiteralPath $SfxPath -Force -ErrorAction SilentlyContinue
    }
    Write-Host '      w64devkit is ready.'
}

# ===========================================================================
# 2. SQLite amalgamation (shipped in the repo; downloaded only if deleted)
# ===========================================================================
if ((Test-Path -LiteralPath $SqliteSource) -and (Test-Path -LiteralPath $SqliteHeader)) {
    Write-Host '[2/3] SQLite source already present: backend\vendor\sqlite3.c'
} else {
    Write-Host '[2/3] SQLite source missing - downloading SQLite amalgamation...'
    $ZipPath = Join-Path $env:TEMP "sqlite-amalgamation-$SQLITE_VERSION.zip"
    $UnzipDir = Join-Path $env:TEMP "sqlite-amalgamation-$SQLITE_VERSION"
    # SQLite files its downloads under the release year.
    $ZipUrl = "https://www.sqlite.org/2026/sqlite-amalgamation-3550000.zip"

    try {
        Get-CaffeineFile -Url $ZipUrl -Destination $ZipPath
        if (Test-Path -LiteralPath $UnzipDir) { Remove-Item -LiteralPath $UnzipDir -Recurse -Force }
        Expand-Archive -LiteralPath $ZipPath -DestinationPath $UnzipDir -Force
    } catch {
        Write-Host ''
        Write-Host 'Could not download SQLite automatically.' -ForegroundColor Yellow
        Write-Host "Get the amalgamation zip for SQLite $SQLITE_VERSION from https://www.sqlite.org/download.html,"
        Write-Host 'then copy sqlite3.c to backend\vendor\ and sqlite3.h to backend\include\,'
        Write-Host 'and run setup.ps1 again.'
        throw
    } finally {
        Remove-Item -LiteralPath $ZipPath -Force -ErrorAction SilentlyContinue
    }

    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $SqliteSource), (Split-Path -Parent $SqliteHeader) | Out-Null
    Copy-Item -LiteralPath (Join-Path $UnzipDir 'sqlite3.c') -Destination $SqliteSource -Force
    Copy-Item -LiteralPath (Join-Path $UnzipDir 'sqlite3.h') -Destination $SqliteHeader -Force
    Remove-Item -LiteralPath $UnzipDir -Recurse -Force -ErrorAction SilentlyContinue
    Write-Host '      SQLite files copied into backend\.'
}

# ===========================================================================
# 3. Compile the server
# ===========================================================================
Write-Host '[3/3] Building bin\caffeine.exe ...'
& cmd.exe /c "`"$(Join-Path $ProjectRoot 'build.bat')`""
if ($LASTEXITCODE -ne 0) {
    throw "build.bat failed (exit code $LASTEXITCODE). Read the compiler messages above."
}

Write-Host ''
Write-Host 'Setup complete. Double-click start.bat to open Caffeine.' -ForegroundColor Green
