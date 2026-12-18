[CmdletBinding()]
param([Parameter(Mandatory)][string]$Config)
$ErrorActionPreference='Stop'
$c=Get-Content -LiteralPath $Config -Raw -Encoding utf8|ConvertFrom-Json
foreach($key in $c.PSObject.Properties.Name){if($key-notin@('projectRoot','input','inputSha256','output','report','entries')){throw "Unknown config field $key"}}
$request=@{projectRoot=$c.projectRoot}
. (Join-Path $c.projectRoot 'tools/EldenNR-ComponentReplay/owner_common.ps1');Binder-Library
Need (-not(Test-Path -LiteralPath $c.output)-and-not(Test-Path -LiteralPath $c.report)) 'Output/report exists'
Need ([IO.Path]::GetFullPath($c.input)-cne[IO.Path]::GetFullPath($c.output)) 'In-place edit forbidden'
Need ((HashFile $c.input)-ceq$c.inputSha256) 'Stale input hash'
$b=[SoulsFormats.BND4]::Read($c.input);$before=@();$index=@{}
foreach($m in $b.Files){
 $key="$($m.ID)|$($m.Name)";Need (-not$index.ContainsKey($key)) 'Ambiguous member identity'
 $index[$key]=$m;$before+=@{id=$m.ID;name=$m.Name;flags=[int]$m.Flags;sha256=(HashBytes $m.Bytes)}
}
$selected=@{}
Need (@($c.entries).Count-gt0) 'No explicit selections'
foreach($e in $c.entries){
 foreach($key in $e.PSObject.Properties.Name){Need ($key-in@('id','name','expectedSha256','beforeFlags','afterFlags')) "Unknown selector field $key"}
 $key="$($e.id)|$($e.name)";Need (-not$selected.ContainsKey($key)-and$index.ContainsKey($key)) 'Duplicate or missing selected member'
 Need ([IO.Path]::GetExtension($e.name)-in@('.fxr','.ffxreslist','.tpf','.flver','.anibnd')) 'Not an SFX member'
 Need (($e.beforeFlags-is[int]-or$e.beforeFlags-is[long])-and($e.afterFlags-is[int]-or$e.afterFlags-is[long])-and$e.beforeFlags-ge0-and$e.beforeFlags-le255-and$e.afterFlags-ge0-and$e.afterFlags-le255-and$e.beforeFlags-ne$e.afterFlags) 'Invalid/no-op flags'
 $m=$index[$key];Need ([int]$m.Flags-eq$e.beforeFlags-and(HashBytes $m.Bytes)-ceq$e.expectedSha256) 'Selected member preimage differs'
 $selected[$key]=$e
}
foreach($key in $selected.Keys){$index[$key].Flags=[SoulsFormats.Binder+FileFlags]$selected[$key].afterFlags}
Need ((HashFile $c.input)-ceq$c.inputSha256) 'Input changed while editing'
[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($c.output))|Out-Null
$b.Write($c.output)
$check=[SoulsFormats.BND4]::Read($c.output)
Need ($check.Files.Count-eq$before.Count) 'Membership changed'
foreach($field in @('Version','Format','BigEndian','BitBigEndian','Unicode','Extended','Unk04','Unk05','Compression')){Need ($check.$field-eq$b.$field) "Binder header changed: $field"}
for($i=0;$i-lt$before.Count;$i++){
 $old=$before[$i];$m=$check.Files[$i];$key="$($old.id)|$($old.name)"
 Need ($m.ID-eq$old.id-and$m.Name-ceq$old.name-and(HashBytes $m.Bytes)-ceq$old.sha256) 'Member order, identity or decoded payload changed'
 $flags=if($selected.ContainsKey($key)){$selected[$key].afterFlags}else{$old.flags}
 Need ([int]$m.Flags-eq$flags) 'Unexpected member flags'
}
# Independently inspect stored spans, not only auto-decompressed payloads.
$raw=[SoulsFormats.DCX]::Decompress($c.output);$reader=[SoulsFormats.BND4Reader]::new([byte[]]$raw);$direct=0
try{
 foreach($h in $reader.Files){
  $key="$($h.ID)|$($h.Name)"
  if(-not$selected.ContainsKey($key)-or([int]$h.Flags-band1)-ne0){continue}
  $span=[byte[]]::new([int]$h.CompressedSize);[Array]::Copy($raw,$h.DataOffset,$span,0,$span.Length)
  Need ((HashBytes $span)-ceq$selected[$key].expectedSha256) 'Raw uncompressed storage differs from declared payload';$direct++
 }
}finally{$reader.Dispose()}
@{status='PASS';input=$c.input;inputSha256=$c.inputSha256;output=$c.output;outputSha256=(HashFile $c.output);changes=$c.entries;allPayloadBytesPreserved=$true;memberOrderPreserved=$true;unselectedFlagsPreserved=$true;directStorageVerified=$direct;gameplayVerified=$false}|ConvertTo-Json -Depth 8|Set-Content -LiteralPath $c.report -Encoding utf8
Write-Output "SFX_MEMBER_FLAGS_PASS changed=$($selected.Count) directStorage=$direct"
