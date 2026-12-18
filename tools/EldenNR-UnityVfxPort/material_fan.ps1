[CmdletBinding()]
param([Parameter(Mandatory)][string]$Recipe)
$ErrorActionPreference='Stop';Set-StrictMode -Version Latest
$r=Get-Content -LiteralPath $Recipe -Raw -Encoding utf8|ConvertFrom-Json
function Need($b,[string]$s){if(!$b){throw $s}}
function HashBytes([byte[]]$b){[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($b)).ToLowerInvariant()}
function Pin($p){Need ((Get-FileHash -LiteralPath $p.path).Hash.ToLowerInvariant() -ceq $p.sha256) "Stale fan material input: $($p.path)";return ,([IO.File]::ReadAllBytes($p.path))}
function NameKey([string]$s){[uint32]$a=1;[uint32]$b=0;foreach($x in [Text.Encoding]::Unicode.GetBytes($s)){$a=($a+$x)%65521;$b=($b+$a)%65521};return [uint32](([uint64]$b-shl 16)-bor $a)}
function SetParam($m,$name,$value){$p=@($m.Params|Where-Object Name -CEQ $name);Need ($p.Count -eq 1) "Native fan parameter missing: $name";$p[0].Value=$value}
function Snapshot($m){@{ShaderPath=$m.ShaderPath;SourcePath=$m.SourcePath;Key=$m.Key;Params=@($m.Params|ForEach-Object {@{Name=$_.Name;Type=$_.Type.ToString();Key=$_.Key;Value=$_.Value}});Samplers=@($m.Samplers|ForEach-Object {@{Type=$_.Type;Path=$_.Path;Key=$_.Key;Unk14=@($_.Unk14.X,$_.Unk14.Y)}})}|ConvertTo-Json -Depth 15 -Compress}
Need ($r.schema -eq 'EldenNR.UnityVfx.NativeFanMaterialAdaptation.v1' -and $r.policy -eq 'explicit-native-adaptation') 'Explicit fan native adaptation recipe required'
Need (!(Test-Path -LiteralPath $r.output)) 'Fresh fan material output required'
[void](Pin $r.soulsFormats);[void](Pin $r.oodle)
Add-Type -Path $r.soulsFormats.path;[void][Runtime.InteropServices.NativeLibrary]::Load($r.oodle.path)
$base=Pin $r.materials;$library=[SoulsFormats.BND4]::Read($base);$templateBytes=Pin $r.template
$source=@($library.Files|Where-Object {(HashBytes $_.Bytes) -ceq $r.template.sha256});Need ($source.Count -eq 1) 'Native fan material is absent or ambiguous in frozen base'
$template=[SoulsFormats.MATBIN]::Read($templateBytes)
Need ($template.ShaderPath -ceq 'S[AMSN]_Falloff.spx' -and $template.Samplers.Count -eq 4) 'Exact inspected native skin material required'
Need ($template.Key -eq (NameKey $template.SourcePath)) 'Fan material source key differs'
foreach($p in $template.Params){Need ($p.Key -eq (NameKey $p.Name)) 'Native fan parameter key differs'}
foreach($s in $template.Samplers){Need ($s.Key -eq (NameKey $s.Type)) 'Native fan sampler key differs'}
$donor=Pin $r.geometryProvider;$model=[SoulsFormats.FLVER2]::Read($donor)
Need ($model.Materials.Count -eq 1 -and $model.Materials[0].MTD -ceq $template.SourcePath -and $model.Meshes[0].UseBoneWeights) 'Exact native skinned donor material contract differs'
$provider=@($library.Files|Where-Object {[IO.Path]::GetFileName($_.Name.Replace('\','/')) -ceq 'c7020_arm_test.matbin'});Need ($provider.Count -eq 1) 'Culling provider absent'
$cull=@([SoulsFormats.MATBIN]::Read($provider[0].Bytes).Params|Where-Object Name -CEQ 'g_GX_PrimCullNone');Need ($cull.Count -eq 1) 'Culling parameter absent'
[IO.Directory]::CreateDirectory($r.output)|Out-Null;$rows=@()
foreach($spec in $r.materialRows){
 [void](Pin $spec.source);$fields=Get-Content -LiteralPath $spec.source.path -Raw -Encoding utf8|ConvertFrom-Json
 Need ($fields.m_Name -ceq $spec.sourceMaterialName) 'Original source fan material differs'
 $floats=@{};foreach($q in $fields.m_SavedProperties.m_Floats){$floats[$q.Key]=$q.Value}
 $colors=@{};foreach($q in $fields.m_SavedProperties.m_Colors){$colors[$q.Key]=$q.Value}
 Need ($floats['_Blend'] -eq 0 -and $floats['_AlphaClip'] -eq 0 -and $floats['_AlphaTest'] -eq 0 -and $floats['_ZWrite'] -eq 1 -and $floats['_Cull'] -eq 0) 'Source fan state is outside the explicit opaque adaptation'
 Need ($library.Files.ID -notcontains [int]$spec.storageId) 'Reserved fan material storage occupied'
 $m=[SoulsFormats.MATBIN]::Read($templateBytes);$m.SourcePath=$spec.privateName+'.matxml';$m.Key=NameKey $m.SourcePath
 SetParam $m 'g_BlendMode' 0;SetParam $m 'g_AlphaRef' ([int[]]@(0,0));SetParam $m 'g_GX_bDisableDepthWrite' $false
 SetParam $m 'S_AMSN__Falloff_snp_0_bool_0' $false
 SetParam $m 'S_AMSN__Falloff_snp_0_float_2' ([single]0)
 $color=$colors['_BaseColor'];SetParam $m 'S_AMSN__Falloff_snp_0_color_0' ([single[]]@($color.r,$color.g,$color.b,1,1))
 $cp=[SoulsFormats.MATBIN+Param]::new();$cp.Name=$cull[0].Name;$cp.Key=$cull[0].Key;$cp.Type=$cull[0].Type;$cp.Value=$true;$m.Params.Add($cp)
 foreach($s in $m.Samplers){$entry=@($r.samplers|Where-Object type -CEQ $s.Type);Need ($entry.Count -eq 1) 'Unknown native fan sampler';$s.Path=$entry[0].path}
 $expected=Snapshot $m;$bytes=$m.Write();$read=[SoulsFormats.MATBIN]::Read($bytes)
 Need ((Snapshot $read) -ceq $expected -and (HashBytes $read.Write()) -ceq (HashBytes $bytes)) 'Fan material native readback differs'
 $path=Join-Path $r.output ($spec.privateName+'.matbin');[IO.File]::WriteAllBytes($path,$bytes)
 $name=$source[0].Name.Replace('s88760_S[AMSN]_Falloff',$spec.privateName)
 Need ($library.Files.Name -notcontains $name) 'Private fan material name occupied'
 $rows+=@{fullName=$name;storageId=[int]$spec.storageId;source=$spec.source;sourceMaterialName=$spec.sourceMaterialName;sourceIdentity=$spec.sourceIdentity;file=@{path=[IO.Path]::GetFullPath($path);sha256=(HashBytes $bytes)};finalMatxmlName=$m.SourcePath;shaderPath=$m.ShaderPath;sourcePath=$m.SourcePath;modelId=$spec.modelId;meshMaterialIndex=$spec.meshMaterialIndex;nativeGeometryProvider=$r.geometryProvider;samplers=@($m.Samplers|ForEach-Object {@{type=$_.Type;path=$_.Path;key=$_.Key}});semanticReadbackExact=$true}
}
$manifest=@{schema=$r.schema;state='EXPLICIT_NATIVE_SKIN_ADAPTATION_MATERIAL_READBACK_PASS';policy=$r.policy;originalSourceShaderMath=$false;frozenMaterialBase=$r.materials;nativeShaderReference=$r.nativeShaderReference;materialMembers=$rows;shaderMembers=@();sourceShaderEvidence=$r.sourceShaderEvidence;neutralNormal=$r.neutralNormal;gameplay=$false;boundaries=@('Original Lens Weapon/Standard pixels were decoded, but their required vertex UV2 and vertex-color controls are not mapped by this native Skin family','Source mesh/Color/UV0/skin/texture payloads remain original; native opaque material uses actual source diffuse40 and serialized BaseColor components','Source Color RGB mask is retained in geometry but not consumed as a native diffuse multiplier; source Color alpha reaches the shader opacity but opaque no-alpha-test blend preserves source opaque visibility','Native metallic/mask use explicit black39; native normal processing is disabled, and neutral45 supplies roughness/opacity. Source ILM/Matcap/Ramp/Normal remain preserved resources with unported semantics','Native lighting/Falloff/roughness are an intentional adaptation, not original Lens shading')}
[IO.File]::WriteAllText((Join-Path $r.output 'manifest.json'),($manifest|ConvertTo-Json -Depth 25),[Text.UTF8Encoding]::new($false))
[void](Pin $r.materials);[void](Pin $r.template)
Write-Output "NATIVE_FAN_MATERIAL_ADAPTATION_READBACK_PASS $($rows.Count)"
