[CmdletBinding()]
param([Parameter(Mandatory)][string]$Recipe)
$ErrorActionPreference='Stop';Set-StrictMode -Version Latest
$r=Get-Content -LiteralPath $Recipe -Raw -Encoding utf8|ConvertFrom-Json
function Need($b,[string]$m){if(!$b){throw $m}}
function HashBytes([byte[]]$b){[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($b)).ToLowerInvariant()}
function Pin($p){Need ((Get-FileHash -LiteralPath $p.path).Hash.ToLowerInvariant()-ceq$p.sha256) "Changed source $($p.path)";return ,([IO.File]::ReadAllBytes($p.path))}
function FilePin([string]$p){@{path=[IO.Path]::GetFullPath($p);sha256=(Get-FileHash -LiteralPath $p).Hash.ToLowerInvariant();bytes=(Get-Item -LiteralPath $p).Length}}
function Save([string]$p,$v){[IO.File]::WriteAllText($p,($v|ConvertTo-Json -Depth 60),[Text.UTF8Encoding]::new($false))}
function Snapshot($m){@{ShaderPath=$m.ShaderPath;SourcePath=$m.SourcePath;Key=$m.Key;Params=@($m.Params|ForEach-Object {@{Name=$_.Name;Type=[int]$_.Type;Key=$_.Key;Value=$_.Value}});Samplers=@($m.Samplers|ForEach-Object {@{Type=$_.Type;Path=$_.Path;Key=$_.Key;Unk14=@($_.Unk14.X,$_.Unk14.Y)}})}|ConvertTo-Json -Depth 15 -Compress}
Need ($r.schema-ceq'EldenNR.UnityVfx.SelectedPreviewLoosePack.v1') 'Unknown scoped pack recipe'
Need (!(Test-Path -LiteralPath $r.output)) 'Fresh loose output required'
$plan=Get-Content -LiteralPath $r.plan.path -Raw|ConvertFrom-Json;[void](Pin $r.plan)
$proof=Get-Content -LiteralPath $r.proof.path -Raw|ConvertFrom-Json;[void](Pin $r.proof)
Need ($proof.state-ceq'NATIVE_STATIC_PASS_GAMEPLAY_PENDING'-and$proof.programs.Count-eq12) 'Actual changed native program proof required'
$res=Get-Content -LiteralPath $r.reservation.path -Raw|ConvertFrom-Json;[void](Pin $r.reservation)
Need ($res.status-ceq'PASS'-and$res.committed) 'Committed namespace Reserve required'
Need (@($res.results|Where-Object {$_.namespace-ceq'ShaderFamily'-and$_.reservation.start-ceq$plan.fanProfile.privateFamily.ToLowerInvariant()}).Count-eq1) 'Fan family symbolic reservation missing'
Need (@($res.results|Where-Object {$_.namespace-ceq'BinderMember'-and$_.reservation.scope-ceq'shader/shaderbdle.shaderbdlebnd.dcx'-and$_.reservation.start-le$plan.fanProfile.storageId-and$_.reservation.end-ge$plan.fanProfile.storageId}).Count-eq1) 'Fan exact storage scope reservation missing'
[void](Pin $r.soulsFormats);[void](Pin $r.oodle);Add-Type -Path $r.soulsFormats.path;[void][Runtime.InteropServices.NativeLibrary]::Load($r.oodle.path)
$old=Get-Content -LiteralPath $r.frozenPacked.path -Raw|ConvertFrom-Json;[void](Pin $r.frozenPacked)
[IO.Directory]::CreateDirectory($r.output)|Out-Null
$sd=Join-Path $r.output 'shader';$md=Join-Path $r.output 'material';[IO.Directory]::CreateDirectory($sd)|Out-Null;[IO.Directory]::CreateDirectory($md)|Out-Null
$shaderRows=@();$materialRows=@();$shaderEntries=@();$materialEntries=@();$details=@()
function ReplacePrograms($bundle,$profile,[bool]$newFamily){
 $rows=@();$changed=0
 foreach($f in $bundle.Files){
  $member=@($profile.members|Where-Object {if($newFamily){$_.sourceName-ceq$f.Name}else{$_.privateName-ceq$f.Name}})
  Need ($member.Count-eq1) 'Shader member not uniquely covered'
  $before=HashBytes $f.Bytes;$op=$member[0].operation
  $selected=$op-ceq'pixel'-or($op-ceq'vertex'-and$member[0].sourceName-notlike'*_Skin*')
  if($selected){
   $p=@($proof.programs|Where-Object output -CEQ $member[0].output);Need ($p.Count-eq1) 'Actual changed member proof absent'
   $bytes=[IO.File]::ReadAllBytes($member[0].output);Need ((HashBytes $bytes)-ceq$p[0].sha256-and$p[0].nativeRootExact-and$p[0].nativeInterfaceExact) 'Changed native program/root/interface differs'
   $f.Bytes=$bytes;$changed++
  }else{Need ((Get-FileHash -LiteralPath $member[0].output).Hash.ToLowerInvariant()-ceq$before) 'Protected native program/metadata changed'}
  if($newFamily){$f.Name=$member[0].privateName}
  $rows+=@{name=$f.Name;sourceName=$member[0].sourceName;id=$f.ID;flags=[int]$f.Flags;beforeSha256=$before;sha256=(HashBytes $f.Bytes);changed=$selected;operation=$op}
 }
 $bytes=$bundle.Write();$check=[SoulsFormats.BND4]::Read($bytes);Need ($check.Files.Count-eq$rows.Count) 'Written family count changed'
 foreach($f in $check.Files){$e=@($rows|Where-Object name -CEQ $f.Name);Need ($e.Count-eq1-and$f.ID-eq$e[0].id-and[int]$f.Flags-eq$e[0].flags-and(HashBytes $f.Bytes)-ceq$e[0].sha256) 'Typed private family identity/bytes differ'}
 return @{bytes=$bytes;rows=$rows;changed=$changed}
}
foreach($profile in @($plan.profiles|Where-Object {$null-ne$_.PSObject.Properties['previewPatched']-and$_.previewPatched})){
 $b=@($old.shaderMembers|Where-Object privateFamily -CEQ $profile.privateFamily);Need ($b.Count-eq1) 'Frozen private family missing'
 $bundle=[SoulsFormats.BND4]::Read((Pin $b[0].file));$written=ReplacePrograms $bundle $profile $false
 Need ($written.changed-eq4-and$written.rows.Count-eq36) 'Exactly two nonSkin VS and two PS members required'
 $path=Join-Path $sd ($profile.privateFamily+'.shaderbdle');[IO.File]::WriteAllBytes($path,$written.bytes)
 $row=@{fullName=$b[0].fullName;storageId=$b[0].storageId;privateFamily=$profile.privateFamily;sourceFamily=$profile.nativeFamily;file=(FilePin $path);members=36}
 $shaderRows+=$row;$details+=@{family=$profile.privateFamily;members=$written.rows;protectedMembers=32}
 $shaderEntries+=@{SourcePath=$path;ExpectedSourceSha256=$row.file.sha256;FullName=$row.fullName;Id=$row.storageId;RequireExactId=$true}
}
Need ($shaderRows.Count-eq2) 'Exact two fire families required'
$fan=$plan.fanProfile;$native=[SoulsFormats.BND4]::Read((Pin $r.fanNativeLibrary));$src=@($native.Files|Where-Object Name -CEQ $fan.carrier.sourceMember)
Need ($src.Count-eq1-and(HashBytes $src[0].Bytes)-ceq$fan.carrier.sha256) 'Actual native Falloff family changed'
$bundle=[SoulsFormats.BND4]::Read($src[0].Bytes);$written=ReplacePrograms $bundle $fan $true
Need ($written.changed-eq6-and$written.rows.Count-eq40) 'Complete six native fan forward variants required'
$path=Join-Path $sd ($fan.privateFamily+'.shaderbdle');[IO.File]::WriteAllBytes($path,$written.bytes)
$row=@{fullName=$src[0].Name.Replace($fan.nativeFamily,$fan.privateFamily);storageId=[int]$fan.storageId;privateFamily=$fan.privateFamily;sourceFamily=$fan.nativeFamily;file=(FilePin $path);members=40}
$shaderRows+=$row;$details+=@{family=$fan.privateFamily;members=$written.rows;protectedMembers=34;allSkinVertexProgramsByteExact=$true}
$shaderEntries+=@{SourcePath=$path;ExpectedSourceSha256=$row.file.sha256;FullName=$row.fullName;Id=$row.storageId;RequireExactId=$true}
$forward=[SoulsFormats.MATBIN]::Read((Pin $r.forwardFlagProvider))
$flags=@($forward.Params|Where-Object {$_.Name-ceq'g_GX_ForwardRendering'-or$_.Name-ceq'GXFT_ForceForward'})
Need ($flags.Count-eq2-and@($flags|Where-Object {$_.Value-ne$true-or$_.Type-ne[SoulsFormats.MATBIN+ParamType]::Bool}).Count-eq0) 'Actual native force-forward flags missing'
$fans=Get-Content -LiteralPath $r.fanMaterialManifest.path -Raw|ConvertFrom-Json;[void](Pin $r.fanMaterialManifest)
foreach($b in $fans.materialMembers){
 $m=[SoulsFormats.MATBIN]::Read((Pin $b.file));$previous=Snapshot $m
 Need ($m.ShaderPath-ceq'S[AMSN]_Falloff.spx') 'Unexpected existing fan consumer'
 $m.ShaderPath=$fan.privateFamily+'.spx'
 foreach($flag in $flags){Need (@($m.Params|Where-Object Name -CEQ $flag.Name).Count-eq0) 'Existing flag differs';$q=[SoulsFormats.MATBIN+Param]::new();$q.Name=$flag.Name;$q.Key=$flag.Key;$q.Type=$flag.Type;$q.Value=$flag.Value;$m.Params.Add($q)}
 $expected=Snapshot $m;$bytes=$m.Write();$check=[SoulsFormats.MATBIN]::Read($bytes);Need ((Snapshot $check)-ceq$expected) 'Typed fan MATBIN changed fields differ'
 $inverse=[SoulsFormats.MATBIN]::Read($bytes);$inverse.ShaderPath='S[AMSN]_Falloff.spx';foreach($flag in $flags){$q=@($inverse.Params|Where-Object Name -CEQ $flag.Name);[void]$inverse.Params.Remove($q[0])}
 Need ((Snapshot $inverse)-ceq$previous) 'Any unrelated fan sampler/material parameter changed'
 $path=Join-Path $md ([IO.Path]::GetFileName($b.file.path));[IO.File]::WriteAllBytes($path,$bytes)
 $row=@{fullName=$b.fullName;storageId=$b.storageId;file=(FilePin $path);finalMatxmlName=$b.finalMatxmlName;shaderPath=$m.ShaderPath;source=$b.file;modelId=$b.modelId;meshMaterialIndex=$b.meshMaterialIndex;samplers=$b.samplers;sourcePathAndKeyExact=$true;unrelatedParamsAndSamplersInverseExact=$true}
 $materialRows+=$row;$materialEntries+=@{SourcePath=$path;ExpectedSourceSha256=$row.file.sha256;FullName=$row.fullName;Id=$row.storageId;RequireExactId=$true}
}
Need ($materialRows.Count-eq4) 'Exactly four existing fan materials required'
Save (Join-Path $r.output 'manifest.json') @{schema=$r.schema;state='NATIVE_SELECTED_PREVIEW_LOOSE_TYPED_PASS';plan=$r.plan;proof=$r.proof;shaderMembers=$shaderRows;materialMembers=$materialRows;memberDetails=$details;unchangedFireMatbins=$true;unchangedFanFlverMtdNamesSamplers=$true;sourceTexturePayloadsUnchanged=$true;gameplay=$false;originalUnityShaderEquivalent=$false;boundaries=@('Actual selected Viewer fallback/unlit consumers; global LUT/Bloom/NR postprocess remain different','Native CPU b11 scrolling/seed batching and Follow execution remain manual gameplay observations','Fan native skin/vertices/UV0/sourceColor preserved; selected weapon MeshBasic ignores the source vertex-mask colors','No outer shader/material/SFX container is assembled by this entry')}
Save (Join-Path $r.output 'shaderbdle.shaderbdlebnd.dcx.upsert.json') @{Entries=$shaderEntries}
Save (Join-Path $r.output 'allmaterial.matbinbnd.dcx.upsert.json') @{Entries=$materialEntries}
Write-Output 'SELECTED_PREVIEW_LOOSE_TYPED_PASS shaders=3 materials=4 changedPrograms=14 protectedProgramsAndMetadata=98'
