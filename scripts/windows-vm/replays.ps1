# Plays the recordings of the GeneralsReplays submodule headless with a build of
# this tree, as .github/workflows/reusable-check-replays.yml does, on installed
# game data. Exit code 0: the game reported no mismatch.
#
#   replays.ps1 -Game GeneralsMD -Preset vc6 [-Data C:\Games\...] [-Jobs 4]
#
# The build's executables are copied beside the game data (their names differ
# from the shipped ones), the recordings and maps to the account's Documents.
param(
    [ValidateSet('Generals', 'GeneralsMD')][string]$Game = 'GeneralsMD',
    [string]$Preset = 'vc6', [string]$Data, [string]$Replay = '*.rep', [int]$Jobs = 4, [int]$Minutes = 15)
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot)
$zh = $Game -eq 'GeneralsMD'
$generals = 'C:\Games\Command and Conquer Generals'
if (-not $Data) { $Data = if ($zh) { 'C:\Games\Command & Conquer Generals - Zero Hour' } else { $generals } }
$exe = if ($zh) { 'generalszh.exe' } else { 'generalsv.exe' }
$sub = if ($zh) { 'GeneralsZH\1.04' } else { 'Generals\1.08' }
$user = Join-Path ([Environment]::GetFolderPath('MyDocuments')) $(if ($zh) { 'Command and Conquer Generals Zero Hour Data' } else { 'Command and Conquer Generals Data' })

$folder = "$root\build\$Preset\$Game"
if (-not (Test-Path "$folder\$exe")) { $folder += '\Release' }
Copy-Item "$folder\$exe" $Data -Force
if (-not $zh -or (Test-Path $generals)) {
    $key = 'HKCU:\SOFTWARE\Electronic Arts\EA Games\Generals' # Zero Hour reads Generals' files too
    New-Item -Force $key | Out-Null
    Set-ItemProperty $key InstallPath "$generals\"
}
foreach ($part in 'Replays', 'Maps') {
    New-Item -ItemType Directory -Force "$user\$part" | Out-Null
    if (Test-Path "$root\GeneralsReplays\$sub\$part") { Copy-Item -Recurse -Force "$root\GeneralsReplays\$sub\$part\*" "$user\$part" }
}
$log = "$env:TEMP\replays-$Game-$Preset"
$process = Start-Process "$Data\$exe" "-jobs $Jobs -headless -replay $Replay" -WorkingDirectory $Data -PassThru -RedirectStandardOutput "$log.out" -RedirectStandardError "$log.err"
$null = $process.Handle # keeps the exit code readable
if (-not $process.WaitForExit($Minutes * 60000)) { & taskkill.exe /T /F /PID $process.Id | Out-Null; Write-Output "no end after $Minutes minutes"; exit 124 }
Get-Content "$log.out", "$log.err"
Write-Output "$Game $Preset exit code $($process.ExitCode)"
exit $process.ExitCode
