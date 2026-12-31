# Installs what is needed to build and test the Windows game on a fresh Windows 11
# (x64), and T3 Code so that the machine can be linked to another one.
# Run in an elevated PowerShell; safe to run again, finished steps are skipped:
#
#   powershell -ExecutionPolicy Bypass -File setup.ps1
#
# Versions of VC6 and ccache follow .github/workflows/reusable-build-toolchain.yml.
# Not done here, because they need the owner: signing in to Claude Code and Codex,
# linking T3 Code, and the game data (C:\Games, a copy of an installed game).
#
# -T3Peer ADDRESS: T3 Code listens on the local network, and the firewall lets only
# that address in. -T3Version: the version of the machine it will be linked to.
param([string]$Tools = 'C:\dev', [string]$T3Peer, [string]$T3Version)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = 'Tls12'
$failed = @()
New-Item -ItemType Directory -Force $Tools | Out-Null

function Step([string]$name, [scriptblock]$body) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    Write-Output "==> $name"
    try { & $body; Write-Output "    ok: $name ($([int]$clock.Elapsed.TotalSeconds) s)" }
    catch { $script:failed += $name; Write-Output "    FAILED: $name`: $_" }
}

function Update-Path {
    $env:Path = [Environment]::GetEnvironmentVariable('Path', 'Machine') + ';' + [Environment]::GetEnvironmentVariable('Path', 'User')
}

function Get-Verified([string]$url, [string]$sha256, [string]$out) {
    & curl.exe -sSfL --retry 3 -o $out $url
    if ($LASTEXITCODE) { throw "download of $url failed" }
    if ((Get-FileHash $out -Algorithm SHA256).Hash -ne $sha256) { Remove-Item $out; throw "$url has another SHA256" }
}

# Long paths: the build trees nest deeply.
Step 'long paths' {
    New-ItemProperty -Force 'HKLM:\SYSTEM\CurrentControlSet\Control\FileSystem' LongPathsEnabled -Value 1 -PropertyType DWord | Out-Null
}

# winget's per-user registration is missing until the account's first full logon.
Step 'winget' {
    if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
        Add-AppxPackage -RegisterByFamilyName -MainPackage Microsoft.DesktopAppInstaller_8wekyb3d8bbwe
        $env:Path += ";$env:LOCALAPPDATA\Microsoft\WindowsApps"
    }
    & winget --version
    if ($LASTEXITCODE) { throw 'winget does not run' }
    # Nor is its package list there in a session without a desktop (SSH).
    & winget list --exact --id Git.Git --source winget --accept-source-agreements | Out-Null
    if ($LASTEXITCODE -eq -1978335217) {
        & curl.exe -sSfL --retry 3 -o "$env:TEMP\source.msix" https://cdn.winget.microsoft.com/cache/source.msix
        if ($LASTEXITCODE) { throw 'no winget source package' }
        Add-AppxPackage "$env:TEMP\source.msix"
        Remove-Item "$env:TEMP\source.msix"
        & winget search --exact --id Git.Git --source winget --accept-source-agreements | Select-Object -Last 1
        if ($LASTEXITCODE) { throw "winget's source is still unusable ($LASTEXITCODE)" }
    }
}

function Install-Package([string]$id, [string[]]$more) {
    Step $id {
        & winget list --exact --id $id --source winget --accept-source-agreements | Out-Null
        if ($LASTEXITCODE -eq 0) { Write-Output '    already there'; return }
        & winget install --exact --id $id --source winget --silent --disable-interactivity --accept-package-agreements --accept-source-agreements @more |
            Where-Object { $_ -match '\w{4}' -and $_ -notmatch '[KM]B /' }
        if ($LASTEXITCODE) { throw "winget returned $LASTEXITCODE" }
    }
}

foreach ($id in 'Git.Git', 'Kitware.CMake', 'Ninja-build.Ninja', 'Python.Python.3.13', 'OpenJS.NodeJS.LTS',
    '7zip.7zip') { Install-Package $id @() }
Install-Package 'Microsoft.PowerShell' @('--installer-type', 'wix') # the MSIX needs a desktop session

# The compiler of the win32 presets: x86 tools, ATL and MFC, one Windows SDK, vcpkg.
Install-Package 'Microsoft.VisualStudio.2022.BuildTools' @('--override', ('--quiet --wait --norestart --nocache' +
    ' --add Microsoft.VisualStudio.Component.VC.Tools.x86.x64 --add Microsoft.VisualStudio.Component.VC.ATLMFC' +
    ' --add Microsoft.VisualStudio.Component.Windows11SDK.22621 --add Microsoft.VisualStudio.Component.Vcpkg'))

# The compiler of the original game and of the vc6 presets, as CI has it.
Step 'VC6 SP6 (portable)' {
    if (Test-Path C:\VC6\VC6SP6\VC98\BIN\CL.EXE) { Write-Output '    already there'; return }
    $commit = '001c4bafdcf2ef4b474d693acccd35a91e848f40'
    $zip = "$env:TEMP\vc6.zip"
    Get-Verified "https://github.com/itsmattkc/MSVC600/archive/$commit.zip" 'D0EE1F6DCEF7DB3AD703120D9FB4FAD49EBCA28F44372E40550348B1C00CA583' $zip
    New-Item -ItemType Directory -Force C:\VC6 | Out-Null
    & tar.exe -xf $zip -C C:\VC6
    if ($LASTEXITCODE) { throw 'tar failed' }
    Move-Item "C:\VC6\MSVC600-$commit" C:\VC6\VC6SP6
    Remove-Item $zip
}

