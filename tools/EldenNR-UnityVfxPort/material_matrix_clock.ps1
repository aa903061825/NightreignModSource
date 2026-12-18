[CmdletBinding()]
param([Parameter(Mandatory)][ValidateSet('Extract','Build','Pack')][string]$Mode,[Parameter(Mandatory)][string]$Recipe)
$ErrorActionPreference='Stop';Set-StrictMode -Version Latest
$r=Get-Content -LiteralPath $Recipe -Raw -Encoding utf8|ConvertFrom-Json
if($r.schema-cne'EldenNR.UnityVfx.MatrixClock.v1'){throw 'Unknown opt-in matrix-clock recipe'}
function HashBytes([byte[]]$b){[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($b)).ToLowerInvariant()}
function CheckPin($p){if((Get-FileHash -LiteralPath $p.path).Hash.ToLowerInvariant()-cne$p.sha256){throw "Changed matrix clock input $($p.path)"}}
function Save($p,$v){[IO.File]::WriteAllText($p,($v|ConvertTo-Json -Depth 75),[Text.UTF8Encoding]::new($false))}
if($Mode-ceq'Extract'){
 CheckPin $r.frozenPacked;CheckPin $r.soulsFormats;CheckPin $r.oodle
 $frozen=Get-Content -LiteralPath $r.frozenPacked.path -Raw -Encoding utf8|ConvertFrom-Json
 Add-Type -Path $r.soulsFormats.path;[void][Runtime.InteropServices.NativeLibrary]::Load($r.oodle.path)
 $dir=Join-Path $r.output 'actual-v12';[void][IO.Directory]::CreateDirectory($dir);$rows=@()
 foreach($family in $frozen.shaderMembers){
  CheckPin $family.file;$bnd=[SoulsFormats.BND4]::Read([IO.File]::ReadAllBytes($family.file.path))
  foreach($leaf in $bnd.Files|Where-Object {$_.Name-ceq($family.privateFamily+'_Fwd.vpo')-or$_.Name-ceq($family.privateFamily+'_Fwd@[cl].vpo')}){
   $path=Join-Path $dir ($leaf.Name);if(Test-Path -LiteralPath $path){throw 'Fresh actual V12 extraction required'}
   [IO.File]::WriteAllBytes($path,$leaf.Bytes);$rows+=@{family=$family.privateFamily;privateName=$leaf.Name;sourceName=$leaf.Name.Replace($family.privateFamily,'S[A]_Soft_NoLight');id=$leaf.ID;file=@{path=$path;sha256=(HashBytes $leaf.Bytes)}}
  }
 }
 if($rows.Count-ne30){throw 'Exactly 30 actual V12 non-skinned Forward VPOs required'}
 Save (Join-Path $r.output 'actual-vertices.json') @{schema=$r.schema;state='ACTUAL_V12_TYPED_VERTEX_PINS';frozenPacked=$r.frozenPacked;programs=$rows}
 Write-Output 'MATRIX_CLOCK_ACTUAL_V12_EXTRACTED 30'
}elseif($Mode-ceq'Build'){
 & $r.python -B -X utf8 (Join-Path $PSScriptRoot 'material_matrix_clock.py') prepare $Recipe
 if($LASTEXITCODE-ne0){throw 'Matrix-clock preparation failed'}
 $planPath=Join-Path $r.output 'plan.json';$plan=Get-Content -LiteralPath $planPath -Raw -Encoding utf8|ConvertFrom-Json
 Add-Type -Path (Join-Path $PSScriptRoot '../EldenNR-ShaderAdapter/DxcBridge.cs');$i=0
 foreach($item in $plan.compile){if(Test-Path -LiteralPath $item.output){throw 'Fresh matrix-clock program required'};[DxcBridge]::AssembleAndValidate($r.sdk,$item.ir,$item.output,$item.rootSignature);$i++;if($i%4-eq0){Write-Output "MATRIX_CLOCK_SDK_VALIDATED $i/30"}}
 & $r.python -B -X utf8 (Join-Path $PSScriptRoot 'material_matrix_clock.py') verify $planPath
 if($LASTEXITCODE-ne0){throw 'Matrix-clock compiled inverse failed'}
}else{
 CheckPin $r.packRecipe;& (Join-Path $PSScriptRoot 'material_display_contract_pack.ps1') -Recipe $r.packRecipe.path
}
