# Runs a dev script in ArmorPaint without a window and restores the user's config afterwards.
# Exports write base color only, dev/test.c also reads other channels and needs -Preset generic.
# Exit 0 only when the script printed [done] and no FAIL or error: line.
# Usage, from paint: .\assets\plugins\dev\run.ps1 -Script assets\plugins\dev\test_generators.c [-Mesh file.obj] [-Timeout 120] [-Preset generic]
param([Parameter(Mandatory)][string]$Script, [string]$Mesh, [int]$Timeout = 120, [string]$Preset = 'base_color')
$ErrorActionPreference = 'Stop'

$out    = (Resolve-Path "$PSScriptRoot\..\..\..\build\out").Path
$test   = Join-Path $out 'test_out'
$config = Join-Path ([Environment]::GetFolderPath('UserProfile')) 'Saved Games\ArmorPaint\config.json'
$log    = Join-Path $test 'run.log'
$Script = (Resolve-Path $Script).Path
if (Test-Path $test) { Remove-Item $test -Recurse -Force }
New-Item -ItemType Directory $test | Out-Null

$list = @()
if ($Mesh) { $list += (Resolve-Path $Mesh).Path }
$list += '--background', '--export-textures', 'png', $Preset, $test, '--script', $Script # The export loads the preset export_texture_run needs
$quoted = $list | ForEach-Object { "`"$_`"" }

$backup = if (Test-Path $config) { [IO.File]::ReadAllBytes($config) } else { $null }
$timed_out = $false
try {
	$p = Start-Process "$out\ArmorPaint.exe" -ArgumentList $quoted -WorkingDirectory $out -PassThru -WindowStyle Hidden -RedirectStandardOutput $log -RedirectStandardError "$log.err"
	if (-not $p.WaitForExit($Timeout * 1000)) {
		$timed_out = $true
		$p.Kill()
		$p.WaitForExit()
	}
}
finally {
	if ($null -ne $backup) { [IO.File]::WriteAllBytes($config, $backup) }
}

$text = "$(Get-Content $log -Raw)$(Get-Content "$log.err" -Raw)"
Write-Output $text.TrimEnd()
if ($timed_out) { Write-Output "TIMEOUT after $Timeout s"; exit 1 }
if ($text -cmatch 'FAIL|error:' -or $text -notmatch '\[done\]') { Write-Output 'RESULT: failed'; exit 1 }
Write-Output 'RESULT: passed'
exit 0
