# Copies the community engine's executables into the retail installs found
# (the game data packages first, then the registry and Steam's default
# library; they sit beside the game's own files, as the project's releases are used),
# and adds Start menu shortcuts. Nothing of the game itself is replaced: the
# executables have their own names (generalszh.exe, generalsv.exe).
#
# Package parameters (choco install generalsgamecode --params "'/ZHDir:D:\Games\ZH'"):
#   /ZHDir:<folder>        the Zero Hour install
#   /GeneralsDir:<folder>  the Generals install
$ErrorActionPreference = 'Stop'
$toolsDir = Split-Path -Parent $MyInvocation.MyCommand.Definition
$files = Join-Path $toolsDir 'files'
$pp = Get-PackageParameters

function Find-Install([string]$param, [string]$dataPkg, [string[]]$regKeys, [string]$steamDir) {
  if ($param) { return $param }
  # The game data package (private repository), installed portable in its lib folder.
  $p = Join-Path $env:ChocolateyInstall "lib\$dataPkg\tools\game"
  if (Test-Path (Join-Path $p 'Data')) { return $p }
  foreach ($k in $regKeys) {
    foreach ($root in 'HKLM:\SOFTWARE\WOW6432Node', 'HKLM:\SOFTWARE') {
      $p = (Get-ItemProperty -Path "$root\$k" -Name InstallPath -ErrorAction SilentlyContinue).InstallPath
      if ($p -and (Test-Path (Join-Path $p 'Data'))) { return $p }
    }
  }
  $steam = (Get-ItemProperty -Path 'HKLM:\SOFTWARE\WOW6432Node\Valve\Steam' -Name InstallPath -ErrorAction SilentlyContinue).InstallPath
  if ($steam) {
    $p = Join-Path $steam "steamapps\common\$steamDir"
    if (Test-Path (Join-Path $p 'Data')) { return $p }
  }
  return $null
}

$games = @(
  @{ Exe = 'generalszh.exe'; Title = 'Generals Zero Hour (community build)'; Dir = (Find-Install $pp['ZHDir'] 'generalsgamecode-data-zh' @('Electronic Arts\EA Games\Command and Conquer Generals Zero Hour') 'Command & Conquer Generals - Zero Hour') },
  @{ Exe = 'generalsv.exe';  Title = 'Generals (community build)';           Dir = (Find-Install $pp['GeneralsDir'] 'generalsgamecode-data-generals' @('Electronic Arts\EA Games\Generals') 'Command and Conquer Generals') }
)

$record = Join-Path $env:ChocolateyPackageFolder 'installed-files.txt'
$installed = @()
foreach ($g in $games) {
  $src = Join-Path $files $g.Exe
  if (-not (Test-Path $src)) { continue }
  if (-not $g.Dir) {
    Write-Warning "$($g.Exe): no install found; pass the folder as a package parameter (see the package description). Skipped."
    continue
  }
  # The executable and any DLLs it was packaged with.
  foreach ($f in @($src) + @(Get-ChildItem $files -Filter '*.dll' | ForEach-Object FullName)) {
    $dst = Join-Path $g.Dir (Split-Path -Leaf $f)
    Copy-Item $f $dst -Force
    $installed += $dst
  }
  $lnk = Join-Path ([Environment]::GetFolderPath('CommonPrograms')) "$($g.Title).lnk"
  Install-ChocolateyShortcut -ShortcutFilePath $lnk -TargetPath (Join-Path $g.Dir $g.Exe) -WorkingDirectory $g.Dir
  $installed += $lnk
  Write-Host "$($g.Exe) installed into $($g.Dir)"
}
if ($installed.Count -eq 0) { throw 'No game install found: nothing installed (see the package parameters).' }
$installed | Sort-Object -Unique | Set-Content -Path $record -Encoding UTF8
