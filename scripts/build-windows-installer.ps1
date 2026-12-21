#Requires -Version 5.1
<#
.SYNOPSIS
  Packs a built OwpenGram.exe into the Windows installer OwpenGram-setup-x64.exe.

.DESCRIPTION
  Runs Inno Setup 6 (free, https://jrsoftware.org/isinfo.php) on
  scripts\windows-installer\OwpenGram.iss. build-windows.ps1 calls this after
  every Release build; run it by hand to repack an existing exe:

    .\scripts\build-windows-installer.ps1 -Exe out\Release\OwpenGram.exe -Release 11

  The installer is per-user (no admin, no UAC) and installs to
  %LOCALAPPDATA%\Programs\OwpenGram. Both files go to the GitHub release:
  OwpenGram-setup-x64.exe for new users (the website links it), and the bare
  OwpenGram.exe, which the in-app updater of every installed copy downloads.
  Never rename either asset.

  Inno Setup: install it once per user, no admin needed:
    innosetup-6.x.exe /VERYSILENT /CURRENTUSER /NOICONS
  or point -Iscc / $env:OWPENGRAM_ISCC at ISCC.exe.
#>
param(
    [string]$Exe,
    # Release number as in the tag: 11 for O11, 11.1 for O11.1, 0 = dev build.
    [string]$Release = $env:OWPENGRAM_BUILD,
    [string]$OutDir,
    [string]$Iscc = $env:OWPENGRAM_ISCC
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$RepoRoot = (Resolve-Path (Join-Path $ScriptDir '..')).Path
$IssFile = Join-Path $ScriptDir 'windows-installer\OwpenGram.iss'
$OutputName = 'OwpenGram-setup-x64'

function Find-Iscc {
    if ($Iscc) {
        if (Test-Path $Iscc) { return (Resolve-Path $Iscc).Path }
        throw "ISCC.exe not found at $Iscc"
    }
    $candidates = @(
        (Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe'),
        (Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe'),
        (Join-Path $env:ProgramFiles 'Inno Setup 6\ISCC.exe')
    )
    foreach ($path in $candidates) {
        if ($path -and (Test-Path $path)) { return $path }
    }
    $onPath = Get-Command 'ISCC.exe' -ErrorAction SilentlyContinue
    if ($onPath) { return $onPath.Source }
    return $null
}

try {
    if (-not $Exe) { $Exe = Join-Path $RepoRoot 'out\Release\OwpenGram.exe' }
    if (-not (Test-Path $Exe)) { throw "Executable not found: $Exe" }
    $Exe = (Resolve-Path $Exe).Path
    if (-not $OutDir) { $OutDir = Split-Path -Parent $Exe }
    New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
    $OutDir = (Resolve-Path $OutDir).Path

    if ([string]::IsNullOrWhiteSpace($Release)) { $Release = '0' }
    if ($Release -notmatch '^\d+(\.\d+)?$') { throw "Release must be N or N.M (got '$Release')" }
    # Windows wants a numeric version (Apps & features, file properties):
    # O11 -> 11.0, O11.1 -> 11.1. The label is what people read.
    $version = if ($Release.Contains('.')) { $Release } else { "$Release.0" }
    $label = if ($Release -eq '0') { 'dev' } else { "O$Release" }

    $compiler = Find-Iscc
    if (-not $compiler) {
        throw 'Inno Setup 6 (ISCC.exe) not found. Install it per user: innosetup-6.x.exe /VERYSILENT /CURRENTUSER /NOICONS, or set OWPENGRAM_ISCC.'
    }

    Write-Host "Inno Setup: $compiler" -ForegroundColor DarkGray
    Write-Host "Packing $Exe as $label ($version)" -ForegroundColor DarkGray
    & $compiler '/Qp' "/DExePath=$Exe" "/DMyAppVersion=$version" "/DMyAppLabel=$label" `
        "/DOutputDir=$OutDir" "/DOutputName=$OutputName" $IssFile
    if ($LASTEXITCODE -ne 0) { throw "ISCC failed (exit $LASTEXITCODE)" }

    $setup = Join-Path $OutDir "$OutputName.exe"
    if (-not (Test-Path $setup)) { throw "ISCC finished but $setup is missing" }
    $size = [math]::Round((Get-Item $setup).Length / 1MB, 1)
    $hash = (Get-FileHash -Algorithm SHA256 $setup).Hash.ToLower()
    Write-Host "[OK] Installer: $setup ($size MB, sha256 $hash)" -ForegroundColor Green
    exit 0
}
catch {
    Write-Host "[X] $($_.Exception.Message)" -ForegroundColor Red
    exit 1
}
