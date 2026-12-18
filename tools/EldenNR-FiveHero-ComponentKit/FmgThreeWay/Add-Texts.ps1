param([Parameter(Mandatory=$true)][string]$Config,[Parameter(Mandatory=$true)][string]$Report,[string]$RuntimePath)
$ErrorActionPreference='Stop'
$c=Get-Content -LiteralPath $Config -Raw | ConvertFrom-Json
$runtime=if([string]::IsNullOrWhiteSpace($RuntimePath)){
 [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../EldenNR-MapEnemyPlacementTool/bin/Release/net10.0'))
}else{[IO.Path]::GetFullPath($RuntimePath)}
Add-Type -Path (Join-Path $runtime 'Andre.SoulsFormats.dll')
[Environment]::CurrentDirectory=$runtime
if((Test-Path -LiteralPath $c.output) -or $c.source -eq $c.output){throw 'Need a new output.'}
if((Get-FileHash -LiteralPath $c.source -Algorithm SHA256).Hash -ne $c.expectedSourceSha256){throw 'Source hash mismatch.'}
$b=[SoulsFormats.BND4]::Read([string]$c.source)
$file=@($b.Files | Where-Object ID -eq $c.memberId)
if($file.Count -ne 1){throw 'Member must be unique.'}
$f=[SoulsFormats.FMG]::Read($file[0].Bytes.ToArray())
$before=$f.Write()
foreach($e in $c.entries){
 if(@($f.Entries | Where-Object ID -eq $e.id).Count){throw 'Row collision.'}
 $f.Entries.Add([SoulsFormats.FMG+Entry]::new($f,[int]$e.id,[string]$e.text))
}
$file[0].Bytes=$f.Write()
New-Item -ItemType Directory -Path (Split-Path -Parent $c.output) -Force | Out-Null
$b.Write([string]$c.output)
$r=[SoulsFormats.BND4]::Read([string]$c.output)
$read=[SoulsFormats.FMG]::Read(@($r.Files | Where-Object ID -eq $c.memberId)[0].Bytes.ToArray())
foreach($e in $c.entries){
 $row=@($read.Entries | Where-Object ID -eq $e.id)
 if($row.Count -ne 1 -or $row[0].Text -cne $e.text){throw 'Text readback mismatch.'}
 $read.Entries.Remove($row[0]) | Out-Null
}
if([Convert]::ToHexString($before) -ne [Convert]::ToHexString($read.Write())){throw 'Existing FMG rows changed.'}
foreach($orig in $b.Files){
 if($orig.ID -eq $c.memberId){continue}
 $actual=@($r.Files | Where-Object ID -eq $orig.ID)[0]
 if([Convert]::ToHexString($orig.Bytes.ToArray()) -ne [Convert]::ToHexString($actual.Bytes.ToArray())){throw 'Other binder member changed.'}
}
@{status='PASS';addedRows=@($c.entries.id);existingRowsPreserved=$true;otherMembersPreserved=$true} | ConvertTo-Json | Set-Content -LiteralPath $Report -Encoding utf8
