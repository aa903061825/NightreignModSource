[CmdletBinding()]
param([Parameter(Mandatory)][string]$Recipe)
$ErrorActionPreference='Stop';Set-StrictMode -Version Latest
$r=Get-Content -LiteralPath $Recipe -Raw -Encoding utf8|ConvertFrom-Json
function Need($b,[string]$m){if(!$b){throw $m}}
function HashBytes([byte[]]$b){[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($b)).ToLowerInvariant()}
function Pin($p){Need ((Get-FileHash -LiteralPath $p.path).Hash.ToLowerInvariant()-ceq$p.sha256) "Changed source $($p.path)";return ,([IO.File]::ReadAllBytes($p.path))}
function FilePin([string]$p){@{path=[IO.Path]::GetFullPath($p);sha256=(Get-FileHash -LiteralPath $p).Hash.ToLowerInvariant();bytes=(Get-Item -LiteralPath $p).Length}}
function Save([string]$p,$v){[IO.File]::WriteAllText($p,($v|ConvertTo-Json -Depth 70),[Text.UTF8Encoding]::new($false))}
Need ($r.schema-ceq'EldenNR.UnityVfx.CommonPreviewLoosePack.v1') 'Unknown Common pack recipe'
Need (!(Test-Path -LiteralPath $r.output)) 'Fresh Common loose output required'
$plan=Get-Content -LiteralPath $r.plan.path -Raw -Encoding utf8|ConvertFrom-Json;[void](Pin $r.plan)
$proof=Get-Content -LiteralPath $r.proof.path -Raw -Encoding utf8|ConvertFrom-Json;[void](Pin $r.proof)
$old=Get-Content -LiteralPath $r.frozenPacked.path -Raw -Encoding utf8|ConvertFrom-Json;[void](Pin $r.frozenPacked)
$affine=$null-ne$plan.selectedCommonDelta.PSObject.Properties['affineVertexMembers']
$expectedPrograms=if($affine){38}else{30};$expectedPreView=if($affine){0}else{2};$expectedChanged=if($affine){38}else{32};$expectedProtected=468-$expectedChanged
Need ($proof.state-ceq'NATIVE_STATIC_PASS_GAMEPLAY_PENDING'-and$proof.programs.Count-eq$expectedPrograms-and$proof.reusedPreView.Count-eq$expectedPreView) 'Only the actual scoped compiled/reused programs required'
Need ($plan.profiles.Count-eq13-and$plan.selectedCommonDelta.allGeometryMaterialTextureFilesUnchanged) 'Actual Common owner scope differs'
[void](Pin $r.soulsFormats);[void](Pin $r.oodle);Add-Type -Path $r.soulsFormats.path;[void][Runtime.InteropServices.NativeLibrary]::Load($r.oodle.path)
# The input archive has already been validated. Read
# its selected members directly once; no whole-library compile or rehash.
$actual=[SoulsFormats.BND4]::Read($r.actualShaderLibrary)
[IO.Directory]::CreateDirectory($r.output)|Out-Null;$dir=Join-Path $r.output 'shader';[IO.Directory]::CreateDirectory($dir)|Out-Null
$shaderRows=@();$entries=@();$details=@();$changed=0;$protected=0
foreach($profile in $plan.profiles){
 $base=@($old.shaderMembers|Where-Object privateFamily -CEQ $profile.privateFamily);Need ($base.Count-eq1) 'Frozen private family not unique'
 $f=@($actual.Files|Where-Object Name -CEQ $base[0].fullName)
 Need ($f.Count-eq1-and$f[0].ID-eq$base[0].storageId-and(HashBytes $f[0].Bytes)-ceq$base[0].file.sha256) 'Actual V9 selected family differs from proved frozen bytes'
 $bundle=[SoulsFormats.BND4]::Read($f[0].Bytes);Need ($bundle.Files.Count-eq36) 'Actual private family member count differs'
 $rows=@();$familyChanges=0
 foreach($m in $bundle.Files){
  $entry=@($profile.members|Where-Object privateName -CEQ $m.Name);Need ($entry.Count-eq1) 'Unique member coverage missing'
  $e=$entry[0];$before=HashBytes $m.Bytes;$selected=$null-ne$e.PSObject.Properties['selectedCommonChanged']-and$e.selectedCommonChanged
  if($selected){
   $proofRow=@($proof.programs|Where-Object output -CEQ $e.output)+@($proof.reusedPreView|Where-Object output -CEQ $e.output)
   Need ($proofRow.Count-eq1-and$proofRow[0].nativeRootExact-and$proofRow[0].nativeInterfaceExact) 'Actual changed/reused member proof missing'
   $bytes=[IO.File]::ReadAllBytes($e.output);Need ((HashBytes $bytes)-ceq$proofRow[0].sha256) 'Actual changed program hash differs'
   $m.Bytes=$bytes;$familyChanges++;$changed++
  }else{
   Need ((Get-FileHash -LiteralPath $e.output).Hash.ToLowerInvariant()-ceq$before) 'Any protected shader metadata/program differs';$protected++
  }
  $rows+=@{name=$m.Name;id=$m.ID;flags=[int]$m.Flags;beforeSha256=$before;sha256=(HashBytes $m.Bytes);changed=$selected;operation=$e.operation}
 }
 $bytes=$bundle.Write();$check=[SoulsFormats.BND4]::Read($bytes);Need ($check.Files.Count-eq36) 'Private family typed write count differs'
 foreach($m in $check.Files){$e=@($rows|Where-Object name -CEQ $m.Name);Need ($e.Count-eq1-and$m.ID-eq$e[0].id-and[int]$m.Flags-eq$e[0].flags-and(HashBytes $m.Bytes)-ceq$e[0].sha256) 'Private family typed identity/hash differs'}
 $path=Join-Path $dir ($profile.privateFamily+'.shaderbdle');[IO.File]::WriteAllBytes($path,$bytes)
 $row=@{fullName=$base[0].fullName;storageId=$base[0].storageId;privateFamily=$profile.privateFamily;sourceFamily=$profile.nativeFamily;file=(FilePin $path);members=36;before=$base[0].file}
 $shaderRows+=$row;$details+=@{family=$profile.privateFamily;changed=$familyChanges;members=$rows;protected=36-$familyChanges}
 $entries+=@{SourcePath=$path;ExpectedSourceSha256=$row.file.sha256;FullName=$row.fullName;Id=$row.storageId;RequireExactId=$true}
}
Need ($shaderRows.Count-eq13-and$changed-eq$expectedChanged-and$protected-eq$expectedProtected) 'Exact changed Common/member protection scope differs'
Save (Join-Path $r.output 'shaderbdle.shaderbdlebnd.dcx.upsert.json') @{Entries=$entries}
Save (Join-Path $r.output 'manifest.json') @{schema='EldenNR.UnityVfx.CommonPreviewLooseManifest.v1';state='ACTUAL_NATIVE_TYPED_LOOSE_PASS_GAMEPLAY_PENDING';plan=$r.plan;proof=$r.proof;actualShaderLibrary=$r.actualShaderLibrary;frozenPacked=$r.frozenPacked;shaderMembers=$shaderRows;memberDetails=$details;changedPrograms=$expectedChanged;newProgramsCompiled=if($affine){12}else{30};reusedPixelPrograms=if($affine){26}else{0};reusedPreViewPrograms=$expectedPreView;protectedMembers=$expectedProtected;materialMembers=@();geometryMaterialTextureFilesUnchanged=$true;sourceParticles=33;reusedFireParticles=35;gameplay=$false}
Write-Output "COMMON_PREVIEW_LOOSE_PASS families=13 changed=$expectedChanged protected=$expectedProtected materials=0"
