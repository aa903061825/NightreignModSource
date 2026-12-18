param(
 [Parameter(Mandatory)][string]$Dotnet,
 [Parameter(Mandatory)][string]$ToolDll,
 [Parameter(Mandatory)][string]$FixtureDll,
 [Parameter(Mandatory)][string]$EvidenceRoot
)
$ErrorActionPreference='Stop'
if(Test-Path -LiteralPath $EvidenceRoot){throw 'Use a fresh evidence directory'}
[void][IO.Directory]::CreateDirectory($EvidenceRoot)
function RunTool([string[]]$Arguments) {
 & $Dotnet $ToolDll @Arguments
 if($LASTEXITCODE-ne0){throw "Tool exit $LASTEXITCODE"}
}
function Fixture([string[]]$Arguments) {
 & $Dotnet $FixtureDll @Arguments
 if($LASTEXITCODE-ne0){throw "Fixture exit $LASTEXITCODE"}
}
$source=Join-Path $EvidenceRoot 'source.bnd'
Fixture @('create-aliased',$source)
Fixture @('inspect',$source,(Join-Path $EvidenceRoot 'before.json'))
Fixture @('assert-aliased',$source,'true')
$before=Get-Content -LiteralPath (Join-Path $EvidenceRoot 'before.json') -Raw|ConvertFrom-Json
$payload=Join-Path $EvidenceRoot 'replacement.bin'
[IO.File]::WriteAllBytes($payload,[byte[]]@(200,201,202,203,204))
$hash=(Get-FileHash -LiteralPath $payload -Algorithm SHA256).Hash
foreach($case in @('none','change.bin','a.bin')) {
 $stem=$case.Replace('.','-');$manifest=Join-Path $EvidenceRoot "$stem.json"
 $entries=@(if($case-ne'none'){@{SourcePath=$payload;FullName=$case;ExpectedSourceSha256=$hash;ReplaceExisting=$true}})
 [IO.File]::WriteAllText($manifest,(@{PreserveMemberOrder=$true;Entries=$entries}|ConvertTo-Json -Depth 5),[Text.UTF8Encoding]::new($false))
 $output=Join-Path $EvidenceRoot "$stem.bnd";$report=Join-Path $EvidenceRoot "$stem-report.json"
 RunTool @('upsertmembers',$source,$manifest,$output,$report)
 Fixture @('inspect',$output,(Join-Path $EvidenceRoot "$stem-after.json"))
 Fixture @('assert-aliased',$output,([string]($case-ne'a.bin')).ToLowerInvariant())
 $after=Get-Content -LiteralPath (Join-Path $EvidenceRoot "$stem-after.json") -Raw|ConvertFrom-Json
 if($before.Count-ne$after.Count){throw 'Member count changed'}
 for($i=0;$i-lt$before.Count;$i++) {
  $a=$before[$i];$b=$after[$i]
  foreach($key in @('ID','Name','Flags','Compression')){if($a.$key-cne$b.$key){throw "Changed $key at $i"}}
  if($a.Name-ceq$case){if($b.Sha256-cne$hash-or$b.Length-ne5){throw 'Replacement data mismatch'}}
  elseif($a.Sha256-cne$b.Sha256-or$a.Length-ne$b.Length){throw "Unowned member changed: $($a.Name)"}
 }
 $proof=Get-Content -LiteralPath $report -Raw|ConvertFrom-Json
 if($proof.StorageLayout.Mode-cne'PRESERVED_ALIASED_PLAIN_REGIONS'-or!$proof.Output.CompleteMemberReadbackVerified){throw 'Missing storage/readback proof'}
}
Write-Output 'PASS: aliased no-op, disjoint replacement and overlapping replacement preserve all expected payloads and ranges'
