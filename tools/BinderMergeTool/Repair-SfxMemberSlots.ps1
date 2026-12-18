<# Narrow typed BND4 metadata repair. Uses the existing SoulsFormats/oodle build.
   Effect resource IDs and bytes are NOT binder member class indexes.
   Changes only the exact hash-locked Entries supplied by the caller. #>
param([Parameter(Mandatory=$true)][string]$Config,[Parameter(Mandatory=$true)][string]$Report)
$ErrorActionPreference='Stop';[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false)
function Fail([string]$message){throw $message}
function HashBytes([byte[]]$bytes){[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)).ToLowerInvariant()}
function HashFile([string]$path){(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()}
$c=Get-Content -LiteralPath $Config -Raw -Encoding utf8|ConvertFrom-Json
if($c.schema -notin @('EldenNR.SfxMemberSlots.v1','EldenNR.SfxMemberSlots.v2')){Fail 'Unsupported schema'}
$allowTextures=$c.schema -eq 'EldenNR.SfxMemberSlots.v2'
$source=[IO.Path]::GetFullPath($c.source);$output=[IO.Path]::GetFullPath($c.output)
if($source -eq $output -or (Test-Path -LiteralPath $output)){Fail 'In-place or existing output forbidden'}
if((HashFile $source) -ne $c.expectedSourceSha256){Fail 'Source SHA256 mismatch'}
$entries=@($c.entries);if($entries.Count -eq 0){Fail 'No entries'}
# Reject invalid classes before opening or writing a binder.
$wantedIds=[Collections.Generic.HashSet[int]]::new();$wantedNames=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
foreach($e in $entries){
 if(-not $wantedIds.Add([int]$e.afterId) -or -not $wantedNames.Add([string]$e.name)){Fail 'Duplicate selector or target ID'}
 $ext=[IO.Path]::GetExtension($e.name).ToLowerInvariant();$id=[int]$e.afterId
 if($ext -eq '.fxr'){if($id -lt 0 -or $id -gt 99999){Fail 'FXR slot must be 0..99999'}}
 elseif($ext -eq '.ffxreslist'){if($id -lt 400000 -or $id -gt 499999){Fail 'ResourceList slot must be 400000..499999'}}
 elseif($allowTextures -and $ext -eq '.tpf'){if($id -lt 100000 -or $id -gt 199999){Fail 'TPF slot must be 100000..199999'}}
 else{Fail 'Only FXR/ResourceList pairs or v2 TPF member IDs may change'}
 if($e.beforeId -eq $e.afterId){Fail 'No-op entry'}
}
foreach($e in $entries|Where-Object {$_.name.EndsWith('.fxr')}){
 $leaf=[IO.Path]::GetFileName($e.name);$list=$leaf.Substring(0,$leaf.Length-4)+'.ffxreslist';$match=@($entries|Where-Object {[IO.Path]::GetFileName($_.name) -eq $list})
 if($match.Count -ne 1 -or $match[0].afterId -ne ([int]$e.afterId+400000)){Fail 'Paired resource list slot mismatch'}
}
$pairEntries=@($entries|Where-Object {$_.name.EndsWith('.fxr') -or $_.name.EndsWith('.ffxreslist')})
if(@($pairEntries|Where-Object {$_.name.EndsWith('.fxr')}).Count*2 -ne $pairEntries.Count){Fail 'Missing FXR/list pair'}
$lib=Join-Path $PSScriptRoot 'bin/Release/net8.0';[void][Runtime.InteropServices.NativeLibrary]::Load((Join-Path $lib 'oo2core_9_win64.dll'));Add-Type -Path (Join-Path $lib 'SoulsFormats.dll')
$b=[SoulsFormats.BND4]::Read($source);$selected=@{};$changes=@();$snap=@{}
foreach($e in $entries){
 $m=@($b.Files|Where-Object {$_.Name -eq $e.name});if($m.Count -ne 1){Fail ('Nonunique or absent member '+$e.name)};$m=$m[0]
 if($m.ID -ne $e.beforeId -or (HashBytes $m.Bytes) -ne $e.expectedSha256){Fail ('Member identity mismatch '+$e.name)}
 if(@($b.Files|Where-Object {$_.ID -eq $e.afterId}).Count -ne 0){Fail 'Target slot occupied'}
 if([IO.Path]::GetExtension($e.name).ToLowerInvariant() -eq '.tpf'){[void][SoulsFormats.TPF]::Read($m.Bytes)}
 $selected[$e.name]=$e
}
foreach($m in $b.Files){
 $key=([string]$m.ID)+'|'+$m.Name;if($snap.ContainsKey($key)){Fail 'Duplicate original identity'}
 $after=$m.ID;if($selected.ContainsKey($m.Name)){$after=[int]$selected[$m.Name].afterId}
 $snap[([string]$after)+'|'+$m.Name]=@{name=$m.Name;id=$after;flags=[int]$m.Flags;compression=[string]$m.CompressionInfo.Type;length=$m.Bytes.Length;sha256=(HashBytes $m.Bytes)}
}
$beforeCount=$b.Files.Count
foreach($m in $b.Files){if($selected.ContainsKey($m.Name)){$e=$selected[$m.Name];$changes+=@{name=$m.Name;beforeId=$m.ID;afterId=[int]$e.afterId;sha256=$e.expectedSha256};$m.ID=[int]$e.afterId}}
$ordered=@($b.Files|Sort-Object ID);$b.Files.Clear();foreach($m in $ordered){$b.Files.Add($m)}
[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($output))|Out-Null
$b.Write($output);$fresh=[SoulsFormats.BND4]::Read($output)
foreach($key in @('BigEndian','Unicode','Format','Extended','Version','Compression')){if([string]$fresh.$key -ne [string]$b.$key){Fail ('Container metadata changed '+$key)}}
if($fresh.Files.Count -ne $beforeCount){Fail 'Member count changed'};$last=-2147483648;$inversions=0;$verified=0
foreach($m in $fresh.Files){
 if($m.ID -lt $last){$inversions++};$last=$m.ID;$key=([string]$m.ID)+'|'+$m.Name
 if(-not $snap.ContainsKey($key)){Fail 'Unexpected output member'};$x=$snap[$key]
 if($m.Bytes.Length -ne $x.length -or [int]$m.Flags -ne $x.flags -or [string]$m.CompressionInfo.Type -ne $x.compression -or (HashBytes $m.Bytes) -ne $x.sha256){Fail ('Unrequested member alteration '+$key)};$verified++
}
if($inversions -ne 0){Fail 'Member ID inversions'}
if((HashFile $source) -ne $c.expectedSourceSha256){Fail 'Source changed during repair'}
$result=@{schema='EldenNR.SfxMemberSlotsResult.v1';status='PASS';implementationSha256=(HashFile $PSCommandPath);source=$source;output=$output;sourceSha256=$c.expectedSourceSha256;outputSha256=(HashFile $output);changes=$changes;memberCount=$beforeCount;verifiedMembers=$verified;memberIdInversions=$inversions;allMemberBytesExact=$true;unselectedIdsAndMetadataExact=$true;gameplayVerified=$false}
[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($Report)))|Out-Null;[IO.File]::WriteAllText($Report,($result|ConvertTo-Json -Depth 12),[Text.UTF8Encoding]::new($false))
Write-Output ('SFX_MEMBER_SLOTS_REPAIRED selected='+$changes.Count+' verified='+$verified+' bytesUnchanged=true')