Step 'ccache' {
    if (Test-Path "$Tools\ccache\ccache.exe") { Write-Output '    already there'; return }
    $package = 'ccache-4.14.2-windows-x86_64'
    Get-Verified "https://github.com/ccache/ccache/releases/download/v4.14.2/$package.zip" '6993ce645e53192cec592ee23186200b574ac4c59097ecde8d9cfd681b47ae84' "$env:TEMP\ccache.zip"
    & tar.exe -xf "$env:TEMP\ccache.zip" -C $Tools
    Move-Item "$Tools\$package" "$Tools\ccache"
    Remove-Item "$env:TEMP\ccache.zip"
}

# vc6.cmd and vs2022.cmd open the compiler's environment: `vc6.cmd cmake --preset vc6`.
Step 'compiler environments' {
    Set-Content -Encoding ascii "$Tools\vc6.cmd" @"
@echo off
setlocal
set "VSCommonDir=C:\VC6\VC6SP6\Common"
set "MSDevDir=C:\VC6\VC6SP6\Common\msdev98"
set "MSVCDir=C:\VC6\VC6SP6\VC98"
set "VcOsDir=WINNT"
set "PATH=%MSDevDir%\BIN;%MSVCDir%\BIN;%VSCommonDir%\TOOLS\WINNT;%VSCommonDir%\TOOLS;$Tools\ccache;%PATH%"
set "INCLUDE=%MSVCDir%\ATL\INCLUDE;%MSVCDir%\INCLUDE;%MSVCDir%\MFC\INCLUDE"
set "LIB=%MSVCDir%\LIB;%MSVCDir%\MFC\LIB"
if "%~1"=="" (cmd /k) else (%*)
"@
    Set-Content -Encoding ascii "$Tools\vs2022.cmd" @"
@echo off
setlocal
call "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" x86 >nul || exit /b 1
set "PATH=$Tools\ccache;%PATH%"
if "%~1"=="" (cmd /k) else (%*)
"@
    $path = [Environment]::GetEnvironmentVariable('Path', 'Machine')
    if (($path -split ';') -notcontains $Tools) { [Environment]::SetEnvironmentVariable('Path', "$path;$Tools", 'Machine') }
    [Environment]::SetEnvironmentVariable('VCPKG_DISABLE_METRICS', '1', 'Machine')
}

# The agents and T3 Code. They are only installed: signing in is the owner's.
foreach ($id in 'Anthropic.ClaudeCode', 'OpenAI.Codex') { Install-Package $id @() }

# The command line version, as a service that runs while the account is signed in
# (a disconnected remote desktop session counts).
Step 'T3 Code' {
    $t3 = "$HOME\.local\bin\t3.cmd"
    if (-not (Test-Path $t3)) {
        $env:T3CODE_VERSION = $T3Version
        & powershell.exe -NoProfile -ExecutionPolicy Bypass -Command 'irm https://t3.codes/install.ps1 | iex'
        if ($LASTEXITCODE) { throw 'its installer failed' }
        $path = [Environment]::GetEnvironmentVariable('Path', 'User')
        [Environment]::SetEnvironmentVariable('Path', "$path;$HOME\.local\bin", 'User')
    }
    $env:USERDOMAIN = $env:COMPUTERNAME # SSH says WORKGROUP, which the task scheduler cannot resolve
    if ($T3Peer) {
        & cmd.exe /c "`"$t3`" up --lan --yes 2>&1"
        if ($LASTEXITCODE) { throw 't3 up failed' }
        # Without this Windows adds rules that block t3.exe when nobody answers its question.
        Set-NetFirewallProfile -All -NotifyOnListen False
        Get-NetFirewallRule -DisplayName 't3.exe' -ErrorAction SilentlyContinue |
            Where-Object { $_.Direction -eq 'Inbound' } | Remove-NetFirewallRule
        Get-NetFirewallRule -DisplayName 'T3 Code (peer)' -ErrorAction SilentlyContinue | Remove-NetFirewallRule
        New-NetFirewallRule -DisplayName 'T3 Code (peer)' -Direction Inbound -Action Allow -Protocol TCP -LocalPort 3773 -RemoteAddress $T3Peer | Out-Null
    } else {
        & cmd.exe /c "`"$t3`" service install 2>&1"
        if ($LASTEXITCODE) { throw 't3 service install failed' }
    }
}

Update-Path
Write-Output '==> Versions'
foreach ($line in 'git --version', 'cmake --version', 'ninja --version', 'python --version', 'node --version', 'pwsh --version', 'claude --version', 'codex --version', 't3 --version') {
    $name, $argument = $line -split ' '
    $found = Get-Command $name -ErrorAction SilentlyContinue
    Write-Output ("    {0,-8} {1}" -f $name, $(if ($found) { & cmd.exe /c "$line 2>&1" | Select-Object -First 1 } else { 'not on PATH' }))
}
if ($failed) { Write-Output "FAILED: $($failed -join ', ')"; exit 1 }
Write-Output 'SETUP_DONE'
