param([Parameter(Mandatory)][string]$Recipe,[switch]$CompilePrepared)
$ErrorActionPreference='Stop'
$r=Get-Content -Raw -LiteralPath $Recipe|ConvertFrom-Json
if(!$CompilePrepared){& $r.python '-X' 'utf8' (Join-Path $PSScriptRoot 'material_build.py') prepare $Recipe;if($LASTEXITCODE -ne 0){throw 'Source SFX shader preparation failed'}}
$planPath=Join-Path $r.output 'plan.json'
$plan=Get-Content -Raw -LiteralPath $planPath|ConvertFrom-Json
Add-Type -Path (Join-Path $PSScriptRoot '../EldenNR-ShaderAdapter/DxcBridge.cs')
$i=0
foreach($item in $plan.compile){
 if($null -ne $item.PSObject.Properties['reused']){continue}
 if(Test-Path -LiteralPath $item.output){throw 'Fresh compiled shader output required'}
 [DxcBridge]::AssembleAndValidate($r.sdk,$item.ir,$item.output,$item.rootSignature)
 $i++;if($i%8 -eq 0){Write-Output "VFX_NATIVE_VALIDATED $i/$($plan.compile.Count)"}
}
Write-Output "VFX_NATIVE_UNCHANGED_PROOF_REUSED $(@($plan.compile|Where-Object {$null -ne $_.PSObject.Properties['reused']}).Count)"
& $r.python '-X' 'utf8' (Join-Path $PSScriptRoot 'material_build.py') verify $planPath
if($LASTEXITCODE -ne 0){throw 'Compiled source SFX shader readback failed'}
