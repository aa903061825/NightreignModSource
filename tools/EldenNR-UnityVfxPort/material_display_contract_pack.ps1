param([Parameter(Mandatory)][string]$Recipe)
$ErrorActionPreference='Stop';Set-StrictMode -Version Latest
$r=Get-Content -LiteralPath $Recipe -Raw -Encoding UTF8|ConvertFrom-Json
function Need($b,[string]$m){if(!$b){throw $m}}
function HashBytes([byte[]]$b){[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($b)).ToLowerInvariant()}
function CheckPin($p){Need ((Get-FileHash -LiteralPath $p.path -Algorithm SHA256).Hash.ToLowerInvariant()-ceq$p.sha256) "Changed input $($p.path)"}
function Save($p,$v){[IO.File]::WriteAllText($p,($v|ConvertTo-Json -Depth 80),[Text.UTF8Encoding]::new($false))}
function PinFile($p){@{path=[IO.Path]::GetFullPath($p);sha256=(Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLowerInvariant();bytes=(Get-Item -LiteralPath $p).Length}}
Need ($r.schema-ceq'EldenNR.UnityVfx.PrivateDisplayLoosePack.v1') 'Unknown display pack recipe'
Need (!(Test-Path -LiteralPath $r.output)) 'Fresh loose display output required'
CheckPin $r.plan;CheckPin $r.proof;CheckPin $r.actualShaderLibrary;CheckPin $r.soulsFormats;CheckPin $r.oodle
$plan=Get-Content -LiteralPath $r.plan.path -Raw -Encoding UTF8|ConvertFrom-Json
$proof=Get-Content -LiteralPath $r.proof.path -Raw -Encoding UTF8|ConvertFrom-Json
Need ($proof.state-ceq'NATIVE_STATIC_PASS_GAMEPLAY_PENDING'-and$proof.programs.Count-eq$r.expectedChangedPrograms) 'Compiled display scope missing'
Add-Type -Path $r.soulsFormats.path;[void][Runtime.InteropServices.NativeLibrary]::Load($r.oodle.path)
$actual=[SoulsFormats.BND4]::Read($r.actualShaderLibrary.path)
[IO.Directory]::CreateDirectory($r.output)|Out-Null
$rows=@();$entries=@();$details=@();$changed=0;$protected=0
foreach($family in $r.families){
 $files=@($actual.Files|Where-Object Name -CEQ $family.fullName)
 Need ($files.Count-eq1-and$files[0].ID-eq$family.storageId-and(HashBytes $files[0].Bytes)-ceq$family.file.sha256) 'Actual frozen family identity differs'
 $bundle=[SoulsFormats.BND4]::Read($files[0].Bytes)
 Need ($bundle.Files.Count-eq36) 'Soft_NoLight private family size differs'
 $memberRows=@()
 foreach($m in $bundle.Files){
  $before=HashBytes $m.Bytes
  $updates=@($plan.compile|Where-Object { $_.family -ceq $family.privateFamily -and $_.privateName -ceq $m.Name })
  Need ($updates.Count-le1) 'Duplicated display member update'
  if($updates.Count-eq1){
   $update=$updates[0];Need ($update.reference.sha256-ceq$before) 'Actual V10 inner member differs'
   $verified=@($proof.programs|Where-Object { $_.family -ceq $family.privateFamily -and $_.privateName -ceq $m.Name })
   Need ($verified.Count-eq1-and$verified[0].nativeRootExact-and$verified[0].nativeInterfaceExact-and$verified[0].fullCompiledInstructionInverseExact) 'Actual display program proof missing'
   $bytes=[IO.File]::ReadAllBytes($update.output);Need ((HashBytes $bytes)-ceq$verified[0].sha256) 'Compiled display member differs'
   $m.Bytes=$bytes;$changed++
  }else{$protected++}
  $memberRows+=@{name=$m.Name;id=$m.ID;flags=[int]$m.Flags;beforeSha256=$before;sha256=(HashBytes $m.Bytes);changed=$updates.Count-eq1}
 }
 $bytes=$bundle.Write();$read=[SoulsFormats.BND4]::Read($bytes)
 Need ($read.Files.Count-eq36) 'Display family native write count differs'
 foreach($m in $read.Files){$saved=@($memberRows|Where-Object name -CEQ $m.Name);Need ($saved.Count-eq1-and$m.ID-eq$saved[0].id-and[int]$m.Flags-eq$saved[0].flags-and(HashBytes $m.Bytes)-ceq$saved[0].sha256) 'Display family typed readback differs'}
 $path=Join-Path $r.output ($family.privateFamily+'.shaderbdle');[IO.File]::WriteAllBytes($path,$bytes)
 $pin=PinFile $path;$rows+=@{privateFamily=$family.privateFamily;fullName=$family.fullName;storageId=$family.storageId;file=$pin;before=$family.file;members=36}
 $details+=@{family=$family.privateFamily;members=$memberRows}
 $entries+=@{SourcePath=$path;ExpectedSourceSha256=$pin.sha256;FullName=$family.fullName;Id=$family.storageId;RequireExactId=$true;ReplaceExisting=$true}
}
Need ($changed-eq$r.expectedChangedPrograms-and$protected-eq$r.expectedProtectedMembers-and$rows.Count-eq$r.families.Count) 'Actual loose display change/protection counts differ'
Save (Join-Path $r.output 'shaderbdle.shaderbdlebnd.dcx.upsert.json') @{Entries=$entries;PreserveMemberOrder=$true}
Save (Join-Path $r.output 'manifest.json') @{schema='EldenNR.UnityVfx.PrivateDisplayLooseManifest.v1';state='ACTUAL_TYPED_LOOSE_PASS_GAMEPLAY_PENDING';plan=$r.plan;proof=$r.proof;shaderMembers=$rows;memberDetails=$details;changedPrograms=$changed;protectedMembers=$protected;gameplay=$false}
Write-Output "PRIVATE_DISPLAY_LOOSE_PASS families=$($rows.Count) changed=$changed protected=$protected"
