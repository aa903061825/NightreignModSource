param([Parameter(Mandatory=$true)][string]$ConfigPath)
$ErrorActionPreference='Stop'
$c=Get-Content -LiteralPath $ConfigPath -Raw | ConvertFrom-Json
function HashFile($p){(Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLowerInvariant()}
foreach($k in @('source','template')){if((HashFile $c.$k) -ne $c.($k+'Sha256')){throw "Stale $k"}}
if(Test-Path -LiteralPath $c.output){throw 'Output exists'}
[Runtime.InteropServices.NativeLibrary]::Load($c.oodle)|Out-Null
[Reflection.Assembly]::LoadFrom($c.soulsFormats)|Out-Null
$m=[SoulsFormats.FLVER2]::Read($c.source)
$d=[SoulsFormats.FLVER2]::Read($c.template)
if($m.Header.Version -ne 131105 -or $d.Header.Version -ne 131105){throw 'NR FLVER 131105 required'}
$indices=@($c.meshIndices)
if($indices.Count -eq 0 -or @($indices|Select-Object -Unique).Count -ne $indices.Count){throw 'Invalid selection'}
$selected=@(foreach($i in $indices){if($i -lt 0 -or $i -ge $m.Meshes.Count){throw 'Mesh index out of range'};$m.Meshes[$i]})
$jsonOptions=[Text.Json.JsonSerializerOptions]::new();$jsonOptions.IncludeFields=$true;$jsonOptions.MaxDepth=100
function Geometry($model,$meshes){
 $value=[ordered]@{Nodes=$model.Nodes;Skeletons=$model.Skeletons;Dummies=$model.Dummies;Meshes=@($meshes|ForEach-Object {[ordered]@{NodeIndex=$_.NodeIndex;Dynamic=$_.Dynamic;BoneIndices=$_.BoneIndices;Vertices=$_.Vertices;FaceSets=$_.FaceSets;VertexBuffers=@($_.VertexBuffers|ForEach-Object {[ordered]@{LayoutIndex=$_.LayoutIndex;EdgeCompressed=$_.EdgeCompressed}});BoundingBox=$_.BoundingBox}});Layouts=$model.BufferLayouts}
 [Text.Json.JsonSerializer]::Serialize($value,$jsonOptions)
}
$before=Geometry $m $selected
$m.Meshes.Clear();foreach($mesh in $selected){$mesh.MaterialIndex=0;$m.Meshes.Add($mesh)}
$material=$d.Materials[$c.templateMaterialIndex]
$material.MTD=$c.materialMtd
$m.Materials.Clear();$m.Materials.Add($material)
$m.GXLists.Clear();foreach($gx in $d.GXLists){$m.GXLists.Add($gx)}
[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($c.output))|Out-Null
$m.Write($c.output)
$r=[SoulsFormats.FLVER2]::Read($c.output)
$after=Geometry $r $r.Meshes
if($after -cne $before){[IO.File]::WriteAllText($c.report+'.before.json',$before);[IO.File]::WriteAllText($c.report+'.after.json',$after);throw 'Selected geometry, skin weights or skeleton changed'}
if($r.Materials.Count -ne 1 -or $r.Materials[0].MTD -cne $c.materialMtd -or @($r.Meshes|Where-Object {$_.MaterialIndex -ne 0}).Count){throw 'Material readback mismatch'}
$report=[ordered]@{status='PASS';source=$c.source;sourceSha256=$c.sourceSha256;template=$c.template;templateSha256=$c.templateSha256;selectedMeshes=$indices;output=$c.output;outputSha256=(HashFile $c.output);geometrySkeletonSkinPreserved=$true;materialMtd=$c.materialMtd;scope='Explicit private mesh selection and donor material/GX substitution; buffer-layout adaptation is separate; no gameplay claim'}
$report|ConvertTo-Json -Depth 8|Set-Content -LiteralPath $c.report -Encoding utf8
$report|ConvertTo-Json -Compress
