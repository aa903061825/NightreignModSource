[CmdletBinding()]
param([Parameter(Mandatory)][string]$Recipe,[switch]$CompilePrepared,[switch]$Resume)
$ErrorActionPreference='Stop'
$r=Get-Content -LiteralPath $Recipe -Raw -Encoding utf8|ConvertFrom-Json
if($r.schema-cne'EldenNR.UnityVfx.CapturedMaterials.v1'){throw 'Unknown captured source shader recipe'}
if(!$CompilePrepared){& $r.python -B -X utf8 (Join-Path $PSScriptRoot 'material_captured.py') prepare $Recipe;if($LASTEXITCODE){throw 'Source capture shader preparation failed'}}
$plan=Get-Content -LiteralPath (Join-Path $r.output 'plan.json') -Raw -Encoding utf8|ConvertFrom-Json
Add-Type -Path (Join-Path $PSScriptRoot '../EldenNR-ShaderAdapter/DxcBridge.cs')
$i=0
foreach($item in $plan.compile){
 if(Test-Path -LiteralPath $item.output){if(!$Resume){throw 'Fresh native compiled output required'};continue}
 [DxcBridge]::AssembleAndValidate($r.sdk,$item.ir,$item.output,$item.rootSignature)
 $i++;if($i%4-eq0){Write-Output "CAPTURE_SDK_VALIDATED $i/$($plan.compile.Count)"}
}
& $r.python -B -X utf8 (Join-Path $PSScriptRoot 'material_captured.py') verify (Join-Path $r.output 'plan.json')
if($LASTEXITCODE){throw 'Compiled source capture shader readback failed'}
