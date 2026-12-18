# Source weapon FLVERs rehoused into the NR donor's skeleton/dummies, NR SFX vertex layout (template wp_a_0617 mesh 1)
# and NR MATBIN materials; writes models/overlay/parts/wp_a_<source model>{,_l}.partsbnd.dcx. Inputs: models.py.
# Lifted from melee-a  models.ps1 (only the paths changed).
param([string]$Work)
$ErrorActionPreference='Stop'
[Console]::OutputEncoding=[System.Text.UTF8Encoding]::new($false)
$W=$Work.Replace('\','/');$M="$W/models";$P="$PSScriptRoot/../../.." 
$F="$P/tools/FlverMergeTool/bin/Release/net8.0/FlverMergeTool.exe";$BinderTool="$P/tools/BinderMergeTool/bin/Release/net8.0/BinderMergeTool.exe"
[Runtime.InteropServices.NativeLibrary]::Load("$P/tools/BinderMergeTool/bin/Release/net8.0/oo2core_9_win64.dll")|Out-Null
[Reflection.Assembly]::LoadFrom("$P/tools/FlverMergeTool/bin/Release/net8.0/SoulsFormats.dll")|Out-Null
function Sha($p){(Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLowerInvariant()}
function Save($p,$j){$j|ConvertTo-Json -Depth 50|Set-Content -Encoding utf8 -LiteralPath $p}
function Node($f,$i){if($i -lt 0){'<none>'}else{$f.Nodes[$i].Name}}
. "$PSScriptRoot/flver_node_order.ps1"
function Tool($a){& $F @a;if($LASTEXITCODE -ne 0){throw "FLVER stage failed: $($a[0])"}}
$design=Get-Content "$W/design.json" -Raw|ConvertFrom-Json;$inputs=Get-Content "$W/models-inputs.json" -Raw|ConvertFrom-Json -AsHashtable
$templatePath="$M/inputs/nr-617/WP_A_0617.flver";$template=[SoulsFormats.FLVER2]::Read($templatePath);$material=$template.Materials[0]
$matSources=Get-Content "$M/material-sources.json" -Raw|ConvertFrom-Json;$matIndex=@{}
$layoutProviders=@(Get-Content "$M/layout-providers.json" -Raw|ConvertFrom-Json)
$skinnedProviders=@(if(Test-Path "$M/skinned-providers.json"){Get-Content "$M/skinned-providers.json" -Raw|ConvertFrom-Json})
# UV values (a 4-wide UV member holds two, as in convert-sfx-layout), tangents, colors and unused rigid bone streams of 'Semantic/Type' members
function Counts($members){$r=@{UV=0;Tangent=0;VertexColor=0;BoneIndices=0;BoneWeights=0};foreach($x in $members){$sem,$type=$x -split '/';if($sem -eq 'UV'){$r.UV+=$(if($type -in 'Float4','UByte4Norm','Short4','Half4'){2}else{1})}elseif($r.ContainsKey($sem)){$r[$sem]++}};$r}
foreach($ms in $matSources){$inv=Get-Content $ms.inventory -Raw|ConvertFrom-Json;foreach($matMember in $inv.Members){$matIndex[$matMember.Name.ToLowerInvariant()]=@{binder=$ms.binder;member=$matMember}}}
$results=@();$files=@();New-Item -ItemType Directory "$M/overlay/parts" -Force|Out-Null
foreach($d in $design){
 try{
  $sid=[int]$inputs.sources[[string]$d.source];$did=[int]$inputs.donors[[string]$d.donor];$sourceDir="$M/inputs/source-$sid";$donorPath="$M/inputs/nr-$did/WP_A_$('{0:D4}' -f $did).flver";$donor=[SoulsFormats.FLVER2]::Read($donorPath)
  $stem='WP_A_'+('{0:D4}' -f $sid);$entries=@();$tpf="$sourceDir/$stem.tpf";$entries+=@{Id=100;Path=$tpf;Name="W:\CL\data\Target\INTERROOT_win64\parts\Weapon\$stem\$stem.tpf"}
  # member IDs follow the source binder (200 = model 0 in hand, 201 = model 1): Sort-Object Name is culture-aware and
  # put WP_A_8292_1 before WP_A_8292, so the small Friede sickle became model 0 and the great scythe model 1
  $memberIds=@{};foreach($member in (Get-Content -LiteralPath "$sourceDir/members.json" -Raw|ConvertFrom-Json).Members){$memberIds[[string]$member.Name]=[int]$member.ID}
  $sourceFiles=@(Get-ChildItem -LiteralPath $sourceDir -Filter '*.flver'|Sort-Object {if($memberIds.ContainsKey($_.Name)){$memberIds[$_.Name]}else{throw "No source member ID for $($_.Name)"}})
  $anySkinned=$false
  foreach($src in $sourceFiles){
   $name=$src.BaseName;$stage="$M/stages/$name";New-Item -ItemType Directory $stage -Force|Out-Null;$srcPath=$src.FullName;$s=[SoulsFormats.FLVER2]::Read($srcPath)
   $flverSkinned=(@($s.Meshes|Where-Object {$_.UseBoneWeights}).Count -gt 0)
   if($flverSkinned){
    $anySkinned=$true
    $dummyPath=$srcPath;$target=$s
   }else{
   # ERR WP_A_1008 has two nodes named 'WP_A_1008' (index 0 root and unused index 4): disambiguate duplicate node names before rigid-rehouse.
   $seenNodes=@{};$dupRenamed=@()
   for($ni=0;$ni -lt $s.Nodes.Count;$ni++){$nn=$s.Nodes[$ni].Name;if($seenNodes.ContainsKey($nn)){$s.Nodes[$ni].Name="${nn}_dup${ni}";$dupRenamed+=$s.Nodes[$ni].Name}else{$seenNodes[$nn]=$ni}}
   if($dupRenamed.Count){$dedupSrc="$stage/source-dedup.flver";$s.Write($dedupSrc);$srcPath=$dedupSrc;$s=[SoulsFormats.FLVER2]::Read($srcPath)}
   $root=$donor.Nodes[$donor.Meshes[0].NodeIndex].Name;$sourceRoot=if($s.Meshes[0].NodeIndex -ge 0){$s.Nodes[$s.Meshes[0].NodeIndex].Name}else{$s.Nodes[0].Name}
   $renames=@(@{From=$root;To=$sourceRoot})
   foreach($n in $s.Nodes){if($n.Name -eq $sourceRoot){continue};$norm=($n.Name.ToLowerInvariant() -replace '_','');$match=@($donor.Nodes|Where-Object {($_.Name.ToLowerInvariant() -replace '_','') -eq $norm});if($match.Count -eq 1 -and $match[0].Name -cne $n.Name){$renames+=@{From=$match[0].Name;To=$n.Name}}}
   # rigid-rehouse binds every vertex to the container root and keeps the root's transform, so a source node transform
   # is lost: wp_a_0879's root turns 180 deg (hammer held reversed), wp_a_0462's blade node sits 0.387 down (melee-b ).
   # Rigid vertices are baked into model space through their node's world transform first.
   $visual=$srcPath;$world=@{};$bakeNodes=@()
   for($ni=0;$ni -lt $s.Nodes.Count;$ni++){$mx=[Numerics.Matrix4x4]::Identity;$k=$ni;while($k -ge 0){$mx=$mx*$s.Nodes[$k].ComputeLocalTransform();$k=$s.Nodes[$k].ParentIndex};$world[$ni]=$mx;if(-not $mx.IsIdentity){$bakeNodes+=$ni}}
   $hasBadNw = @($s.Meshes|Where-Object {$_.Dynamic -eq 0}|ForEach-Object {$_.Vertices}|Where-Object {$_.NormalW -lt 0 -or $_.NormalW -ge $s.Nodes.Count}|Select-Object -First 1).Count
   if($hasBadNw -or @($s.Meshes|Where-Object {$_.Dynamic -eq 0}|ForEach-Object {$_.Vertices}|Where-Object {$_.NormalW -in $bakeNodes}|Select-Object -First 1).Count){
    $visual="$stage/source-baked.flver"
    if(!(Test-Path $visual)){$b2=[SoulsFormats.FLVER2]::Read($srcPath)
     foreach($mesh in @($b2.Meshes|Where-Object {$_.Dynamic -eq 0})){
      $defNode = if($mesh.NodeIndex -ge 0 -and $mesh.NodeIndex -lt $b2.Nodes.Count){[int]$mesh.NodeIndex}else{0}
      foreach($v in $mesh.Vertices){
       if($v.NormalW -lt 0 -or $v.NormalW -ge $b2.Nodes.Count){$v.NormalW=$defNode}
       $mx=$world[[int]$v.NormalW];if($mx.IsIdentity){continue}
       $v.Position=[Numerics.Vector3]::Transform($v.Position,$mx);$v.Normal=[Numerics.Vector3]::Normalize([Numerics.Vector3]::TransformNormal($v.Normal,$mx))
       for($ti=0;$ti -lt $v.Tangents.Count;$ti++){$o=$v.Tangents[$ti];$v.Tangents[$ti]=[Numerics.Vector4]::new([Numerics.Vector3]::Normalize([Numerics.Vector3]::TransformNormal([Numerics.Vector3]::new($o.X,$o.Y,$o.Z),$mx)),$o.W)}
       $o=$v.Bitangent;$v.Bitangent=[Numerics.Vector4]::new([Numerics.Vector3]::TransformNormal([Numerics.Vector3]::new($o.X,$o.Y,$o.Z),$mx),$o.W)}}
     $b2.Write($visual)}
    $s=[SoulsFormats.FLVER2]::Read($visual)
   }
   $meshes=@();for($i=0;$i -lt $s.Meshes.Count;$i++){$mesh=$s.Meshes[$i];$maps=@();foreach($j in @($mesh.Vertices|Select-Object -ExpandProperty NormalW -Unique)){$maps+=@{SourceVisualNode=$s.Nodes[$j].Name;TargetContainerNode=$root}};$meshes+=@{MeshIndex=$i;ExpectedSourceNode=(Node $s $mesh.NodeIndex);DefaultTargetContainerNode=$root;BoneMappings=$maps}}
   $policy="$stage/rehouse.json";$rh="$stage/rehoused.flver"
   if(!(Test-Path $rh)){Save $policy @{Schema='EldenNR.FlverMergeTool.RigidRehousePolicy.v1';ExpectedContainerSha256=(Sha $donorPath);ExpectedVisualSha256=(Sha $visual);ExpectedContainerNodeCount=$donor.Nodes.Count;ExpectedContainerDummyCount=$donor.Dummies.Count;ExpectedVisualNodeCount=$s.Nodes.Count;ExpectedVisualMeshCount=$s.Meshes.Count;Meshes=$meshes;NodeRenames=$renames};Tool @('rigid-rehouse',$donorPath,$visual,$policy,$rh,"$stage/rehouse-report.json")}
   $target=[SoulsFormats.FLVER2]::Read($rh)
   $missingNodes=@($s.Nodes|Where-Object {$_.Name -cnotin @($target.Nodes|ForEach-Object Name)})
   if($missingNodes.Count){
    $aux="$stage/rehoused-aux.flver";$originalCount=$target.Nodes.Count
    if(!(Test-Path $aux)){
     foreach($sourceNode in $missingNodes){$parentName=Node $s $sourceNode.ParentIndex;$parentIndex=-1;if($parentName -ne '<none>'){$parentIndex=@(for($ni=0;$ni -lt $target.Nodes.Count;$ni++){if($target.Nodes[$ni].Name -ceq $parentName){$ni}})[0]};$sourceNode.ParentIndex=[int16]$parentIndex;$sourceNode.FirstChildIndex=-1;$sourceNode.NextSiblingIndex=-1;$sourceNode.PreviousSiblingIndex=-1;$target.Nodes.Add($sourceNode)}
     $target.Write($aux);$readAux=[SoulsFormats.FLVER2]::Read($aux);$readAux.Nodes.RemoveRange($originalCount,$missingNodes.Count)
     $projected=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($readAux.Write())).ToLowerInvariant();if($projected -ne (Sha $rh)){throw 'Auxiliary-node inverse proof failed'}
     Save "$stage/aux-node-readback.json" @{status='PASS';nodes=@($missingNodes|ForEach-Object Name);preservedSha256=$projected;sourceSha256=(Sha $src.FullName)}
    }
    $rh=$aux;$target=[SoulsFormats.FLVER2]::Read($rh)
   }
   # Deduplicate container dummies with identical ReferenceID (e.g. NR wp_a_0816 has two dummy 100 entries) before reconcile-dummies.
   $seenDmy=@{};$dupDmy=@()
   for($di=0;$di -lt $target.Dummies.Count;$di++){$rid=[int]$target.Dummies[$di].ReferenceID;if($seenDmy.ContainsKey($rid)){$dupDmy+=$target.Dummies[$di]}else{$seenDmy[$rid]=$di}}
   if($dupDmy.Count){$dedupRh="$stage/rehoused-dedup.flver";foreach($x in $dupDmy){[void]$target.Dummies.Remove($x)};$target.Write($dedupRh);$rh=$dedupRh;$target=[SoulsFormats.FLVER2]::Read($rh)}
   $changes=@()
   foreach($dummy in $s.Dummies){
    $matches=@(for($i=0;$i -lt $target.Dummies.Count;$i++){if($target.Dummies[$i].ReferenceID -eq $dummy.ReferenceID){$i}});if($matches.Count -gt 1){throw 'Duplicate target dummy'}
    $pn=Node $s $dummy.ParentBoneIndex;$an=Node $s $dummy.AttachBoneIndex
    foreach($bone in @($pn,$an)){if($bone -ne '<none>' -and $bone -cnotin @($target.Nodes|ForEach-Object Name)){throw "Source dummy parent absent: $bone"}}
    $change=@{Operation=$(if($matches.Count){'Replace'}else{'Append'});SourceReferenceID=$dummy.ReferenceID;SourceUnk30=$dummy.Unk30;SourceUnk34=$dummy.Unk34;SourceParentBone=$pn;SourceAttachBone=$an;OutputParentBone=$pn;OutputAttachBone=$an}
    if($matches.Count){$i=$matches[0];$td=$target.Dummies[$i];$change.TargetIndex=$i;$change.ExpectedTargetReferenceID=$td.ReferenceID;$change.ExpectedTargetUnk30=$td.Unk30;$change.ExpectedTargetUnk34=$td.Unk34;$change.ExpectedTargetParentBone=Node $target $td.ParentBoneIndex;$change.ExpectedTargetAttachBone=Node $target $td.AttachBoneIndex};$changes+=$change
   }
   if($changes.Count){$dummyPath="$stage/dummies.flver";if(!(Test-Path $dummyPath)){Save "$stage/dummies.json" @{Schema='EldenNR.FlverMergeTool.DummyReconcilePolicy.v1';ExpectedTargetSha256=(Sha $rh);ExpectedSourceSha256=(Sha $srcPath);ExpectedTargetNodeCount=$target.Nodes.Count;ExpectedTargetDummyCount=$target.Dummies.Count;ExpectedSourceNodeCount=$s.Nodes.Count;ExpectedSourceDummyCount=$s.Dummies.Count;Changes=$changes};Tool @('reconcile-dummies',$rh,$srcPath,"$stage/dummies.json",$dummyPath,"$stage/dummies-report.json")}}else{$dummyPath=$rh}
   $target=[SoulsFormats.FLVER2]::Read($dummyPath)
   # Rehouse and reconcile keep the container's node transforms. A container whose nodes turn where the source's
   # same-named nodes do not (Friede scythe NR wp_a_1053 root -90/180 deg, Dummy_SFX -116 deg about Z; the
   # DS3-style source has identity nodes, model-space vertices and dummies) turned the scythe 90 deg in the hand and put
   # the resident-sfx dummies 1.5 m off the blade. Those nodes take the source's transform (the baked vertices are model
   # space already); the container's own dummies on them keep their model-space place.
   $world={param($f,$i)$mx=[Numerics.Matrix4x4]::Identity;$k=$i;while($k -ge 0){$mx=$mx*$f.Nodes[$k].ComputeLocalTransform();$k=$f.Nodes[$k].ParentIndex};$mx}
   $srcNode=@{};foreach($n in $s.Nodes){$srcNode[$n.Name]=$n}
   $turned=@(for($ni=0;$ni -lt $target.Nodes.Count;$ni++){$sn=$srcNode[$target.Nodes[$ni].Name];if($sn -and $target.Nodes[$ni].ComputeLocalTransform() -ne $sn.ComputeLocalTransform()){$ni}})
   if($turned.Count){$framed="$stage/nodes.flver"
    if(!(Test-Path $framed)){$before=@{};for($ni=0;$ni -lt $target.Nodes.Count;$ni++){$before[$ni]=& $world $target $ni}
     foreach($ni in $turned){$sn=$srcNode[$target.Nodes[$ni].Name];$target.Nodes[$ni].Translation=$sn.Translation;$target.Nodes[$ni].Rotation=$sn.Rotation;$target.Nodes[$ni].Scale=$sn.Scale}
     $sourceIds=@($s.Dummies|ForEach-Object ReferenceID);$moved=@()
     foreach($dm in $target.Dummies){if($dm.ReferenceID -in $sourceIds -or $dm.ParentBoneIndex -lt 0){continue};$old=$before[[int]$dm.ParentBoneIndex];$new=& $world $target $dm.ParentBoneIndex
      if($old -eq $new){continue};$inv=[Numerics.Matrix4x4]::Identity;if(![Numerics.Matrix4x4]::Invert($new,[ref]$inv)){throw "Node $($dm.ParentBoneIndex) not invertible"}
      $to=$old*$inv;$dm.Position=[Numerics.Vector3]::Transform($dm.Position,$to);$dm.Forward=[Numerics.Vector3]::TransformNormal($dm.Forward,$to);$dm.Upward=[Numerics.Vector3]::TransformNormal($dm.Upward,$to);$moved+=$dm.ReferenceID}
     $target.Write($framed)
     Save "$stage/nodes-report.json" @{status='PASS';nodes=@($turned|ForEach-Object {$target.Nodes[$_].Name});containerDummiesMoved=$moved;input=(Sha $dummyPath);output=(Sha $framed)}}
    $dummyPath=$framed;$target=[SoulsFormats.FLVER2]::Read($dummyPath)}
   # Container dummies the source never had: a second model (WP_A_xxxx_1) keeps only its own, and the main model drops
   # extras in a hundred the source defines. ERTE Friede the hidden sickle carried NR wp_a_1053's 300-307, the
   # great scythe's default trails (traceDmyIdHead 300) and 10300 art lights never showed; ER's sickle has no 300s.
   $srcIds=@($s.Dummies|ForEach-Object ReferenceID);$families=@($srcIds|ForEach-Object {[int][math]::Floor($_/100)}|Select-Object -Unique)
   $isMain=$src.FullName -eq $sourceFiles[0].FullName
   $drop=@($target.Dummies|Where-Object {$_.ReferenceID -notin $srcIds -and (-not $isMain -or [int][math]::Floor($_.ReferenceID/100) -in $families)})
   if($drop.Count){$pruned="$stage/pruned.flver"
    if(!(Test-Path $pruned)){foreach($x in $drop){[void]$target.Dummies.Remove($x)};$target.Write($pruned)
     Save "$stage/pruned-report.json" @{status='PASS';main=$isMain;dropped=@($drop|ForEach-Object ReferenceID);input=(Sha $dummyPath);output=(Sha $pruned)}}
    $dummyPath=$pruned;$target=[SoulsFormats.FLVER2]::Read($dummyPath)}
   }
   # Trim trailing all-zero UV channels when a mesh has more UVs than any NR layout (WP_A_8028 mesh 2: UV[2..5] all 0)
   $uvTrimmed=$false
   for($i=0;$i -lt $target.Meshes.Count;$i++){
    $mesh=$target.Meshes[$i];$sc=Counts ($mesh.VertexBuffers|%{$target.BufferLayouts[$_.LayoutIndex]}|%{$_}|%{"$($_.Semantic)/$($_.Type)"})
    if($sc.UV -le 2){continue}
    $uvCount=if($mesh.Vertices.Count){$mesh.Vertices[0].UVs.Count}else{0}
    if($uvCount -le 2){continue}
    $allZeroTail=$true
    foreach($v in $mesh.Vertices){for($u=2;$u -lt $v.UVs.Count;$u++){if($v.UVs[$u].X -ne 0 -or $v.UVs[$u].Y -ne 0 -or $v.UVs[$u].Z -ne 0){$allZeroTail=$false;break}};if(!$allZeroTail){break}}
    if($allZeroTail){
     foreach($vb in $mesh.VertexBuffers){
      $lay=$target.BufferLayouts[$vb.LayoutIndex];$seenUv=0;$keep=[Collections.Generic.List[SoulsFormats.FLVER+LayoutMember]]::new()
      foreach($lm in $lay){if($lm.Semantic -eq [SoulsFormats.FLVER+LayoutSemantic]::UV){$w=if($lm.Type -in 'Float4','UByte4Norm','Short4','Half4'){2}else{1};if($seenUv -ge 2){continue};$seenUv+=$w};$keep.Add($lm)}
      $lay.Clear();foreach($lm in $keep){$lay.Add($lm)}
     }
     foreach($v in $mesh.Vertices){while($v.UVs.Count -gt 2){$v.UVs.RemoveAt($v.UVs.Count-1)}}
     $uvTrimmed=$true
    }
   }
   if($uvTrimmed){$trimmed="$stage/trimmed-uv.flver";$target.Write($trimmed);$dummyPath=$trimmed;$target=[SoulsFormats.FLVER2]::Read($dummyPath)}
   $nativeLayout="$stage/layout.flver"
   # Each source mesh goes onto template mesh 1 when its UV/tangent/color counts fit, else onto the first native NR
   # rigid layout that holds them (layout-providers.json; wp_a_0462 Arts mesh 3 UVs ). Extra colors past the
   # layout's are cut (KeepVertexColors; wp_a_0306 crystal has 2, no NR mesh has 2); a second NR tangent copies the first;
   # UVs moving into another member type (UByte4Norm -> Short4) are quantized the way the writer stores them.
   # A second source tangent with no NR layout holding it (Friede scythe wp_a_8005_1: 2 tangents + color + Short4 UV,
   # ) is dropped onto a one-tangent layout only when no exact-tangent layout fits.
   if(!(Test-Path $nativeLayout)){$maps=@();$mlp=@()
    $dc=Counts ($template.Meshes[1].VertexBuffers|%{$template.BufferLayouts[$_.LayoutIndex]}|%{$_}|%{"$($_.Semantic)/$($_.Type)"})
    for($i=0;$i -lt $target.Meshes.Count;$i++){
     $sc=Counts ($target.Meshes[$i].VertexBuffers|%{$target.BufferLayouts[$_.LayoutIndex]}|%{$_}|%{"$($_.Semantic)/$($_.Type)"})
     $meshSkinned=[bool]$target.Meshes[$i].UseBoneWeights
     $sig=($target.Meshes[$i].VertexBuffers|%{$target.BufferLayouts[$_.LayoutIndex]}|%{$_}|%{"$($_.Semantic)/$($_.Type)"}) -join ','
     $cands=if($meshSkinned){@($skinnedProviders|Sort-Object -Stable {[int]($_.layout -ne $sig)}|%{@{index=-1;counts=(Counts ($_.layout -split ','));provider=$_}})}else{@(@{index=1;counts=$dc;provider=$null})+@($layoutProviders|%{@{index=-1;counts=(Counts ($_.layout -split ','));provider=$_}})}
     $pick=$null
     foreach($c in $cands){
      $tcn=$c.counts;if($tcn.UV -ne $sc.UV){continue};if(!($tcn.Tangent -eq $sc.Tangent -or ($sc.Tangent -eq 1 -and $tcn.Tangent -eq 2) -or ($sc.Tangent -eq 2 -and $tcn.Tangent -eq 1))){continue}
      if(!($tcn.VertexColor -eq $sc.VertexColor -or ($sc.VertexColor -gt $tcn.VertexColor -and $tcn.VertexColor -gt 0))){continue}
      if($null -eq $pick -or ($pick.counts.Tangent -ne $sc.Tangent -and $tcn.Tangent -eq $sc.Tangent)){$pick=$c};if($pick.counts.Tangent -eq $sc.Tangent){break}}
     if($null -eq $pick){throw "No NR layout holds mesh $i of ${name}: $($sc|ConvertTo-Json -Compress)"}
     $spec=@{SourceMeshIndex=$i;TemplateMeshIndex=$pick.index;AllowedDroppedSemantics=@();AllowedIntroducedSemantics=@();RigidBoneIndicesFromNormalW=(-not $meshSkinned)}
     if($sc.BoneIndices -lt $pick.counts.BoneIndices){$spec.AllowedIntroducedSemantics+=@('BoneIndices')}
     if($sc.BoneWeights -gt 0 -and !$target.Meshes[$i].UseBoneWeights){$spec.AllowedDroppedSemantics+=@('BoneWeights')}
     if($pick.provider){$k=[array]::IndexOf(@($mlp|%{"$($_.ProviderPath)#$($_.ProviderMeshIndex)"}),"$($pick.provider.path)#$($pick.provider.mesh)");if($k -lt 0){$k=$mlp.Count;$mlp+=@{ProviderPath=$pick.provider.path;ExpectedProviderSha256=(Sha $pick.provider.path);ProviderMeshIndex=[int]$pick.provider.mesh}};$spec.TemplateMeshIndex=$template.Meshes.Count+$k;$spec.RequantizeUVs=$true}
     if($sc.VertexColor -gt $pick.counts.VertexColor){$spec.AllowedDroppedSemantics+=@('VertexColor');$spec.KeepVertexColors=$pick.counts.VertexColor}
     if($sc.Tangent -lt $pick.counts.Tangent){$spec.AllowedIntroducedSemantics+=@('Tangent');$spec.DuplicateTangent=$true}
     if($sc.Tangent -gt $pick.counts.Tangent){$spec.AllowedDroppedSemantics+=@('Tangent');$spec.DropSecondTangent=$true}
     $maps+=$spec}
    Save "$stage/layout.json" @{Schema='EldenNR.FlverMergeTool.SfxLayoutConvertPolicy.v1';ExpectedSourceSha256=(Sha $dummyPath);ExpectedTemplateSha256=(Sha $templatePath);ExpectedSourceVersion=$target.Header.Version;ExpectedTemplateVersion=$template.Header.Version;ExpectedSourceNodeCount=$target.Nodes.Count;ExpectedSourceMeshCount=$target.Meshes.Count;ExpectedSourceLayoutCount=$target.BufferLayouts.Count;ExpectedTemplateNodeCount=$template.Nodes.Count;ExpectedTemplateMeshCount=$template.Meshes.Count;ExpectedTemplateLayoutCount=$template.BufferLayouts.Count;Meshes=$maps;MeshLayoutProviders=$mlp};Tool @('convert-sfx-layout',$dummyPath,$templatePath,"$stage/layout.json",$nativeLayout,"$stage/layout-report.json")}
   $target=[SoulsFormats.FLVER2]::Read($nativeLayout);$repl=@()
   $matFallback=@{
    'p[wp_a_8008]_metal.matbin'=@{stem='p[wp_a_0818]_metal';tex=@{'C_Crystal_NoTransparent__snp_Texture2D_5_AlbedoMap'='WP_A_8008_a.tif';'C_Crystal_NoTransparent__snp_Texture2D_7_NormalMap'='WP_A_8008_n.tif';'C_Crystal_NoTransparent__snp_Texture2D_6_MetallicMap'='WP_A_8008_m.tif'}}
    'p[wp_a_8025]_glow.matbin'=@{stem='C[AMSN]_Glow[Int]';tex=@{'C_AMSN__Glow_Int__snp_Texture2D_2_AlbedoMap_0'='WP_A_8025_a.tif';'C_AMSN__Glow_Int__snp_Texture2D_0_MetallicMap_0'='WP_A_8025_m.tif';'C_AMSN__Glow_Int__snp_Texture2D_7_NormalMap_4'='WP_A_8025_n.tif';'C_AMSN__Glow_Int__snp_Texture2D_1_EmissiveMap'='WP_A_8025_em.tif'}}
    # 癫火太阳盾: ERR's own matbin runs on C[c5170]_Burn.spx with samplers on WP_A_8033 textures; NR's C[c5170]_Burn.matbin
    # binds c5170's textures in its samplers, which win over the FLVER's, and the shield did not show (weapon-fixes
    # ). C[AMSN]_Glow[Int] has empty samplers for the same four maps (the burn mask 1m has no slot), as 8025 above.
    'p[wp_a_8033]_shield.matbin'=@{stem='C[AMSN]_Glow[Int]';tex=@{'C_AMSN__Glow_Int__snp_Texture2D_2_AlbedoMap_0'='WP_A_8033_shield_a.tif';'C_AMSN__Glow_Int__snp_Texture2D_0_MetallicMap_0'='WP_A_8033_shield_m.tif';'C_AMSN__Glow_Int__snp_Texture2D_7_NormalMap_4'='WP_A_8033_shield_n.tif';'C_AMSN__Glow_Int__snp_Texture2D_1_EmissiveMap'='WP_A_8033_shield_em.tif'}}
   }
   $extraMatTex=@{}
   for($i=0;$i -lt $target.Materials.Count;$i++){
    $mat=$target.Materials[$i];$baseName=$mat.MTD.Replace('\','/').Split('/')[-1];$matStem=$baseName -replace '(?i)\.(matxml|matbin|mtd)$','';$mb=($matStem+'.matbin').ToLowerInvariant()
    if(!$matIndex.ContainsKey($mb) -and $matFallback.ContainsKey($mb)){$fb=$matFallback[$mb];$matStem=$fb.stem;$mb=($matStem+'.matbin').ToLowerInvariant();$extraMatTex[$i]=$fb.tex}
    if(!$matIndex.ContainsKey($mb)){throw "Native MATBIN absent: $mb"};$entry=$matIndex[$mb];$dir="$M/materials/selected";New-Item -ItemType Directory $dir -Force|Out-Null;$mp="$dir/$($entry.member.Name)"
    if(!(Test-Path -LiteralPath $mp)){& $BinderTool extractmembers $entry.binder $dir "$dir/$mb-extract.json" $entry.member.Name;if($LASTEXITCODE -ne 0){throw 'Material extraction failed'}}
    $repl+=@{TargetIndex=$i;SourceIndex=0;ExpectedTargetName=$mat.Name;ExpectedTargetMtd=$mat.MTD;ExpectedSourceName=$material.Name;ExpectedSourceMtd=$material.MTD;OutputName=$mat.Name;OutputMtd="$matStem.matxml";NativeSamplerContractPath=$mp;ExpectedNativeSamplerContractSha256=(Sha $mp);CopySourceGxList=$true}
   }
   $out="$stage/final.flver";if(!(Test-Path $out)){Save "$stage/material.json" @{Schema='EldenNR.FlverMergeTool.RetargetMaterialsPolicy.v1';ExpectedTargetSha256=(Sha $nativeLayout);ExpectedSourceSha256=(Sha $templatePath);ExpectedTargetMaterialCount=$target.Materials.Count;ExpectedSourceMaterialCount=$template.Materials.Count;Replacements=$repl};Tool @('retarget-materials',$nativeLayout,$templatePath,"$stage/material.json",$out,"$stage/material-report.json")}
   # retarget-materials rebuilds each material's slots from the native matbin with empty paths. NR parts bind textures
   # through P[...] matbins, but a DS3-style source names them in the FLVER on a generic material (C[AMSN]_e,
   # whose NR matbin samplers are empty), so the scythe drew flat grey. Slots the source named keep the file name.
   $textured="$stage/final-textures.flver"
   if(!(Test-Path $textured)){$pre=[SoulsFormats.FLVER2]::Read($nativeLayout);$ft=[SoulsFormats.FLVER2]::Read($out);$filled=@()
    for($i=0;$i -lt $ft.Materials.Count;$i++){$named=@{};foreach($t in $pre.Materials[$i].Textures){if($t.ParamName -and $t.Path){$named[$t.ParamName]=$t.Path}};if($extraMatTex.ContainsKey($i)){foreach($k in $extraMatTex[$i].Keys){$named[$k]=$extraMatTex[$i][$k]}}
     foreach($t in $ft.Materials[$i].Textures){if(!$t.Path -and $named.ContainsKey($t.ParamName)){$t.Path=($named[$t.ParamName] -split '[\\/]')[-1];$filled+=@{material=$ft.Materials[$i].Name;slot=$t.ParamName;path=$t.Path}}}}
    $ft.Write($textured);Save "$stage/final-textures.json" @{status='PASS';filled=$filled;input=(Sha $out);output=(Sha $textured)}}
   $out=$textured
   # Culling volumes from the final vertices: each mesh's oriented box (SoulsFormats Min = half extents, Max = rotation,
   # Unk = center) and the mesh nodes' / header bounds. Rehouse keeps the source's boxes, which for a baked node (花蕾刀
   # wp_a_1025: -90 deg, 0.59 scale, offset) still sit in the pre-bake space, so the blade vanished as the camera turned
   # (melee-a ); the container node keeps the donor's smaller box.
   $bounded="$stage/final-bounds.flver"
   if(!(Test-Path $bounded)){$fb=[SoulsFormats.FLVER2]::Read($out);$big=[float]3.4e38;$hmin=[Numerics.Vector3]::new($big,$big,$big);$hmax=-$hmin;$nodeBox=@{}
    foreach($mesh in $fb.Meshes){if(!$mesh.Vertices.Count){continue};$mn=[Numerics.Vector3]::new($big,$big,$big);$mx=-$mn
     foreach($v in $mesh.Vertices){$mn=[Numerics.Vector3]::Min($mn,$v.Position);$mx=[Numerics.Vector3]::Max($mx,$v.Position)}
     if($mesh.BoundingBox){$mesh.BoundingBox.Min=($mx-$mn)*0.5;$mesh.BoundingBox.Max=[Numerics.Vector3]::Zero;$mesh.BoundingBox.Unk=($mx+$mn)*0.5}
     $k=$mesh.NodeIndex;if($nodeBox.ContainsKey($k)){$nodeBox[$k]=@([Numerics.Vector3]::Min($nodeBox[$k][0],$mn),[Numerics.Vector3]::Max($nodeBox[$k][1],$mx))}else{$nodeBox[$k]=@($mn,$mx)}
     $hmin=[Numerics.Vector3]::Min($hmin,$mn);$hmax=[Numerics.Vector3]::Max($hmax,$mx)}
    foreach($k in $nodeBox.Keys){if($fb.Nodes[$k].ComputeLocalTransform().IsIdentity){$fb.Nodes[$k].BoundingBoxMin=$nodeBox[$k][0];$fb.Nodes[$k].BoundingBoxMax=$nodeBox[$k][1]}}
    $fb.Header.BoundingBoxMin=$hmin;$fb.Header.BoundingBoxMax=$hmax;$fb.Write($bounded)}
   $out=$bounded
   # models.py dummies (batch.json modelDummies): a copy of dummy `from` moved `distance` m along its forward
   $extra=@($inputs.dummies[[string]$d.source]|Where-Object {$_})
   if($extra.Count){$fd=[SoulsFormats.FLVER2]::Read($bounded)
    if(@($extra|Where-Object {$x=$_;@($fd.Dummies|Where-Object {$_.ReferenceID -eq $x.from}).Count -eq 1}).Count -eq $extra.Count){
     $placed="$stage/final-dummies.flver";$key=($extra|ConvertTo-Json -Depth 5 -Compress)+(Sha $bounded)
     if(!(Test-Path $placed) -or !(Test-Path "$stage/final-dummies.key") -or (Get-Content "$stage/final-dummies.key" -Raw) -ne $key){
      foreach($x in $extra){if(@($fd.Dummies|Where-Object {$_.ReferenceID -eq $x.id}).Count){throw "Dummy $($x.id) already in $name"}
       $from=@($fd.Dummies|Where-Object {$_.ReferenceID -eq $x.from})[0];$nd=[SoulsFormats.FLVER+Dummy]::new($from)
       $nd.ReferenceID=[int16]$x.id;$nd.Position=$from.Position+[Numerics.Vector3]::Normalize($from.Forward)*[float]$x.distance;$fd.Dummies.Add($nd)}
      $fd.Write($placed);Set-Content -LiteralPath "$stage/final-dummies.key" -Value $key -NoNewline -Encoding utf8
      $check=[SoulsFormats.FLVER2]::Read($placed);foreach($x in $extra){if(@($check.Dummies|Where-Object {$_.ReferenceID -eq $x.id}).Count -ne 1){throw "Dummy $($x.id) readback"}}}
     $out=$placed}}
   # NR does not resolve nodes after a Disabled node; source nodes this script appends ('dymmy') land behind the donor's
   # trailing Disabled node and their dummies sit at garbage positions (死骑士长柄斧). flver_node_order.ps1.
   $fo=[SoulsFormats.FLVER2]::Read($out)
   if(Move-FlverDisabledNodesLast $fo){$ordered="$stage/final-node-order.flver";$fo.Write($ordered);$out=$ordered}
   $entries+=@{Id=$memberIds[$src.Name];Path=$out;Name="W:\CL\data\Target\INTERROOT_win64\parts\Weapon\$stem\$name.flver"}
  }
  # Weapon-model animations are named after the body animation that drives them (aGGG_AAAAAA.hkx, member
  # 1000000000+G*1000000+A). The moves now play from the private group, so every one copied there takes the private
  # name, once per copy (恶兵锁镰 chain anims stayed a224_035000 while the body played a162_035000, so the whip
  # never swung out).
  if($anySkinned){
   $rekey=@{};foreach($p in $d.actions.PSObject.Properties){$k="$($p.Value.group)_$($p.Value.action)";if(!$rekey.ContainsKey($k)){$rekey[$k]=@()};$rekey[$k]+=[int]$p.Name}
   foreach($member in (Get-Content -LiteralPath "$sourceDir/members.json" -Raw|ConvertFrom-Json).Members){
    if($member.Name -match '(?i)\.(flver|tpf)$'){continue}
    $path="$sourceDir/$($member.Name)"
    if($member.Name -match '(?i)\.anibnd$'){
     $ab=[SoulsFormats.BND4]::Read($path);$keep=@();$moved=0
     foreach($f in $ab.Files){
      $k=if($f.Name -match '(?i)\\a(\d{3})_(\d{6})\.hkx$'){"$([int]$Matches[1])_$([int]$Matches[2])"}else{''}
      if($k -and $rekey.ContainsKey($k)){
       foreach($n in $rekey[$k]){$c=[SoulsFormats.BinderFile]::new($f.Flags,1000000000+[int]$d.group*1000000+$n,($f.Name -replace '(?i)\\a\d{3}_\d{6}\.hkx$',('\a{0:D3}_{1:D6}.hkx' -f [int]$d.group,$n)),$f.Bytes);$c.CompressionInfo=$f.CompressionInfo;$keep+=$c;$moved++}
      }else{$keep+=$f}}
     if($moved){$ab.Files.Clear();foreach($f in @($keep|Sort-Object ID)){$ab.Files.Add($f)};$path="$M/stages/$stem-$($member.Name)";$ab.Write($path)}
    }
    $entries+=@{Id=[int]$member.ID;Path=$path;Name="W:\CL\data\Target\INTERROOT_win64\parts\Weapon\$stem\$($member.Name)"}}
  }
  foreach($suffix in @('','_l')){
   $out="$M/overlay/parts/wp_a_$('{0:D4}' -f $sid)$suffix.partsbnd.dcx"
   # rebuilt when a member changes (a model dummy added on a later round, )
   $key=($entries|ForEach-Object {"$($_.Id)=$(Sha $_.Path)"}) -join ';'
   if((Test-Path $out) -and (!(Test-Path "$out.key") -or (Get-Content "$out.key" -Raw) -ne $key)){Remove-Item -LiteralPath $out}
   if(!(Test-Path $out)){$b=[SoulsFormats.BND4]::Read($inputs.donorBinders[[string]$did]);$proto=$b.Files[0];$b.Files.Clear();foreach($e in $entries){$bf=[SoulsFormats.BinderFile]::new($proto.Flags,[int]$e.Id,[string]$e.Name,[IO.File]::ReadAllBytes($e.Path));$bf.CompressionInfo=$proto.CompressionInfo;$b.Files.Add($bf)};$b.Write($out);$read=[SoulsFormats.BND4]::Read($out);if($read.Files.Count -ne $entries.Count){throw 'Parts member count drift'};for($i=0;$i -lt $entries.Count;$i++){if([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($read.Files[$i].Bytes)).ToLowerInvariant() -ne (Sha $entries[$i].Path)){throw 'Parts byte readback failed'}};Set-Content -LiteralPath "$out.key" -Value $key -NoNewline -Encoding utf8}
   $files+=@{path=$out;relative="parts/$(Split-Path $out -Leaf)";sha256=(Sha $out)}
  }
  $results+=@{weapon=$d.name;status='PASS';models=$sourceFiles.Count}
 }catch{$results+=@{weapon=$d.name;status='FAIL';error=$_.Exception.Message};Write-Output "MODEL_FAIL $($d.name): $($_.Exception.Message)"}
}
Save "$M/results.json" $results;Save "$M/files.json" $files;$results|Format-Table
if(@($results|Where-Object status -eq FAIL).Count){exit 1}
