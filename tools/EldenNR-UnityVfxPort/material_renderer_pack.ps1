[CmdletBinding()]
param([Parameter(Mandatory)][string]$Plan,[Parameter(Mandatory)][string]$Proof,[Parameter(Mandatory)][string]$Output,[Parameter(Mandatory)][string]$SoulsFormats)
$ErrorActionPreference='Stop';Set-StrictMode -Version Latest
function Need($b,[string]$m){if(!$b){throw $m}}
function HashBytes([byte[]]$b){[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($b)).ToLowerInvariant()}
function Pin($p){Need ((Get-FileHash -LiteralPath $p.path).Hash.ToLowerInvariant()-ceq$p.sha256) "Changed pinned input $($p.path)";return ,([IO.File]::ReadAllBytes($p.path))}
function FilePin([string]$p){@{path=[IO.Path]::GetFullPath($p);sha256=(Get-FileHash -LiteralPath $p).Hash.ToLowerInvariant()}}
function Save([string]$p,$v){[IO.File]::WriteAllText($p,($v|ConvertTo-Json -Depth 50),[Text.UTF8Encoding]::new($false))}
function NameKey([string]$n){[uint32]$a=1;[uint32]$b=0;foreach($x in [Text.Encoding]::Unicode.GetBytes($n)){$a=($a+$x)%65521;$b=($b+$a)%65521};return [uint32](([uint64]$b-shl16)-bor$a)}
function MatSnapshot($m){@{ShaderPath=$m.ShaderPath;SourcePath=$m.SourcePath;Key=$m.Key;Params=@($m.Params|ForEach-Object{@{Name=$_.Name;Type=$_.Type.ToString();Key=$_.Key;Value=$_.Value}});Samplers=@($m.Samplers|ForEach-Object{@{Type=$_.Type;Path=$_.Path;Key=$_.Key;Unk14=@($_.Unk14.X,$_.Unk14.Y)}})}|ConvertTo-Json -Depth 20 -Compress}
Need (!(Test-Path -LiteralPath $Output)) 'Fresh renderer pack output required'
$planData=Get-Content -LiteralPath $Plan -Raw -Encoding utf8|ConvertFrom-Json
$proofData=Get-Content -LiteralPath $Proof -Raw -Encoding utf8|ConvertFrom-Json
Need ($proofData.state-ceq'NATIVE_STATIC_PASS_GAMEPLAY_PENDING'-and$proofData.profiles-eq17-and$proofData.sourceSystems-eq26) 'Complete actual renderer program proof required'
Need ($planData.rendererDelta.newNativePrograms-eq8-and$planData.rendererDelta.sourcePixelBytesUnchanged) 'Unexpected renderer delta'
$old=Get-Content -LiteralPath $planData.frozenPacked.path -Raw -Encoding utf8|ConvertFrom-Json;[void](Pin $planData.frozenPacked)
Add-Type -Path $SoulsFormats
[IO.Directory]::CreateDirectory($Output)|Out-Null
$shaderDir=Join-Path $Output 'shader';$matDir=Join-Path $Output 'material'
[IO.Directory]::CreateDirectory($shaderDir)|Out-Null;[IO.Directory]::CreateDirectory($matDir)|Out-Null
$shaderRows=@();$matRows=@();$shaderDelta=@();$materialDelta=@();$byContext=@{}
foreach($profile in $planData.profiles){
 $base=@($old.materialMembers|Where-Object context -CEQ $profile.previousContext);Need ($base.Count-eq1) 'Ambiguous frozen material context'
 $oldShader=@($old.shaderMembers|Where-Object privateFamily -CEQ $base[0].shaderPath.Replace('.spx',''));Need ($oldShader.Count-eq1) 'Ambiguous frozen shader family'
 if($profile.rendererPatched){
  $bundle=[SoulsFormats.BND4]::Read((Pin $oldShader[0].file));Need ($bundle.Files.Count-eq36) 'Actual complete frozen private shader required'
  $original=@{};foreach($f in $bundle.Files){$original[$f.Name]=@{id=$f.ID;flags=$f.Flags;hash=(HashBytes $f.Bytes)}}
  $protectedPixels=0
  foreach($f in $bundle.Files){
   $suffix=$f.Name.Substring($oldShader[0].privateFamily.Length)
   $entry=@($profile.members|Where-Object privateName -CEQ ($profile.privateFamily+$suffix));Need ($entry.Count-eq1) 'Renderer private member coverage differs'
   if($null-ne$entry[0].operation){$p=@($proofData.programs|Where-Object output -CEQ $entry[0].output);Need ($p.Count-eq1-and(Get-FileHash -LiteralPath $entry[0].output).Hash.ToLowerInvariant()-ceq$p[0].sha256) 'Program differs from actual SDK/readback evidence'}
   $bytes=[IO.File]::ReadAllBytes($entry[0].output)
   if($suffix.EndsWith('.ppo',[StringComparison]::OrdinalIgnoreCase)){Need ((HashBytes $bytes)-ceq(HashBytes $f.Bytes)) 'Original pixel program changed';$protectedPixels++}
   if(-not($entry[0].operation-ceq'vertex'-and-not$suffix.Contains('_Skin'))){Need ((HashBytes $bytes)-ceq(HashBytes $f.Bytes)) 'Unrelated shader member changed'}
   $f.Bytes=$bytes;$f.Name=$entry[0].privateName
  }
  $bytes=$bundle.Write();$check=[SoulsFormats.BND4]::Read($bytes)
  foreach($f in $check.Files){$suffix=$f.Name.Substring($profile.privateFamily.Length);$before=$original[$oldShader[0].privateFamily+$suffix];Need ($f.ID-eq$before.id-and$f.Flags-eq$before.flags) 'Shader internal storage/flags changed';$entry=@($profile.members|Where-Object privateName -CEQ $f.Name);Need ((HashBytes $f.Bytes)-ceq(Get-FileHash -LiteralPath $entry[0].output).Hash.ToLowerInvariant()) 'Written shader program readback differs'}
  $path=Join-Path $shaderDir ($profile.privateFamily+'.shaderbdle');[IO.File]::WriteAllBytes($path,$bytes)
  $row=@{fullName=$oldShader[0].fullName.Replace($oldShader[0].privateFamily,$profile.privateFamily);storageId=[int]$profile.storageId;sourceFamily=$oldShader[0].sourceFamily;privateFamily=$profile.privateFamily;members=36;file=(FilePin $path)}
  $shaderRows+=$row;$shaderDelta+=@{after=$row;before=$oldShader[0];action=if($profile.key-ceq$profile.previousContext){'UPDATE_EXISTING_PRIVATE'}else{'ADD_PRIVATE'};pixelMembersProtected=$protectedPixels;nonTargetMembersExact=$true}
 }else{$shaderRows+=$oldShader[0]}
 if($profile.key-cne$profile.previousContext){
  $m=[SoulsFormats.MATBIN]::Read((Pin $base[0].file));$before=MatSnapshot $m
  $m.ShaderPath=$profile.privateFamily+'.spx';$m.SourcePath=$profile.newMatbin+'.matxml';$m.Key=NameKey $m.SourcePath
  $expected=MatSnapshot $m;$bytes=$m.Write();$read=[SoulsFormats.MATBIN]::Read($bytes)
  Need ((MatSnapshot $read)-ceq$expected-and(HashBytes $read.Write())-ceq(HashBytes $bytes)) 'New MATBIN canonical readback differs'
  $inverse=[SoulsFormats.MATBIN]::Read($bytes);$inverse.ShaderPath=$base[0].shaderPath;$inverse.SourcePath=$base[0].sourcePath;$inverse.Key=NameKey $inverse.SourcePath
  Need ((MatSnapshot $inverse)-ceq$before) 'New MATBIN changed original params/samplers'
  $path=Join-Path $matDir ($profile.newMatbin+'.matbin');[IO.File]::WriteAllBytes($path,$bytes)
  $mrow=@{context=$profile.key;fullName=$base[0].fullName.Replace([IO.Path]::GetFileNameWithoutExtension($base[0].file.path),$profile.newMatbin);storageId=[int]$profile.storageId;sourceMaterial=$profile.sourceMaterial;finalMatxmlName=$m.SourcePath;shaderPath=$m.ShaderPath;sourcePath=$m.SourcePath;file=(FilePin $path);samplers=@($m.Samplers|ForEach-Object{@{type=$_.Type;path=$_.Path;key=$_.Key}});sourceCull=$base[0].sourceCull;blend=$base[0].blend;stretch=$base[0].stretch;canonicalReadbackExact=$true}
  $matRows+=$mrow;$materialDelta+=@{after=$mrow;before=$base[0];action='ADD_PRIVATE';onlyNameShaderAndSourceKeyChanged=$true}
 }else{$mrow=$base[0];$matRows+=$mrow}
 $byContext[$profile.key]=$mrow
}
$ps=@($planData.sourcePsBindings|ForEach-Object{$m=$byContext[$_.context];@{sourcePsId=$_.sourcePsId;name=$_.name;modelId=$_.nativeModelId;sourceMaterial=$_.sourceMaterial;context=$_.context;privateFamily=$_.privateFamily;finalMatxmlName=$m.finalMatxmlName;matbinPath=$m.file.path;matbinSha256=$m.file.sha256;samplers=$m.samplers;geometryGxPolicy='Existing geometry/streams/GX exact; only two independent-fire MTD names require retarget';dynamic='Original b11 seed/normalized age and source pixel math unchanged; source renderer angles from the same frozen IR'}})
Need ($shaderDelta.Count-eq4-and$materialDelta.Count-eq1-and$ps.Count-eq26) 'Unexpected native renderer leaf delta'
$manifest=@{schema='EldenNR.UnityVfx.MaterialPack.v1';state='NATIVE_SFX_MATERIAL_LEAVES_AND_LIBRARIES_READBACK_PASS';plan=(FilePin $Plan);proof=(FilePin $Proof);frozenPacked=$planData.frozenPacked;shaderMembers=$shaderRows;materialMembers=$matRows;sourcePsBindings=$ps;shaderDelta=$shaderDelta;materialDelta=$materialDelta;mergePolicy='Root upserts four actual private shader members and one new material over frozen V6; no full shared containers emitted';gameplay=$false;sourcePixelMembersExact=$true;rendererCandidateCppExact=$false;sampling=$old.sampling;nativeTime=$old.nativeTime}
Save (Join-Path $Output 'manifest.json') $manifest
Write-Output "V7_NATIVE_RENDERER_LOOSE_PASS shaders=$($shaderDelta.Count) matbin=$($materialDelta.Count) systems=$($ps.Count)"
