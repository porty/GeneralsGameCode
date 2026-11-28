# Removes exactly the files chocolateyInstall.ps1 copied (its record).
$ErrorActionPreference = 'Stop'
$record = Join-Path $env:ChocolateyPackageFolder 'installed-files.txt'
if (Test-Path $record) {
  Get-Content $record | Where-Object { $_ -and (Test-Path $_) } | ForEach-Object { Remove-Item $_ -Force }
}
