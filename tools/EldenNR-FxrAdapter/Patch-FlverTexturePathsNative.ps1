param([Parameter(Mandatory=$true)][string]$ConfigPath,[Parameter(Mandatory=$true)][string]$ReportPath)
$ErrorActionPreference='Stop'
$c=Get-Content -LiteralPath $ConfigPath -Raw -Encoding utf8|ConvertFrom-Json
foreach($key in $c.PSObject.Properties.Name){if($key-notin@('projectRoot','source','expectedSourceSha256','output','mapping','allowShorterPaths')){throw "Unknown field $key"}}
if([IO.Path]::GetFullPath($c.source)-ceq[IO.Path]::GetFullPath($c.output)){throw 'In-place patch forbidden'}
if((Test-Path -LiteralPath $c.output)-or(Test-Path -LiteralPath $ReportPath)){throw 'Output/report already exists'}
$request=@{projectRoot=$c.projectRoot};$utf8=[Text.UTF8Encoding]::new($false)
. (Join-Path $c.projectRoot 'tools\EldenNR-ComponentReplay\owner_common.ps1')
Binder-Library
$bytes=[IO.File]::ReadAllBytes($c.source)
if((HashBytes $bytes)-cne$c.expectedSourceSha256){throw 'Stale source'}
$f=[SoulsFormats.FLVER2]::Read($bytes)
$map=[Collections.Generic.Dictionary[string,string]]::new([StringComparer]::Ordinal)
foreach($m in $c.mapping){
 if($m.before-ceq$m.after-or[string]::IsNullOrWhiteSpace($m.before)-or[string]::IsNullOrWhiteSpace($m.after)){throw 'Invalid or empty mapping'}
 if($map.ContainsKey($m.before)){throw 'Ambiguous source string'}
 if($m.before.Length-ne$m.after.Length-and(-not$c.allowShorterPaths-or$m.after.Length-gt$m.before.Length)){throw 'Native patch requires equal-length paths, or explicitly allowed shorter paths'}
 $map.Add($m.before,$m.after)
}
if($map.Count-eq0){throw 'No mappings'}
$counts=@{}
foreach($mat in $f.Materials){foreach($t in $mat.Textures){if($map.ContainsKey($t.Path)){$old=$t.Path;$counts[$old]=1+[int]$counts[$old];$t.Path=$map[$old]}}}
foreach($old in $map.Keys){if(-not$counts.ContainsKey($old)){throw "No declared FLVER texture consumer for $old"}}
$desired=ConvertTo-Json -InputObject @($f.Materials) -Depth 30 -Compress
$hex=[Convert]::ToHexString($bytes);$out=[byte[]]$bytes.Clone();$edits=@();$occupied=[Collections.Generic.HashSet[int]]::new()
foreach($old in $map.Keys){
 $candidates=@()
 foreach($encoding in @([Text.Encoding]::Unicode,[Text.Encoding]::ASCII)){
  $b=$encoding.GetBytes($old+[char]0);$search=[Convert]::ToHexString($b);$positions=@();$at=0
  while(($i=$hex.IndexOf($search,$at,[StringComparison]::Ordinal))-ge0){if($i%2-eq0){$positions+=($i/2)};$at=$i+2}
  if($positions.Count){$candidates+=@{encoding=$encoding;bytes=$b;positions=$positions}}
 }
 if($candidates.Count-ne1){throw 'Texture storage is absent or ambiguous between encodings'}
  $found=$candidates[0];$encoded=$found.encoding.GetBytes($map[$old]+[char]0)
 if($encoded.Length-gt$found.bytes.Length){throw 'Native storage cannot grow'}
 $replacement=[byte[]]::new($found.bytes.Length);[Buffer]::BlockCopy($encoded,0,$replacement,0,$encoded.Length)
 foreach($offset in $found.positions){
  for($j=0;$j-lt$replacement.Length;$j++){if(-not$occupied.Add([int]($offset+$j))){throw 'Overlapping string storage'}}
  [Buffer]::BlockCopy($replacement,0,$out,[int]$offset,$replacement.Length)
  $edits+=@{offset=[int]$offset;before=$old;after=$map[$old];encoding=$found.encoding.WebName;beforeHex=[Convert]::ToHexString($found.bytes);afterHex=[Convert]::ToHexString($replacement)}
 }
}
$inverse=[byte[]]$out.Clone();foreach($e in $edits){$b=[Convert]::FromHexString($e.beforeHex);[Buffer]::BlockCopy($b,0,$inverse,$e.offset,$b.Length)}
if((HashBytes $inverse)-cne(HashBytes $bytes)){throw 'Native byte inverse failed'}
$decoded=[SoulsFormats.FLVER2]::Read($out)
if((ConvertTo-Json -InputObject @($decoded.Materials) -Depth 30 -Compress)-cne$desired){throw 'Undeclared material change'}
New-Item -ItemType Directory -Force (Split-Path $c.output),(Split-Path $ReportPath)|Out-Null
[IO.File]::WriteAllBytes($c.output,$out)
$disk=[IO.File]::ReadAllBytes($c.output);if((HashBytes $disk)-cne(HashBytes $out)){throw 'Disk readback changed'}
$auditPath=$ReportPath+'.domains.json';$tool=Join-Path $c.projectRoot 'tools\FlverMergeTool\bin\Release\net8.0\FlverMergeTool.exe'
& $tool audit $c.source $c.output $c.output $auditPath | Out-Null
if($LASTEXITCODE-ne0){throw 'Independent semantic audit failed'}
$audit=Get-Content $auditPath -Raw -Encoding utf8|ConvertFrom-Json
foreach($domain in $audit.Domains.PSObject.Properties){if($domain.Name-ne'Materials'){
 if($null-eq$domain.Value.ChangeEntries-or$domain.Value.ChangeEntries-ne0){throw "Protected FLVER domain changed: $($domain.Name)"}
}}
if((HashFile $c.source)-cne$c.expectedSourceSha256){throw 'Input changed during patch'}
@{schema='EldenNR.NativeFlverTexturePathPatch.v1';status='NATIVE_TEXTURE_PATH_BYTE_PATCH_PASS';source=$c.source;output=$c.output;sourceSha256=(HashBytes $bytes);outputSha256=(HashBytes $out);edits=$edits;typedMaterialReadbackExact=$true;inverseBytesEqual=$true;allNonMaterialDomainsPreserved=$true;unknownAndUnselectedBytesPreserved=$true;semanticAudit=$auditPath;gameplayVerified=$false}|ConvertTo-Json -Depth 12|Set-Content $ReportPath -Encoding utf8
"NATIVE_FLVER_PATH_PASS strings=$($edits.Count) output=$($c.output)"
