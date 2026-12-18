[CmdletBinding()]
param([string]$BuildDirectory=(Join-Path $PSScriptRoot '../build'))
$ErrorActionPreference='Stop'
$bin=(Resolve-Path -LiteralPath $BuildDirectory).Path
$out=Join-Path $bin ('overlay-'+[guid]::NewGuid().ToString('N'))
[void][IO.Directory]::CreateDirectory($out)
& py -3 "$PSScriptRoot\isolated_host.py" $bin $out
if ($LASTEXITCODE) { throw "Overlay host failed ($LASTEXITCODE). See $out" }
$report=Get-Content -LiteralPath "$out\actual-dll-dx12-host.json" -Raw | ConvertFrom-Json
if ($report.fail -ne 0 -or $report.actualDllDraws -le 20) { throw 'Actual DLL isolated overlay checks failed.' }
if (@(Get-ChildItem -LiteralPath $out -Filter 'dll-*.png').Count -ne 8) { throw 'Missing GPU readback frames.' }
$report
