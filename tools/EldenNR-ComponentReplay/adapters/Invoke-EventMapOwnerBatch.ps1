[CmdletBinding()]
param([Parameter(Mandatory)][string]$RequestPath,[Parameter(Mandatory)][string]$ReportPath)

$RequestPath=(Resolve-Path -LiteralPath $RequestPath).ProviderPath
$ReportPath=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($ReportPath)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false)
$utf8=[Text.UTF8Encoding]::new($false)
$request=Get-Content -LiteralPath $RequestPath -Raw -Encoding UTF8|ConvertFrom-Json -Depth 100
$problems=[Collections.Generic.List[object]]::new()
$resolutions=[Collections.Generic.List[object]]::new()
$script:applied=0;$script:reused=0;$script:wroteOutput=$false
$script:originalDirectory=[Environment]::CurrentDirectory

function Value($obj,[string]$name,$default=$null){
    if($null-eq$obj){return $default}
    if($obj-is[Collections.IDictionary]){if($obj.Contains($name)){return $obj[$name]};return $default}
    $p=$obj.PSObject.Properties[$name];if($null-eq$p){return $default};return $p.Value
}
function Need($condition,[string]$why){if(-not$condition){throw $why}}
function Json($obj){ConvertTo-Json -InputObject $obj -Depth 100 -Compress}
function OutJson([string]$path,$obj){[void][IO.Directory]::CreateDirectory((Split-Path $path -Parent));[IO.File]::WriteAllText($path,(Json $obj),$utf8)}
function HashFile([string]$path){(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()}
function HashText([string]$text){[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($utf8.GetBytes($text))).ToLowerInvariant()}
function Resolve-Reference($task,[string]$path){
    if($path.StartsWith('@component/')){$path=$path.Substring(11)}
    if([IO.Path]::IsPathFullyQualified($path)){return [IO.Path]::GetFullPath($path)}
    $root=[IO.Path]::GetFullPath($task.componentRoot).TrimEnd('\','/')
    $full=[IO.Path]::GetFullPath((Join-Path $root $path))
    Need ($full.StartsWith($root+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)) 'SOURCE_REFERENCE_ESCAPES_COMPONENT'
    return $full
}
function Conflict($task,[string]$unit,[string]$reason,$before=$null,$current=$null,$after=$null){
    $problems.Add(@{componentId=$task.componentId;unit=$unit;reason=$reason;before=$before;current=$current;after=$after;conflictPolicy='STOP_NARROW_SCOPE'})
}
function Event-State($ev){
    $ins=@($ev.Instructions|ForEach-Object {@{bank=$_.Bank;id=$_.ID;layer=$_.Layer;args=[Convert]::ToBase64String($_.ArgData)}})
    $pars=@($ev.Parameters|ForEach-Object {[ordered]@{InstructionIndex=$_.InstructionIndex;TargetStartByte=$_.TargetStartByte;SourceStartByte=$_.SourceStartByte;ByteCount=$_.ByteCount;UnkID=$_.UnkID}})
    return [ordered]@{id=$ev.ID;rest=[int]$ev.RestBehavior;instructions=$ins;parameters=$pars}
}
function New-Event($state){
    $ev=[SoulsFormats.EMEVD+Event]::new([long]$state.id,[SoulsFormats.EMEVD+Event+RestBehaviorType]$state.rest)
    foreach($instruction in $state.instructions){
        $ins=[SoulsFormats.EMEVD+Instruction]::new([int]$instruction.bank,[int]$instruction.id,[Convert]::FromBase64String($instruction.args))
        if($null-ne$instruction.layer){$ins.Layer=[uint32]$instruction.layer};$ev.Instructions.Add($ins)
    }
    foreach($mapping in $state.parameters){
        $parameter=[SoulsFormats.EMEVD+Parameter]::new()
        foreach($property in $mapping.PSObject.Properties){
            $meta=$parameter.GetType().GetProperty($property.Name)
            Need ($null-ne$meta-and$meta.CanWrite) "UNKNOWN_PARAMETER_PROPERTY:$($property.Name)"
            $meta.SetValue($parameter,[Convert]::ChangeType($property.Value,$meta.PropertyType,[Globalization.CultureInfo]::InvariantCulture))
        }
        $ev.Parameters.Add($parameter)
    }
    return $ev
}
function Event-Header($evd){
    $state=[ordered]@{}
    foreach($property in $evd.GetType().GetProperties()|Sort-Object Name){
        if($property.Name-eq'Events'-or$property.GetIndexParameters().Count){continue}
        $state[$property.Name]=$property.GetValue($evd)
    }
    return Json $state
}
function Apply-Events {
    $lib=Join-Path $request.projectRoot 'tools\InspectParamRows\bin\Release\net8.0\SoulsFormats.dll'
    $oodle=Join-Path $request.projectRoot 'tools\EldenNR-TaeEventDumpTool\bin\Release\net8.0\oo2core_9_win64.dll'
    if(-not(Test-Path -LiteralPath $oodle)){$oodle=Join-Path $request.projectRoot 'tools\BinderMergeTool\bin\Release\net8.0\oo2core_9_win64.dll'}
    [void][Runtime.InteropServices.NativeLibrary]::Load($oodle);Add-Type -Path $lib
    [Environment]::CurrentDirectory=(Split-Path $oodle -Parent)
    if(Value $request 'expectedTargetSha256'){Need ((HashFile $request.targetFile)-ceq$request.expectedTargetSha256) 'EMEVD_TARGET_IDENTITY_DIFFERENCE'}
    $evd=[SoulsFormats.EMEVD]::Read($request.targetFile)
    $header=Event-Header $evd
    $index=@{};foreach($ev in $evd.Events){$key=[string]$ev.ID;if(-not$index.ContainsKey($key)){$index[$key]=[Collections.Generic.List[object]]::new()};$index[$key].Add($ev)}
    $safeTasks=[Collections.Generic.List[object]]::new()
    foreach($task in $request.tasks){
        foreach($op in $task.spec.events){
            if($index.ContainsKey([string]$op.id)-and$index[[string]$op.id].Count-gt 1){Conflict $task "event/$($op.id)" 'DUPLICATE_EVENT_ID';continue}
            $safeTasks.Add(@{componentId=$task.componentId;spec=@{events=@($op)}})
        }
    }
    $states=@($evd.Events|Where-Object {$index[[string]$_.ID].Count-eq 1}|ForEach-Object {Event-State $_})
    $job=Join-Path $request.workRoot 'event-merge-job.json';$proofPath=Join-Path $request.workRoot 'event-merge-proof.json'
    OutJson $job @{events=$states;tasks=@($safeTasks);emedfPath=(Join-Path $request.projectRoot 'tools\DarkScript3\DarkScript3\Resources\nr-common.emedf.json')}
    & py -3 -B -X utf8 (Join-Path $PSScriptRoot 'event_semantics.py') $job $proofPath | Out-Host
    Need ($LASTEXITCODE-eq 0) 'EVENT_MERGE_ENGINE_FAILED'
    $proof=Get-Content -LiteralPath $proofPath -Raw -Encoding UTF8|ConvertFrom-Json -Depth 100
    $script:applied=[int]$proof.applied;$script:reused=[int]$proof.reused
    foreach($conflict in $proof.conflicts){$problems.Add($conflict)}
    foreach($resolution in $proof.resolutions){$resolutions.Add($resolution)}
    if($request.inspectOnly-or$script:applied-eq 0){return}
    foreach($change in $proof.changes){
        $matches=@($evd.Events|Where-Object ID -eq $change.id)
        $position=if($matches.Count){$evd.Events.IndexOf($matches[0])}else{$evd.Events.Count}
        if($matches.Count){[void]$evd.Events.Remove($matches[0])}
        if($null-ne$change.state){$evd.Events.Insert($position,(New-Event $change.state))}
    }
    $expected=@($evd.Events|ForEach-Object {HashText (Json (Event-State $_))})
    $evd.Write($request.outputFile)
    $check=[SoulsFormats.EMEVD]::Read($request.outputFile)
    Need ((Event-Header $check)-ceq$header) 'EMEVD_GLOBAL_METADATA_READBACK_DIFFERENCE'
    Need ($check.Events.Count-eq$expected.Count) 'EMEVD_EVENT_COUNT_READBACK_DIFFERENCE'
    for($i=0;$i-lt$expected.Count;$i++){Need ((HashText (Json (Event-State $check.Events[$i])))-ceq$expected[$i]) "EMEVD_EVENT_READBACK_DIFFERENCE:$($check.Events[$i].ID)"}
    $script:wroteOutput=$true
}

function Canonical-Object($obj){
    if($null-eq$obj){return 'null'}
    return [Text.Json.JsonSerializer]::Serialize([object]$obj,$obj.GetType(),$script:jsonOptions)
}
function Map-Inventory($map){
    $items=[Collections.Generic.List[object]]::new();$versions=[ordered]@{}
    foreach($group in 'Models','Events','Regions','Routes','Layers','Parts'){
        $collection=$map.($group);$versions[$group]=$collection.Version;$i=0
        foreach($entry in $collection.GetEntries()){$items.Add(@{group=$group;index=$i;type=$entry.GetType().FullName;name=$entry.Name;sha256=(HashText (Canonical-Object $entry))});$i++}
    }
    return Json @{compression=[string]$map.Compression;versions=$versions;entries=@($items)}
}
function Member-Info($obj,[string]$name){
    $member=$obj.GetType().GetProperty($name)
    if($null-eq$member){$member=$obj.GetType().GetField($name)}
    Need ($null-ne$member) "UNKNOWN_MSB_FIELD:$name"
    return $member
}
function Member-Type($member){if($member-is[Reflection.PropertyInfo]){return $member.PropertyType};return $member.FieldType}
function Read-Field($obj,[string]$path){
    foreach($segment in $path.Split('.')){$meta=Member-Info $obj $segment;$obj=$meta.GetValue($obj)}
    return ,$obj
}
function Field-Type($obj,[string]$path){
    foreach($segment in $path.Split('.')){$meta=Member-Info $obj $segment;$obj=$meta.GetValue($obj)}
    return Member-Type $meta
}
function Typed-Value($value,[type]$type){
    if($null-eq$value){Need (-not$type.IsValueType) "NULL_FOR_VALUE_TYPE:$($type.FullName)";return $null}
    if($type-eq[Numerics.Vector3]){
        if($value-is[Array]){Need ($value.Count-eq 3) 'VECTOR3_REQUIRES_THREE_COMPONENTS';return [Numerics.Vector3]::new([single]$value[0],[single]$value[1],[single]$value[2])}
        return [Numerics.Vector3]::new([single]$value.X,[single]$value.Y,[single]$value.Z)
    }
    if($type.IsArray){
        $items=@($value);$arr=[Array]::CreateInstance($type.GetElementType(),$items.Count)
        for($i=0;$i-lt$items.Count;$i++){$arr.SetValue((Typed-Value $items[$i] $type.GetElementType()),$i)}
        return ,$arr
    }
    if($type.IsEnum){return [Enum]::ToObject($type,$value)}
    Need ($type.IsPrimitive-or$type-eq[string]-or$type-eq[decimal]) "MSB_FIELD_REQUIRES_LEAF_PATH:$($type.FullName)"
    return [Convert]::ChangeType($value,$type,[Globalization.CultureInfo]::InvariantCulture)
}
function Set-Field($obj,[string]$path,$value){
    $segments=$path.Split('.',2);$meta=Member-Info $obj $segments[0]
    if($meta-is[Reflection.PropertyInfo]){Need $meta.CanWrite "READONLY_MSB_FIELD:$path"}
    if($segments.Count-eq 1){$converted=Typed-Value $value (Member-Type $meta)}
    else{
        $converted=$meta.GetValue($obj)
        if($converted-is[Numerics.Vector3]){
            # PowerShell passes a value-type child as a copy. Rebuild the vector
            # and write it back to its parent instead of mutating a lost box.
            $component=[single](Typed-Value $value ([single]))
            switch -CaseSensitive ($segments[1]) {
                'X' {$converted=[Numerics.Vector3]::new($component,$converted.Y,$converted.Z)}
                'Y' {$converted=[Numerics.Vector3]::new($converted.X,$component,$converted.Z)}
                'Z' {$converted=[Numerics.Vector3]::new($converted.X,$converted.Y,$component)}
                default {throw "UNSUPPORTED_VECTOR3_COMPONENT:$path"}
            }
        }else{Set-Field $converted $segments[1] $value}
    }
    $meta.SetValue($obj,$converted)
    Need (Same-Field $obj $path $value) "MSB_FIELD_WRITE_DID_NOT_PERSIST:$path"
}
function Same-Field($obj,[string]$path,$value){
    $actual=Read-Field $obj $path;$expected=Typed-Value $value (Field-Type $obj $path)
    return (Canonical-Object $actual)-ceq(Canonical-Object $expected)
}
function Exact-FieldPreimage($obj,$field){
    $bits=Value $field 'beforeFloat32Bits'
    if($null-ne$bits){
        $actual=Read-Field $obj $field.field
        return $actual-is[single]-and[BitConverter]::SingleToInt32Bits($actual)-eq[int]$bits
    }
    return Same-Field $obj $field.field $field.before
}
function Check-EnemyReferences($map,$part){
    Need (@($map.Models.Enemies|Where-Object Name -ceq $part.ModelName).Count-eq 1) "MISSING_OR_AMBIGUOUS_MSB_MODEL:$($part.ModelName)"
    if($part.HitPartName){Need (@($map.Parts.GetEntries()|Where-Object Name -ceq $part.HitPartName).Count-eq 1) "MISSING_OR_AMBIGUOUS_MSB_HIT_PART:$($part.HitPartName)"}
    if($part.PatrolRouteName){Need (@($map.Events.PatrolRoutes|Where-Object Name -ceq $part.PatrolRouteName).Count-eq 1) "MISSING_OR_AMBIGUOUS_MSB_PATROL_ROUTE:$($part.PatrolRouteName)"}
}
function Entity-Collisions($map,[uint32]$id){
    foreach($group in 'Parts','Regions','Events'){
        foreach($entry in $map.($group).GetEntries()){
            $value=Value $entry 'EntityID' (Value $entry 'Common_EntityID' (Value (Value $entry 'EntityData') 'EntityID'))
            if($null-ne$value-and[uint32]$value-eq$id){"$group/$($entry.Name)"}
        }
    }
}

# General map-entry operations retain the legacy Enemy adapter's identity policy.
# Zero is the game's unaddressed entry sentinel. Nonzero duplicates are accepted
# only for explicit, disjoint author variation slots, never as a global exception.
function Entry-List($collection,$entry){
    foreach($property in $collection.GetType().GetProperties()){
        if(-not$property.PropertyType.IsGenericType){continue}
        if($property.PropertyType.GetGenericTypeDefinition().FullName-ne'System.Collections.Generic.List`1'){continue}
        if($property.PropertyType.GenericTypeArguments[0]-eq$entry.GetType()){return ,$property.GetValue($collection)}
    }
    throw 'MISSING_TYPED_MSB_ENTRY_LIST'
}
function Bind-EntryVersion($entry,[int]$version){
    # Imported entries keep private layout-version caches in several NR classes.
    # Their writer must use the receiving group header, while public semantics
    # remain guarded by the full readback below.
    for($type=$entry.GetType();$null-ne$type;$type=$type.BaseType){
        $field=$type.GetField('Version',[Reflection.BindingFlags]'Instance,NonPublic,DeclaredOnly')
        if($null-ne$field-and$field.FieldType-eq[int]-and-not$field.IsInitOnly){$field.SetValue($entry,$version)}
    }
}
function Entry-State($entry,$map){
    $state=ConvertFrom-Json (Canonical-Object $entry) -AsHashtable -Depth 100
    $parts=@($map.Parts.GetEntries())
    function Normalize-Indices($node){
        if($node-is[Collections.IDictionary]){
            foreach($key in @($node.Keys)){
                if($key-match'^PartIndex[1-6]$'){
                    $index=[int]$node[$key]
                    $nameKey=$key.Replace('Index','Name')
                    $node[$key]=if($node.Contains($nameKey)){'@part/'+[string]$node[$nameKey]}elseif($index-lt0){$index}elseif($index-lt$parts.Count){'@part/'+$parts[$index].Name}else{'@invalid-index/'+$index}
                }else{Normalize-Indices $node[$key]}
            }
        }elseif($node-is[Array]){foreach($item in $node){Normalize-Indices $item}}
    }
    Normalize-Indices $state
    return Json $state
}
function Typed-Inventory($map){
    $items=[ordered]@{}
    $unnamedRouteOccurrences=@{}
    foreach($group in 'Models','Events','Regions','Routes','Layers','Parts'){
        foreach($entry in $map.($group).GetEntries()){
            $key="$group/$($entry.GetType().FullName)/$($entry.Name)"
            # Native NR acoustic routes can legitimately share an empty name.
            # Preserve each occurrence independently; named edit selectors still
            # reject ambiguity, and every other duplicate identity still fails.
            if($group-ceq'Routes'-and[string]::IsNullOrEmpty($entry.Name)){
                $occ=if($unnamedRouteOccurrences.ContainsKey($key)){[int]$unnamedRouteOccurrences[$key]}else{0}
                $unnamedRouteOccurrences[$key]=$occ+1
                if($occ-gt0){$key+="@occurrence:$occ"}
            }
            Need (-not$items.Contains($key)) "DUPLICATE_TYPED_MSB_ENTRY:$key"
            $items[$key]=Entry-State $entry $map
        }
    }
    return $items
}
function Check-TypedReferences($map,$entry){
    foreach($field in @('ModelName','HitPartName','PartName','Common_PartName','RegionName','PatrolRouteName','SpawnPartNames','SpawnRegionNames','TreasurePartName','ObjActPartName','RiderPartName','MountPartName')){
        $property=$entry.PSObject.Properties[$field]
        if($null-eq$property){continue}
        $group=switch($field){'ModelName'{'Models'}'PatrolRouteName'{'Events'}default{if($field-match'Region'){'Regions'}else{'Parts'}}}
        foreach($name in @($property.Value)){
            if([string]::IsNullOrEmpty([string]$name)){continue}
            Need (@($map.($group).GetEntries()|Where-Object Name -ceq $name).Count-eq1) "MISSING_OR_AMBIGUOUS_TYPED_MSB_REFERENCE:$field/$name"
        }
    }
}
function Check-EntryEntityIdentity($map,$entry,$op,$donor){
    if($null-ne$entry.PSObject.Properties['Common_EntityID']){
        $regionId=[uint32]$entry.Common_EntityID
        if($regionId-ne0){
            $self="$($op.group)/$($entry.Name)"
            $collisions=@(Entity-Collisions $map $regionId|Where-Object {$_-cne$self})
            Need ($collisions.Count-eq0) "MSB_ENTITY_ID_CONFLICT:$regionId"
        }
        return
    }
    if($entry-isnot[SoulsFormats.MSB_NR+Part+Enemy]){return}
    $id=[uint32]$entry.EntityData.EntityID
    if($id-eq0){return}
    $peers=@($map.Parts.Enemies|Where-Object {$_.Name-cne$entry.Name-and[uint32]$_.EntityData.EntityID-eq$id})
    if(-not$peers.Count){return}
    Need ((Value $op 'identityPolicy' 'UNIQUE')-ceq'AUTHOR_DISJOINT_VARIATIONS') "MSB_ENTITY_ID_CONFLICT:$id"
    Need ($null-ne$donor) 'VARIATION_POLICY_REQUIRES_AUTHOR_MAP'
    $authorPeers=@($donor.Parts.Enemies|Where-Object {[uint32]$_.EntityData.EntityID-eq$id})
    Need (@($authorPeers|Where-Object Name -ceq $entry.Name).Count-eq1) 'VARIATION_AUTHOR_IDENTITY_MISSING'
    $variation=[int]$entry.EntityData.Variation
    Need ($variation-ge0) 'VARIATION_POLICY_REQUIRES_NONNEGATIVE_VARIATION'
    foreach($peer in $peers){
        $source=@($authorPeers|Where-Object Name -ceq $peer.Name)
        Need ($source.Count-eq1) "VARIATION_COLLISION_NOT_IN_AUTHOR_MAP:$($peer.Name)"
        Need ([int]$peer.EntityData.Variation-ge0-and[int]$peer.EntityData.Variation-ne$variation) "VARIATION_ENTITY_COLLISION:$($peer.Name)"
        Need ([int]$source[0].EntityData.Variation-eq[int]$peer.EntityData.Variation) "VARIATION_AUTHOR_TARGET_CONDITION_DIFFERENCE:$($peer.Name)"
    }
}
function Check-ProductionIdentity($map,$entry,$op,$originalIds,[bool]$completeExistingDefinition=$false){
    $production=Value $op 'production'
    if($null-eq$production){return}
    foreach($field in @(Value $production 'fields' @())){
        Need (Same-Field $entry $field.field $field.value) "MSB_TYPED_PRODUCTION_FIELD_DIFFERENCE:$($field.field)"
    }
    if(Value $production 'definesEntityId' $false){
        $id=Value $entry 'EntityID' (Value $entry 'Common_EntityID' (Value (Value $entry 'EntityData') 'EntityID'))
        Need ($null-ne$id-and[uint32]$id-ne0-and($completeExistingDefinition-or-not$originalIds.Contains([uint32]$id))) 'MSB_ENTITY_DEFINITION_REQUIRES_ABSENT_ORIGINAL_ID'
    }
}
function Apply-MapEntries {
    $lib=Join-Path $request.projectRoot 'tools\EldenNR-MapEnemyPlacementTool\bin\Release\net10.0'
    foreach($dll in Get-ChildItem -LiteralPath $lib -Filter '*.dll'){if($dll.Name-ne'oo2core_9_win64.dll'){[void][Reflection.Assembly]::LoadFrom($dll.FullName)}}
    [void][Runtime.InteropServices.NativeLibrary]::Load((Join-Path $lib 'oo2core_9_win64.dll'))
    [Environment]::CurrentDirectory=$lib
    $script:jsonOptions=[Text.Json.JsonSerializerOptions]::new();$script:jsonOptions.IncludeFields=$true
    $script:jsonOptions.NumberHandling=[Text.Json.Serialization.JsonNumberHandling]::AllowNamedFloatingPointLiterals
    $script:jsonOptions.ReferenceHandler=[Text.Json.Serialization.ReferenceHandler]::IgnoreCycles
    $expectedTargetSha256=Value $request 'expectedTargetSha256'
    Need ($expectedTargetSha256-is[string]-and$expectedTargetSha256-cmatch'^[0-9a-f]{64}$') 'MSB_TARGET_IDENTITY_REQUIRED'
    Need ((HashFile $request.targetFile)-ceq$expectedTargetSha256) 'MSB_TARGET_IDENTITY_DIFFERENCE'
    $map=[SoulsFormats.MSB_NR]::Read($request.targetFile)
    $original=Typed-Inventory $map
    $originalIds=[Collections.Generic.HashSet[uint32]]::new()
    foreach($group in 'Parts','Regions','Events'){foreach($entry in $map.($group).GetEntries()){$id=Value $entry 'EntityID' (Value $entry 'Common_EntityID' (Value (Value $entry 'EntityData') 'EntityID'));if($null-ne$id){[void]$originalIds.Add([uint32]$id)}}}
    $originalMetadata=Json @{compression=[string]$map.Compression;versions=@('Models','Events','Regions','Routes','Layers','Parts'|ForEach-Object {$map.($_).Version})}
    $donors=@{};$owned=@{};$selected=[Collections.Generic.List[object]]::new()
    foreach($task in $request.tasks){foreach($op in $task.spec.entries){
        $key="$($op.group)/$($op.entryType)/$($op.name)"
        try{
            Need ($op.group-in@('Models','Events','Regions','Routes','Layers','Parts')) 'UNSUPPORTED_MSB_ENTRY_GROUP'
            Need (-not$owned.ContainsKey($key)) "DUPLICATE_MSB_ENTRY_OPERATION:$key"
            $owned[$key]=$true
            $matches=@($map.($op.group).GetEntries()|Where-Object {$_.Name-ceq$op.name-and$_.GetType().FullName-ceq$op.entryType})
            Need ($matches.Count-le1) 'DUPLICATE_TYPED_MSB_ENTRY'
            $donor=$null
            if(Value $op 'donorMap'){
                $path=Resolve-Reference $task $op.donorMap
                Need ((HashFile $path)-ceq$op.donorSha256) 'MSB_DONOR_IDENTITY_DIFFERENCE'
                if(-not$donors.ContainsKey($path)){$donors[$path]=[SoulsFormats.MSB_NR]::Read($path)}
                $donor=$donors[$path]
            }
            if($op.operation-ceq'ADD'){
                Need ($null-ne$donor) 'MSB_ADD_REQUIRES_DONOR'
                $source=@($donor.($op.group).GetEntries()|Where-Object {$_.Name-ceq$op.donorEntry-and$_.GetType().FullName-ceq$op.entryType})
                Need ($source.Count-eq1) 'MISSING_OR_AMBIGUOUS_TYPED_MSB_DONOR'
                $copy=$source[0].DeepCopy()
                Bind-EntryVersion $copy ([int]$map.($op.group).Version)
                foreach($field in @(Value $op 'fields' @())){Need (Same-Field $copy $field.field $field.before) "MSB_DONOR_PRECONDITION:$($field.field)";Set-Field $copy $field.field $field.after}
                Need ($copy.Name-ceq$op.name) 'MSB_ENTRY_NAME_REMAP_MISMATCH'
                if(Value $op 'replacesEntryType'){
                    $replaced=@(foreach($pairedTask in $request.tasks){foreach($paired in $pairedTask.spec.entries){if($paired.operation-ceq'REMOVE'-and$paired.group-ceq$op.group-and$paired.name-ceq$op.name-and$paired.entryType-ceq$op.replacesEntryType-and(Value $paired 'replacementEntryType')-ceq$op.entryType){$paired}}})
                    Need ($replaced.Count-eq1) 'MSB_PRODUCTION_TYPED_REPLACEMENT_PAIR_MISSING'
                }
                if($matches.Count){
                    Need ((Entry-State $matches[0] $map)-ceq(Entry-State $copy $donor)) 'MSB_EXISTING_ENTRY_CONTENT_CONFLICT'
                    Check-ProductionIdentity $map $matches[0] $op $originalIds $true
                    Check-EntryEntityIdentity $map $matches[0] $op $donor
                    $selected.Add($matches[0]);$script:reused++;continue
                }
                Check-ProductionIdentity $map $copy $op $originalIds
                Check-EntryEntityIdentity $map $copy $op $donor
                [void]$map.($op.group).Add($copy);$selected.Add($copy);$script:applied++
            }elseif($op.operation-ceq'PATCH'){
                Need ($matches.Count-eq1) 'MISSING_TYPED_MSB_PATCH_ENTRY'
                $entry=$matches[0]
                $alreadyPresent=@($op.fields|Where-Object {-not(Same-Field $entry $_.field $_.after)}).Count-eq0
                if($alreadyPresent){
                    # The full before-state guard still applies. Invert only the
                    # declared leaf edits on a copy, retaining all other fields
                    # and map-resolved references, then require its exact hash.
                    $inverse=$entry.DeepCopy()
                    foreach($field in $op.fields){
                        $bits=Value $field 'beforeFloat32Bits'
                        $before=if($null-ne$bits){[BitConverter]::Int32BitsToSingle([int]$bits)}else{$field.before}
                        Set-Field $inverse $field.field $before
                        Need (Exact-FieldPreimage $inverse $field) "MSB_INVERSE_FIELD_PRECONDITION:$($field.field)"
                    }
                    Need ((HashText (Entry-State $inverse $map))-ceq$op.beforeStateSha256) 'MSB_PATCH_COMPLETE_PREIMAGE_DIFFERENCE'
                }else{
                    Need ((HashText (Entry-State $entry $map))-ceq$op.beforeStateSha256) 'MSB_PATCH_COMPLETE_PREIMAGE_DIFFERENCE'
                }
                foreach($field in $op.fields){
                    if($field.field-in@('Name','EntityData.EntityID','EntityID','Common_EntityID')){
                        Need ($field.field-ceq'EntityData.EntityID'-and$entry-is[SoulsFormats.MSB_NR+Part+Enemy]) 'MSB_IDENTITY_REMAP_REQUIRES_REFERENCE_CLOSURE'
                        Need ($null-ne$donor-and(Value $op 'identityMigration')) 'MSB_IDENTITY_REMAP_REQUIRES_REFERENCE_CLOSURE'
                        $migration=$op.identityMigration
                        Need ($migration.field-ceq$field.field-and[uint32]$migration.before-eq[uint32]$field.before-and[uint32]$migration.after-eq[uint32]$field.after) 'MSB_IDENTITY_MIGRATION_DECLARATION_MISMATCH'
                        $author=@($donor.Parts.Enemies|Where-Object Name -ceq $op.name)
                        Need ($author.Count-eq1-and[uint32]$author[0].EntityData.EntityID-eq[uint32]$field.after) 'MSB_IDENTITY_MIGRATION_AUTHOR_MISMATCH'
                        if([uint32]$field.before-ne0-and[uint32]$field.after-eq0){
                            $replacementNames=@($donor.Parts.Enemies|Where-Object {$_.Name-cne$op.name-and[uint32]$_.EntityData.EntityID-eq[uint32]$field.before}|ForEach-Object Name)
                            Need ($replacementNames.Count-gt0-and(Json ($replacementNames|Sort-Object))-ceq(Json (@($migration.expectedReplacementNames)|Sort-Object))) 'MSB_REHOME_REPLACEMENT_CLOSURE_MISMATCH'
                        }else{Need ([uint32]$field.before-eq0-and[uint32]$field.after-ne0) 'MSB_NONZERO_REMAP_NOT_SUPPORTED'}
                    }
                    if(-not$alreadyPresent){
                        Need (Exact-FieldPreimage $entry $field) "MSB_FIELD_PRECONDITION:$($field.field)"
                        Set-Field $entry $field.field $field.after
                    }
                }
                Check-ProductionIdentity $map $entry $op $originalIds $alreadyPresent
                $selected.Add($entry)
                if($alreadyPresent){$script:reused++}else{$script:applied++}
            }elseif($op.operation-ceq'REMOVE'){
                # Already removed (accepted readback): absence is the after state, like an ADD that is already present.
                if($matches.Count-eq0){$script:reused++;continue}
                Need ($matches.Count-eq1) 'MISSING_TYPED_MSB_REMOVE_ENTRY'
                Need ((HashText (Entry-State $matches[0] $map))-ceq$op.beforeStateSha256) 'MSB_REMOVE_COMPLETE_PREIMAGE_DIFFERENCE'
                [void](Entry-List $map.($op.group) $matches[0]).Remove($matches[0]);$script:applied++
            }else{throw 'UNSUPPORTED_MSB_ENTRY_OPERATION'}
        }catch{Conflict $task $key $_.Exception.Message}
    }}
    # Resolve references after the full batch so mutually dependent additions can
    # be ordered explicitly without requiring a whole-container replacement.
    foreach($entry in $selected){try{Check-TypedReferences $map $entry}catch{$problems.Add(@{unit=$entry.Name;reason=$_.Exception.Message})}}
    foreach($task in $request.tasks){foreach($op in $task.spec.entries){
        if(-not(Value $op 'identityMigration')){continue}
        $migration=$op.identityMigration
        $author=$donors[(Resolve-Reference $task $op.donorMap)]
        if([uint32]$migration.after-ne0){
            $entry=@($map.Parts.Enemies|Where-Object Name -ceq $op.name)[0]
            Check-EntryEntityIdentity $map $entry $op $author
        }else{
            foreach($name in $migration.expectedReplacementNames){
                $entry=@($map.Parts.Enemies|Where-Object Name -ceq $name)
                Need ($entry.Count-eq1-and[uint32]$entry[0].EntityData.EntityID-eq[uint32]$migration.before) "MSB_REHOMED_ENTITY_NOT_RESTORED:$name"
            }
        }
    }}
    $desired=Typed-Inventory $map
    foreach($key in $original.Keys){if(-not$owned.ContainsKey($key)){Need ($desired.Contains($key)-and$desired[$key]-ceq$original[$key]) "UNOWNED_MSB_ENTRY_CHANGED:$key"}}
    foreach($task in $request.tasks){foreach($op in $task.spec.entries){
        if($op.operation-ne'REMOVE'){continue}
        if(Value $op 'replacementEntryType'){
            $replacement=@($map.($op.group).GetEntries()|Where-Object {$_.Name-ceq$op.name-and$_.GetType().FullName-ceq$op.replacementEntryType})
            Need ($replacement.Count-eq1-and@($map.($op.group).GetEntries()|Where-Object Name -ceq $op.name).Count-eq1) 'MSB_TYPED_REPLACEMENT_REFERENCE_CLOSURE_MISSING'
            continue
        }
        foreach($key in $desired.Keys){Need (-not$desired[$key].Contains((Json $op.name))) "RETAINED_ENTRY_REFERENCES_REMOVAL:$($op.name)"}
    }}
    if($problems.Count-or$request.inspectOnly-or$script:applied-eq0){return}
    $map.Write($request.outputFile)
    $expected=Map-Inventory $map
    $check=[SoulsFormats.MSB_NR]::Read($request.outputFile)
    $actual=Map-Inventory $check
    if($actual-cne$expected){
        OutJson (Join-Path $request.workRoot 'typed-map-expected.json') (Typed-Inventory $map)
        OutJson (Join-Path $request.workRoot 'typed-map-actual.json') (Typed-Inventory $check)
        throw 'MSB_ALL_TYPED_ENTRIES_READBACK_DIFFERENCE'
    }
    $metadata=Json @{compression=[string]$check.Compression;versions=@('Models','Events','Regions','Routes','Layers','Parts'|ForEach-Object {$check.($_).Version})}
    Need ($metadata-ceq$originalMetadata) 'MSB_CONTAINER_METADATA_CHANGED'
    $readback=Typed-Inventory $check
    foreach($key in $original.Keys){if(-not$owned.ContainsKey($key)){Need ($readback.Contains($key)-and$readback[$key]-ceq$original[$key]) "UNOWNED_MSB_READBACK_CHANGED:$key"}}
    $script:wroteOutput=$true
    $resolutions.Add(@{resolution='TYPED_ENTRY_MERGE_ALL_PUBLIC_READBACK_AND_UNOWNED_PROJECTION_VERIFIED';ownedEntries=$owned.Count;preservedEntries=@($original.Keys|Where-Object {-not$owned.ContainsKey($_)}).Count})
}
function Apply-Maps {
    $lib=Join-Path $request.projectRoot 'tools\EldenNR-MapEnemyPlacementTool\bin\Release\net10.0'
    Add-Type -Path (Join-Path $lib 'Andre.SoulsFormats.dll')
    $oodle=Join-Path $lib 'oo2core_9_win64.dll'
    if(Test-Path -LiteralPath $oodle){[void][Runtime.InteropServices.NativeLibrary]::Load($oodle)}
    $script:jsonOptions=[Text.Json.JsonSerializerOptions]::new();$script:jsonOptions.IncludeFields=$true
    $script:jsonOptions.NumberHandling=[Text.Json.Serialization.JsonNumberHandling]::AllowNamedFloatingPointLiterals
    $script:jsonOptions.ReferenceHandler=[Text.Json.Serialization.ReferenceHandler]::IgnoreCycles
    $map=[SoulsFormats.MSB_NR]::Read($request.targetFile);$donors=@{}
    $removals=@(foreach($t in $request.tasks){foreach($op in $t.spec.entities){if($op.operation-eq'REMOVE'){@{task=$t;op=$op}}}})
    if($removals.Count){
        Need (@(foreach($t in $request.tasks){foreach($op in $t.spec.entities){if($op.operation-ne'REMOVE'){$op}}}).Count-eq 0) 'MSB_REMOVE_MIXED_WITH_ADD_OR_PATCH_REQUIRES_SEPARATE_STAGE'
        $selected=[Collections.Generic.List[object]]::new();$names=[Collections.Generic.List[string]]::new()
        foreach($row in $removals){
            $op=$row.op;$task=$row.task;$unit="MSB/Enemy/$($op.name)"
            try{
                Need ((Value $op 'entityType' 'Enemy')-ceq'Enemy') 'UNSUPPORTED_MSB_ENTITY_TYPE'
                $matches=@($map.Parts.GetEntries()|Where-Object Name -ieq $op.name)
                Need ($matches.Count-le 1) 'DUPLICATE_MSB_PART_NAME'
                if(!$matches.Count){
                    Need (@(Entity-Collisions $map ([uint32]$op.entityId)).Count-eq 0) 'MSB_REMOVED_ENTITY_ID_REASSIGNED'
                    $script:reused++;$resolutions.Add(@{componentId=$task.componentId;unit=$unit;resolution='ALREADY_ABSENT'});continue
                }
                $part=$matches[0]
                Need ($part-is[SoulsFormats.MSB_NR+Part+Enemy]-and$part.Name-ceq$op.name) 'WRONG_TYPE_OR_CASE_MSB_ENEMY'
                Need ([uint32]$part.EntityData.EntityID-eq[uint32]$op.entityId-and$part.NpcParamID-eq[int]$op.expectedNpcParamId) 'MSB_REMOVE_IDENTITY_PRECONDITION'
                Need ((HashText (Canonical-Object $part))-ceq$op.beforeStateSha256.ToLowerInvariant()) 'MSB_REMOVE_SEMANTIC_PREIMAGE_CONFLICT'
                Need (-not$names.Contains([string]$part.Name)) 'DUPLICATE_MSB_REMOVE_SELECTION'
                $names.Add([string]$part.Name);$selected.Add(@{entityId=[uint32]$op.entityId;expectedNpcParamId=[int]$op.expectedNpcParamId})
            }catch{Conflict $task $unit $_.Exception.Message}
        }
        if($problems.Count){return}
        $retained=@($map.Events.GetEntries())+@($map.Regions.GetEntries())+@($map.Parts.GetEntries()|Where-Object {$_.Name-notin$names})
        foreach($entry in $retained){$j=Json $entry;foreach($name in $names){Need (-not$j.Contains((Json $name))) "RETAINED_MSB_ENTRY_REFERENCES_REMOVED_PART:$name"}}
        if($request.inspectOnly){return}
        if(!$selected.Count){return}
        $cfg=Join-Path $request.workRoot 'map-remove-config.json';$proofPath=Join-Path $request.workRoot 'map-remove-proof.json'
        OutJson $cfg @{sourceMap=$request.targetFile;outputMap=$request.outputFile;expectedSourceSha256=(HashFile $request.targetFile);enemies=@($selected)}
        & (Join-Path $request.projectRoot 'tools/EldenNR-MapEnemyPlacementTool/Remove-StandaloneEnemies.ps1') -Config $cfg -Report $proofPath | Out-Host
        $proof=Get-Content -LiteralPath $proofPath -Raw|ConvertFrom-Json -Depth 30
        Need ($proof.status-eq'PASS'-and$proof.unselectedSemanticPreserved-and$proof.freshFileReadback) 'MSB_REMOVE_READBACK_FAILED'
        $script:applied=$selected.Count;$script:wroteOutput=$true
        $resolutions.Add(@{resolution='EXACT_ACTOR_REMOVAL_WITH_REFERENCE_IDENTITY_READBACK';proof=$proofPath;count=$selected.Count})
        return
    }
    foreach($task in $request.tasks){
        foreach($op in $task.spec.entities){
            $unit="MSB/Enemy/$($op.name)"
            try{
                Need ((Value $op 'entityType' 'Enemy')-ceq'Enemy') 'UNSUPPORTED_MSB_ENTITY_TYPE'
                $matches=@($map.Parts.GetEntries()|Where-Object Name -ieq $op.name)
                Need ($matches.Count-le 1) 'DUPLICATE_MSB_PART_NAME'
                if($op.operation-eq'ADD'){
                    $path=Resolve-Reference $task $op.donorMap
                    Need ((HashFile $path)-ceq$op.donorSha256) 'MSB_DONOR_IDENTITY_DIFFERENCE'
                    if(-not$donors.ContainsKey($path)){$donors[$path]=[SoulsFormats.MSB_NR]::Read($path)}
                    $source=@($donors[$path].Parts.Enemies|Where-Object Name -ceq $op.donorPart)
                    Need ($source.Count-eq 1) 'MISSING_OR_AMBIGUOUS_MSB_DONOR'
                    $copy=$source[0].DeepCopy()
                    foreach($field in $op.fields){
                        Need (Same-Field $copy $field.field $field.before) "MSB_DONOR_FIELD_PRECONDITION:$($field.field)"
                        Set-Field $copy $field.field $field.after
                    }
                    Need ($copy.Name-ceq$op.name-and[uint32]$copy.EntityData.EntityID-eq[uint32]$op.entityId) 'MSB_ADD_IDENTITY_FIELDS_MISMATCH'
                    Check-EnemyReferences $map $copy
                    if($matches.Count){
                        if((Canonical-Object $matches[0])-ceq(Canonical-Object $copy)){$script:reused++;$resolutions.Add(@{componentId=$task.componentId;unit=$unit;resolution='SAME_TYPED_ENTITY_REUSED'});continue}
                        Conflict $task $unit 'MSB_ENTITY_NAME_OR_CONTENT_CONFLICT' 'absent or same complete entity' (HashText (Canonical-Object $matches[0])) (HashText (Canonical-Object $copy));continue
                    }
                    $collisions=@(Entity-Collisions $map ([uint32]$op.entityId))
                    if($collisions.Count){Conflict $task "$unit/EntityData.EntityID" 'MSB_ENTITY_ID_CONFLICT' 'unoccupied' $collisions $op.entityId;continue}
                    $map.Parts.Enemies.Add($copy);$script:applied++
                }elseif($op.operation-eq'PATCH'){
                    Need ($matches.Count-eq 1-and$matches[0]-is[SoulsFormats.MSB_NR+Part+Enemy]) 'MISSING_OR_WRONG_TYPE_MSB_ENEMY'
                    $part=$matches[0]
                    foreach($field in $op.fields){
                        try{
                            Need ($field.field-notin@('Name','EntityData.EntityID')) 'MSB_IDENTITY_REMAP_REQUIRES_REFERENCE_CLOSURE'
                            if(Same-Field $part $field.field $field.after){$script:reused++;continue}
                            if(-not(Same-Field $part $field.field $field.before)){Conflict $task "$unit/$($field.field)" 'MSB_FIELD_PRECONDITION_CONFLICT' $field.before (Read-Field $part $field.field) $field.after;continue}
                            $candidate=$part.DeepCopy();Set-Field $candidate $field.field $field.after
                            Check-EnemyReferences $map $candidate
                            Set-Field $part $field.field $field.after;$script:applied++
                        }catch{Conflict $task "$unit/$($field.field)" $_.Exception.Message}
                    }
                }else{throw 'UNSUPPORTED_MSB_OPERATION'}
            }catch{Conflict $task $unit $_.Exception.Message}
        }
    }
    if($request.inspectOnly-or$script:applied-eq 0){return}
    $map.Write($request.outputFile)
    # The typed writer recomputes name-backed PartIndex1..6 when an enemy is
    # inserted before Asset entries. Compare its final in-memory indices with
    # readback; these indices are not independent gameplay-owned fields.
    $expected=Map-Inventory $map
    $check=[SoulsFormats.MSB_NR]::Read($request.outputFile)
    $actual=Map-Inventory $check
    if($actual-cne$expected){
        [IO.File]::WriteAllText((Join-Path $request.workRoot 'map-expected-inventory.json'),$expected,$utf8)
        [IO.File]::WriteAllText((Join-Path $request.workRoot 'map-actual-inventory.json'),$actual,$utf8)
        throw 'MSB_ALL_PUBLIC_ENTRIES_READBACK_DIFFERENCE'
    }
    $script:wroteOutput=$true
}

$exitCode=0
try{
    $safeRoot=[IO.Path]::GetFullPath((Join-Path $request.projectRoot 'work')).TrimEnd('\','/')+[IO.Path]::DirectorySeparatorChar
    foreach($path in @($request.outputFile,$request.workRoot,$ReportPath)){
        Need ([IO.Path]::GetFullPath($path).StartsWith($safeRoot,[StringComparison]::OrdinalIgnoreCase)) 'WRITES_REQUIRE_TASK_WORK'
    }
    Need ([IO.Path]::GetFullPath($request.outputFile)-ine[IO.Path]::GetFullPath($request.targetFile)) 'TARGET_SOURCE_IS_READONLY'
    [void][IO.Directory]::CreateDirectory($request.workRoot);[void][IO.Directory]::CreateDirectory((Split-Path $request.outputFile -Parent))
    $kinds=@($request.tasks|ForEach-Object kind|Sort-Object -Unique)
    Need ($kinds.Count-eq 1) 'MIXED_EVENT_MAP_BATCH_UNSUPPORTED'
    switch($kinds[0]){'EMEVD_EVENTS'{Apply-Events} 'MSB_ENTITIES'{Apply-Maps} 'MSB_ENTRIES'{Apply-MapEntries} default{throw 'UNSUPPORTED_EVENT_MAP_KIND'}}
    $status=if($problems.Count){if($script:applied){'PARTIAL'}else{'CONFLICT'}}elseif($request.inspectOnly){'CHECKED'}elseif($script:applied){'APPLIED'}else{'ALREADY_PRESENT'}
    $result=@{status=$status;physicalPath=$request.physicalPath;applied=$script:applied;reused=$script:reused;conflicts=@($problems);resolutions=@($resolutions);writes=[int]$script:wroteOutput;readback=if($script:wroteOutput){'ALL_TYPED_ENTRIES_AND_CONTAINER_METADATA_VERIFIED'}else{$null}}
    if($problems.Count){$exitCode=3}
}catch{
    $result=@{status='ERROR';physicalPath=$request.physicalPath;reason=$_.Exception.Message;location=$_.ScriptStackTrace;conflicts=@($problems);writes=0};$exitCode=2
}
OutJson $ReportPath $result
[Environment]::CurrentDirectory=$script:originalDirectory
$result|ConvertTo-Json -Depth 30 -Compress
exit $exitCode
