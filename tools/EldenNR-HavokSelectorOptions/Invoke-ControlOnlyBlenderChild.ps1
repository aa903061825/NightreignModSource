[CmdletBinding()]
param([Parameter(Mandatory)][string]$RequestPath,[Parameter(Mandatory)][string]$ReportPath)
$ErrorActionPreference='Stop';Set-StrictMode -Version Latest
$q=Get-Content -LiteralPath $RequestPath -Raw -Encoding UTF8|ConvertFrom-Json -Depth 30
function Need([bool]$ok,[string]$message){if(-not $ok){throw $message}}
function HashFile([string]$p){(Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLowerInvariant()}
Need ($q.schema -eq 'EldenNR.ControlOnlyBlenderChild.v1') 'Unsupported policy'
Need ((HashFile $q.input) -ceq $q.expectedInputSha256) 'Input preimage differs'
Need ((HashFile $q.registry) -ceq $q.expectedRegistrySha256) 'Registry preimage differs'
Need (-not (Test-Path -LiteralPath $q.output)) 'Separate new output required'
$tool=[IO.Path]::GetFullPath($q.toolDirectory);[AppDomain]::CurrentDomain.SetData('APP_CONTEXT_BASE_DIRECTORY',$tool+'\');[Environment]::CurrentDirectory=$tool
foreach($dll in @('HKLib.dll','HKLib.Reflection.dll','HKLib.Serialization.dll')){Add-Type -Path (Join-Path $tool $dll)}
$asm=[Reflection.Assembly]::LoadFrom((Join-Path $tool 'HavokGraphMergeTool.dll'))
$type=$asm.GetType('CmsgOffsetWrapper',$true);$compare=$type.GetMethod('Compare',[Reflection.BindingFlags]'Static,NonPublic');$root=$type.GetMethod('Root',[Reflection.BindingFlags]'Static,NonPublic')
$reg=[HKLib.Reflection.hk2018.HavokTypeRegistry]::Load($q.registry)
$objects=[Collections.Generic.List[HKLib.hk2018.IHavokObject]]::new();foreach($o in [HKLib.Serialization.hk2018.Binary.HavokBinarySerializer]::new($reg).ReadAllObjects($q.input)){$objects.Add($o)}
function One($values,[string]$label){$a=@($values);Need ($a.Count -eq 1) "Ambiguous $label";return $a[0]}
function CopyObject($o){$c=[Activator]::CreateInstance($o.GetType());foreach($fd in $o.GetType().GetFields([Reflection.BindingFlags]'Public,Instance')){$fd.SetValue($c,$fd.GetValue($o))};return $c}
$data=(One ($objects|Where-Object {$_ -is [HKLib.hk2018.hkbBehaviorGraph]}) 'graph').m_data
$master=One ($objects|Where-Object {$_ -is [HKLib.hk2018.hkbBlenderGenerator] -and $_.m_name -ceq $q.blenderName}) 'blender'
Need ($master.m_children.Count -eq $q.expectedChildCount) 'Blender count preimage differs'
$child=One ($master.m_children|Where-Object {$_.m_generator.m_name -ceq $q.templateChildGenerator}) 'native control child'
Need ($child.m_worldFromModelWeight -eq 0 -and $null -ne $child.m_boneWeights) 'Root motion must be disabled'
Need ($child.m_boneWeights.m_boneWeights.Count -gt 0 -and @($child.m_boneWeights.m_boneWeights|Where-Object {$_ -ne 0}).Count -eq 0) 'Every source bone weight must be zero'
$cmsg=One ($objects|Where-Object {$_ -is [HKLib.hk2018.CustomManualSelectorGenerator] -and $_.m_name -ceq $q.templateCmsg}) 'control CMSG'
Need (-not $cmsg.m_enableScript -and $cmsg.m_enableTae -and $cmsg.m_generators.Count -eq 1) 'Template must be TAE-only'
$sourceClip=$cmsg.m_generators[0];Need ($sourceClip -is [HKLib.hk2018.hkbClipGenerator] -and $sourceClip.m_animationName -ceq $q.expectedPhysicalAnimation) 'Control physical clip differs'
Need (@($objects|Where-Object {$_ -is [HKLib.hk2018.hkbNode] -and $_.m_name -ceq $q.nodeName}).Count -eq 0) 'Node name occupied'
$names=$data.m_stringData.m_variableNames;$vi=$names.Count;$ti=$names.IndexOf($q.variableTemplate)
Need ($ti -ge 0 -and -not $names.Contains($q.variableName)) 'Variable preimage differs'
Need ($data.m_variableInitialValues.m_wordVariableValues[$ti].m_value -eq 0) 'Variable must default to disabled'
Need ($data.m_variableInfos.Count -eq $vi -and $data.m_variableBounds.Count -eq $vi -and $data.m_variableInitialValues.m_wordVariableValues.Count -eq $vi) 'Variable tables differ'
$names.Add([string]$q.variableName);$info=CopyObject $data.m_variableInfos[$ti];$info.m_role=CopyObject $info.m_role;$data.m_variableInfos.Add($info)
$bounds=CopyObject $data.m_variableBounds[$ti];$bounds.m_min=CopyObject $bounds.m_min;$bounds.m_max=CopyObject $bounds.m_max;$data.m_variableBounds.Add($bounds)
$data.m_variableInitialValues.m_wordVariableValues.Add((CopyObject $data.m_variableInitialValues.m_wordVariableValues[$ti]))
$rebound=@()
if($q.PSObject.Properties.Name -contains 'selectorRebindings'){
 $si=$names.Count;$st=$names.IndexOf($q.selectorVariableTemplate)
 Need ($st -ge 0 -and -not $names.Contains($q.selectorVariableName)) 'Selector variable preimage differs'
 Need ($data.m_variableInitialValues.m_wordVariableValues[$st].m_value -eq 0) 'Selector default must be zero'
 $names.Add([string]$q.selectorVariableName);$inf=CopyObject $data.m_variableInfos[$st];$inf.m_role=CopyObject $inf.m_role;$data.m_variableInfos.Add($inf)
 $bd=CopyObject $data.m_variableBounds[$st];$bd.m_min=CopyObject $bd.m_min;$bd.m_max=CopyObject $bd.m_max;$data.m_variableBounds.Add($bd);$data.m_variableInitialValues.m_wordVariableValues.Add((CopyObject $data.m_variableInitialValues.m_wordVariableValues[$st]))
 foreach($spec in $q.selectorRebindings){
  $sel=One ($objects|Where-Object {$_ -is [HKLib.hk2018.hkbManualSelectorGenerator] -and $_.m_name -ceq $spec.name}) 'selector rebind'
  Need (($sel.m_generators.m_name -join '|') -ceq ($spec.expectedChildren -join '|')) 'Selector children preimage differs'
  Need ($sel.m_selectedGeneratorIndex -eq 0 -and $null -eq $sel.m_indexSelector) 'Selector state contract differs'
  $bs=CopyObject $sel.m_variableBindingSet;$bs.m_bindings=[Collections.Generic.List[HKLib.hk2018.hkbVariableBindingSet+Binding]]::new()
  $changed=0;foreach($old in $sel.m_variableBindingSet.m_bindings){$v=CopyObject $old;if($v.m_memberPath -ceq 'selectedGeneratorIndex'){Need ($names[$v.m_variableIndex] -ceq $spec.beforeVariable) 'Selector binding preimage differs';$v.m_variableIndex=$si;$changed++};$bs.m_bindings.Add($v)}
  Need ($changed -eq 1) 'Selector binding must be unique';$sel.m_variableBindingSet=$bs;$rebound+=@{name=$spec.name;beforeVariable=$spec.beforeVariable;afterVariable=$q.selectorVariableName}
 }
}
$clip=CopyObject $sourceClip;$clip.m_name=$q.nodeName+'_Clip'
$node=CopyObject $cmsg;$node.m_name=$q.nodeName;$node.m_offsetType=[HKLib.hk2018.CustomManualSelectorGenerator+OffsetType]0;$node.m_animId=[int]$q.logicalAnimationId
$node.m_generators=[Collections.Generic.List[HKLib.hk2018.hkbGenerator]]::new();$node.m_generators.Add($clip)
$newChild=CopyObject $child;$newChild.m_generator=$node;$newChild.m_weight=0
$binding=[HKLib.hk2018.hkbVariableBindingSet+Binding]::new();$binding.m_memberPath='weight';$binding.m_variableIndex=$vi;$binding.m_bitIndex=-1;$binding.m_bindingType=[HKLib.hk2018.hkbVariableBindingSet+Binding+BindingType]0
$set=[HKLib.hk2018.hkbVariableBindingSet]::new();$set.m_indexOfBindingToEnable=-1;$set.m_bindings=[Collections.Generic.List[HKLib.hk2018.hkbVariableBindingSet+Binding]]::new();$set.m_bindings.Add($binding);$newChild.m_variableBindingSet=$set
$master.m_children.Add($newChild)
$pending=$q.output+'.pending';Need (-not (Test-Path -LiteralPath $pending)) 'Pending output exists'
[IO.Directory]::CreateDirectory((Split-Path $q.output -Parent))|Out-Null
$expected=$root.Invoke($null,[object[]]@(,$objects));[HKLib.Serialization.hk2018.Binary.HavokBinarySerializer]::new($reg).Write($expected,$pending)
$actual=[Collections.Generic.List[HKLib.hk2018.IHavokObject]]::new();foreach($o in [HKLib.Serialization.hk2018.Binary.HavokBinarySerializer]::new($reg).ReadAllObjects($pending)){$actual.Add($o)}
$seen=[Collections.Generic.Dictionary[object,object]]::new([Collections.Generic.ReferenceEqualityComparer]::Instance);$reverse=[Collections.Generic.Dictionary[object,object]]::new([Collections.Generic.ReferenceEqualityComparer]::Instance)
$null=$compare.Invoke($null,[object[]]@($expected,$root.Invoke($null,[object[]]@(,$actual)),'controlOnly',$seen,$reverse))
Need ((HashFile $q.input) -ceq $q.expectedInputSha256) 'Source changed during write'
Move-Item -LiteralPath $pending -Destination $q.output
$result=@{status='PASS';input=$q.input;inputSha256=$q.expectedInputSha256;output=$q.output;outputSha256=HashFile $q.output;addedChild=$q.nodeName;variable=$q.variableName;variableIndex=$vi;logicalAnimationId=$q.logicalAnimationId;physicalAnimation=$sourceClip.m_animationName;boneCount=$child.m_boneWeights.m_boneWeights.Count;allBoneWeightsZero=$true;rootMotionWeight=0;scriptCallbacksEnabled=$false;reboundSelectors=$rebound;comparedObjects=$seen.Count;gameplayVerified=$false}
[IO.File]::WriteAllText($ReportPath,($result|ConvertTo-Json -Depth 8),[Text.UTF8Encoding]::new($false));$result|ConvertTo-Json -Compress
