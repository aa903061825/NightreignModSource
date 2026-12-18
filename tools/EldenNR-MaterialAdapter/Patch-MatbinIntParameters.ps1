[CmdletBinding()]
param([Parameter(Mandatory)][string]$Config)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$c=Get-Content -LiteralPath $Config -Raw -Encoding utf8|ConvertFrom-Json
$isBoolean=$c.schema -ceq 'EldenNR.MatbinBoolParameters.v1'
$isFloat=$c.schema -ceq 'EldenNR.MatbinFloatParameters.v1'
if(!$isBoolean -and !$isFloat -and $c.schema -cne 'EldenNR.MatbinIntParameters.v1'){throw 'Unsupported schema'}
[Reflection.Assembly]::LoadFrom($c.libraryPath)|Out-Null
$parameterType=if($isBoolean){[SoulsFormats.MATBIN+ParamType]::Bool}elseif($isFloat){[SoulsFormats.MATBIN+ParamType]::Float}else{[SoulsFormats.MATBIN+ParamType]::Int}
$valueWidth=if($isBoolean){1}else{4}
function Hash([byte[]]$b){[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($b)).ToLowerInvariant()}
function Same([byte[]]$a,[byte[]]$b){(Hash $a) -ceq (Hash $b)}
function Scalar($v){
 if($isBoolean){if($v -isnot [bool]){throw 'Boolean edits require JSON true/false values'};return [bool]$v}
 if($isFloat){
  if($v -is [bool] -or $v -is [string] -or $v -is [Array] -or $null -eq $v){throw 'Float edits require finite JSON numbers'}
  $f=[single]$v
  if(![single]::IsFinite($f)){throw 'Float edits require finite float32 values'}
  return $f
 }
 return [int]$v
}
function ScalarSame($a,$b){if($isFloat){return [BitConverter]::SingleToInt32Bits([single]$a) -eq [BitConverter]::SingleToInt32Bits([single]$b)};return $a -eq $b}
foreach($p in @($c.output,$c.report)){if(Test-Path -LiteralPath $p){throw "Protected existing output: $p"}}
if([IO.Path]::GetFullPath($c.source) -ieq [IO.Path]::GetFullPath($c.output)){throw 'Source cannot be output'}
$bytes=[IO.File]::ReadAllBytes($c.source)
if((Hash $bytes) -cne $c.expectedSourceSha256){throw 'Source hash mismatch'}
$source=[SoulsFormats.MATBIN]::Read($bytes)
$model=[SoulsFormats.MATBIN]::Read($bytes)
if($source.ShaderPath -cne $c.expectedShader){throw 'Shader preimage mismatch'}
if(!(Same $source.Write() $bytes)){throw 'Source requires noncanonical preservation; this entry refuses reserialization'}
$seen=@{};$offsets=@{}
foreach($e in $c.edits){
 if($seen.ContainsKey($e.name)){throw 'Duplicate parameter selector'}
 $seen[$e.name]=$true
 $match=@($model.Params|Where-Object Name -CEQ $e.name)
 $expectedValue=Scalar $e.expectedValue
 $newValue=Scalar $e.value
 if($match.Count -ne 1 -or $match[0].Type -ne $parameterType -or !(ScalarSame $match[0].Value $expectedValue)){throw 'Typed parameter preimage mismatch'}
 if(ScalarSame $expectedValue $newValue){throw 'No-op parameter edit'}
 $index=$model.Params.IndexOf($match[0])
 # MAB version 2 uses a 0x38-byte header and 0x28-byte parameter records.
 if([BitConverter]::ToInt32($bytes,4) -ne 2 -or [BitConverter]::ToInt32($bytes,28) -ne $model.Params.Count){throw 'Unsupported material record contract'}
 $offset=[BitConverter]::ToInt64($bytes,0x38+$index*0x28+8)
 if($offset -lt 0 -or $offset+$valueWidth -gt $bytes.Length){throw 'Serialized scalar location out of range'}
 $rawValue=if($isBoolean){[bool]$bytes[[int]$offset]}elseif($isFloat){[BitConverter]::ToSingle($bytes,[int]$offset)}else{[BitConverter]::ToInt32($bytes,[int]$offset)}
 if(!(ScalarSame $rawValue $expectedValue)){throw 'Serialized scalar location mismatch'}
 $offsets[$e.name]=[int]$offset
 $match[0].Value=$newValue
}
if($seen.Count -eq 0){throw 'No edits'}
[byte[]]$output=$model.Write()
if($output.Length -ne $bytes.Length){throw 'Undeclared size change'}
$changed=@();$allowed=@{}
foreach($offset in $offsets.Values){foreach($i in $offset..($offset+$valueWidth-1)){$allowed[$i]=$true}}
for($i=0;$i -lt $bytes.Length;$i++){if($bytes[$i] -ne $output[$i]){if(!$allowed.ContainsKey($i)){throw 'Undeclared raw byte change'};$changed+=$i}}
$check=[SoulsFormats.MATBIN]::Read($output)
foreach($e in $c.edits){
 $match=@($check.Params|Where-Object Name -CEQ $e.name)
 $newValue=Scalar $e.value
 $expectedValue=Scalar $e.expectedValue
 if($match.Count -ne 1 -or $match[0].Type -ne $parameterType -or !(ScalarSame $match[0].Value $newValue)){throw 'Parameter readback mismatch'}
 $match[0].Value=$expectedValue
}
if(!(Same $check.Write() $bytes)){throw 'Raw inverse mismatch'}
foreach($p in @($c.output,$c.report)){[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($p)))|Out-Null}
[IO.File]::WriteAllBytes($c.output,$output)
if(!(Same ([IO.File]::ReadAllBytes($c.output)) $output)){throw 'Disk readback mismatch'}
if(!(Same ([IO.File]::ReadAllBytes($c.source)) $bytes)){throw 'Source changed during patch'}
[ordered]@{schema=$c.schema;status='PASS';source=$c.source;sourceSha256=(Hash $bytes);output=$c.output;outputSha256=(Hash $output);edits=@($c.edits);parameterType=$parameterType.ToString();valueWidthBytes=$valueWidth;parameterOffsets=$offsets;changedByteOffsets=$changed;rawInverseExact=$true;shaderSamplersAndOtherParametersByteExact=$true;gameplay='NOT_RUN'}|ConvertTo-Json -Depth 9|Set-Content -LiteralPath $c.report -Encoding utf8
$kind=if($isBoolean){'BOOLEAN'}elseif($isFloat){'FLOAT'}else{'INTEGER'}
Write-Output "MATBIN_${kind}_PARAMETERS_PASS $($seen.Count)"
