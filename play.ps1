<#
.SYNOPSIS
    Terminal Retro Arcade v1.3.0 - Windows One-Line Bootstrap Launcher
.DESCRIPTION
    Supports both remote one-line installation:
      irm https://raw.githubusercontent.com/Equinox-HHan/Game_demo/main/play.ps1 | iex
    and local workspace execution:
      .\play.ps1 [dino|snake|tetris|mario|rank|sync|help]
#>
param(
    [Parameter(Position = 0)]
    [string]$Game = "",

    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$ExtraArgs = @(),

    [switch]$InstallOnly,
    [switch]$ForceDownload
)

$ErrorActionPreference = "Stop"
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8

$InstallDir = Join-Path $env:LOCALAPPDATA "RetroArcade\bin"
$InstalledExe = Join-Path $InstallDir "retro.exe"
$ReleaseUrl = if ($env:RETRO_RELEASE_URL) {
    $env:RETRO_RELEASE_URL
} else {
    "https://github.com/Equinox-HHan/Game_demo/releases/latest/download/retro-windows-x64.exe"
}

Write-Host ""
Write-Host "========================================================" -ForegroundColor Cyan
Write-Host "   T E R M I N A L   R E T R O   A R C A D E   v1.3.0" -ForegroundColor Green
Write-Host "========================================================" -ForegroundColor Cyan

New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null

$LocalExe = if ($PSScriptRoot) { Join-Path $PSScriptRoot "retro.exe" } else { "" }
$LocalBuildBat = if ($PSScriptRoot) { Join-Path $PSScriptRoot "build.bat" } else { "" }
$TargetExe = $InstalledExe

if (-not $ForceDownload -and $LocalExe -and (Test-Path $LocalExe)) {
    Write-Host "[LOCAL] Found compiled binary: $LocalExe" -ForegroundColor Yellow
    Copy-Item -Force $LocalExe $InstalledExe
    $TargetExe = $InstalledExe
} elseif (-not $ForceDownload -and $LocalBuildBat -and (Test-Path $LocalBuildBat) -and (Get-Command g++ -ErrorAction SilentlyContinue)) {
    Write-Host "[BUILD] Compiling standalone retro.exe from local source..." -ForegroundColor Yellow
    Push-Location $PSScriptRoot
    try {
        & cmd.exe /c build.bat
        if ($LASTEXITCODE -ne 0) { throw "Local build failed with exit code $LASTEXITCODE" }
        Copy-Item -Force $LocalExe $InstalledExe
    } finally {
        Pop-Location
    }
    $TargetExe = $InstalledExe
} elseif ($ForceDownload -or -not (Test-Path $InstalledExe)) {
    Write-Host "[FETCH] Downloading prebuilt retro.exe..." -ForegroundColor Yellow
    Write-Host "        $ReleaseUrl" -ForegroundColor DarkGray
    try {
        $ProgressPreference = "SilentlyContinue"
        Invoke-WebRequest -Uri $ReleaseUrl -OutFile $InstalledExe -TimeoutSec 20 -UseBasicParsing
        Write-Host "[OK] Installed to $InstalledExe" -ForegroundColor Green
    } catch {
        Write-Host "[WARN] Remote download unavailable: $($_.Exception.Message)" -ForegroundColor Red
        Write-Host "       Tip: Build locally via '.\build.bat' or set `$env:RETRO_RELEASE_URL." -ForegroundColor Yellow
        exit 1
    }
} else {
    Write-Host "[CACHE] Using installed binary: $InstalledExe" -ForegroundColor Green
}

# Add install directory to current terminal PATH so 'retro' can be invoked directly
if ($env:PATH -notlike "*$InstallDir*") {
    $env:PATH = "$InstallDir;$env:PATH"
}

if ($InstallOnly) {
    Write-Host "[READY] Installed! Run 'retro' to open the ASCII Art Lobby." -ForegroundColor Green
    exit 0
}

$LaunchArgs = @()
if (-not [string]::IsNullOrWhiteSpace($Game)) {
    $LaunchArgs += $Game
}
if ($ExtraArgs.Count -gt 0) {
    $LaunchArgs += $ExtraArgs
}

Write-Host "[LAUNCH] Starting Terminal Retro Arcade..." -ForegroundColor Cyan
& $TargetExe @LaunchArgs
exit $LASTEXITCODE
