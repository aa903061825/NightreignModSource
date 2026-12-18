param([Parameter(Mandatory=$true)][string]$ConfigPath)
$ErrorActionPreference='Stop'
$c=Get-Content -LiteralPath $ConfigPath -Raw|ConvertFrom-Json
function Hash($p){(Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLowerInvariant()}
function Need($ok,$why){if(!$ok){throw $why}}
foreach($x in @('source','donor','textureSource')){Need ((Hash $c.$x)-eq$c.($x+'Sha256')) "Stale $x"}
Need (!(Test-Path -LiteralPath $c.output)) 'Output exists'
[Reflection.Assembly]::LoadFrom($c.soulsFormats)|Out-Null
[void][Runtime.InteropServices.NativeLibrary]::Load($c.oodle)
$m=[SoulsFormats.FLVER2]::Read($c.source);$d=[SoulsFormats.FLVER2]::Read($c.donor)
$layered=$c.schema -ceq 'EldenNR.NativeSpectralModel.v2'
Need (!$c.schema -or $c.schema-cin@('EldenNR.NativeSpectralModel.v1','EldenNR.NativeSpectralModel.v2')) 'Unsupported native material adaptation schema'
if($layered){
 Need ($c.expectedDonorShader-ceq'C[DetailBlend].spx') 'Layered adaptation requires the declared native DetailBlend family'
 $usedMaterials=@($c.meshIndices|ForEach-Object{$m.Meshes[$_].MaterialIndex}|Select-Object -Unique)
 Need ($c.nativeMaterialMappings.Count-eq$usedMaterials.Count) 'Every selected source material must have an explicit native mapping'
 Need (@($c.nativeMaterialMappings.sourceMaterialIndex|Select-Object -Unique).Count-eq$usedMaterials.Count) 'Duplicate source material mapping'
 foreach($map in $c.nativeMaterialMappings){
  Need ((Hash $map.donorMatbin)-ceq$map.donorMatbinSha256) 'Stale native material template'
  Need ($map.donorMaterialIndex-ge0 -and $map.donorMaterialIndex-lt$d.Materials.Count) 'Native FLVER material selection absent'
  $dm=$d.Materials[$map.donorMaterialIndex]
  Need ($dm.Name-ceq$map.expectedDonorName -and $dm.MTD-ceq$map.expectedDonorMtd) 'Native material preimage changed'
 }
}
Need ($m.Header.Version-eq131105 -and $d.Header.Version-eq131105) 'Both model inputs must be native NR'
Need ($m.Nodes.Count-eq$c.expectedNodeCount) 'Node count changed'
$indices=@($c.meshIndices);Need ($indices.Count-gt0 -and @($indices|Select-Object -Unique).Count-eq$indices.Count) 'Invalid mesh selection'
$selected=@(foreach($x in $indices){Need ($x-ge0 -and $x-lt$m.Meshes.Count) 'Mesh absent';$m.Meshes[$x]})
if($layered){
 # Keep source buffers intact, but require every stream consumed by the pinned
 # native material's real mesh. Both native packed bone-index widths are valid.
 foreach($mesh in $selected){
  $mapping=@($c.nativeMaterialMappings|Where-Object sourceMaterialIndex -EQ $mesh.MaterialIndex)[0]
  $nativeMeshes=@($d.Meshes|Where-Object MaterialIndex -EQ $mapping.donorMaterialIndex)
  Need ($nativeMeshes.Count-gt0) 'Native material has no vertex contract'
  $nativeStreams=@($nativeMeshes[0].VertexBuffers|ForEach-Object{$d.BufferLayouts[$_.LayoutIndex]}|ForEach-Object{$_})
  $sourceStreams=@($mesh.VertexBuffers|ForEach-Object{$m.BufferLayouts[$_.LayoutIndex]}|ForEach-Object{$_})
  foreach($required in $nativeStreams){
   $compatible=@($sourceStreams|Where-Object{
    $_.Semantic-eq$required.Semantic -and $_.Index-eq$required.Index -and
    ($_.Type-eq$required.Type -or ($required.Semantic.ToString()-ceq'BoneIndices' -and
     $required.Type.ToString()-cin@('UByte4','UShort4') -and $_.Type.ToString()-cin@('UByte4','UShort4')))
   })
   Need ($compatible.Count-gt0) ('Missing native vertex stream: '+$required.Semantic+'/'+$required.Index+'/'+$required.Type)
  }
 }
}
$opts=[Text.Json.JsonSerializerOptions]::new();$opts.IncludeFields=$true;$opts.MaxDepth=100
function CoreGeometry($model,$meshes){
 $v=[ordered]@{Nodes=$model.Nodes;Skeletons=$model.Skeletons;Dummies=$model.Dummies;Meshes=@($meshes|ForEach-Object{[ordered]@{Node=$_.NodeIndex;Dynamic=$_.Dynamic;Bones=$_.BoneIndices;Faces=$_.FaceSets;Bounds=$_.BoundingBox;Vertices=@($_.Vertices|ForEach-Object{[ordered]@{Position=$_.Position;Normal=$_.Normal;NormalW=$_.NormalW;Tangent=$_.Tangents;Bitangent=$_.Bitangent;UV=$_.UVs;BoneIndices=$_.BoneIndices;BoneWeights=$_.BoneWeights}})}})}
 [Text.Json.JsonSerializer]::Serialize($v,$opts)
}
$before=CoreGeometry $m $selected
# The source is already an NR skinned mesh. Preserve every native stream,
# including secondary UV/tangent streams used by the source hair. A white color
# stream is added only to meshes without one, using the real NR donor layout.
$whiteMeshes=@()
if(!$layered){
 $colorLayout=@($d.BufferLayouts|Where-Object{$_.Count-eq1 -and $_[0].Semantic.ToString()-eq'VertexColor'})
 Need ($colorLayout.Count-eq1) 'Ambiguous native color layout'
 $colorIndex=$m.BufferLayouts.Count;$m.BufferLayouts.Add($colorLayout[0])
 foreach($j in $indices){$x=$m.Meshes[$j];if($x.Vertices[0].Colors.Count-eq0){
 Need (@($x.VertexBuffers|ForEach-Object{$m.BufferLayouts[$_.LayoutIndex]}|ForEach-Object{$_}|Where-Object{$_.Semantic.ToString()-eq'VertexColor'}).Count-eq0) 'Unexpected source color stream'
 foreach($v in $x.Vertices){$v.Colors.Add([SoulsFormats.FLVER+VertexColor]::new(1.0,1.0,1.0,1.0))}
 $x.VertexBuffers.Add([SoulsFormats.FLVER2+VertexBuffer]::new($colorIndex));$whiteMeshes+=$j
 }}
}
$tp=[SoulsFormats.TPF]::Read($c.textureSource);$textureByName=@{};foreach($t in $tp.Textures){$textureByName[$t.Name.ToLowerInvariant()]=$t}
[IO.Directory]::CreateDirectory($c.resourcesDirectory)|Out-Null;[IO.Directory]::CreateDirectory($c.materialsDirectory)|Out-Null
$textureMap=@{};$textureRecords=@();$nextTex=[int]$c.textureIdStart
if($layered -and $c.textureReuseMap){
 foreach($entry in $c.textureReuseMap){
  Need (!$textureMap.ContainsKey($entry.source)) 'Duplicate texture reuse declaration'
  Need ($entry.target-match'^s[0-9]+$') 'Invalid reused texture name'
  $number=[int]$entry.target.Substring(1);Need ($number-ge$c.textureIdStart -and $number-le$c.textureIdEnd) 'Reused texture outside reservation'
  $textureMap[$entry.source.ToLowerInvariant()]=$entry.target
  $nextTex=[Math]::Max($nextTex,$number+1)
 }
}
function MapTexture([string]$path){
 $name=[IO.Path]::GetFileNameWithoutExtension($path.Replace('\','/')).ToLowerInvariant()
 Need ($textureByName.ContainsKey($name)) "Texture missing: $path"
 if(!$textureMap.ContainsKey($name)){
  Need ($script:nextTex-le$c.textureIdEnd) 'Texture reservation exhausted'
  $textureMap[$name]='s'+$script:nextTex;$script:nextTex++
 }
 $new=$textureMap[$name]
 if(@($script:textureRecords|Where-Object target -CEQ $new).Count-eq0){
  $one=[SoulsFormats.TPF]::Read($c.textureSource);$tex=@($one.Textures|Where-Object{$_.Name.ToLowerInvariant()-eq$name})[0]
  $originalBytes=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($tex.Bytes));$tex.Name=$new;$one.Textures.Clear();$one.Textures.Add($tex)
  $out=Join-Path $c.resourcesDirectory ($new+'.tpf');$one.Write($out);$check=[SoulsFormats.TPF]::Read($out)
  Need ($check.Textures.Count-eq1 -and $check.Textures[0].Name-eq$new) 'TPF name readback'
  Need ([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($check.Textures[0].Bytes))-eq$originalBytes) 'Texture pixel bytes changed'
  $script:textureRecords += [pscustomobject]@{source=$name;target=$new;path=$out;pixelSha256=$originalBytes.ToLowerInvariant();sha256=(Hash $out)}
 }
 return $textureMap[$name]+'.tif'
}
$materialMap=@{};$materials=[Collections.Generic.List[SoulsFormats.FLVER2+Material]]::new();$materialRecords=@()
foreach($mesh in $selected){$oldId=$mesh.MaterialIndex
 if(!$materialMap.ContainsKey($oldId)){
  $old=$m.Materials[$oldId];$name=[IO.Path]::GetFileName($old.MTD.Replace('\','/')).Replace('.matxml','.matbin')
  $sourceMat=Join-Path $c.sourceMaterialsDirectory $name;Need (Test-Path -LiteralPath $sourceMat) "Native material absent: $name"
  $nativeMap=$null
  if($layered){
   $maps=@($c.nativeMaterialMappings|Where-Object sourceMaterialIndex -EQ $oldId)
   Need ($maps.Count-eq1 -and $maps[0].sourceMaterial-ceq$name) 'Source material mapping changed'
   $nativeMap=$maps[0];$donorMatbin=$nativeMap.donorMatbin
   Need ((Hash $sourceMat)-ceq$nativeMap.sourceMatbinSha256) 'Stale source material'
  }else{$donorMatbin=$c.donorMatbin}
  $sm=[SoulsFormats.MATBIN]::Read($sourceMat);$nm=[SoulsFormats.MATBIN]::Read($donorMatbin)
  Need ($nm.ShaderPath-eq$c.expectedDonorShader) 'Donor shader changed'
  $record=[ordered]@{sourceMaterial=$name;sourceSha256=(Hash $sourceMat);maps=@()}
  # Shared material parameters can be copied only through exact typed preimages.
  # This keeps author cutout thresholds without copying unrelated shader fields.
  $parameterCopies=@()
  if($c.materialParameterCopies -and $c.materialParameterCopies.PSObject.Properties[$name]){
   foreach($copy in $c.materialParameterCopies.PSObject.Properties[$name].Value){
    $sp=@($sm.Params|Where-Object Name -CEQ $copy.name);$np=@($nm.Params|Where-Object Name -CEQ $copy.name)
    Need ($sp.Count-eq1 -and $np.Count-eq1) "Ambiguous parameter copy: $name / $($copy.name)"
    Need ($sp[0].Type.ToString()-ceq$copy.type -and $np[0].Type-eq$sp[0].Type) 'Parameter type mismatch'
    $sv=ConvertTo-Json -InputObject $sp[0].Value -Compress;$nv=ConvertTo-Json -InputObject $np[0].Value -Compress
    Need ($sv-ceq(ConvertTo-Json -InputObject $copy.expectedSourceValue -Compress)) 'Source parameter preimage differs'
    Need ($nv-ceq(ConvertTo-Json -InputObject $copy.expectedDonorValue -Compress)) 'Donor parameter preimage differs'
    $parameterCopies+=@{name=$copy.name;type=$copy.type;before=$np[0].Value;after=$sp[0].Value}
    $np[0].Value=$sp[0].Value
   }
  }
  $record.parameterCopies=$parameterCopies
  if($layered){
   Need ($nativeMap.samplers.Count-eq$nm.Samplers.Count) 'Native sampler schema must be fully declared'
   Need (@($nativeMap.samplers.targetType|Select-Object -Unique).Count-eq$nm.Samplers.Count) 'Duplicate native sampler selection'
   foreach($mapping in $nativeMap.samplers){
    $target=@($nm.Samplers|Where-Object Type -CEQ $mapping.targetType)
    Need ($target.Count-eq1 -and $target[0].Path-ceq$mapping.expectedDonorPath) 'Native sampler preimage changed'
    if($mapping.keepNativeEmpty-eq$true){Need ($target[0].Path-ceq'' -and !$mapping.sourceType) 'Only a native empty optional sampler may remain empty';continue}
    $source=@($sm.Samplers|Where-Object Type -CEQ $mapping.sourceType)
    Need ($source.Count-eq1 -and $source[0].Path-ceq$mapping.expectedSourcePath -and $source[0].Path-ne'') 'Explicit source sampler preimage changed'
    $target[0].Path=MapTexture $source[0].Path
    $record.maps += [pscustomobject]@{semantic=$mapping.role;sourceSampler=$source[0].Type;sourcePath=$source[0].Path;targetSampler=$target[0].Type;targetPath=$target[0].Path}
   }
  }else{foreach($semantic in @('Albedo','Normal','Metallic')){
   $candidates=@($sm.Samplers|Where-Object{$_.Type.Contains($semantic+'Map') -and $_.Path -ne '' -and $textureByName.ContainsKey([IO.Path]::GetFileNameWithoutExtension($_.Path.Replace('\','/')).ToLowerInvariant())})
   # Complex source shaders can contain several Albedo/Normal layers. An
   # explicit selector pins the intended source channel instead of relying
   # on MATBIN sampler order. Empty optional Metallic selects donor default.
   $selector=$null
   if($c.materialSamplerSelections -and $c.materialSamplerSelections.PSObject.Properties[$name]){
    $selectors=$c.materialSamplerSelections.PSObject.Properties[$name].Value
    if($selectors.PSObject.Properties[$semantic]){$selector=$selectors.PSObject.Properties[$semantic].Value}
   }
   if($null-ne$selector){
    if($selector.type-eq''){Need ($semantic-eq'Metallic') 'Only optional Metallic may use donor default';continue}
    $candidates=@($candidates|Where-Object{$_.Type-ceq$selector.type -and $_.Path-ceq$selector.expectedPath})
    Need ($candidates.Count-eq1) "Explicit source sampler mismatch: $name / $semantic"
   }
   if($candidates.Count-eq0){Need ($semantic-eq'Metallic') "No source $semantic texture: $name";continue}
   $chosen=$candidates[0];$target=@($nm.Samplers|Where-Object{$_.Type.Contains($semantic+'Map')})
   Need ($target.Count-eq1) "Donor $semantic sampler ambiguity"
   $target[0].Path=MapTexture $chosen.Path
   $record.maps += [pscustomobject]@{semantic=$semantic;sourceSampler=$chosen.Type;sourcePath=$chosen.Path;targetSampler=$target[0].Type;targetPath=$target[0].Path}
  }}
  $newMatName=('{0}_S[AMSN]_Falloff_{1:D2}' -f $c.modelName,$materials.Count)
  $mp=Join-Path $c.materialsDirectory ($newMatName+'.matbin');$nm.Write($mp)
  $matCheck=[SoulsFormats.MATBIN]::Read($mp)
  Need ($matCheck.ShaderPath-eq$c.expectedDonorShader) 'MATBIN readback'
  Need ([Convert]::ToHexString($matCheck.Write())-ceq[Convert]::ToHexString($nm.Write())) 'Complete material typed disk readback differs'
  # Inverting only the declared sampler and parameter edits recovers the donor.
  $originalDonor=[SoulsFormats.MATBIN]::Read($donorMatbin)
  foreach($map in $record.maps){
   $to=@($matCheck.Samplers|Where-Object Type -CEQ $map.targetSampler)[0]
   $from=@($originalDonor.Samplers|Where-Object Type -CEQ $map.targetSampler)[0];$to.Path=$from.Path
  }
  foreach($copy in $parameterCopies){(@($matCheck.Params|Where-Object Name -CEQ $copy.name)[0]).Value=$copy.before}
  Need ([Convert]::ToHexString($matCheck.Write())-ceq[Convert]::ToHexString($originalDonor.Write())) 'Undeclared material change'
  $donorIndex=if($layered){[int]$nativeMap.donorMaterialIndex}else{0}
  $fm=([SoulsFormats.FLVER2]::Read($c.donor)).Materials[$donorIndex];$fm.Name=$old.Name;$fm.MTD=$newMatName+'.matxml'
  # Explicit per-material texture overrides remain empty; MATBIN names are authoritative.
  foreach($t in $fm.Textures){$t.Path=''}
  $materialMap[$oldId]=$materials.Count;$materials.Add($fm);$record.output=$mp;$record.sha256=Hash $mp;$materialRecords += $record
 }
 $mesh.MaterialIndex=$materialMap[$oldId]
}
$m.Meshes.Clear();foreach($x in $selected){$m.Meshes.Add($x)};$m.Materials.Clear();foreach($x in $materials){$m.Materials.Add($x)}
$m.GXLists.Clear();foreach($gx in $d.GXLists){$m.GXLists.Add($gx)}
[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($c.output))|Out-Null;$m.Write($c.output)
$check=[SoulsFormats.FLVER2]::Read($c.output);$after=CoreGeometry $check $check.Meshes
Need ($before-ceq$after) 'Geometry, pose rig, weights, faces or UV/tangent data changed'
Need ($check.Materials.Count-eq$materialRecords.Count -and $check.Nodes.Count-eq$c.expectedNodeCount) 'Model structure readback'
if(!$layered){foreach($x in $check.Meshes){Need ($x.Vertices[0].Colors.Count-ge1) 'Color stream absent after readback'}}
$report=[ordered]@{status='NATIVE_SPECTRAL_MODEL_TYPED_READBACK_PASS';source=$c.source;sourceSha256=$c.sourceSha256;donor=$c.donor;selectedSourceMeshes=$indices;whiteVertexColorAddedToMeshes=$whiteMeshes;allOtherGeometryRigSkinUvTangentsPreserved=$true;output=$c.output;outputSha256=(Hash $c.output);materials=$materialRecords;textures=$textureRecords;scope='Native NR model with explicit healthy/twinblade spectral selection and native SFX shader adaptation; runtime rendering pending'}
$report|ConvertTo-Json -Depth 16|Set-Content -LiteralPath $c.report -Encoding utf8
Write-Output "SPECTRAL_MODEL_PASS meshes=$($check.Meshes.Count) nodes=$($check.Nodes.Count) materials=$($check.Materials.Count) textures=$($textureRecords.Count)"
