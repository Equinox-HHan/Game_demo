<#
.SYNOPSIS
    Terminal Retro Arcade v1.5.1 - Windows One-Line Bootstrap Launcher
.DESCRIPTION
    Supports both remote one-line installation / auto-upgrade:
      irm https://raw.githubusercontent.com/Equinox-HHan/Game_demo/main/play.ps1 | iex
    and local workspace execution:
      .\play.ps1 [dino|snake|tetris|mario|shop|rank|sync|font|help]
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

$TargetVersion = "v1.5.1"
$InstallDir = Join-Path $env:LOCALAPPDATA "RetroArcade\bin"
$InstalledExe = Join-Path $InstallDir "retro.exe"
$VersionFile = Join-Path $InstallDir "retro.version"
$InstalledVersion = ""
if (Test-Path $VersionFile) {
    $RawVer = Get-Content -Path $VersionFile -Raw -ErrorAction SilentlyContinue
    if ($null -ne $RawVer) {
        $InstalledVersion = $RawVer.Trim()
    }
}
$ReleaseUrl = if ($env:RETRO_RELEASE_URL) {
    $env:RETRO_RELEASE_URL
} else {
    "https://github.com/Equinox-HHan/Game_demo/releases/download/$TargetVersion/retro-windows-x64.exe"
}
$IsIex = [string]::IsNullOrEmpty($PSScriptRoot)

Write-Host ""
Write-Host "========================================================" -ForegroundColor Cyan
Write-Host "   T E R M I N A L   R E T R O   A R C A D E   $TargetVersion" -ForegroundColor Green
Write-Host "========================================================" -ForegroundColor Cyan

New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null

$LocalExe = if ($PSScriptRoot) { Join-Path $PSScriptRoot "retro.exe" } else { "" }
$LocalBuildBat = if ($PSScriptRoot) { Join-Path $PSScriptRoot "build.bat" } else { "" }
$TargetExe = $InstalledExe

if (-not $ForceDownload -and $LocalExe -and (Test-Path $LocalExe)) {
    Write-Host "[LOCAL] Found compiled binary: $LocalExe" -ForegroundColor Yellow
    if ($LocalExe -ne $InstalledExe) {
        Copy-Item -Force $LocalExe $InstalledExe
    }
    Set-Content -Path $VersionFile -Value $TargetVersion -NoNewline
    $TargetExe = $InstalledExe
} elseif (-not $ForceDownload -and $LocalBuildBat -and (Test-Path $LocalBuildBat) -and (Get-Command g++ -ErrorAction SilentlyContinue)) {
    Write-Host "[BUILD] Compiling standalone retro.exe from local source..." -ForegroundColor Yellow
    Push-Location $PSScriptRoot
    try {
        & cmd.exe /c build.bat
        if ($LASTEXITCODE -ne 0) { throw "Local build failed with exit code $LASTEXITCODE" }
        if ($LocalExe -ne $InstalledExe) {
            Copy-Item -Force $LocalExe $InstalledExe
        }
        Set-Content -Path $VersionFile -Value $TargetVersion -NoNewline
    } finally {
        Pop-Location
    }
    $TargetExe = $InstalledExe
} elseif ($ForceDownload -or -not (Test-Path $InstalledExe) -or ($InstalledVersion -ne $TargetVersion)) {
    if ((Test-Path $InstalledExe) -and -not $ForceDownload) {
        $OldLabel = if ([string]::IsNullOrWhiteSpace($InstalledVersion)) { "legacy" } else { $InstalledVersion }
        Write-Host "[UPDATE] Upgrading retro.exe ($OldLabel -> $TargetVersion)..." -ForegroundColor Yellow
    } else {
        Write-Host "[FETCH] Downloading prebuilt retro.exe ($TargetVersion)..." -ForegroundColor Yellow
    }
    Write-Host "        $ReleaseUrl" -ForegroundColor DarkGray
    $TempExe = "$InstalledExe.$PID.tmp"
    $PrevProgress = $ProgressPreference
    try {
        try {
            [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
        } catch {}
        $ProgressPreference = "SilentlyContinue"
        Invoke-WebRequest -Uri $ReleaseUrl -OutFile $TempExe -TimeoutSec 60 -UseBasicParsing
        if (-not (Test-Path $TempExe) -or (Get-Item $TempExe).Length -lt 100000) {
            throw "Downloaded file appears incomplete or invalid."
        }
        $Header = [System.IO.File]::ReadAllBytes($TempExe)
        if ($Header.Length -lt 2 -or $Header[0] -ne 0x4D -or $Header[1] -ne 0x5A) {
            throw "Downloaded file is not a valid Windows executable (missing MZ header)."
        }
        Move-Item -Force $TempExe $InstalledExe
        Set-Content -Path $VersionFile -Value $TargetVersion -NoNewline
        Write-Host "[OK] Installed $TargetVersion to $InstalledExe" -ForegroundColor Green
    } catch {
        if (Test-Path $TempExe) { Remove-Item -Force $TempExe -ErrorAction SilentlyContinue }
        Write-Host "[WARN] Remote download unavailable: $($_.Exception.Message)" -ForegroundColor Red
        Write-Host "       Tip: Close any running retro.exe first, check network/proxy, build locally via '.\build.bat', or set `$env:RETRO_RELEASE_URL." -ForegroundColor Yellow
        if ($IsIex) { return } else { exit 1 }
    } finally {
        $ProgressPreference = $PrevProgress
    }
} else {
    Write-Host "[CACHE] Using installed binary ($InstalledVersion): $InstalledExe" -ForegroundColor Green
}

# Add install directory to current terminal PATH so 'retro' can be invoked directly
if (($env:PATH -split ';') -notcontains $InstallDir) {
    $env:PATH = "$InstallDir;$env:PATH"
}

if ($InstallOnly) {
    Write-Host "[READY] Installed! Run 'retro' to open the ASCII Art Lobby." -ForegroundColor Green
    if ($IsIex) { return } else { exit 0 }
}

$LaunchArgs = @()
if (-not [string]::IsNullOrWhiteSpace($Game)) {
    $LaunchArgs += $Game
}
if ($ExtraArgs.Count -gt 0) {
    $LaunchArgs += $ExtraArgs
}

Write-Host "[TIP] Run 'retro font check' or 'retro font setup-wt' for crisp lineHeight=1.0 rendering." -ForegroundColor DarkGray
Write-Host "[LAUNCH] Starting Terminal Retro Arcade..." -ForegroundColor Cyan
& $TargetExe @LaunchArgs
if (-not $IsIex) {
    exit $LASTEXITCODE
}
