param(
 [Parameter(Mandatory)][string]$Dotnet,
 [Parameter(Mandatory)][string]$ToolDll,
 [string]$SourceBinder,
 [Parameter(Mandatory)][string]$FixtureDll,
 [Parameter(Mandatory)][string]$EvidenceRoot
)
$ErrorActionPreference='Stop'
$env:DOTNET_ROLL_FORWARD='Major'
New-Item $EvidenceRoot -ItemType Directory -Force | Out-Null
function Run([string[]]$Arguments) {
 $a=@($ToolDll)+$Arguments
 $p=Start-Process -FilePath $Dotnet -WorkingDirectory (Split-Path $ToolDll) -ArgumentList ($a|ForEach-Object {'"'+$_+'"'}) -Wait -PassThru -NoNewWindow
 if ($p.ExitCode -ne 0) {throw "Tool failed: $($p.ExitCode)"}
}
function Fixture([string[]]$Arguments) {
 $a=@($FixtureDll)+$Arguments
 $p=Start-Process -FilePath $Dotnet -WorkingDirectory (Split-Path $ToolDll) -ArgumentList ($a|ForEach-Object {'"'+$_+'"'}) -Wait -PassThru -NoNewWindow
 if ($p.ExitCode -ne 0) {throw "Fixture failed: $($p.ExitCode)"}
}
if(!$SourceBinder){$SourceBinder=Join-Path $EvidenceRoot 'source.bnd';Fixture @('create',$SourceBinder)}
$manifest=Join-Path $EvidenceRoot 'no-op.json'
[IO.File]::WriteAllText($manifest,'{"PreserveMemberOrder":true,"Entries":[]}',[Text.UTF8Encoding]::new($false))
$output=Join-Path $EvidenceRoot 'preserved.bnd.dcx'
if(Test-Path $output){throw 'Use a new evidence directory'}
Fixture @('inspect',$SourceBinder,(Join-Path $EvidenceRoot 'before.json'))
Run @('upsertmembers',$SourceBinder,$manifest,$output,(Join-Path $EvidenceRoot 'upsert.json'))
Fixture @('inspect',$output,(Join-Path $EvidenceRoot 'after.json'))
$before=Get-Content (Join-Path $EvidenceRoot 'before.json') -Raw -Encoding UTF8|ConvertFrom-Json
$after=Get-Content (Join-Path $EvidenceRoot 'after.json') -Raw -Encoding UTF8|ConvertFrom-Json
if($before.Count -ne $after.Count){throw 'Member count changed'}
for($i=0;$i -lt $before.Count;$i++) {
 $a=$before[$i]|ConvertTo-Json -Compress
 $b=$after[$i]|ConvertTo-Json -Compress
 if($a -cne $b){throw "Member sequence or metadata changed at index $i : $a -> $b"}
}
Write-Output "PASS: $($before.Count) members retain order, IDs, flags, names, compression and payload"
