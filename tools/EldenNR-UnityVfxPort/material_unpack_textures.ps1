param(
 [Parameter(Mandatory)][string]$Receipt,
 [Parameter(Mandatory)][string]$Output,
 [string]$DecoderDirectory=(Join-Path $PSScriptRoot '../EldenNR-ShaderAdapter/UnitySourceProbe/bin/Release/net10.0'),
 [Parameter(Mandatory)][string]$AllMipDecoder
)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
if(Test-Path -LiteralPath $Output){throw 'Fresh unpack output required'}
$r=Get-Content -Raw -LiteralPath $Receipt|ConvertFrom-Json
$wrapper=[IO.Path]::GetFullPath((Join-Path $DecoderDirectory 'Texture2DDecoderWrapper.dll'))
[Reflection.Assembly]::LoadFrom($wrapper)|Out-Null
[Runtime.InteropServices.NativeLibrary]::Load([IO.Path]::GetFullPath((Join-Path $DecoderDirectory 'Texture2DDecoderNative.dll')))|Out-Null
Add-Type -ReferencedAssemblies $wrapper -CompilerOptions '/nowarn:1701' -TypeDefinition @'
using System;
public static class VfxSourceCrunch {
 public static byte[] Unpack(byte[] source) { return Texture2DDecoder.TextureDecoder.UnpackUnityCrunch(source); }
}
'@
function HashBytes([byte[]]$b){[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($b)).ToLowerInvariant()}
New-Item -ItemType Directory -Path $Output|Out-Null
$rows=@()
foreach($row in $r.rows){
 $meta=Get-Content -Raw -LiteralPath ([IO.Path]::ChangeExtension($row.path,'.typetree.json'))|ConvertFrom-Json
 $bytes=[IO.File]::ReadAllBytes($row.payload)
 if((HashBytes $bytes) -cne $row.payloadSha256){throw 'Stale original texture payload'}
 if($meta.m_TextureFormat -in @(28,29)){
  $base=[VfxSourceCrunch]::Unpack($bytes)
  $blockSize=if($meta.m_TextureFormat -eq 28){8}else{16}
  $expected=0
  for($m=0;$m -lt $meta.m_MipCount;$m++){
   $tw=[Math]::Max(1,$meta.m_Width -shr $m);$th=[Math]::Max(1,$meta.m_Height -shr $m)
   $expected+=[Math]::Max(1,[int][Math]::Ceiling($tw/4))*[Math]::Max(1,[int][Math]::Ceiling($th/4))*$blockSize
  }
  $decodePath=Join-Path $Output ($row.serializedFile+'_'+$row.id+'.decoder.bin')
  & $AllMipDecoder $row.payload $decodePath $meta.m_Width $meta.m_Height $meta.m_MipCount $blockSize
  if($LASTEXITCODE -ne 0){throw 'Existing all-mip Crunch decoder failed'}
  $unpacked=[IO.File]::ReadAllBytes($decodePath)
  if($null -eq $unpacked -or $unpacked.Length -ne $expected){throw "Original Crunch mip-chain extent differs: $($row.name)"}
  if($base.Length -gt $unpacked.Length -or ![System.Linq.Enumerable]::SequenceEqual([byte[]]$base,[byte[]]$unpacked[0..($base.Length-1)])){throw 'All-mip decoder disagrees with installed base-mip decoder'}
 }elseif($meta.m_TextureFormat -in @(3,4,25)){$unpacked=$bytes}else{throw "Unsupported actual source texture format: $($meta.m_TextureFormat)"}
 $dst=Join-Path $Output ($row.serializedFile+'_'+$row.id+'.mips.bin')
 [IO.File]::WriteAllBytes($dst,$unpacked)
 if((HashBytes ([IO.File]::ReadAllBytes($dst))) -cne (HashBytes $unpacked)){throw 'Original texture unpack readback differs'}
 $rows+=@{cab=$row.serializedFile;id=[string]$row.id;name=$row.name;sourcePayload=$row.payload;sourcePayloadSha256=$row.payloadSha256;sourceFormat=$meta.m_TextureFormat;colorSpace=$meta.m_ColorSpace;width=$meta.m_Width;height=$meta.m_Height;mips=$meta.m_MipCount;wrapU=$meta.m_TextureSettings.m_WrapU;wrapV=$meta.m_TextureSettings.m_WrapV;filter=$meta.m_TextureSettings.m_FilterMode;path=$dst;sha256=(HashBytes $unpacked);byteLength=$unpacked.Length}
}
$result=@{schema='EldenNR.UnityVfx.UnpackedTextures.v1';state='SOURCE_MIPS_UNPACKED_AND_REOPENED';rows=$rows;sourceReceipt=$Receipt;decoderWrapper=@{path=$wrapper;sha256=(Get-FileHash -LiteralPath $wrapper).Hash.ToLowerInvariant()};noPixelReencoding=$true;gameplay=$false}
[IO.File]::WriteAllText((Join-Path $Output 'unpacked.json'),($result|ConvertTo-Json -Depth 10),[Text.UTF8Encoding]::new($false))
Write-Output "VfxSourceMips|Textures=$($rows.Count)"
