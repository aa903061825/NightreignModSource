[CmdletBinding()]
param([Parameter(Mandatory)][string]$Plan,[Parameter(Mandatory)][string]$Proof,[Parameter(Mandatory)][string]$Output,[Parameter(Mandatory)][string]$SoulsFormats)
$ErrorActionPreference='Stop';Set-StrictMode -Version Latest
function Need($b,[string]$m){if(!$b){throw $m}}
function HashBytes([byte[]]$b){[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($b)).ToLowerInvariant()}
function Pin($p){Need ((Get-FileHash -LiteralPath $p.path).Hash.ToLowerInvariant()-ceq$p.sha256) "Changed pinned input $($p.path)";return ,([IO.File]::ReadAllBytes($p.path))}
function FilePin([string]$p){@{path=[IO.Path]::GetFullPath($p);sha256=(Get-FileHash -LiteralPath $p).Hash.ToLowerInvariant();bytes=(Get-Item -LiteralPath $p).Length}}
function Save([string]$p,$v){[IO.File]::WriteAllText($p,($v|ConvertTo-Json -Depth 50),[Text.UTF8Encoding]::new($false))}
Need (!(Test-Path -LiteralPath $Output)) 'Fresh exposure pack output required'
$planData=Get-Content -LiteralPath $Plan -Raw -Encoding utf8|ConvertFrom-Json
$proofData=Get-Content -LiteralPath $Proof -Raw -Encoding utf8|ConvertFrom-Json
Need ($proofData.state-ceq'NATIVE_STATIC_PASS_GAMEPLAY_PENDING'-and$proofData.programs.Count-eq28) 'Actual changed pixel SDK/inverse/interface proof required'
Need ($planData.exposureDelta.changedFamilies-eq15-and$planData.exposureDelta.changedPixelMembers-eq30-and$planData.exposureDelta.vertexProgramsUnchanged) 'Frozen native exposure scope differs'
$old=Get-Content -LiteralPath $planData.frozenPacked.path -Raw -Encoding utf8|ConvertFrom-Json;[void](Pin $planData.frozenPacked)
Add-Type -Path $SoulsFormats
[IO.Directory]::CreateDirectory($Output)|Out-Null
$shaderDir=Join-Path $Output 'shader';[IO.Directory]::CreateDirectory($shaderDir)|Out-Null
$shaderRows=@();$delta=@();$entries=@();$details=@()
foreach($profile in $planData.profiles){
 $before=@($old.shaderMembers|Where-Object privateFamily -CEQ $profile.privateFamily);Need ($before.Count-eq1) 'Ambiguous frozen V7 private family'
 if($profile.blend-ne2){$shaderRows+=$before[0];continue}
 Need ($profile.exposurePatched-and$profile.storageId-eq$before[0].storageId) 'Unexpected private shader identity change'
 $bundle=[SoulsFormats.BND4]::Read((Pin $before[0].file));Need ($bundle.Files.Count-eq36) 'Complete frozen native family required'
 $protected=@{};$updated=0;$rows=@()
 foreach($f in $bundle.Files){
  $protected[$f.Name]=@{id=$f.ID;flags=$f.Flags;sha256=(HashBytes $f.Bytes)}
  $member=@($profile.members|Where-Object privateName -CEQ $f.Name);Need ($member.Count-eq1) 'Private member coverage differs'
  $beforeHash=HashBytes $f.Bytes
  if($member[0].operation-ceq'pixel'){
   $program=@($proofData.programs|Where-Object output -CEQ $member[0].output);Need ($program.Count-eq1) 'Actual changed native pixel program missing'
   $bytes=[IO.File]::ReadAllBytes($member[0].output)
   Need ((HashBytes $bytes)-ceq$program[0].sha256-and$program[0].originalPixelInterfaceExact-and$program[0].originalNativeRootExact) 'Changed pixel byte/interface/root differs'
   Need ((HashBytes $bytes)-cne$beforeHash) 'Exposure pixel unexpectedly unchanged'
   $f.Bytes=$bytes;$updated++
  }else{
   Need ((Get-FileHash -LiteralPath $member[0].output).Hash.ToLowerInvariant()-ceq$beforeHash) 'Unrelated VS/metadata/member differs from frozen V7'
  }
  $rows+=@{name=$f.Name;id=$f.ID;flags=$f.Flags;beforeSha256=$beforeHash;afterSha256=(HashBytes $f.Bytes);operation=$member[0].operation;changed=($beforeHash-cne(HashBytes $f.Bytes))}
 }
 Need ($updated-eq2) 'Exactly two pixel members must change in each target family'
 $bytes=$bundle.Write();$read=[SoulsFormats.BND4]::Read($bytes)
 Need ($read.Files.Count-eq36) 'Written family member count differs'
 foreach($f in $read.Files){
  Need ($protected.ContainsKey($f.Name)) 'Written private member name changed'
  $p=$protected[$f.Name];Need ($f.ID-eq$p.id-and$f.Flags-eq$p.flags) 'Written private member identity/flags changed'
  $expected=@($rows|Where-Object name -CEQ $f.Name);Need ($expected.Count-eq1-and(HashBytes $f.Bytes)-ceq$expected[0].afterSha256) 'Typed written shader member readback differs'
 }
 $path=Join-Path $shaderDir ($profile.privateFamily+'.shaderbdle');[IO.File]::WriteAllBytes($path,$bytes)
 $row=@{fullName=$before[0].fullName;storageId=[int]$before[0].storageId;sourceFamily=$before[0].sourceFamily;privateFamily=$profile.privateFamily;members=36;file=(FilePin $path)}
 $shaderRows+=$row;$delta+=@{before=$before[0];after=$row;changedPixelMembers=2;protectedNonPixelMembers=34;sourceNamesIdsFlagsExact=$true;nativeTypedReadbackExact=$true}
 $details+=@{family=$profile.privateFamily;members=$rows}
 $entries+=@{SourcePath=$path;ExpectedSourceSha256=$row.file.sha256;FullName=$row.fullName;Id=$row.storageId;RequireExactId=$true}
}
Need ($delta.Count-eq15-and$entries.Count-eq15-and$shaderRows.Count-eq17) 'Final exposure family coverage differs'
$manifest=@{schema='EldenNR.UnityVfx.ExposureLoosePack.v1';state='NATIVE_EXPOSURE_FAMILIES_TYPED_READBACK_PASS';plan=(FilePin $Plan);proof=(FilePin $Proof);frozenPacked=$planData.frozenPacked;
 shaderMembers=$shaderRows;shaderDelta=$delta;materialMembers=$old.materialMembers;sourcePsBindings=$old.sourcePsBindings;
 sourceMaterialBindingsReused=$true;allVertexAndMetadataMembersExact=$true;preservedNonPixelMembers=510;changedPixelMembers=30;memberDetails=$details;
 factor='round_ne(b2.FC_BlendMode)==2 ? 1 : b8.SC_PreExposure';mergePolicy='Root replaces fifteen existing loose private family leaves; no shared shader container or MATBIN emitted';
 mainFxrUnchanged=$true;sourceHdrAlphaLifetimeClockUnchanged=$true;rendererCandidateCppExact=$false;gameplay=$false}
Save (Join-Path $Output 'manifest.json') $manifest
Save (Join-Path $Output 'shaderbdle.shaderbdlebnd.dcx.upsert.json') @{Entries=$entries}
Write-Output 'V8_NATIVE_EXPOSURE_LOOSE_PASS families=15 changedPixels=30 protectedNonPixelMembers=510'
