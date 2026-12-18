[CmdletBinding()]
param([Parameter(Mandatory)][string]$RequestPath,[Parameter(Mandatory)][string]$ReportPath)
$ErrorActionPreference='Stop'; Set-StrictMode -Version Latest
$q=Get-Content -LiteralPath $RequestPath -Raw -Encoding utf8|ConvertFrom-Json -Depth 40
function Need($v,[string]$message){if(-not $v){throw $message}}
function HashFile([string]$p){(Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLowerInvariant()}
Need ($q.schema-eq'EldenNR.HavokTwistBoneRepair.v1') 'Unsupported schema'
foreach($pair in @(@($q.input,$q.expectedInputSha256),@($q.skeleton,$q.expectedSkeletonSha256),@($q.registry,$q.expectedRegistrySha256))){Need ((HashFile $pair[0])-ceq$pair[1]) 'Input identity changed'}
Need (-not(Test-Path -LiteralPath $q.output)) 'Output already exists'
$tool=Join-Path $q.projectRoot 'tools/HavokGraphMergeTool/bin/Release/net8.0'
[AppDomain]::CurrentDomain.SetData('APP_CONTEXT_BASE_DIRECTORY',$tool+'\');[Environment]::CurrentDirectory=$tool
foreach($dll in @('HKLib.dll','HKLib.Reflection.dll','HKLib.Serialization.dll')){Add-Type -Path (Join-Path $tool $dll)}
$asm=[Reflection.Assembly]::LoadFrom((Join-Path $tool 'HavokGraphMergeTool.dll'))
$type=$asm.GetType('CmsgOffsetWrapper',$true)
$compare=$type.GetMethod('Compare',[Reflection.BindingFlags]'Static,NonPublic')
$root=$type.GetMethod('Root',[Reflection.BindingFlags]'Static,NonPublic')
$reg=[HKLib.Reflection.hk2018.HavokTypeRegistry]::Load([string]$q.registry)
function ReadGraph([string]$path){$objects=[Collections.Generic.List[HKLib.hk2018.IHavokObject]]::new();foreach($o in [HKLib.Serialization.hk2018.Binary.HavokBinarySerializer]::new($reg).ReadAllObjects($path)){$objects.Add($o)};return ,$objects}
function CompareGraphs($a,$b){$seen=[Collections.Generic.Dictionary[object,object]]::new([Collections.Generic.ReferenceEqualityComparer]::Instance);$reverse=[Collections.Generic.Dictionary[object,object]]::new([Collections.Generic.ReferenceEqualityComparer]::Instance);try{$null=$compare.Invoke($null,[object[]]@($root.Invoke($null,[object[]]@(,$a)),$root.Invoke($null,[object[]]@(,$b)),'graph',$seen,$reverse))}catch{throw $_.Exception.InnerException};return $seen.Count}
$objects=ReadGraph $q.input
$rigObjects=ReadGraph $q.skeleton
$rigs=@($rigObjects|Where-Object{$_ -is [HKLib.hk2018.hkaSkeleton] -and $_.m_name-ceq$q.skeletonName})
Need ($rigs.Count-eq1) 'Skeleton identity is missing or ambiguous'
$rig=$rigs[0];$count=$rig.m_bones.Count
Need ($count-gt0 -and $count-le32767 -and $rig.m_parentIndices.Count-eq$count) 'Invalid skeleton size'
for($i=0;$i-lt$count;$i++){
 $visited=[Collections.Generic.HashSet[int]]::new();$cursor=$i
 while($cursor-ge0){Need ($cursor-lt$count-and$visited.Add($cursor)) 'Skeleton parent chain is cyclic or out of range';$cursor=[int]$rig.m_parentIndices[$cursor];Need ($cursor-ge-1) 'Invalid negative parent index'}
}
$changed=[Collections.Generic.List[object]]::new();$names=[Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
foreach($change in $q.changes){
 Need ($names.Add([string]$change.name)) 'Duplicate twist edit'
 $nodes=@($objects|Where-Object{$_ -is [HKLib.hk2018.hkbTwistModifier] -and $_.m_name-ceq$change.name})
 Need ($nodes.Count-eq1) 'Twist node is missing or ambiguous';$node=$nodes[0]
 Need ($node.m_startBoneIndex-eq$change.beforeStart-and$node.m_endBoneIndex-eq$change.beforeEnd) 'Twist preimage differs'
 $dynamic=@($node.m_variableBindingSet.m_bindings|Where-Object{$_.m_memberPath-in@('startBoneIndex','endBoneIndex')})
 Need ($dynamic.Count-eq0) 'Bone indices are controlled by dynamic bindings'
 $indices=@(for($i=0;$i-lt$count;$i++){if($rig.m_bones[$i].m_name-ceq$change.boneName){$i}})
 Need ($indices.Count-eq1) 'Target bone name is missing or ambiguous'
 $index=[int]$indices[0]
 Need ($index-ne$change.beforeStart-or$index-ne$change.beforeEnd) 'No bone-index change'
 $node.m_startBoneIndex=[int16]$index;$node.m_endBoneIndex=[int16]$index
 $changed.Add(@{name=$change.name;boneName=$change.boneName;beforeStart=$change.beforeStart;beforeEnd=$change.beforeEnd;afterStart=$index;afterEnd=$index})
}
Need ($changed.Count-gt0) 'No edits'
[IO.Directory]::CreateDirectory((Split-Path $q.output -Parent))|Out-Null
$pending=$q.output+'.twist.pending';Need (-not(Test-Path -LiteralPath $pending)) 'Pending output exists'
try{
 [HKLib.Serialization.hk2018.Binary.HavokBinarySerializer]::new($reg).Write([HKLib.hk2018.IHavokObject]$root.Invoke($null,[object[]]@(,$objects)),$pending)
 $disk=ReadGraph $pending;$compared=CompareGraphs $objects $disk
 foreach($change in $changed){$node=@($disk|Where-Object{$_ -is [HKLib.hk2018.hkbTwistModifier] -and $_.m_name-ceq$change.name})[0];Need ($node.m_startBoneIndex-eq$change.afterStart-and$node.m_endBoneIndex-eq$change.afterEnd) 'Readback differs';$node.m_startBoneIndex=[int16]$change.beforeStart;$node.m_endBoneIndex=[int16]$change.beforeEnd}
 $null=CompareGraphs (ReadGraph $q.input) $disk
 foreach($pair in @(@($q.input,$q.expectedInputSha256),@($q.skeleton,$q.expectedSkeletonSha256),@($q.registry,$q.expectedRegistrySha256))){Need ((HashFile $pair[0])-ceq$pair[1]) 'Input changed during operation'}
 Move-Item -LiteralPath $pending -Destination $q.output
 $report=@{status='PASS';input=$q.input;inputSha256=$q.expectedInputSha256;skeleton=$q.skeleton;skeletonSha256=$q.expectedSkeletonSha256;skeletonBoneCount=$count;output=$q.output;outputSha256=HashFile $q.output;changes=@($changed);comparedObjects=$compared;onlyDeclaredBoneIndicesChanged=$true;parentChainsValidated=$true;gameplayVerified=$false}
 [IO.Directory]::CreateDirectory((Split-Path $ReportPath -Parent))|Out-Null
 [IO.File]::WriteAllText($ReportPath,($report|ConvertTo-Json -Depth 12),[Text.UTF8Encoding]::new($false))
 $report|ConvertTo-Json -Depth 12 -Compress
}finally{if(Test-Path -LiteralPath $pending){Remove-Item -LiteralPath $pending}}
