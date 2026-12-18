[CmdletBinding()]
param([Parameter(Mandatory)][string]$ConfigPath)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$c=Get-Content -LiteralPath $ConfigPath -Raw|ConvertFrom-Json
$project=Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$lib=Join-Path $project 'tools/TpfMergeTool/bin/Release/net8.0'
Add-Type -LiteralPath "$lib/SoulsFormats.dll"
[void][Runtime.InteropServices.NativeLibrary]::Load("$lib/oo2core_9_win64.dll")
function Need($v,$m){if(-not$v){throw $m}}
function HashBytes([byte[]]$b){[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($b)).ToLowerInvariant()}
Need (-not(Test-Path -LiteralPath $c.output)-and-not(Test-Path -LiteralPath $c.report)) 'Output/report already exists'
Need ($c.textureName-match'^s[0-9]{5}_a$') 'Explicit five-digit SFX texture name required'
$templateBytes=[IO.File]::ReadAllBytes($c.template);$dds=[IO.File]::ReadAllBytes($c.dds)
Need ((HashBytes $templateBytes)-ceq$c.expectedTemplateSha256-and(HashBytes $dds)-ceq$c.expectedDdsSha256) 'Stale source hash'
$t=[SoulsFormats.TPF]::Read($templateBytes)
Need ($t.Platform-eq[SoulsFormats.TPF+TPFPlatform]::PC-and$t.Textures.Count-eq1) 'Exactly one native PC template texture required'
$old=$t.Textures[0]
Need ($old.Name-ceq$c.templateTextureName-and$old.Format-eq$c.expectedTemplateFormat) 'Native template identity/format differs'
Need ([Text.Encoding]::ASCII.GetString($dds,0,4)-ceq'DDS '-and[Text.Encoding]::ASCII.GetString($dds,84,4)-ceq'DXT5') 'This narrow wrapper supports authored BC3/DXT5 DDS only'
Need ($c.textureFormat-eq5) 'Authored BC3 must use the explicit matching TPF format5'
Need ([BitConverter]::ToInt32($dds,16)-eq$c.width-and[BitConverter]::ToInt32($dds,12)-eq$c.height) 'DDS dimensions differ from declaration'
$n=[SoulsFormats.TPF+Texture]::new($c.textureName,[byte]$c.textureFormat,$old.Flags1,$dds,$t.Platform)
$t.Textures.Clear();$t.Textures.Add($n)
[void][IO.Directory]::CreateDirectory((Split-Path -Parent $c.output));$t.Write($c.output)
$r=[SoulsFormats.TPF]::Read([string]$c.output)
Need ($r.Platform-eq$t.Platform-and$r.Encoding-eq$t.Encoding-and$r.Flag2-eq$t.Flag2) 'Native wrapper header drift'
Need ($r.Textures.Count-eq1-and$r.Textures[0].Name-ceq$c.textureName-and$r.Textures[0].Format-eq5-and$r.Textures[0].Flags1-eq$old.Flags1) 'Texture wrapper readback differs'
Need ((HashBytes $r.Textures[0].Bytes)-ceq$c.expectedDdsSha256) 'DDS payload readback differs'
@{status='PASS';template=$c.template;templateSha256=$c.expectedTemplateSha256;output=$c.output;outputSha256=(Get-FileHash -LiteralPath $c.output).Hash.ToLowerInvariant();ddsSha256=$c.expectedDdsSha256;textureName=$c.textureName;width=$c.width;height=$c.height;format=5;flags1=$old.Flags1;nativeHeaderPreserved=$true;ddsBytesReadbackExact=$true;formatMatchesDds=$true;gameplayVerified=$false}|ConvertTo-Json -Depth 8|Set-Content -LiteralPath $c.report -Encoding utf8
"PACK_SFX_DDS_PASS $($c.textureName)"
