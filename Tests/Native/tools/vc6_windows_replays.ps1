<#
The VC6 build of this source plays Windows recordings on real Windows: the
comparison of record since batch 54 (docs/handoff.md). Headless, from the
game's own folder, as a player's game would find its data.

  vc6_windows_replays.ps1 -Build DIR -Out DIR -Zh INSTALL -Generals INSTALL
                          [-Only PATTERN] [-Jobs N] [-V4 DIR]

Build     a VC6 build (preset vc6) configured with
          -DRTS_DEBUG_CRC_WORD_DUMP=ON: with RTS_REPLAY_CRC_LOG=1 it prints
          "crc check: frame F computed C recorded R" for every CRC a recording
          holds (Common/CRCWordDump.h). Its GeneralsMD\generalszh.exe and
          Generals\generalsv.exe are copied into the installs.
Zh, Generals  the two games' folders (retail data).
V4        a folder with Maps\ and Replays\ for the three Zero Hour maps in
          Generals (Tests/Native/retail_v4_maps.py makes the maps,
          Tests/Native/Data/generals_v4_*.rep are the recordings).
Out       one GAME-NAME.rep.log per recording; tools/vc6_replays_check.py
          judges them, tools/replay_check_pins.py writes the pins from them.
Only      recordings by name (*Golden*), Jobs at once (default 6).

The recordings and maps of the GeneralsReplays submodule beside this script's
tree are copied into the account's user data folders (Documents\Command and
Conquer Generals ... Data). -ignoreReplaySyncErrors: a recording that parts is
played on, so that every check is logged. An hour's game takes a minute or two.
#>
param(
	[Parameter(Mandatory)][string]$Build, [Parameter(Mandatory)][string]$Out,
	[Parameter(Mandatory)][string]$Zh, [Parameter(Mandatory)][string]$Generals,
	[string]$Only = '*', [int]$Jobs = 6, [string]$V4 = ''
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot\..\..\..").Path
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path
$env:RTS_REPLAY_CRC_LOG = '1'
$docs = [Environment]::GetFolderPath('MyDocuments')
$games = @(
	@{ n = 'zh'; dir = $Zh; exe = 'generalszh.exe'; from = "$Build\GeneralsMD\generalszh.exe"; sub = 'GeneralsZH\1.04'; user = "$docs\Command and Conquer Generals Zero Hour Data" },
	@{ n = 'generals'; dir = $Generals; exe = 'generalsv.exe'; from = "$Build\Generals\generalsv.exe"; sub = 'Generals\1.08'; user = "$docs\Command and Conquer Generals Data" }
)
$list = @()
foreach ($g in $games) {
	Copy-Item -Force $g.from "$($g.dir)\$($g.exe)"
	$sources = @("$root\GeneralsReplays\$($g.sub)")
	if ($V4 -and $g.n -eq 'generals') { $sources += $V4 }
	foreach ($s in $sources) {
		foreach ($p in 'Replays', 'Maps') {
			New-Item -ItemType Directory -Force "$($g.user)\$p" | Out-Null
			if (Test-Path "$s\$p") { Copy-Item -Recurse -Force "$s\$p\*" "$($g.user)\$p" }
		}
		Get-ChildItem "$s\Replays\*.rep" | Where-Object { $_.Name -like $Only } | ForEach-Object { $list += @{ g = $g; f = $_.Name; size = $_.Length } }
	}
}
$runs = @()
foreach ($i in ($list | Sort-Object { -$_.size })) {
	while (@($runs | Where-Object { -not $_.p.HasExited }).Count -ge $Jobs) { Start-Sleep -Milliseconds 300 }
	$log = "$Out\$($i.g.n)-$($i.f)"
	$p = Start-Process "$($i.g.dir)\$($i.g.exe)" "-headless -replay `"$($i.f)`" -ignoreReplaySyncErrors" -WorkingDirectory $i.g.dir -PassThru `
		-RedirectStandardOutput "$log.log" -RedirectStandardError "$log.err"
	$null = $p.Handle # (or ExitCode is lost)
	$runs += @{ p = $p; name = "$($i.g.n)-$($i.f)"; start = Get-Date }
}
$failed = 0
foreach ($r in $runs) {
	$r.p.WaitForExit()
	if ($r.p.ExitCode -ne 0) { $failed++ }
	"exit $($r.p.ExitCode), $([int]($r.p.ExitTime - $r.start).TotalSeconds) s: $($r.name)"
}
"$($runs.Count) recording(s) played, $failed with another exit code than 0; logs in $Out"
exit [int]($failed -ne 0 -or $runs.Count -eq 0)
