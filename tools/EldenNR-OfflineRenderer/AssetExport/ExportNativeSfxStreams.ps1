param([Parameter(Mandatory)][string]$ResourceManifest,[Parameter(Mandatory)][string]$Output,[string]$SoulsFormats=(Join-Path $PSScriptRoot '../../FlverMergeTool/bin/Release/net8.0/SoulsFormats.dll'))
# Export the actual packed FLVER buffers. No conversion through the browser mesh.
$ErrorActionPreference='Stop';Set-StrictMode -Version Latest
[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false)
if(Test-Path -LiteralPath $Output){throw 'Fresh native stream output required'}
[Reflection.Assembly]::LoadFrom([IO.Path]::GetFullPath($SoulsFormats))|Out-Null
$input=Get-Content -LiteralPath $ResourceManifest -Raw -Encoding utf8|ConvertFrom-Json
if($input.schema -ne 'EldenNR.NativeXiaoyuResources.v1' -or -not$input.sourceReadOnly -or $input.missing.Count){throw 'Verified final resource manifest required'}
function HashBytes([byte[]]$b){[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($b)).ToLowerInvariant()}
function WriteBlob([string]$path,[byte[]]$b){[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($path))|Out-Null;[IO.File]::WriteAllBytes($path,$b);$read=[IO.File]::ReadAllBytes($path);if((HashBytes $read)-cne(HashBytes $b)){throw 'Written stream differs'};return @{path=[IO.Path]::GetRelativePath($Output,$path).Replace('\','/');sha256=(HashBytes $b);bytes=$b.Length}}
$flags=[Reflection.BindingFlags]'Instance,NonPublic,Public';$type=[SoulsFormats.FLVER2+VertexBuffer]
$fields=@{};foreach($name in @('VertexCount','VertexSize','BufferOffset')){$field=$type.GetField($name,$flags);if(-not$field -or $field.FieldType-ne[int]){throw 'This SoulsFormats version does not expose the checked original stream metadata'};$fields[$name]=$field}
[IO.Directory]::CreateDirectory($Output)|Out-Null;$models=@();$total=0
foreach($source in $input.resources|Where-Object kind -eq model){
 $bytes=[IO.File]::ReadAllBytes($source.path);if((HashBytes $bytes)-cne$source.sha256){throw 'Source model pin mismatch'}
 if($bytes.Length-lt128 -or [Text.Encoding]::ASCII.GetString($bytes,0,6)-cne"FLVER`0" -or $bytes[6]-ne76){throw 'Only original little-endian PC FLVER supported'}
 $f=[SoulsFormats.FLVER2]::Read($bytes);$dataOffset=[BitConverter]::ToInt32($bytes,12);$dataLength=[BitConverter]::ToInt32($bytes,16)
 if($dataOffset-lt128 -or $dataLength-lt0 -or ([long]$dataOffset+$dataLength)-gt$bytes.Length){throw 'FLVER source data range invalid'}
 $model=[IO.Path]::GetFileNameWithoutExtension($source.name);$meshes=@();$mi=0
 foreach($mesh in $f.Meshes){
  $streams=@();$vi=0;$positionChecks=0
  foreach($vb in $mesh.VertexBuffers){
   if($vb.EdgeCompressed){throw 'Edge-compressed buffers require their original decoder'}
   $count=[int]$fields.VertexCount.GetValue($vb);$stride=[int]$fields.VertexSize.GetValue($vb);$off=[int]$fields.BufferOffset.GetValue($vb)
   $length=[long]$count*$stride;$start=[long]$dataOffset+$off
   if($count-ne$mesh.Vertices.Count -or $stride-le0 -or $off-lt0 -or $start+$length-gt$bytes.Length){throw 'Original FLVER stream bounds invalid'}
   $raw=[byte[]]::new($length);[Array]::Copy($bytes,$start,$raw,0,$length)
   $members=@();$memberOffset=0
   foreach($m in $f.BufferLayouts[$vb.LayoutIndex]){
    $members+=@{semantic=$m.Semantic.ToString();semanticValue=[int]$m.Semantic;index=$m.Index;type=$m.Type.ToString();typeValue=[int]$m.Type;offset=$memberOffset;bytes=$m.Size;declaredStream=$m.Stream;specialModifier=$m.SpecialModifier}
    if($m.Semantic.ToString()-eq'Position' -and $m.Type.ToString()-eq'Float3'){
     for($k=0;$k-lt$count;$k++){$p=$mesh.Vertices[$k].Position;$xyz=@($p.X,$p.Y,$p.Z);for($c=0;$c-lt3;$c++){if([BitConverter]::ToInt32($raw,$k*$stride+$memberOffset+$c*4)-ne[BitConverter]::SingleToInt32Bits([single]$xyz[$c])){throw 'Raw position stream does not match independent SoulsFormats decoding'}};$positionChecks++}
    }
    $memberOffset+=$m.Size
   }
   if($memberOffset-ne$stride){throw 'Original layout stride differs from source buffer'}
   $blob=WriteBlob (Join-Path $Output "$model/mesh-$mi/vb-$vi.bin") $raw
   $streams+=@{slot=$vi;originalBufferIndex=$vb.BufferIndex;layoutIndex=$vb.LayoutIndex;stride=$stride;vertices=$count;sourceByteOffset=$start;sourceByteLength=$length;members=$members;blob=$blob};$vi++
  }
  if($positionChecks-ne$mesh.Vertices.Count){throw 'Each exported vertex must have one independently checked native float3 position'}
  $triangles=[Collections.Generic.List[int]]::new();$faceSets=@()
  foreach($face in $mesh.FaceSets|Where-Object {[uint32]$_.Flags-eq0}){
   $native=$face.Triangulate($false);$first=$triangles.Count
   for($i=0;$i+2-lt$native.Count;$i+=3){$a=$native[$i];$b=$native[$i+1];$c=$native[$i+2];if($a-eq$b -or $b-eq$c -or $a-eq$c){continue};foreach($idx in @($a,$b,$c)){if($idx-lt0 -or $idx-ge$mesh.Vertices.Count){throw 'Native triangle index outside source vertex range'};$triangles.Add($idx)}}
   $faceSets+=@{start=$first;count=$triangles.Count-$first;nativeTriangleStrip=$face.TriangleStrip;cullBackfaces=$face.CullBackfaces;flags=[uint32]$face.Flags}
  }
  if(-not$triangles.Count){throw 'No original flag-zero triangles to draw'}
  $ib=[byte[]]::new($triangles.Count*4);[Buffer]::BlockCopy($triangles.ToArray(),0,$ib,0,$ib.Length)
  $indexBlob=WriteBlob (Join-Path $Output "$model/mesh-$mi/indices.bin") $ib
  $meshes+=@{meshIndex=$mi;materialIndex=$mesh.MaterialIndex;material=$f.Materials[$mesh.MaterialIndex].MTD;nodeIndex=$mesh.NodeIndex;weighted=$mesh.UseBoneWeights;bonePalette=@($mesh.BoneIndices);vertices=$mesh.Vertices.Count;positionReadbackChecks=$positionChecks;streams=$streams;indices=@{count=$triangles.Count;stride=4;topology='TriangleList';blob=$indexBlob};faceSets=$faceSets};$mi++;$total++
 }
 $models+=@{name=$model;source=$source;header=$f.Header;nodes=@($f.Nodes);meshes=$meshes;packedVertexBytesPreserved=$true;indices='Original flag-zero face sets triangulated by SoulsFormats, preserving winding; uint32 re-encoding only'}
}
$result=@{schema='EldenNR.NativeSfxStreams.v1';resourceManifest=@{path=[IO.Path]::GetFullPath($ResourceManifest);sha256=(HashBytes ([IO.File]::ReadAllBytes($ResourceManifest)))};library=@{path=[IO.Path]::GetFullPath($SoulsFormats);sha256=(HashBytes ([IO.File]::ReadAllBytes($SoulsFormats)))};models=$models;sourceReadOnly=$true;allPositionStreamsIndependentlyChecked=$true;GPUExecuted=$false}
[IO.File]::WriteAllText((Join-Path $Output 'streams.json'),($result|ConvertTo-Json -Depth 30),[Text.UTF8Encoding]::new($false))
$roundtrip=Get-Content (Join-Path $Output 'streams.json') -Raw -Encoding utf8|ConvertFrom-Json
if($roundtrip.models.Count-ne$models.Count){throw 'Stream manifest readback failed'}
Write-Output "NATIVE_STREAMS_OK models=$($models.Count) meshes=$total output=$Output"
