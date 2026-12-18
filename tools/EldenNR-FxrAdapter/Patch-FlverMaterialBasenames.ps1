param([Parameter(Mandatory=$true)][string]$ConfigPath,[Parameter(Mandatory=$true)][string]$ReportPath)
$ErrorActionPreference='Stop'
$c=Get-Content -LiteralPath $ConfigPath -Raw -Encoding UTF8|ConvertFrom-Json
foreach($key in $c.PSObject.Properties.Name){if($key-notin@('schema','projectRoot','source','expectedSourceSha256','output')){throw "Unknown field $key"}}
if($c.schema-cne'EldenNR.FlverMaterialBasenames.v1'){throw 'Unsupported policy'}
if([IO.Path]::GetFullPath($c.source)-ceq[IO.Path]::GetFullPath($c.output)){throw 'In-place patch forbidden'}
if((Test-Path -LiteralPath $c.output)-or(Test-Path -LiteralPath $ReportPath)){throw 'Output/report already exists'}
$request=@{projectRoot=$c.projectRoot};. (Join-Path $c.projectRoot 'tools/EldenNR-ComponentReplay/owner_common.ps1');Binder-Library
$bytes=[IO.File]::ReadAllBytes($c.source)
if((HashBytes $bytes)-cne$c.expectedSourceSha256){throw 'Stale source'}
$model=[SoulsFormats.FLVER2]::Read($bytes)
if($model.Header.Version-ne131105){throw 'NR model required'}
$maps=@{}
foreach($m in $model.Materials){
 if($m.MTD-match'^[A-Za-z]:\\'){$old=$m.MTD;$next=$old.Replace('/','\').Split('\')[-1];if($next-notmatch'^[^\\/:]+\.matxml$'){throw 'MATXML basename required'};$maps[$old]=$next;$m.MTD=$next}
}
if(-not$maps.Count){throw 'No absolute typed material paths'}
$desired=ConvertTo-Json -InputObject @($model.Materials) -Depth 30 -Compress
$out=[byte[]]$bytes.Clone();$hex=[Convert]::ToHexString($bytes);$occupied=[Collections.Generic.HashSet[int]]::new();$edits=@()
foreach($old in $maps.Keys){
 $found=@()
 foreach($encoding in @([Text.Encoding]::Unicode,[Text.Encoding]::ASCII)){
  $before=$encoding.GetBytes($old+[char]0);$pattern=[Convert]::ToHexString($before);$at=0;$positions=@()
  while(($i=$hex.IndexOf($pattern,$at,[StringComparison]::Ordinal))-ge0){if($i%2-eq0){$positions+=($i/2)};$at=$i+2}
  if($positions.Count){$found+=@{encoding=$encoding;before=$before;positions=$positions}}
 }
 if($found.Count-ne1){throw 'Ambiguous or absent typed MTD storage'}
 $f=$found[0];$encoded=$f.encoding.GetBytes($maps[$old]+[char]0);if($encoded.Length-ge$f.before.Length){throw 'Basename must fit existing string storage'}
 $after=[byte[]]::new($f.before.Length);[Buffer]::BlockCopy($encoded,0,$after,0,$encoded.Length)
 foreach($offset in $f.positions){
  for($j=0;$j-lt$after.Length;$j++){if(-not$occupied.Add([int]($offset+$j))){throw 'Overlapping MTD storage'}}
  [Buffer]::BlockCopy($after,0,$out,[int]$offset,$after.Length)
  $edits+=@{offset=[int]$offset;before=$old;after=$maps[$old];encoding=$f.encoding.WebName;beforeHex=[Convert]::ToHexString($f.before);afterHex=[Convert]::ToHexString($after)}
 }
}
$inverse=[byte[]]$out.Clone();foreach($e in $edits){$b=[Convert]::FromHexString($e.beforeHex);[Buffer]::BlockCopy($b,0,$inverse,$e.offset,$b.Length)}
if((HashBytes $inverse)-cne(HashBytes $bytes)){throw 'MTD inverse failed'}
$readback=[SoulsFormats.FLVER2]::Read($out)
if((ConvertTo-Json -InputObject @($readback.Materials) -Depth 30 -Compress)-cne$desired){throw 'Unselected material change'}
[IO.Directory]::CreateDirectory((Split-Path -Parent $c.output))|Out-Null
[IO.File]::WriteAllBytes($c.output,$out)
if((HashFile $c.output)-cne(HashBytes $out)){throw 'Disk readback failed'}
$r=@{schema='EldenNR.FlverMaterialBasenamesReport.v1';status='PASS';source=$c.source;sourceSha256=HashBytes $bytes;output=$c.output;outputSha256=HashBytes $out;edits=$edits;inverseBytesEqual=$true;allNonMtdBytesExact=$true;typedMaterialReadback=$true;gameplayVerified=$false}
[IO.File]::WriteAllText($ReportPath,($r|ConvertTo-Json -Depth 20),[Text.UTF8Encoding]::new($false))
Write-Output "PASS typed MTD basename patch: $($edits.Count) string instances; all other bytes exact"
