[CmdletBinding()]
param([Parameter(Mandatory)][string]$Config)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$c=Get-Content -LiteralPath $Config -Raw -Encoding utf8 | ConvertFrom-Json
Add-Type -Path $c.libraryPath
function Hash([byte[]]$b) { [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($b)).ToLowerInvariant() }
if(Test-Path -LiteralPath $c.output){throw 'Output already exists'}
$bytes=[IO.File]::ReadAllBytes($c.source)
if((Hash $bytes) -ne $c.expectedSourceSha256){throw 'Source hash mismatch'}
$source=[SoulsFormats.MATBIN]::Read($bytes)
$model=[SoulsFormats.MATBIN]::Read($bytes)
if($model.ShaderPath -cne $c.expectedShader){throw 'Shader preimage mismatch'}
$seen=@{}
foreach($e in $c.edits){
 if($seen.ContainsKey($e.type)){throw 'Duplicate sampler selector'}
 $seen[$e.type]=$true
 $sampler=@($model.Samplers|Where-Object Type -CEQ $e.type)
 if($sampler.Count -ne 1 -or $sampler[0].Path -cne $e.expectedPath){throw 'Sampler preimage mismatch'}
 if([string]::IsNullOrWhiteSpace($e.path)){throw 'Empty target path'}
 $sampler[0].Path=$e.path
}
if($seen.Count -eq 0){throw 'No edits'}
$output=$model.Write()
$check=[SoulsFormats.MATBIN]::Read($output)
foreach($e in $c.edits){
 $sampler=@($check.Samplers|Where-Object Type -CEQ $e.type)
 if($sampler.Count -ne 1 -or $sampler[0].Path -cne $e.path){throw 'Sampler readback mismatch'}
 $sampler[0].Path=$e.expectedPath
}
if((Hash $check.Write()) -ne (Hash $source.Write())){throw 'Undeclared material changes'}
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $c.output)|Out-Null
[IO.File]::WriteAllBytes($c.output,$output)
if((Hash ([IO.File]::ReadAllBytes($c.output))) -ne (Hash $output)){throw 'Disk readback mismatch'}
@{status='PASS';source=$c.source;sourceSha256=(Hash $bytes);output=$c.output;outputSha256=(Hash $output);edits=$c.edits;shader=$source.ShaderPath;inverseCanonicalVerified=$true;diskReadbackVerified=$true}|ConvertTo-Json -Depth 8|Set-Content -LiteralPath $c.report -Encoding utf8
Write-Output "MATBIN_SAMPLERS_PASS $($seen.Count)"
