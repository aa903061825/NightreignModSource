param([Parameter(Mandatory)][string]$Recipe)
$ErrorActionPreference='Stop'
$r=Get-Content -LiteralPath $Recipe -Raw -Encoding UTF8 | ConvertFrom-Json
& $r.python -X utf8 (Join-Path $PSScriptRoot 'material_display_contract.py') prepare $Recipe
if($LASTEXITCODE -ne 0){throw 'Display contract preparation failed'}
$planPath=Join-Path $r.output 'plan.json'
$plan=Get-Content -LiteralPath $planPath -Raw -Encoding UTF8 | ConvertFrom-Json
Add-Type -Path (Join-Path $PSScriptRoot '../EldenNR-ShaderAdapter/DxcBridge.cs')
$i=0
foreach($item in $plan.compile){
 if(Test-Path -LiteralPath $item.output){throw 'Fresh compiled display program required'}
 [DxcBridge]::AssembleAndValidate($r.sdk,$item.ir,$item.output,$item.rootSignature)
 $i++;if($i%8 -eq 0){Write-Output "PRIVATE_DISPLAY_VALIDATED $i/$($plan.compile.Count)"}
}
& $r.python -X utf8 (Join-Path $PSScriptRoot 'material_display_contract.py') verify $planPath
if($LASTEXITCODE -ne 0){throw 'Compiled display contract readback failed'}
