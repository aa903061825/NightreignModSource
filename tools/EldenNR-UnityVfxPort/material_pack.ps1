[CmdletBinding()]
param([Parameter(Mandatory)][string]$Recipe)
$ErrorActionPreference='Stop';Set-StrictMode -Version Latest
$r=Get-Content -LiteralPath $Recipe -Raw -Encoding utf8|ConvertFrom-Json
function Need($b,[string]$message){if(!$b){throw $message}}
function HashBytes([byte[]]$bytes){[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)).ToLowerInvariant()}
function Pin($pin){Need ((Get-FileHash -LiteralPath $pin.path).Hash.ToLowerInvariant() -ceq $pin.sha256) "Stale material pack input: $($pin.path)";return ,([IO.File]::ReadAllBytes($pin.path))}
function FilePin([string]$path){@{path=[IO.Path]::GetFullPath($path);sha256=(Get-FileHash -LiteralPath $path).Hash.ToLowerInvariant()}}
function Save([string]$path,$value){[IO.File]::WriteAllText($path,($value|ConvertTo-Json -Depth 30),[Text.UTF8Encoding]::new($false))}
function NameKey([string]$name){
 # Actual native MATBIN field/sampler/source keys are Adler32 over UTF-16LE.
 [uint32]$a=1;[uint32]$b=0
 foreach($byte in [Text.Encoding]::Unicode.GetBytes($name)){$a=($a+$byte)%65521;$b=($b+$a)%65521}
 return [uint32](([uint64]$b-shl 16)-bor $a)
}
function MaterialSnapshot($m){
 @{ShaderPath=$m.ShaderPath;SourcePath=$m.SourcePath;Key=$m.Key;Params=@($m.Params|ForEach-Object {@{Name=$_.Name;Type=$_.Type.ToString();Key=$_.Key;Value=$_.Value}});Samplers=@($m.Samplers|ForEach-Object {@{Type=$_.Type;Path=$_.Path;Key=$_.Key;Unk14=@($_.Unk14.X,$_.Unk14.Y)}})}|ConvertTo-Json -Depth 15 -Compress
}
function SetExistingParam($m,[string]$name,$value){$rows=@($m.Params|Where-Object Name -CEQ $name);Need ($rows.Count -eq 1) "Missing native parameter $name";$rows[0].Value=$value}
Need ($r.schema -eq 'EldenNR.UnityVfx.MaterialPack.v1') 'Unknown material pack recipe'
Need (!(Test-Path -LiteralPath $r.output)) 'Fresh material pack output required'
$plan=Get-Content -LiteralPath $r.plan.path -Raw -Encoding utf8|ConvertFrom-Json;[void](Pin $r.plan)
$proof=Get-Content -LiteralPath $r.proof.path -Raw -Encoding utf8|ConvertFrom-Json;[void](Pin $r.proof)
Need ($proof.state -eq 'NATIVE_STATIC_PASS_GAMEPLAY_PENDING' -and $proof.profiles -eq $plan.profiles.Count -and $proof.sourceSystems -eq 26) 'Complete source SFX SDK proof required'
[void](Pin $r.soulsFormats);[void](Pin $r.oodle)
Add-Type -Path $r.soulsFormats.path;[void][Runtime.InteropServices.NativeLibrary]::Load($r.oodle.path)
$shaderBytes=Pin $r.shaders;$materialBytes=Pin $r.materials
$shaders=[SoulsFormats.BND4]::Read($shaderBytes);$materials=[SoulsFormats.BND4]::Read($materialBytes)
$shaderBefore=@{};$materialBefore=@{}
foreach($file in $shaders.Files){Need (!$shaderBefore.ContainsKey($file.Name)) 'Ambiguous native shader member';$shaderBefore[$file.Name]=@{id=$file.ID;hash=(HashBytes $file.Bytes)}}
foreach($file in $materials.Files){Need (!$materialBefore.ContainsKey($file.Name)) 'Ambiguous native material member';$materialBefore[$file.Name]=@{id=$file.ID;hash=(HashBytes $file.Bytes)}}
$templateBytes=Pin $r.materialTemplate;$template=[SoulsFormats.MATBIN]::Read($templateBytes)
Need ($template.ShaderPath -ceq 'S[A]_Soft_NoLight.spx' -and $template.Samplers.Count -eq 1) 'Pinned native Soft_NoLight material required'
Need ($template.Key -eq (NameKey $template.SourcePath)) 'Native material source key algorithm differs'
foreach($p in $template.Params){Need ($p.Key -eq (NameKey $p.Name)) 'Native parameter name key differs'}
foreach($s in $template.Samplers){Need ($s.Key -eq (NameKey $s.Type)) 'Native sampler name key differs'}
$sourceMaterialMembers=@($materials.Files|Where-Object {(HashBytes $_.Bytes) -ceq $r.materialTemplate.sha256})
Need ($sourceMaterialMembers.Count -eq 1) 'Material carrier is absent or ambiguous in frozen effective base'
$cullProvider=@($materials.Files|Where-Object {[IO.Path]::GetFileName($_.Name.Replace('\','/')) -ceq $r.cullProviderName})
Need ($cullProvider.Count -eq 1) 'Native culling provider absent or ambiguous'
$provider=[SoulsFormats.MATBIN]::Read($cullProvider[0].Bytes);$cull=@($provider.Params|Where-Object Name -CEQ 'g_GX_PrimCullNone')
Need ($cull.Count -eq 1 -and $cull[0].Type -eq [SoulsFormats.MATBIN+ParamType]::Bool -and $cull[0].Key -eq (NameKey 'g_GX_PrimCullNone')) 'Native no-cull parameter contract differs'
[IO.Directory]::CreateDirectory($r.output)|Out-Null
$shaderDir=Join-Path $r.output 'shader';$materialDir=Join-Path $r.output 'material'
[IO.Directory]::CreateDirectory($shaderDir)|Out-Null;[IO.Directory]::CreateDirectory($materialDir)|Out-Null
$shaderRows=@();$materialRows=@();$byContext=@{}
foreach($profile in $plan.profiles){
 $carrier=@($shaders.Files|Where-Object Name -CEQ $plan.carrier.sourceMember)
 Need ($carrier.Count -eq 1 -and (HashBytes $carrier[0].Bytes) -ceq $plan.carrier.sha256) 'Different native shader carrier base'
 Need ($shaders.Files.ID -notcontains [int]$profile.storageId -and $materials.Files.ID -notcontains [int]$profile.storageId) 'Reserved binder storage identity is occupied'
 $bundle=[SoulsFormats.BND4]::Read($carrier[0].Bytes);Need ($bundle.Files.Count -eq $profile.members.Count) 'Complete shader member coverage differs'
 foreach($file in $bundle.Files){
  $member=@($profile.members|Where-Object sourceName -CEQ $file.Name)
  Need ($member.Count -eq 1 -and (HashBytes $file.Bytes) -ceq $member[0].source.sha256) 'Original shader member differs'
  $entry=$member[0]
  if($null -ne $entry.operation){$compiled=@($proof.programs|Where-Object output -CEQ $entry.output);Need ($compiled.Count -eq 1 -and (Get-FileHash -LiteralPath $entry.output).Hash.ToLowerInvariant() -ceq $compiled[0].sha256) 'Compiled program differs from readback proof'}
  $file.Bytes=[IO.File]::ReadAllBytes($entry.output);$file.Name=$entry.privateName
 }
 $packed=$bundle.Write();$read=[SoulsFormats.BND4]::Read($packed)
 Need ($read.Files.Count -eq $profile.members.Count) 'Private shader bundle member count differs'
 foreach($file in $read.Files){$entry=@($profile.members|Where-Object privateName -CEQ $file.Name);Need ($entry.Count -eq 1 -and (HashBytes $file.Bytes) -ceq (Get-FileHash -LiteralPath $entry[0].output).Hash.ToLowerInvariant()) 'Private shader bundle readback differs'}
 $shaderName=$carrier[0].Name.Replace($profile.nativeFamily,$profile.privateFamily)
 Need ($shaders.Files.Name -notcontains $shaderName) 'Private shader family name occupied'
 $shaderPath=Join-Path $shaderDir ($profile.privateFamily+'.shaderbdle');[IO.File]::WriteAllBytes($shaderPath,$packed)
 $shaders.Files.Add([SoulsFormats.BinderFile]::new($carrier[0].Flags,[int]$profile.storageId,$shaderName,$packed))
 $shaderRow=@{fullName=$shaderName;storageId=[int]$profile.storageId;sourceFamily=$profile.nativeFamily;privateFamily=$profile.privateFamily;members=$bundle.Files.Count;file=(FilePin $shaderPath)};$shaderRows+=$shaderRow
 $m=[SoulsFormats.MATBIN]::Read($templateBytes);$m.ShaderPath=$profile.privateFamily+'.spx';$m.SourcePath=$profile.newMatbin+'.matxml';$m.Key=NameKey $m.SourcePath
 SetExistingParam $m 'g_BlendMode' ([int]$profile.blend)
 SetExistingParam $m 'g_GX_bDisableDepthWrite' $true
 SetExistingParam $m 'g_GX_bDisableShadowCasting' $true
 $cp=[SoulsFormats.MATBIN+Param]::new();$cp.Name=$cull[0].Name;$cp.Key=$cull[0].Key;$cp.Type=$cull[0].Type;$cp.Value=($profile.sourceCull -eq 0);$m.Params.Add($cp)
 $m.Samplers[0].Path=$profile.nativeBaseAlbedo+'.tif'
 foreach($binding in $profile.textureBindings){
  $s=[SoulsFormats.MATBIN+Sampler]::new();$s.Type=$binding.nativeName;$s.Path=$binding.name+'.tif';$s.Key=NameKey $s.Type;$s.Unk14=[Numerics.Vector2]::One;$m.Samplers.Add($s)
 }
 $expected=MaterialSnapshot $m;$bytes=$m.Write();$read=[SoulsFormats.MATBIN]::Read($bytes)
 Need ((MaterialSnapshot $read) -ceq $expected) 'Private MATBIN semantic readback differs'
 $canonical=$read.Write();Need ((HashBytes $canonical) -ceq (HashBytes $bytes)) 'Private MATBIN byte read/write is unstable'
 $matbinPath=Join-Path $materialDir ($profile.newMatbin+'.matbin');[IO.File]::WriteAllBytes($matbinPath,$bytes)
 $materialName=$sourceMaterialMembers[0].Name.Replace('S[A]_add_Soft',$profile.newMatbin)
 Need ($materials.Files.Name -notcontains $materialName) 'Private material name occupied'
 $materials.Files.Add([SoulsFormats.BinderFile]::new($sourceMaterialMembers[0].Flags,[int]$profile.storageId,$materialName,$bytes))
 $materialRow=@{context=$profile.key;fullName=$materialName;storageId=[int]$profile.storageId;sourceMaterial=$profile.sourceMaterial;finalMatxmlName=$m.SourcePath;shaderPath=$m.ShaderPath;sourcePath=$m.SourcePath;file=(FilePin $matbinPath);samplers=@($m.Samplers|ForEach-Object {@{type=$_.Type;path=$_.Path;key=$_.Key}});sourceCull=$profile.sourceCull;blend=$profile.blend;stretch=$profile.stretch;canonicalReadbackExact=$true}
 $materialRows+=$materialRow;$byContext[$profile.key]=$materialRow
}
$fullShader=Join-Path $r.output 'shaderbdle.shaderbdlebnd.dcx';$fullMaterial=Join-Path $r.output 'allmaterial.matbinbnd.dcx'
$shaders.Write($fullShader);$materials.Write($fullMaterial)
foreach($item in @(@{path=$fullShader;before=$shaderBefore;added=$shaderRows},@{path=$fullMaterial;before=$materialBefore;added=$materialRows})){
 $read=[SoulsFormats.BND4]::Read($item.path);Need ($read.Files.Count -eq $item.before.Count+$item.added.Count) 'Full native library member count differs'
 foreach($file in $read.Files){
  if($item.before.ContainsKey($file.Name)){$old=$item.before[$file.Name];Need ($file.ID -eq $old.id -and (HashBytes $file.Bytes) -ceq $old.hash) 'Existing shared native member changed'}
  else{$added=@($item.added|Where-Object fullName -CEQ $file.Name);Need ($added.Count -eq 1 -and $file.ID -eq $added[0].storageId -and (HashBytes $file.Bytes) -ceq $added[0].file.sha256) 'Private library member readback differs'}
 }
}
$ps=@($plan.sourcePsBindings|ForEach-Object {$m=$byContext[$_.context];@{sourcePsId=$_.sourcePsId;name=$_.name;modelId=$_.nativeModelId;sourceMaterial=$_.sourceMaterial;context=$_.context;privateFamily=$_.privateFamily;finalMatxmlName=$m.finalMatxmlName;matbinPath=$m.file.path;matbinSha256=$m.file.sha256;samplers=$m.samplers;geometryGxPolicy='Preserve s84003 GX00/102 source carrier; native six input streams remain unchanged';dynamic='Final cbTexScroll[0].w=normalizedAge, .z=birthRandom; FXR global free-fade only in native mulCol.a'}})
$manifest=@{schema=$r.schema;state='NATIVE_SFX_MATERIAL_LEAVES_AND_LIBRARIES_READBACK_PASS';plan=(FilePin $r.plan.path);proof=(FilePin $r.proof.path);frozenShaderBase=$r.shaders;frozenMaterialBase=$r.materials;shaderMembers=$shaderRows;materialMembers=$materialRows;sourcePsBindings=$ps;referenceShaderLibrary=(FilePin $fullShader);referenceMaterialLibrary=(FilePin $fullMaterial);existingShaderMembersExact=$shaderBefore.Count;existingMaterialMembersExact=$materialBefore.Count;gameplay=$false;runtimeNameResolution='PENDING_GAMEPLAY';mergePolicy='Main owner upserts these loose members with other task-local fan members over the same frozen bases';nativeTime='cbPerFrame b9, FC_GlobalTime byte352, actual native Falloff provider with identical root';sampling='Source filterMode1 Repeat uses existing SS_WrapLinear s2; Clamp uses SS_ClampLinear s3. Source depth uses SS_ClampPoint s1';boundaries=@('Source birth RNG sequence and native RichModel orientation2 CPU packing remain gameplay pending','Source scene/global values are explicit recipe policy; native mip filtering and source runtime quality equivalence are unverified','Source stencil references and Always depth test have no proved native fixed-state mapping in this carrier','Unity freeform Stretch and cross-engine transparency sorting are not declared equivalent by the worldY/camera-plane supplement')}
Save (Join-Path $r.output 'manifest.json') $manifest
foreach($p in @($r.shaders,$r.materials,$r.plan,$r.proof,$r.materialTemplate)){[void](Pin $p)}
Write-Output "VFX_NATIVE_LIBRARIES_READBACK_PASS shader=$($shaderRows.Count) material=$($materialRows.Count) PS=$($ps.Count) preserved=$($shaderBefore.Count)/$($materialBefore.Count)"
