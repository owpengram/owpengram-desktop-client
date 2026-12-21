#Requires -Version 5.1
param(
    [string]$ServerHost,
    [int]$ServerPort = 0,
    # Release is the default: Debug builds run 5-15x slower (no optimization,
    # MSVC debug iterators, assertions) and feel laggy when opening chats etc.
    [ValidateSet('Release', 'Debug')]
    [string]$Configuration = 'Release',
    # Don't start the live LAN build page (http://<this-pc>:8090). The full
    # log is still written to logs\build-windows.log.
    [switch]$NoMonitor,
    # Skip packing OwpenGram-setup-x64.exe after a Release build.
    [switch]$NoInstaller
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$RepoRoot = (Resolve-Path (Join-Path $ScriptDir '..')).Path
$TelegramDir = Join-Path $RepoRoot 'Telegram'
$DcOptionsFile = Join-Path $RepoRoot 'Telegram\SourceFiles\mtproto\mtproto_dc_options.cpp'
$OfficialServerFile = Join-Path $RepoRoot 'Telegram\SourceFiles\owpengram\owpengram_servers.cpp'
$SolutionPath = Join-Path $RepoRoot 'out\Telegram.sln'
$LibrariesRoot = (Resolve-Path (Join-Path $RepoRoot '..')).Path
$LibrariesMarker = Join-Path $LibrariesRoot 'Libraries\win64\local'
$PrepareStampFile = Join-Path $LibrariesRoot 'Libraries\win64\owpengram-prepare.stamp'

$TestApiId = '17349'
$TestApiHash = '344583e45741c457fe1862106095a5eb'

$script:VcVars = $null

function Get-ApiCredentials {
    $candidates = @(
        (Join-Path $RepoRoot 'api_credentials.local.ps1'),
        (Join-Path (Split-Path $RepoRoot -Parent) 'api_credentials.local.ps1')
    )
    foreach ($file in $candidates) {
        if (-not (Test-Path $file)) { continue }
        . $file
        if ([string]::IsNullOrWhiteSpace($TDESKTOP_API_ID) -or [string]::IsNullOrWhiteSpace($TDESKTOP_API_HASH)) {
            throw "$file must set `$TDESKTOP_API_ID and `$TDESKTOP_API_HASH"
        }
        return @{
            Id = $TDESKTOP_API_ID.Trim()
            Hash = $TDESKTOP_API_HASH.Trim()
            Source = (Split-Path $file -Leaf)
        }
    }

    Write-Host '[WARN] api_credentials.local.ps1 not found — using TEST credentials.' -ForegroundColor Yellow
    Write-Host '       Copy api_credentials.local.ps1.example and add your api_id/api_hash for Telegram login.' -ForegroundColor Yellow
    return @{
        Id = $TestApiId
        Hash = $TestApiHash
        Source = 'test defaults'
    }
}

# Whole-build log (logs\build-windows.log) + live LAN progress page, the same
# tools/build-monitor/build_monitor.py the Linux and macOS scripts use. The
# page reads only this log; 32-hex tokens (the API hash) are masked here
# already, before they reach the file.
$BuildLog = Join-Path $RepoRoot 'logs\build-windows.log'
$BuildPidFile = Join-Path $RepoRoot 'logs\build-windows.pid'
$MonitorPidFile = Join-Path $RepoRoot 'logs\build-monitor.pid'
$script:BuildLogWriter = $null

function Write-BuildLog([string]$Line) {
    if ($script:BuildLogWriter) {
        $script:BuildLogWriter.WriteLine(($Line -replace '\b[0-9a-fA-F]{32}\b', '***'))
    }
}

function Open-BuildLog {
    New-Item -ItemType Directory -Force -Path (Split-Path $BuildLog) | Out-Null
    $stream = [System.IO.File]::Open($BuildLog, 'Create', 'Write', 'ReadWrite')
    $script:BuildLogWriter = New-Object System.IO.StreamWriter($stream, (New-Object System.Text.UTF8Encoding $false))
    $script:BuildLogWriter.AutoFlush = $true
    Set-Content -Path $BuildPidFile -Value $PID -Encoding ASCII
    Write-BuildLog "START $(Get-Date)"
    Write-Host "Build log: $BuildLog" -ForegroundColor DarkGray
}

function Close-BuildLog([int]$Code) {
    Write-BuildLog "EXIT $Code $(Get-Date)"
    if ($script:BuildLogWriter) { $script:BuildLogWriter.Dispose(); $script:BuildLogWriter = $null }
}

function Start-BuildMonitor([string]$Subtitle) {
    if ($NoMonitor -or $env:OWPENGRAM_BUILD_MONITOR -eq '0') { return }
    $python = Get-Command python -ErrorAction SilentlyContinue
    if (-not $python) {
        Write-Host '[WARN] python not found - live build page disabled.' -ForegroundColor Yellow
        return
    }
    # One page per checkout: replace the one an earlier build left running
    # (only if that pid really is a python process - pids get reused).
    if (Test-Path $MonitorPidFile) {
        $old = Get-Process -Id ([int](Get-Content $MonitorPidFile -Raw).Trim()) -ErrorAction SilentlyContinue
        if ($old -and $old.ProcessName -like 'python*') { Stop-Process -Id $old.Id -Force; Start-Sleep -Seconds 1 }
    }
    $port = if ($env:OWPENGRAM_BUILD_MONITOR_PORT) { $env:OWPENGRAM_BUILD_MONITOR_PORT } else { '8090' }
    $monitorScript = Join-Path $RepoRoot 'tools\build-monitor\build_monitor.py'
    $arguments = @("`"$monitorScript`"", '--log', "`"$BuildLog`"", '--pid-file', "`"$BuildPidFile`"",
        '--port', $port, '--title', '"OwpenGram - Windows build"', '--subtitle', "`"$Subtitle`"")
    # Hidden window of its own: it outlives this console, so the page keeps
    # showing the result (or the error) after the build ends.
    $monitor = Start-Process -FilePath $python.Source -ArgumentList $arguments -WindowStyle Hidden -PassThru
    Set-Content -Path $MonitorPidFile -Value $monitor.Id -Encoding ASCII
    Start-Sleep -Seconds 1
    if ($monitor.HasExited) {
        Write-Host "[WARN] Live build page did not start (port $port busy?)." -ForegroundColor Yellow
        return
    }
    $ip = (Get-NetIPConfiguration -ErrorAction SilentlyContinue | Where-Object { $_.IPv4DefaultGateway } |
        Select-Object -First 1 | ForEach-Object { $_.IPv4Address.IPAddress }) | Select-Object -First 1
    if (-not $ip) { $ip = 'localhost' }
    Write-Host "Live build page: http://${ip}:$port  (-NoMonitor to skip; Windows may ask to allow python through the firewall)" -ForegroundColor Cyan
}

function Write-Step([string]$Text) { Write-Host "`n>> $Text" -ForegroundColor Yellow; Write-BuildLog ">> $Text" }
function Write-Ok([string]$Text)   { Write-Host "[OK] $Text" -ForegroundColor Green; Write-BuildLog "[OK] $Text" }
function Write-Err([string]$Text)   { Write-Host "[X] $Text" -ForegroundColor Red; Write-BuildLog "[X] $Text" }

function Read-Line([string]$Prompt, [string]$Default) {
    $suffix = if ([string]::IsNullOrWhiteSpace($Default)) { '' } else { " [$Default]" }
    $value = Read-Host "$Prompt$suffix"
    if ([string]::IsNullOrWhiteSpace($value)) { return $Default }
    return $value.Trim()
}

function Patch-Server([string]$Address, [int]$Port) {
    # The binary is now server-agnostic: kBuiltInDcs keeps the real Telegram data
    # centers and self-hosted servers are chosen at runtime (no rebuild needed to
    # switch). This step only updates the default address of the built-in
    # "owpengram" profile (kOfficialDefaultHost/Port) as a convenience.
    $ip = $Address
    $portNum = $Port

    if (-not (Test-Path $OfficialServerFile)) {
        throw "File not found: $OfficialServerFile"
    }
    $officialContent = Get-Content -Path $OfficialServerFile -Raw -Encoding UTF8
    $hostPattern = '(const auto kOfficialDefaultHost = u")([^"]*)("_q;)'
    $portPattern = '(constexpr auto kOfficialDefaultPort = )(\d+)(;)'
    if (-not ([regex]::IsMatch($officialContent, $hostPattern) -and [regex]::IsMatch($officialContent, $portPattern))) {
        throw 'kOfficialDefaultHost/kOfficialDefaultPort not found in owpengram_servers.cpp'
    }
    $officialContent = [regex]::Replace($officialContent, $hostPattern, { param($m) $m.Groups[1].Value + $ip + $m.Groups[3].Value })
    $officialContent = [regex]::Replace($officialContent, $portPattern, "`${1}$portNum`${3}")
    [System.IO.File]::WriteAllText($OfficialServerFile, $officialContent, (New-Object System.Text.UTF8Encoding $false))

    Write-Ok "owpengram default profile set: ${ip}:$portNum (built-in DCs unchanged)"
}

function Find-VcVars {
    if ($env:OWPNG_VCVARS64 -and (Test-Path $env:OWPNG_VCVARS64)) {
        return (Resolve-Path $env:OWPNG_VCVARS64).Path
    }

    $roots = @(
        (Join-Path $env:ProgramFiles 'Microsoft Visual Studio'),
        (Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio')
    )
    $found = @()
    foreach ($root in $roots) {
        if (-not (Test-Path $root)) { continue }
        Get-ChildItem -Path $root -Filter 'vcvars64.bat' -Recurse -ErrorAction SilentlyContinue |
            Where-Object { $_.FullName -match '\\VC\\Auxiliary\\Build\\vcvars64\.bat$' } |
            ForEach-Object { $found += $_.FullName }
    }

    if ($found.Count -eq 0) { return $null }

    $preferred = $found | Where-Object { $_ -match '\\2022\\' } | Select-Object -First 1
    if ($preferred) { return $preferred }
    return ($found | Sort-Object -Descending | Select-Object -First 1)
}

# ffmpeg's prepare script appends ":$PKG_CONFIG_PATH". When the variable is
# empty the trailing ':' stops MSYS from converting the path for the native
# ucrt64 pkg-config, and ffmpeg then fails with "dav1d not found".
function Get-RequestedQtVersion {
    $file = Join-Path $RepoRoot 'Telegram\build\qt_version.py'
    if (-not (Test-Path $file)) { return $null }
    $match = Select-String -Path $file -Pattern "os\.environ\['QT'\]\s*=\s*'([0-9.]+)'" | Select-Object -First 1
    if ($match) { return $match.Matches[0].Groups[1].Value }
    return $null
}

function Get-PrepareStamp {
    $files = @('Telegram\build\prepare\prepare.py', 'Telegram\build\qt_version.py') |
        ForEach-Object { Join-Path $RepoRoot $_ } |
        Where-Object { Test-Path $_ }
    return (($files | ForEach-Object { (Get-FileHash -Algorithm SHA256 $_).Hash }) -join ';')
}

function Get-PrepareEnvPrefix {
    $pc = Join-Path (Split-Path $RepoRoot -Parent) 'Libraries\win64\local\lib\pkgconfig'
    $posix = '/' + $pc.Substring(0, 1).ToLower() + $pc.Substring(2).Replace('\', '/')
    return "set `"PKG_CONFIG_PATH=$posix`" && "
}

function Invoke-Vs([string]$Command, [string]$WorkingDirectory, [string]$Label) {
    if (-not $script:VcVars) { throw 'vcvars64 not resolved' }

    $logDir = Join-Path $RepoRoot 'logs'
    New-Item -ItemType Directory -Force -Path $logDir | Out-Null
    $logFile = Join-Path $logDir ("{0}-{1}.log" -f $Label, (Get-Date -Format 'yyyyMMdd-HHmmss'))

    $escapedWd = $WorkingDirectory.Replace('"', '""')
    $escapedLog = $logFile.Replace('"', '""')
    $full = "call `"$($script:VcVars)`" >nul 2>&1 && cd /d `"$escapedWd`" && $Command >> `"$escapedLog`" 2>&1"

    Write-Host "cmd: $Command" -ForegroundColor DarkGray
    Write-Host "log: $logFile" -ForegroundColor DarkGray
    Write-BuildLog "cmd: $Command"

    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = 'cmd.exe'
    $psi.Arguments = "/c `"$full`""
    $psi.WorkingDirectory = $WorkingDirectory
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true

    $process = New-Object System.Diagnostics.Process
    $process.StartInfo = $psi
    $null = $process.Start()

    $offset = 0L
    $lastBeat = [datetime]::UtcNow
    while (-not $process.HasExited) {
        if (Test-Path $logFile) {
            $stream = [System.IO.File]::Open($logFile, 'Open', 'Read', 'ReadWrite')
            try {
                $stream.Seek($offset, 'Begin') | Out-Null
                $reader = New-Object System.IO.StreamReader($stream, [System.Text.Encoding]::UTF8)
                while (-not $reader.EndOfStream) {
                    $line = $reader.ReadLine()
                    if (-not [string]::IsNullOrWhiteSpace($line)) { Write-Host $line; Write-BuildLog $line }
                }
                $offset = $stream.Position
            }
            finally { $stream.Dispose() }
        }
        if (([datetime]::UtcNow - $lastBeat).TotalSeconds -ge 30) {
            $lastBeat = [datetime]::UtcNow
            Write-Host "[$(Get-Date -Format 'HH:mm:ss')] $Label - still running..." -ForegroundColor Cyan
        }
        Start-Sleep -Milliseconds 500
    }

    if ($process.ExitCode -ne 0) {
        throw "Failed: $Command (exit $($process.ExitCode)). Log: $logFile"
    }
    Write-Ok "Finished: $Label"
}

try {
    Write-Host ''
    Write-Host 'OwpenGram Desktop build' -ForegroundColor Cyan
    Write-Host "Repo: $RepoRoot"
    Write-Host 'Tip: run build-desktop.cmd from cmd or PowerShell (not Git Bash).' -ForegroundColor DarkGray
    Write-Host ''

    # Choose build type at startup (unless passed explicitly via -Configuration).
    # Release is recommended for everyday use; Debug is much slower but has
    # verbose logging/assertions for hunting bugs.
    if (-not $PSBoundParameters.ContainsKey('Configuration')) {
        # Use a plain variable for the loop: assigning $null/'' to $Configuration
        # would trip its [ValidateSet] attribute (it re-validates on assignment).
        $chosen = $null
        do {
            $answer = (Read-Line 'Build type: [R]elease or [D]ebug' 'R').Trim().ToLower()
            if ($answer -eq 'r' -or $answer -eq 'release') {
                $chosen = 'Release'
            } elseif ($answer -eq 'd' -or $answer -eq 'debug') {
                $chosen = 'Debug'
            } else {
                Write-Host '  Please enter R or D.' -ForegroundColor Yellow
            }
        } while (-not $chosen)
        $Configuration = $chosen
    }
    Write-Ok "Build type: $Configuration"

    # OWPENGRAM_BUILD is the release number this build ships under -- the N in
    # tag "ON", compared against GitHub release tags by the client's own
    # updater (see docs/updates.md) and shown in the About box next to the
    # version. Skip the prompt when it's already set in the environment, so
    # `$env:OWPENGRAM_BUILD = "8"; .uild-windows.bat` still works untouched
    # for scripted use.
    if ($env:OWPENGRAM_BUILD) {
        $OwpengramBuild = $env:OWPENGRAM_BUILD
    } else {
        $OwpengramBuild = $null
        do {
            $answer = (Read-Line 'Release for this build (N or N.M as in tag ON / ON.M, e.g. 10 or 10.1; blank = local dev build, no self-update)' '0').Trim()
            if ($answer -match '^\d+(\.\d+)?$') {
                $OwpengramBuild = $answer
            } else {
                Write-Host '  Enter N or N.M (for example 10 or 10.1), or leave blank for a local dev build.' -ForegroundColor Yellow
            }
        } while ($null -eq $OwpengramBuild)
    }
    if ($OwpengramBuild -eq '0') {
        Write-Ok 'Release number: 0 (local dev build -- self-update stays off)'
    } else {
        Write-Ok "Release number: $OwpengramBuild (must match tag O$OwpengramBuild once this is published)"
    }

    Open-BuildLog
    $branch = (& git -C $RepoRoot rev-parse --abbrev-ref HEAD 2>$null)
    Start-BuildMonitor "$env:COMPUTERNAME - branch $branch - $Configuration - release $OwpengramBuild"

    # Servers are now chosen at runtime, so no address/port input is needed.
    # Patching the owpengram default profile is optional: it only runs when both
    # -ServerHost and -ServerPort are passed explicitly.
    if (-not [string]::IsNullOrWhiteSpace($ServerHost) -and $ServerPort -gt 0) {
        Write-Step "Set owpengram default profile -> ${ServerHost}:$ServerPort (optional)"
        Patch-Server -Address $ServerHost -Port $ServerPort
    } else {
        Write-Ok 'Server is selected at runtime; skipping default-profile patch.'
    }

    Write-Step 'Check tools'
    foreach ($tool in @('git', 'python')) {
        if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
            throw "Missing in PATH: $tool"
        }
    }
    $script:VcVars = Find-VcVars
    if (-not $script:VcVars) {
        throw 'vcvars64.bat not found. Install VS 2022 with C++ build tools, or set OWPNG_VCVARS64.'
    }
    Write-Ok "VS: $script:VcVars"

    Write-Step 'Git submodules'
    Push-Location $RepoRoot
    try {
        $env:GIT_TERMINAL_PROMPT = '0'
        & git -c advice.detachedHead=false submodule update --init --recursive --quiet
        if ($LASTEXITCODE -ne 0) { throw "git submodule failed ($LASTEXITCODE)" }
    }
    finally { Pop-Location }
    Write-Ok 'Submodules OK'

    # prepare is incremental (cache_keys per library), so it is re-run whenever
    # an upstream merge changes prepare.py / qt_version.py or the requested Qt
    # is not built yet; otherwise it is skipped as before.
    $qtVersion = Get-RequestedQtVersion
    $qtDir = if ($qtVersion) { Join-Path $LibrariesRoot "Libraries\win64\Qt-$qtVersion" } else { $null }
    $prepareStamp = Get-PrepareStamp
    $previousStamp = if (Test-Path $PrepareStampFile) { (Get-Content $PrepareStampFile -Raw).Trim() } else { '' }
    $prepareReason = $null
    if (-not (Test-Path $LibrariesMarker)) { $prepareReason = 'first time, long' }
    elseif ($qtDir -and -not (Test-Path $qtDir)) { $prepareReason = "Qt $qtVersion not built yet, long" }
    elseif ($previousStamp -ne $prepareStamp) { $prepareReason = 'prepare.py changed since the last prepare' }

    if ($prepareReason) {
        Write-Step "Prepare libraries ($prepareReason)"
        # Qt 6, like upstream tdesktop (its Windows default since 7.3.5).
        Invoke-Vs -Command ((Get-PrepareEnvPrefix) + 'Telegram\build\prepare\win.bat silent') -WorkingDirectory $RepoRoot -Label 'prepare'
        Set-Content -Path $PrepareStampFile -Value $prepareStamp -Encoding ascii
    }
    else {
        Write-Ok "Libraries present (Qt $qtVersion), skip prepare"
    }

    # A CMake cache configured against another Qt fails with "Configured Qt
    # version X does not match requested version Y": drop it so configure
    # starts clean (the build tree is rebuilt anyway after a Qt change).
    $cmakeCache = Join-Path $RepoRoot 'out\CMakeCache.txt'
    if ($qtVersion -and (Test-Path $cmakeCache)) {
        $qtDirLine = Select-String -Path $cmakeCache -Pattern '^Qt6_DIR:PATH=(.*)$' | Select-Object -First 1
        if ($qtDirLine -and $qtDirLine.Matches[0].Groups[1].Value -notmatch [regex]::Escape("Qt-$qtVersion")) {
            Remove-Item -Force $cmakeCache
            Remove-Item -Recurse -Force (Join-Path $RepoRoot 'out\CMakeFiles') -ErrorAction SilentlyContinue
            Write-Ok "Dropped CMake cache configured for another Qt (now $qtVersion)"
        }
    }

    Write-Step 'CMake configure'
    $api = Get-ApiCredentials
    Write-Ok "API credentials: $($api.Source) (id $($api.Id))"
    # Embedded debug info (/Z7) instead of a shared .pdb: avoids the mspdbsrv
    # "C1090 PDB API call failed" / "C2471 cannot update program database" crashes
    # on this toolchain. -D overrides cmake_helpers' non-FORCE cache default.
    # .\ prefix so configure.bat resolves even when CWD isn't on the executable
    # search path in this invocation context.
    # DESKTOP_APP_DISABLE_AUTOUPDATE=OFF compiles the update machinery in,
    # which OwpenGram's own GitHub updater needs: UpdaterDisabled() gates the
    # checker, the settings section and the apply step alike. Upstream's own
    # checkers are never started -- see Updater::start() and docs/updates.md.
    # OWPENGRAM_BUILD was resolved above (env var or prompt).
    $configure = ".\configure.bat x64 -D TDESKTOP_API_ID=$($api.Id) -D TDESKTOP_API_HASH=$($api.Hash) -D CMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded -D DESKTOP_APP_DISABLE_AUTOUPDATE=OFF -D OWPENGRAM_BUILD=$OwpengramBuild"
    Invoke-Vs -Command $configure -WorkingDirectory $TelegramDir -Label 'configure'

    Write-Step "MSBuild $Configuration"
    $build = "msbuild `"$SolutionPath`" /t:Telegram /p:Configuration=$Configuration /m /nr:false /v:minimal"
    Invoke-Vs -Command $build -WorkingDirectory $RepoRoot -Label 'build'

    foreach ($name in @('OwpenGram.exe', 'Telegram.exe')) {
        $exe = Join-Path $RepoRoot "out\$Configuration\$name"
        if (Test-Path $exe) {
            Write-Ok "EXE: $exe"
            # The installer (OwpenGram-setup-x64.exe) ships next to the bare
            # exe in every release: a release build without it fails here,
            # a dev build only warns. The exe itself is already built.
            if ($Configuration -eq 'Release' -and -not $NoInstaller) {
                Write-Step 'Windows installer (Inno Setup)'
                & (Join-Path $ScriptDir 'build-windows-installer.ps1') -Exe $exe -Release $OwpengramBuild
                if ($LASTEXITCODE -eq 0) {
                    Write-Ok "Installer: $(Join-Path (Split-Path $exe) 'OwpenGram-setup-x64.exe')"
                } elseif ($OwpengramBuild -ne '0') {
                    throw 'Installer step failed. Fix it and rerun scripts\build-windows-installer.ps1 (the exe is built).'
                } else {
                    Write-Host '[WARN] Installer not built (dev build, continuing).' -ForegroundColor Yellow
                }
            }
            Close-BuildLog 0
            exit 0
        }
    }
    throw "Build finished but EXE not found in out\$Configuration"
}
catch {
    Write-Err $_.Exception.Message
    Close-BuildLog 1
    exit 1
}
