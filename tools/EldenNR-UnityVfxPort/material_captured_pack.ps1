[CmdletBinding()]
param([Parameter(Mandatory)][string]$Recipe,[switch]$VerifyRecipeOnly)
$ErrorActionPreference='Stop';Set-StrictMode -Version Latest
$r=Get-Content -LiteralPath $Recipe -Raw -Encoding utf8|ConvertFrom-Json
function Need($b,$m){if(!$b){throw $m}}
function HashBytes([byte[]]$b){[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($b)).ToLowerInvariant()}
function Check($p){Need ((Get-FileHash -LiteralPath $p.path).Hash.ToLowerInvariant()-ceq$p.sha256) "Changed capture pack input $($p.path)"}
function Pin($p){@{path=[IO.Path]::GetFullPath($p);sha256=(Get-FileHash -LiteralPath $p).Hash.ToLowerInvariant()}}
function Save($p,$v){[IO.File]::WriteAllText($p,($v|ConvertTo-Json -Depth 60),[Text.UTF8Encoding]::new($false))}
function NameKey([string]$s){[uint32]$a=1;[uint32]$b=0;foreach($v in [Text.Encoding]::Unicode.GetBytes($s)){$a=($a+$v)%65521;$b=($b+$a)%65521};[uint32](([uint64]$b-shl 16)-bor$a)}
function SetParam($m,$name,$value){$x=@($m.Params|Where-Object Name -CEQ $name);Need ($x.Count-eq1) "Missing exact original native parameter $name";$x[0].Value=$value}
function AddNativeBool($m,$provider,$name,$value){
 $x=@($provider.Params|Where-Object Name -CEQ $name);Need ($x.Count-eq1-and$x[0].Type-eq[SoulsFormats.MATBIN+ParamType]::Bool-and$x[0].Key-eq(NameKey $name)) "Native bool contract differs: $name"
 Need (@($m.Params|Where-Object Name -CEQ $name).Count-eq0) "Unexpected duplicate parameter $name"
 $p=[SoulsFormats.MATBIN+Param]::new();$p.Name=$name;$p.Key=$x[0].Key;$p.Type=$x[0].Type;$p.Value=$value;$m.Params.Add($p)
}
Need ($r.schema-ceq'EldenNR.UnityVfx.CapturedPack.v1') 'Unknown captured material pack recipe'
foreach($p in @($r.plan,$r.proof,$r.shaders,$r.materials,$r.reserve,$r.materialTemplate,$r.soulsFormats,$r.oodle)){Check $p}
if(!$VerifyRecipeOnly){Need (!(Test-Path -LiteralPath $r.output)) 'Fresh captured pack output required'}
$plan=Get-Content -LiteralPath $r.plan.path -Raw -Encoding utf8|ConvertFrom-Json
$proof=Get-Content -LiteralPath $r.proof.path -Raw -Encoding utf8|ConvertFrom-Json
$reserve=Get-Content -LiteralPath $r.reserve.path -Raw -Encoding utf8|ConvertFrom-Json
Need ($proof.state-ceq'NATIVE_STATIC_PASS_GAMEPLAY_PENDING'-and$proof.profiles-eq$plan.profiles.Count) 'Full native source shader readback proof required'
Need ($reserve.status-ceq'PASS'-and$reserve.committed) 'Committed real source resource reservations required'
Add-Type -Path $r.soulsFormats.path;[void][Runtime.InteropServices.NativeLibrary]::Load($r.oodle.path)
$shaders=[SoulsFormats.BND4]::Read($r.shaders.path);$materials=[SoulsFormats.BND4]::Read($r.materials.path)
$templateBytes=[IO.File]::ReadAllBytes($r.materialTemplate.path);$template=[SoulsFormats.MATBIN]::Read($templateBytes)
Need ($template.ShaderPath-ceq'S[A]_Soft_NoLight.spx'-and$template.Samplers.Count-eq1) 'Actual original Soft_NoLight material required'
$templateMember=@($materials.Files|Where-Object {(HashBytes $_.Bytes)-ceq$r.materialTemplate.sha256});Need ($templateMember.Count-eq1) 'Unique frozen native material carrier required'
$cullMember=@($materials.Files|Where-Object {[IO.Path]::GetFileName($_.Name)-ceq$r.cullProviderName});Need ($cullMember.Count-eq1) 'Exact frozen no-cull provider required'
$cull=[SoulsFormats.MATBIN]::Read($cullMember[0].Bytes)
$recursiveMember=@($materials.Files|Where-Object {[IO.Path]::GetFileName($_.Name)-ceq$r.recursiveProviderName});Need ($recursiveMember.Count-eq1) 'Exact native recursive scene-color provider required'
$recursive=[SoulsFormats.MATBIN]::Read($recursiveMember[0].Bytes)
$ss=@($reserve.results|Where-Object requestId -CEQ $r.shaderStorageRequestId)[0].reservation
$ms=@($reserve.results|Where-Object requestId -CEQ $r.materialStorageRequestId)[0].reservation
Need ($ss.count-ge$plan.profiles.Count-and$ms.count-ge$plan.profiles.Count) 'Insufficient private library member reservations'
if(!$VerifyRecipeOnly){[void][IO.Directory]::CreateDirectory($r.output)};$shaderDir=Join-Path $r.output 'shader';$materialDir=Join-Path $r.output 'material';if(!$VerifyRecipeOnly){[void][IO.Directory]::CreateDirectory($shaderDir);[void][IO.Directory]::CreateDirectory($materialDir)}
$shaderRows=@();$materialRows=@();$shaderUpsert=@();$materialUpsert=@();$i=0
foreach($p in $plan.profiles){
 $family=@($reserve.results|Where-Object {$_.namespace-ceq'ShaderFamily'-and$_.reservation.start-ceq$p.privateFamily.ToLowerInvariant()});$mat=@($reserve.results|Where-Object {$_.namespace-ceq'MatbinName'-and$_.reservation.start-ceq$p.newMatbin.ToLowerInvariant()})
 Need ($family.Count-eq1-and$mat.Count-eq1) 'A private family identity lacks reservation'
 if($VerifyRecipeOnly){$i++;continue}
 $carrier=@($shaders.Files|Where-Object Name -CEQ $plan.carrier.sourceMember);Need ($carrier.Count-eq1-and(HashBytes $carrier[0].Bytes)-ceq$plan.carrier.sha256) 'Changed original frozen family'
 $b=[SoulsFormats.BND4]::Read($carrier[0].Bytes);Need ($b.Files.Count-eq$p.members.Count) 'Complete private family required'
 foreach($leaf in $b.Files){
  $entry=@($p.members|Where-Object sourceName -CEQ $leaf.Name);Need ($entry.Count-eq1-and(HashBytes $leaf.Bytes)-ceq$entry[0].source.sha256) 'Changed original family member'
  $e=$entry[0]
  if($null-ne$e.operation){$v=@($proof.programs|Where-Object output -CEQ $e.output);Need ($v.Count-eq1-and(Get-FileHash -LiteralPath $e.output).Hash.ToLowerInvariant()-ceq$v[0].sha256) 'Changed compiled source shader'}
  $leaf.Bytes=[IO.File]::ReadAllBytes($e.output);$leaf.Name=$e.privateName
 }
 $bytes=$b.Write();$back=[SoulsFormats.BND4]::Read($bytes);Need ($back.Files.Count-eq$p.members.Count) 'Private shader bundle readback extent differs'
 foreach($leaf in $back.Files){$e=@($p.members|Where-Object privateName -CEQ $leaf.Name);Need ($e.Count-eq1-and(HashBytes $leaf.Bytes)-ceq(Get-FileHash -LiteralPath $e[0].output).Hash.ToLowerInvariant()) 'Private shader bundle readback differs'}
 $sp=Join-Path $shaderDir ($p.privateFamily+'.shaderbdle');[IO.File]::WriteAllBytes($sp,$bytes);$sn=$carrier[0].Name.Replace($p.nativeFamily,$p.privateFamily);$si=[int]$ss.start+$i
 Need ($shaders.Files.Name-notcontains$sn-and$shaders.Files.ID-notcontains$si) 'Private shader storage identity occupied'
 $shaderRows+=@{family=$p.privateFamily;storageId=$si;fullName=$sn;file=(Pin $sp);members=$back.Files.Count;sourceMembersPreserved=$back.Files.Count-@($p.members|Where-Object {$null-ne$_.operation}).Count-1}
 $shaderUpsert+=@{SourcePath=$sp;FullName=$sn;ExpectedSourceSha256=(HashBytes $bytes);Id=$si;TemplateName=[IO.Path]::GetFileName($carrier[0].Name);RequireExactId=$true}
 $m=[SoulsFormats.MATBIN]::Read($templateBytes);$m.SourcePath=$p.newMatbin+'.matxml';$m.ShaderPath=$p.privateFamily+'.spx';$m.Key=NameKey $m.SourcePath
 SetParam $m 'g_BlendMode' ([int]$p.blend);SetParam $m 'g_GX_bDisableDepthWrite' $true;SetParam $m 'g_GX_bDisableShadowCasting' $true
 AddNativeBool $m $cull 'g_GX_PrimCullNone' ($p.sourceCull-eq0)
 if($p.refraction){AddNativeBool $m $recursive 'GXFT_Recursive' $true}
 $m.Samplers[0].Path=$r.nativeBaseAlbedo+'.tif'
 foreach($t in $p.textureBindings){$s=[SoulsFormats.MATBIN+Sampler]::new();$s.Type=$t.nativeName;$s.Path=$t.name+'.tif';$s.Key=NameKey $s.Type;$s.Unk14=[Numerics.Vector2]::One;$m.Samplers.Add($s)}
 $bytes=$m.Write();$back=[SoulsFormats.MATBIN]::Read($bytes);Need ((HashBytes $back.Write())-ceq(HashBytes $bytes)) 'Typed private MATBIN canonical readback differs'
 Need ($back.SourcePath-ceq$m.SourcePath-and$back.ShaderPath-ceq$m.ShaderPath-and$back.Samplers.Count-eq$p.textureBindings.Count+1) 'Private MATBIN source/shader/samplers differ'
 $mp=Join-Path $materialDir ($p.newMatbin+'.matbin');[IO.File]::WriteAllBytes($mp,$bytes);$mn=$templateMember[0].Name.Replace('S[A]_add_Soft',$p.newMatbin);$mi=[int]$ms.start+$i
 Need ($materials.Files.Name-notcontains$mn-and$materials.Files.ID-notcontains$mi) 'Private MATBIN storage identity occupied'
 $materialRows+=@{profile=$p.key;storageId=$mi;fullName=$mn;file=(Pin $mp);mtd=$m.SourcePath;shader=$m.ShaderPath;samplers=@($m.Samplers|ForEach-Object {@{type=$_.Type;path=$_.Path}});refraction=$p.refraction;blend=$p.blend;canonicalReadbackExact=$true}
 $materialUpsert+=@{SourcePath=$mp;FullName=$mn;ExpectedSourceSha256=(HashBytes $bytes);Id=$mi;TemplateName=[IO.Path]::GetFileName($templateMember[0].Name);RequireExactId=$true}
 $i++
}
if($VerifyRecipeOnly){Write-Output "CAPTURE_RECIPE_RESERVATIONS_PASS $i private families";return}
Save (Join-Path $r.output 'shader-upsert.json') @{Entries=$shaderUpsert};Save (Join-Path $r.output 'material-upsert.json') @{Entries=$materialUpsert}
Save (Join-Path $r.output 'manifest.json') @{schema=$r.schema;state='PRIVATE_LOOSE_NATIVE_READBACK_PASS';plan=$r.plan;proof=$r.proof;shaders=$shaderRows;materials=$materialRows;frozenShader=$r.shaders;frozenMaterial=$r.materials;gameplay=$false;merge='Standard semantic member upsert over frozen source base required'}
Write-Output "CAPTURE_PRIVATE_LEAVES_PASS $i complete shader families and $i typed MATBINs"
