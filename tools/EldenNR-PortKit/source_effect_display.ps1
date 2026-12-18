param([Parameter(Mandatory)][string]$CandidateRoot,[Parameter(Mandatory)][string]$ProfilePath,[Parameter(Mandatory)][string]$OutputRoot)
$ErrorActionPreference='Stop';Set-StrictMode -Version Latest
$p=Get-Content -LiteralPath $ProfilePath -Raw -Encoding UTF8|ConvertFrom-Json
if($p.schema-ne'EldenNR.SourceEffectDisplayAudit.v1'){throw 'Unknown source display audit profile'}
if(Test-Path -LiteralPath $OutputRoot){throw 'Fresh source display audit output required'}
foreach($pin in @($p.soulsFormats,$p.oodle)){
 if((Get-FileHash -LiteralPath $pin.path -Algorithm SHA256).Hash.ToLowerInvariant()-cne$pin.sha256){throw 'Changed native reader dependency'}
}
Add-Type -Path $p.soulsFormats.path;[void][Runtime.InteropServices.NativeLibrary]::Load($p.oodle.path)
[IO.Directory]::CreateDirectory($OutputRoot)|Out-Null
$library=[SoulsFormats.BND4]::Read((Join-Path $CandidateRoot $p.shaderLibraryRelative))
$actual=@();$errors=@();$index=0
foreach($family in $p.families){
 $outer=@($library.Files|Where-Object Name -CEQ $family.fullName)
 if($outer.Count-ne1-or$outer[0].ID-ne$family.storageId){$errors+='Missing or wrong native family identity: '+$family.privateFamily;continue}
 $inner=[SoulsFormats.BND4]::Read($outer[0].Bytes)
 foreach($expected in $family.members){
  $member=@($inner.Files|Where-Object Name -CEQ $expected.privateName)
  if($member.Count-ne1){$errors+='Missing native display member: '+$expected.privateName;continue}
  $path=Join-Path $OutputRoot ('program-'+$index+$(if($expected.operation-ceq'pixel'){'.ppo'}else{'.vpo'}));$index++
  [IO.File]::WriteAllBytes($path,$member[0].Bytes)
  $contract='AffineIdentity'
  if($expected.PSObject.Properties.Name -contains 'vertexContract'){$contract=$expected.vertexContract}
  $actual+=@{family=$family.privateFamily;privateName=$expected.privateName;operation=$expected.operation;legalKeys=$expected.legalKeys;path=$path;expectedSha256=$expected.sha256;memberId=$member[0].ID;vertexContract=$contract}
 }
}
$actualClock=$null
if($p.PSObject.Properties.Name -contains 'matrixClock'){
 $clock=$p.matrixClock
 $bank=[SoulsFormats.BND4]::Read((Join-Path $CandidateRoot $clock.fxrLibraryRelative))
 $leaf=@($bank.Files|Where-Object Name -CEQ $clock.fullName)
 if($leaf.Count-ne1-or$leaf[0].ID-ne$clock.storageId){$errors+='Missing or wrong matrix-clock FXR identity'}
 else{
  $fxrPath=Join-Path $OutputRoot 'actual-matrix-clock.fxr'
  [IO.File]::WriteAllBytes($fxrPath,$leaf[0].Bytes)
  $actualClock=@{path=$fxrPath;expectedSha256=$clock.sha256;memberId=$leaf[0].ID}
 }
}
$receipt=@{schema='EldenNR.SourceEffectDisplayActualPrograms.v1';candidate=[IO.Path]::GetFullPath($CandidateRoot);profile=[IO.Path]::GetFullPath($ProfilePath);programs=$actual;errors=$errors;matrixClock=$actualClock}
$receiptPath=Join-Path $OutputRoot 'actual-programs.json'
[IO.File]::WriteAllText($receiptPath,($receipt|ConvertTo-Json -Depth 30),[Text.UTF8Encoding]::new($false))
Write-Output "SOURCE_DISPLAY_PROGRAMS_EXPORTED $($actual.Count)"
